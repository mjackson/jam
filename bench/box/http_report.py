#!/usr/bin/env python3
"""Pure aggregation shared by the live HTTP A/B runner and offline verification."""

from __future__ import annotations

import csv
import io
import json
import math
from pathlib import Path
import sys
from typing import Any

_HERE = str(Path(__file__).resolve().parent)
if _HERE not in sys.path:
    sys.path.insert(0, _HERE)
from http_cpus import placement, unique  # noqa: E402

METRICS: tuple[str, ...] = ("rps", "p50Ms", "p99Ms", "coldMs", "rssMiB")
OPTIONAL_MEM_METRICS: tuple[str, ...] = ("pssMiB", "privateDirtyMiB", "sharedCleanMiB")
CORE_MICROS: tuple[str, ...] = (
    "numeric_loop",
    "object_shape",
    "json_serde",
    "closure_hof",
    "ssr_string",
    "regex_route",
    "dynamic_js",
)
ALL_MICROS_COUNT = 20


def _is_finite_number(value: Any) -> bool:
    return (
        isinstance(value, (int, float))
        and not isinstance(value, bool)
        and math.isfinite(value)
    )


def _is_safe_int(value: Any) -> bool:
    return type(value) is int


def _fmt_csv_value(value: Any) -> str:
    if value is None:
        return ""
    if isinstance(value, float) and math.isfinite(value) and value.is_integer():
        return str(int(value))
    return str(value)


def _write_csv(columns: list[str], summary: list[dict[str, Any]]) -> str:
    buf = io.StringIO()
    writer = csv.writer(buf, lineterminator="\n")
    writer.writerow(columns)
    for row in summary:
        writer.writerow([_fmt_csv_value(row.get(k)) for k in columns])
    return buf.getvalue()


def ratio(numerator: float | None, denominator: float | None) -> float | None:
    if (
        not _is_finite_number(numerator)
        or not _is_finite_number(denominator)
        or float(denominator) <= 0.0
    ):
        return None
    return float(numerator) / float(denominator)


def geomean(values: list[float | None]) -> float | None:
    positives = [float(v) for v in values if _is_finite_number(v) and float(v) > 0.0]
    if not positives:
        return None
    return math.exp(sum(math.log(v) for v in positives) / len(positives))


def micro_geomean_ratios(summary: list[dict[str, Any]]) -> dict[str, float | None]:
    """Compute geometric-mean speedup ratios across completed microbenchmark rows."""
    return {
        "baseOverCandidateRatio": geomean([r.get("baseOverCandidateRatio") for r in summary]),
        "baseOverComparatorRatio": geomean([r.get("baseOverComparatorRatio") for r in summary]),
        "comparatorOverCandidateRatio": geomean(
            [r.get("comparatorOverCandidateRatio") for r in summary]
        ),
    }


def median(values: list[float]) -> float:
    if not values or not all(_is_finite_number(v) for v in values):
        raise ValueError("missing or invalid samples")
    sorted_vals = sorted(values)
    i = len(sorted_vals) // 2
    if len(sorted_vals) % 2:
        return sorted_vals[i]
    return (sorted_vals[i - 1] + sorted_vals[i]) / 2


def _validate_window(
    window: Any, requests: int | None, require_counts: bool
) -> dict[str, Any]:
    if (
        not isinstance(window, dict)
        or not _is_safe_int(window.get("requests"))
        or window["requests"] <= 0
    ):
        raise ValueError("missing or empty window")

    req_count = window["requests"]
    if requests and req_count != requests:
        raise ValueError("incomplete fixed request window")

    if require_counts:
        status = window.get("status")
        ok_200 = (
            isinstance(status, dict)
            and len(status) == 1
            and (
                (_is_safe_int(status.get("200")) and status.get("200") == req_count)
                or (_is_safe_int(status.get(200)) and status.get(200) == req_count)
            )
        )
        if not ok_200:
            raise ValueError("expected only HTTP 200 responses")
        if window.get("errors") != {}:
            raise ValueError("oha reported request errors")

    rps = window.get("rps")
    p50_ms = window.get("p50Ms")
    p99_ms = window.get("p99Ms")
    if not (
        _is_finite_number(rps)
        and rps > 0
        and _is_finite_number(p50_ms)
        and p50_ms > 0
        and _is_finite_number(p99_ms)
        and p99_ms >= p50_ms
    ):
        raise ValueError("invalid oha metrics")
    return window


