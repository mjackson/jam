"""Shared helpers for `.changes/` validation, version bumping, changelog, and git tags."""

from __future__ import annotations

import json
import os
from pathlib import Path
import re
import subprocess
from typing import Any

BUMP_TYPES: tuple[str, ...] = ("major", "minor", "patch")
PACKAGE_NAME = "jam"

# Legacy `jam` versions 0.1.0-0.11.1 already exist on npm. The Blood runtime
# starts at baseline 0.11.1 so the first published release cuts cleanly as 0.12.0.
BASELINE_VERSIONS: frozenset[str] = frozenset({"0.0.0", "0.11.1"})

PACKAGE_BLOOD_PATHS: tuple[str, ...] = (
    "packages/web/package.blood",
    "packages/ts/package.blood",
    "packages/compiler/package.blood",
    "packages/runtime/package.blood",
    "packages/cli/package.blood",
)

VERSION_BLOOD_PATH = "packages/cli/src/version.blood"

SECTION_TITLES: dict[str, str] = {
    "major": "Major Changes",
    "minor": "Minor Changes",
    "patch": "Patch Changes",
}

_SEMVER_RE = re.compile(r"([0-9]+)\.([0-9]+)\.([0-9]+)")
_DEP_SPLIT_RE = re.compile(r"\b(?:deps|test_deps|ffi)\s*:")
_PKG_VERSION_RE = re.compile(r'^\s*version:\s*"([^"]+)"', re.MULTILINE)
_PKG_VERSION_SUB_RE = re.compile(r'^(\s*version:\s*)"[^"]+"', re.MULTILINE)
_SRC_VERSION_RE = re.compile(r'pub fn jam_version\(\) -> str \{\s*"([^"]+)"\s*\}')
_SRC_VERSION_SUB_RE = re.compile(r'(pub fn jam_version\(\) -> str \{\s*)"[^"]+"(\s*\})')
_LEADING_EMPHASIS_RE = re.compile(r"^[*_]+")
_BACKTICK_FENCE_RE = re.compile(r"^ {0,3}(`{3,})[^`]*$")
_TILDE_FENCE_RE = re.compile(r"^ {0,3}(~{3,})")
_INVALID_HEADING_RE = re.compile(r"^(#{1,3}|#{7,})\s+", re.MULTILINE)
_PR_PAREN_RE = re.compile(r"\(#([0-9]+)\)\s*\Z")
_PR_MERGE_RE = re.compile(r"\AMerge pull request #([0-9]+)\b", re.IGNORECASE)
_CHANGELOG_HEADING_RE = re.compile(r"^## ([^\n]+)$", re.MULTILINE)
_CHANGELOG_VERSION_RE = re.compile(r"v?([0-9]+\.[0-9]+\.[0-9]+)(?:\s+\(([^)]+)\))?")


def get_github_repo() -> str:
    return os.environ.get("GITHUB_REPOSITORY") or "mjackson/jam"


def get_github_repo_url() -> str:
    return f"https://github.com/{get_github_repo()}"


def get_root_dir() -> Path:
    return Path.cwd()


def _as_root(root_dir: Path | str | None) -> Path:
    return get_root_dir() if root_dir is None else Path(root_dir)


def parse_semver(version: str) -> dict[str, int]:
    match = _SEMVER_RE.fullmatch(version.strip())
    if not match:
        raise ValueError(f'Invalid semver version: "{version}"')
    return {
        "major": int(match.group(1)),
        "minor": int(match.group(2)),
        "patch": int(match.group(3)),
    }


def inc_semver(version: str, bump: str) -> str:
    parsed = parse_semver(version)
    if bump == "major":
        return f"{parsed['major'] + 1}.0.0"
    if bump == "minor":
        return f"{parsed['major']}.{parsed['minor'] + 1}.0"
    if bump == "patch":
        return f"{parsed['major']}.{parsed['minor']}.{parsed['patch'] + 1}"
    raise ValueError(f'Invalid bump type: "{bump}"')


