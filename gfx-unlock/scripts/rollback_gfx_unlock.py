#!/usr/bin/env python3
"""Restore stock graphics settings, then remove or restore the owned console configuration."""

from __future__ import annotations

import argparse
from http.client import HTTPException
from pathlib import Path
import sys
import time
from uuid import uuid4

from gfx_console import (
    CONFIG, DATA_DIR, LOG, PID_NAME, AcknowledgmentTimeout, ConsoleError, FileMgr, config_with_control,
    digest, endpoint_options, load_snapshot, save_snapshot,
)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    endpoint_options(parser)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--disable-only", action="store_true", help="Restore settings and keep the daemon resident")
    mode.add_argument("--restore-backup", type=Path, metavar="MANIFEST",
                      help="After stopping, restore a verified local manifest's original config or absence")
    parser.add_argument("--force-stale-pid", action="store_true",
                        help="Skip waiting for a dead daemon and remove orphaned daemon.pid after SIGKILL/reboot")
    args = parser.parse_args()
    host = str(args.host)

    try:
        restore = load_snapshot(args.restore_backup, host) if args.restore_backup else None
        if args.dry_run:
            print(f"[DRY-RUN] Inspect daemon state on {host}:{args.web_port} and snapshot {CONFIG} into {args.backup_root}.")
            if args.disable_only:
                print(f"[DRY-RUN] Save enabled=0, unhook_and_exit=0 and verify the matching DISABLED event in {LOG}.")
            else:
                print(f"[DRY-RUN] If resident, save enabled=0, unhook_and_exit=1 and verify the matching EXIT COMPLETE event in {LOG}.")
                if restore is None:
                    print(f"[DRY-RUN] Remove {CONFIG} and verify absence.")
                else:
                    print(f"[DRY-RUN] Restore {CONFIG} and verify local backup SHA-256 {digest(restore)} by read-back.")
            print("[DRY-RUN] Local checks complete. Network connections: 0.")
            return 0

        wfm = FileMgr(host, args.web_port)
        before = wfm.text(CONFIG)
        events = wfm.events()
        marker_exists = PID_NAME in (wfm.names(DATA_DIR) or set())
        daemon_may_be_resident = (not args.force_stale_pid) and (
            marker_exists or bool(events and events[-1][0] != "EXIT COMPLETE")
        )
        if before is None and not marker_exists and not daemon_may_be_resident and restore is None:
            print(f"[DONE] {CONFIG} is absent. No resident daemon is indicated.")
            return 0

        token = uuid4().hex
        # A stop request only needs the control settings. Disabling keeps the feature selections.
        source = before.data if before and args.disable_only else b""
        disabled = config_with_control(source, enabled=False, stop=not args.disable_only, token=token)
        save_snapshot(args.backup_root, "rollback", host, before,
                      control_token=token, requested_sha256=digest(disabled),
                      restore_sha256=digest(restore) if restore is not None else None)
        current = before
        if args.force_stale_pid and not args.disable_only:
            print(f"[RECOVER] Probing daemon liveness before clearing {DATA_DIR}/{PID_NAME} (--force-stale-pid)...")
            current, exited = wfm.probe_stale_pid(before, token, delete_timeout=args.timeout)
            print("[RECOVER] Live daemon exited cleanly." if exited else "[RECOVER] Confirmed stale daemon.pid removed.")
        else:
            if daemon_may_be_resident or args.disable_only:
                current = wfm.save_config(before, disabled)
                print(f"[VERIFIED] Disabled {CONFIG} SHA-256 {digest(disabled)}")
            if daemon_may_be_resident:
                kind = "DISABLED" if args.disable_only else "EXIT COMPLETE"
                print(f"[WAIT] Verifying {kind}. The applied game process may need to close first.")
                try:
                    wfm.wait_for_event(kind, token, args.timeout)
                except AcknowledgmentTimeout as exc:
                    raise ConsoleError(
                        f"{exc}. The disable request remains set. Close GTA VI then retry rollback, "
                        "or pass --force-stale-pid if the daemon is no longer running."
                    ) from exc
            if args.disable_only:
                if wfm.text(CONFIG) != current:
                    raise ConsoleError(f"{CONFIG} changed during the disable request")
                print("[DONE] Configuration disabled.")
                return 0
            deadline = time.monotonic() + args.timeout
            while PID_NAME in (wfm.names(DATA_DIR) or set()):
                if time.monotonic() >= deadline:
                    raise ConsoleError(
                        f"{DATA_DIR}/{PID_NAME} still present after rollback. "
                        "Pass --force-stale-pid to remove an orphaned PID file."
                    )
                time.sleep(0.2)

        if restore is not None:
            wfm.save_config(current, restore)
            print(f"[DONE] Restored {CONFIG} (SHA-256 {digest(restore)}).")
        elif current is not None:
            wfm.delete_config(current, args.timeout)
            print(f"[DONE] Verified removal of {CONFIG}.")
    except (ConsoleError, HTTPException, OSError, ValueError) as exc:
        print(f"[ERROR] {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
