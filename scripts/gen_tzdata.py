#!/usr/bin/env python3
"""Generate immutable pure-Blood IANA TZDB tables (`packages/web/src/web_tz_data.blood`).

Downloads and caches the pinned IANA TZDB release tarball under `.cache/tzdata/`
with SHA-256 verification, compiles TZif files with `zic -b slim`, validates
every zone and transition, and emits compact `.rodata` `[u8; N]` arrays.

Usage:
    python3 scripts/gen_tzdata.py          # regenerate packages/web/src/web_tz_data.blood
    python3 scripts/gen_tzdata.py --check  # verify generated file matches byte-for-byte
"""

from __future__ import annotations

import argparse
from datetime import datetime, timezone
import gzip
import hashlib
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tarfile
import tempfile
import urllib.request

TZDB_VERSION = "2026f"
TZDB_URL = f"https://data.iana.org/time-zones/releases/tzdata{TZDB_VERSION}.tar.gz"
TZDB_SHA256 = "01b4a91cec5167ed48c11e8ab78f2048cead78ce94b0cafcad0ae8c5a3044d3d"

SOURCE_FILES: tuple[str, ...] = (
    "africa",
    "antarctica",
    "asia",
    "australasia",
    "europe",
    "northamerica",
    "southamerica",
    "etcetera",
    "factory",
    "backward",
)

# Per ECMA-402 / Temporal, UTC is the primary identifier for all UTC/GMT aliases.
UTC_ALIAS_TARGETS: frozenset[str] = frozenset({
    "UTC",
    "Etc/UTC",
    "Etc/GMT",
})

# Valid in IANA tzdata, but excluded from ECMA-402 Intl.supportedValuesOf("timeZone").
NON_CANONICAL_ZONES: frozenset[str] = frozenset({
    "Factory",
})

REPO_ROOT = Path(__file__).resolve().parent.parent
CACHE_DIR = REPO_ROOT / ".cache" / "tzdata"
OUT_PATH = REPO_ROOT / "packages" / "web" / "src" / "web_tz_data.blood"


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def ensure_tzdata_tarball() -> Path:
    CACHE_DIR.mkdir(parents=True, exist_ok=True)
    tar_path = CACHE_DIR / f"tzdata{TZDB_VERSION}.tar.gz"
    if tar_path.is_file() and sha256_file(tar_path) == TZDB_SHA256:
        return tar_path

    tmp_path = CACHE_DIR / f"tzdata{TZDB_VERSION}.tar.gz.tmp.{os.getpid()}"
    try:
        print(f"Downloading {TZDB_URL} ...", file=sys.stderr)
        urllib.request.urlretrieve(TZDB_URL, tmp_path)
        got = sha256_file(tmp_path)
        if got != TZDB_SHA256:
            raise RuntimeError(
                f"SHA-256 mismatch for {TZDB_URL}: got {got}, expected {TZDB_SHA256}"
            )
        tmp_path.replace(tar_path)
    finally:
        if tmp_path.exists():
            tmp_path.unlink()
    return tar_path


def find_zic() -> str:
    zic = shutil.which("zic")
    if zic:
        return zic
    for cand in ("/usr/sbin/zic", "/sbin/zic"):
        if os.path.isfile(cand) and os.access(cand, os.X_OK):
            return cand
    raise RuntimeError("`zic` not found on PATH or /usr/sbin/zic")


def parse_links(src_dir: Path) -> tuple[set[str], dict[str, str]]:
    zones: set[str] = set()
    links: dict[str, str] = {}
    for fn in SOURCE_FILES:
        for raw_line in (src_dir / fn).read_text(encoding="utf-8").splitlines():
            line = raw_line.split("#", 1)[0].rstrip()
            if not line:
                continue
            parts = line.split()
            if parts[0] == "Zone":
                zones.add(parts[1])
            elif parts[0] == "Link":
                links[parts[2]] = parts[1]
    return zones, links


def resolve_canonical_name(name: str, zones: set[str], links: dict[str, str]) -> str:
    if name in UTC_ALIAS_TARGETS:
        return "UTC"
    cur = name
    seen: set[str] = set()
    while cur in links:
        if cur in seen:
            raise RuntimeError(f"Link cycle detected involving {name!r}")
        seen.add(cur)
        cur = links[cur]
    if cur in UTC_ALIAS_TARGETS:
        return "UTC"
    if cur not in zones:
        raise RuntimeError(f"Link target {cur!r} for {name!r} is not a Zone")
    return cur


