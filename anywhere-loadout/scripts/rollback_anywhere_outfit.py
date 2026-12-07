#!/usr/bin/env python3
"""One-click live RAM revert & daemon stop for Anywhere Outfit Swap v2.0.0."""

from __future__ import annotations

import argparse
import json
import time
from urllib.parse import urlencode
from urllib.request import Request, urlopen

CFG_PATH = "/data/anywhere-outfit/config.txt"
LOG_PATH = "/data/anywhere-outfit/payload.log"


def read_text(base: str, path: str) -> tuple[str, str]:
    url = f"{base}/api/text?{urlencode({'path': path})}"
    with urlopen(url, timeout=8) as r:
        return r.read().decode("utf-8", "replace"), r.headers.get("X-Text-Version") or ""


def save_text(base: str, path: str, content: str, ver: str) -> None:
    url = f"{base}/api/text/save?{urlencode({'path': path, 'version': ver})}"
    req = Request(url, data=content.encode("utf-8"), headers={"Content-Type": "text/plain; charset=utf-8"}, method="POST")
    with urlopen(req, timeout=8) as r:
        rep = json.loads(r.read().decode("utf-8"))
    if not rep.get("ok"):
        raise RuntimeError(f"Failed saving {path}: {rep}")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--host", default="192.168.1.100")
    ap.add_argument("--web-port", type=int, default=8888)
    args = ap.parse_args()
    base = f"http://{args.host}:{args.web_port}"

    _, ver = read_text(base, CFG_PATH)
    save_text(base, CFG_PATH, "revert=1\nnotify=1\n", ver)
    time.sleep(2.0)
    log_txt, _ = read_text(base, LOG_PATH)
    print(log_txt[-1500:].strip())
    _, ver2 = read_text(base, CFG_PATH)
    save_text(base, CFG_PATH, "revert=0\nnotify=1\n", ver2)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
