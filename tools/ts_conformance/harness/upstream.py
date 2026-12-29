"""Shared pinned TypeScript 7.1.2 checkout and Go reference builder."""

from __future__ import annotations

import hashlib
from pathlib import Path
import platform
import re
import shutil
import subprocess
import sys

VERSION = "7.1.2"
REVISION = "715a8bf8d11b6ffac48be74167ea8caefa09e7a7"
REPO = ".cache/typescript.git"

_REPO_CHECKED = False
_OPTION_RE = re.compile(r"^//\s*@([A-Za-z0-9_]+)\s*:\s*(.*)")


def _raw_git(*args: str) -> str:
    proc = subprocess.run(
        ["git", "--git-dir", REPO, *args],
        capture_output=True,
        check=False,
    )
    if proc.returncode != 0:
        err = proc.stderr.decode("utf-8", errors="replace")
        raise RuntimeError(f"git {' '.join(args)} failed ({proc.returncode}): {err}")
    return proc.stdout.decode("utf-8", errors="replace")


def ensure_repo() -> None:
    global _REPO_CHECKED
    if _REPO_CHECKED:
        return
    repo_path = Path(REPO)
    if not repo_path.exists():
        repo_path.parent.mkdir(parents=True, exist_ok=True)
        subprocess.run(
            [
                "git",
                "clone",
                "--bare",
                "--depth=1",
                "--branch",
                f"v{VERSION}",
                "https://github.com/microsoft/TypeScript.git",
                REPO,
            ],
            check=True,
        )
    head = _raw_git("rev-parse", "HEAD").strip()
    if head != REVISION:
        raise AssertionError(
            f"unexpected TypeScript checkout: expected {REVISION}, got {head}"
        )
    _REPO_CHECKED = True


def git(*args: str) -> str:
    ensure_repo()
    return _raw_git(*args)


def read(path: str) -> str:
    return git("show", f"{REVISION}:tsc/testdata/{path}").replace("\r\n", "\n")


def _cases(*dirs: str) -> list[str]:
    root = "tsc/testdata/tests/cases/"
    out = git("ls-tree", "-r", "--name-only", REVISION, *(root + d for d in dirs))
    return [
        line[len(root) :]
        for line in out.strip().split("\n")
        if line and line.endswith(".ts")
    ]


def scanner_cases() -> list[str]:
    cases = _cases("conformance/scanner")
    if len(cases) != 35:
        raise AssertionError(
            f"review scanner fixture set when changing TypeScript versions (got {len(cases)})"
        )
    return cases


def numeric_cases() -> list[str]:
    cases = _cases(
        "conformance/es6/binaryAndOctalIntegerLiteral",
        "conformance/parser/ecmascript2021/numericSeparators",
    )
    if len(cases) != 16:
        raise AssertionError(
            f"review numeric fixture set when changing TypeScript versions (got {len(cases)})"
        )
    return cases


def _ensure_reference_sources(root: Path, cwd: Path) -> None:
    if (cwd / "internal").exists() and (cwd / "cmd" / "tsc").exists():
        return
    root.mkdir(parents=True, exist_ok=True)
    archive = root / "reference.tar"
    git(
        "archive",
        f"--output={archive}",
        REVISION,
        "tsc/internal",
        "tsc/cmd",
        "tsc/go.mod",
        "tsc/go.sum",
        "LICENSE.txt",
        "NOTICE.txt",
    )
    subprocess.run(["tar", "-xf", str(archive), "-C", str(root)], check=True)
    archive.unlink(missing_ok=True)


def _node_like_platform() -> str:
    if sys.platform == "darwin":
        return "darwin"
    if sys.platform.startswith("linux"):
        return "linux"
    return sys.platform


def _node_like_arch() -> str:
    m = platform.machine().lower()
    return "arm64" if m in ("arm64", "aarch64") else ("x64" if m in ("x86_64", "amd64") else m)


def build_reference(name: str) -> str:
    root = Path(".cache") / f"ts-reference-{REVISION}"
    cwd = root / "tsc"
    binary = root / f"ts-{name}"
    adapters = [f"{name}.go"]
    if name == "corpus":
        adapters.append("traces.go")

    h = hashlib.sha256()
    h.update(f"{_node_like_platform()}:{_node_like_arch()}:{REVISION}:{cwd.resolve()}\n".encode("utf-8"))
    harness_dir = Path("tools/ts_conformance/harness")
    for source in adapters:
        h.update(f"{source}\0".encode("utf-8"))
        h.update((harness_dir / source).read_bytes())
    digest = h.hexdigest()
    stamp = Path(f"{binary}.sha256")
    if binary.exists() and stamp.exists() and stamp.read_text(encoding="utf-8").strip() == digest:
        if not (cwd / "go.mod").exists():
            cwd.mkdir(parents=True, exist_ok=True)
            (cwd / "go.mod").write_text(git("show", f"{REVISION}:tsc/go.mod"), encoding="utf-8")
        return str(binary.resolve())

    _ensure_reference_sources(root, cwd)
    for source in adapters:
        shutil.copy2(harness_dir / source, cwd / source)
    subprocess.run(["go", "build", "-o", str(binary.resolve()), *adapters], cwd=cwd, check=True)
    stamp.write_text(digest + "\n", encoding="utf-8")
    return str(binary.resolve())


def build_tsc() -> str:
    root = Path(".cache") / f"ts-reference-{REVISION}"
    cwd = root / "tsc"
    binary = root / "ts-tsc"
    _ensure_reference_sources(root, cwd)

    h = hashlib.sha256()
    h.update(
        f"{_node_like_platform()}:{_node_like_arch()}:{REVISION}:{cwd.resolve()}\ntsc-binary\n".encode(
            "utf-8"
        )
    )
    digest = h.hexdigest()
    stamp = Path(f"{binary}.sha256")
    if binary.exists() and stamp.exists() and stamp.read_text(encoding="utf-8").strip() == digest:
        return str(binary.resolve())

    subprocess.run(["go", "build", "-o", str(binary.resolve()), "./cmd/tsc"], cwd=cwd, check=True)
    stamp.write_text(digest + "\n", encoding="utf-8")
    return str(binary.resolve())


def inputs(path: str, raw: str | None = None) -> list[dict[str, str]]:
    text = read(f"tests/cases/{path}") if raw is None else raw
    if text.startswith("\ufeff"):
        text = text[1:]
    units: list[dict[str, str]] = []
    name = Path(path).name
    source = ""
    virtual = False
    for line in text.split("\n"):
        opt = _OPTION_RE.match(line)
        if opt:
            if opt.group(1).lower() == "filename":
                if virtual or source:
                    units.append({"name": name, "source": source})
                name = Path(opt.group(2).strip()).name
                virtual = True
                source = ""
        else:
            if source:
                source += "\n"
            source += line
    units.append({"name": name, "source": source})
    return units