def parse_tzif(data: bytes) -> tuple[list[int], list[int], list[tuple[int, int, str]], str]:
    if data[:4] != b"TZif":
        raise RuntimeError("Invalid TZif magic")

    def read_counts(off: int) -> tuple[int, int, int, int, int, int]:
        return struct.unpack(">6I", data[off + 20 : off + 44])

    isut, isstd, leap, timec, typec, charc = read_counts(0)
    off = 44 + timec * 4 + timec + typec * 6 + charc + leap * 8 + isstd + isut
    if data[off : off + 4] != b"TZif":
        raise RuntimeError("Missing TZif v2/v3 block")
    isut, isstd, leap, timec, typec, charc = read_counts(off)
    p = off + 44
    times = list(struct.unpack(f">{timec}q", data[p : p + timec * 8]))
    p += timec * 8
    tidxs = list(data[p : p + timec])
    p += timec
    raw_types = [struct.unpack(">iBB", data[p + i * 6 : p + (i + 1) * 6]) for i in range(typec)]
    p += typec * 6
    abbrs = data[p : p + charc]
    p += charc
    p += leap * 12 + isstd + isut
    if data[p : p + 1] != b"\n":
        raise RuntimeError("Missing POSIX TZ footer start newline")
    end = data.index(b"\n", p + 1)
    posix = data[p + 1 : end].decode("ascii")
    res_types: list[tuple[int, int, str]] = []
    for utoff, isdst, aidx in raw_types:
        nul = abbrs.index(0, aidx)
        res_types.append((utoff, 1 if isdst else 0, abbrs[aidx:nul].decode("ascii")))
    return times, tidxs, res_types, posix


def _parse_posix_name(s: str, i: int) -> tuple[str, int]:
    if i < len(s) and s[i] == "<":
        end = s.index(">", i + 1)
        return s[i + 1 : end], end + 1
    start = i
    while i < len(s) and s[i].isalpha():
        i += 1
    if i == start:
        raise RuntimeError(f"Expected POSIX tz abbr at {i} in {s!r}")
    return s[start:i], i


def _parse_posix_offset(s: str, i: int) -> tuple[int, int]:
    sign = 1
    if i < len(s) and s[i] in "+-":
        sign = -1 if s[i] == "-" else 1
        i += 1
    start = i
    while i < len(s) and s[i].isdigit():
        i += 1
    if i == start:
        raise RuntimeError(f"Expected POSIX hours at {i} in {s!r}")
    hours = int(s[start:i])
    mins = 0
    secs = 0
    if i < len(s) and s[i] == ":":
        i += 1
        ms = i
        while i < len(s) and s[i].isdigit():
            i += 1
        mins = int(s[ms:i])
        if i < len(s) and s[i] == ":":
            i += 1
            ss = i
            while i < len(s) and s[i].isdigit():
                i += 1
            secs = int(s[ss:i])
    return sign * (hours * 3600 + mins * 60 + secs), i


def _parse_posix_rule(s: str, i: int) -> tuple[tuple[int, int, int, int], int]:
    if i >= len(s) or s[i] != "M":
        raise RuntimeError(f"Only M-format POSIX rules supported, got {s[i:]!r} in {s!r}")
    i += 1
    end = s.find("/", i)
    end_comma = s.find(",", i)
    if end == -1 or (end_comma != -1 and end_comma < end):
        date_end = end_comma if end_comma != -1 else len(s)
    else:
        date_end = end
    m_str, n_str, d_str = s[i:date_end].split(".")
    m, n, d = int(m_str), int(n_str), int(d_str)
    if not (1 <= m <= 12 and 1 <= n <= 5 and 0 <= d <= 6):
        raise RuntimeError(f"Invalid POSIX M-rule {s[i:date_end]!r} in {s!r}")
    i = date_end
    if i < len(s) and s[i] == "/":
        i += 1
        time_s, i = _parse_posix_offset(s, i)
    else:
        time_s = 2 * 3600
    return (m, n, d, time_s), i


