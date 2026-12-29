"""GitHub REST API and npm registry helpers for release automation."""

from __future__ import annotations

import json
import os
import re
import time
from typing import Any
from urllib.error import HTTPError, URLError
from urllib.parse import quote, urlencode
from urllib.request import Request, urlopen

from .changes import get_github_repo

TRANSIENT_STATUSES: frozenset[int] = frozenset({408, 429, 500, 502, 503, 504})
_REPO_RE = re.compile(r"^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$")
FETCH_TIMEOUT_SEC = 30
MAX_RESPONSE_BYTES = 10 * 1024 * 1024
_READ_CHUNK_BYTES = 65536


class GitHubError(RuntimeError):
    def __init__(self, message: str, status: int | None = None) -> None:
        super().__init__(message)
        self.status = status


def _get_owner_repo() -> tuple[str, str]:
    repo_full = get_github_repo()
    if not _REPO_RE.match(repo_full):
        raise ValueError(f'Invalid GITHUB_REPOSITORY: "{repo_full}"')
    owner, repo = repo_full.split("/", 1)
    return owner, repo


def _get_token() -> str:
    token = os.environ.get("GITHUB_TOKEN")
    if not token:
        raise RuntimeError("GITHUB_TOKEN environment variable is required")
    return token


def _read_text_with_limit(response: Any, max_bytes: int, label: str) -> str:
    content_length = response.headers.get("Content-Length")
    if content_length:
        try:
            if int(content_length) > max_bytes:
                raise ValueError(
                    f"Response from {label} exceeds maximum allowed size ({max_bytes} bytes)"
                )
        except ValueError as exc:
            if "exceeds maximum" in str(exc):
                raise

    chunks: list[bytes] = []
    total = 0
    while True:
        chunk = response.read(_READ_CHUNK_BYTES)
        if not chunk:
            break
        total += len(chunk)
        if total > max_bytes:
            raise ValueError(
                f"Response from {label} exceeds maximum allowed size ({max_bytes} bytes)"
            )
        chunks.append(chunk)
    return b"".join(chunks).decode("utf-8", errors="replace")


def github_request(
    method: str,
    api_path: str,
    body: dict[str, Any] | None = None,
    *,
    allow_not_found: bool = False,
    base_url: str = "https://api.github.com",
) -> Any:
    url = f"{base_url}{api_path}"
    headers = {
        "Accept": "application/vnd.github+json",
        "Authorization": f"Bearer {_get_token()}",
        "User-Agent": "jam-release-scripts",
        "X-GitHub-Api-Version": "2022-11-28",
    }
    data: bytes | None = None
    if body is not None:
        headers["Content-Type"] = "application/json"
        data = json.dumps(body).encode("utf-8")

    last_error: BaseException | None = None
    for attempt in range(1, 4):
        try:
            req = Request(url, data=data, headers=headers, method=method)
            with urlopen(req, timeout=FETCH_TIMEOUT_SEC) as response:
                if response.status == 204:
                    return None
                text = _read_text_with_limit(
                    response, MAX_RESPONSE_BYTES, f"{method} {api_path}"
                )
                return json.loads(text)
        except HTTPError as err:
            try:
                if allow_not_found and err.code == 404:
                    return None
                text = _read_text_with_limit(
                    err, MAX_RESPONSE_BYTES, f"{method} {api_path}"
                )
            finally:
                err.close()
            wrapped = GitHubError(
                f"GitHub API {method} {api_path} failed ({err.code}): {text}",
                status=err.code,
            )
            if err.code in TRANSIENT_STATUSES and attempt < 3:
                last_error = wrapped
                time.sleep(1.0 * (2 ** (attempt - 1)))
                continue
            raise wrapped from err
        except (URLError, TimeoutError, OSError, json.JSONDecodeError) as err:
            last_error = err
            if attempt == 3:
                raise
            time.sleep(1.0 * (2 ** (attempt - 1)))
    assert last_error is not None
    raise last_error


def find_open_pr(head_branch: str, base_branch: str = "main") -> dict[str, Any] | None:
    owner, repo = _get_owner_repo()
    params = urlencode(
        {
            "state": "open",
            "head": f"{owner}:{head_branch}",
            "base": base_branch,
        }
    )
    pulls = github_request("GET", f"/repos/{owner}/{repo}/pulls?{params}")
    return pulls[0] if pulls else None


def create_pr(*, title: str, body: str, head: str, base: str) -> dict[str, Any]:
    owner, repo = _get_owner_repo()
    return github_request(
        "POST",
        f"/repos/{owner}/{repo}/pulls",
        {"title": title, "body": body, "head": head, "base": base},
    )


def update_pr(pr_number: int, *, title: str, body: str) -> dict[str, Any]:
    owner, repo = _get_owner_repo()
    return github_request(
        "PATCH",
        f"/repos/{owner}/{repo}/pulls/{pr_number}",
        {"title": title, "body": body},
    )


def close_pr(pr_number: int, comment: str | None = None) -> dict[str, Any]:
    owner, repo = _get_owner_repo()
    if comment:
        github_request(
            "POST",
            f"/repos/{owner}/{repo}/issues/{pr_number}/comments",
            {"body": comment},
        )
    return github_request(
        "PATCH", f"/repos/{owner}/{repo}/pulls/{pr_number}", {"state": "closed"}
    )


def get_release_by_tag(tag: str) -> dict[str, Any] | None:
    owner, repo = _get_owner_repo()
    return github_request(
        "GET",
        f"/repos/{owner}/{repo}/releases/tags/{quote(tag, safe='')}",
        allow_not_found=True,
    )


def is_npm_version_published(
    package_name: str,
    version: str,
    *,
    registry_url: str = "https://registry.npmjs.org",
) -> bool:
    encoded = quote(package_name, safe="")
    url = f"{registry_url}/{encoded}"
    last_error: BaseException | None = None
    for attempt in range(1, 4):
        try:
            req = Request(
                url,
                headers={"Accept": "application/vnd.npm.install-v1+json"},
                method="GET",
            )
            with urlopen(req, timeout=FETCH_TIMEOUT_SEC) as response:
                text = _read_text_with_limit(response, MAX_RESPONSE_BYTES, url)
                data = json.loads(text)
                versions = data.get("versions") if isinstance(data, dict) else None
                return isinstance(versions, dict) and version in versions
        except HTTPError as err:
            try:
                if err.code == 404:
                    return False
                err_code = err.code
            finally:
                err.close()
            wrapped = GitHubError(
                f"Failed to query npm registry for {package_name}: HTTP {err_code}",
                status=err_code,
            )
            if err_code in TRANSIENT_STATUSES and attempt < 3:
                last_error = wrapped
                time.sleep(1.0 * (2 ** (attempt - 1)))
                continue
            raise wrapped from err
        except (URLError, TimeoutError, OSError, json.JSONDecodeError) as err:
            last_error = err
            if attempt == 3:
                raise
            time.sleep(1.0 * (2 ** (attempt - 1)))
    assert last_error is not None
    raise last_error
