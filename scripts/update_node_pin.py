#!/usr/bin/env python3
"""Check and update Jam's pinned Node.js Active LTS compatibility target.

Usage:
  python3 scripts/update_node_pin.py --check
  python3 scripts/update_node_pin.py [--apply]
  python3 scripts/update_node_pin.py --pr

Environment:
  GITHUB_TOKEN - Required when `--pr` is passed.
"""

from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import sys
from typing import Any
from urllib.request import Request, urlopen

_SCRIPTS_DIR = str(Path(__file__).resolve().parent)
if _SCRIPTS_DIR not in sys.path:
    sys.path.insert(0, _SCRIPTS_DIR)
from lib.changes import configure_git_bot  # noqa: E402
from lib.github import create_pr, find_open_pr, update_pr  # noqa: E402

REPO_ROOT = Path(__file__).resolve().parent.parent
PIN_PATH = REPO_ROOT / "tools" / "node_compat" / "pin.json"
APPENDIX_B_PATH = REPO_ROOT / "docs" / "appendix-b-node-apis.md"
SETUP_SCRIPT = REPO_ROOT / "scripts" / "setup_node_tests.py"
NODE_COMPAT_BIN = REPO_ROOT / ".cache" / "jam-node-compat"
NODE_INDEX_URL = "https://nodejs.org/dist/index.json"
NODE_REPO_URL = "https://github.com/nodejs/node.git"

BASE_BRANCH = "main"
PR_BRANCH = "chore/node-compat-update"
APPENDIX_PIN_RE = re.compile(
    r"(<!--\s*node-compat-pin:start\s*-->)(.*?)(<!--\s*node-compat-pin:end\s*-->)",
    re.DOTALL,
)


def _load_current_pin() -> dict[str, str]:
    data = json.loads(PIN_PATH.read_text(encoding="utf-8"))
    return {
        "track": str(data.get("track", "active-lts")),
        "version": str(data["version"]),
        "lts": str(data.get("lts", "")),
        "tag": str(data["tag"]),
        "rev": str(data["rev"]),
    }


def _fetch_latest_active_lts() -> dict[str, str]:
    req = Request(NODE_INDEX_URL, headers={"User-Agent": "jam-node-compat-updater"})
    with urlopen(req, timeout=30) as resp:
        entries = json.loads(resp.read().decode("utf-8"))
    if not isinstance(entries, list):
        raise RuntimeError(f"Unexpected payload from {NODE_INDEX_URL}")
    latest: dict[str, Any] | None = None
    for entry in entries:
        if isinstance(entry, dict) and entry.get("lts") and entry.get("version"):
            latest = entry
            break
    if latest is None:
        raise RuntimeError("No LTS release found in nodejs.org/dist/index.json")

    tag = str(latest["version"])
    version = tag.lstrip("v")
    lts = str(latest["lts"])
    rev = _resolve_tag_commit(tag)
    return {
        "track": "active-lts",
        "version": version,
        "lts": lts,
        "tag": tag,
        "rev": rev,
    }


def _resolve_tag_commit(tag: str) -> str:
    out = subprocess.check_output(
        [
            "git",
            "ls-remote",
            "--tags",
            NODE_REPO_URL,
            f"refs/tags/{tag}^{{}}",
            f"refs/tags/{tag}",
        ],
        text=True,
        timeout=30,
    )
    peeled = ""
    direct = ""
    for line in out.splitlines():
        parts = line.split("\t", 1)
        if len(parts) != 2:
            continue
        sha, ref = parts[0].strip(), parts[1].strip()
        if ref == f"refs/tags/{tag}^{{}}":
            peeled = sha
        elif ref == f"refs/tags/{tag}":
            direct = sha
    rev = peeled or direct
    if not re.fullmatch(r"[0-9a-f]{40}", rev):
        raise RuntimeError(f"Failed to resolve commit SHA for tag {tag}")
    return rev


def _write_pin(pin: dict[str, str]) -> None:
    PIN_PATH.write_text(json.dumps(pin, indent=2) + "\n", encoding="utf-8")


def _update_appendix_b(pin: dict[str, str]) -> bool:
    if not APPENDIX_B_PATH.is_file():
        return False
    text = APPENDIX_B_PATH.read_text(encoding="utf-8")
    label = f"Node.js `{pin['tag']}`"
    if pin.get("lts"):
        label += f' ("{pin["lts"]}" Active LTS)'
    replacement = f"\\1{label}\\3"
    updated, count = APPENDIX_PIN_RE.subn(replacement, text, count=1)
    if count == 0 or updated == text:
        return False
    APPENDIX_B_PATH.write_text(updated, encoding="utf-8")
    return True


def _run_compat_report() -> dict[str, Any]:
    subprocess.run([sys.executable, str(SETUP_SCRIPT)], cwd=REPO_ROOT, check=True)
    subprocess.run(["make", "node-compat-build"], cwd=REPO_ROOT, check=True)
    proc = subprocess.run(
        [str(NODE_COMPAT_BIN), "--json"],
        cwd=REPO_ROOT,
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        check=False,
    )
    if proc.returncode not in (0, 1):
        raise RuntimeError(
            f"jam-node-compat exited unexpectedly ({proc.returncode}): {proc.stderr}"
        )
    return json.loads(proc.stdout)


