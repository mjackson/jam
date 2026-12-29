"""Unit tests for release, changeset, GitHub API, and npm installer scripts."""

from __future__ import annotations

import gzip
import hashlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import platform
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import unittest
from unittest.mock import patch

REPO_ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_ROOT / "scripts"))

from lib import changes, github  # noqa: E402


def _node_target() -> str:
    os_name = "darwin" if sys.platform == "darwin" else "linux"
    machine = platform.machine().lower()
    arch = "arm64" if machine in ("arm64", "aarch64") else "x64"
    return f"{os_name}-{arch}"


def _make_fixture_repo(version: str = "0.11.1") -> Path:
    root = Path(tempfile.mkdtemp(prefix="jam-changes-test-"))
    (root / "npm").mkdir(parents=True, exist_ok=True)
    (root / "npm" / "package.json").write_text(
        json.dumps({"name": "jam", "version": version}, indent=2) + "\n",
        encoding="utf-8",
    )
    for rel_path in changes.PACKAGE_BLOOD_PATHS:
        full = root / rel_path
        full.parent.mkdir(parents=True, exist_ok=True)
        full.write_text(
            f'Package {{\n    name: "pkg"\n    version: "{version}"\n}}\n',
            encoding="utf-8",
        )
    ver_full = root / changes.VERSION_BLOOD_PATH
    ver_full.parent.mkdir(parents=True, exist_ok=True)
    ver_full.write_text(
        f'namespace jam\n\npub fn jam_version() -> str {{\n    "{version}"\n}}\n',
        encoding="utf-8",
    )
    (root / ".changes").mkdir(parents=True, exist_ok=True)
    (root / ".changes" / "README.md").write_text("# Pending Changes\n", encoding="utf-8")
    return root


def _make_mock_tarball(dir_name: str, binary_script: str, extra_setup=None) -> bytes:
    with tempfile.TemporaryDirectory(prefix="jam-mock-tar-") as stage_str:
        stage = Path(stage_str)
        bin_path = stage / dir_name / "bin" / "jam"
        bin_path.parent.mkdir(parents=True, exist_ok=True)
        bin_path.write_text(binary_script, encoding="utf-8")
        bin_path.chmod(0o755)
        if extra_setup is not None:
            extra_setup(stage, dir_name)
        tar_bytes = subprocess.check_output(
            ["tar", "-cf", "-", dir_name],
            cwd=stage,
            env=dict(os.environ, COPYFILE_DISABLE="1"),
        )
        return gzip.compress(tar_bytes, mtime=0)


class _ArtifactServer:
    def __init__(self, files: dict[str, bytes]) -> None:
        self._files = files

        class Handler(BaseHTTPRequestHandler):
            def do_GET(self_inner) -> None:
                key = self_inner.path.lstrip("/")
                if key not in files:
                    self_inner.send_response(404)
                    self_inner.end_headers()
                    self_inner.wfile.write(b"not found")
                    return
                payload = files[key]
                self_inner.send_response(200)
                self_inner.send_header("Content-Length", str(len(payload)))
                self_inner.end_headers()
                self_inner.wfile.write(payload)

            def log_message(self_inner, format: str, *args) -> None:  # noqa: A002
                pass

        self.server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        self.port = self.server.server_address[1]
        self.base_url = f"http://127.0.0.1:{self.port}"
        self._thread = threading.Thread(target=self.server.serve_forever, daemon=True)
        self._thread.start()

    def close(self) -> None:
        self.server.shutdown()
        self.server.server_close()
        self._thread.join(timeout=2.0)


