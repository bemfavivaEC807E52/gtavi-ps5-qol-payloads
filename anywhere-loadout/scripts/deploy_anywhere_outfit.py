#!/usr/bin/env python3
"""Verify, install (Payload Manager manual entry), and live-launch anywhere-outfit.elf on PS5 Slim."""

from __future__ import annotations

import argparse
import hashlib
import json
import socket
import struct
import time
from pathlib import Path
from urllib.parse import urlencode
from urllib.request import Request, urlopen

ELF_PATH = Path(__file__).resolve().parent.parent / "build" / "anywhere-outfit.elf"
LOG_PATH = "/data/anywhere-outfit/payload.log"
PLDMGR_DIR = "/data/pldmgr/payloads/local/anywhere-outfit"
PLDMGR_ELF = f"{PLDMGR_DIR}/anywhere-outfit.elf"
PLDMGR_META = f"{PLDMGR_DIR}/meta.json"

SITE_A_PRE = bytes.fromhex("DC32396840E0248E9E99D5B1B5A7B6C1")
SITE_A_ORIG = bytes.fromhex("FBFF8B28A7B6E9B1B385E9E216C1")
SITE_A_PATCH = bytes.fromhex("FBFFE021A7B6E9B1B3857D9AB3C1")
SITE_A_POST = bytes.fromhex("8DE637AB2B038BADC6066DF6C2600E10AEB0")

SITE_B_PRE = bytes.fromhex("2C9538C3A7B693BF9498454C7C5EA7B6038B9D")
SITE_B_ORIG = bytes.fromhex("9571B5")
SITE_B_PATCH = bytes.fromhex("C606ED")
SITE_B_POST = bytes.fromhex("D73207038B9D3E5DAAB1B385B753DCC1038B3D7BE1589498DC32")

SITE_CD_PRE = bytes.fromhex("01D94F5E1FCD754ECEE80BB56919AADD0BD73208")
SITE_CD_ORIG = bytes.fromhex("DD0B")
SITE_CD_PATCH = bytes.fromhex("1A90")
SITE_CD_POST = bytes.fromhex("2C9577F1A7B67A08F6C2D405418FB017E05E67678594981FCD55")

SITE_E_PRE = bytes.fromhex("A67CDD0B8DE63195D7327C1A908DE67A089571E8")
SITE_E_ORIG = bytes.fromhex("20A6D0")
SITE_E_PATCH = bytes.fromhex("20A6E0")
SITE_E_POST = bytes.fromhex("F410C60685F410400FADC43E5D03DD0B68407C94E582801EC4")


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def verify_elf(elf_path: Path) -> bytes:
    raw = elf_path.read_bytes()
    if len(raw) < 16384 or raw[:4] != b"\x7fELF" or raw[4] != 2 or raw[5] != 1:
        raise ValueError(f"Invalid ELF64 image: {elf_path}")
    e_type, e_machine = struct.unpack_from("<HH", raw, 16)
    if e_type not in (2, 3) or e_machine != 62:
        raise ValueError(f"Unexpected ELF type/machine ({e_type}/{e_machine})")
    for label, blob in [
        ("SITE_A_PRE", SITE_A_PRE),
        ("SITE_A_ORIG", SITE_A_ORIG),
        ("SITE_A_PATCH", SITE_A_PATCH),
        ("SITE_A_POST", SITE_A_POST),
        ("SITE_B_PRE", SITE_B_PRE),
        ("SITE_B_ORIG", SITE_B_ORIG),
        ("SITE_B_PATCH", SITE_B_PATCH),
        ("SITE_B_POST", SITE_B_POST),
        ("SITE_CD_PRE", SITE_CD_PRE),
        ("SITE_CD_ORIG", SITE_CD_ORIG),
        ("SITE_CD_PATCH", SITE_CD_PATCH),
        ("SITE_CD_POST", SITE_CD_POST),
        ("SITE_E_PRE", SITE_E_PRE),
        ("SITE_E_ORIG", SITE_E_ORIG),
        ("SITE_E_PATCH", SITE_E_PATCH),
        ("SITE_E_POST", SITE_E_POST),
    ]:
        if blob not in raw:
            raise ValueError(f"Missing embedded {label} in {elf_path}")
    print(f"[OK] Verified {elf_path.name} ({len(raw)} B, SHA256={sha256_bytes(raw)})")
    return raw


def api_get(base: str, ep: str, params: dict) -> dict:
    url = f"{base}{ep}?{urlencode(params)}"
    with urlopen(url, timeout=15) as r:
        return json.loads(r.read().decode("utf-8"))


