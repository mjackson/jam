#!/usr/bin/env python3
"""Bump versions, update CHANGELOG.md, delete `.changes/*.md`, and commit.

Usage:
  python3 scripts/changes_version.py [--no-commit]
"""

from __future__ import annotations

from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from lib.changes import (  # noqa: E402
    PACKAGE_BLOOD_PATHS,
    VERSION_BLOOD_PATH,
    delete_change_files,
    format_validation_errors,
    generate_changelog_section,
    generate_commit_message,
    parse_change_files,
    update_changelog,
    update_package_blood_versions,
    update_package_json_version,
    update_source_version,
)


def main(argv: list[str]) -> int:
    skip_commit = "--no-commit" in argv

    result = parse_change_files()
    if not result["valid"]:
        print("Change file validation failed:\n", file=sys.stderr)
        print(format_validation_errors(result["errors"]), file=sys.stderr)
        return 1

    release = result["release"]
    if not release:
        print("No pending change files to version.")
        return 0

    next_version = release["nextVersion"]
    print(
        f"Preparing {release['packageName']} "
        f"{release['currentVersion']} -> {next_version}"
    )

    changelog_section = generate_changelog_section(release)
    update_package_json_version(next_version)
    print(f"  - Updated npm/package.json to {next_version}")

    update_package_blood_versions(next_version)
    print(f"  - Updated {', '.join(PACKAGE_BLOOD_PATHS)} to {next_version}")

    update_source_version(next_version)
    print(f"  - Updated {VERSION_BLOOD_PATH} to {next_version}")

    update_changelog(changelog_section)
    print("  - Updated CHANGELOG.md")

    removed = delete_change_files()
    suffix = "" if removed == 1 else "s"
    print(f"  - Deleted {removed} change file{suffix}")

    if skip_commit:
        print("\nSkipped git commit (--no-commit).")
        return 0

    commit_message = generate_commit_message(release)
    paths_to_stage = [
        "npm/package.json",
        *PACKAGE_BLOOD_PATHS,
        VERSION_BLOOD_PATH,
        "CHANGELOG.md",
    ]
    tracked_changes = subprocess.run(
        ["git", "ls-files", ".changes"],
        capture_output=True,
        text=True,
        check=True,
    ).stdout.strip()
    if Path(".changes").exists() or tracked_changes:
        paths_to_stage.append(".changes")
    subprocess.run(["git", "add", "-A", "--", *paths_to_stage], check=True)
    subprocess.run(["git", "commit", "-m", commit_message], check=True)
    print(f"\nCommitted release v{next_version}.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