def read_package_json(root_dir: Path | str | None = None) -> dict[str, Any]:
    path = _as_root(root_dir) / "npm" / "package.json"
    return json.loads(path.read_text(encoding="utf-8"))


def read_package_blood_version(rel_path: str, root_dir: Path | str | None = None) -> str:
    text = (_as_root(root_dir) / rel_path).read_text(encoding="utf-8")
    header = _DEP_SPLIT_RE.split(text, maxsplit=1)[0]
    match = _PKG_VERSION_RE.search(header)
    if not match:
        raise ValueError(f"Could not find top-level version field in {rel_path}")
    return match.group(1)


def read_source_version(root_dir: Path | str | None = None) -> str:
    text = (_as_root(root_dir) / VERSION_BLOOD_PATH).read_text(encoding="utf-8")
    match = _SRC_VERSION_RE.search(text)
    if not match:
        raise ValueError(f"Could not find jam_version() literal in {VERSION_BLOOD_PATH}")
    return match.group(1)


def get_current_version(root_dir: Path | str | None = None) -> str:
    root = _as_root(root_dir)
    pkg_version = read_package_json(root)["version"]
    mismatches: list[str] = []
    for rel_path in PACKAGE_BLOOD_PATHS:
        version = read_package_blood_version(rel_path, root)
        if version != pkg_version:
            mismatches.append(f"{rel_path} ({version})")
    source_version = read_source_version(root)
    if source_version != pkg_version:
        mismatches.append(f"{VERSION_BLOOD_PATH} ({source_version})")
    if mismatches:
        raise ValueError(
            f"Version mismatch: npm/package.json is {pkg_version}, "
            f"but differs from {', '.join(mismatches)}"
        )
    parse_semver(pkg_version)
    return pkg_version


def has_breaking_change_prefix(content: str) -> bool:
    cleaned = _LEADING_EMPHASIS_RE.sub("", content.lstrip())
    return cleaned.lower().startswith("breaking change: ")


def get_highest_bump(bumps: list[str]) -> str | None:
    if "major" in bumps:
        return "major"
    if "minor" in bumps:
        return "minor"
    if "patch" in bumps:
        return "patch"
    return None


def strip_fenced_code_blocks(markdown: str) -> str:
    lines = re.split(r"\r?\n", markdown)
    out: list[str] = []
    active_fence_char: str | None = None
    active_fence_len = 0

    for line in lines:
        if active_fence_char is None:
            backtick_open = _BACKTICK_FENCE_RE.match(line)
            if backtick_open:
                active_fence_char = "`"
                active_fence_len = len(backtick_open.group(1))
                continue
            tilde_open = _TILDE_FENCE_RE.match(line)
            if tilde_open:
                active_fence_char = "~"
                active_fence_len = len(tilde_open.group(1))
                continue
            out.append(line)
        else:
            close_re = re.compile(
                rf"^ {{0,3}}{re.escape(active_fence_char)}{{{active_fence_len},}}\s*$"
            )
            if close_re.match(line):
                active_fence_char = None
                active_fence_len = 0

    return "\n".join(out)


