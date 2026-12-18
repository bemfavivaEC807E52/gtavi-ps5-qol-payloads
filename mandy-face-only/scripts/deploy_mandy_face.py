#!/usr/bin/env python3
"""Deploy the Mandy Face-Only companion with Lucia session controls.

--dry-run checks the local ELF and embedded control panel without networking.
Deployment backs up both configs, enables the face swap and preserves saved
body and LAN preferences. New installations default to body off and LAN on.
"""

from __future__ import annotations

import argparse
from datetime import datetime, timezone
import hashlib
from ipaddress import IPv4Address
import json
from pathlib import Path
import re
import socket
import struct
import sys
import time
from urllib.error import HTTPError, URLError
from urllib.parse import urlencode
from urllib.request import Request, urlopen

ROOT = Path(__file__).resolve().parent.parent
DEFAULT_ELF = ROOT / "build" / "mandy-face-only.elf"
UI_PATH = ROOT / "src" / "body_ui.html"
VERSION = "1.2.0"
API_ROUTES = ("/api/status", "/api/body", "/api/reset", "/api/save", "/api/face")
BACKUPS_ROOT = ROOT / "backups"

VIPATCH_CFG = "/data/vi-patch/vipatch.txt"
MANDY_CFG = "/data/mandy-face/config.txt"
MANDY_LOG = "/data/mandy-face/payload.log"
BACKPORTS_ROOT = "/data/homebrew/backports"

RE_MANDY_FULL = re.compile(rb"(?m)^(Mandy replaces Lucia=)([01])(?=\r?$)")
RE_VICKY_FULL = re.compile(rb"(?m)^(Vicky replaces Lucia=)([01])(?=\r?$)")


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def verify_local_elf(elf_path: Path) -> tuple[bytes, str]:
    if not elf_path.is_file():
        raise FileNotFoundError(f"Missing compiled ELF: {elf_path} (run build.ps1 first)")
    raw = elf_path.read_bytes()
    if len(raw) < 16384 or raw[:4] != b"\x7fELF" or raw[4] != 2 or raw[5] != 1:
        raise ValueError(f"Invalid ELF64 image: {elf_path}")
    e_type, e_machine = struct.unpack_from("<HH", raw, 16)
    if e_type not in (2, 3) or e_machine != 62:
        raise ValueError(f"Unexpected ELF type/machine ({e_type}/{e_machine}) in {elf_path}")
    entry, phoff = struct.unpack_from("<QQ", raw, 24)
    phsize, phnum = struct.unpack_from("<HH", raw, 54)
    if phsize != 56 or phoff < 64 or phoff + phsize * phnum > len(raw):
        raise ValueError("Invalid ELF64 program header table")
    segments = []
    executable = False
    for i in range(phnum):
        kind, flags, start, va, _, filesz, memsz, _ = struct.unpack_from("<II6Q", raw, phoff + i * phsize)
        if kind != 1:  # PT_LOAD
            continue
        if filesz > memsz or start + filesz > len(raw):
            raise ValueError(f"Truncated ELF load segment {i}")
        executable |= bool(flags & 1 and va <= entry < va + filesz)
        segments.append(raw[start:start + filesz])
    if not executable:
        raise ValueError("ELF entry point is outside executable file-backed segments")

    if not UI_PATH.is_file():
        raise FileNotFoundError(f"Missing {UI_PATH}; rebuild with the complete web UI before deploying")
    ui = UI_PATH.read_bytes()
    if not 0 < len(ui) <= 48 * 1024 or b"<script" not in ui.lower():
        raise ValueError("Expected the complete self-contained body_ui.html (up to 48 KiB)")
    if not any(ui in segment for segment in segments):
        raise ValueError("Embedded body UI differs from src/body_ui.html; rebuild with build.ps1")
    # The web UI supplies its own version and routes for mock mode. Only count
    # backend literals, and ignore debug symbols outside PT_LOAD segments.
    backend = b"\0".join(segment.replace(ui, b"\0") for segment in segments)
    missing = [name for name in API_ROUTES if name.encode() + b"\0" not in backend]
    if f'"version":"{VERSION}"'.encode() not in backend or missing:
        raise ValueError(f"Expected v{VERSION} backend and all API routes; missing routes: {missing}")
    print(f"[OK] v{VERSION} backend, {len(API_ROUTES)} API routes, exact embedded UI "
          f"({len(ui):,} bytes, SHA256={sha256_bytes(ui)})")
    return raw, sha256_bytes(raw)


