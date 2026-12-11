#!/usr/bin/env python3
"""Deploy the gfx-unlock configuration and launch its ELF on an authorized console."""

from __future__ import annotations

import argparse
from http.client import HTTPException
from pathlib import Path
import socket
import struct
import sys
from uuid import uuid4

from gfx_console import (
    BACKPORTS, CONFIG, DATA_DIR, LOG, MAX_TEXT_BYTES, PID_NAME, ROOT, TITLE_ID,
    ConsoleError, FileMgr, config_with_control, digest, endpoint_options, port_number, save_snapshot,
)


def load_elf(path: Path) -> bytes:
    raw = path.read_bytes()
    if len(raw) < 64 or raw[:7] != b"\x7fELF\x02\x01\x01":
        raise ConsoleError(f"Expected a little-endian ELF64 image: {path}")
    elf_type, machine, version, entry, phoff = struct.unpack_from("<HHIQQ", raw, 16)
    phsize, phnum = struct.unpack_from("<HH", raw, 54)
    if (elf_type not in (2, 3) or machine != 62 or version != 1 or phoff < 64 or
            phsize != 56 or not phnum or phoff + phsize * phnum > len(raw)):
        raise ConsoleError(f"Unexpected x86-64 ELF program header table: {path}")
    executable_entry = False
    for index in range(phnum):
        kind, flags, offset, address, _, filesz, memsz, _ = struct.unpack_from(
            "<IIQQQQQQ", raw, phoff + index * phsize)
        if kind == 1:
            if offset + filesz > len(raw) or filesz > memsz:
                raise ConsoleError(f"Invalid load segment {index} in {path}")
            if flags & 1 and address <= entry < address + filesz:
                executable_entry = True
    if not executable_entry or CONFIG.encode("ascii") + b"\0" not in raw:
        raise ConsoleError(f"ELF entry or embedded gfx-unlock config path missing in {path}")
    return raw


VALID_QUALITY_KEYS = {
    "reflectionquality", "globalilluminationquality", "alphashadowquality",
    "pomquality", "lightingquality", "ambientlightingquality", "grassshadows",
    "directionalshadowquality", "localshadowquality",
}
VALID_RT_QUALITY_KEYS = {"raytracedlocalshadows", "raytraceddirectionalshadows"}
VALID_BOOL_KEYS = {"raytracedlodlightshadows"}


def load_config(path: Path) -> tuple[bytes, bool]:
    data = path.read_bytes()
    if not data or len(data) > MAX_TEXT_BYTES or b"\0" in data:
        raise ConsoleError(f"Expected a bounded UTF-8 config file: {path}")
    lines = data.decode("utf-8-sig").splitlines()
    if len(lines) > 256:
        raise ConsoleError(f"Config exceeds daemon 256-line limit: {path}")
    keys = set()
    enabled = False
    for number, raw_line in enumerate(lines, 1):
        line = raw_line.split("#", 1)[0].split(";", 1)[0].strip()
        if not line:
            continue
        key, sep, value = line.partition("=")
        key = key.strip().casefold()
        val = value.strip()
        if not sep or not key or not val or key in keys:
            raise ConsoleError(f"Invalid or duplicate config setting at {path}:{number}")
        keys.add(key)
        val_cf = val.casefold()
        if key == "enabled":
            if val not in {"0", "1"}:
                raise ConsoleError(f"Expected enabled=0 or enabled=1 at {path}:{number}")
            enabled = val == "1"
        elif key == "unhook_and_exit":
            if val not in {"0", "1"}:
                raise ConsoleError(f"Expected unhook_and_exit=0 or 1 at {path}:{number}")
        elif key == "control_token":
            if len(val) != 32 or any(ch not in "0123456789abcdef" for ch in val):
                raise ConsoleError(f"Invalid control_token at {path}:{number}")
        elif key in VALID_QUALITY_KEYS:
            if val_cf not in {"stock", "low", "medium", "high", "0", "1", "2"}:
                raise ConsoleError(f"Invalid quality value {val!r} for {key} at {path}:{number}")
        elif key in VALID_RT_QUALITY_KEYS:
            if val_cf not in {"stock", "off", "low", "medium", "high", "0", "1", "2"}:
                raise ConsoleError(f"Invalid RT quality value {val!r} for {key} at {path}:{number}")
        elif key in VALID_BOOL_KEYS:
            if val_cf not in {"stock", "off", "on", "0", "1"}:
                raise ConsoleError(f"Invalid boolean value {val!r} for {key} at {path}:{number}")
        else:
            raise ConsoleError(f"Unknown config key {key!r} at {path}:{number}")
    if "enabled" not in keys:
        raise ConsoleError(f"Missing required enabled=0|1 key in {path}")
    return data, enabled