def parse_change_files(root_dir: Path | str | None = None) -> dict[str, Any]:
    """Parse and validate all markdown change files in the root `.changes/` directory."""
    root = _as_root(root_dir)
    errors: list[dict[str, str]] = []

    try:
        current_version = get_current_version(root)
    except Exception as exc:
        return {
            "valid": False,
            "errors": [
                {
                    "file": "npm/package.json / packages/*/package.blood",
                    "error": str(exc),
                }
            ],
        }

    is_v1_plus = parse_semver(current_version)["major"] >= 1
    changes_dir = root / ".changes"

    if not changes_dir.exists():
        return {"valid": True, "release": None}

    if not changes_dir.is_dir():
        return {
            "valid": False,
            "errors": [
                {
                    "file": ".changes",
                    "error": ".changes exists but is not a directory",
                }
            ],
        }

    files = sorted(
        entry.name
        for entry in changes_dir.iterdir()
        if entry.name != "README.md" and entry.name.endswith(".md")
    )

    changes: list[dict[str, Any]] = []

    for filename in files:
        without_ext = filename[:-3]
        dot_index = without_ext.find(".")
        bump: str | None = None

        if dot_index != -1:
            prefix = without_ext[:dot_index]
            slug = without_ext[dot_index + 1 :]
            if prefix in BUMP_TYPES and slug:
                bump = prefix

        if bump is None:
            errors.append(
                {
                    "file": f".changes/{filename}",
                    "error": (
                        'Change file must be a ".md" file starting with "major.", '
                        '"minor.", or "patch." (e.g. "minor.add-feature.md")'
                    ),
                }
            )
            continue

        content = (changes_dir / filename).read_text(encoding="utf-8").strip()
        if not content:
            errors.append(
                {
                    "file": f".changes/{filename}",
                    "error": "Change file cannot be empty",
                }
            )
            continue

        file_errors: list[dict[str, str]] = []
        first_line = re.split(r"\r?\n", content)[0].strip()
        if first_line.startswith("- ") or first_line.startswith("* "):
            file_errors.append(
                {
                    "file": f".changes/{filename}",
                    "error": (
                        "Change file should not start with a bullet point (- or *). "
                        "The bullet is added automatically in CHANGELOG.md."
                    ),
                }
            )

        prose = strip_fenced_code_blocks(content)
        invalid_heading = _INVALID_HEADING_RE.search(prose)
        if invalid_heading:
            level = len(invalid_heading.group(1))
            file_errors.append(
                {
                    "file": f".changes/{filename}",
                    "error": (
                        "Headings in change files must be level 4 (####), "
                        f"5 (#####), or 6 (######), but found level {level}."
                    ),
                }
            )

        if has_breaking_change_prefix(content):
            rest = filename[filename.index(".") + 1 :]
            if is_v1_plus and bump != "major":
                file_errors.append(
                    {
                        "file": f".changes/{filename}",
                        "error": (
                            f'Breaking changes in v1+ must use "major." prefix '
                            f'(current version: {current_version}). Rename to "major.{rest}".'
                        ),
                    }
                )
            elif not is_v1_plus and bump != "minor":
                file_errors.append(
                    {
                        "file": f".changes/{filename}",
                        "error": (
                            f'Breaking changes in v0.x must use "minor." prefix '
                            f'(current version: {current_version}). Rename to "minor.{rest}".'
                        ),
                    }
                )

        if file_errors:
            errors.extend(file_errors)
            continue

        changes.append({"file": filename, "bump": bump, "content": content})

    if errors:
        return {"valid": False, "errors": errors}

    if not changes:
        return {"valid": True, "release": None}

    highest_bump = get_highest_bump([c["bump"] for c in changes])
    assert highest_bump is not None
    next_version = inc_semver(current_version, highest_bump)

    return {
        "valid": True,
        "release": {
            "packageName": PACKAGE_NAME,
            "currentVersion": current_version,
            "nextVersion": next_version,
            "bump": highest_bump,
            "changes": changes,
        },
    }


def format_validation_errors(errors: list[dict[str, str]]) -> str:
    lines = [f"  - {e['file']}: {e['error']}" for e in errors]
    lines.append("")
    suffix = "" if len(errors) == 1 else "s"
    lines.append(f"Found {len(errors)} validation error{suffix}.")
    return "\n".join(lines)


def _exec_git(args: list[str], cwd: Path) -> str:
    try:
        proc = subprocess.run(
            ["git", *args],
            cwd=cwd,
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
            check=True,
        )
        return proc.stdout.strip()
    except (subprocess.CalledProcessError, OSError):
        return ""