def window_stats(
    data: dict[str, Any], requests: int | None = None
) -> dict[str, Any]:
    status = data["statusCodeDistribution"]
    errors = data.get("errorDistribution")
    if errors is None:
        errors = {}
    summary = data["summary"]
    latency = data["latencyPercentiles"]
    reqs = status.get("200") if "200" in status else status.get(200)
    p50 = latency.get("p50")
    p99 = latency.get("p99")
    p50_ms = p50 * 1000 if _is_finite_number(p50) else math.nan
    p99_ms = p99 * 1000 if _is_finite_number(p99) else math.nan
    return _validate_window(
        {
            "requests": reqs,
            "status": status,
            "errors": errors,
            "rps": summary.get("requestsPerSec"),
            "p50Ms": p50_ms,
            "p99Ms": p99_ms,
        },
        requests,
        True,
    )


def _arm(row: dict[str, Any], opts: dict[str, Any]) -> dict[str, float]:
    windows = row["windows"]
    if len(windows) != opts["samples"]:
        raise ValueError("sample window count mismatch")
    rss = row.get("rssMiB")
    cold = row.get("coldMs")
    if not (
        _is_finite_number(rss) and rss > 0 and _is_finite_number(cold) and cold > 0
    ):
        raise ValueError("missing RSS or startup time")
    result: dict[str, float] = {"rssMiB": rss, "coldMs": cold}
    for key in METRICS[:3]:
        result[key] = median([w[key] for w in windows])
    for key in OPTIONAL_MEM_METRICS:
        val = row.get(key)
        if val is None:
            continue
        if not _is_finite_number(val) or (val <= 0 if key == "pssMiB" else val < 0):
            raise ValueError(f"invalid optional memory metric {key}")
        result[key] = float(val)
    return result