class TestChanges(unittest.TestCase):
    def test_parse_semver_and_inc_semver(self) -> None:
        self.assertEqual(
            changes.parse_semver("0.11.1"), {"major": 0, "minor": 11, "patch": 1}
        )
        with self.assertRaises(ValueError):
            changes.parse_semver("0.11.1-alpha.1")
        self.assertEqual(changes.inc_semver("0.11.1", "patch"), "0.11.2")
        self.assertEqual(changes.inc_semver("0.11.1", "minor"), "0.12.0")
        self.assertEqual(changes.inc_semver("0.11.1", "major"), "1.0.0")
        self.assertEqual(changes.inc_semver("1.2.3", "major"), "2.0.0")

    def test_parse_change_files_valid(self) -> None:
        root = _make_fixture_repo("0.11.1")
        try:
            (root / ".changes" / "minor.add-feature.md").write_text(
                "\n".join(
                    [
                        "Add a new feature.",
                        "",
                        "#### Usage",
                        "",
                        "```sh",
                        "# this comment is not a markdown heading",
                        "jam build worker.ts",
                        "```",
                        "",
                        "~~~sh",
                        "## tilde comment is also ignored",
                        "~~~",
                        "",
                    ]
                ),
                encoding="utf-8",
            )
            (root / ".changes" / "patch.fix-bug.md").write_text(
                "Fix a crash on empty input.\n", encoding="utf-8"
            )
            result = changes.parse_change_files(root)
            self.assertTrue(result["valid"])
            self.assertEqual(result["release"]["currentVersion"], "0.11.1")
            self.assertEqual(result["release"]["nextVersion"], "0.12.0")
            self.assertEqual(result["release"]["bump"], "minor")
            self.assertEqual(len(result["release"]["changes"]), 2)
        finally:
            shutil.rmtree(root, ignore_errors=True)

    def test_parse_change_files_invalid(self) -> None:
        root = _make_fixture_repo("0.11.1")
        try:
            (root / ".changes" / "bad-name.md").write_text("Valid text.\n", encoding="utf-8")
            (root / ".changes" / "patch.empty.md").write_text("   \n", encoding="utf-8")
            (root / ".changes" / "patch.dash-bullet.md").write_text(
                "- Leading bullet.\n", encoding="utf-8"
            )
            (root / ".changes" / "patch.star-bullet.md").write_text(
                "* Leading star.\n", encoding="utf-8"
            )
            (root / ".changes" / "patch.h3-heading.md").write_text(
                "Intro.\n\n### Bad heading\n", encoding="utf-8"
            )
            (root / ".changes" / "patch.h7-heading.md").write_text(
                "Intro.\n\n####### Too deep\n", encoding="utf-8"
            )
            (root / ".changes" / "patch.inline-fence.md").write_text(
                "```inline``` text\n\n# Heading after inline code\n", encoding="utf-8"
            )
            result = changes.parse_change_files(root)
            self.assertFalse(result["valid"])
            self.assertEqual(len(result["errors"]), 7)
        finally:
            shutil.rmtree(root, ignore_errors=True)

    def test_breaking_change_prefix_rules(self) -> None:
        v0 = _make_fixture_repo("0.11.1")
        v1 = _make_fixture_repo("1.0.0")
        try:
            (v0 / ".changes" / "patch.break.md").write_text(
                "BREAKING CHANGE: changed flag.\n", encoding="utf-8"
            )
            res0_bad = changes.parse_change_files(v0)
            self.assertFalse(res0_bad["valid"])
            self.assertRegex(res0_bad["errors"][0]["error"], r'v0\.x must use "minor\."')

            (v0 / ".changes" / "patch.break.md").unlink()
            (v0 / ".changes" / "minor.break.md").write_text(
                "BREAKING CHANGE: changed flag.\n", encoding="utf-8"
            )
            self.assertTrue(changes.parse_change_files(v0)["valid"])

            (v1 / ".changes" / "minor.break.md").write_text(
                "BREAKING CHANGE: removed flag.\n", encoding="utf-8"
            )
            res1_bad = changes.parse_change_files(v1)
            self.assertFalse(res1_bad["valid"])
            self.assertRegex(res1_bad["errors"][0]["error"], r'v1\+ must use "major\."')

            (v1 / ".changes" / "minor.break.md").unlink()
            (v1 / ".changes" / "major.break.md").write_text(
                "BREAKING CHANGE: removed flag.\n", encoding="utf-8"
            )
            self.assertTrue(changes.parse_change_files(v1)["valid"])
        finally:
            shutil.rmtree(v0, ignore_errors=True)
            shutil.rmtree(v1, ignore_errors=True)

    def test_get_current_version_parity_and_ignores_deps(self) -> None:
        targets = ("npm/package.json", *changes.PACKAGE_BLOOD_PATHS, changes.VERSION_BLOOD_PATH)
        for target in targets:
            root = _make_fixture_repo("0.11.1")
            try:
                path = root / target
                path.write_text(
                    path.read_text(encoding="utf-8").replace("0.11.1", "0.99.0"),
                    encoding="utf-8",
                )
                with self.assertRaisesRegex(ValueError, "Version mismatch"):
                    changes.get_current_version(root)
            finally:
                shutil.rmtree(root, ignore_errors=True)

        root = _make_fixture_repo("0.11.1")
        try:
            runtime_manifest = root / "packages/runtime/package.blood"
            runtime_manifest.write_text(
                'Package {\n    name: "jam_runtime"\n    version: "0.11.1"\n'
                '    deps: [\n        Dep { name: "x", version: "9.9.9" }\n    ]\n}\n',
                encoding="utf-8",
            )
            self.assertEqual(changes.get_current_version(root), "0.11.1")
        finally:
            shutil.rmtree(root, ignore_errors=True)

    def test_generate_changelog_section_update_and_delete(self) -> None:
        root = _make_fixture_repo("0.11.1")
        try:
            self.assertEqual(changes.parse_pr_number("Fix bug (#42)"), 42)
            self.assertEqual(changes.parse_pr_number("Merge pull request #7 from branch"), 7)
            self.assertIsNone(changes.parse_pr_number("Plain commit"))

            section = changes.generate_changelog_section(
                {
                    "packageName": "jam",
                    "currentVersion": "0.11.1",
                    "nextVersion": "0.12.0",
                    "bump": "minor",
                    "changes": [
                        {
                            "file": "minor.zeta.md",
                            "bump": "minor",
                            "content": "Line one.\r\n\r\nLine two.\r\n",
                            "prNumber": 10,
                        },
                        {
                            "file": "minor.alpha.md",
                            "bump": "minor",
                            "content": "BREAKING CHANGE: drop old flag.",
                            "gitSha": "abcdef1234567890",
                        },
                    ],
                },
                root,
            )
            self.assertNotIn("\r", section)
            self.assertLess(section.index("BREAKING CHANGE"), section.index("Line one."))
            self.assertIn("[#10](https://github.com/mjackson/jam/pull/10)", section)
            self.assertIn(
                "[abcdef1](https://github.com/mjackson/jam/commit/abcdef1234567890)",
                section,
            )

            changes.update_changelog(
                "## v0.11.1\n\n### Patch Changes\n\n- Old release.\n", root
            )
            changes.update_changelog(section, root)
            full = (root / "CHANGELOG.md").read_text(encoding="utf-8")
            self.assertLess(full.index("## v0.12.0"), full.index("## v0.11.1"))

            (root / ".changes" / "README.md").unlink()
            (root / ".changes" / "patch.one.md").write_text("One.\n", encoding="utf-8")
            self.assertEqual(changes.delete_change_files(root), 1)
            self.assertFalse((root / ".changes").exists())
        finally:
            shutil.rmtree(root, ignore_errors=True)

    def test_changes_version_cli_and_release_notes(self) -> None:
        root = _make_fixture_repo("0.11.1")
        try:
            (root / ".changes" / "minor.initial.md").write_text(
                "Initial Blood runtime release.\n", encoding="utf-8"
            )
            (root / ".changes" / "patch.fix-typo.md").write_text(
                "Fix CLI help typo.\n", encoding="utf-8"
            )
            for args in (
                [str(REPO_ROOT / "scripts" / "changes_validate.py")],
                [str(REPO_ROOT / "scripts" / "changes_preview.py")],
                [str(REPO_ROOT / "scripts" / "release_pr.py"), "--preview"],
                [str(REPO_ROOT / "scripts" / "changes_version.py"), "--no-commit"],
            ):
                subprocess.run(
                    [sys.executable, *args], cwd=root, check=True, capture_output=True
                )

            self.assertEqual(changes.get_current_version(root), "0.12.0")
            self.assertEqual(
                sorted(p.name for p in (root / ".changes").iterdir()), ["README.md"]
            )
            entry = changes.get_changelog_entry("0.12.0", root)
            self.assertIsNotNone(entry)
            assert entry is not None
            self.assertIn("### Minor Changes", entry["body"])
            self.assertIn("Initial Blood runtime release.", entry["body"])
            self.assertIn("### Patch Changes", entry["body"])
            self.assertIn("Fix CLI help typo.", entry["body"])

            out_file = root / "release-notes.md"
            subprocess.run(
                [
                    sys.executable,
                    str(REPO_ROOT / "scripts" / "publish.py"),
                    "--release-notes",
                    "--out",
                    str(out_file),
                ],
                cwd=root,
                check=True,
                capture_output=True,
            )
            self.assertIn(
                "Initial Blood runtime release.", out_file.read_text(encoding="utf-8")
            )

            missing_arg = subprocess.run(
                [
                    sys.executable,
                    str(REPO_ROOT / "scripts" / "publish.py"),
                    "--release-notes",
                    "--out",
                ],
                cwd=root,
                capture_output=True,
                text=True,
                check=False,
            )
            self.assertNotEqual(missing_arg.returncode, 0)
        finally:
            shutil.rmtree(root, ignore_errors=True)

    def test_find_version_introduction_commit_first_parent(self) -> None:
        root = _make_fixture_repo("0.11.1")
        git_env = dict(
            os.environ,
            GIT_AUTHOR_NAME="Test",
            GIT_AUTHOR_EMAIL="test@example.com",
            GIT_COMMITTER_NAME="Test",
            GIT_COMMITTER_EMAIL="test@example.com",
        )

        def git(*args: str) -> str:
            return subprocess.check_output(
                ["git", *args],
                cwd=root,
                env=git_env,
                text=True,
                stderr=subprocess.PIPE,
            ).strip()

        try:
            git("init", "-b", "main")
            git("add", ".")
            git("commit", "-m", "baseline")
            git("checkout", "-b", "release-pr/main")
            (root / "npm" / "package.json").write_text(
                json.dumps({"name": "jam", "version": "0.12.0"}, indent=2) + "\n",
                encoding="utf-8",
            )
            git("add", "npm/package.json")
            git("commit", "-m", "Release v0.12.0")
            git("checkout", "main")
            git("merge", "--no-ff", "release-pr/main", "-m", "Merge release PR")
            merge_sha = git("rev-parse", "HEAD")
            self.assertEqual(
                changes.find_version_introduction_commit("0.12.0", root), merge_sha
            )
        finally:
            shutil.rmtree(root, ignore_errors=True)

    def test_publish_check_baseline_pending_and_missing_token(self) -> None:
        base_dir = _make_fixture_repo("0.11.1")
        rel_dir = _make_fixture_repo("0.12.0")
        output_file = base_dir / "github_output.txt"
        publish_py = str(REPO_ROOT / "scripts" / "publish.py")
        try:
            subprocess.run(
                [sys.executable, publish_py, "--check"],
                cwd=base_dir,
                env=dict(os.environ, GITHUB_OUTPUT=str(output_file)),
                check=True,
                capture_output=True,
            )
            out = output_file.read_text(encoding="utf-8")
            self.assertRegex(out, r"(?m)^version=0\.11\.1$")
            self.assertRegex(out, r"(?m)^should_release=false$")
            self.assertRegex(out, r"(?m)^should_publish_npm=false$")

            (rel_dir / ".changes" / "patch.pending.md").write_text(
                "Pending fix.\n", encoding="utf-8"
            )
            pending_out = rel_dir / "pending_output.txt"
            pending_env = dict(os.environ, GITHUB_OUTPUT=str(pending_out))
            pending_env.pop("GITHUB_TOKEN", None)
            subprocess.run(
                [sys.executable, publish_py, "--check"],
                cwd=rel_dir,
                env=pending_env,
                check=True,
                capture_output=True,
            )
            pending_text = pending_out.read_text(encoding="utf-8")
            self.assertRegex(pending_text, r"(?m)^has_change_files=true$")
            self.assertRegex(pending_text, r"(?m)^should_release=false$")

            (rel_dir / ".changes" / "patch.pending.md").unlink()
            fail_env = dict(os.environ)
            fail_env.pop("GITHUB_TOKEN", None)
            fail_res = subprocess.run(
                [sys.executable, publish_py, "--check"],
                cwd=rel_dir,
                env=fail_env,
                capture_output=True,
                text=True,
                check=False,
            )
            self.assertNotEqual(fail_res.returncode, 0)
            self.assertIn("GITHUB_TOKEN", fail_res.stderr)
        finally:
            shutil.rmtree(base_dir, ignore_errors=True)
            shutil.rmtree(rel_dir, ignore_errors=True)

    def test_github_and_npm_helpers(self) -> None:
        calls = {"npm": 0, "gh": 0, "redirect_auth": ""}

        class TargetHandler(BaseHTTPRequestHandler):
            def do_GET(self_inner) -> None:
                calls["redirect_auth"] = self_inner.headers.get("Authorization", "")
                payload = b'{"redirected": true}'
                self_inner.send_response(200)
                self_inner.send_header("Content-Length", str(len(payload)))
                self_inner.end_headers()
                self_inner.wfile.write(payload)

            def log_message(self_inner, format: str, *args) -> None:  # noqa: A002
                pass

        target_server = ThreadingHTTPServer(("127.0.0.1", 0), TargetHandler)
        target_url = f"http://127.0.0.1:{target_server.server_address[1]}/final"
        target_thread = threading.Thread(
            target=target_server.serve_forever, daemon=True
        )
        target_thread.start()

        class Handler(BaseHTTPRequestHandler):
            def do_GET(self_inner) -> None:
                if self_inner.path == "/jam":
                    calls["npm"] += 1
                    if calls["npm"] == 1:
                        self_inner.send_response(503)
                        self_inner.end_headers()
                        return
                    payload = json.dumps({"versions": {"0.12.0": {}}}).encode("utf-8")
                    self_inner.send_response(200)
                    self_inner.send_header("Content-Length", str(len(payload)))
                    self_inner.end_headers()
                    self_inner.wfile.write(payload)
                    return
                if self_inner.path == "/retry-gh":
                    calls["gh"] += 1
                    if calls["gh"] == 1:
                        self_inner.send_response(502)
                        self_inner.end_headers()
                        return
                    payload = b'{"ok": true}'
                    self_inner.send_response(200)
                    self_inner.send_header("Content-Length", str(len(payload)))
                    self_inner.end_headers()
                    self_inner.wfile.write(payload)
                    return
                if self_inner.path == "/forbidden":
                    calls["gh"] += 1
                    self_inner.send_response(403)
                    self_inner.end_headers()
                    self_inner.wfile.write(b"nope")
                    return
                if self_inner.path == "/nocontent":
                    self_inner.send_response(204)
                    self_inner.end_headers()
                    return
                if self_inner.path == "/redirect":
                    self_inner.send_response(302)
                    self_inner.send_header("Location", target_url)
                    self_inner.end_headers()
                    return
                if self_inner.path == "/repos/mjackson/jam/releases/tags/v9.9.9":
                    self_inner.send_response(404)
                    self_inner.end_headers()
                    return
                if self_inner.path == "/big":
                    self_inner.send_response(200)
                    self_inner.send_header(
                        "Content-Length", str(github.MAX_RESPONSE_BYTES + 1)
                    )
                    self_inner.end_headers()
                    return
                if self_inner.path == "/stream-big":
                    self_inner.send_response(200)
                    self_inner.end_headers()
                    self_inner.wfile.write(b"x" * 256)
                    return
                self_inner.send_response(404)
                self_inner.end_headers()

            def log_message(self_inner, format: str, *args) -> None:  # noqa: A002
                pass

        server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        base_url = f"http://127.0.0.1:{server.server_address[1]}"
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            with patch.object(github.time, "sleep", return_value=None):
                self.assertTrue(
                    github.is_npm_version_published("jam", "0.12.0", registry_url=base_url)
                )
                self.assertEqual(calls["npm"], 2)
                self.assertFalse(
                    github.is_npm_version_published(
                        "missing", "0.12.0", registry_url=base_url
                    )
                )
                with patch.dict(os.environ, {"GITHUB_TOKEN": "test-token"}):
                    self.assertEqual(
                        github.github_request("GET", "/retry-gh", base_url=base_url),
                        {"ok": True},
                    )
                    self.assertEqual(calls["gh"], 2)
                    with self.assertRaises(github.GitHubError) as ctx:
                        github.github_request("GET", "/forbidden", base_url=base_url)
                    self.assertEqual(ctx.exception.status, 403)
                    self.assertEqual(calls["gh"], 3)
                    self.assertIsNone(
                        github.github_request("GET", "/nocontent", base_url=base_url)
                    )
                    self.assertEqual(
                        github.github_request("GET", "/redirect", base_url=base_url),
                        {"redirected": True},
                    )
                    self.assertEqual(calls["redirect_auth"], "")
                    self.assertIsNone(
                        github.github_request(
                            "GET",
                            "/repos/mjackson/jam/releases/tags/v9.9.9",
                            allow_not_found=True,
                            base_url=base_url,
                        )
                    )
                    with self.assertRaisesRegex(ValueError, "exceeds maximum"):
                        github.github_request("GET", "/big", base_url=base_url)
                    with patch.object(github, "MAX_RESPONSE_BYTES", 64):
                        with self.assertRaisesRegex(ValueError, "exceeds maximum"):
                            github.github_request(
                                "GET", "/stream-big", base_url=base_url
                            )
        finally:
            server.shutdown()
            server.server_close()
            thread.join(timeout=2.0)
            target_server.shutdown()
            target_server.server_close()
            target_thread.join(timeout=2.0)

    def test_npm_installer_security_and_signals(self) -> None:
        node = shutil.which("node")
        if not node:
            self.skipTest("node not available")

        version = "0.12.0"
        target = _node_target()
        dir_name = f"jam-{version}-{target}"
        archive_name = f"{dir_name}.tar.gz"
        mock_bin = "\n".join(
            [
                "#!/usr/bin/env node",
                'if (process.argv.includes("--wait-sigterm")) {',
                '  console.log("ready");',
                "  setInterval(() => {}, 1000);",
                "} else {",
                '  console.log("mock-jam", process.argv.slice(2).join(" "));',
                '  if (process.argv.includes("--fail")) process.exit(7);',
                "}",
                "",
            ]
        )
        archive_bytes = _make_mock_tarball(dir_name, mock_bin)
        good_sha = hashlib.sha256(archive_bytes).hexdigest()

        def add_symlink(stage: Path, d: str) -> None:
            (stage / d / "evil-link").symlink_to("/etc/hosts")

        symlink_archive = _make_mock_tarball(dir_name, mock_bin, add_symlink)
        symlink_sha = hashlib.sha256(symlink_archive).hexdigest()

        work = Path(tempfile.mkdtemp(prefix="jam-npm-test-"))
        base_npm = work / "npm-base"
        ro_npm = work / "npm-ro"
        rw_npm = work / "npm-rw"
        cache_dir = work / "cache"
        for dest, ver in ((base_npm, "0.11.1"), (ro_npm, version), (rw_npm, version)):
            shutil.copytree(REPO_ROOT / "npm", dest)
            pkg_path = dest / "package.json"
            pkg = json.loads(pkg_path.read_text(encoding="utf-8"))
            pkg["version"] = ver
            pkg_path.write_text(json.dumps(pkg, indent=2) + "\n", encoding="utf-8")

        bad_server = _ArtifactServer(
            {
                archive_name: archive_bytes,
                "SHA256SUMS.txt": f"{'0' * 64}  {archive_name}\n".encode("utf-8"),
            }
        )
        dup_server = _ArtifactServer(
            {
                archive_name: archive_bytes,
                "SHA256SUMS.txt": (
                    f"{good_sha}  {archive_name}\n{'1' * 64}  {archive_name}\n"
                ).encode("utf-8"),
            }
        )
        symlink_server = _ArtifactServer(
            {
                archive_name: symlink_archive,
                "SHA256SUMS.txt": f"{symlink_sha}  {archive_name}\n".encode("utf-8"),
            }
        )
        good_server = _ArtifactServer(
            {
                archive_name: archive_bytes,
                "SHA256SUMS.txt": f"{good_sha}  {archive_name}\n".encode("utf-8"),
            }
        )

        try:
            # 1. JAM_SKIP_DOWNLOAD=1 and baseline 0.11.1 skip postinstall download.
            skip_res = subprocess.run(
                [node, str(ro_npm / "bin" / "install.mjs")],
                env=dict(
                    os.environ,
                    JAM_SKIP_DOWNLOAD="1",
                    JAM_DOWNLOAD_BASE_URL="http://127.0.0.1:1",
                    JAM_CACHE_DIR=str(cache_dir),
                ),
                capture_output=True,
                text=True,
                check=False,
            )
            self.assertEqual(skip_res.returncode, 0, skip_res.stderr)

            base_res = subprocess.run(
                [node, str(base_npm / "bin" / "install.mjs")],
                env=dict(
                    os.environ,
                    JAM_DOWNLOAD_BASE_URL="http://127.0.0.1:1",
                    JAM_CACHE_DIR=str(cache_dir),
                ),
                capture_output=True,
                text=True,
                check=False,
            )
            self.assertEqual(base_res.returncode, 0, base_res.stderr)

            # 2. Make npm/ read-only and verify security rejections via node.
            ro_npm.chmod(0o555)
            install_url = (ro_npm / "bin" / "install.mjs").as_uri()
            probe_js = f"""
import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
const installMod = await import({json.dumps(install_url)});
const roNpm = {json.dumps(str(ro_npm))};
const version = {json.dumps(version)};
const target = {json.dumps(target)};
const dirName = {json.dumps(dir_name)};
const cacheDir = {json.dumps(str(cache_dir))};
process.env.JAM_CACHE_DIR = cacheDir;

process.env.JAM_DOWNLOAD_BASE_URL = {json.dumps(bad_server.base_url)};
delete process.env.JAM_ALLOW_INSECURE_HTTP;
await assert.rejects(() => installMod.ensureBinary({{ version, pkgRoot: roNpm, silent: true }}), /non-HTTPS/);

process.env.JAM_ALLOW_INSECURE_HTTP = '1';
process.env.JAM_REPO = 'bad/repo/extra';
await assert.rejects(() => installMod.ensureBinary({{ version, pkgRoot: roNpm, silent: true }}), /Invalid JAM_REPO/);
delete process.env.JAM_REPO;

process.env.JAM_DOWNLOAD_BASE_URL = {json.dumps(bad_server.base_url)};
await assert.rejects(() => installMod.ensureBinary({{ version, pkgRoot: roNpm, silent: true }}), /SHA-256 mismatch/);

process.env.JAM_DOWNLOAD_BASE_URL = {json.dumps(dup_server.base_url)};
await assert.rejects(() => installMod.ensureBinary({{ version, pkgRoot: roNpm, silent: true }}), /Conflicting SHA-256/);

process.env.JAM_DOWNLOAD_BASE_URL = {json.dumps(symlink_server.base_url)};
await assert.rejects(() => installMod.ensureBinary({{ version, pkgRoot: roNpm, silent: true }}), /non-regular entry/);

const corruptDir = path.join(cacheDir, dirName);
fs.mkdirSync(path.join(corruptDir, 'bin'), {{ recursive: true }});
fs.writeFileSync(path.join(corruptDir, 'bin', 'jam'), 'not-exec', {{ mode: 0o644 }});
assert.equal(installMod.findInstalledBinary(version, target, roNpm), null);
"""
            probe = subprocess.run(
                [node, "--input-type=module", "-e", probe_js],
                capture_output=True,
                text=True,
                check=False,
            )
            self.assertEqual(probe.returncode, 0, probe.stderr)

            # 3. Lazy download through npm/bin/jam.mjs recovers corrupt cache dir & runs binary.
            run1 = subprocess.run(
                [node, str(ro_npm / "bin" / "jam.mjs"), "--version"],
                env=dict(
                    os.environ,
                    JAM_ALLOW_INSECURE_HTTP="1",
                    JAM_DOWNLOAD_BASE_URL=good_server.base_url,
                    JAM_CACHE_DIR=str(cache_dir),
                ),
                capture_output=True,
                text=True,
                check=False,
            )
            self.assertEqual(run1.returncode, 0, run1.stderr)
            self.assertEqual(run1.stdout.strip(), "mock-jam --version")
            self.assertTrue((cache_dir / dir_name / "bin" / "jam").exists())

            # 4. Second run reuses cached binary offline and forwards exit code.
            run2 = subprocess.run(
                [node, str(ro_npm / "bin" / "jam.mjs"), "--fail"],
                env=dict(
                    os.environ,
                    JAM_DOWNLOAD_BASE_URL="http://127.0.0.1:1",
                    JAM_CACHE_DIR=str(cache_dir),
                ),
                capture_output=True,
                text=True,
                check=False,
            )
            self.assertEqual(run2.returncode, 7)
            self.assertEqual(run2.stdout.strip(), "mock-jam --fail")

            # 5. Writable npm/vendor/ happy path.
            run_vendor = subprocess.run(
                [node, str(rw_npm / "bin" / "jam.mjs"), "--ok"],
                env=dict(
                    os.environ,
                    JAM_ALLOW_INSECURE_HTTP="1",
                    JAM_DOWNLOAD_BASE_URL=good_server.base_url,
                    JAM_CACHE_DIR=str(work / "unused-cache"),
                ),
                capture_output=True,
                text=True,
                check=False,
            )
            self.assertEqual(run_vendor.returncode, 0, run_vendor.stderr)
            self.assertTrue((rw_npm / "vendor" / dir_name / "bin" / "jam").exists())

            # 6. Signal forwarding terminates wrapper with SIGTERM (never exits 0).
            with subprocess.Popen(
                [node, str(ro_npm / "bin" / "jam.mjs"), "--wait-sigterm"],
                env=dict(os.environ, JAM_CACHE_DIR=str(cache_dir)),
                stdin=subprocess.DEVNULL,
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                text=True,
            ) as sig_child:
                try:
                    assert sig_child.stdout is not None
                    assert sig_child.stderr is not None
                    ready_line = sig_child.stdout.readline()
                    if "ready" not in ready_line:
                        err = sig_child.stderr.read()
                        self.fail(
                            f"Expected 'ready' on stdout, got {ready_line!r}; stderr={err!r}"
                        )
                    sig_child.send_signal(signal.SIGTERM)
                    rc = sig_child.wait(timeout=5.0)
                    self.assertEqual(rc, -signal.SIGTERM)
                finally:
                    if sig_child.poll() is None:
                        sig_child.kill()
                        sig_child.wait(timeout=5.0)
        finally:
            ro_npm.chmod(0o755)
            bad_server.close()
            dup_server.close()
            symlink_server.close()
            good_server.close()
            shutil.rmtree(work, ignore_errors=True)


if __name__ == "__main__":
    unittest.main()