def parse_posix_tz(
    s: str,
) -> tuple[tuple[int, int, str], tuple[int, int, str], bool, tuple[int, int, int, int], tuple[int, int, int, int]]:
    """Parse TZif v2/v3 POSIX TZ string into `(std_ttinfo, dst_ttinfo, has_dst, start, end)`."""
    std_abbr, i = _parse_posix_name(s, 0)
    std_posix_off, i = _parse_posix_offset(s, i)
    std_utoff = -std_posix_off
    if i == len(s):
        std_info = (std_utoff, 0, std_abbr)
        return std_info, std_info, False, (0, 0, 0, 0), (0, 0, 0, 0)

    dst_abbr, i = _parse_posix_name(s, i)
    if i < len(s) and s[i] != ",":
        dst_posix_off, i = _parse_posix_offset(s, i)
        dst_utoff = -dst_posix_off
    else:
        dst_utoff = std_utoff + 3600

    if i >= len(s) or s[i] != ",":
        raise RuntimeError(f"Expected ',' in POSIX TZ {s!r}")
    start_rule, i = _parse_posix_rule(s, i + 1)
    if i >= len(s) or s[i] != ",":
        raise RuntimeError(f"Expected second ',' in POSIX TZ {s!r}")
    end_rule, i = _parse_posix_rule(s, i + 1)
    if i != len(s):
        raise RuntimeError(f"Trailing bytes in POSIX TZ {s!r} at {i}")

    return (std_utoff, 0, std_abbr), (dst_utoff, 1, dst_abbr), True, start_rule, end_rule


def _days_from_civil(y: int, m: int, d: int) -> int:
    y -= 1 if m <= 2 else 0
    era = y // 400 if y >= 0 else (y - 399) // 400
    yoe = y - era * 400
    mp = m + (-3 if m > 2 else 9)
    doy = (153 * mp + 2) // 5 + d - 1
    doe = yoe * 365 + yoe // 4 - yoe // 100 + doy
    return era * 146097 + doe - 719468


def _is_leap(y: int) -> bool:
    return (y % 4 == 0 and y % 100 != 0) or (y % 400 == 0)


def _days_in_month(y: int, m: int) -> int:
    if m in (1, 3, 5, 7, 8, 10, 12):
        return 31
    if m in (4, 6, 9, 11):
        return 30
    return 29 if _is_leap(y) else 28


def _posix_rule_utc(year: int, rule: tuple[int, int, int, int], prev_utoff_s: int) -> int:
    m, n, d, time_s = rule
    first_day = _days_from_civil(year, m, 1)
    dim = _days_in_month(year, m)
    dow1 = (first_day + 4) % 7  # 1970-01-01 was Thursday (4)
    if n == 5:
        last_dow = (dow1 + dim - 1) % 7
        dom = dim - ((last_dow - d + 7) % 7)
    else:
        off = (d - dow1 + 7) % 7
        dom = 1 + off + (n - 1) * 7
    return (first_day + dom - 1) * 86400 + time_s - prev_utoff_s


def encode_uvarint(u: int) -> bytes:
    assert u >= 0
    out = bytearray()
    while u >= 0x80:
        out.append((u & 0x7F) | 0x80)
        u >>= 7
    out.append(u)
    return bytes(out)


def ascii_lower(s: str) -> bytes:
    return bytes((b | 0x20) if 65 <= b <= 90 else b for b in s.encode("ascii"))


def format_u8_array(name: str, data: bytes, per_line: int = 32) -> list[str]:
    lines = [f"priv const {name}: [u8; {len(data)}] = ["]
    for off in range(0, len(data), per_line):
        chunk = data[off : off + per_line]
        lines.append("    " + ",".join(f"{b}u8" for b in chunk) + ",")
    lines.append("]")
    return lines


def _eval_posix_at(
    ep: int,
    std_info: tuple[int, int, str],
    dst_info: tuple[int, int, str],
    has_dst: bool,
    sr: tuple[int, int, int, int],
    er: tuple[int, int, int, int],
) -> tuple[int, int, str]:
    if not has_dst:
        return std_info
    yr = datetime.fromtimestamp(ep, tz=timezone.utc).year
    events: list[tuple[int, tuple[int, int, str]]] = []
    for y in (yr - 1, yr, yr + 1):
        events.append((_posix_rule_utc(y, sr, std_info[0]), dst_info))
        events.append((_posix_rule_utc(y, er, dst_info[0]), std_info))
    events.sort(key=lambda x: x[0])
    chosen = std_info
    for ev_t, ev_info in events:
        if ev_t <= ep:
            chosen = ev_info
    return chosen