def post_form(base: str, ep: str, params: dict) -> dict:
    body = urlencode(params).encode("utf-8")
    req = Request(f"{base}{ep}", data=body, headers={"Content-Type": "application/x-www-form-urlencoded"}, method="POST")
    with urlopen(req, timeout=15) as r:
        return json.loads(r.read().decode("utf-8"))


def upload_binary(base: str, cwd: str, rel: str, payload: bytes) -> None:
    prep = post_form(
        base,
        "/api/upload/prepare",
        {"path": cwd, "src": rel, "total": len(payload), "count": 1, "rels": rel, "sizes": len(payload)},
    )
    tid = prep.get("task_id") or prep.get("id") or (prep.get("task") or {}).get("id")
    if tid is None:
        raise RuntimeError(f"upload/prepare failed for {cwd}/{rel}: {prep}")
    from urllib.parse import quote

    req = Request(
        f"{base}/api/upload-file",
        data=payload,
        headers={
            "Content-Type": "application/octet-stream",
            "X-WFM-Task-ID": str(tid),
            "X-WFM-Path": quote(cwd, safe=""),
            "X-WFM-Rel": quote(rel, safe=""),
            "X-WFM-Size": str(len(payload)),
            "X-WFM-Overwrite": "1",
        },
        method="POST",
    )
    with urlopen(req, timeout=20):
        pass
    api_get(base, "/api/upload/finish", {"task_id": tid})

    remote_path = f"{cwd}/{rel}"
    with urlopen(f"{base}/fs?{urlencode({'path': remote_path})}", timeout=15) as r:
        rb = r.read()
    if rb != payload:
        raise RuntimeError(f"Read-back SHA256 mismatch for {remote_path}")
    print(f"[OK] Installed {remote_path} ({len(rb)} B, SHA256={sha256_bytes(rb)})")


def install_pldmgr(base: str, elf_bytes: bytes) -> None:
    from datetime import datetime, timedelta, timezone

    try:
        api_get(base, "/api/mkdir", {"path": "/data/pldmgr/payloads/local", "name": "anywhere-outfit"})
    except Exception:
        pass
    upload_binary(base, PLDMGR_DIR, "anywhere-outfit.elf", elf_bytes)
    now_str = datetime.now(timezone(timedelta(hours=8))).strftime("%Y-%m-%dT%H:%M:%S+0800")
    meta = {
        "schema": 2,
        "kind": "local",
        "filename": "anywhere-outfit.elf",
        "installed_at": now_str,
        "origin": "local",
        "origin_detail": PLDMGR_ELF,
    }
    meta_bytes = (json.dumps(meta, ensure_ascii=False, indent=2) + "\n").encode("utf-8")
    upload_binary(base, PLDMGR_DIR, "meta.json", meta_bytes)


def send_elf(host: str, port: int, elf_bytes: bytes) -> None:
    with socket.create_connection((host, port), timeout=10.0) as sock:
        sock.sendall(elf_bytes)
        sock.shutdown(socket.SHUT_WR)
        sock.settimeout(2.0)
        try:
            while sock.recv(4096):
                pass
        except OSError:
            pass
    print(f"[OK] Sent {len(elf_bytes)} B to elfldr {host}:{port}")


def read_log(base: str) -> str:
    url = f"{base}/api/text?{urlencode({'path': LOG_PATH})}"
    with urlopen(url, timeout=8) as r:
        return r.read().decode("utf-8", "replace")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--host", default="192.168.1.100")
    ap.add_argument("--web-port", type=int, default=8888)
    ap.add_argument("--elf-port", type=int, default=9021)
    ap.add_argument("--skip-pldmgr", action="store_true")
    args = ap.parse_args()

    elf_bytes = verify_elf(ELF_PATH)
    base = f"http://{args.host}:{args.web_port}"

    if not args.skip_pldmgr:
        install_pldmgr(base, elf_bytes)

    prev_len = 0
    try:
        prev_len = len(read_log(base))
    except Exception:
        pass

    send_elf(args.host, args.elf_port, elf_bytes)

    print("[WAIT] Polling payload.log for live scan & patch result...")
    for _ in range(15):
        time.sleep(1.5)
        try:
            txt = read_log(base)
            delta = txt[prev_len:]
            if (
                "Active! (v3.0 Outfits+Guns)" in delta
                or "Already Active (v3.0)" in delta
                or "ERROR" in delta
                or "FATAL" in delta
            ):
                print("--- payload.log (new lines) ---")
                print(delta.strip())
                ok = ("Active! (v3.0 Outfits+Guns)" in delta or "Already Active (v3.0)" in delta) and "FATAL" not in delta
                return 0 if ok else 2
        except Exception:
            pass

    try:
        print("--- payload.log (latest) ---")
        print(read_log(base)[-2000:].strip())
    except Exception as e:
        print(f"[WARN] Could not read {LOG_PATH}: {e}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
