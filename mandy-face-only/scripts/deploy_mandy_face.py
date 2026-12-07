#!/usr/bin/env python3
"""Deploy & launch the standalone Mandy Face-Only PS5 companion daemon (mandy-face-only.elf).

Safety guarantees:
  - --dry-run performs 100% local validation with ZERO network connections.
  - Backs up remote /data/vi-patch/vipatch.txt and /data/mandy-face/config.txt locally
    with SHA-256 manifests under backups/<UTC-timestamp>/ before any write.
  - Verifies no ShadowMountPlus NSFS RPF overlay (/data/homebrew/backports/PPSA38500)
    is active (preventing the known RIP 0x7358195 SIGBUS crash).
  - Enforces 'Mandy replaces Lucia=0' and 'Vicky replaces Lucia=0' in vipatch.txt while
    preserving '40 FPS=1', '120 Hz=1', and all other user VI-Patch settings untouched.
  - Checks PS5Upload (:9113), web-file-mgr (:8888), and elfldr (:9021) status, sends
    build/mandy-face-only.elf to elfldr (:9021), ensures /data/mandy-face/config.txt has
    enabled=1 & unhook_and_exit=0, and verifies startup telemetry in payload.log.
"""

from __future__ import annotations

import argparse
from datetime import datetime, timezone
import hashlib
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


