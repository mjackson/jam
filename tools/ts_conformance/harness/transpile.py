#!/usr/bin/env python3
"""Differential single-file ESNext & JSX transpile verification against pinned TypeScript 7.1.2."""

from __future__ import annotations

from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
from typing import Any

sys.path.insert(0, str(Path(__file__).resolve().parent))
from driver import TIMEOUT_SEC, build_driver, sources  # noqa: E402
from upstream import REVISION, build_reference, build_tsc, git  # noqa: E402

ROOT = "tsc/testdata/tests/cases/"

RELEVANT_OPTIONS: tuple[str, ...] = (
    "target",
    "module",
    "jsx",
    "jsxFactory",
    "jsxFragmentFactory",
    "jsxImportSource",
    "useDefineForClassFields",
    "experimentalDecorators",
    "preserveConstEnums",
    "verbatimModuleSyntax",
    "removeComments",
    "strict",
    "alwaysStrict",
    "allowJs",
    "isolatedModules",
    "importHelpers",
    "esModuleInterop",
)
_RELEVANT_MAP = {name.lower(): name for name in RELEVANT_OPTIONS}

_SKIP_SRC_RE = re.compile(
    r"\bexport\s*=|\bimport\s+\w+\s*=\s*require\s*\(|^\s*(?:await\s+)?using\s+[\w{[]",
    re.MULTILINE | re.ASCII,
)
_SKIP_DECORATOR_META_RE = re.compile(
    r"^\s*@\w+|\bimport\s*\.\s*meta\b", re.MULTILINE | re.ASCII
)
_SKIP_EXPORT_IMPORT_RE = re.compile(r"\bexport\s+import\s+\w+\s*=", re.ASCII)
_ALLOWED_MODULE_RE = re.compile(r"^(?:esnext|es2022|es2020|es2015|es6|preserve)$", re.IGNORECASE)
_SYNTAX_ERROR_RE = re.compile(r"error TS(?:1[0-9]{3}|2437|2440|2474|2477|2478|2872):")
_EMIT_EXT_RE = re.compile(r"\.[cm]?tsx?$")
_JS_EXT_RE = re.compile(r"\.[cm]?jsx?$")
_CM_TS_RE = re.compile(r"\.[cm]ts$")


def _run_checked(
    cmd: list[str], *, input_text: str | None = None, timeout: int = TIMEOUT_SEC
) -> str:
    proc = subprocess.run(
        cmd,
        input=input_text.encode("utf-8") if input_text is not None else None,
        capture_output=True,
        timeout=timeout,
        check=False,
    )
    if proc.returncode != 0:
        err = proc.stderr.decode("utf-8", errors="replace") or proc.stdout.decode(
            "utf-8", errors="replace"
        )
        raise RuntimeError(f"{cmd[0]} failed ({proc.returncode}): {err}")
    return proc.stdout.decode("utf-8", errors="replace")

