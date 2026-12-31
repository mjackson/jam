"""GitHub REST API and npm registry helpers for release automation."""

from __future__ import annotations

import http.client
import json
import os
import re
import time
from typing import Any
from urllib.error import HTTPError, URLError
from urllib.parse import quote, urlencode, urlsplit
from urllib.request import HTTPRedirectHandler, Request, build_opener

from .changes import get_github_repo

GITHUB_API_BASE = "https://api.github.com"
NPM_REGISTRY_BASE = "https://registry.npmjs.org"
TRANSIENT_STATUSES: frozenset[int] = frozenset({408, 429, 500, 502, 503, 504})
_REPO_RE = re.compile(r"[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+")
FETCH_TIMEOUT_SEC = 30
MAX_RESPONSE_BYTES = 10 * 1024 * 1024
_READ_CHUNK_BYTES = 65536


def _origin(url: str) -> tuple[str, str, int | None]:
    parts = urlsplit(url)
    scheme = parts.scheme.lower()
    host = (parts.hostname or "").lower()
    port = parts.port
    if port is None:
        if scheme == "https":
            port = 443
        elif scheme == "http":
            port = 80
    return scheme, host, port


class _SafeRedirectHandler(HTTPRedirectHandler):
    """Strip Authorization when following a redirect across origins or schemes."""

    def redirect_request(self, req, fp, code, msg, headers, newurl):
        new_req = super().redirect_request(req, fp, code, msg, headers, newurl)
        if new_req is None:
            return None
        if _origin(req.full_url) != _origin(new_req.full_url):
            for hdr_map in (new_req.headers, new_req.unredirected_hdrs):
                for key in [k for k in list(hdr_map) if k.lower() == "authorization"]:
                    hdr_map.pop(key, None)
        return new_req


_OPENER = build_opener(_SafeRedirectHandler())


class _HttpError(RuntimeError):
    def __init__(self, message: str, status: int | None = None) -> None:
        super().__init__(message)
        self.status = status


def _get_owner_repo() -> tuple[str, str]:
    repo_full = get_github_repo()
    if not _REPO_RE.fullmatch(repo_full):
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
    declared: int | None = None
    if content_length:
        try:
            declared = int(content_length)
        except ValueError:
            declared = None
    if declared is not None and declared > max_bytes:
        raise ValueError(
            f"Response from {label} exceeds maximum allowed size ({max_bytes} bytes)"
        )

    chunks: list[bytes] = []
    total = 0
    while chunk := response.read(_READ_CHUNK_BYTES):
        total += len(chunk)
        if total > max_bytes:
            raise ValueError(
                f"Response from {label} exceeds maximum allowed size ({max_bytes} bytes)"
            )
        chunks.append(chunk)
    return b"".join(chunks).decode("utf-8", errors="replace")


def _fetch_json(
    method: str,
    url: str,
    *,
    headers: dict[str, str],
    label: str,
    source: str,
    body: dict[str, Any] | None = None,
    allow_not_found: bool = False,
    include_error_body: bool = True,
) -> Any:
    data: bytes | None = None
    if body is not None:
        headers = {**headers, "Content-Type": "application/json"}
        data = json.dumps(body).encode("utf-8")

    last_error: BaseException | None = None
    for attempt in range(1, 4):
        try:
            req = Request(url, data=data, headers=headers, method=method)
            with _OPENER.open(req, timeout=FETCH_TIMEOUT_SEC) as response:
                if response.status == 204:
                    return None
                text = _read_text_with_limit(response, MAX_RESPONSE_BYTES, source)
                return json.loads(text)
        except HTTPError as err:
            try:
                if allow_not_found and err.code == 404:
                    return None
                text = ""
                if include_error_body:
                    try:
                        text = _read_text_with_limit(err, MAX_RESPONSE_BYTES, source)
                    except (OSError, http.client.HTTPException):
                        text = ""
                err_code = err.code
            finally:
                err.close()
            msg = (
                f"{label} failed ({err_code}): {text}"
                if include_error_body
                else f"{label}: HTTP {err_code}"
            )
            wrapped = _HttpError(msg, status=err_code)
            if err_code in TRANSIENT_STATUSES and attempt < 3:
                last_error = wrapped
                time.sleep(1.0 * (2 ** (attempt - 1)))
                continue
            raise wrapped from err
        except (
            URLError,
            TimeoutError,
            OSError,
            http.client.HTTPException,
            json.JSONDecodeError,
        ) as err:
            last_error = err
            if attempt == 3:
                raise
            time.sleep(1.0 * (2 ** (attempt - 1)))
    assert last_error is not None
    raise last_error


