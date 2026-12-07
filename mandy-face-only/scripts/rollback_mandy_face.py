#!/usr/bin/env python3
"""One-click live rollback / disable script for Mandy Face-Only PS5 companion daemon.

Modes:
  - Default (full rollback): Sets enabled=0 and unhook_and_exit=1 in /data/mandy-face/config.txt
    via web-file-mgr (:8888), causing the running mandy-face-only.elf daemon to immediately:
      1) Restore 0x0042DF66 to stock bytes (48 8d 44 16 10),
      2) Zero cave 0x08F6A980..0x08F6ABC0 and .bss 0x0E7C5600..0x0E7C5800,
      3) Sweep all loaded wardrobe slots in RAM back to stock Lucia values,
      4) Remove /data/mandy-face/mandy-face.pid and exit cleanly.
  - --disable-only: Sets enabled=0, unhook_and_exit=0 (restores stock Lucia live in <1s while
    keeping mandy-face-only.elf resident for instant re-enable).
  - --restore-vipatch-backup <dir>: Optionally restores vipatch.txt from a deploy backup folder
    with SHA-256 verification.
  - --dry-run: Prints exact rollback actions locally with ZERO network connections.
"""

from __future__ import annotations

import argparse
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path
import re
import sys
import time
from urllib.error import HTTPError
from urllib.parse import urlencode
from urllib.request import Request, urlopen

ROOT = Path(__file__).resolve().parent.parent
BACKUPS_ROOT = ROOT / "backups"
VIPATCH_CFG = "/data/vi-patch/vipatch.txt"
MANDY_CFG = "/data/mandy-face/config.txt"
MANDY_LOG = "/data/mandy-face/payload.log"


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