def get_file_introduction_commit(file_path: Path | str) -> dict[str, str] | None:
    abs_path = Path(file_path).resolve()
    output = _exec_git(
        [
            "log",
            "-1",
            "--follow",
            "--diff-filter=A",
            "--format=%H%n%s",
            "--",
            abs_path.name,
        ],
        abs_path.parent,
    )
    if not output:
        return None
    parts = output.split("\n", 1)
    sha = parts[0]
    subject = parts[1] if len(parts) > 1 else ""
    return {"sha": sha, "subject": subject} if sha else None


def parse_pr_number(subject: str) -> int | None:
    match = _PR_PAREN_RE.search(subject) or _PR_MERGE_RE.search(subject)
    return int(match.group(1)) if match else None


def _get_attributed_changes(
    release: dict[str, Any], root_dir: Path | str | None = None
) -> list[dict[str, Any]]:
    root = _as_root(root_dir)
    out: list[dict[str, Any]] = []
    for change in release["changes"]:
        if "gitSha" in change or "prNumber" in change:
            out.append(change)
            continue
        file_path = root / ".changes" / change["file"]
        if not file_path.exists():
            out.append(change)
            continue
        commit = get_file_introduction_commit(file_path)
        if not commit:
            out.append(change)
            continue
        enriched = dict(change)
        enriched["gitSha"] = commit["sha"]
        pr_number = parse_pr_number(commit["subject"])
        if pr_number is not None:
            enriched["prNumber"] = pr_number
        out.append(enriched)
    return out


def _sort_changes_for_changelog(changes: list[dict[str, Any]]) -> list[dict[str, Any]]:
    return sorted(
        changes,
        key=lambda c: (0 if has_breaking_change_prefix(c["content"]) else 1, c["file"]),
    )


def _format_changelog_entry(change: dict[str, Any]) -> str:
    repo_url = get_github_repo_url()
    lines = re.split(r"\r?\n", change["content"].strip())
    link = ""
    if change.get("prNumber"):
        pr = change["prNumber"]
        link = f" ([#{pr}]({repo_url}/pull/{pr}))"
    elif change.get("gitSha"):
        sha = change["gitSha"]
        link = f" ([{sha[:7]}]({repo_url}/commit/{sha}))"

    if len(lines) == 1:
        return f"- {lines[0]}{link}"

    first_line, rest_lines = lines[0], lines[1:]
    formatted = [f"- {first_line}{link}"]
    for i, line in enumerate(rest_lines):
        next_line = rest_lines[i + 1] if i + 1 < len(rest_lines) else None
        if not line and next_line is not None and next_line.startswith("- "):
            continue
        formatted.append(f"  {line}" if line else "")
    return "\n".join(formatted)


def generate_changelog_section(
    release: dict[str, Any],
    root_dir: Path | str | None = None,
    *,
    heading_level: int = 2,
) -> str:
    changes = _get_attributed_changes(release, root_dir)
    prefix = "#" * heading_level
    sub_prefix = "#" * (heading_level + 1)
    lines: list[str] = [f"{prefix} v{release['nextVersion']}", ""]

    for bump_type in BUMP_TYPES:
        filtered = [c for c in changes if c["bump"] == bump_type]
        if not filtered:
            continue
        lines.append(f"{sub_prefix} {SECTION_TITLES[bump_type]}")
        lines.append("")
        for change in _sort_changes_for_changelog(filtered):
            lines.append(_format_changelog_entry(change))
            lines.append("")

    return "\n".join(lines).rstrip() + "\n"


def generate_commit_message(release: dict[str, Any]) -> str:
    return (
        f"Release v{release['nextVersion']}\n\n"
        f"- {release['packageName']}: {release['currentVersion']} -> {release['nextVersion']}"
    )


def generate_pr_title(release: dict[str, Any]) -> str:
    return f"Release v{release['nextVersion']}"


