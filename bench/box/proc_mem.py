#!/usr/bin/python3 -I
"""Read Linux process-tree RSS and smaps_rollup metrics (Pss, Private_Dirty, Shared_Clean).

Because Jam zygote and worker processes set PR_SET_DUMPABLE=0 on Linux,
reading /proc/<worker_pid>/smaps_rollup as an unprivileged user fails with
EACCES. On benchbox hosts, this exact script is installed read-only at
/usr/local/bin/jam-proc-mem and invoked via /usr/bin/sudo strictly for
jamrun's own process trees.
"""

from __future__ import annotations

import errno
import json
import os
from pathlib import Path
import re
import subprocess
import sys
from typing import Any

_DIGITS_RE = re.compile(r"[0-9]+")
_POS_INT_RE = re.compile(r"[1-9][0-9]*")
_VMRSS_RE = re.compile(r"^VmRSS:\s+([0-9]+)\s+kB\b", re.MULTILINE)
_UID_LINE_RE = re.compile(r"^Uid:\s+([0-9]+)\s+([0-9]+)\s+([0-9]+)\s+([0-9]+)\b", re.MULTILINE)
_SMAPS_KEYS: tuple[tuple[str, str], ...] = (
    ("Pss", "pssKb"),
    ("Private_Dirty", "privateDirtyKb"),
    ("Shared_Clean", "sharedCleanKb"),
)
HELPER_PATH = Path("/usr/local/bin/jam-proc-mem")
SUDO_BIN = "/usr/bin/sudo"


def parse_status_rss_kb(text: str) -> int | None:
    match = _VMRSS_RE.search(text)
    return int(match.group(1)) if match else None


def parse_status_uids(text: str) -> tuple[int, int, int, int] | None:
    match = _UID_LINE_RE.search(text)
    if not match:
        return None
    return (
        int(match.group(1)),
        int(match.group(2)),
        int(match.group(3)),
        int(match.group(4)),
    )


def parse_smaps_rollup(text: str) -> dict[str, int] | None:
    out: dict[str, int] = {}
    for line in text.splitlines():
        key, sep, rest = line.partition(":")
        if not sep:
            continue
        for label, field in _SMAPS_KEYS:
            if key == label:
                parts = rest.strip().split()
                if (
                    len(parts) >= 2
                    and parts[1] == "kB"
                    and _DIGITS_RE.fullmatch(parts[0])
                ):
                    out[field] = int(parts[0])
                break
    if len(out) != len(_SMAPS_KEYS):
        return None
    return out


def _read_dir_file(dir_fd: int, filename: str) -> str:
    flags = os.O_RDONLY | getattr(os, "O_NOFOLLOW", 0) | getattr(os, "O_CLOEXEC", 0)
    fd = os.open(filename, flags, dir_fd=dir_fd)
    try:
        chunks: list[bytes] = []
        while True:
            chunk = os.read(fd, 65536)
            if not chunk:
                break
            chunks.append(chunk)
        return b"".join(chunks).decode("utf-8", errors="replace")
    finally:
        os.close(fd)


def _open_proc_dir(path: Path) -> int:
    flags = (
        os.O_RDONLY
        | getattr(os, "O_DIRECTORY", 0)
        | getattr(os, "O_NOFOLLOW", 0)
        | getattr(os, "O_CLOEXEC", 0)
    )
    return os.open(str(path), flags)


def _collect_children(proc_dir: Path) -> dict[int, list[int]]:
    children: dict[int, list[int]] = {}
    for entry in proc_dir.iterdir():
        name = entry.name
        if not _DIGITS_RE.fullmatch(name):
            continue
        try:
            stat_text = (entry / "stat").read_text(encoding="utf-8", errors="replace")
            rparen = stat_text.rfind(")")
            if rparen == -1:
                continue
            ppid = int(stat_text[rparen + 2 :].split(" ")[1])
            children.setdefault(ppid, []).append(int(name))
        except (OSError, ValueError, IndexError):
            continue
    return children


def _uids_all_match(uids: tuple[int, int, int, int] | None, require_uid: int) -> bool:
    return uids is not None and all(u == require_uid for u in uids)


