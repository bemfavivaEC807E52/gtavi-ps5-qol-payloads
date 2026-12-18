#!/usr/bin/env python3
"""Disable body and face adjustments or request a clean stop.

The full rollback waits for a fresh exit marker before clearing unhook_and_exit.
--disable-only keeps the daemon resident. Both modes preserve the slider values,
LAN preferences and notification settings. --dry-run uses local files only.
"""

from __future__ import annotations

import argparse
from datetime import datetime, timezone
from ipaddress import IPv4Address
import json
from pathlib import Path
import sys
import time
from urllib.error import URLError

if __package__:
    from . import deploy_mandy_face as deploy
else:
    import deploy_mandy_face as deploy

MANDY_CFG = deploy.MANDY_CFG
VIPATCH_CFG = deploy.VIPATCH_CFG
EXIT_MARKER = b"CLEAN UNHOOK & EXIT COMPLETE"


def verified_vipatch_backup(folder: Path) -> bytes:
    source = folder / "vipatch.txt.bak"
    data = source.read_bytes()
    digest = deploy.sha256_bytes(data)
    sidecar = folder / "vipatch.txt.bak.sha256"
    manifest = folder / "manifest.json"
    if not sidecar.is_file() and not manifest.is_file():
        raise ValueError(f"No SHA-256 metadata for {source}")
    if sidecar.is_file():
        parts = sidecar.read_text(encoding="utf-8").split()
        if not parts or parts[0].lower() != digest:
            raise ValueError(f"SHA-256 mismatch in {sidecar}")
    if manifest.is_file():
        saved = json.loads(manifest.read_text(encoding="utf-8"))
        record = saved["backups"].get(VIPATCH_CFG, {})
        if record.get("sha256_before") != digest:
            raise ValueError(f"Missing or mismatched backup record for {VIPATCH_CFG} in {manifest}")
    return data


def disabled_config(raw: bytes, *, stop: bool) -> bytes:
    text = raw.decode("utf-8-sig")
    text = deploy.set_kv_line(text, "enabled", "0")
    text = deploy.set_kv_line(text, "body_enabled", "0")
    text = deploy.set_kv_line(text, "unhook_and_exit", str(int(stop)))
    data = text.encode("utf-8")
    if not stop and data == raw:
        # Unsaved HTTP toggles can differ from disk. Toggle one terminal newline
        # so the content-based watcher receives a real change on every disable.
        eol = b"\r\n" if b"\r\n" in raw else b"\n"
        return raw[:-len(eol)] if raw.endswith(eol) else raw + eol
    return data


