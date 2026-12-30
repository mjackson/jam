#!/usr/bin/env python3
"""Fetch a minimal sparse checkout of upstream nodejs/node tests.

Pinned to the Active LTS release recorded in `tools/node_compat/pin.json`
and checked out under `.cache/node-tests/`.
"""

from __future__ import annotations

import json
import os
from pathlib import Path
import shutil
import stat
import subprocess

REPO_ROOT = Path(__file__).resolve().parent.parent
PIN_PATH = REPO_ROOT / "tools" / "node_compat" / "pin.json"
MANIFEST_PATH = REPO_ROOT / "tools" / "node_compat" / "manifest.json"
NODE_TESTS_DIR = REPO_ROOT / ".cache" / "node-tests"
NODE_REPO_URL = "https://github.com/nodejs/node.git"

DEFAULT_PREFIXES: tuple[str, ...] = (
    "test/parallel/test-assert",
    "test/parallel/test-buffer-",
    "test/parallel/test-event-emitter-",
    "test/parallel/test-events-",
    "test/parallel/test-path",
    "test/parallel/test-process-",
    "test/parallel/test-timers-",
    "test/parallel/test-util-",
)

SENTINEL_FILES: tuple[str, ...] = (
    "test/parallel/test-buffer-compare.js",
    "test/parallel/test-event-emitter-once.js",
    "test/parallel/test-util-format.js",
)


def _load_pin() -> dict[str, str]:
    data = json.loads(PIN_PATH.read_text(encoding="utf-8"))
    if not isinstance(data, dict) or not data.get("rev") or not data.get("tag"):
        raise ValueError(f"Invalid pin file: {PIN_PATH}")
    return {
        "track": str(data.get("track", "active-lts")),
        "version": str(data.get("version", "")),
        "lts": str(data.get("lts", "")),
        "tag": str(data["tag"]),
        "rev": str(data["rev"]),
    }


def _load_tracked_prefixes() -> list[str]:
    if not MANIFEST_PATH.is_file():
        return list(DEFAULT_PREFIXES)
    data = json.loads(MANIFEST_PATH.read_text(encoding="utf-8"))
    prefixes: list[str] = []
    seen: set[str] = set()
    for suite in data.get("suites", []):
        for prefix in suite.get("tracked_prefixes", []):
            if isinstance(prefix, str) and prefix and prefix not in seen:
                seen.add(prefix)
                prefixes.append(prefix)
    return prefixes if prefixes else list(DEFAULT_PREFIXES)


def _sparse_patterns(prefixes: list[str]) -> list[str]:
    return [f"/{p.lstrip('/')}*" for p in prefixes]


def _is_at_pinned_rev(checkout_dir: Path, rev: str, patterns: list[str]) -> bool:
    if not all((checkout_dir / rel).is_file() for rel in SENTINEL_FILES):
        return False
    sparse_file = checkout_dir / ".git" / "info" / "sparse-checkout"
    if not sparse_file.is_file():
        return False
    existing_patterns = {
        line.strip()
        for line in sparse_file.read_text(encoding="utf-8").splitlines()
        if line.strip() and not line.strip().startswith("#")
    }
    if not all(p in existing_patterns for p in patterns):
        return False
    proc = subprocess.run(
        ["git", "-C", str(checkout_dir), "rev-parse", "HEAD"],
        capture_output=True,
        text=True,
        check=False,
    )
    return proc.returncode == 0 and proc.stdout.strip() == rev


def _remove_path(path: Path) -> None:
    """Remove a file, symlink, or directory tree (including read-only entries)."""
    if path.is_symlink() or path.is_file():
        path.unlink()
        return
    if not path.exists():
        return

    def _on_error(func, failed_path: str, _exc_info) -> None:
        parent = os.path.dirname(failed_path)
        if parent:
            try:
                os.chmod(parent, os.stat(parent).st_mode | stat.S_IRWXU)
            except OSError:
                pass
        try:
            mode = os.lstat(failed_path).st_mode
            if stat.S_ISDIR(mode):
                os.chmod(failed_path, mode | stat.S_IRWXU)
            elif not stat.S_ISLNK(mode):
                os.chmod(failed_path, mode | stat.S_IRUSR | stat.S_IWUSR)
        except OSError:
            pass
        func(failed_path)

    shutil.rmtree(path, onerror=_on_error)


def main() -> int:
    pin = _load_pin()
    rev = pin["rev"]
    tag = pin["tag"]
    prefixes = _load_tracked_prefixes()
    patterns = _sparse_patterns(prefixes)

    if _is_at_pinned_rev(NODE_TESTS_DIR, rev, patterns):
        print(f"setup-node-tests: already at pinned {tag} ({rev})")
        return 0

    _remove_path(NODE_TESTS_DIR)
    NODE_TESTS_DIR.parent.mkdir(parents=True, exist_ok=True)

    commands = [
        ["git", "init", "-q", str(NODE_TESTS_DIR)],
        ["git", "-C", str(NODE_TESTS_DIR), "remote", "add", "origin", NODE_REPO_URL],
        ["git", "-C", str(NODE_TESTS_DIR), "config", "core.sparseCheckout", "true"],
        [
            "git",
            "-C",
            str(NODE_TESTS_DIR),
            "sparse-checkout",
            "set",
            "--no-cone",
            *patterns,
        ],
        [
            "git",
            "-C",
            str(NODE_TESTS_DIR),
            "fetch",
            "-q",
            "--depth=1",
            "--filter=blob:none",
            "origin",
            rev,
        ],
        ["git", "-C", str(NODE_TESTS_DIR), "checkout", "-q", "FETCH_HEAD"],
    ]
    try:
        for cmd in commands:
            subprocess.run(cmd, check=True)
    except subprocess.CalledProcessError as exc:
        return exc.returncode or 1

    print(f"setup-node-tests: checked out pinned {tag} ({rev})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
