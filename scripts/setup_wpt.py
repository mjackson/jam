#!/usr/bin/env python3
"""Fetch a minimal sparse checkout of upstream web-platform-tests (WPT).

Pinned to the verified commit under `.cache/wpt/` for running WPT suites.
"""

from __future__ import annotations

import os
from pathlib import Path
import shutil
import stat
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
    "streams/readable-streams/general.any.js",
    "FileAPI/blob/Blob-constructor.any.js",
    "xhr/formdata/constructor.any.js",
    "fetch/api/abort/request.any.js",
    "fetch/api/basic/scheme-about.any.js",
    "fetch/api/headers/headers-basic.any.js",
    "fetch/api/redirect/redirect-schemes.any.js",
    "fetch/api/request/request-headers.any.js",
    "fetch/api/response/response-init-001.any.js",
    "hr-time/monotonic-clock.any.js",
    "urlpattern/urlpattern.any.js",
    "compression/compression-stream.any.js",
    "eventsource/eventsource-prototype.any.js",
    "websockets/Create-valid-url.any.js",
    "service-workers/cache-storage/cache-storage.https.any.js",
    "webmessaging/MessageEvent.any.js",
    "user-timing/mark.any.js",
    "performance-timeline/po-observe.any.js",
    "html/webappapis/scripting/reporterror.any.js",
    "html/webappapis/scripting/events/event-handler-processing-algorithm-error/workerglobalscope-runtime-error.worker.js",
    "html/webappapis/scripting/processing-model-2/unhandled-promise-rejections/support/promise-rejection-events.js",
)

SPARSE_PATHS: tuple[str, ...] = (
    "resources",
    "common",
    "compression",
    "console",
    "dom/abort",
    "dom/events",
    "encoding",
    "eventsource",
    "fetch/api/abort",
    "fetch/api/basic",
    "fetch/api/headers",
    "fetch/api/redirect",
    "fetch/api/request",
    "fetch/api/response",
    "fetch/api/resources",
    "fetch/data-urls/resources",
    "FileAPI",
    "hr-time",
    "html/webappapis/atob",
    "html/webappapis/microtask-queuing",
    "html/webappapis/scripting",
    "html/webappapis/structured-clone",
    "html/webappapis/timers",
    "interfaces",
    "performance-timeline",
    "service-workers/cache-storage",
    "streams",
    "url",
    "urlpattern",
    "user-timing",
    "WebCryptoAPI",
    "webidl",
    "webmessaging",
    "websockets",
    "xhr",
)


def _git_head_matches(wpt_dir: Path, rev: str) -> bool:
    if not (wpt_dir / ".git").exists():
        return False
    proc = subprocess.run(
        ["git", "-C", str(wpt_dir), "rev-parse", "HEAD"],
        capture_output=True,
        text=True,
        check=False,
    )
    return proc.returncode == 0 and proc.stdout.strip() == rev


def _is_at_pinned_rev(wpt_dir: Path, rev: str) -> bool:
    if not all((wpt_dir / rel).is_file() for rel in SENTINEL_FILES):
        return False
    return _git_head_matches(wpt_dir, rev)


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
    if _is_at_pinned_rev(WPT_DIR, WPT_REV):
        print(f"setup-wpt: already at pinned revision {WPT_REV}")
        return 0

    if not WPT_DIR.is_symlink() and _git_head_matches(WPT_DIR, WPT_REV):
        proc = subprocess.run(
            ["git", "-C", str(WPT_DIR), "sparse-checkout", "set", "--cone", *SPARSE_PATHS],
            check=False,
        )
        if proc.returncode == 0 and _is_at_pinned_rev(WPT_DIR, WPT_REV):
            print(f"setup-wpt: updated sparse checkout at pinned revision {WPT_REV}")
            return 0

    _remove_path(WPT_DIR)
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
    try:
        for cmd in commands:
            subprocess.run(cmd, check=True)
    except subprocess.CalledProcessError as exc:
        return exc.returncode or 1

    print(f"setup-wpt: checked out pinned WPT revision {WPT_REV}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
