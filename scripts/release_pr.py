#!/usr/bin/env python3
"""Open or update the release PR (`release-pr/main` -> `main`).

Usage:
  python3 scripts/release_pr.py [--preview]

Environment:
  GITHUB_TOKEN - Required unless `--preview` is passed.
"""

from __future__ import annotations

import argparse
import os
from pathlib import Path
import subprocess
import sys

_SCRIPTS_DIR = str(Path(__file__).resolve().parent)
if _SCRIPTS_DIR not in sys.path:
    sys.path.insert(0, _SCRIPTS_DIR)
from lib.changes import (  # noqa: E402
    PACKAGE_BLOOD_PATHS,
    VERSION_BLOOD_PATH,
    configure_git_bot,
    delete_change_files,
    format_validation_errors,
    generate_changelog_section,
    generate_commit_message,
    generate_pr_body,
    generate_pr_title,
    parse_change_files,
    update_changelog,
    update_package_blood_versions,
    update_package_json_version,
    update_source_version,
)
from lib.github import close_pr, create_pr, find_open_pr, update_pr  # noqa: E402

BASE_BRANCH = "main"
PR_BRANCH = "release-pr/main"


def _run(cmd: str, args: list[str]) -> None:
    print(f"$ {cmd} {' '.join(args)}")
    subprocess.run([cmd, *args], check=True)


def _git_output(args: list[str]) -> str | None:
    proc = subprocess.run(
        ["git", *args],
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        check=False,
    )
    if proc.returncode != 0:
        return None
    return proc.stdout.strip()


def _is_strict_ancestor(older_sha: str, newer_ref: str) -> bool:
    newer_sha = _git_output(["rev-parse", f"{newer_ref}^{{commit}}"])
    if not newer_sha or newer_sha == older_sha:
        return False
    proc = subprocess.run(
        ["git", "merge-base", "--is-ancestor", older_sha, newer_sha],
        capture_output=True,
        check=False,
    )
    return proc.returncode == 0


def _is_ancestor(older_sha: str, newer_ref: str) -> bool:
    proc = subprocess.run(
        ["git", "merge-base", "--is-ancestor", older_sha, newer_ref],
        capture_output=True,
        check=False,
    )
    return proc.returncode == 0


def _remote_branch_exists(branch: str) -> bool:
    proc = subprocess.run(
        ["git", "ls-remote", "--exit-code", "--heads", "origin", f"refs/heads/{branch}"],
        capture_output=True,
        text=True,
        check=False,
    )
    if proc.returncode == 0:
        return True
    if proc.returncode == 2:
        return False
    raise RuntimeError(
        f"git ls-remote failed for origin/{branch} ({proc.returncode}): {proc.stderr.strip()}"
    )


def _fetch_remote_refs() -> tuple[bool, bool]:
    """Fetch `origin/main` and (if present) `origin/release-pr/main`. Returns `(has_main, has_pr)`."""
    has_main = _remote_branch_exists(BASE_BRANCH)
    if has_main:
        _run(
            "git",
            [
                "fetch",
                "--no-tags",
                "origin",
                f"refs/heads/{BASE_BRANCH}:refs/remotes/origin/{BASE_BRANCH}",
            ],
        )
    has_pr = _remote_branch_exists(PR_BRANCH)
    if has_pr:
        _run(
            "git",
            [
                "fetch",
                "--no-tags",
                "origin",
                f"refs/heads/{PR_BRANCH}:refs/remotes/origin/{PR_BRANCH}",
            ],
        )
    return has_main, has_pr


def _remote_pr_parent(has_main: bool, has_pr: bool) -> str | None:
    """Return the single `main` parent of `origin/release-pr/main`, or `None` if malformed."""
    if not has_pr:
        return None
    remote_ref = f"refs/remotes/origin/{PR_BRANCH}"
    parents_line = _git_output(["rev-list", "--parents", "-n", "1", remote_ref])
    if not parents_line:
        return None
    parts = parents_line.split()
    if len(parts) != 2:
        return None
    parent = parts[1]
    # Only trust `parent` as a valid main base if it is actually on `origin/main`
    # (prevents a multi-commit `release-pr/main` from being misclassified as "newer").
    if has_main and not _is_ancestor(parent, f"refs/remotes/origin/{BASE_BRANCH}"):
        return None
    return parent


def _apply_and_stage_release(release: dict, changelog_section: str) -> str:
    next_version = release["nextVersion"]
    print(
        f"Preparing {release['packageName']} "
        f"{release['currentVersion']} -> {next_version}"
    )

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

    paths_to_stage = [
        "npm/package.json",
        *PACKAGE_BLOOD_PATHS,
        VERSION_BLOOD_PATH,
        "CHANGELOG.md",
    ]
    tracked_changes = _git_output(["ls-files", ".changes"]) or ""
    if Path(".changes").exists() or tracked_changes:
        paths_to_stage.append(".changes")
    _run("git", ["add", "-A", "--", *paths_to_stage])

    tree = _git_output(["write-tree"])
    if not tree:
        raise RuntimeError("Failed to compute staged git tree for release PR")
    return tree


