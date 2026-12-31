#!/usr/bin/env python3
"""Manage `.changes/` files, version bumps, and release PR verification.

Usage:
  python3 scripts/changes.py validate
  python3 scripts/changes.py preview
  python3 scripts/changes.py version [--no-commit]
  python3 scripts/changes.py verify-release-pr --base <sha>
"""

from __future__ import annotations

import argparse
import json
from pathlib import Path
import subprocess
import sys

_SCRIPTS_DIR = str(Path(__file__).resolve().parent)
if _SCRIPTS_DIR not in sys.path:
    sys.path.insert(0, _SCRIPTS_DIR)
from lib.changes import (  # noqa: E402
    BASELINE_VERSIONS,
    PACKAGE_BLOOD_PATHS,
    PKG_VERSION_RE,
    SRC_VERSION_RE,
    VERSION_BLOOD_PATH,
    _DEP_SPLIT_RE,
    delete_change_files,
    format_validation_errors,
    generate_changelog_section,
    generate_commit_message,
    get_changelog_entry,
    get_current_version,
    parse_change_files,
    parse_semver,
    update_changelog,
    update_package_blood_versions,
    update_package_json_version,
    update_source_version,
)


def _load_valid_release() -> tuple[bool, dict | None]:
    result = parse_change_files()
    if not result["valid"]:
        print("Change file validation failed:\n", file=sys.stderr)
        print(format_validation_errors(result["errors"]), file=sys.stderr)
        return False, None
    return True, result["release"]


def cmd_validate() -> int:
    ok, release = _load_valid_release()
    if not ok:
        return 1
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
    ok, release = _load_valid_release()
    if not ok:
        return 1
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


def cmd_version(skip_commit: bool) -> int:
    ok, release = _load_valid_release()
    if not ok:
        return 1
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


def cmd_verify_release_pr(base_sha: str) -> int:
    if not base_sha or base_sha.startswith("-"):
        raise ValueError(f"Invalid --base value: {base_sha!r}")

    version = get_current_version()

    def show_base(rel_path: str) -> str:
        return subprocess.check_output(
            ["git", "show", f"{base_sha}:{rel_path}"],
            text=True,
            encoding="utf-8",
        )

    # Verify npm/package.json only changed its version field and strictly bumped past base.
    base_pkg = json.loads(show_base("npm/package.json"))
    head_pkg = json.loads(Path("npm/package.json").read_text(encoding="utf-8"))
    base_version = str(base_pkg["version"])
    if version in BASELINE_VERSIONS:
        raise AssertionError(f"Release PR version {version!r} must not be a baseline version")
    if parse_semver(version) <= parse_semver(base_version):
        raise AssertionError(
            f"Release PR version {version} must be strictly greater than base {base_version}"
        )
    base_pkg["version"] = version
    if head_pkg != base_pkg:
        raise AssertionError("npm/package.json modified fields other than version")

    # Verify each packages/*/package.blood only changed its top-level version literal.
    for rel_path in PACKAGE_BLOOD_PATHS:
        base_text = show_base(rel_path)
        head_text = Path(rel_path).read_text(encoding="utf-8")
        split_match = _DEP_SPLIT_RE.search(base_text)
        if split_match is None:
            header, rest = base_text, ""
        else:
            header, rest = base_text[: split_match.start()], base_text[split_match.start() :]
        expected = PKG_VERSION_RE.sub(lambda m: f'{m.group(1)}"{version}"', header, count=1) + rest
        if head_text != expected:
            raise AssertionError(f"{rel_path} modified content other than version")

    # Verify packages/cli/src/version.blood only changed the jam_version() literal.
    base_ver = show_base(VERSION_BLOOD_PATH)
    head_ver = Path(VERSION_BLOOD_PATH).read_text(encoding="utf-8")
    expected_ver = SRC_VERSION_RE.sub(
        lambda m: f'{m.group(1)}"{version}"{m.group(3)}', base_ver, count=1
    )
    if head_ver != expected_ver:
        raise AssertionError(f"{VERSION_BLOOD_PATH} modified content other than version")

    # Verify all pending `.changes/*.md` files were consumed and CHANGELOG.md has an entry.
    changes_dir = Path(".changes")
    if changes_dir.is_dir():
        remaining = sorted(
            p.name for p in changes_dir.iterdir() if p.name != "README.md" and p.name.endswith(".md")
        )
        if remaining:
            raise AssertionError(
                f"Release PR left unconsumed change files in .changes/: {', '.join(remaining)}"
            )
    changelog_entry = get_changelog_entry(version)
    if not changelog_entry or not changelog_entry.get("body", "").strip():
        raise AssertionError(f"CHANGELOG.md is missing a non-empty section for v{version}")

    print("Verified release PR version-only diffs, changelog, and parity:", version)
    return 0


class _SingleValueAction(argparse.Action):
    def __call__(self, parser, namespace, values, option_string=None):
        if getattr(namespace, self.dest, None) is not None:
            parser.error(f"duplicate option: {option_string}")
        setattr(namespace, self.dest, values)


def _build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Manage .changes/ files, version bumps, and release PR checks.",
        allow_abbrev=False,
    )
    sub = parser.add_subparsers(dest="command", required=True)
    sub.add_parser("validate", help="Validate pending change files.", allow_abbrev=False)
    sub.add_parser(
        "preview", help="Preview the next version and changelog section.", allow_abbrev=False
    )
    ver_p = sub.add_parser(
        "version", help="Bump versions, update changelog, and commit.", allow_abbrev=False
    )
    ver_p.add_argument("--no-commit", action="store_true", help="Skip git commit.")
    verify_p = sub.add_parser(
        "verify-release-pr",
        help="Verify a release PR only modifies version literals.",
        allow_abbrev=False,
    )
    verify_p.add_argument(
        "--base",
        required=True,
        action=_SingleValueAction,
        help="Base commit SHA to diff against.",
    )
    return parser


def main(argv: list[str]) -> int:
    try:
        args = _build_parser().parse_args(argv)
    except SystemExit as exc:
        return int(exc.code) if isinstance(exc.code, int) else 1

    try:
        if args.command == "validate":
            return cmd_validate()
        if args.command == "preview":
            return cmd_preview()
        if args.command == "version":
            return cmd_version(args.no_commit)
        if args.command == "verify-release-pr":
            return cmd_verify_release_pr(args.base)
    except Exception as exc:
        print(str(exc), file=sys.stderr)
        return 1
    return 1


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