RUNTIME_PROGRAMS: tuple[dict[str, str], ...] = (
    {
        "name": "classes-fields-private-static-blocks",
        "path": "main.ts",
        "source": """class Counter {
  #value: number;
  static instances = 0;
  static { Counter.instances = 10; }
  constructor(initial = 0) { this.#value = initial; Counter.instances++; }
  get current(): number { return this.#value; }
  add(n: number): this { this.#value += n; return this; }
}
const c = new Counter(5).add(7);
console.log(JSON.stringify({ current: c.current, instances: Counter.instances }));""",
    },
    {
        "name": "enums-const-enums-namespaces",
        "path": "main.ts",
        "source": """enum Color { Red = 1, Green = 2, Blue = 4 }
const enum Flags { None = 0, Read = 1, Write = 2 }
namespace Geometry {
  export function area(w: number, h: number): number { return w * h; }
  export namespace Nested { export const scale = 3; }
}
console.log(JSON.stringify({
  c: [Color.Red, Color[2], Color.Blue],
  f: Flags.Read | Flags.Write,
  a: Geometry.area(4, 5) * Geometry.Nested.scale,
}));""",
    },
    {
        "name": "parameter-properties-and-generators",
        "path": "main.ts",
        "source": """class Pair {
  constructor(public readonly x: number, public readonly y: number) {}
}
function* range(n: number) {
  for (let i = 0; i < n; i++) yield new Pair(i, i * i);
}
console.log(JSON.stringify([...range(4)].map(({ x, y }) => [x, y])));""",
    },
    {
        "name": "jsx-classic-runtime",
        "path": "main.tsx",
        "jsx": "react",
        "jsxFactory": "h",
        "jsxFragmentFactory": "Frag",
        "source": """function h(tag: any, props: any, ...children: any[]) { return { tag, props: props ?? {}, children }; }
const Frag = 'fragment';
const Card = ({ title }: { title: string }) => <section className="card"><h1>{title}</h1><><span>ok</span></></section>;
console.log(JSON.stringify(Card({ title: 'jam' })));""",
    },
    {
        "name": "async-generators-and-for-await",
        "path": "main.ts",
        "source": """async function* chunks(n: number) {
  for (let i = 1; i <= n; i++) yield await Promise.resolve(i * 10);
}
const out: number[] = [];
for await (const v of chunks(4)) out.push(v);
console.log(JSON.stringify(out));""",
    },
)