def _format_diff_report(
    old_pin: dict[str, str], new_pin: dict[str, str], report: dict[str, Any]
) -> str:
    compare_url = (
        f"https://github.com/nodejs/node/compare/{old_pin['tag']}...{new_pin['tag']}"
    )
    lines: list[str] = [
        f"Updates Jam's pinned Node.js Active LTS compatibility target from `{old_pin['tag']}` to `{new_pin['tag']}`.",
        "",
        f"- **Previous pin:** `{old_pin['tag']}` (`{old_pin['rev'][:12]}`)",
        f"- **New pin:** `{new_pin['tag']}` ({new_pin.get('lts', '')}, `{new_pin['rev'][:12]}`)",
        f"- **Upstream diff:** {compare_url}",
        "",
        "### Compatibility Summary",
        "",
        "| Suite | Pass | Xfail | Skip | Failed | Total |",
        "| --- | ---: | ---: | ---: | ---: | ---: |",
    ]
    for s in report.get("suites", []):
        lines.append(
            f"| `{s['name']}` | {s['pass']} | {s['xfail']} | {s['skip']} | {s['failed']} | {s['total']} |"
        )
    sm = report.get("summary", {})
    lines.append(
        f"| **Total** | **{sm.get('pass', 0)}** | **{sm.get('xfail', 0)}** | "
        f"**{sm.get('skip', 0)}** | **{sm.get('failed', 0)}** | **{sm.get('total', 0)}** |"
    )

    regressions = report.get("regressions", [])
    if regressions:
        lines.extend(["", "### Regressions (previously `pass`, now failing)", ""])
        for r in regressions:
            lines.append(f"- `{r['path']}`: {r.get('error', '')[:200]}")

    unexpected_passes = report.get("unexpected_passes", [])
    if unexpected_passes:
        lines.extend(["", "### Unexpected Passes (ratchet to `pass`)", ""])
        for u in unexpected_passes:
            reason = u.get("reason", "")
            suffix = f" (was xfail: {reason})" if reason else ""
            lines.append(f"- `{u['path']}`{suffix}")

    unclassified = report.get("unclassified", [])
    missing_files = report.get("missing_files", [])
    if unclassified or missing_files:
        lines.extend(["", "### Manifest Drift", ""])
        for p in unclassified:
            lines.append(f"- Added upstream (needs classification): `{p}`")
        for p in missing_files:
            lines.append(f"- Removed upstream (remove from manifest): `{p}`")

    if not regressions and not unexpected_passes and not unclassified and not missing_files:
        lines.extend(
            [
                "",
                "No regressions, unexpected passes, or manifest drift detected.",
            ]
        )

    return "\n".join(lines) + "\n"


def _run_git(args: list[str]) -> None:
    subprocess.run(["git", *args], cwd=REPO_ROOT, check=True)


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(
        description="Check and update Jam's pinned Node.js Active LTS compatibility target.",
        allow_abbrev=False,
    )
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument(
        "--check",
        action="store_true",
        help="Check whether a newer Active LTS release is available without modifying files.",
    )
    mode.add_argument(
        "--apply",
        action="store_true",
        help="Update pin.json, run compatibility tests, and print a diff report.",
    )
    mode.add_argument(
        "--pr",
        action="store_true",
        help="Update pin.json on a rolling branch and open/update a GitHub PR.",
    )
    args = parser.parse_args(argv)

    old_pin = _load_current_pin()
    new_pin = _fetch_latest_active_lts()

    if old_pin["version"] == new_pin["version"] and old_pin["rev"] == new_pin["rev"]:
        print(f"Already at latest Active LTS {new_pin['tag']} ({new_pin['rev']}).")
        return 0

    if args.check:
        print(
            f"Update available: {old_pin['tag']} ({old_pin['rev'][:12]}) -> "
            f"{new_pin['tag']} ({new_pin['rev'][:12]}, {new_pin['lts']})"
        )
        return 0

    if args.pr and not os.environ.get("GITHUB_TOKEN"):
        print("GITHUB_TOKEN environment variable is required for --pr", file=sys.stderr)
        return 1

    _write_pin(new_pin)
    updated_appendix = _update_appendix_b(new_pin)
    report = _run_compat_report()
    diff_md = _format_diff_report(old_pin, new_pin, report)

    if not args.pr:
        print(diff_md)
        return 0

    configure_git_bot()
    _run_git(["checkout", "-B", PR_BRANCH])
    paths = [str(PIN_PATH.relative_to(REPO_ROOT))]
    if updated_appendix:
        paths.append(str(APPENDIX_B_PATH.relative_to(REPO_ROOT)))
    _run_git(["add", *paths])
    _run_git(
        [
            "commit",
            "-m",
            f"chore(node): update Node.js compatibility target to {new_pin['tag']}",
        ]
    )
    _run_git(["push", "origin", PR_BRANCH, "--force"])

    pr_title = f"chore(node): update Node.js compatibility target to {new_pin['tag']}"
    existing = find_open_pr(PR_BRANCH, BASE_BRANCH)
    if existing:
        update_pr(existing["number"], title=pr_title, body=diff_md)
        print(f"Updated PR #{existing['number']}: {existing['html_url']}")
    else:
        created = create_pr(
            title=pr_title, body=diff_md, head=PR_BRANCH, base=BASE_BRANCH
        )
        print(f"Created PR #{created['number']}: {created['html_url']}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