def summarize(
    meta: dict[str, Any], rows: list[dict[str, Any]]
) -> list[dict[str, Any]]:
    schema = meta.get("schema")
    if schema is not None and schema != 2:
        raise ValueError("unknown HTTP study format")
    server = meta["server"]
    client = meta["client"]
    placement(
        meta["topology"],
        ",".join(str(x) for x in server),
        ",".join(str(x) for x in client),
    )
    binaries = meta["binaries"]
    if len(binaries) != 2:
        raise ValueError("expected exactly two binaries")
    unique(b["name"] for b in binaries)
    routes = meta["routes"]
    unique(r["id"] for r in routes)
    opts = meta["options"]
    workers = opts["workers"]
    unique(workers)

    hashes: dict[str, str] = {}
    pairs = opts["pairs"]
    samples = opts["samples"]
    comp_meta = meta.get("comparator")
    comp_name = (
        comp_meta["name"]
        if isinstance(comp_meta, dict) and comp_meta.get("name")
        else None
    )
    if comp_name is not None and comp_name in {b["name"] for b in binaries}:
        raise ValueError(f"build name cannot collide with comparator name {comp_name!r}")
    jam_rows = [r for r in rows if comp_name is None or r.get("name") != comp_name]
    comp_rows_all = (
        [r for r in rows if r.get("name") == comp_name] if comp_name is not None else []
    )
    expected_jam_rows = pairs * 2 * len(workers) * len(routes)
    if len(jam_rows) != expected_jam_rows:
        raise ValueError("incomplete study")
    if comp_name is not None and comp_rows_all:
        expected_comp_rows = pairs * len(workers) * len(routes)
        if len(comp_rows_all) != expected_comp_rows:
            raise ValueError("incomplete comparator study")

    summary: list[dict[str, Any]] = []
    expected_mask = ",".join(str(x) for x in server)
    req_limit = opts.get("requests")
    require_counts = schema == 2

    for route in routes:
        route_id = route["id"]
        connections = route["connections"]
        for count in workers:
            group = [
                row
                for row in jam_rows
                if row["route"] == route_id and row["workers"] == count
            ]
            if len(group) != 2 * pairs:
                raise ValueError("missing route or worker count")
            variants: tuple[list[dict[str, float]], list[dict[str, float]]] = ([], [])
            total_requests = 0
            for i, row in enumerate(group):
                block = i // 2
                index = (i % 2) ^ (block % 2)
                if row["block"] != block:
                    raise ValueError("unexpected block index")
                if row["name"] != binaries[index]["name"]:
                    raise ValueError("unexpected arm order")
                if row["mask"] != expected_mask:
                    raise ValueError("unexpected server CPU mask")
                if row["connections"] != connections:
                    raise ValueError("unexpected connection count")
                resp_hash = row.get("responseHash")
                if route_id not in hashes:
                    hashes[route_id] = resp_hash
                if not resp_hash or resp_hash != hashes[route_id]:
                    raise ValueError("response mismatch")
                _validate_window(row.get("warmup"), req_limit, require_counts)
                for w in row["windows"]:
                    total_requests += _validate_window(
                        w, req_limit, require_counts
                    )["requests"]
                variants[index].append(_arm(row, opts))

            a, b = variants
            out: dict[str, Any] = {
                "route": route_id,
                "workers": count,
                "pairs": pairs,
                "samples": samples,
                "requests": total_requests,
            }
            for key in METRICS:
                delta = [(b[i][key] / v[key] - 1) * 100 for i, v in enumerate(a)]
                out[f"{key}Base"] = median([v[key] for v in a])
                out[f"{key}Candidate"] = median([v[key] for v in b])
                out[f"{key}Pct"] = median(delta)
                if key == "rps":
                    out["wins"] = sum(1 for d in delta if d > 0)
                    out["lowPct"] = min(delta)
                    out["highPct"] = max(delta)
                    out["baseFirstPct"] = median(
                        [d for i, d in enumerate(delta) if i % 2 == 0]
                    )
                    out["candidateFirstPct"] = (
                        median([d for i, d in enumerate(delta) if i % 2 == 1])
                        if pairs > 1
                        else None
                    )
            for key in OPTIONAL_MEM_METRICS:
                if all(key in v for v in a) and all(key in v for v in b):
                    base_med = median([v[key] for v in a])
                    cand_med = median([v[key] for v in b])
                    out[f"{key}Base"] = base_med
                    out[f"{key}Candidate"] = cand_med
                    if all(v[key] > 0 for v in a):
                        delta = [(b[i][key] / v[key] - 1) * 100 for i, v in enumerate(a)]
                        out[f"{key}Pct"] = median(delta)
                    else:
                        out[f"{key}Pct"] = None
            if comp_name is not None and comp_rows_all:
                comp_group = [
                    row
                    for row in comp_rows_all
                    if row["route"] == route_id and row["workers"] == count
                ]
                if len(comp_group) != pairs:
                    raise ValueError("missing comparator route or worker count")
                comp_arms: list[dict[str, float]] = []
                for block_idx, row in enumerate(comp_group):
                    if row["block"] != block_idx:
                        raise ValueError("unexpected comparator block index")
                    if row["mask"] != expected_mask:
                        raise ValueError("unexpected comparator server CPU mask")
                    if row["connections"] != connections:
                        raise ValueError("unexpected comparator connection count")
                    resp_hash = row.get("responseHash")
                    if not resp_hash or resp_hash != hashes[route_id]:
                        raise ValueError("comparator response mismatch")
                    _validate_window(row.get("warmup"), req_limit, require_counts)
                    for w in row["windows"]:
                        _validate_window(w, req_limit, require_counts)
                    comp_arms.append(_arm(row, opts))
                out["comparatorRps"] = median([v["rps"] for v in comp_arms])
                out["comparatorP50Ms"] = median([v["p50Ms"] for v in comp_arms])
                out["comparatorP99Ms"] = median([v["p99Ms"] for v in comp_arms])
                out["comparatorColdMs"] = median([v["coldMs"] for v in comp_arms])
                out["comparatorRssMiB"] = median([v["rssMiB"] for v in comp_arms])
                out["candOverBaseRatio"] = ratio(out["rpsCandidate"], out["rpsBase"])
                out["candOverCompRatio"] = ratio(out["rpsCandidate"], out["comparatorRps"])
            summary.append(out)
    return summary