def _list_dir(sub: str, limit: int | None = None) -> list[dict[str, str]]:
    out = git("ls-tree", "-rz", REVISION, ROOT + sub)
    items: list[dict[str, str]] = []
    if out:
        for line in out.split("\0"):
            if not line or "\t" not in line:
                continue
            meta, file_path = line.split("\t", 1)
            if file_path.endswith((".ts", ".tsx")):
                items.append({"id": meta.split(" ")[2], "path": file_path[len(ROOT) :]})
    if not limit or len(items) <= limit:
        return items
    return [items[(i * len(items)) // limit] for i in range(limit)]


def _parse_options(settings: dict[str, str] | None) -> dict[str, str]:
    raw: dict[str, str] = {}
    for k, text in sorted((settings or {}).items()):
        name = _RELEVANT_MAP.get(k.lower())
        if not name:
            continue
        vals = [
            t.strip().rstrip(";")
            for t in text.split(",")
            if t.strip().rstrip(";") and not t.strip().startswith(("-", "!"))
        ]
        if vals:
            raw[name] = vals[-1]
    return raw


def _select_unit(fixture: dict[str, Any]) -> dict[str, Any] | None:
    if fixture.get("error") or fixture.get("symlinks"):
        return None
    files = fixture.get("files") or []
    emit_files = [
        f
        for f in files
        if not f.get("excluded")
        and _EMIT_EXT_RE.search(f["name"])
        and not f["name"].endswith(".d.ts")
    ]
    if len(emit_files) != 1 or len(files) != 1:
        return None
    file_entry = emit_files[0]
    name = file_entry["name"].removeprefix("/")
    if not name or name.startswith("/") or ".." in name or _CM_TS_RE.search(name):
        return None
    src = file_entry["source"]
    if _SKIP_SRC_RE.search(src) or _SKIP_DECORATOR_META_RE.search(src) or _SKIP_EXPORT_IMPORT_RE.search(src):
        return None

    opts = _parse_options(fixture.get("options"))
    if opts.get("module") and not _ALLOWED_MODULE_RE.fullmatch(opts["module"]):
        return None
    if opts.get("experimentalDecorators") == "true":
        return None
    if opts.get("useDefineForClassFields") == "false":
        return None
    if opts.get("verbatimModuleSyntax") == "true":
        return None
    if opts.get("preserveConstEnums") == "false":
        return None

    is_jsx = name.endswith(".tsx")
    jsx = opts.get("jsx", "").lower()
    if jsx in ("preserve", "react-native"):
        return None
    if is_jsx and not jsx:
        jsx = "react"
    if jsx and jsx not in ("react", "react-jsx", "react-jsxdev"):
        return None

    remove_comments = opts.get("removeComments") == "true"
    tsgo_options: dict[str, Any] = {
        "target": "esnext",
        "module": "esnext",
        "isolatedModules": True,
        "preserveConstEnums": True,
        "useDefineForClassFields": True,
        "skipLibCheck": True,
        "strict": True,
        "removeComments": remove_comments,
    }
    if jsx:
        tsgo_options["jsx"] = jsx
    for opt_key in ("jsxFactory", "jsxFragmentFactory", "jsxImportSource"):
        if opts.get(opt_key):
            tsgo_options[opt_key] = opts[opt_key]

    return {
        "id": fixture["path"],
        "name": name,
        "source": src,
        "tsgoOptions": tsgo_options,
        "driverUnit": {
            "path": name,
            "source": src,
            "jsx": jsx,
            "jsxFactory": opts.get("jsxFactory", ""),
            "jsxFragmentFactory": opts.get("jsxFragmentFactory", ""),
            "jsxImportSource": opts.get("jsxImportSource", ""),
            "removeComments": remove_comments,
            "strict": True,
            "preserveConstEnums": True,
            "javascript": False,
        },
    }


def _normalize_temp_dir(text: str, temp_dir: str) -> str:
    out = text
    if temp_dir:
        dirs = {temp_dir}
        try:
            dirs.add(os.path.realpath(temp_dir))
        except OSError:
            pass
        for d in sorted(dirs, key=len, reverse=True):
            out = out.replace(d, "<TEMP>")
    out = re.sub(r'__filename\s*=\s*"[^"]*"', '__filename = "<FILE>"', out)
    out = re.sub(r'_jsxFileName\s*=\s*"[^"]*"', '_jsxFileName = "<FILE>"', out)
    out = re.sub(r'fileName:\s*"[^"]*"', 'fileName: "<FILE>"', out)
    return out


def _strip_comments(text: str) -> str:
    out: list[str] = []
    i = 0
    n = len(text)
    while i < n:
        ch = text[i]
        if ch in ('"', "'", "`"):
            quote = ch
            out.append(ch)
            i += 1
            while i < n:
                c = text[i]
                out.append(c)
                i += 1
                if c == "\\" and i < n:
                    out.append(text[i])
                    i += 1
                    continue
                if c == quote:
                    break
            continue
        if ch == "/" and i + 1 < n and text[i + 1] == "/":
            while i < n and text[i] != "\n":
                i += 1
            continue
        if ch == "/" and i + 1 < n and text[i + 1] == "*":
            i += 2
            while i + 1 < n and not (text[i] == "*" and text[i + 1] == "/"):
                i += 1
            i += 2
            out.append(" ")
            continue
        out.append(ch)
        i += 1
    return "".join(out)


def _normalize_js(text: str) -> str:
    out = _strip_comments(text.replace("\r\n", "\n"))
    out = re.sub(r"\s+", " ", out)
    out = re.sub(r"\s*([{}();,:=])\s*", r"\1", out)
    out = re.sub(r";+}", "}", out)
    out = re.sub(r";+", ";", out)
    return out.strip()


def _first_diff(want: str, got: str) -> dict[str, Any]:
    i = 0
    limit = min(len(want), len(got))
    while i < limit and want[i] == got[i]:
        i += 1
    start = max(0, i - 30)
    return {"at": i, "want": want[start : i + 120], "got": got[start : i + 120]}


def _collect_js_outputs(directory: Path, base: Path | None = None) -> dict[str, str]:
    root = directory if base is None else base
    out: dict[str, str] = {}
    if not directory.exists():
        return out
    for entry in sorted(directory.iterdir(), key=lambda p: p.name):
        if entry.is_dir():
            out.update(_collect_js_outputs(entry, root))
        elif _JS_EXT_RE.search(entry.name):
            out[entry.relative_to(root).as_posix()] = entry.read_bytes().decode("utf-8")
    return out


def _run_tsgo(tsgo_bin: str, cwd: Path) -> dict[str, Any]:
    try:
        proc = subprocess.run(
            [tsgo_bin, "-p", "tsconfig.json", "--pretty", "false"],
            cwd=cwd,
            stdin=subprocess.DEVNULL,
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
            timeout=20,
            check=False,
        )
        return {
            "code": proc.returncode,
            "signal": None if proc.returncode >= 0 else -proc.returncode,
            "stdout": proc.stdout,
            "stderr": proc.stderr,
        }
    except subprocess.TimeoutExpired:
        return {"code": None, "signal": "SIGKILL", "stdout": "", "stderr": "timeout"}


def _run_oracle_unit(
    unit: dict[str, Any], tsgo_bin: str, cache_root: Path, work_root: Path
) -> dict[str, Any]:
    key_payload = json.dumps(
        {"name": unit["name"], "source": unit["source"], "opts": unit["tsgoOptions"]},
        separators=(",", ":"),
        ensure_ascii=False,
    ).encode("utf-8")
    key = hashlib.sha256(key_payload).hexdigest()
    cache_file = cache_root / f"{key}.json"
    if cache_file.exists():
        return json.loads(cache_file.read_text(encoding="utf-8"))

    unit_dir = Path(tempfile.mkdtemp(prefix="o-", dir=work_root))
    try:
        full = unit_dir / "src" / unit["name"]
        full.parent.mkdir(parents=True, exist_ok=True)
        full.write_text(unit["source"], encoding="utf-8")
        config = {
            "compilerOptions": {**unit["tsgoOptions"], "rootDir": "src", "outDir": "out"},
            "files": [f"src/{unit['name']}"],
        }
        (unit_dir / "tsconfig.json").write_text(json.dumps(config, indent=2), encoding="utf-8")
        res = _run_tsgo(tsgo_bin, unit_dir)
        outputs = _collect_js_outputs(unit_dir / "out")
        js = (
            _normalize_temp_dir(next(iter(outputs.values())), str(unit_dir))
            if len(outputs) == 1
            else None
        )
        has_syntax_error = bool(_SYNTAX_ERROR_RE.search(res["stdout"] + res["stderr"]))
        result = {
            "code": res["code"],
            "signal": res["signal"],
            "hasSyntaxError": has_syntax_error,
            "js": js,
        }
        tmp_name: str | None = None
        try:
            with tempfile.NamedTemporaryFile(
                mode="w",
                encoding="utf-8",
                dir=cache_root,
                prefix=f".{key}.",
                suffix=".tmp",
                delete=False,
            ) as tmp_fh:
                tmp_name = tmp_fh.name
                tmp_fh.write(json.dumps(result))
            os.replace(tmp_name, cache_file)
            tmp_name = None
        finally:
            if tmp_name is not None:
                Path(tmp_name).unlink(missing_ok=True)
        return result
    finally:
        shutil.rmtree(unit_dir, ignore_errors=True)


def main(argv: list[str]) -> int:
    details = "--details" in argv
    tsgo_bin = (
        str(Path(os.environ["TSGO_BIN"]).resolve())
        if os.environ.get("TSGO_BIN")
        else build_tsc()
    )
    cache_root = Path(f".cache/ts-transpile-{REVISION}").resolve()
    cache_root.mkdir(parents=True, exist_ok=True)
    node_bin = shutil.which("node")
    if not node_bin:
        raise RuntimeError("node binary not found in PATH (required for runtime parity checks)")

    all_cases = [
        *_list_dir("transpile"),
        *_list_dir("conformance/emitter"),
        *_list_dir("conformance/jsx"),
        *_list_dir("conformance/enums"),
        *_list_dir("conformance/constEnums"),
        *_list_dir("conformance/internalModules"),
        *_list_dir("conformance/es2017"),
        *_list_dir("conformance/es2018"),
        *_list_dir("conformance/es2019"),
        *_list_dir("conformance/es2020"),
        *_list_dir("conformance/es2021"),
        *_list_dir("conformance/es2022"),
        *_list_dir("conformance/es2023"),
        *_list_dir("conformance/es2024"),
        *_list_dir("conformance/externalModules/typeOnly"),
        *_list_dir("conformance/classes", 120),
    ]

    work = Path(tempfile.mkdtemp(prefix="jam-ts-transpile-"))
    try:
        split = build_reference("corpus")
        binary = build_driver()
        invalid: set[str] = set()
        units: list[dict[str, Any]] = []

        for i in range(0, len(all_cases), 128):
            batch = all_cases[i : i + 128]
            pairs = sources(batch, invalid)
            rows = _run_checked([split, "--split"], input_text=json.dumps(pairs)).rstrip("\n").split("\n")
            for j, raw_row in enumerate(rows):
                if batch[j]["path"] in invalid:
                    continue
                unit = _select_unit(json.loads(raw_row))
                if unit is not None:
                    units.append(unit)

        concurrency = max(1, min(16, os.cpu_count() or 4))
        with ThreadPoolExecutor(max_workers=concurrency) as executor:
            oracle_results = list(
                executor.map(
                    lambda u: _run_oracle_unit(u, tsgo_bin, cache_root, work), units
                )
            )

        valid_units: list[dict[str, Any]] = []
        valid_oracle: list[str] = []
        skipped = 0
        for unit, oracle in zip(units, oracle_results):
            if oracle.get("signal") or oracle.get("hasSyntaxError") or oracle.get("js") is None:
                skipped += 1
                continue
            valid_units.append(unit)
            valid_oracle.append(oracle["js"])

        input_file = work / "units.json"
        input_file.write_text(
            json.dumps([u["driverUnit"] for u in valid_units]), encoding="utf-8"
        )
        raw_driver = _run_checked([binary, "--transpile", str(input_file)])
        rows = [json.loads(line) for line in raw_driver.rstrip("\n").split("\n") if line]
        if len(rows) != len(valid_units):
            raise AssertionError(f"driver row mismatch: {len(rows)} != {len(valid_units)}")

        exact = 0
        normalized = 0
        mismatches: list[dict[str, Any]] = []
        for unit, oracle_js, row in zip(valid_units, valid_oracle, rows):
            want = _normalize_temp_dir(oracle_js, "").replace("\r\n", "\n").rstrip()
            if "unsupported" in row:
                mismatches.append(
                    {"id": unit["id"], "kind": "unsupported", "at": row["unsupported"]}
                )
                if details:
                    print("UNSUPPORTED", unit["id"], row["unsupported"], file=sys.stderr)
                continue
            got = _normalize_temp_dir(row["js"], "").replace("\r\n", "\n").rstrip()
            if want == got:
                exact += 1
            nw = _normalize_js(want)
            ng = _normalize_js(got)
            if nw == ng:
                normalized += 1
            else:
                diff = _first_diff(nw, ng)
                mismatches.append({"id": unit["id"], "kind": "diff", **diff})
                if details:
                    print(
                        f"DIFF {unit['id']} @{diff['at']}\n  want: {diff['want']}\n  got : {diff['got']}",
                        file=sys.stderr,
                    )

        # Part 2: Node runtime execution parity for modern TS & JSX programs.
        runtime_units = [
            {
                "path": p["path"],
                "source": p["source"],
                "jsx": p.get("jsx", ""),
                "jsxFactory": p.get("jsxFactory", ""),
                "jsxFragmentFactory": p.get("jsxFragmentFactory", ""),
                "jsxImportSource": "",
                "removeComments": False,
                "strict": True,
                "preserveConstEnums": True,
                "javascript": False,
            }
            for p in RUNTIME_PROGRAMS
        ]
        rt_input = work / "runtime.json"
        rt_input.write_text(json.dumps(runtime_units), encoding="utf-8")
        rt_out = _run_checked([binary, "--transpile", str(rt_input)])
        rt_rows = [json.loads(line) for line in rt_out.rstrip("\n").split("\n") if line]
        if len(rt_rows) != len(RUNTIME_PROGRAMS):
            raise AssertionError(
                f"runtime driver row mismatch: {len(rt_rows)} != {len(RUNTIME_PROGRAMS)}"
            )
        runtime_passed = 0
        for p, rt_row in zip(RUNTIME_PROGRAMS, rt_rows):
            if "unsupported" in rt_row or "js" not in rt_row:
                raise AssertionError(f"runtime transpilation failed for {p['name']}: {rt_row!r}")
            rt_dir = Path(tempfile.mkdtemp(prefix="rt-", dir=work))
            try:
                src_file = rt_dir / "src" / p["path"]
                src_file.parent.mkdir(parents=True, exist_ok=True)
                src_file.write_text(p["source"], encoding="utf-8")
                tsgo_opts: dict[str, Any] = {
                    "target": "esnext",
                    "module": "esnext",
                    "rootDir": "src",
                    "outDir": "oracle",
                    "skipLibCheck": True,
                    "noCheck": True,
                    "strict": True,
                    "preserveConstEnums": True,
                }
                for k in ("jsx", "jsxFactory", "jsxFragmentFactory"):
                    if p.get(k):
                        tsgo_opts[k] = p[k]
                (rt_dir / "tsconfig.json").write_text(
                    json.dumps({"compilerOptions": tsgo_opts, "files": [f"src/{p['path']}"]}),
                    encoding="utf-8",
                )
                res = _run_tsgo(tsgo_bin, rt_dir)
                if res["signal"] is not None:
                    raise AssertionError(f"tsgo signaled on {p['name']}: {res['signal']}")
                oracle_out = _collect_js_outputs(rt_dir / "oracle")
                oracle_js = next(iter(oracle_out.values()))
                got_js = rt_row["js"]
                (rt_dir / "want.mjs").write_bytes(oracle_js.encode("utf-8"))
                (rt_dir / "got.mjs").write_bytes(got_js.encode("utf-8"))
                want_proc = subprocess.run(
                    [node_bin, str(rt_dir / "want.mjs")],
                    capture_output=True,
                    timeout=30,
                    check=False,
                )
                if want_proc.returncode != 0:
                    raise RuntimeError(
                        f"node want.mjs failed ({want_proc.returncode}): "
                        f"{want_proc.stderr.decode('utf-8', errors='replace')}"
                    )
                got_proc = subprocess.run(
                    [node_bin, str(rt_dir / "got.mjs")],
                    capture_output=True,
                    timeout=30,
                    check=False,
                )
                if got_proc.returncode != 0:
                    raise RuntimeError(
                        f"node got.mjs failed ({got_proc.returncode}): "
                        f"{got_proc.stderr.decode('utf-8', errors='replace')}"
                    )
                if got_proc.stdout != want_proc.stdout:
                    raise AssertionError(
                        f"runtime mismatch in {p['name']}: "
                        f"want={want_proc.stdout!r}, got={got_proc.stdout!r}"
                    )
                runtime_passed += 1
            finally:
                shutil.rmtree(rt_dir, ignore_errors=True)

        print(
            "TS 7.1.2 Transpile",
            {
                "selected": len(units),
                "checked": len(valid_units),
                "skipped": skipped,
                "exact": exact,
                "normalized": normalized,
                "mismatches": len(mismatches),
                "runtime": f"{runtime_passed}/{len(RUNTIME_PROGRAMS)}",
            },
        )
        if mismatches:
            raise RuntimeError(
                f"Transpile mismatches ({len(mismatches)}): {json.dumps(mismatches[:10])}"
            )
    finally:
        shutil.rmtree(work, ignore_errors=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
