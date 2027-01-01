#!/usr/bin/env python3
"""Fetch a minimal pinned sparse checkout of upstream tc39/test262.

Pinned to a verified commit under `.cache/test262/` for running differential
AOT conformance suites (`QuickJS-NG == AOT(--opt=none) == AOT(-O3)`).
"""

from __future__ import annotations

import argparse
from pathlib import Path
import shutil
import stat
import subprocess
import sys

REPO_ROOT = Path(__file__).resolve().parent.parent
TEST262_DIR = REPO_ROOT / ".cache" / "test262"
TEST262_REV = "3bdf15a6e251c469fea90cc613486b84272785a7"
TEST262_URL = "https://github.com/tc39/test262.git"

SENTINEL_FILES: tuple[str, ...] = (
    "harness/assert.js",
    "harness/sta.js",
    "test/language/expressions/addition/S11.6.1_A1.js",
    "test/built-ins/Temporal/prop-desc.js",
    "test/intl402/default-locale-is-supported.js",
)

SPARSE_PATHS: tuple[str, ...] = (
    "harness",
    "test/language/expressions",
    "test/language/statements",
    "test/language/types",
    "test/language/literals",
    "test/language/function-code",
    "test/language/eval-code",
    "test/language/module-code",
    "test/language/block-scope",
    "test/language/destructuring",
    "test/language/arrow-function",
    "test/built-ins/Temporal",
    "test/intl402",
)


def _clear_readonly(func, path, _exc) -> None:
    Path(path).chmod(stat.S_IWRITE | stat.S_IREAD)
    func(path)


def _git(*args: str, cwd: Path | None = None) -> None:
    subprocess.run(
        ["git", *args],
        cwd=str(cwd) if cwd is not None else None,
        check=True,
    )


def _is_at_pinned_rev(target: Path) -> bool:
    if not (target / ".git").exists():
        return False
    proc = subprocess.run(
        ["git", "rev-parse", "HEAD"],
        cwd=str(target),
        capture_output=True,
        text=True,
        check=False,
    )
    return proc.returncode == 0 and proc.stdout.strip() == TEST262_REV


def _is_ready(target: Path) -> bool:
    if not _is_at_pinned_rev(target):
        return False
    return all((target / rel).is_file() for rel in SENTINEL_FILES)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--check",
        action="store_true",
        help="verify pinned .cache/test262 checkout without downloading",
    )
    args = parser.parse_args()

    if args.check:
        if _is_ready(TEST262_DIR):
            print(f"test262: ready at {TEST262_DIR} ({TEST262_REV[:12]})")
            return 0
        print(f"test262: missing or not at pinned rev {TEST262_REV[:12]}")
        return 1

    if TEST262_DIR.is_symlink():
        if _is_ready(TEST262_DIR):
            print(f"test262: ready via symlink at {TEST262_DIR} ({TEST262_REV[:12]})")
            return 0
        print(
            f"test262: {TEST262_DIR} is a symlink and is missing pinned rev {TEST262_REV[:12]} "
            "or required sentinel files; refusing to mutate or delete symlink target",
            file=sys.stderr,
        )
        return 1

    if _is_ready(TEST262_DIR):
        print(f"test262: already pinned at {TEST262_DIR} ({TEST262_REV[:12]})")
        return 0

    if _is_at_pinned_rev(TEST262_DIR):
        proc = subprocess.run(
            ["git", "sparse-checkout", "init", "--cone"],
            cwd=str(TEST262_DIR),
            check=False,
        )
        if proc.returncode == 0:
            proc = subprocess.run(
                ["git", "sparse-checkout", "set", *SPARSE_PATHS],
                cwd=str(TEST262_DIR),
                check=False,
            )
        if proc.returncode == 0:
            proc = subprocess.run(
                ["git", "checkout", "--detach", TEST262_REV],
                cwd=str(TEST262_DIR),
                check=False,
            )
        if proc.returncode == 0 and _is_ready(TEST262_DIR):
            print(f"test262: upgraded sparse checkout at {TEST262_DIR} ({TEST262_REV[:12]})")
            return 0
        print(
            f"test262: failed to upgrade existing sparse checkout at {TEST262_DIR}; "
            "refusing to delete it automatically",
            file=sys.stderr,
        )
        return 1

    if TEST262_DIR.exists():
        if sys.version_info >= (3, 12):
            shutil.rmtree(TEST262_DIR, onexc=_clear_readonly)
        else:
            shutil.rmtree(TEST262_DIR, onerror=_clear_readonly)
    TEST262_DIR.parent.mkdir(parents=True, exist_ok=True)

    _git("init", str(TEST262_DIR))
    _git("remote", "add", "origin", TEST262_URL, cwd=TEST262_DIR)
    _git("sparse-checkout", "init", "--cone", cwd=TEST262_DIR)
    _git("sparse-checkout", "set", *SPARSE_PATHS, cwd=TEST262_DIR)
    _git("fetch", "--depth", "1", "origin", TEST262_REV, cwd=TEST262_DIR)
    _git("checkout", "--detach", "FETCH_HEAD", cwd=TEST262_DIR)

    if not _is_ready(TEST262_DIR):
        print("test262: checkout completed but sentinel files missing", file=sys.stderr)
        return 1
    print(f"test262: ready at {TEST262_DIR} ({TEST262_REV[:12]})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