def send_elf(host: str, port: int, payload: bytes) -> None:
    # elfldr treats a connected socket as an upload, so there is no preliminary TCP probe.
    with socket.create_connection((host, port), timeout=10.0) as sock:
        sock.sendall(payload)
        sock.shutdown(socket.SHUT_WR)
        sock.settimeout(1.0)
        try:
            reply = sock.recv(4096)
        except TimeoutError:
            reply = b""
    if reply.strip():
        print(f"[ELFLDR] {reply.decode('utf-8', 'replace').strip()}")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    endpoint_options(parser)
    parser.add_argument("--elfldr-port", type=port_number, default=9021, help="elfldr TCP port")
    parser.add_argument("--elf", type=Path, default=ROOT / "build" / "gfx-unlock.elf")
    parser.add_argument("--config", type=Path, default=ROOT / "config.txt")
    parser.add_argument("--force-stale-pid", action="store_true",
                        help="Remove an orphaned daemon.pid left after a crash/SIGKILL or console reboot")
    args = parser.parse_args()
    host = str(args.host)

    try:
        elf = load_elf(args.elf)
        config, enabled = load_config(args.config)
        elf_hash = digest(elf)
        print(f"[LOCAL] {args.elf} ({len(elf):,} bytes, SHA-256 {elf_hash})")
        print(f"[LOCAL] {args.config} (SHA-256 {digest(config)})")
        if args.dry_run:
            print(f"[DRY-RUN] Check {BACKPORTS}/{TITLE_ID} and daemon marker via {host}:{args.web_port}.")
            print(f"[DRY-RUN] Snapshot {CONFIG} into {args.backup_root} before creating or saving it.")
            print(f"[DRY-RUN] Read back config with enabled={int(enabled)}, unhook_and_exit=0, and a fresh control token.")
            print(f"[DRY-RUN] Stream ELF once to {host}:{args.elfldr_port}, then verify matching READY in {LOG}.")
            print("[DRY-RUN] Local files verified. Network connections: 0.")
            return 0

        wfm = FileMgr(host, args.web_port)
        wfm.reject_overlay()
        before = wfm.text(CONFIG)
        if PID_NAME in (wfm.names(DATA_DIR) or set()):
            if args.force_stale_pid:
                print(f"[RECOVER] Probing daemon liveness before clearing {DATA_DIR}/{PID_NAME} (--force-stale-pid)...")
                probe_tok = uuid4().hex
                before, exited = wfm.probe_stale_pid(before, probe_tok, delete_timeout=args.timeout)
                print("[RECOVER] Live daemon exited cleanly." if exited else "[RECOVER] Confirmed stale daemon.pid removed.")
            else:
                raise ConsoleError(
                    f"{DATA_DIR}/{PID_NAME} exists. Complete rollback of the resident instance first, "
                    "or pass --force-stale-pid if the daemon exited uncleanly (SIGKILL/reboot)."
                )

        token = uuid4().hex
        desired = config_with_control(config, enabled=enabled, stop=False, token=token)
        save_snapshot(args.backup_root, "deploy", host, before, elf_sha256=elf_hash,
                      local_elf=str(args.elf.resolve()), local_config=str(args.config.resolve()),
                      requested_sha256=digest(desired), control_token=token)
        wfm.save_config(before, desired)
        print(f"[VERIFIED] {CONFIG} SHA-256 {digest(desired)}")
        send_elf(host, args.elfldr_port, elf)
        wfm.wait_for_event("READY", token, args.timeout)
        if not enabled:
            wfm.wait_for_event("DISABLED", token, args.timeout)
        accepted = wfm.text(CONFIG)
        if accepted is None or accepted.data != desired:
            raise ConsoleError(f"{CONFIG} changed during daemon startup")
        print("[DONE] Daemon accepted the configuration. Inspect payload.log for per-game application results.")
    except (ConsoleError, HTTPException, OSError, ValueError) as exc:
        print(f"[ERROR] {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