def probe_tcp(host: str, port: int, timeout: float = 2.5) -> bool:
    try:
        with socket.create_connection((host, port), timeout=timeout):
            return True
    except OSError:
        return False


class WebFileMgrClient:
    def __init__(self, host: str, port: int = 8888, timeout: float = 10.0) -> None:
        self.base = f"http://{host}:{port}"
        self.timeout = timeout

    def list_dir(self, remote_path: str) -> list[dict]:
        url = f"{self.base}/api/list?{urlencode({'path': remote_path})}"
        with urlopen(Request(url, method="GET"), timeout=self.timeout) as res:
            payload = json.loads(res.read().decode("utf-8"))
        if not payload.get("ok"):
            raise RuntimeError(f"/api/list failed for {remote_path}: {payload}")
        return payload.get("entries", [])

    def read_text(self, remote_path: str) -> tuple[bytes, str | None]:
        url = f"{self.base}/api/text?{urlencode({'path': remote_path})}"
        with urlopen(Request(url, method="GET"), timeout=self.timeout) as res:
            data = res.read(512 * 1024 + 1)
            if len(data) > 512 * 1024:
                raise ValueError(f"Remote text file too large: {remote_path}")
            return data, res.headers.get("X-Text-Version")

    def save_text(self, remote_path: str, content: bytes, version: str) -> None:
        params = {"path": remote_path, "version": version}
        url = f"{self.base}/api/text/save?{urlencode(params)}"
        req = Request(
            url,
            data=content,
            headers={"Content-Type": "text/plain; charset=utf-8"},
            method="POST",
        )
        with urlopen(req, timeout=self.timeout) as res:
            reply = json.loads(res.read().decode("utf-8"))
        if not reply.get("ok"):
            raise RuntimeError(f"/api/text/save rejected for {remote_path}: {reply}")


def read_optional(client: WebFileMgrClient, path: str) -> tuple[bytes | None, str | None]:
    try:
        return client.read_text(path)
    except HTTPError as exc:
        if exc.code != 404:
            raise
        return None, None


def save_checked(client: WebFileMgrClient, path: str, data: bytes, version: str | None) -> None:
    if not version:
        raise RuntimeError(f"Missing X-Text-Version for {path}")
    if path == MANDY_CFG and (len(data) >= 8192 or b"\0" in data):
        raise ValueError(f"Refusing invalid {MANDY_CFG}: expected under 8192 bytes without NUL")
    client.save_text(path, data, version)
    if client.read_text(path)[0] != data:
        raise RuntimeError(f"Read-back mismatch for {path}")


def backup_file(folder: Path, filename: str, data: bytes | None) -> dict:
    if data is None:
        return {"existed": False}
    dest = folder / filename
    digest = sha256_bytes(data)
    dest.write_bytes(data)
    if sha256_bytes(dest.read_bytes()) != digest:
        raise OSError(f"Backup verification failed: {dest}")
    (folder / f"{filename}.sha256").write_text(f"{digest}  {filename}\n", encoding="utf-8")
    return {"existed": True, "local_backup": str(dest.resolve()), "sha256_before": digest}


def write_manifest(folder: Path, manifest: dict) -> None:
    tmp = folder / "manifest.json.tmp"
    tmp.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    tmp.replace(folder / "manifest.json")


