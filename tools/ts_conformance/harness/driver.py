"""Build the Blood `jam-ts-conformance` driver and read raw TypeScript blobs."""

from __future__ import annotations

import hashlib
import os
from pathlib import Path
import platform
import subprocess
import sys

from upstream import REPO, ensure_repo

TIMEOUT_SEC = 30


def _blood_bin() -> str:
    env_blood = os.environ.get("BLOOD")
    if env_blood:
        return env_blood
    return ".cache/blood" if Path(".cache/blood").exists() else "blood"


def _collect_files(directory: Path, out: list[Path] | None = None) -> list[Path]:
    acc = [] if out is None else out
    for entry in sorted(directory.iterdir(), key=lambda p: p.name):
        if entry.is_dir():
            _collect_files(entry, acc)
        elif not entry.name.endswith("_tests.blood"):
            acc.append(entry)
    return acc


def _driver_fingerprint(compiler: str) -> str:
    h = hashlib.sha256()
    h.update(f"{sys.platform}:{platform.machine()}\n".encode("utf-8"))
    ver = subprocess.check_output([compiler, "--version"])
    h.update(ver)
    for manifest in (
        "workspace.blood",
        "packages/ts/package.blood",
        "tools/ts_conformance/package.blood",
    ):
        h.update(f"{manifest}\0".encode("utf-8"))
        h.update(Path(manifest).read_bytes())
    for src_root in ("packages/ts/src", "tools/ts_conformance/src"):
        for file_path in _collect_files(Path(src_root)):
            h.update(f"{file_path.as_posix()}\0".encode("utf-8"))
            h.update(file_path.read_bytes())
    return h.hexdigest()


def build_driver() -> str:
    blood = _blood_bin()
    compiler = str(Path(blood).resolve()) if "/" in blood else blood
    Path(".cache").mkdir(parents=True, exist_ok=True)
    binary = Path(".cache/jam-ts-conformance").resolve()
    stamp = Path(f"{binary}.sha256")
    digest = _driver_fingerprint(compiler)
    if binary.exists() and stamp.exists() and stamp.read_text(encoding="utf-8").strip() == digest:
        return str(binary)
    subprocess.run(
        [compiler, "build", "--release", "jam_ts_conformance.main", "-o", str(binary)],
        timeout=180,
        check=True,
    )
    stamp.write_text(digest + "\n", encoding="utf-8")
    return str(binary)


def sources(batch: list[dict[str, str]], invalid: set[str]) -> list[list[str]]:
    """Read raw git blobs by size, matching Node's `isUtf8` + `TextDecoder` behavior."""
    ensure_repo()
    payload = "".join(f"{c['id']}\n" for c in batch).encode("ascii")
    data = subprocess.run(
        ["git", "--git-dir", REPO, "cat-file", "--batch"],
        input=payload,
        stdout=subprocess.PIPE,
        timeout=TIMEOUT_SEC,
        check=True,
    ).stdout

    at = 0
    pairs: list[list[str]] = []
    for item in batch:
        item_id = item["id"]
        path = item["path"]
        end = data.index(b"\n", at)
        header = data[at:end].decode("ascii")
        blob_hash, blob_type, size_str = header.split(" ")
        if blob_hash != item_id:
            raise AssertionError(f"hash mismatch: expected {item_id}, got {blob_hash}")
        if blob_type != "blob":
            raise AssertionError(f"expected blob for {path}, got {blob_type}")
        size = int(size_str)
        raw = data[end + 1 : end + 1 + size]
        at = end + 1 + size
        if data[at : at + 1] != b"\n":
            raise AssertionError(f"missing trailing newline after blob {path}")
        at += 1

        if raw[:2] == b"\xff\xfe":
            text = raw[2:].decode("utf-16-le", errors="replace")
        elif raw[:2] == b"\xfe\xff":
            text = raw[2:].decode("utf-16-be", errors="replace")
        else:
            try:
                text = raw.decode("utf-8-sig")
            except UnicodeDecodeError:
                invalid.add(path)
                pairs.append([path, ""])
                continue
        pairs.append([path, text])

    if at != len(data):
        raise AssertionError(f"trailing bytes in git cat-file output: {at} != {len(data)}")
    return pairs
