"""Shared stdlib-only helpers for Jam's repository scripts and harnesses."""

from __future__ import annotations

import hashlib
import http.client
import os
from pathlib import Path
import platform
import re
import signal
import socket
import subprocess
import sys
import tempfile
import threading
import time
from typing import Any

_TOOLCHAIN_RE = re.compile(r'toolchain:\s*"([^"]+)"')


def host_target() -> str:
    """Return `<os>-<arch>` normalized to Jam release target names."""
    os_name = "darwin" if sys.platform == "darwin" else (
        "linux" if sys.platform.startswith("linux") else sys.platform
    )
    machine = platform.machine().lower()
    if machine in ("arm64", "aarch64"):
        arch = "arm64"
    elif machine in ("x86_64", "amd64"):
        arch = "x64"
    else:
        arch = machine
    return f"{os_name}-{arch}"


def parse_toolchain_version(workspace_path: Path | str = "workspace.blood") -> str:
    """Extract the pinned Blood toolchain version from `workspace.blood`."""
    match = _TOOLCHAIN_RE.search(Path(workspace_path).read_text(encoding="utf-8"))
    if not match:
        raise RuntimeError(f"Could not find toolchain version in {workspace_path}")
    return match.group(1)


def resolve_darwin_openssl_prefix(
    *, required_subdir: str = "include", fallback: str | None = None
) -> Path:
    """Locate Homebrew OpenSSL 3 prefix on macOS."""
    for cand in ("/opt/homebrew/opt/openssl@3", "/usr/local/opt/openssl@3"):
        p = Path(cand)
        if (p / required_subdir).exists():
            return p
    try:
        proc = subprocess.run(
            ["brew", "--prefix", "openssl@3"],
            capture_output=True,
            text=True,
            check=False,
        )
        prefix = proc.stdout.strip()
        if proc.returncode == 0 and prefix and (Path(prefix) / required_subdir).exists():
            return Path(prefix)
    except OSError:
        pass
    if fallback is not None:
        return Path(fallback)
    raise RuntimeError(
        "Could not locate OpenSSL 3 on macOS. Install via `brew install openssl@3`."
    )


def sha256_bytes(data: bytes | str) -> str:
    raw = data.encode("utf-8") if isinstance(data, str) else data
    return hashlib.sha256(raw).hexdigest()


def sha256_file(path: Path | str) -> str:
    return sha256_bytes(Path(path).read_bytes())


def write_atomic(path: Path | str, data: str | bytes) -> None:
    """Atomically write text or bytes via a unique temp file in the same directory."""
    dest = Path(path)
    dest.parent.mkdir(parents=True, exist_ok=True)
    raw = data.encode("utf-8") if isinstance(data, str) else data
    tmp_name: str | None = None
    try:
        with tempfile.NamedTemporaryFile(
            mode="wb", dir=dest.parent, prefix=f".{dest.name}.", suffix=".tmp", delete=False
        ) as fh:
            tmp_name = fh.name
            fh.write(raw)
        os.replace(tmp_name, dest)
        tmp_name = None
    finally:
        if tmp_name is not None:
            Path(tmp_name).unlink(missing_ok=True)


def free_port() -> int:
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as srv:
        srv.bind(("127.0.0.1", 0))
        return int(srv.getsockname()[1])


def http_request(
    port: int,
    path: str,
    *,
    method: str = "GET",
    headers: dict[str, str] | None = None,
    timeout: float = 5.0,
    host: str = "127.0.0.1",
) -> tuple[int, dict[str, str], str]:
    conn = http.client.HTTPConnection(host, port, timeout=timeout)
    try:
        conn.request(method, path, headers=headers or {})
        resp = conn.getresponse()
        body = resp.read().decode("utf-8", errors="replace")
        return resp.status, {k.lower(): v for k, v in resp.getheaders()}, body
    finally:
        conn.close()