def reports(meta: dict[str, Any], rows: list[dict[str, Any]]) -> dict[str, str]:
    summary = summarize(meta, rows)
    if not summary:
        raise ValueError("empty study summary")
    columns = list(dict.fromkeys(k for row in summary for k in row.keys()))
    csv_text = _write_csv(columns, summary)

    def pct(n: float | None) -> str:
        if n is None:
            return "—"
        if n == 0:
            n = 0.0
        return ("+" if n > 0 else "") + f"{n:.1f}%"

    def cell(r: dict[str, Any], k: str, places: int = 2) -> str:
        return (
            f"{r[f'{k}Base']:.{places}f} → {r[f'{k}Candidate']:.{places}f} "
            f"({pct(r[f'{k}Pct'])})"
        )

    pairs = meta["options"]["pairs"]
    samples = meta["options"]["samples"]
    server_str = ",".join(str(x) for x in meta["server"])
    client_str = ",".join(str(x) for x in meta["client"])
    startup_desc = (
        "the first response." if meta.get("schema") == 2 else "readiness polling."
    )

    md_lines = [
        "# Jam HTTP comparison",
        "",
        " → ".join(
            f"{b['name']} ({b['revision'][:12]})" for b in meta["binaries"]
        ),
        "",
        f"{meta['cpu']} · server CPUs {server_str} · client CPUs {client_str}",
        "",
    ]
    if pairs < 6 or samples < 5:
        md_lines.extend(
            [
                "**Exploratory run.** Repeat with six pairs and five windows before drawing conclusions.",
                "",
            ]
        )
    has_smaps = all(
        all(f"{k}Base" in r and f"{k}Candidate" in r for k in OPTIONAL_MEM_METRICS)
        for r in summary
    )
    has_comparator = bool(meta.get("comparator")) and any(
        _is_finite_number(r.get("comparatorRps")) for r in summary
    )
    comp_label = (
        str(meta["comparator"].get("label") or meta["comparator"].get("name") or "Comparator")
        if isinstance(meta.get("comparator"), dict)
        else "Comparator"
    )
    header_cols = (
        "| Route | Workers | req/s | Wins | Range | Base first / candidate first "
        "| p50 ms | p99 ms | First response ms | End RSS MiB |"
    )
    sep_cols = "|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|"
    if has_comparator:
        comp_short = "Bun" if "bun" in comp_label.lower() else "Comp"
        header_cols += f" {comp_label} req/s | Cand/Base | Cand/{comp_short} |"
        sep_cols += "---:|---:|---:|"
    if has_smaps:
        header_cols += " End PSS MiB | Private Dirty MiB | Shared Clean MiB |"
        sep_cols += "---:|---:|---:|"
    md_lines.extend(
        [
            (
                f"{pairs} independent pairs per case, {samples} windows per process. "
                "Changes are medians of within-pair percentages. "
                "p50 and p99 are medians of window percentiles. Startup includes process launch and "
                f"{startup_desc} RSS is measured after load."
            ),
            "",
            header_cols,
            sep_cols,
        ]
    )
    for r in summary:
        row_cells = [
            str(r["route"]),
            str(r["workers"]),
            cell(r, "rps", 0),
            f"{r['wins']}/{pairs}",
            f"{pct(r['lowPct'])} to {pct(r['highPct'])}",
            f"{pct(r['baseFirstPct'])} / {pct(r['candidateFirstPct'])}",
            cell(r, "p50Ms"),
            cell(r, "p99Ms"),
            cell(r, "coldMs"),
            cell(r, "rssMiB"),
        ]
        if has_comparator:
            comp_rps = r.get("comparatorRps")
            base_ratio = ratio(r.get("rpsCandidate"), r.get("rpsBase"))
            comp_ratio = ratio(r.get("rpsCandidate"), comp_rps)
            row_cells.extend(
                [
                    f"{float(comp_rps):.0f}" if _is_finite_number(comp_rps) else "—",
                    f"{base_ratio:.2f}x" if base_ratio is not None else "—",
                    f"{comp_ratio:.2f}x" if comp_ratio is not None else "—",
                ]
            )
        if has_smaps:
            for k in OPTIONAL_MEM_METRICS:
                row_cells.append(cell(r, k))
        md_lines.append("| " + " | ".join(row_cells) + " |")

    total_reqs = sum(r["requests"] for r in summary)
    md_lines.extend(
        [
            "",
            f"Measured HTTP 200 responses across both builds totaled {total_reqs}.",
            (
                "The runner checks representative content at startup and status under load. "
                "Review both orderings and adverse deltas. This comparison does not set regression budgets."
            ),
        ]
    )
    if any(w["requests"] < 100 for r in rows for w in r["windows"]):
        md_lines.append(
            "Some windows have fewer than 100 requests. Use longer windows to assess p99."
        )
    md_lines.append("")
    return {"csv": csv_text, "md": "\n".join(md_lines)}