def generate_pr_body(
    release: dict[str, Any], root_dir: Path | str | None = None
) -> str:
    repo_url = get_github_repo_url()
    count_parts: list[str] = []
    for bump in BUMP_TYPES:
        count = sum(1 for c in release["changes"] if c["bump"] == bump)
        if count > 0:
            count_parts.append(f"{count} {bump}")
    counts = ", ".join(count_parts) or "n/a"
    changelog = generate_changelog_section(
        release, root_dir, heading_level=2
    ).rstrip()
    return "\n".join(
        [
            (
                f"This PR is managed by the [`release-pr`]"
                f"({repo_url}/blob/main/.github/workflows/release-pr.yml) workflow. "
                "Do not edit it manually."
            ),
            "",
            "## Release Summary",
            "",
            "| Package | Version | Change files |",
            "|---------|---------|--------------|",
            (
                f"| `{release['packageName']}` | "
                f"`{release['currentVersion']}` → `{release['nextVersion']}` | {counts} |"
            ),
            "",
            "## Changelog Preview",
            "",
            changelog,
        ]
    )


def update_package_json_version(
    next_version: str, root_dir: Path | str | None = None
) -> None:
    pkg_path = _as_root(root_dir) / "npm" / "package.json"
    pkg = json.loads(pkg_path.read_text(encoding="utf-8"))
    pkg["version"] = next_version
    pkg_path.write_text(
        json.dumps(pkg, indent=2, ensure_ascii=False) + "\n", encoding="utf-8"
    )


def update_package_blood_versions(
    next_version: str, root_dir: Path | str | None = None
) -> None:
    root = _as_root(root_dir)
    for rel_path in PACKAGE_BLOOD_PATHS:
        blood_path = root / rel_path
        text = blood_path.read_text(encoding="utf-8")
        split_match = _DEP_SPLIT_RE.search(text)
        if split_match is None:
            header, rest = text, ""
        else:
            header, rest = text[: split_match.start()], text[split_match.start() :]
        updated_header = _PKG_VERSION_SUB_RE.sub(
            lambda m: f'{m.group(1)}"{next_version}"', header, count=1
        )
        if (
            updated_header == header
            and read_package_blood_version(rel_path, root) != next_version
        ):
            raise ValueError(f"Failed to update top-level version in {rel_path}")
        blood_path.write_text(updated_header + rest, encoding="utf-8")


def update_source_version(
    next_version: str, root_dir: Path | str | None = None
) -> None:
    root = _as_root(root_dir)
    version_path = root / VERSION_BLOOD_PATH
    text = version_path.read_text(encoding="utf-8")
    updated = _SRC_VERSION_SUB_RE.sub(
        lambda m: f'{m.group(1)}"{next_version}"{m.group(2)}', text, count=1
    )
    if updated == text and read_source_version(root) != next_version:
        raise ValueError(f"Failed to update version in {VERSION_BLOOD_PATH}")
    version_path.write_text(updated, encoding="utf-8")


def update_changelog(
    section_content: str, root_dir: Path | str | None = None
) -> None:
    changelog_path = _as_root(root_dir) / "CHANGELOG.md"
    normalized = section_content.rstrip()

    if not changelog_path.exists():
        changelog_path.write_text(f"# Changelog\n\n{normalized}\n", encoding="utf-8")
        return

    existing = changelog_path.read_text(encoding="utf-8")
    lines = existing.split("\n")
    first_version_idx = next(
        (i for i, line in enumerate(lines) if line.startswith("## ")), -1
    )
    if first_version_idx != -1:
        lines[first_version_idx:first_version_idx] = [normalized, ""]
        updated = "\n".join(lines)
    else:
        updated = f"{existing.rstrip()}\n\n{normalized}\n"
    changelog_path.write_text(updated, encoding="utf-8")