def set_kv_line(text: str, key: str, value: str, *, only_missing: bool = False) -> str:
    # Horizontal whitespace only. A blank value must never consume the next line.
    pat = re.compile(rf"(?mi)^([ \t]*{re.escape(key)}[ \t]*=[ \t]*)[^\r\n]*")
    if pat.search(text):
        return text if only_missing else pat.sub(lambda m: m[1] + value, text)
    newline = "\r\n" if "\r\n" in text else "\n"
    sep = "" if text.endswith("\n") or not text else newline
    return f"{text}{sep}{key}={value}{newline}"


def deployment_config(data: bytes) -> bytes:
    text = data.decode("utf-8-sig")
    text = set_kv_line(text, "enabled", "1")
    text = set_kv_line(text, "unhook_and_exit", "0")
    # Leave omitted fXX keys implicit so they still inherit the group value.
    for key, value in (("body_enabled", 0), ("body_lan", 1), ("body_port", 47999),
                       ("body_size", 100), ("body_fat", 0), ("body_muscle", 0)):
        text = set_kv_line(text, key, str(value), only_missing=True)
    return text.encode("utf-8")


def setting(text: str, key: str, default: str) -> str:
    match = re.search(rf"(?mi)^[ \t]*{re.escape(key)}[ \t]*=([^\r\n]*)", text)
    if not match:
        return default
    # Match the daemon's inline comments without splitting embedded log filename characters.
    comment = r"(?:^|[ \t])[#;]" if key.lower() in ("log", "log_path") else r"[#;]"
    return re.split(comment, match[1], maxsplit=1)[0].strip()


def configured_log(text: str) -> str:
    return setting(text, "log_path", setting(text, "log", MANDY_LOG))