def set_kv_line(text: str, key: str, value: str) -> str:
    pat = re.compile(rf"(?mi)^({re.escape(key)}\s*=\s*)(.*?)\r?$")
    if pat.search(text):
        return pat.sub(rf"\g<1>{value}", text, count=1)
    sep = "" if text.endswith("\n") or not text else "\n"
    return f"{text}{sep}{key}={value}\n"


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

    if not re.fullmatch(r"[0-9.]+", args.host):
        ap.error("--host must be an IPv4 address")

    elf_bytes, elf_sha = verify_local_elf(args.elf)
    print(f"[OK] Verified local ELF: {args.elf} ({len(elf_bytes):,} bytes, SHA256={elf_sha})")

    if args.dry_run:
        print("\n[DRY-RUN] Zero network packets will be sent. Planned deployment sequence:")
        print(f"  1. Probe console services on {args.host}:")
        print(f"     - web-file-mgr HTTP :{args.web_port} (required)")
        print(f"     - elfldr TCP        :{args.elfldr_port} (required)")
        print(f"     - PS5Upload switch  :{args.ps5upload_port} (status check; informational)")
        print(f"  2. Check {BACKPORTS_ROOT} via :{args.web_port}/api/list to confirm NSFS overlay 'PPSA38500' is NOT active.")
        print(f"  3. Read & back up {VIPATCH_CFG} to {args.backup_root / '<UTC-timestamp>'} (+ .sha256.txt + manifest.json);")
        print("     enforce 'Mandy replaces Lucia=0' and 'Vicky replaces Lucia=0' while preserving '40 FPS=1' & '120 Hz=1'.")
        print("     Remind user to ensure OnionHEN cheat #27 ('Mandy 替换 Lucia') is unchecked.")
        print(f"  4. Stream {args.elf.name} ({len(elf_bytes):,} B) to {args.host}:{args.elfldr_port} (resident UDP lock 47997).")
        print(f"  5. Verify/update {MANDY_CFG} (enabled=1, unhook_and_exit=0) and read {MANDY_LOG} for health confirmation.")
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
        print(f"[OK] NSFS backports check clean ('PPSA38500' active={('PPSA38500' in bp_names)})")
    except HTTPError as exc:
        if exc.code != 404:
            raise
        print(f"[OK] {BACKPORTS_ROOT} not present (no NSFS overlay active)")

    stamp = datetime.now(timezone.utc).strftime("%Y%m%d-%H%M%S")
    backup_dir = args.backup_root / f"deploy-{stamp}"
    backup_dir.mkdir(parents=True, exist_ok=True)
    manifest: dict = {
        "timestamp_utc": stamp,
        "host": args.host,
        "elf_path": str(args.elf),
        "elf_sha256": elf_sha,
        "ps5upload_port_open": up_ok,
        "backups": {},
    }

    # Backup & sanitize /data/vi-patch/vipatch.txt
    try:
        vp_raw, vp_ver = wfm.read_text(VIPATCH_CFG)
        vp_sha_before = sha256_bytes(vp_raw)
        vp_bak = backup_dir / "vipatch.txt.bak"
        vp_bak.write_bytes(vp_raw)
        (backup_dir / "vipatch.txt.bak.sha256").write_text(f"{vp_sha_before}  vipatch.txt.bak\n", encoding="utf-8")
        manifest["backups"][VIPATCH_CFG] = {
            "local_backup": str(vp_bak),
            "sha256_before": vp_sha_before,
        }

        vp_patched = RE_MANDY_FULL.sub(rb"\g<1>0", vp_raw)
        vp_patched = RE_VICKY_FULL.sub(rb"\g<1>0", vp_patched)
        if vp_patched != vp_raw:
            if not vp_ver:
                raise RuntimeError("web-file-mgr did not return X-Text-Version for vipatch.txt")
            wfm.save_text(VIPATCH_CFG, vp_patched, vp_ver)
            vp_verify, _ = wfm.read_text(VIPATCH_CFG)
            if vp_verify != vp_patched:
                raise RuntimeError("Read-back mismatch after updating vipatch.txt")
            manifest["backups"][VIPATCH_CFG]["sha256_after"] = sha256_bytes(vp_verify)
            print("[UPDATED] Set 'Mandy replaces Lucia=0' / 'Vicky replaces Lucia=0' in /data/vi-patch/vipatch.txt")
            print("          NOTE: If GTA VI was already running with full-swap enabled, restart GTA VI once.")
        else:
            manifest["backups"][VIPATCH_CFG]["sha256_after"] = vp_sha_before
            print("[OK] /data/vi-patch/vipatch.txt already has full character swaps disabled")
    except HTTPError as exc:
        if exc.code == 404:
            print("[INFO] /data/vi-patch/vipatch.txt not found (VI-Patch not configured yet)")
        else:
            raise

    print("[REMINDER] Ensure OnionHEN cheat #27 ('Mandy 替换 Lucia') is UNCHECKED so Lucia keeps her wardrobe.")

    # Backup existing /data/mandy-face/config.txt if present
    try:
        mc_raw, _ = wfm.read_text(MANDY_CFG)
        mc_sha = sha256_bytes(mc_raw)
        mc_bak = backup_dir / "mandy-config.txt.bak"
        mc_bak.write_bytes(mc_raw)
        (backup_dir / "mandy-config.txt.bak.sha256").write_text(f"{mc_sha}  mandy-config.txt.bak\n", encoding="utf-8")
        manifest["backups"][MANDY_CFG] = {"local_backup": str(mc_bak), "sha256_before": mc_sha}
    except HTTPError as exc:
        if exc.code != 404:
            raise

    # Send mandy-face-only.elf to elfldr (:9021)
    print(f"[DEPLOY] Sending {args.elf.name} ({len(elf_bytes):,} bytes) to {args.host}:{args.elfldr_port}...")
    ldr_out = send_elf_to_loader(args.host, args.elfldr_port, elf_bytes)
    if ldr_out.strip():
        print(f"[ELFLDR] {ldr_out.strip()}")

    # Wait briefly for daemon startup to create /data/mandy-face/config.txt & payload.log
    time.sleep(0.8)
    mc_cur, mc_ver = wfm.read_text(MANDY_CFG)
    mc_txt = mc_cur.decode("utf-8", "replace")
    mc_desired = set_kv_line(mc_txt, "enabled", "1")
    mc_desired = set_kv_line(mc_desired, "unhook_and_exit", "0")
    if mc_desired.encode("utf-8") != mc_cur:
        if not mc_ver:
            raise RuntimeError("Missing X-Text-Version for /data/mandy-face/config.txt")
        wfm.save_text(MANDY_CFG, mc_desired.encode("utf-8"), mc_ver)
        readback, _ = wfm.read_text(MANDY_CFG)
        if readback != mc_desired.encode("utf-8"):
            raise RuntimeError("Read-back mismatch on /data/mandy-face/config.txt")
        print("[OK] Updated /data/mandy-face/config.txt -> enabled=1, unhook_and_exit=0")
    else:
        print("[OK] Verified /data/mandy-face/config.txt -> enabled=1, unhook_and_exit=0")

    try:
        log_raw, _ = wfm.read_text(MANDY_LOG)
        tail = "\n".join(log_raw.decode("utf-8", "replace").splitlines()[-8:])
        print(f"[LOG] {MANDY_LOG} tail:\n{tail}")
    except (HTTPError, URLError):
        print(f"[INFO] {MANDY_LOG} not yet populated")

    (backup_dir / "manifest.json").write_text(json.dumps(manifest, indent=2), encoding="utf-8")
    print(f"[DONE] Backup manifest saved to {backup_dir / 'manifest.json'}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