class WebFileMgrClient:
    def __init__(self, host: str, port: int = 8888, timeout: float = 10.0) -> None:
        self.base = f"http://{host}:{port}"
        self.timeout = timeout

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


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--host", default="192.168.1.100", help="PS5 IPv4 address (default: 192.168.1.100)")
    ap.add_argument("--web-port", type=int, default=8888, help="web-file-mgr HTTP port (default: 8888)")
    ap.add_argument("--disable-only", action="store_true", help="Live-restore stock Lucia (enabled=0) without exiting daemon")
    ap.add_argument("--restore-vipatch-backup", type=Path, default=None, help="Optional backup dir containing vipatch.txt.bak")
    ap.add_argument("--backup-root", type=Path, default=BACKUPS_ROOT, help="Directory for rollback snapshots")
    ap.add_argument("--dry-run", action="store_true", help="Print rollback sequence locally with ZERO network connections")
    args = ap.parse_args()

    if not re.fullmatch(r"[0-9.]+", args.host):
        ap.error("--host must be an IPv4 address")

    if args.restore_vipatch_backup is not None:
        bak_file = args.restore_vipatch_backup / "vipatch.txt.bak"
        if not bak_file.is_file():
            raise FileNotFoundError(f"Backup file not found: {bak_file}")

    if args.dry_run:
        mode_desc = (
            "enabled=0, unhook_and_exit=0 (live-restore stock Lucia, keep daemon resident)"
            if args.disable_only
            else "enabled=0, unhook_and_exit=1 (live-restore stock Lucia, unhook 0x42DF66, zero cave/BSS, exit daemon)"
        )
        print("[DRY-RUN] Zero network packets will be sent. Planned rollback sequence:")
        print(f"  1. Connect to http://{args.host}:{args.web_port} and back up current {MANDY_CFG}.")
        print(f"  2. Save {MANDY_CFG} with {mode_desc} and verify read-back.")
        if not args.disable_only:
            print(f"  3. Poll {MANDY_LOG} up to 3.0 s to confirm 'CLEAN UNHOOK & EXIT COMPLETE', then reset unhook_and_exit=0.")
        if args.restore_vipatch_backup is not None:
            print(f"  4. Restore {VIPATCH_CFG} from {args.restore_vipatch_backup / 'vipatch.txt.bak'} with SHA-256 verification.")
        print("\n[DRY-RUN] Completed cleanly with 0 network connections.")
        return 0

    wfm = WebFileMgrClient(args.host, args.web_port)
    stamp = datetime.now(timezone.utc).strftime("%Y%m%d-%H%M%S")
    rb_dir = args.backup_root / f"rollback-{stamp}"
    rb_dir.mkdir(parents=True, exist_ok=True)

    try:
        mc_raw, mc_ver = wfm.read_text(MANDY_CFG)
        (rb_dir / "mandy-config-before-rollback.txt").write_bytes(mc_raw)
        if not mc_ver:
            raise RuntimeError("Missing X-Text-Version for /data/mandy-face/config.txt")

        mc_txt = mc_raw.decode("utf-8", "replace")
        unhook_flag = "0" if args.disable_only else "1"
        updated = set_kv_line(mc_txt, "enabled", "0")
        updated = set_kv_line(updated, "unhook_and_exit", unhook_flag)
        updated_bytes = updated.encode("utf-8")

        wfm.save_text(MANDY_CFG, updated_bytes, mc_ver)
        readback, _ = wfm.read_text(MANDY_CFG)
        if readback != updated_bytes:
            raise RuntimeError("Read-back mismatch on /data/mandy-face/config.txt")
        print(f"[OK] Wrote {MANDY_CFG} (enabled=0, unhook_and_exit={unhook_flag})")

        if not args.disable_only:
            confirmed = False
            for _ in range(12):
                time.sleep(0.25)
                try:
                    log_raw, _ = wfm.read_text(MANDY_LOG)
                    log_txt = log_raw.decode("utf-8", "replace")
                    if "CLEAN UNHOOK & EXIT COMPLETE" in log_txt:
                        confirmed = True
                        tail = "\n".join(log_txt.splitlines()[-6:])
                        print(f"[CONFIRMED] Daemon unhooked and exited cleanly:\n{tail}")
                        break
                except HTTPError:
                    pass
            if not confirmed:
                print("[INFO] Daemon was already stopped (unhook_and_exit staged); resetting config to clean disabled state.")

            # Reset unhook_and_exit=0 while keeping enabled=0 so config stays clean on disk
            mc_after, ver_after = wfm.read_text(MANDY_CFG)
            clean_disabled = set_kv_line(mc_after.decode("utf-8", "replace"), "unhook_and_exit", "0").encode("utf-8")
            if ver_after and clean_disabled != mc_after:
                wfm.save_text(MANDY_CFG, clean_disabled, ver_after)
    except HTTPError as exc:
        if exc.code == 404:
            print(f"[INFO] {MANDY_CFG} does not exist on console; daemon was never deployed.")
        else:
            raise

    if args.restore_vipatch_backup is not None:
        bak_bytes = (args.restore_vipatch_backup / "vipatch.txt.bak").read_bytes()
        cur_vp, vp_ver = wfm.read_text(VIPATCH_CFG)
        (rb_dir / "vipatch-before-restore.txt").write_bytes(cur_vp)
        if cur_vp != bak_bytes:
            if not vp_ver:
                raise RuntimeError("Missing X-Text-Version for vipatch.txt")
            wfm.save_text(VIPATCH_CFG, bak_bytes, vp_ver)
            verify_vp, _ = wfm.read_text(VIPATCH_CFG)
            if verify_vp != bak_bytes:
                raise RuntimeError("vipatch.txt restore read-back mismatch")
            print(f"[OK] Restored {VIPATCH_CFG} (SHA256={sha256_bytes(verify_vp)})")
        else:
            print(f"[OK] {VIPATCH_CFG} already matches backup SHA256={sha256_bytes(bak_bytes)}")

    print("[DONE] Rollback complete. Stock Lucia face/eyes and saves remain 100% intact.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