def _remote_pr_matches(
    remote_parent: str | None, base_sha: str, tree_sha: str, commit_message: str
) -> bool:
    if remote_parent != base_sha:
        return False
    remote_ref = f"refs/remotes/origin/{PR_BRANCH}"
    remote_tree = _git_output(["rev-parse", f"{remote_ref}^{{tree}}"])
    remote_msg = _git_output(["log", "-1", "--format=%B", remote_ref])
    return (
        remote_tree == tree_sha
        and (remote_msg or "").strip() == commit_message.strip()
    )


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(
        description="Open or update the release PR (release-pr/main -> main).",
        allow_abbrev=False,
    )
    parser.add_argument(
        "--preview", action="store_true", help="Print the PR preview without pushing."
    )
    try:
        args = parser.parse_args(argv)
    except SystemExit as exc:
        return int(exc.code) if isinstance(exc.code, int) else 1
    preview = args.preview
    try:
        if preview:
            print("PREVIEW MODE\n")

        result = parse_change_files()
        if not result["valid"]:
            print("Change file validation failed:\n", file=sys.stderr)
            print(format_validation_errors(result["errors"]), file=sys.stderr)
            return 1

        release = result["release"]
        if not release:
            print("No pending changes to release.")
            if not preview and os.environ.get("GITHUB_TOKEN"):
                base_sha = _git_output(["rev-parse", "HEAD"])
                if not base_sha:
                    raise RuntimeError("Could not resolve current HEAD commit")
                has_main, has_pr = _fetch_remote_refs()
                if has_main and _is_strict_ancestor(base_sha, f"refs/remotes/origin/{BASE_BRANCH}"):
                    print(
                        f"HEAD ({base_sha[:12]}) is behind origin/{BASE_BRANCH}; "
                        "skipping stale PR close."
                    )
                    return 0
                remote_parent = _remote_pr_parent(has_main, has_pr)
                if remote_parent and _is_strict_ancestor(base_sha, remote_parent):
                    print(
                        f"Branch {PR_BRANCH} is already based on a newer commit "
                        f"({remote_parent[:12]}) than {base_sha[:12]}; skipping close."
                    )
                    return 0
                existing_pr = find_open_pr(PR_BRANCH, BASE_BRANCH)
                if existing_pr:
                    print(f"Closing stale release PR #{existing_pr['number']}...")
                    close_pr(
                        existing_pr["number"],
                        "Closing automatically — all change files have been removed or released.",
                    )
                    print(f"Closed PR: {existing_pr['html_url']}")
            return 0

        changelog_section = generate_changelog_section(release, heading_level=2)
        commit_message = generate_commit_message(release)
        pr_title = generate_pr_title(release)
        pr_body = generate_pr_body(release, changelog_section=changelog_section)

        if preview:
            print(f"Branch: {PR_BRANCH}")
            print(f"Title:  {pr_title}")
            print(f"Commit: {commit_message.splitlines()[0]}\n")
            print("─" * 60)
            print(pr_body)
            print("─" * 60)
            return 0

        if not os.environ.get("GITHUB_TOKEN"):
            print("GITHUB_TOKEN environment variable is required", file=sys.stderr)
            return 1

        base_sha = _git_output(["rev-parse", "HEAD"])
        if not base_sha:
            raise RuntimeError("Could not resolve current HEAD commit")

        # Check remote state BEFORE mutating the working tree or local branch.
        has_main, has_pr = _fetch_remote_refs()
        if has_main and _is_strict_ancestor(base_sha, f"refs/remotes/origin/{BASE_BRANCH}"):
            print(
                f"HEAD ({base_sha[:12]}) is behind origin/{BASE_BRANCH}; "
                "skipping stale release PR update."
            )
            return 0
        remote_parent = _remote_pr_parent(has_main, has_pr)
        if remote_parent and _is_strict_ancestor(base_sha, remote_parent):
            print(
                f"Branch {PR_BRANCH} is already based on a newer commit "
                f"({remote_parent[:12]}) than {base_sha[:12]}; skipping downgrade."
            )
            return 0

        configure_git_bot()
        _run("git", ["checkout", "-B", PR_BRANCH])
        mutated = True
        try:
            new_tree = _apply_and_stage_release(release, changelog_section)
            if has_pr and _remote_pr_matches(remote_parent, base_sha, new_tree, commit_message):
                print(
                    f"Branch {PR_BRANCH} is already up to date at {base_sha[:12]} "
                    f"(tree {new_tree[:12]}); skipping force-push."
                )
                _run("git", ["reset", "--hard", base_sha])
                mutated = False
            else:
                _run("git", ["commit", "-m", commit_message])
                mutated = False
                _run("git", ["push", "origin", PR_BRANCH, "--force"])
        except Exception:
            if mutated:
                subprocess.run(["git", "reset", "--hard", base_sha], check=False)
            raise

        existing_pr = find_open_pr(PR_BRANCH, BASE_BRANCH)
        if existing_pr:
            cur_title = existing_pr.get("title") or ""
            cur_body = (existing_pr.get("body") or "").strip()
            if cur_title == pr_title and cur_body == pr_body.strip():
                print(f"PR #{existing_pr['number']} metadata already up to date.")
            else:
                print(f"Updating existing PR #{existing_pr['number']}...")
                update_pr(existing_pr["number"], title=pr_title, body=pr_body)
                print(f"Updated PR: {existing_pr['html_url']}")
        else:
            print("Creating new release PR...")
            created = create_pr(
                title=pr_title,
                body=pr_body,
                head=PR_BRANCH,
                base=BASE_BRANCH,
            )
            print(f"Created PR #{created['number']}: {created['html_url']}")
    except Exception as exc:
        print(str(exc), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