def summarize_micros(
    meta: dict[str, Any],
    rows: list[dict[str, Any]],
    *,
    iters_mode: str | None = None,
) -> list[dict[str, Any]]:
    """Aggregate pure-AOT microbenchmark timings with base/candidate/comparator ratios."""
    binaries = meta["binaries"]
    if len(binaries) != 2:
        raise ValueError("expected exactly two Jam binaries (base and candidate)")
    base_name, cand_name = binaries[0]["name"], binaries[1]["name"]
    if base_name == cand_name:
        raise ValueError("base and candidate binaries must be distinct")
    comp_meta = meta.get("comparator")
    comp_name = comp_meta["name"] if isinstance(comp_meta, dict) and comp_meta.get("name") else None
    if comp_name is not None and comp_name in (base_name, cand_name):
        raise ValueError(f"build name cannot collide with comparator name {comp_name!r}")
    micros = list(meta["options"]["micros"])
    unique(micros)
    runs = meta["options"]["runs"]
    if not _is_safe_int(runs) or runs <= 0:
        raise ValueError("invalid microbenchmark run count")

    if iters_mode is not None:
        rows = [r for r in rows if r.get("itersMode", "default") == iters_mode]
    meta_iters_mode = meta["options"].get("itersMode", "default")

    summary: list[dict[str, Any]] = []
    for micro in micros:
        base_all = [r for r in rows if r["micro"] == micro and r["name"] == base_name]
        cand_all = [r for r in rows if r["micro"] == micro and r["name"] == cand_name]
        comp_all = (
            [r for r in rows if r["micro"] == micro and r["name"] == comp_name]
            if comp_name is not None
            else []
        )
        base_errs = [str(r["error"]) for r in base_all if "error" in r]
        cand_errs = [str(r["error"]) for r in cand_all if "error" in r]
        comp_errs = [str(r["error"]) for r in comp_all if "error" in r]
        base_rows = [r for r in base_all if "error" not in r]
        cand_rows = [r for r in cand_all if "error" not in r]
        comp_rows = [r for r in comp_all if "error" not in r]

        if not base_errs and len(base_rows) != runs:
            raise ValueError(f"incomplete microbenchmark samples for {micro}")
        if not cand_errs and len(cand_rows) != runs:
            raise ValueError(f"incomplete microbenchmark samples for {micro}")
        if comp_name is not None and not comp_errs and len(comp_rows) != runs:
            raise ValueError(f"incomplete comparator samples for {micro}")

        all_ok = [*base_rows, *cand_rows, *comp_rows]
        checksum_val: int | None = None
        iters_val: int | None = None
        if all_ok:
            checksums = {r.get("checksum") for r in all_ok}
            if len(checksums) != 1 or None in checksums:
                raise ValueError(
                    f"checksum mismatch for microbenchmark {micro}: {sorted(str(c) for c in checksums)}"
                )
            iters_set = {r.get("iters") for r in all_ok}
            if len(iters_set) != 1:
                raise ValueError(f"iteration count mismatch for microbenchmark {micro}")
            checksum_val = next(iter(checksums))
            iters_val = next(iter(iters_set))

        base_ms = median([float(r["elapsedMs"]) for r in base_rows]) if base_rows and not base_errs else None
        cand_ms = median([float(r["elapsedMs"]) for r in cand_rows]) if cand_rows and not cand_errs else None
        comp_ms = median([float(r["elapsedMs"]) for r in comp_rows]) if comp_rows and not comp_errs else None

        base_vs_cand = ratio(base_ms, cand_ms)
        delta_pct = (
            (cand_ms / base_ms - 1.0) * 100.0
            if (base_ms is not None and cand_ms is not None and base_ms > 0)
            else None
        )

        entry: dict[str, Any] = {
            "micro": micro,
            "iters": iters_val,
            "checksum": checksum_val,
            "runs": runs,
            "baseMs": base_ms,
            "candidateMs": cand_ms,
            "candidatePct": delta_pct,
            "baseOverCandidateRatio": base_vs_cand,
            "comparatorMs": comp_ms,
            "baseOverComparatorRatio": ratio(base_ms, comp_ms),
            "candidateOverComparatorRatio": ratio(cand_ms, comp_ms),
            "comparatorOverCandidateRatio": ratio(comp_ms, cand_ms),
        }
        if meta_iters_mode == "both" and iters_mode is not None:
            entry["itersMode"] = iters_mode
        err_parts: list[str] = []
        if base_errs:
            err_parts.append(f"{base_name}: {base_errs[0]}")
        if cand_errs:
            err_parts.append(f"{cand_name}: {cand_errs[0]}")
        if comp_errs and comp_name is not None:
            err_parts.append(f"{comp_name}: {comp_errs[0]}")
        if err_parts:
            entry["error"] = "; ".join(err_parts)
            entry["baseError"] = base_errs[0] if base_errs else None
            entry["candidateError"] = cand_errs[0] if cand_errs else None
            entry["comparatorError"] = comp_errs[0] if comp_errs else None
        summary.append(entry)
    return summary


