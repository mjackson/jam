"""Offline unit tests for bench/box/benchbox and bench/box/build.sh.

Never touch the live checkout's session or cloud account.
"""

from __future__ import annotations

import base64
import hashlib
import json
import os
from pathlib import Path
import shutil
import stat
import subprocess
import tempfile
import unittest

BOX_DIR = Path(__file__).resolve().parent


def _write_executable(path: Path, content: str) -> None:
    path.write_text(content, encoding="utf-8")
    path.chmod(path.stat().st_mode | stat.S_IXUSR | stat.S_IXGRP | stat.S_IXOTH)


class TestBenchbox(unittest.TestCase):
    def _setup_sandbox(self, tmp: Path) -> tuple[Path, dict[str, str]]:
        subprocess.run(["git", "init", "-q", str(tmp)], check=True)
        for name in ("benchbox", "self-destruct.sh", "cloud-init-session.yaml"):
            shutil.copy2(BOX_DIR / name, tmp / name)
        for exe in ("benchbox", "self-destruct.sh"):
            p = tmp / exe
            p.chmod(p.stat().st_mode | stat.S_IXUSR)

        _write_executable(
            tmp / "hcloud",
            """#!/usr/bin/env bash
set -eu
case "$*" in
  "server list -o json") cat servers ;;
  "server delete 123") echo "$2 $3" >> deleted; echo '[]' > servers ;;
  *) echo "unexpected cloud command: $*" >&2; exit 1 ;;
esac
""",
        )
        env = dict(os.environ)
        env["HOME"] = str(tmp)
        env["HCLOUD_TOKEN"] = "offline-sentinel"
        env["PATH"] = f"{tmp}:{env.get('PATH', '')}"
        return tmp / "benchbox", env

    def test_render(self) -> None:
        with tempfile.TemporaryDirectory() as tmp_str:
            tmp = Path(tmp_str)
            benchbox, env = self._setup_sandbox(tmp)
            proc = subprocess.run(
                [str(benchbox), "render"],
                cwd=tmp,
                env=env,
                capture_output=True,
                text=True,
                check=True,
            )
            userdata = proc.stdout
            self.assertNotIn("@@", userdata)
            self.assertNotIn("offline-sentinel", userdata)
            expected_b64 = base64.b64encode(
                (tmp / "self-destruct.sh").read_bytes()
            ).decode("ascii")
            self.assertIn(f'content: "{expected_b64}"', userdata)
            self.assertIn("enable --now jam-bench-self-destruct.timer", userdata)

            for bad_ttl in ("0", "9"):
                bad_env = dict(env, JAM_BENCH_BOX_TTL_HOURS=bad_ttl)
                bad = subprocess.run(
                    [str(benchbox), "render"],
                    cwd=tmp,
                    env=bad_env,
                    capture_output=True,
                    text=True,
                    check=False,
                )
                self.assertNotEqual(bad.returncode, 0)

    def test_destroy_label_identity_and_already_gone(self) -> None:
        with tempfile.TemporaryDirectory() as tmp_str:
            tmp = Path(tmp_str)
            benchbox, env = self._setup_sandbox(tmp)
            state_dir = tmp / ".cache" / "bench"
            state_dir.mkdir(parents=True)
            state = state_dir / "box.json"
            servers = tmp / "servers"

            def record() -> None:
                state.write_text(
                    json.dumps({"name": "jam-blood-abc", "ip": "192.0.2.1", "id": "123"}),
                    encoding="utf-8",
                )

            # Wrong managed-by label must refuse to delete.
            record()
            servers.write_text(
                json.dumps(
                    [
                        {
                            "id": 123,
                            "name": "jam-blood-abc",
                            "public_net": {"ipv4": {"ip": "192.0.2.1"}},
                            "labels": {"managed-by": "other", "session": "jam-blood-abc"},
                        }
                    ]
                ),
                encoding="utf-8",
            )
            bad = subprocess.run(
                [str(benchbox), "destroy"],
                cwd=tmp,
                env=env,
                capture_output=True,
                text=True,
                check=False,
            )
            self.assertNotEqual(bad.returncode, 0)
            self.assertTrue(state.exists())
            self.assertFalse((tmp / "deleted").exists())

            # Matching label deletes cleanly and removes local state.
            servers.write_text(
                json.dumps(
                    [
                        {
                            "id": 123,
                            "name": "jam-blood-abc",
                            "public_net": {"ipv4": {"ip": "192.0.2.1"}},
                            "labels": {
                                "managed-by": "jam-blood-benchbox",
                                "session": "jam-blood-abc",
                            },
                        }
                    ]
                ),
                encoding="utf-8",
            )
            subprocess.run(
                [str(benchbox), "destroy"], cwd=tmp, env=env, check=True, capture_output=True
            )
            self.assertFalse(state.exists())

            # Already-gone session clears state cleanly without calling delete again.
            record()
            subprocess.run(
                [str(benchbox), "destroy"], cwd=tmp, env=env, check=True, capture_output=True
            )
            self.assertFalse(state.exists())
            self.assertEqual((tmp / "deleted").read_text(encoding="utf-8").strip(), "delete 123")

    def test_http_pull_and_validation(self) -> None:
        with tempfile.TemporaryDirectory() as tmp_str:
            tmp = Path(tmp_str)
            benchbox, env = self._setup_sandbox(tmp)
            state_dir = tmp / ".cache" / "bench"
            state_dir.mkdir(parents=True)
            (state_dir / "box.json").write_text(
                json.dumps({"name": "jam-blood-abc", "ip": "192.0.2.1", "id": "123"}),
                encoding="utf-8",
            )
            (tmp / "servers").write_text(
                json.dumps(
                    [
                        {
                            "id": 123,
                            "name": "jam-blood-abc",
                            "public_net": {"ipv4": {"ip": "192.0.2.1"}},
                            "labels": {
                                "managed-by": "jam-blood-benchbox",
                                "session": "jam-blood-abc",
                            },
                        }
                    ]
                ),
                encoding="utf-8",
            )
            _write_executable(
                tmp / "ssh",
                """#!/usr/bin/env bash
set -eu
test -z "${HCLOUD_TOKEN:-}"
file=${!#}
[[ $file == *" cat results/study/"* ]]
if [[ $file == *raw.jsonl && -f drop-read ]]; then
  rm drop-read
  echo partial
  exit 255
fi
cat "remote/${file##*/}"
""",
            )
            remote = tmp / "remote"
            remote.mkdir()
            files = ("README.md", "metadata.json", "raw.jsonl", "summary.csv", "report.md")
            checksum_lines = []
            for name in files:
                data = f"{name}\n".encode("utf-8")
                (remote / name).write_bytes(data)
                checksum_lines.append(f"{hashlib.sha256(data).hexdigest()}  {name}\n")
            (remote / "checksums.txt").write_text("".join(checksum_lines), encoding="utf-8")

            # Corrupt file must fail checksum verification without publishing result.
            (remote / "raw.jsonl").write_text("raw.jsonl\ncorrupt\n", encoding="utf-8")
            bad = subprocess.run(
                [str(benchbox), "http-pull", "study"],
                cwd=tmp,
                env=env,
                capture_output=True,
                text=True,
                check=False,
            )
            self.assertNotEqual(bad.returncode, 0)
            self.assertFalse((state_dir / "results" / "study").exists())

            # Transient dropped read retries once and publishes complete verified files.
            (remote / "raw.jsonl").write_text("raw.jsonl\n", encoding="utf-8")
            (tmp / "drop-read").write_text("", encoding="utf-8")
            subprocess.run(
                [str(benchbox), "http-pull", "study"],
                cwd=tmp,
                env=env,
                capture_output=True,
                check=True,
            )
            self.assertFalse((tmp / "drop-read").exists())
            dest = state_dir / "results" / "study"
            for name in (*files, "checksums.txt"):
                self.assertEqual((dest / name).read_bytes(), (remote / name).read_bytes())

            # Duplicate pull, identical http-ab names, and path traversal must fail.
            for args in (
                ["http-pull", "study"],
                ["http-ab", "same", "same"],
                ["http-pull", "../study"],
            ):
                res = subprocess.run(
                    [str(benchbox), *args],
                    cwd=tmp,
                    env=env,
                    capture_output=True,
                    text=True,
                    check=False,
                )
                self.assertNotEqual(res.returncode, 0)

    def test_build_sh(self) -> None:
        with tempfile.TemporaryDirectory() as tmp_str:
            tmp = Path(tmp_str)
            _, env = self._setup_sandbox(tmp)
            (tmp / "src" / "tools" / "bench").mkdir(parents=True)
            (tmp / "bins").mkdir(parents=True)
            (tmp / "src" / "workspace.blood").write_text(
                'Workspace {\n    toolchain: "0.0.22"\n}\n', encoding="utf-8"
            )
            (tmp / "src" / "tools" / "bench" / "package.blood").write_text("", encoding="utf-8")
            (tmp / "revision").write_text("rev-trial\n", encoding="utf-8")
            _write_executable(
                tmp / "blood",
                """#!/usr/bin/env bash
set -eu
printf '%s\\n' "$*" >> "$(dirname "$0")/blood.log"
case "${1:-}" in
  --version) echo "blood 0.0.22 (mock)" ;;
  pkg) exit 0 ;;
  build)
    out=""
    prev=""
    for a in "$@"; do
      if [ "$prev" = "-o" ]; then out="$a"; fi
      prev="$a"
    done
    test -n "$out"
    if [ "${FAIL_BUILD:-0}" = "1" ]; then exit 1; fi
    printf '#!/bin/sh\\necho mock\\n' > "$out"
    chmod +x "$out"
    ;;
  *) exit 1 ;;
esac
""",
            )
            for cmd in ("clang", "ld.lld", "readelf"):
                _write_executable(tmp / cmd, f'#!/bin/sh\necho "{cmd} $*"\n')

            build_sh = BOX_DIR / "build.sh"
            subprocess.run(
                ["bash", str(build_sh), "trial"],
                cwd=tmp,
                env=env,
                capture_output=True,
                check=True,
            )
            self.assertTrue((tmp / "bins" / "trial").is_file())
            self.assertTrue((tmp / "bins" / "trial.d" / "jam").is_file())
            self.assertTrue((tmp / "bins" / "trial-bench").is_file())
            self.assertTrue((tmp / "bins" / "trial.d" / "jam-bench").is_file())
            self.assertEqual(
                (tmp / "bins" / "trial.rev").read_text(encoding="utf-8").strip(), "rev-trial"
            )
            toolchain_txt = (tmp / "bins" / "trial.toolchain").read_text(encoding="utf-8")
            self.assertIn("readelf -p .comment", toolchain_txt)
            blood_log = (tmp / "blood.log").read_text(encoding="utf-8")
            self.assertIn("pkg fetch\n", blood_log)
            self.assertIn("build --release --lto thin --opt 3 jam.main -o ", blood_log)
            self.assertIn("build --release --lto thin --opt 3 jam_bench.main -o ", blood_log)

            # Without tools/bench/package.blood, jam-bench must not be built or symlinked.
            (tmp / "blood.log").write_text("", encoding="utf-8")
            (tmp / "src" / "tools" / "bench" / "package.blood").unlink()
            subprocess.run(
                ["bash", str(build_sh), "no-bench"],
                cwd=tmp,
                env=env,
                capture_output=True,
                check=True,
            )
            self.assertTrue((tmp / "bins" / "no-bench").is_file())
            self.assertTrue((tmp / "bins" / "no-bench.d" / "jam").is_file())
            self.assertFalse((tmp / "bins" / "no-bench-bench").exists())
            self.assertFalse((tmp / "bins" / "no-bench.d" / "jam-bench").exists())
            self.assertNotIn("jam_bench.main", (tmp / "blood.log").read_text(encoding="utf-8"))

            # Failed builds must not leave partial bins/bad artifacts behind.
            fail_env = dict(env, FAIL_BUILD="1")
            res = subprocess.run(
                ["bash", str(build_sh), "bad"],
                cwd=tmp,
                env=fail_env,
                capture_output=True,
                check=False,
            )
            self.assertNotEqual(res.returncode, 0)
            self.assertFalse((tmp / "bins" / "bad").exists())
            self.assertFalse((tmp / "bins" / "bad.d").exists())
            self.assertFalse((tmp / "bins" / "bad-bench").exists())

    def test_hcloud_stderr_empty_env_token_strip_and_null_list(self) -> None:
        with tempfile.TemporaryDirectory() as tmp_str:
            tmp = Path(tmp_str)
            benchbox, env = self._setup_sandbox(tmp)

            # 1. hcloud stderr must propagate directly to caller on failure.
            _write_executable(
                tmp / "hcloud",
                """#!/usr/bin/env bash
set -eu
echo "mock hcloud unauthorized" >&2
exit 1
""",
            )
            res = subprocess.run(
                [str(benchbox), "list"],
                cwd=tmp,
                env=env,
                capture_output=True,
                text=True,
                check=False,
            )
            self.assertNotEqual(res.returncode, 0)
            self.assertIn("mock hcloud unauthorized", res.stderr)

            # 2. JSON null fields in `list` format as empty strings, not "None".
            _write_executable(
                tmp / "hcloud",
                """#!/usr/bin/env bash
set -eu
echo '[{"id":1,"name":"jam-blood-abc","status":"running","server_type":{"name":"ccx33"},"created":null,"labels":{"ttl-hours":null}}]'
""",
            )
            listed = subprocess.run(
                [str(benchbox), "list"],
                cwd=tmp,
                env=env,
                capture_output=True,
                text=True,
                check=True,
            )
            self.assertNotIn("None", listed.stdout)
            self.assertEqual(
                listed.stdout.rstrip("\n"), "1\tjam-blood-abc\trunning\tccx33\t\t"
            )

            # 3. Empty JAM_BENCH_BOX_TTL_HOURS falls back to default 2, and
            #    HCLOUD_TOKEN is stripped before invoking git during render.
            token_marker = tmp / "git-saw-token"
            real_git = shutil.which("git")
            assert real_git is not None
            _write_executable(
                tmp / "git",
                f"""#!/usr/bin/env bash
set -eu
if [ -n "${{HCLOUD_TOKEN:-}}" ]; then echo leaked > "{token_marker}"; fi
exec "{real_git}" "$@"
""",
            )
            empty_ttl_env = dict(env, JAM_BENCH_BOX_TTL_HOURS="")
            rendered = subprocess.run(
                [str(benchbox), "render"],
                cwd=tmp,
                env=empty_ttl_env,
                capture_output=True,
                text=True,
                check=True,
            )
            self.assertNotIn("@@", rendered.stdout)
            self.assertFalse(token_marker.exists())


if __name__ == "__main__":
    unittest.main()
