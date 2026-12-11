"""Shared, scoped console transport for the gfx-unlock package."""

from __future__ import annotations

from argparse import ArgumentTypeError
from contextlib import closing
from dataclasses import dataclass
from datetime import datetime, timezone
from hashlib import sha256
from http.client import HTTPConnection
from ipaddress import IPv4Address
import json
from math import isfinite
from pathlib import Path
import re
import time
from urllib.parse import urlencode


ROOT = Path(__file__).resolve().parent.parent
DATA_DIR = "/data/gfx-unlock"
CONFIG = f"{DATA_DIR}/config.txt"
LOG = f"{DATA_DIR}/payload.log"
LOG_PREV = f"{DATA_DIR}/payload.prev.log"
PID_NAME = "daemon.pid"
BACKPORTS = "/data/homebrew/backports"
TITLE_ID = "PPSA38500"
DEFAULT_HOST = "192.168.137.220"
MAX_TEXT_BYTES = 512 * 1024
BACKUP_NAME = "config.txt.before"
EVENT = re.compile(rb"(?:^|[ \t])GFX_UNLOCK (READY|DISABLED|EXIT COMPLETE) token=([0-9a-f]{32})[ \t\r]*$", re.M)
CONTROL_KEYS = {b"enabled", b"unhook_and_exit", b"control_token"}


class ConsoleError(RuntimeError):
    pass


class AcknowledgmentTimeout(ConsoleError):
    pass


class FileMgrError(ConsoleError):
    def __init__(self, status: int, path: str, detail: bytes) -> None:
        super().__init__(f"web-file-mgr returned HTTP {status} for {path}: "
                         f"{detail[:250].decode('utf-8', 'replace').strip()}")
        self.status = status


@dataclass(frozen=True)
class RemoteText:
    data: bytes
    version: str | None