def _github_request(
    method: str,
    api_path: str,
    body: dict[str, Any] | None = None,
    *,
    allow_not_found: bool = False,
) -> Any:
    return _fetch_json(
        method,
        f"{GITHUB_API_BASE}{api_path}",
        headers={
            "Accept": "application/vnd.github+json",
            "Authorization": f"Bearer {_get_token()}",
            "User-Agent": "jam-release-scripts",
            "X-GitHub-Api-Version": "2022-11-28",
        },
        label=f"GitHub API {method} {api_path}",
        source=f"{method} {api_path}",
        body=body,
        allow_not_found=allow_not_found,
        include_error_body=True,
    )


def find_open_pr(head_branch: str, base_branch: str = "main") -> dict[str, Any] | None:
    owner, repo = _get_owner_repo()
    params = urlencode(
        {
            "state": "open",
            "head": f"{owner}:{head_branch}",
            "base": base_branch,
        }
    )
    pulls = _github_request("GET", f"/repos/{owner}/{repo}/pulls?{params}")
    return pulls[0] if pulls else None


def create_pr(*, title: str, body: str, head: str, base: str) -> dict[str, Any]:
    owner, repo = _get_owner_repo()
    return _github_request(
        "POST",
        f"/repos/{owner}/{repo}/pulls",
        {"title": title, "body": body, "head": head, "base": base},
    )


def update_pr(pr_number: int, *, title: str, body: str) -> dict[str, Any]:
    owner, repo = _get_owner_repo()
    return _github_request(
        "PATCH",
        f"/repos/{owner}/{repo}/pulls/{pr_number}",
        {"title": title, "body": body},
    )


def close_pr(pr_number: int, comment: str | None = None) -> dict[str, Any]:
    owner, repo = _get_owner_repo()
    if comment:
        _github_request(
            "POST",
            f"/repos/{owner}/{repo}/issues/{pr_number}/comments",
            {"body": comment},
        )
    return _github_request(
        "PATCH", f"/repos/{owner}/{repo}/pulls/{pr_number}", {"state": "closed"}
    )


def get_release_by_tag(tag: str) -> dict[str, Any] | None:
    owner, repo = _get_owner_repo()
    return _github_request(
        "GET",
        f"/repos/{owner}/{repo}/releases/tags/{quote(tag, safe='')}",
        allow_not_found=True,
    )


def get_commit_ci_gate_status(
    commit_sha: str, *, check_name: str = "CI Gate"
) -> tuple[bool, str]:
    """Check whether the latest GitHub Actions `check_name` check run on `commit_sha` succeeded."""
    owner, repo = _get_owner_repo()
    runs: list[dict[str, Any]] = []
    max_pages = 20
    for page in range(1, max_pages + 1):
        params = urlencode({"check_name": check_name, "per_page": 100, "page": page})
        data = _github_request(
            "GET",
            f"/repos/{owner}/{repo}/commits/{quote(commit_sha, safe='')}/check-runs?{params}",
        )
        page_runs = data.get("check_runs", []) if isinstance(data, dict) else []
        if not isinstance(page_runs, list):
            break
        runs.extend(r for r in page_runs if isinstance(r, dict))
        total_count = int(data.get("total_count") or 0) if isinstance(data, dict) else 0
        if len(page_runs) < 100 or (total_count > 0 and len(runs) >= total_count):
            break

    gh_runs = [
        r for r in runs if (r.get("app") or {}).get("slug") == "github-actions"
    ]
    if not gh_runs:
        return False, f"no GitHub Actions '{check_name}' check run found for {commit_sha[:12]}"

    latest = max(gh_runs, key=lambda r: int(r.get("id") or 0))
    status = str(latest.get("status") or "unknown")
    if status != "completed":
        return (
            False,
            f"latest '{check_name}' for {commit_sha[:12]} has not completed "
            f"(status={status}, check_run={latest.get('id')})",
        )

    conclusion = str(latest.get("conclusion") or "")
    if conclusion == "success":
        return True, f"'{check_name}' succeeded for {commit_sha[:12]} (check_run={latest.get('id')})"
    return (
        False,
        f"latest '{check_name}' for {commit_sha[:12]} concluded '{conclusion}' "
        f"(check_run={latest.get('id')})",
    )


def is_npm_version_published(package_name: str, version: str) -> bool:
    url = f"{NPM_REGISTRY_BASE}/{quote(package_name, safe='')}"
    data = _fetch_json(
        "GET",
        url,
        headers={"Accept": "application/vnd.npm.install-v1+json"},
        label=f"Failed to query npm registry for {package_name}",
        source=url,
        allow_not_found=True,
        include_error_body=False,
    )
    if not isinstance(data, dict):
        return False
    versions = data.get("versions")
    return isinstance(versions, dict) and version in versions
