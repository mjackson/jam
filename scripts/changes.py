#!/usr/bin/env python3
"""Manage `.changes/` files, version bumps, and release PR verification.

Usage:
  python3 scripts/changes.py validate
  python3 scripts/changes.py preview
  python3 scripts/changes.py version [--no-commit]
  python3 scripts/changes.py verify-release-pr --base <sha>
"""

from __future__ import annotations

import json
from pathlib import Path
import re
import subprocess
import sys

_SCRIPTS_DIR = str(Path(__file__).resolve().parent)
if _SCRIPTS_DIR not in sys.path:
    sys.path.insert(0, _SCRIPTS_DIR)
from jam_lib.changes import (  # noqa: E402
    PACKAGE_BLOOD_PATHS,
    VERSION_BLOOD_PATH,
    delete_change_files,
    format_validation_errors,
    generate_changelog_section,
    generate_commit_message,
    get_current_version,
    parse_change_files,
    update_changelog,
    update_package_blood_versions,
    update_package_json_version,
    update_source_version,
)


def cmd_validate() -> int:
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


def cmd_preview() -> int:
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


def cmd_version(argv: list[str]) -> int:
    skip_commit = False
    for arg in argv:
        if arg == "--no-commit":
            skip_commit = True
        else:
            print(f"Unknown option for version: {arg}", file=sys.stderr)
            return 1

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


def cmd_verify_release_pr(argv: list[str]) -> int:
    base_sha = ""
    i = 0
    while i < len(argv):
        if argv[i] == "--base":
            if base_sha:
                print("Duplicate --base option", file=sys.stderr)
                return 1
            if i + 1 >= len(argv) or not argv[i + 1] or argv[i + 1].startswith("-"):
                print("Missing value for --base", file=sys.stderr)
                return 1
            base_sha = argv[i + 1]
            i += 2
        elif argv[i].startswith("--base="):
            if base_sha:
                print("Duplicate --base option", file=sys.stderr)
                return 1
            base_sha = argv[i].split("=", 1)[1]
            if not base_sha or base_sha.startswith("-"):
                print("Missing or invalid value for --base", file=sys.stderr)
                return 1
            i += 1
        else:
            print(f"Unknown option for verify-release-pr: {argv[i]}", file=sys.stderr)
            return 1

    if not base_sha:
        print("Usage: python3 scripts/changes.py verify-release-pr --base <sha>", file=sys.stderr)
        return 1

    version = get_current_version()

    def show_base(rel_path: str) -> str:
        return subprocess.check_output(
            ["git", "show", f"{base_sha}:{rel_path}"],
            text=True,
            encoding="utf-8",
        )

    # Verify npm/package.json only changed its version field.
    base_pkg = json.loads(show_base("npm/package.json"))
    head_pkg = json.loads(Path("npm/package.json").read_text(encoding="utf-8"))
    base_pkg["version"] = version
    if head_pkg != base_pkg:
        raise AssertionError("npm/package.json modified fields other than version")

    # Verify each packages/*/package.blood only changed its top-level version literal.
    pkg_ver_re = re.compile(r'^(\s*version:\s*)"[^"]+"', re.MULTILINE)
    for rel_path in PACKAGE_BLOOD_PATHS:
        base_text = show_base(rel_path)
        head_text = Path(rel_path).read_text(encoding="utf-8")
        expected = pkg_ver_re.sub(lambda m: f'{m.group(1)}"{version}"', base_text, count=1)
        if head_text != expected:
            raise AssertionError(f"{rel_path} modified content other than version")

    # Verify packages/cli/src/version.blood only changed the jam_version() literal.
    src_ver_re = re.compile(r'(pub fn jam_version\(\) -> str \{\s*)"[^"]+"(\s*\})')
    base_ver = show_base(VERSION_BLOOD_PATH)
    head_ver = Path(VERSION_BLOOD_PATH).read_text(encoding="utf-8")
    expected_ver = src_ver_re.sub(lambda m: f'{m.group(1)}"{version}"{m.group(2)}', base_ver, count=1)
    if head_ver != expected_ver:
        raise AssertionError(f"{VERSION_BLOOD_PATH} modified content other than version")

    print("Verified release PR version-only diffs and parity:", version)
    return 0


def main(argv: list[str]) -> int:
    if not argv:
        print(
            "Usage: python3 scripts/changes.py "
            "{validate | preview | version [--no-commit] | verify-release-pr --base <sha>}",
            file=sys.stderr,
        )
        return 1

    cmd, rest = argv[0], argv[1:]
    try:
        if cmd == "validate":
            if rest:
                print(f"Unexpected arguments for validate: {' '.join(rest)}", file=sys.stderr)
                return 1
            return cmd_validate()
        if cmd == "preview":
            if rest:
                print(f"Unexpected arguments for preview: {' '.join(rest)}", file=sys.stderr)
                return 1
            return cmd_preview()
        if cmd == "version":
            return cmd_version(rest)
        if cmd == "verify-release-pr":
            return cmd_verify_release_pr(rest)
        print(
            f"Unknown subcommand: {cmd}\n"
            "Usage: python3 scripts/changes.py "
            "{validate | preview | version [--no-commit] | verify-release-pr --base <sha>}",
            file=sys.stderr,
        )
        return 1
    except Exception as exc:
        print(str(exc), file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
