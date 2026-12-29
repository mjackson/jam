"""Linux CPU topology parsing and physical-core placement checks."""

from __future__ import annotations

from collections.abc import Iterable
import re
from typing import TypeVar

T = TypeVar("T")

_RANGE_RE = re.compile(r"[0-9]+(-[0-9]+)?")
_DIGITS_RE = re.compile(r"[0-9]+")


def unique(items: Iterable[T]) -> list[T]:
    out = list(items)
    if len(set(out)) != len(out):
        raise ValueError("duplicate entries")
    return out


def _expand(mask: str) -> list[int]:
    expanded: list[int] = []
    for part in mask.split(","):
        if not _RANGE_RE.fullmatch(part):
            raise ValueError("invalid CPU list")
        bounds = part.split("-", 1)
        lo = int(bounds[0])
        hi = int(bounds[1]) if len(bounds) == 2 else lo
        if not (lo <= hi < 65536):
            raise ValueError("invalid CPU range")
        expanded.extend(range(lo, hi + 1))
    return unique(expanded)


def placement(
    topology: str,
    server_mask: str | None = None,
    client_mask: str | None = None,
) -> dict[str, list[int]]:
    cores: dict[int, str] = {}
    for line in topology.split("\n"):
        if not line or line.startswith("#"):
            continue
        fields = line.split(",")
        if len(fields) < 3 or not all(_DIGITS_RE.fullmatch(n) for n in fields[:3]):
            raise ValueError("missing Linux CPU topology")
        cpu, core, socket = fields[0], fields[1], fields[2]
        cores[int(cpu)] = f"{socket}:{core}"

    if not cores or bool(server_mask) != bool(client_mask):
        raise ValueError("set both CPU masks or neither")

    ids = list(cores.keys())
    last = cores[ids[-1]]
    client = _expand(client_mask) if client_mask else [i for i in ids if cores[i] == last]
    server = _expand(server_mask) if server_mask else [i for i in ids if cores[i] != last]

    if not server or not all(i in cores for i in (*server, *client)):
        raise ValueError("need distinct online CPUs")

    busy = {cores[i] for i in client}
    if not all(cores[i] not in busy for i in server):
        raise ValueError("client and server share a physical core")

    return {"server": server, "client": client}


def server_mask(server: list[int], threads: int) -> str:
    if type(threads) is not int or not (0 < threads <= len(server)):
        raise ValueError("invalid thread count")
    return str(server[0]) if threads == 1 else ",".join(str(x) for x in server)
