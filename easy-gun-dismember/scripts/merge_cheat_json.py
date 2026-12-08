#!/usr/bin/env python3
"""Install, merge, or remove Easy Gun Dismemberment & Headshot for PS5Upload / GoldHEN cheat JSON."""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import sys
from urllib.parse import quote, urlencode
from urllib.request import Request, urlopen

HERE = Path(__file__).resolve().parent
CHEATS_DIR = HERE.parent / "cheats"
STANDALONE_PATH = CHEATS_DIR / "PPSA38500_01.002.001_easy-gun-dismember.json"
ENTRY_PATH = CHEATS_DIR / "easy_gun_dismember_entry.json"
REMOTE_DIR = "/data/ps5upload/cheats/json"


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def memory_ranges(mod: dict) -> list[tuple[int, int]]:
    out = []
    for item in mod.get("memory", []):
        va = int(item["offset"], 16)
        out.append((va, va + len(item["on"]) // 2))
    return out


def is_same_mod(candidate: dict, entry: dict) -> bool:
    return candidate.get("memory") == entry.get("memory") or candidate.get("name") == entry.get("name")


def merge_into_manifest(manifest_bytes: bytes, entry: dict, *, remove: bool = False) -> bytes:
    data = json.loads(manifest_bytes.decode("utf-8"))
    if data.get("id") != "PPSA38500" or data.get("version") != "01.002.001":
        raise ValueError(f"Unsupported manifest target: id={data.get('id')!r}, version={data.get('version')!r}")
    mods = data.get("mods")
    if not isinstance(mods, list):
        raise ValueError("Manifest is missing a 'mods' array")

    if remove:
        kept = [m for m in mods if not is_same_mod(m, entry)]
        if len(kept) == len(mods):
            raise ValueError("Easy Gun Dismemberment entry was not found in the target manifest")
        data["mods"] = kept
        return (json.dumps(data, ensure_ascii=False, indent=2) + "\n").encode("utf-8")

    entry_ranges = memory_ranges(entry)
    for idx, existing in enumerate(mods):
        if is_same_mod(existing, entry):
            raise ValueError(f"Mod already present at index {idx} ({existing.get('name')!r})")
        for oa, ob in memory_ranges(existing):
            for a, b in entry_ranges:
                if a < ob and oa < b:
                    raise ValueError(
                        f"Address overlap with existing mod[{idx}] ({existing.get('name')!r}): "
                        f"{a:08X}..{b:08X} vs {oa:08X}..{ob:08X}"
                    )

    data["mods"] = [*mods, entry]
    return (json.dumps(data, ensure_ascii=False, indent=2) + "\n").encode("utf-8")


def upload_ps5(base: str, remote_name: str, payload: bytes) -> None:
    size = len(payload)
    form = urlencode(
        {"path": REMOTE_DIR, "src": remote_name, "total": size, "count": 1, "rels": remote_name, "sizes": size}
    ).encode("ascii")
    prep_req = Request(
        f"{base}/api/upload/prepare",
        data=form,
        headers={"Content-Type": "application/x-www-form-urlencoded"},
        method="POST",
    )
    with urlopen(prep_req, timeout=15) as resp:
        prep = json.load(resp)
    task_id = prep.get("task_id") or prep.get("id") or (prep.get("task") or {}).get("id")
    if not task_id:
        raise RuntimeError(f"PS5Upload did not return a task ID: {prep!r}")

    up_req = Request(
        f"{base}/api/upload-file",
        data=payload,
        headers={
            "Content-Type": "application/octet-stream",
            "X-WFM-Task-ID": str(task_id),
            "X-WFM-Path": quote(REMOTE_DIR, safe=""),
            "X-WFM-Rel": quote(remote_name, safe=""),
            "X-WFM-Size": str(size),
            "X-WFM-Overwrite": "1",
        },
        method="POST",
    )
    with urlopen(up_req, timeout=20):
        pass
    with urlopen(f"{base}/api/upload/finish?{urlencode({'task_id': task_id})}", timeout=15):
        pass

    remote_path = f"{REMOTE_DIR}/{remote_name}"
    with urlopen(f"{base}/fs?{urlencode({'path': remote_path})}", timeout=15) as resp:
        observed = resp.read()
    if observed != payload:
        raise RuntimeError(f"Read-back SHA-256 mismatch for {remote_path}")
    print(f"[OK] Uploaded & verified {remote_path} ({size} B, SHA-256 {sha256_bytes(observed)})")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    sub = ap.add_subparsers(dest="cmd", required=True)

    p_local = sub.add_parser("merge-local", help="Append or remove the mod in a local PPSA38500 cheat JSON file")
    p_local.add_argument("target", type=Path, help="Path to an existing PPSA38500_01.002.001_*.json file")
    p_local.add_argument("--output", type=Path, help="Write to a separate output path instead of modifying in-place")
    p_local.add_argument("--remove", action="store_true", help="Remove the mod instead of appending it")

    p_push = sub.add_parser("push-standalone", help="Upload standalone PPSA38500_01.002.001_easy-gun-dismember.json via PS5Upload")
    p_push.add_argument("--host", required=True, help="PS5 LAN IP address")
    p_push.add_argument("--web-port", type=int, default=8888, help="PS5Upload web port (default: 8888)")

    args = ap.parse_args()

    try:
        if args.cmd == "merge-local":
            entry = json.loads(ENTRY_PATH.read_text(encoding="utf-8"))
            orig = args.target.read_bytes()
            updated = merge_into_manifest(orig, entry, remove=args.remove)
            out_path = args.output or args.target
            if out_path == args.target:
                backup = args.target.with_suffix(args.target.suffix + ".bak")
                if not backup.exists():
                    backup.write_bytes(orig)
                    print(f"[OK] Saved backup: {backup} (SHA-256 {sha256_bytes(orig)})")
            out_path.write_bytes(updated)
            action = "Removed from" if args.remove else "Merged into"
            print(f"[OK] {action} {out_path} ({len(updated)} B, SHA-256 {sha256_bytes(updated)})")
            return 0

        if args.cmd == "push-standalone":
            payload = STANDALONE_PATH.read_bytes()
            upload_ps5(f"http://{args.host}:{args.web_port}", STANDALONE_PATH.name, payload)
            return 0
    except Exception as exc:
        print(f"[ERROR] {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