def _render_micro_table(
    summary: list[dict[str, Any]],
    *,
    has_comp: bool,
    comp_label: str,
    show_core_geomean: bool = False,
) -> list[str]:
    def fmt_ms(v: float | None, err: str | None = None) -> str:
        if err:
            return "ERR"
        return f"{v:.3f}" if v is not None else "—"

    def fmt_ratio(v: float | None) -> str:
        return f"{v:.2f}x" if v is not None else "—"

    def fmt_pct(v: float | None) -> str:
        if v is None:
            return "—"
        return ("+" if v > 0 else "") + f"{v:.1f}%"

    def geo_row(label: str, geo_map: dict[str, float | None]) -> str:
        cells = [label, "—", "—", "—", "—", "—", fmt_ratio(geo_map["baseOverCandidateRatio"])]
        if has_comp:
            cells.extend(
                [
                    "—",
                    fmt_ratio(geo_map["baseOverComparatorRatio"]),
                    fmt_ratio(geo_map["comparatorOverCandidateRatio"]),
                ]
            )
        return "| " + " | ".join(cells) + " |"

    header = "| Micro | Iters | Checksum | Base ms | Cand ms | Delta | Base/Cand |"
    sep = "|---|---:|---:|---:|---:|---:|---:|"
    if has_comp:
        header += f" {comp_label} ms | Base/Comp | Comp/Cand |"
        sep += "---:|---:|---:|"
    lines = [header, sep]
    for r in summary:
        cells = [
            str(r["micro"]),
            str(r["iters"]) if r["iters"] is not None else "—",
            str(r["checksum"]) if r["checksum"] is not None else "—",
            fmt_ms(r["baseMs"], r.get("baseError")),
            fmt_ms(r["candidateMs"], r.get("candidateError")),
            fmt_pct(r["candidatePct"]),
            fmt_ratio(r["baseOverCandidateRatio"]),
        ]
        if has_comp:
            cells.extend(
                [
                    fmt_ms(r["comparatorMs"], r.get("comparatorError")),
                    fmt_ratio(r["baseOverComparatorRatio"]),
                    fmt_ratio(r["comparatorOverCandidateRatio"]),
                ]
            )
        lines.append("| " + " | ".join(cells) + " |")
    if show_core_geomean:
        core_rows = [r for r in summary if r["micro"] in CORE_MICROS]
        if core_rows:
            core_label = (
                "**Geomean (7-core)**"
                if len(core_rows) == len(CORE_MICROS)
                else f"**Geomean ({len(core_rows)}-core)**"
            )
            lines.append(geo_row(core_label, micro_geomean_ratios(core_rows)))
        all_label = (
            "**Geomean (20-all)**"
            if len(summary) == ALL_MICROS_COUNT
            else f"**Geomean ({len(summary)}-all)**"
        )
        lines.append(geo_row(all_label, micro_geomean_ratios(summary)))
    else:
        lines.append(geo_row("**Geomean**", micro_geomean_ratios(summary)))
    return lines


