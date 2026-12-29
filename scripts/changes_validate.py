#!/usr/bin/env python3
"""Validate change files in `.changes/`."""

from __future__ import annotations

from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from lib.changes import format_validation_errors, parse_change_files  # noqa: E402


def main() -> int:
    result = parse_change_files()
    if not result["valid"]:
        print("Change file validation failed:\n", file=sys.stderr)
        print(format_validation_errors(result["errors"]), file=sys.stderr)
        return 1

    release = result["release"]
    if not release:
        print("No pending change files found.")
        return 0

    count = len(release["changes"])
    suffix = "" if count == 1 else "s"
    print(
        f"Valid: {count} change file{suffix} "
        f"({release['currentVersion']} -> {release['nextVersion']})"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