def slim_transitions(
    times: list[int],
    tidxs: list[int],
    res_types: list[tuple[int, int, str]],
    posix: str,
) -> tuple[list[int], list[int], list[tuple[int, int, str]]]:
    """Deterministically slim redundant trailing transitions matching the POSIX TZ footer.

    Avoids `zic 2022g -b slim` bugs (e.g. America/Ojinaga 2022-10-30) and guarantees
    identical output across `zic` versions on macOS and Linux.
    """
    std_info, dst_info, has_dst, sr, er = parse_posix_tz(posix)
    if not times:
        return times, tidxs, res_types

    cut = len(times)
    while cut > 0:
        idx = cut - 1
        t = times[idx]
        cur_info = res_types[tidxs[idx]]
        if _eval_posix_at(t, std_info, dst_info, has_dst, sr, er) != cur_info:
            break
        # Also verify the pre-transition state matches POSIX so dropping `t`
        # leaves no discrepancy between `times[idx-1]` and `t`.
        if idx > 0:
            prev_info = res_types[tidxs[idx - 1]]
            if _eval_posix_at(t - 1, std_info, dst_info, has_dst, sr, er) != prev_info:
                break
        else:
            prev_info = res_types[0]
            if _eval_posix_at(t - 1, std_info, dst_info, has_dst, sr, er) != prev_info:
                break
        cut -= 1

    # Always keep the first non-matching transition so `t >= times[last]` is exact
    # when the transition itself disagrees with POSIX (e.g. America/Ojinaga).
    if cut < len(times):
        # Verify dropping `cut..len(times)` preserves the state at `times[cut-1]`
        if cut > 0:
            lt = times[cut - 1]
            if _eval_posix_at(lt, std_info, dst_info, has_dst, sr, er) != res_types[tidxs[cut - 1]]:
                cut += 1
        else:
            # All transitions agree with POSIX: also ensure init_tt matches POSIX before times[0]
            if _eval_posix_at(times[0] - 1, std_info, dst_info, has_dst, sr, er) != res_types[0]:
                cut = 1

    new_times = times[:cut]
    new_tidxs = tidxs[:cut]

    # Compact unused ttinfos while keeping res_types[0] as the initial type (for t < times[0])
    used: list[int] = [0]
    seen: dict[int, int] = {0: 0}
    for old_lt in new_tidxs:
        if old_lt not in seen:
            seen[old_lt] = len(used)
            used.append(old_lt)
    new_types = [res_types[i] for i in used]
    remapped_tidxs = [seen[i] for i in new_tidxs]
    return new_times, remapped_tidxs, new_types