def micro_reports(
    meta: dict[str, Any], rows: list[dict[str, Any]]
) -> dict[str, str]:
    iters_mode = meta["options"].get("itersMode", "default")
    comp_meta = meta.get("comparator")
    comp_label = (
        str(comp_meta.get("label") or comp_meta.get("name") or "Comparator")
        if isinstance(comp_meta, dict)
        else "Comparator"
    )
    base_label = meta["binaries"][0]["name"]
    cand_label = meta["binaries"][1]["name"]

    if iters_mode == "both":
        default_summary = summarize_micros(meta, rows, iters_mode="default")
        calibrated_summary = summarize_micros(meta, rows, iters_mode="calibrated")
        if not default_summary or not calibrated_summary:
            raise ValueError("empty microbenchmark summary")
        combined = [*default_summary, *calibrated_summary]
        columns = list(dict.fromkeys(k for row in combined for k in row.keys()))
        csv_text = _write_csv(columns, combined)
        has_comp = isinstance(comp_meta, dict) and (
            any(r["comparatorMs"] is not None for r in combined)
            or any(r.get("comparatorError") for r in combined)
        )
        md_lines = [
            "# Jam pure-AOT microbenchmark comparison",
            "",
            f"{base_label} ({meta['binaries'][0]['revision'][:12]}) → "
            f"{cand_label} ({meta['binaries'][1]['revision'][:12]})"
            + (f" vs {comp_label}" if has_comp else ""),
            "",
            f"{meta['cpu']} · {meta['options']['runs']} measured runs per arm (lower ms is faster).",
            "Ratios show speedup (`base/cand` > 1.0x means candidate is faster; "
            "`comp/cand` > 1.0x means candidate is faster than comparator).",
            "",
            "## Default iters",
            "",
            *_render_micro_table(
                default_summary, has_comp=has_comp, comp_label=comp_label, show_core_geomean=False
            ),
            "",
            "## Calibrated iters (target >= 5 ms on Bun 1.5.0 AOT)",
            "",
            *_render_micro_table(
                calibrated_summary, has_comp=has_comp, comp_label=comp_label, show_core_geomean=True
            ),
        ]
        error_rows = [
            (str(r.get("itersMode", "")), r) for r in combined if r.get("error")
        ]
        if error_rows:
            md_lines.extend(["", "## Errors", ""])
            for mode_lbl, r in error_rows:
                md_lines.append(f"- `{r['micro']}` ({mode_lbl}): {r['error']}")
        md_lines.append("")
        return {"csv": csv_text, "md": "\n".join(md_lines)}

    summary = summarize_micros(meta, rows)
    if not summary:
        raise ValueError("empty microbenchmark summary")
    columns = list(dict.fromkeys(k for row in summary for k in row.keys()))
    csv_text = _write_csv(columns, summary)
    has_comp = isinstance(comp_meta, dict) and (
        any(r["comparatorMs"] is not None for r in summary)
        or any(r.get("comparatorError") for r in summary)
    )
    is_calibrated = iters_mode == "calibrated"
    mode_desc = (
        " · calibrated iters (target >= 5 ms on Bun 1.5.0 AOT)" if is_calibrated else ""
    )
    md_lines = [
        "# Jam pure-AOT microbenchmark comparison",
        "",
        f"{base_label} ({meta['binaries'][0]['revision'][:12]}) → "
        f"{cand_label} ({meta['binaries'][1]['revision'][:12]})"
        + (f" vs {comp_label}" if has_comp else ""),
        "",
        f"{meta['cpu']} · {meta['options']['runs']} measured runs per arm (lower ms is faster){mode_desc}.",
        "Ratios show speedup (`base/cand` > 1.0x means candidate is faster; "
        "`comp/cand` > 1.0x means candidate is faster than comparator).",
        "",
        *_render_micro_table(
            summary,
            has_comp=has_comp,
            comp_label=comp_label,
            show_core_geomean=is_calibrated,
        ),
    ]
    error_rows = [r for r in summary if r.get("error")]
    if error_rows:
        md_lines.extend(["", "## Errors", ""])
        for r in error_rows:
            md_lines.append(f"- `{r['micro']}`: {r['error']}")
    md_lines.append("")
    return {"csv": csv_text, "md": "\n".join(md_lines)}


def main(argv: list[str]) -> int:
    if len(argv) != 1:
        print("Usage: python3 bench/box/http_report.py <result-directory>", file=sys.stderr)
        return 2
    result_dir = Path(argv[0])
    raw_text = (result_dir / "raw.jsonl").read_text(encoding="utf-8").strip()
    rows = [json.loads(line) for line in raw_text.split("\n")] if raw_text else []
    meta = json.loads((result_dir / "metadata.json").read_text(encoding="utf-8"))
    result = micro_reports(meta, rows) if meta.get("mode") == "micros" else reports(meta, rows)
    expected_csv = (result_dir / "summary.csv").read_text(encoding="utf-8")
    expected_md = (result_dir / "report.md").read_text(encoding="utf-8")
    if result["csv"] != expected_csv:
        raise AssertionError("Recomputed summary.csv does not match stored summary.csv")
    if result["md"] != expected_md:
        raise AssertionError("Recomputed report.md does not match stored report.md")
    print(result["md"])
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