def read_process_tree_direct(
    root_pid: int,
    *,
    require_uid: int | None = None,
    proc_dir: Path = Path("/proc"),
) -> dict[str, Any]:
    if type(root_pid) is not int or root_pid <= 0:
        raise ValueError(f"invalid root pid: {root_pid!r}")

    if require_uid is not None:
        root_fd = _open_proc_dir(proc_dir / str(root_pid))
        try:
            root_status = _read_dir_file(root_fd, "status")
        finally:
            os.close(root_fd)
        root_uids = parse_status_uids(root_status)
        if not _uids_all_match(root_uids, require_uid):
            raise PermissionError(
                f"pid {root_pid} uids {root_uids} do not all match {require_uid}"
            )

    children = _collect_children(proc_dir)
    seen: set[int] = set()
    stack = [root_pid]
    total_rss_kb = 0
    total_pss_kb = 0
    total_private_dirty_kb = 0
    total_shared_clean_kb = 0
    smaps_readable = 0
    smaps_total = 0
    smaps_permission_denied = False
    smaps_missing = False
    found_root = False
    process_count = 0

    while stack:
        cur = stack.pop()
        if cur in seen:
            continue
        seen.add(cur)

        cur_fd: int | None = None
        try:
            cur_fd = _open_proc_dir(proc_dir / str(cur))
            status_text = _read_dir_file(cur_fd, "status")
            if require_uid is not None and not _uids_all_match(
                parse_status_uids(status_text), require_uid
            ):
                continue
            rss_kb = parse_status_rss_kb(status_text)
            if rss_kb is not None:
                if cur == root_pid:
                    found_root = True
                total_rss_kb += rss_kb
                process_count += 1
                smaps_total += 1
                try:
                    rollup_text = _read_dir_file(cur_fd, "smaps_rollup")
                except OSError as exc:
                    if exc.errno in (errno.EACCES, errno.EPERM):
                        smaps_permission_denied = True
                    elif exc.errno in (errno.ENOENT, errno.ESRCH):
                        smaps_missing = True
                else:
                    parsed = parse_smaps_rollup(rollup_text)
                    if parsed is not None:
                        total_pss_kb += parsed["pssKb"]
                        total_private_dirty_kb += parsed["privateDirtyKb"]
                        total_shared_clean_kb += parsed["sharedCleanKb"]
                        smaps_readable += 1
        except OSError:
            pass
        finally:
            if cur_fd is not None:
                os.close(cur_fd)

        kids = children.get(cur)
        if kids:
            stack.extend(kids)

    complete_smaps = (
        found_root and smaps_total > 0 and smaps_readable == smaps_total
    )
    return {
        "foundRoot": found_root,
        "processCount": process_count if found_root else 0,
        "rssKb": total_rss_kb if found_root else 0,
        "pssKb": total_pss_kb if complete_smaps else None,
        "privateDirtyKb": total_private_dirty_kb if complete_smaps else None,
        "sharedCleanKb": total_shared_clean_kb if complete_smaps else None,
        "smapsReadable": smaps_readable if found_root else 0,
        "smapsTotal": smaps_total if found_root else 0,
        "smapsPermissionDenied": smaps_permission_denied,
        "smapsMissing": smaps_missing,
        "helperError": None,
    }


def _valid_helper_payload(payload: Any) -> bool:
    if not isinstance(payload, dict):
        return False
    if payload.get("foundRoot") is not True:
        return False
    if payload.get("smapsPermissionDenied") is not False:
        return False
    smaps_total = payload.get("smapsTotal")
    smaps_readable = payload.get("smapsReadable")
    return (
        type(payload.get("rssKb")) is int
        and payload["rssKb"] > 0
        and type(payload.get("pssKb")) is int
        and payload["pssKb"] > 0
        and type(payload.get("privateDirtyKb")) is int
        and payload["privateDirtyKb"] >= 0
        and type(payload.get("sharedCleanKb")) is int
        and payload["sharedCleanKb"] >= 0
        and type(payload.get("processCount")) is int
        and payload["processCount"] > 0
        and type(smaps_total) is int
        and smaps_total > 0
        and smaps_readable == smaps_total
    )


def process_tree_memory_kb(
    root_pid: int,
    *,
    helper_path: Path = HELPER_PATH,
    sudo_bin: str = SUDO_BIN,
    proc_dir: Path = Path("/proc"),
) -> dict[str, Any]:
    direct = read_process_tree_direct(root_pid, proc_dir=proc_dir)
    if (
        direct["foundRoot"]
        and direct["pssKb"] is None
        and direct["smapsPermissionDenied"]
        and helper_path.is_file()
        and os.access(helper_path, os.X_OK)
    ):
        try:
            proc = subprocess.run(
                [sudo_bin, "-n", str(helper_path), str(root_pid)],
                stdin=subprocess.DEVNULL,
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                text=True,
                timeout=10.0,
                check=False,
            )
            if proc.returncode == 0:
                payload = json.loads(proc.stdout)
                if _valid_helper_payload(payload):
                    return payload
                direct["helperError"] = "invalid helper payload"
            else:
                err_tail = (proc.stderr or "").strip()[:200]
                direct["helperError"] = f"rc={proc.returncode}: {err_tail}"
        except (OSError, subprocess.SubprocessError, json.JSONDecodeError) as exc:
            direct["helperError"] = str(exc)[:200]
    return direct


def main(argv: list[str]) -> int:
    if len(argv) != 1 or not _POS_INT_RE.fullmatch(argv[0]):
        print("usage: jam-proc-mem <pid>", file=sys.stderr)
        return 2
    pid = int(argv[0])
    require_uid: int | None = None
    if os.geteuid() == 0:
        import pwd

        try:
            require_uid = pwd.getpwnam("jamrun").pw_uid
        except KeyError:
            print("jam-proc-mem: jamrun user not found", file=sys.stderr)
            return 1
    try:
        result = read_process_tree_direct(pid, require_uid=require_uid)
    except PermissionError as exc:
        print(f"jam-proc-mem: {exc}", file=sys.stderr)
        return 1
    except OSError as exc:
        print(f"jam-proc-mem: pid {pid} failed: {exc}", file=sys.stderr)
        return 1
    print(json.dumps(result))
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
