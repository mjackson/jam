#!/usr/bin/env python3
"""Fetch a minimal sparse checkout of upstream web-platform-tests (WPT).

Pinned to the verified commit under `.cache/wpt/` for running WPT suites.
"""

from __future__ import annotations

from pathlib import Path
import shutil
import subprocess

WPT_DIR = Path(".cache/wpt")
WPT_REV = "b9c850702a053dab89273929bccb65037bc7d3ba"
WPT_URL = "https://github.com/web-platform-tests/wpt.git"

SENTINEL_FILES: tuple[str, ...] = (
    "resources/testharness.js",
    "resources/webidl2/lib/webidl2.js",
    "interfaces/webidl.idl",
    "webidl/ecmascript-binding/es-exceptions/DOMException-constants.any.js",
    "url/resources/toascii.json",
    "fetch/data-urls/resources/base64.json",
    "WebCryptoAPI/getRandomValues.any.js",
    "html/webappapis/structured-clone/structured-clone-battery-of-tests.js",
    "dom/abort/timeout.any.js",
)

SPARSE_PATHS: tuple[str, ...] = (
    "resources",
    "common",
    "console",
    "dom/abort",
    "dom/events",
    "encoding",
    "fetch/data-urls/resources",
    "html/webappapis/atob",
    "html/webappapis/microtask-queuing",
    "html/webappapis/structured-clone",
    "html/webappapis/timers",
    "interfaces",
    "url",
    "WebCryptoAPI",
    "webidl",
)


def _is_at_pinned_rev(wpt_dir: Path, rev: str) -> bool:
    if not all((wpt_dir / rel).is_file() for rel in SENTINEL_FILES):
        return False
    proc = subprocess.run(
        ["git", "-C", str(wpt_dir), "rev-parse", "HEAD"],
        capture_output=True,
        text=True,
        check=False,
    )
    return proc.returncode == 0 and proc.stdout.strip() == rev


def main() -> int:
    if _is_at_pinned_rev(WPT_DIR, WPT_REV):
        print(f"setup-wpt: already at pinned revision {WPT_REV}")
        return 0

    shutil.rmtree(WPT_DIR, ignore_errors=True)
    WPT_DIR.parent.mkdir(parents=True, exist_ok=True)

    commands = [
        ["git", "init", "-q", str(WPT_DIR)],
        ["git", "-C", str(WPT_DIR), "remote", "add", "origin", WPT_URL],
        ["git", "-C", str(WPT_DIR), "config", "core.sparseCheckout", "true"],
        ["git", "-C", str(WPT_DIR), "sparse-checkout", "set", "--cone", *SPARSE_PATHS],
        [
            "git",
            "-C",
            str(WPT_DIR),
            "fetch",
            "-q",
            "--depth=1",
            "--filter=blob:none",
            "origin",
            WPT_REV,
        ],
        ["git", "-C", str(WPT_DIR), "checkout", "-q", "FETCH_HEAD"],
    ]
    for cmd in commands:
        subprocess.run(cmd, check=True)

    print(f"setup-wpt: checked out pinned WPT revision {WPT_REV}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