def run_checked(
    cmd: list[str],
    *,
    cwd: Path | str | None = None,
    env: dict[str, str] | None = None,
    input_bytes: bytes | None = None,
    timeout: float | None = None,
    inherit_stderr: bool = False,
) -> bytes:
    """Run a command, returning raw stdout bytes or raising RuntimeError with stderr."""
    proc = subprocess.run(
        cmd,
        cwd=cwd,
        env=env,
        stdin=subprocess.DEVNULL if input_bytes is None else None,
        input=input_bytes,
        stdout=subprocess.PIPE,
        stderr=None if inherit_stderr else subprocess.PIPE,
        timeout=timeout,
        check=False,
    )
    if proc.returncode != 0:
        err = "" if inherit_stderr else proc.stderr.decode("utf-8", errors="replace")
        detail = err or proc.stdout.decode("utf-8", errors="replace")
        raise RuntimeError(f"{' '.join(cmd)} failed ({proc.returncode}): {detail}")
    return proc.stdout


class ManagedProcess:
    """Context manager for a local server subprocess with locked stderr draining."""

    def __init__(
        self,
        cmd: list[str],
        *,
        executable: str | None = None,
        cwd: Path | str | None = None,
        env: dict[str, str] | None = None,
    ) -> None:
        self._cmd = cmd
        self._executable = executable
        self._cwd = cwd
        self._env = env
        self.proc: subprocess.Popen[bytes] | None = None
        self._chunks: list[bytes] = []
        self._lock = threading.Lock()
        self._thread: threading.Thread | None = None

    def _drain(self) -> None:
        assert self.proc is not None and self.proc.stderr is not None
        try:
            while data := self.proc.stderr.read(4096):
                with self._lock:
                    self._chunks.append(data)
        finally:
            self.proc.stderr.close()

    def __enter__(self) -> ManagedProcess:
        self.proc = subprocess.Popen(
            self._cmd,
            executable=self._executable,
            cwd=self._cwd,
            env=self._env,
            stdin=subprocess.DEVNULL,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.PIPE,
            start_new_session=True,
        )
        self._thread = threading.Thread(target=self._drain, daemon=True)
        self._thread.start()
        return self

    def __exit__(self, _exc_type: Any, _exc: Any, _tb: Any) -> None:
        self.stop()

    def stderr_text(self) -> str:
        with self._lock:
            return b"".join(self._chunks).decode("utf-8", errors="replace")

    def stop(self, timeout: float = 2.0) -> None:
        if self.proc is None:
            return
        if self.proc.poll() is None:
            try:
                os.killpg(self.proc.pid, signal.SIGTERM)
            except ProcessLookupError:
                pass
            else:
                try:
                    self.proc.wait(timeout=timeout)
                except subprocess.TimeoutExpired:
                    try:
                        os.killpg(self.proc.pid, signal.SIGKILL)
                    except ProcessLookupError:
                        pass
                    self.proc.wait()
        if self._thread is not None:
            self._thread.join(timeout=1.0)
        if (
            self.proc.stderr is not None
            and not self.proc.stderr.closed
            and (self._thread is None or not self._thread.is_alive())
        ):
            self.proc.stderr.close()

    def wait_for_port(self, port: int, timeout: float = 5.0) -> None:
        assert self.proc is not None
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            if self.proc.poll() is not None:
                raise RuntimeError(
                    f"{self._cmd[0]} exited early ({self.proc.returncode}) before port {port}"
                )
            try:
                with socket.create_connection(("127.0.0.1", port), timeout=0.5):
                    return
            except OSError:
                time.sleep(0.02)
        raise RuntimeError(f"{self._cmd[0]} on port {port} did not become ready within {timeout}s")

    def wait_for_http(
        self,
        port: int,
        path: str,
        *,
        headers: dict[str, str] | None = None,
        timeout: float = 8.0,
        label: str = "server",
    ) -> tuple[int, dict[str, str], str]:
        assert self.proc is not None
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            if self.proc.poll() is not None:
                if self._thread is not None:
                    self._thread.join(timeout=1.0)
                raise RuntimeError(
                    f"{label} exited early ({self.proc.returncode}): {self.stderr_text()}"
                )
            try:
                return http_request(port, path, headers=headers, timeout=1.0)
            except (OSError, http.client.HTTPException):
                time.sleep(0.025)
        raise RuntimeError(f"{label} on port {port} did not respond in time: {self.stderr_text()}")
