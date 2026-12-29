#!/usr/bin/env python3
"""Preview the next version and CHANGELOG.md section from `.changes/`."""

from __future__ import annotations

from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from lib.changes import (  # noqa: E402
    format_validation_errors,
    generate_changelog_section,
    parse_change_files,
)


def main() -> int:
    result = parse_change_files()
    if not result["valid"]:
        print("Change file validation failed:\n", file=sys.stderr)
        print(format_validation_errors(result["errors"]), file=sys.stderr)
        return 1

    release = result["release"]
    if not release:
        print("No pending change files to release.")
        return 0

    print(
        f"Next release: {release['packageName']} "
        f"{release['currentVersion']} -> {release['nextVersion']} ({release['bump']})\n"
    )
    print("─" * 60)
    print(generate_changelog_section(release).rstrip())
    print("─" * 60)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