def delete_change_files(root_dir: Path | str | None = None) -> int:
    changes_dir = _as_root(root_dir) / ".changes"
    if not changes_dir.exists():
        return 0
    files = [
        entry.name
        for entry in changes_dir.iterdir()
        if entry.name != "README.md" and entry.name.endswith(".md")
    ]
    for filename in files:
        (changes_dir / filename).unlink()
    if not any(changes_dir.iterdir()):
        changes_dir.rmdir()
    return len(files)


def parse_changelog(changelog_text: str) -> list[dict[str, str]]:
    entries: list[dict[str, str]] = []
    matches = list(_CHANGELOG_HEADING_RE.finditer(changelog_text))
    for i, match in enumerate(matches):
        heading = match.group(1).strip()
        body_start = match.end()
        body_end = matches[i + 1].start() if i + 1 < len(matches) else len(changelog_text)
        body = changelog_text[body_start:body_end].strip()
        version_match = _CHANGELOG_VERSION_RE.fullmatch(heading)
        if not version_match:
            continue
        entries.append({"version": version_match.group(1), "body": body})
    return entries


def get_changelog_entry(
    version: str, root_dir: Path | str | None = None
) -> dict[str, str] | None:
    changelog_path = _as_root(root_dir) / "CHANGELOG.md"
    if not changelog_path.exists():
        return None
    for entry in parse_changelog(changelog_path.read_text(encoding="utf-8")):
        if entry["version"] == version:
            return entry
    return None


def _exec_git_strict(args: list[str], cwd: Path) -> str:
    return subprocess.run(
        ["git", *args],
        cwd=cwd,
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        check=True,
    ).stdout.strip()


def _get_package_version_at_ref(ref: str, root: Path) -> str | None:
    try:
        content = _exec_git_strict(["show", f"{ref}:npm/package.json"], root)
    except subprocess.CalledProcessError as exc:
        stderr = f"{exc.stderr or ''}\n{exc}"
        if (
            "does not exist in" in stderr
            or "exists on disk, but not in" in stderr
            or "path 'npm/package.json'" in stderr
        ):
            return None
        raise
    try:
        parsed = json.loads(content)
        ver = parsed.get("version")
        return ver if isinstance(ver, str) else None
    except json.JSONDecodeError:
        return None


def find_version_introduction_commit(
    version: str, root_dir: Path | str | None = None
) -> str | None:
    root = _as_root(root_dir)
    if _exec_git_strict(["rev-parse", "--is-shallow-repository"], root) == "true":
        raise RuntimeError(
            "Cannot determine version-introduction commit from a shallow git repository."
        )
    output = _exec_git_strict(
        ["log", "--first-parent", "--format=%H", "--", "npm/package.json"], root
    )
    if not output:
        return None
    for commit in [c for c in output.split("\n") if c]:
        if _get_package_version_at_ref(commit, root) != version:
            continue
        parent_line = _exec_git_strict(
            ["rev-list", "--parents", "-n", "1", commit], root
        )
        parts = [p for p in parent_line.split(" ") if p]
        parents = parts[1:]
        if not parents:
            return commit
        if _get_package_version_at_ref(parents[0], root) != version:
            return commit
    return None


def get_local_tag_target(tag: str, root_dir: Path | str | None = None) -> str | None:
    root = _as_root(root_dir)
    try:
        out = _exec_git_strict(
            ["rev-parse", "--verify", f"refs/tags/{tag}^{{commit}}"], root
        )
        return out or None
    except (subprocess.CalledProcessError, OSError):
        return None


def get_remote_tag_target(tag: str, root_dir: Path | str | None = None) -> str | None:
    root = _as_root(root_dir)
    out = _exec_git_strict(
        ["ls-remote", "--tags", "origin", f"refs/tags/{tag}", f"refs/tags/{tag}^{{}}"],
        root,
    )
    if not out:
        return None
    lines = [line for line in out.split("\n") if line]
    peeled = next((line for line in lines if line.endswith(f"refs/tags/{tag}^{{}}")), None)
    return (peeled or lines[0]).split("\t", 1)[0]