class FileMgr:
    def __init__(self, host: str, port: int, timeout: float = 5.0) -> None:
        self.host = host
        self.port = port
        self.timeout = timeout

    def request(self, endpoint: str, params: dict[str, str] | None = None, *,
                method: str = "GET", body: bytes | None = None,
                content_type: str | None = None) -> RemoteText:
        path = f"{endpoint}?{urlencode(params)}" if params else endpoint
        headers = {"Content-Type": content_type} if content_type else {}
        with closing(HTTPConnection(self.host, self.port, timeout=self.timeout)) as conn:
            conn.request(method, path, body, headers)
            with conn.getresponse() as response:
                if not 200 <= response.status < 300:
                    raise FileMgrError(response.status, path, response.read(512))
                data = response.read(MAX_TEXT_BYTES + 1)
                if len(data) > MAX_TEXT_BYTES:
                    raise ConsoleError(f"web-file-mgr reply exceeds {MAX_TEXT_BYTES} bytes for {path}")
                return RemoteText(data, response.getheader("X-Text-Version"))

    def api(self, endpoint: str, params: dict[str, str] | None = None, **kwargs) -> dict:
        reply = json.loads(self.request(endpoint, params, **kwargs).data)
        if not isinstance(reply, dict) or reply.get("ok") is not True:
            raise ConsoleError(f"web-file-mgr rejected {endpoint}: {reply!r}")
        return reply

    def names(self, path: str) -> set[str] | None:
        try:
            entries = self.api("/api/list", {"path": path}).get("entries")
        except FileMgrError as exc:
            if exc.status != 404:
                raise
            return None
        if not isinstance(entries, list) or any(
            not isinstance(entry, dict) or not isinstance(entry.get("name"), str) for entry in entries
        ):
            raise ConsoleError(f"Invalid directory listing for {path}")
        return {entry["name"] for entry in entries}

    def text(self, path: str) -> RemoteText | None:
        try:
            return self.request("/api/text", {"path": path})
        except FileMgrError as exc:
            if exc.status != 404:
                raise
            return None

    def reject_overlay(self) -> None:
        names = self.names(BACKPORTS)
        if names is not None:
            if TITLE_ID.casefold() in {name.casefold() for name in names}:
                raise ConsoleError(f"ShadowMountPlus overlay present at {BACKPORTS}/{TITLE_ID} (SIGBUS RVA 0x7358195)")
            return
        homebrew = self.names("/data/homebrew")
        if homebrew is not None and "backports" not in homebrew:
            return
        data = self.names("/data")
        if homebrew is None and data is not None and "homebrew" not in data:
            return
        raise ConsoleError(f"Could not verify absence of overlay at {BACKPORTS}/{TITLE_ID}")

    def save_config(self, before: RemoteText | None, data: bytes) -> RemoteText:
        if before is None:
            if self.names(DATA_DIR) is None:
                self.api("/api/mkdir", {"path": "/data", "name": "gfx-unlock"}, method="POST")
            created = self.api("/api/text/create", {"path": DATA_DIR, "name": "config.txt"}, method="POST")
            before = self.text(CONFIG)
            if before is None or before.data or before.version != str(created.get("version")):
                raise ConsoleError(f"{CONFIG} changed immediately after creation")
        if not before.version:
            raise ConsoleError(f"web-file-mgr did not supply X-Text-Version for {CONFIG}")
        if data != before.data:
            self.api("/api/text/save", {"path": CONFIG, "version": before.version},
                     method="POST", body=data, content_type="text/plain; charset=utf-8")
        saved = self.text(CONFIG)
        if saved is None or saved.data != data or not saved.version:
            raise ConsoleError(f"Read-back mismatch after saving {CONFIG}")
        return saved

    def delete_config(self, expected: RemoteText, timeout: float) -> None:
        # The file-manager delete API takes a path, without a version parameter.
        if self.text(CONFIG) != expected:
            raise ConsoleError(f"{CONFIG} changed during rollback")
        reply = self.api("/api/delete", method="POST", body=urlencode({"paths": CONFIG}).encode("ascii"),
                         content_type="application/x-www-form-urlencoded")
        task_id = reply.get("task_id")
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            current = self.text(CONFIG)
            if current is None:
                return
            if current != expected:
                raise ConsoleError(f"{CONFIG} changed while file-manager deletion was in progress")
            if task_id is not None:
                tasks = self.api("/api/tasks", method="POST").get("tasks", [])
                for task in tasks:
                    if str(task.get("id")) == str(task_id) and task.get("state") in {"failed", "canceled", "cancelled"}:
                        raise ConsoleError(f"Deleting {CONFIG} failed: {task!r}")
            time.sleep(0.2)
        raise ConsoleError(f"Timed out verifying deletion of {CONFIG}")

    def delete_path(self, remote_path: str, timeout: float) -> None:
        reply = self.api("/api/delete", method="POST", body=urlencode({"paths": remote_path}).encode("ascii"),
                         content_type="application/x-www-form-urlencoded")
        task_id = reply.get("task_id")
        deadline = time.monotonic() + timeout
        parent = remote_path.rsplit("/", 1)[0] or "/"
        name = remote_path.rsplit("/", 1)[-1]
        while time.monotonic() < deadline:
            names = self.names(parent)
            if names is None or name not in names:
                return
            if task_id is not None:
                tasks = self.api("/api/tasks", method="POST").get("tasks", [])
                for task in tasks:
                    if str(task.get("id")) == str(task_id) and task.get("state") in {"failed", "canceled", "cancelled"}:
                        raise ConsoleError(f"Deleting {remote_path} failed: {task!r}")
            time.sleep(0.2)
        raise ConsoleError(f"Timed out verifying deletion of {remote_path}")

    def log_bytes(self) -> bytes:
        prev = self.text(LOG_PREV)
        cur = self.text(LOG)
        return (prev.data if prev is not None else b"") + (cur.data if cur is not None else b"")

    def events(self) -> list[tuple[str, str]]:
        raw = self.log_bytes()
        if not raw:
            return []
        return [(kind.decode("ascii"), token.decode("ascii")) for kind, token in EVENT.findall(raw)]

    def probe_stale_pid(self, before: RemoteText | None, probe_token: str,
                        probe_wait: float = 1.5, delete_timeout: float = 10.0) -> tuple[RemoteText, bool]:
        """Verify no live daemon responds before removing an orphaned daemon.pid.

        Returns (current_config_after_probe, daemon_exited_cleanly).
        Raises ConsoleError if a live daemon responds without exiting (e.g. GTA VI still open).
        """
        log_before = self.log_bytes()
        probe_cfg = config_with_control(b"", enabled=False, stop=True, token=probe_token)
        current = self.save_config(before, probe_cfg)
        deadline = time.monotonic() + probe_wait
        saw_activity = False
        while time.monotonic() < deadline:
            log_now = self.log_bytes()
            token_kinds = [k for k, t in self.events() if t == probe_token]
            if "EXIT COMPLETE" in token_kinds:
                pid_deadline = time.monotonic() + delete_timeout
                while PID_NAME in (self.names(DATA_DIR) or set()):
                    if time.monotonic() >= pid_deadline:
                        break
                    time.sleep(0.2)
                return current, True
            if log_now != log_before or token_kinds:
                saw_activity = True
            time.sleep(0.2)
        if saw_activity:
            raise ConsoleError(
                f"Live daemon responded in {LOG} during --force-stale-pid probe without exiting "
                "(GTA VI may still be open). Refusing to delete daemon.pid; close GTA VI and run rollback."
            )
        if PID_NAME in (self.names(DATA_DIR) or set()):
            self.delete_path(f"{DATA_DIR}/{PID_NAME}", delete_timeout)
        return current, False

    def wait_for_event(self, kind: str, token: str, timeout: float) -> None:
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            events = self.events()
            token_kinds = [ev_kind for ev_kind, ev_token in events if ev_token == token]
            if kind in token_kinds:
                if kind == "EXIT COMPLETE" or "EXIT COMPLETE" not in token_kinds:
                    print(f"[VERIFIED] GFX_UNLOCK {kind} token={token}")
                    return
                raise ConsoleError(f"Daemon exited unexpectedly while awaiting {kind} for token={token}")
            time.sleep(0.2)
        raise AcknowledgmentTimeout(f"Timed out waiting for GFX_UNLOCK {kind} token={token} in {LOG}")