def wait_for_exit(client: deploy.WebFileMgrClient, log: str, previous: bytes) -> bool:
    for _ in range(12):
        time.sleep(0.25)
        try:
            current, _ = deploy.read_optional(client, log)
        except (URLError, ValueError) as exc:
            print(f"[WARN] Cannot read {log}: {exc}", file=sys.stderr)
            return False
        if current is None:
            continue
        # A custom log can span many launches, including earlier clean exits.
        if current.startswith(previous) and EXIT_MARKER in current[len(previous):]:
            tail = current[len(previous):].decode("utf-8", "replace").splitlines()[-6:]
            print("[CONFIRMED] Daemon unhooked and exited cleanly:\n" + "\n".join(tail))
            return True
    return False


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--host", default="192.168.1.100", help="PS5 IPv4 address (default: 192.168.1.100)")
    ap.add_argument("--web-port", type=int, default=8888, help="web-file-mgr HTTP port (default: 8888)")
    ap.add_argument("--disable-only", action="store_true", help="Disable both adjustments without exiting the daemon")
    ap.add_argument("--restore-vipatch-backup", type=Path, help="Deploy backup directory containing vipatch.txt.bak")
    ap.add_argument("--backup-root", type=Path, default=deploy.BACKUPS_ROOT, help="Directory for rollback snapshots")
    ap.add_argument("--dry-run", action="store_true", help="Print rollback sequence locally with ZERO network connections")
    args = ap.parse_args()

    try:
        IPv4Address(args.host)
    except ValueError:
        ap.error("--host must be an IPv4 address")
    if not 1 <= args.web_port <= 65535:
        ap.error("--web-port must be in 1..65535")

    restore = None
    if args.restore_vipatch_backup is not None:
        restore = verified_vipatch_backup(args.restore_vipatch_backup)
        print(f"[OK] Local VI-Patch backup SHA256={deploy.sha256_bytes(restore)}")

    flags = f"enabled=0, body_enabled=0, unhook_and_exit={int(not args.disable_only)}"
    if args.dry_run:
        print("[DRY-RUN] Zero network packets will be sent. Planned rollback sequence:")
        print(f"  1. Snapshot {MANDY_CFG} with path and SHA256 before any writes.")
        if restore is not None:
            print(f"     Snapshot {VIPATCH_CFG} with path and SHA256 too.")
        print(f"  2. Save {MANDY_CFG} with {flags} and verify read-back.")
        print("     Preserve slider values and LAN preferences. Request restoration on the same valid Lucia instance.")
        if not args.disable_only:
            print("  3. Check the configured log for a fresh exit marker before clearing unhook_and_exit.")
        if restore is not None:
            print(f"  - Restore {VIPATCH_CFG} from the verified local backup and check read-back.")
        print("\n[DRY-RUN] Completed cleanly with 0 network connections.")
        return 0

    wfm = deploy.WebFileMgrClient(args.host, args.web_port)
    stamp = datetime.now(timezone.utc).strftime("%Y%m%d-%H%M%S-%f")
    folder = args.backup_root / f"rollback-{stamp}"
    folder.mkdir(parents=True)
    mc_raw, mc_ver = deploy.read_optional(wfm, MANDY_CFG)
    records = {MANDY_CFG: deploy.backup_file(folder, "mandy-config-before-rollback.txt", mc_raw)}
    if restore is not None:
        cur_vp, vp_ver = wfm.read_text(VIPATCH_CFG)
        records[VIPATCH_CFG] = deploy.backup_file(folder, "vipatch-before-restore.txt", cur_vp)
    manifest = {"timestamp_utc": stamp, "host": args.host, "backups": records}
    deploy.write_manifest(folder, manifest)
    print(f"[BACKUP] {folder / 'manifest.json'}")

    if mc_raw is None:
        print(f"[INFO] {MANDY_CFG} is absent. No daemon status confirmed.")
    else:
        updated = disabled_config(mc_raw, stop=not args.disable_only)
        if not args.disable_only:
            log = deploy.configured_log(updated.decode("utf-8"))
            try:
                prior_log, _ = deploy.read_optional(wfm, log)
                before = prior_log or b""
            except (URLError, ValueError) as exc:
                print(f"[WARN] Cannot establish prior log position in {log}: {exc}", file=sys.stderr)
                before = None
        deploy.save_checked(wfm, MANDY_CFG, updated, mc_ver)
        print(f"[OK] Verified {MANDY_CFG} ({flags})")
        records[MANDY_CFG]["sha256_after"] = deploy.sha256_bytes(updated)
        deploy.write_manifest(folder, manifest)

        if not args.disable_only:
            if before is None or not wait_for_exit(wfm, log, before):
                print("[WARN] No fresh exit marker. Stop remains requested; further changes skipped.", file=sys.stderr)
                return 1
            after, ver_after = wfm.read_text(MANDY_CFG)
            if after != updated:
                raise RuntimeError(f"{MANDY_CFG} changed during shutdown; leaving newer settings untouched")
            clean = disabled_config(after, stop=False)
            deploy.save_checked(wfm, MANDY_CFG, clean, ver_after)
            records[MANDY_CFG]["sha256_after"] = deploy.sha256_bytes(clean)
            deploy.write_manifest(folder, manifest)

    if restore is not None:
        if cur_vp != restore:
            deploy.save_checked(wfm, VIPATCH_CFG, restore, vp_ver)
        records[VIPATCH_CFG]["sha256_after"] = deploy.sha256_bytes(restore)
        deploy.write_manifest(folder, manifest)
        print(f"[OK] Verified {VIPATCH_CFG} restored (SHA256={deploy.sha256_bytes(restore)})")

    print("[DONE] Rollback configuration checks completed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
