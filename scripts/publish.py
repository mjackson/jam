#!/usr/bin/env python3
"""Release helper invoked by `.github/workflows/publish.yml`.

Modes:
  --check          Inspect pending `.changes/`, GitHub release state, and npm
                   state, writing outputs to GITHUB_OUTPUT.
  --tag            Ensure git tag `v<version>` exists and points at the commit
                   that introduced `<version>` in `npm/package.json`.
  --release-notes  Write CHANGELOG.md release notes for `<version>` to stdout
                   (or to `--out <file>`).
"""

from __future__ import annotations

from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from lib.changes import (  # noqa: E402
    BASELINE_VERSIONS,
    PACKAGE_NAME,
    find_version_introduction_commit,
    get_changelog_entry,
    get_current_version,
    get_local_tag_target,
    get_remote_tag_target,
)
from lib.github import get_release_by_tag, is_npm_version_published  # noqa: E402


def _write_outputs(values: dict[str, str]) -> None:
    lines = [f"{k}={v}" for k, v in values.items()]
    for line in lines:
        print(line)
    output_path = os.environ.get("GITHUB_OUTPUT")
    if output_path:
        with open(output_path, "a", encoding="utf-8") as fh:
            fh.write("\n".join(lines) + "\n")


def _bool_str(value: bool) -> str:
    return "true" if value else "false"


def _has_pending_change_files() -> bool:
    changes_dir = Path.cwd() / ".changes"
    if not changes_dir.exists():
        return False
    if not changes_dir.is_dir():
        raise RuntimeError(".changes exists but is not a directory")
    return any(
        entry.name != "README.md" and entry.name.endswith(".md")
        for entry in changes_dir.iterdir()
    )


def _ensure_full_history() -> None:
    is_shallow = (
        subprocess.run(
            ["git", "rev-parse", "--is-shallow-repository"],
            capture_output=True,
            text=True,
            check=True,
        ).stdout.strip()
        == "true"
    )
    if is_shallow:
        sha = subprocess.run(
            ["git", "rev-parse", "HEAD"],
            capture_output=True,
            text=True,
            check=True,
        ).stdout.strip()
        subprocess.run(
            ["git", "fetch", "--no-tags", "--unshallow", "origin", sha], check=True
        )


def run_check() -> None:
    version = get_current_version()
    tag = f"v{version}"

    if version in BASELINE_VERSIONS:
        print(f"Version is {version} (baseline placeholder); skipping publish.")
        _write_outputs(
            {
                "version": version,
                "tag": tag,
                "target_sha": "",
                "has_change_files": _bool_str(_has_pending_change_files()),
                "should_release": "false",
                "should_publish_npm": "false",
            }
        )
        return

    if _has_pending_change_files():
        print(
            "Pending .changes/*.md files found; skipping publish until Release PR is merged."
        )
        _write_outputs(
            {
                "version": version,
                "tag": tag,
                "target_sha": "",
                "has_change_files": "true",
                "should_release": "false",
                "should_publish_npm": "false",
            }
        )
        return

    if not os.environ.get("GITHUB_TOKEN"):
        raise RuntimeError(
            "GITHUB_TOKEN environment variable is required for publish --check"
        )

    _ensure_full_history()
    target_sha = find_version_introduction_commit(version)
    if not target_sha:
        raise RuntimeError(
            f"Could not find commit introducing version {version} in npm/package.json"
        )

    with ThreadPoolExecutor(max_workers=2) as executor:
        rel_future = executor.submit(get_release_by_tag, tag)
        npm_future = executor.submit(is_npm_version_published, PACKAGE_NAME, version)
        existing_release = rel_future.result()
        npm_published = npm_future.result()

    should_release = existing_release is None
    should_publish_npm = not npm_published

    print(
        f"Release readiness for {PACKAGE_NAME}@{version} ({tag} @ {target_sha[:12]}): "
        f"github_release={'exists' if existing_release else 'missing'}, "
        f"npm={'published' if npm_published else 'unpublished'}"
    )

    _write_outputs(
        {
            "version": version,
            "tag": tag,
            "target_sha": target_sha,
            "has_change_files": "false",
            "should_release": _bool_str(should_release),
            "should_publish_npm": _bool_str(should_publish_npm),
        }
    )


def run_tag() -> None:
    version = get_current_version()
    tag = f"v{version}"

    _ensure_full_history()
    target_commit = find_version_introduction_commit(version)
    if not target_commit:
        raise RuntimeError(
            f"Could not find commit introducing version {version} in npm/package.json"
        )

    local_target = get_local_tag_target(tag)
    remote_target = get_remote_tag_target(tag)

    if local_target and local_target != target_commit:
        raise RuntimeError(
            f"Local tag {tag} points to {local_target[:12]} "
            f"instead of expected {target_commit[:12]}"
        )
    if remote_target and remote_target != target_commit:
        raise RuntimeError(
            f"Remote tag {tag} points to {remote_target[:12]} "
            f"instead of expected {target_commit[:12]}"
        )

    if remote_target == target_commit:
        print(f"Tag {tag} already exists on origin at {target_commit[:12]}.")
        return

    if not local_target:
        subprocess.run(
            ["git", "config", "user.name", "github-actions[bot]"], check=True
        )
        subprocess.run(
            [
                "git",
                "config",
                "user.email",
                "41898282+github-actions[bot]@users.noreply.github.com",
            ],
            check=True,
        )
        subprocess.run(["git", "tag", tag, target_commit], check=True)
        print(f"Created tag {tag} -> {target_commit[:12]}")

    subprocess.run(["git", "push", "origin", f"refs/tags/{tag}"], check=True)
    print(f"Pushed tag {tag} to origin.")


def run_release_notes(argv: list[str]) -> None:
    version = get_current_version()
    entry = get_changelog_entry(version)
    body = (entry["body"].strip() if entry and entry.get("body") else "") or f"Release v{version}"

    if "--out" in argv:
        out_idx = argv.index("--out")
        out_path = argv[out_idx + 1] if out_idx + 1 < len(argv) else ""
        if not out_path or out_path.startswith("-"):
            raise RuntimeError("Missing file path argument for --out")
        Path(out_path).write_text(body + "\n", encoding="utf-8")
        print(f"Wrote release notes for v{version} to {out_path}")
    else:
        sys.stdout.write(body + "\n")


def main(argv: list[str]) -> int:
    try:
        if "--check" in argv:
            run_check()
        elif "--tag" in argv:
            run_tag()
        elif "--release-notes" in argv:
            run_release_notes(argv)
        else:
            print(
                "Usage: python3 scripts/publish.py "
                "[--check | --tag | --release-notes [--out FILE]]",
                file=sys.stderr,
            )
            return 1
    except Exception as exc:
        print(str(exc), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
