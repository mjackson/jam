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
    configure_git_bot,
    format_validation_errors,
    generate_commit_message,
    generate_pr_body,
    generate_pr_title,
    parse_change_files,
)
from lib.github import close_pr, create_pr, find_open_pr, update_pr  # noqa: E402

BASE_BRANCH = "main"
PR_BRANCH = "release-pr/main"


def _run(cmd: str, args: list[str]) -> None:
    print(f"$ {cmd} {' '.join(args)}")
    subprocess.run([cmd, *args], check=True)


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
                existing_pr = find_open_pr(PR_BRANCH, BASE_BRANCH)
                if existing_pr:
                    print(f"Closing stale release PR #{existing_pr['number']}...")
                    close_pr(
                        existing_pr["number"],
                        "Closing automatically — all change files have been removed or released.",
                    )
                    print(f"Closed PR: {existing_pr['html_url']}")
            return 0

        commit_message = generate_commit_message(release)
        pr_title = generate_pr_title(release)
        pr_body = generate_pr_body(release)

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

        changes_script = str(Path(__file__).resolve().parent / "changes.py")
        configure_git_bot()
        _run("git", ["checkout", "-B", PR_BRANCH])
        _run(sys.executable, [changes_script, "version"])
        _run("git", ["push", "origin", PR_BRANCH, "--force"])

        existing_pr = find_open_pr(PR_BRANCH, BASE_BRANCH)
        if existing_pr:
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
