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


def _brew_openssl_prefix() -> Path | None:
    try:
        proc = subprocess.run(
            ["brew", "--prefix", "openssl@3"],
            capture_output=True,
            text=True,
            check=False,
        )
        prefix = proc.stdout.strip()
        if proc.returncode == 0 and prefix:
            return Path(prefix)
    except OSError:
        pass
    return None


def resolve_darwin_openssl_prefix(
    *,
    required_path: str = "include",
    fallback: str | None = None,
    prefer_brew: bool = False,
) -> Path:
    """Locate Homebrew OpenSSL 3 prefix on macOS."""
    hardcoded = (Path("/opt/homebrew/opt/openssl@3"), Path("/usr/local/opt/openssl@3"))
    if prefer_brew:
        brew = _brew_openssl_prefix()
        if brew is not None and (brew / required_path).exists():
            return brew
        for p in hardcoded:
            if (p / required_path).exists():
                return p
    else:
        for p in hardcoded:
            if (p / required_path).exists():
                return p
        brew = _brew_openssl_prefix()
        if brew is not None and (brew / required_path).exists():
            return brew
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


def write_atomic(path: Path | str, data: str | bytes, *, mode: int | None = None) -> None:
    """Atomically write text or bytes via a unique temp file in the same directory.

    Note: `NamedTemporaryFile` creates files with mode `0o600` unless `mode` is provided.
    """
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
        if mode is not None:
            os.chmod(tmp_name, mode)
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
    body: bytes | str | None = None,
    timeout: float = 5.0,
    host: str = "127.0.0.1",
) -> tuple[int, dict[str, str], str]:
    conn = http.client.HTTPConnection(host, port, timeout=timeout)
    try:
        payload = body.encode("utf-8") if isinstance(body, str) else body
        conn.request(method, path, body=payload, headers=headers or {})
        resp = conn.getresponse()
        resp_body = resp.read().decode("utf-8", errors="replace")
        return resp.status, {k.lower(): v for k, v in resp.getheaders()}, resp_body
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
    fallback_stdout: bool = True,
    max_err_chars: int | None = None,
    label: str | None = None,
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
        detail = (
            err
            if (err or not fallback_stdout)
            else proc.stdout.decode("utf-8", errors="replace")
        )
        if max_err_chars is not None and len(detail) > max_err_chars:
            detail = detail[:max_err_chars]
        prefix = label if label is not None else " ".join(cmd)
        suffix = f": {detail}" if detail else ""
        raise RuntimeError(f"{prefix} failed ({proc.returncode}){suffix}")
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
            bufsize=0,
            start_new_session=True,
        )
        try:
            self._thread = threading.Thread(target=self._drain, daemon=True)
            self._thread.start()
        except BaseException:
            self.stop()
            raise
        return self

    def __exit__(self, _exc_type: Any, _exc: Any, _tb: Any) -> None:
        self.stop()

    def stderr_text(self) -> str:
        with self._lock:
            return b"".join(self._chunks).decode("utf-8", errors="replace")

    def _check_exited(self) -> int | None:
        """Check whether the leader exited without reaping it (keeps pgid reserved)."""
        if self.proc is None:
            return None
        if self.proc.returncode is not None:
            return self.proc.returncode
        if hasattr(os, "waitid") and hasattr(os, "WNOWAIT"):
            try:
                res = os.waitid(
                    os.P_PID, self.proc.pid, os.WEXITED | os.WNOHANG | os.WNOWAIT
                )
            except (ChildProcessError, OSError):
                return self.proc.poll()
            if res is None:
                return None
            if res.si_code == os.CLD_EXITED:
                return int(res.si_status)
            return -int(res.si_status)
        return self.proc.poll()

    def _signal_group(self, sig: int) -> None:
        assert self.proc is not None
        try:
            os.killpg(self.proc.pid, sig)
        except (ProcessLookupError, PermissionError):
            # macOS raises EPERM when signaling a process group whose leader is a zombie.
            if self.proc.poll() is None:
                try:
                    if sig == signal.SIGKILL:
                        self.proc.kill()
                    else:
                        self.proc.terminate()
                except ProcessLookupError:
                    pass

    def stop(self, timeout: float = 2.0) -> None:
        if self.proc is None:
            return
        if self.proc.returncode is None:
            already_exited = self._check_exited() is not None
            self._signal_group(signal.SIGTERM)
            if already_exited and self._thread is not None and self._thread.is_alive():
                self._thread.join(timeout=min(timeout, 0.5))
                if self._thread.is_alive():
                    self._signal_group(signal.SIGKILL)
            try:
                self.proc.wait(timeout=timeout)
            except subprocess.TimeoutExpired:
                self._signal_group(signal.SIGKILL)
                self.proc.wait()
            except KeyboardInterrupt:
                self._signal_group(signal.SIGKILL)
                self.proc.wait()
                raise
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
        while True:
            rc = self._check_exited()
            if rc is not None:
                raise RuntimeError(
                    f"{self._cmd[0]} exited early ({rc}) before port {port}"
                )
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                break
            try:
                with socket.create_connection(
                    ("127.0.0.1", port), timeout=max(0.05, min(0.5, remaining))
                ):
                    return
            except OSError:
                time.sleep(min(0.02, max(0.0, deadline - time.monotonic())))
        rc = self._check_exited()
        if rc is not None:
            raise RuntimeError(f"{self._cmd[0]} exited early ({rc}) before port {port}")
        raise RuntimeError(
            f"{self._cmd[0]} on port {port} did not become ready within {timeout}s"
        )

    def wait_for_http(
        self,
        port: int,
        path: str,
        *,
        headers: dict[str, str] | None = None,
        timeout: float = 8.0,
        poll_interval: float = 0.025,
        label: str = "server",
    ) -> tuple[int, dict[str, str], str]:
        assert self.proc is not None
        deadline = time.monotonic() + timeout
        while True:
            rc = self._check_exited()
            if rc is not None:
                if self._thread is not None:
                    self._thread.join(timeout=0.2)
                raise RuntimeError(f"{label} exited early ({rc}): {self.stderr_text()}")
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                break
            try:
                return http_request(
                    port, path, headers=headers, timeout=max(0.05, min(1.0, remaining))
                )
            except (OSError, http.client.HTTPException):
                time.sleep(min(poll_interval, max(0.0, deadline - time.monotonic())))
        rc = self._check_exited()
        if rc is not None:
            if self._thread is not None:
                self._thread.join(timeout=0.2)
            raise RuntimeError(f"{label} exited early ({rc}): {self.stderr_text()}")
        raise RuntimeError(
            f"{label} on port {port} did not respond in time: {self.stderr_text()}"
        )