def build_tzdata_module() -> tuple[str, dict[str, int | str]]:
    tar_path = ensure_tzdata_tarball()
    zic = find_zic()

    with tempfile.TemporaryDirectory() as td:
        sdir = Path(td) / "src"
        odir = Path(td) / "out"
        sdir.mkdir()
        odir.mkdir()
        with tarfile.open(tar_path, "r:gz") as tf:
            tf.extractall(sdir, filter="data")

        zones, links = parse_links(sdir)
        cmd = [zic, "-b", "fat", "-d", str(odir)] + [str(sdir / fn) for fn in SOURCE_FILES]
        subprocess.run(cmd, check=True)

        all_names = sorted(
            (p.relative_to(odir).as_posix() for p in odir.rglob("*") if p.is_file()),
            key=lambda s: (ascii_lower(s), s.encode("ascii")),
        )
        # Ensure zero case-insensitive collisions
        lowered = [ascii_lower(n) for n in all_names]
        if len(lowered) != len(set(lowered)):
            raise RuntimeError("Case-insensitive collision in IANA zone names")

        name_to_idx = {n: i for i, n in enumerate(all_names)}

        # String pools & deduplicated tables
        abbr_blob = bytearray()
        abbr_map: dict[str, tuple[int, int]] = {}

        def intern_abbr(ab: str) -> tuple[int, int]:
            if ab in abbr_map:
                return abbr_map[ab]
            raw = ab.encode("ascii")
            if len(raw) > 255 or len(abbr_blob) > 65535:
                raise RuntimeError("abbr pool overflow")
            off = len(abbr_blob)
            abbr_blob.extend(raw)
            abbr_map[ab] = (off, len(raw))
            return off, len(raw)

        ttinfo_blob = bytearray()
        ttinfo_map: dict[tuple[int, int, str], int] = {}

        def intern_ttinfo(info: tuple[int, int, str]) -> int:
            if info in ttinfo_map:
                return ttinfo_map[info]
            utoff, isdst, ab = info
            aoff, alen = intern_abbr(ab)
            idx = len(ttinfo_map)
            if idx > 65535:
                raise RuntimeError("ttinfo pool overflow")
            ttinfo_blob.extend(struct.pack("<iHBB", utoff, aoff, alen, isdst))
            ttinfo_map[info] = idx
            return idx

        posix_blob = bytearray()
        posix_map: dict[str, int] = {}

        def intern_posix(ps: str) -> int:
            if ps in posix_map:
                return posix_map[ps]
            std_info, dst_info, has_dst, sr, er = parse_posix_tz(ps)
            std_idx = intern_ttinfo(std_info)
            dst_idx = intern_ttinfo(dst_info)
            idx = len(posix_map)
            if idx > 65535:
                raise RuntimeError("posix pool overflow")
            posix_blob.extend(
                struct.pack(
                    "<HHBBBBiBBBBi",
                    std_idx,
                    dst_idx,
                    1 if has_dst else 0,
                    sr[0],
                    sr[1],
                    sr[2],
                    sr[3],
                    er[0],
                    er[1],
                    er[2],
                    0,
                    er[3],
                )
            )
            posix_map[ps] = idx
            return idx

        body_table = bytearray()
        body_blob = bytearray()
        body_map: dict[tuple[tuple[int, ...], tuple[int, ...], tuple[tuple[int, int, str], ...], str], int] = {}

        # Parsed zone records for self-verification
        parsed_zones: list[tuple[str, list[int], list[int], list[tuple[int, int, str]], str]] = []

        zone_entries = bytearray()
        names_blob = bytearray()
        canon_indices: list[tuple[bytes, int]] = []

        for zidx, name in enumerate(all_names):
            raw_tzif = (odir / name).read_bytes()
            raw_times, raw_tidxs, raw_res_types, posix = parse_tzif(raw_tzif)
            times, tidxs, res_types = slim_transitions(raw_times, raw_tidxs, raw_res_types, posix)
            parsed_zones.append((name, times, tidxs, res_types, posix))

            bkey = (tuple(times), tuple(tidxs), tuple(res_types), posix)
            if bkey in body_map:
                bidx = body_map[bkey]
            else:
                bidx = len(body_map)
                body_map[bkey] = bidx
                pidx = intern_posix(posix)
                local_globals = [intern_ttinfo(rt) for rt in res_types]
                if len(local_globals) > 255:
                    raise RuntimeError(f"Too many local types in {name}")
                init_tt = local_globals[0]
                if not times:
                    trans_off = 0
                    tidx_off = 0
                else:
                    trans_off = len(body_blob)
                    body_blob.extend(struct.pack("<q", times[0]))
                    for i in range(1, len(times)):
                        d = times[i] - times[i - 1]
                        if d <= 0:
                            raise RuntimeError(f"Non-monotonic transitions in {name}")
                        if d % 60 == 0:
                            body_blob.extend(encode_uvarint((d // 60) << 1))
                        else:
                            body_blob.extend(encode_uvarint((d << 1) | 1))
                    tidx_off = len(body_blob)
                    for gidx in local_globals:
                        body_blob.extend(struct.pack("<H", gidx))
                    body_blob.extend(bytes(tidxs))

                body_table.extend(
                    struct.pack(
                        "<IIHHHBB",
                        trans_off,
                        tidx_off,
                        len(times),
                        pidx,
                        init_tt,
                        len(local_globals),
                        0,
                    )
                )

            raw_name = name.encode("ascii")
            if len(raw_name) > 255 or len(names_blob) > 65535:
                raise RuntimeError("names pool overflow")
            noff = len(names_blob)
            names_blob.extend(raw_name)

            canon_name = resolve_canonical_name(name, zones, links)
            canon_idx = name_to_idx[canon_name]
            is_canon = (canon_idx == zidx) and (name not in NON_CANONICAL_ZONES)
            flags = 1 if is_canon else 0
            zone_entries.extend(struct.pack("<HBBHH", noff, len(raw_name), flags, canon_idx, bidx))
            if is_canon:
                canon_indices.append((raw_name, zidx))

        # Sort canonical indices in ECMA-402 code-unit (ASCII lexicographical) order
        canon_indices.sort(key=lambda item: item[0])
        canon_order = bytearray()
        for _, zidx in canon_indices:
            canon_order.extend(struct.pack("<H", zidx))

        # Self-verify transition reconstruction and POSIX footer continuity against parsed TZif
        _self_verify(
            parsed_zones,
            zone_entries,
            body_table,
            body_blob,
            ttinfo_blob,
            abbr_blob,
            posix_blob,
            odir,
        )

    all_raw = (
        bytes(names_blob)
        + bytes(zone_entries)
        + bytes(canon_order)
        + bytes(abbr_blob)
        + bytes(ttinfo_blob)
        + bytes(posix_blob)
        + bytes(body_table)
        + bytes(body_blob)
    )
    raw_bytes = len(all_raw)
    gz_bytes = len(gzip.compress(all_raw, compresslevel=9, mtime=0))
    data_sha256 = hashlib.sha256(all_raw).hexdigest()

    if raw_bytes > 140 * 1024:
        raise RuntimeError(f"TZ data raw size {raw_bytes} exceeds 140 KB budget")
    if gz_bytes > 60 * 1024:
        raise RuntimeError(f"TZ data gzipped size {gz_bytes} exceeds 60 KB budget")

    header_lines = [
        "namespace jam_web",
        "",
        "// Generated by `python3 scripts/gen_tzdata.py` — DO NOT EDIT BY HAND.",
        f"// Source: IANA TZDB {TZDB_VERSION} ({TZDB_URL})",
        f"// Source SHA-256: {TZDB_SHA256}",
        f"// Blob SHA-256:   {data_sha256}",
        f"// Size: {raw_bytes} bytes raw ({raw_bytes / 1024:.1f} KiB), {gz_bytes} bytes gzipped ({gz_bytes / 1024:.1f} KiB)",
        f"// Zones: {len(all_names)} ({len(canon_indices)} canonical), Bodies: {len(body_map)}, TTInfos: {len(ttinfo_map)}, POSIX rules: {len(posix_map)}, Abbrs: {len(abbr_map)}",
        "",
        f'pub const TZ_DB_VERSION: str = "{TZDB_VERSION}"',
        f"priv const TZ_ZONE_COUNT: u64 = {len(all_names)}u64",
        f"priv const TZ_CANON_COUNT: u64 = {len(canon_indices)}u64",
        f"priv const TZ_BODY_COUNT: u64 = {len(body_map)}u64",
        f"priv const TZ_TTINFO_COUNT: u64 = {len(ttinfo_map)}u64",
        f"priv const TZ_POSIX_COUNT: u64 = {len(posix_map)}u64",
        "",
    ]

    sections = [
        ("TZ_NAMES", bytes(names_blob)),
        ("TZ_ZONES", bytes(zone_entries)),
        ("TZ_CANON_ORDER", bytes(canon_order)),
        ("TZ_ABBRS", bytes(abbr_blob)),
        ("TZ_TTINFOS", bytes(ttinfo_blob)),
        ("TZ_POSIX_RULES", bytes(posix_blob)),
        ("TZ_BODIES", bytes(body_table)),
        ("TZ_BODY_BLOB", bytes(body_blob)),
    ]
    out_lines = list(header_lines)
    for sym, blob in sections:
        out_lines.extend(format_u8_array(sym, blob))
        out_lines.append("")

    stats: dict[str, int | str] = {
        "version": TZDB_VERSION,
        "sha256": TZDB_SHA256,
        "blob_sha256": data_sha256,
        "raw_bytes": raw_bytes,
        "gz_bytes": gz_bytes,
        "zones": len(all_names),
        "canonical": len(canon_indices),
        "bodies": len(body_map),
        "ttinfos": len(ttinfo_map),
        "posix": len(posix_map),
        "abbrs": len(abbr_map),
    }
    return "\n".join(out_lines), stats


def _read_uvarint(blob: bytes, p: int) -> tuple[int, int]:
    val = 0
    shift = 0
    while True:
        b = blob[p]
        p += 1
        val |= (b & 0x7F) << shift
        if (b & 0x80) == 0:
            return val, p
        shift += 7


def _lookup_ttinfo(ttinfo_blob: bytes, abbr_blob: bytes, idx: int) -> tuple[int, int, str]:
    utoff, aoff, alen, isdst = struct.unpack_from("<iHBB", ttinfo_blob, idx * 8)
    abbr = abbr_blob[aoff : aoff + alen].decode("ascii")
    return utoff, isdst, abbr


def _self_verify(
    parsed_zones: list[tuple[str, list[int], list[int], list[tuple[int, int, str]], str]],
    zone_entries: bytes,
    body_table: bytes,
    body_blob: bytes,
    ttinfo_blob: bytes,
    abbr_blob: bytes,
    posix_blob: bytes,
    odir: Path,
) -> None:
    for zidx, (name, times, tidxs, res_types, posix) in enumerate(parsed_zones):
        _, _, _, _, bidx = struct.unpack_from("<HBBHH", zone_entries, zidx * 8)
        trans_off, tidx_off, trans_count, pidx, init_tt, type_count, _ = struct.unpack_from(
            "<IIHHHBB", body_table, bidx * 16
        )
        assert trans_count == len(times), (name, trans_count, len(times))
        assert type_count == len(res_types), (name, type_count, len(res_types))
        assert _lookup_ttinfo(ttinfo_blob, abbr_blob, init_tt) == res_types[0], name

        if trans_count > 0:
            p = trans_off
            t = struct.unpack_from("<q", body_blob, p)[0]
            p += 8
            decoded_times = [t]
            for _ in range(1, trans_count):
                uv, p = _read_uvarint(body_blob, p)
                d = (uv >> 1) if (uv & 1) else ((uv >> 1) * 60)
                t += d
                decoded_times.append(t)
            assert decoded_times == times, f"Transition mismatch in {name}"
            for i in range(trans_count):
                lt = body_blob[tidx_off + type_count * 2 + i]
                assert lt == tidxs[i], name
                gidx = struct.unpack_from("<H", body_blob, tidx_off + lt * 2)[0]
                assert _lookup_ttinfo(ttinfo_blob, abbr_blob, gidx) == res_types[lt], name

        # Cross-check POSIX rule transitions against stdlib zoneinfo for tricky zones
        std_i, dst_i, has_dst, sm, sn, sd, st, em, en, ed, _, et = struct.unpack_from(
            "<HHBBBBiBBBBi", posix_blob, pidx * 20
        )
        std_info = _lookup_ttinfo(ttinfo_blob, abbr_blob, std_i)
        dst_info = _lookup_ttinfo(ttinfo_blob, abbr_blob, dst_i)
        if has_dst and times:
            last_t = times[-1]
            last_year = datetime.fromtimestamp(last_t, tz=timezone.utc).year
            # Ensure POSIX rule matches the final explicit transition within 1s after last_t
            events: list[tuple[int, tuple[int, int, str]]] = []
            for y in range(last_year - 1, last_year + 3):
                events.append((_posix_rule_utc(y, (sm, sn, sd, st), std_info[0]), dst_info))
                events.append((_posix_rule_utc(y, (em, en, ed, et), dst_info[0]), std_info))
            events.sort(key=lambda x: x[0])
            active = None
            for ev_t, ev_info in events:
                if ev_t <= last_t:
                    active = ev_info
            expected_last = res_types[tidxs[-1]]
            if active is None or active[0] != expected_last[0] or active[2] != expected_last[2]:
                raise RuntimeError(
                    f"POSIX continuity mismatch for {name}: last_t={last_t} expected={expected_last} got={active} posix={posix!r}"
                )

    # Cross-check spot zones against Python's zoneinfo using the freshly compiled TZif
    from zoneinfo import ZoneInfo

    for zname in (
        "UTC",
        "America/New_York",
        "Europe/London",
        "Europe/Dublin",
        "Asia/Tokyo",
        "Australia/Lord_Howe",
        "Australia/Sydney",
        "Pacific/Auckland",
        "Pacific/Apia",
        "Asia/Kathmandu",
        "America/Nuuk",
        "America/Ojinaga",
        "America/Santiago",
        "Asia/Hebron",
        "Africa/Casablanca",
    ):
        with (odir / zname).open("rb") as f:
            zi = ZoneInfo.from_file(f, key=zname)
        for yr in (2011, 2022, 2024, 2026, 2050):
            for mo, dy in ((1, 15), (7, 15), (10, 30)):
                dt = datetime(yr, mo, dy, 12, 0, tzinfo=timezone.utc)
                want = int(dt.astimezone(zi).utcoffset().total_seconds())
                # Verify our blob matches
                zidx = next(i for i, z in enumerate(parsed_zones) if z[0] == zname)
                _, _, _, _, bidx = struct.unpack_from("<HBBHH", zone_entries, zidx * 8)
                trans_off, tidx_off, trans_count, pidx, init_tt, type_count, _ = struct.unpack_from(
                    "<IIHHHBB", body_table, bidx * 16
                )
                ep = int(dt.timestamp())
                got_info = _eval_body_py(
                    ep, trans_off, tidx_off, trans_count, pidx, init_tt, type_count,
                    body_blob, ttinfo_blob, abbr_blob, posix_blob,
                )
                if got_info[0] != want:
                    raise RuntimeError(
                        f"zoneinfo mismatch for {zname} at {dt.isoformat()}: got {got_info}, want {want}"
                    )


def _eval_body_py(
    ep: int,
    trans_off: int,
    tidx_off: int,
    trans_count: int,
    pidx: int,
    init_tt: int,
    type_count: int,
    body_blob: bytes,
    ttinfo_blob: bytes,
    abbr_blob: bytes,
    posix_blob: bytes,
) -> tuple[int, int, str]:
    last_t = None
    active_tt = init_tt
    if trans_count > 0:
        p = trans_off
        t = struct.unpack_from("<q", body_blob, p)[0]
        p += 8
        for i in range(trans_count):
            if i > 0:
                uv, p = _read_uvarint(body_blob, p)
                t += (uv >> 1) if (uv & 1) else ((uv >> 1) * 60)
            if t <= ep:
                lt = body_blob[tidx_off + type_count * 2 + i]
                active_tt = struct.unpack_from("<H", body_blob, tidx_off + lt * 2)[0]
            last_t = t
    if last_t is None or ep >= last_t:
        std_i, dst_i, has_dst, sm, sn, sd, st, em, en, ed, _, et = struct.unpack_from(
            "<HHBBBBiBBBBi", posix_blob, pidx * 20
        )
        if not has_dst:
            return _lookup_ttinfo(ttinfo_blob, abbr_blob, std_i)
        std_info = _lookup_ttinfo(ttinfo_blob, abbr_blob, std_i)
        dst_info = _lookup_ttinfo(ttinfo_blob, abbr_blob, dst_i)
        yr = datetime.fromtimestamp(ep, tz=timezone.utc).year
        events: list[tuple[int, tuple[int, int, str]]] = []
        for y in (yr - 1, yr, yr + 1):
            events.append((_posix_rule_utc(y, (sm, sn, sd, st), std_info[0]), dst_info))
            events.append((_posix_rule_utc(y, (em, en, ed, et), dst_info[0]), std_info))
        events.sort(key=lambda x: x[0])
        chosen = std_info
        for ev_t, ev_info in events:
            if ev_t <= ep:
                chosen = ev_info
        return chosen
    return _lookup_ttinfo(ttinfo_blob, abbr_blob, active_tt)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="Verify generated file matches without writing")
    args = parser.parse_args()

    content, stats = build_tzdata_module()
    if args.check:
        if not OUT_PATH.is_file():
            print(f"ERROR: {OUT_PATH} does not exist; run python3 scripts/gen_tzdata.py", file=sys.stderr)
            return 1
        existing = OUT_PATH.read_text(encoding="utf-8")
        if existing != content:
            print(f"ERROR: {OUT_PATH} is out of date; run python3 scripts/gen_tzdata.py", file=sys.stderr)
            return 1
        print(
            f"OK: {OUT_PATH.relative_to(REPO_ROOT)} matches TZDB {stats['version']} "
            f"({stats['raw_bytes']}B raw, {stats['gz_bytes']}B gzipped, {stats['zones']} zones)"
        )
        return 0

    OUT_PATH.write_text(content, encoding="utf-8")
    print(
        f"Wrote {OUT_PATH.relative_to(REPO_ROOT)}: TZDB {stats['version']} "
        f"sha256={stats['sha256']} raw={stats['raw_bytes']}B gz={stats['gz_bytes']}B "
        f"zones={stats['zones']} canonical={stats['canonical']} bodies={stats['bodies']} "
        f"ttinfos={stats['ttinfos']} posix={stats['posix']} abbrs={stats['abbrs']}"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