def send_elf_to_loader(host: str, port: int, elf_bytes: bytes, timeout: float = 10.0) -> str:
    with socket.create_connection((host, port), timeout=timeout) as sock:
        sock.sendall(elf_bytes)
        sock.shutdown(socket.SHUT_WR)
        sock.settimeout(1.5)
        chunks: list[bytes] = []
        try:
            while True:
                part = sock.recv(16384)
                if not part:
                    break
                chunks.append(part)
        except socket.timeout:
            pass
        except OSError:
            pass
    return b"".join(chunks).decode("utf-8", "replace")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--host", default="192.168.1.100", help="PS5 IPv4 address (default: 192.168.1.100)")
    ap.add_argument("--web-port", type=int, default=8888, help="web-file-mgr HTTP port (default: 8888)")
    ap.add_argument("--elfldr-port", type=int, default=9021, help="elfldr TCP port (default: 9021)")
    ap.add_argument("--ps5upload-port", type=int, default=9113, help="PS5Upload TCP port probe (default: 9113)")
    ap.add_argument("--elf", type=Path, default=DEFAULT_ELF, help="Path to mandy-face-only.elf")
    ap.add_argument("--backup-root", type=Path, default=BACKUPS_ROOT, help="Directory for local config backups")
    ap.add_argument("--dry-run", action="store_true", help="Validate locally and print exact plan with ZERO network I/O")
    ap.add_argument("--allow-overlay", action="store_true", help="Bypass backports/PPSA38500 NSFS overlay block (not recommended)")
    args = ap.parse_args()

    try:
        IPv4Address(args.host)
    except ValueError:
        ap.error("--host must be an IPv4 address")
    if not all(1 <= port <= 65535 for port in (args.web_port, args.elfldr_port, args.ps5upload_port)):
        ap.error("Ports must be in 1..65535")

    elf_bytes, elf_sha = verify_local_elf(args.elf)
    print(f"[OK] Verified local ELF: {args.elf} ({len(elf_bytes):,} bytes, SHA256={elf_sha})")

    if args.dry_run:
        print("\n[DRY-RUN] Zero network packets will be sent. Planned deployment sequence:")
        print(f"  1. Probe console services on {args.host}:")
        print(f"     - web-file-mgr HTTP :{args.web_port} (required)")
        print(f"     - elfldr TCP        :{args.elfldr_port} (contacted only on send)")
        print(f"     - PS5Upload switch  :{args.ps5upload_port} (status check; informational)")
        policy = "allow" if args.allow_overlay else "block"
        print(f"  2. Check {BACKPORTS_ROOT} via :{args.web_port}/api/list and {policy} an active PPSA38500 overlay.")
        print(f"  3. Back up {VIPATCH_CFG} and {MANDY_CFG} if present before any writes.")
        print(f"     Record path mappings and SHA256 in {args.backup_root / 'deploy-<UTC-timestamp>' / 'manifest.json'}.")
        print("     Disable Mandy/Vicky full swaps and preserve the 40 FPS and 120 Hz settings.")
        print("     Remind user to ensure OnionHEN cheat #27 ('Mandy 替换 Lucia') is unchecked.")
        print(f"  4. Stream {args.elf.name} ({len(elf_bytes):,} B) to {args.host}:{args.elfldr_port} (resident UDP lock 47997).")
        print(f"  5. Verify {MANDY_CFG} (enabled=1, unhook_and_exit=0), preserve body settings and read the configured log.")
        print("     Defaults: body_enabled=0, body_size=100, body_fat=0, body_muscle=0, body_lan=1, body_port=47999.")
        print(f"     Default LAN panel: http://{args.host}:47999/ (trusted LAN only; body_lan=0 disables it).")
        print("\n[DRY-RUN] Completed cleanly with 0 network connections.")
        return 0

    # --- Live Console Execution ---
    # Note: Do NOT send a 0-byte TCP probe to elfldr (:9021) beforehand, because elfldr treats
    # every TCP connection as an ELF upload. Verify web-file-mgr (:8888) & PS5Upload (:9113) first,
    # then connect to elfldr (:9021) once when streaming the verified ELF.
    web_ok = probe_tcp(args.host, args.web_port)
    up_ok = probe_tcp(args.host, args.ps5upload_port, timeout=1.5)
    print(
        f"[PREFLIGHT] web-file-mgr(:{args.web_port})={'UP' if web_ok else 'DOWN'}, "
        f"elfldr(:{args.elfldr_port})=READY_ON_SEND, "
        f"PS5Upload(:{args.ps5upload_port})={'ON' if up_ok else 'OFF (not required for :8888/:9021)'}"
    )
    if not web_ok:
        print(f"ERROR: Required console service web-file-mgr (:{args.web_port}) is unreachable.", file=sys.stderr)
        return 1

    wfm = WebFileMgrClient(args.host, args.web_port)

    # Check NSFS overlay safety (/data/homebrew/backports/PPSA38500)
    try:
        bp_entries = wfm.list_dir(BACKPORTS_ROOT)
        bp_names = {e.get("name") for e in bp_entries}
        if "PPSA38500" in bp_names and not args.allow_overlay:
            print(
                f"ERROR: Active NSFS overlay '{BACKPORTS_ROOT}/PPSA38500' detected! "
                "Disable/rename it first (causes SIGBUS at RIP 0x7358195).",
                file=sys.stderr,
            )
            return 1
        if "PPSA38500" in bp_names:
            print("[WARN] Active PPSA38500 overlay explicitly allowed", file=sys.stderr)
        else:
            print("[OK] No active PPSA38500 overlay")
    except HTTPError as exc:
        if exc.code != 404:
            raise
        print(f"[OK] {BACKPORTS_ROOT} not present (no NSFS overlay active)")

    stamp = datetime.now(timezone.utc).strftime("%Y%m%d-%H%M%S-%f")
    backup_dir = args.backup_root / f"deploy-{stamp}"
    backup_dir.mkdir(parents=True)
    vp_raw, vp_ver = read_optional(wfm, VIPATCH_CFG)
    mc_raw, _ = read_optional(wfm, MANDY_CFG)
    manifest: dict = {
        "timestamp_utc": stamp,
        "host": args.host,
        "version": VERSION,
        "elf_path": str(args.elf.resolve()),
        "elf_sha256": elf_sha,
        "ps5upload_port_open": up_ok,
        "backups": {
            VIPATCH_CFG: backup_file(backup_dir, "vipatch.txt.bak", vp_raw),
            MANDY_CFG: backup_file(backup_dir, "mandy-config.txt.bak", mc_raw),
        },
    }
    write_manifest(backup_dir, manifest)
    print(f"[BACKUP] {backup_dir / 'manifest.json'}")
    if vp_raw is not None:
        vp_patched = RE_MANDY_FULL.sub(rb"\g<1>0", vp_raw)
        vp_patched = RE_VICKY_FULL.sub(rb"\g<1>0", vp_patched)
        if vp_patched != vp_raw:
            save_checked(wfm, VIPATCH_CFG, vp_patched, vp_ver)
            print("[UPDATED] Set 'Mandy replaces Lucia=0' / 'Vicky replaces Lucia=0' in /data/vi-patch/vipatch.txt")
            print("          NOTE: If GTA VI was already running with full-swap enabled, restart GTA VI once.")
        else:
            print("[OK] /data/vi-patch/vipatch.txt already has full character swaps disabled")
        manifest["backups"][VIPATCH_CFG]["sha256_after"] = sha256_bytes(vp_patched)
        write_manifest(backup_dir, manifest)
    else:
        print("[INFO] /data/vi-patch/vipatch.txt not found (VI-Patch not configured yet)")

    print("[REMINDER] Ensure OnionHEN cheat #27 ('Mandy 替换 Lucia') is UNCHECKED so Lucia keeps her wardrobe.")

    # Send mandy-face-only.elf to elfldr (:9021)
    print(f"[DEPLOY] Sending {args.elf.name} ({len(elf_bytes):,} bytes) to {args.host}:{args.elfldr_port}...")
    ldr_out = send_elf_to_loader(args.host, args.elfldr_port, elf_bytes)
    if ldr_out.strip():
        print(f"[ELFLDR] {ldr_out.strip()}")

    # Wait briefly for daemon startup to create /data/mandy-face/config.txt & payload.log
    time.sleep(0.8)
    mc_cur, mc_ver = wfm.read_text(MANDY_CFG)
    mc_desired = deployment_config(mc_cur)
    if mc_desired != mc_cur:
        if mc_cur != mc_raw:
            manifest["pre_update"] = {MANDY_CFG: backup_file(backup_dir, "mandy-after-launch.txt.bak", mc_cur)}
            write_manifest(backup_dir, manifest)
        save_checked(wfm, MANDY_CFG, mc_desired, mc_ver)
    manifest["backups"][MANDY_CFG]["sha256_after"] = sha256_bytes(mc_desired)
    write_manifest(backup_dir, manifest)
    text = mc_desired.decode("utf-8")
    print(f"[OK] Verified {MANDY_CFG}: enabled=1, unhook_and_exit=0, body_enabled={setting(text, 'body_enabled', '0')}")
    if setting(text, "body_lan", "1") == "1":
        port = setting(text, "body_port", "47999")
        print(f"[CONFIG] LAN control panel http://{args.host}:{port}/ (trusted LAN only)")
    else:
        print("[CONFIG] LAN control panel disabled")

    log_path = configured_log(text)
    try:
        log_raw, _ = wfm.read_text(log_path)
        tail = "\n".join(log_raw.decode("utf-8", "replace").splitlines()[-8:])
        print(f"[LOG] {log_path} tail:\n{tail}")
    except (URLError, ValueError) as exc:
        print(f"[WARN] Could not read startup log {log_path}: {exc}", file=sys.stderr)

    print(f"[DONE] Backup manifest saved to {backup_dir / 'manifest.json'}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