def config_with_control(source: bytes, *, enabled: bool, stop: bool, token: str) -> bytes:
    source = source.removeprefix(b"\xef\xbb\xbf")
    kept = [line for line in source.splitlines(keepends=True)
            if line.partition(b"=")[0].strip().lower() not in CONTROL_KEYS]
    body = b"".join(kept)
    separator = b"\r\n" if b"\r\n" in source else b"\n"
    controls = [f"enabled={int(enabled)}", f"unhook_and_exit={int(stop)}", f"control_token={token}"]
    tail = separator.join(value.encode("ascii") for value in controls) + separator
    if body and not body.endswith((b"\r", b"\n")):
        body += separator
    return body + tail


def digest(data: bytes) -> str:
    return sha256(data).hexdigest()


def port_number(value: str) -> int:
    port = int(value)
    if not 1 <= port <= 65535:
        raise ArgumentTypeError("port must be in 1..65535")
    return port


def seconds(value: str) -> float:
    duration = float(value)
    if not isfinite(duration) or duration <= 0:
        raise ArgumentTypeError("timeout must be a positive number of seconds")
    return duration


def endpoint_options(parser) -> None:
    parser.add_argument("--host", type=IPv4Address, default=DEFAULT_HOST, help="PS5 IPv4 address")
    parser.add_argument("--web-port", type=port_number, default=8888, help="web-file-mgr HTTP port")
    parser.add_argument("--timeout", type=seconds, default=15.0, help="Daemon acknowledgment timeout in seconds")
    parser.add_argument("--backup-root", type=Path, default=ROOT / "backups", help="Local snapshot directory")
    parser.add_argument("--dry-run", action="store_true", help="Validate and print the plan locally")


def save_snapshot(root: Path, command: str, host: str, before: RemoteText | None,
                  **metadata) -> Path:
    now = datetime.now(timezone.utc)
    directory = root / f"{command}-{now:%Y%m%dT%H%M%S.%fZ}"
    directory.mkdir(parents=True, exist_ok=False)
    backup = None
    if before is not None:
        (directory / BACKUP_NAME).write_bytes(before.data)
        backup = {"file": BACKUP_NAME, "sha256": digest(before.data), "bytes": len(before.data)}
    manifest = directory / "manifest.json"
    document = {
        "schema": 1, "command": command, "timestamp_utc": now.isoformat(), "host": host,
        "remote_path": CONFIG, "before": backup, **metadata,
    }
    manifest.write_text(json.dumps(document, indent=2) + "\n", encoding="utf-8")
    print(f"[BACKUP] {manifest}")
    return manifest


def load_snapshot(manifest: Path, host: str) -> bytes | None:
    if manifest.is_dir():
        manifest = manifest / "manifest.json"
    document = json.loads(manifest.read_text(encoding="utf-8"))
    if (not isinstance(document, dict) or document.get("schema") != 1 or
            document.get("remote_path") != CONFIG or document.get("host") != host or "before" not in document):
        raise ConsoleError(f"Backup manifest does not match {host}:{CONFIG}: {manifest}")
    before = document["before"]
    if before is None:
        return None
    if not isinstance(before, dict) or before.get("file") != BACKUP_NAME:
        raise ConsoleError(f"Invalid snapshot filename in {manifest}")
    data = (manifest.parent / BACKUP_NAME).read_bytes()
    if len(data) != before.get("bytes") or digest(data) != before.get("sha256"):
        raise ConsoleError(f"Backup SHA-256 or size mismatch in {manifest}")
    return data
