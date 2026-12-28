#!/usr/bin/env python3
"""Generate or verify `packages/web/src/web_globals.blood` and `packages/web/src/web_opcodes.blood`
from modular `packages/web/js/*.js` files, and cross-check `packages/runtime/c/web_bridge.h`
and `packages/runtime/c/web_qjs.h` against the single-source opcode/status/module table."""

import glob
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WEB_DIR = os.path.join(ROOT, "packages", "web", "js")
OUT_GLOBALS_PATH = os.path.join(ROOT, "packages", "web", "src", "web_globals.blood")
OUT_OPCODES_PATH = os.path.join(ROOT, "packages", "web", "src", "web_opcodes.blood")
WEB_BRIDGE_H_PATH = os.path.join(ROOT, "packages", "runtime", "c", "web_bridge.h")
WEB_QJS_H_PATH = os.path.join(ROOT, "packages", "runtime", "c", "web_qjs.h")

# Single source of truth for lazy Web Standards JS modules.
# Module 0 (`MOD_BOOT`) runs eagerly at context creation to capture tamper-proof intrinsics
# and install self-replacing lazy getters on `globalThis`. All other modules are deserialized
# and evaluated on demand on first access.
# Tuple format: (mod_id, blood_const, js_filename, [(global_name, enumerable, skip_if_present), ...])
MODULES = [
    (0, "MOD_BOOT", "00_boot.js", []),
    (1, "MOD_WEBIDL", "00_webidl.js", [("DOMException", False, False)]),
    (2, "MOD_ENCODING", "10_encoding.js", [
        ("atob", True, False),
        ("btoa", True, False),
        ("TextEncoder", False, False),
        ("TextDecoder", False, False),
    ]),
    (3, "MOD_URL", "20_url.js", [
        ("URL", False, False),
        ("URLSearchParams", False, False),
    ]),
    (4, "MOD_FORM_DATA", "30_form_data.js", [("FormData", False, False)]),
    (5, "MOD_BUFFER", "40_buffer.js", [("Buffer", False, False)]),
    (6, "MOD_RESPONSE", "50_response.js", [("Response", False, True)]),
]

# Single source of truth for Native Blood Web Standards opcodes and status codes.
# Ranges: 4B = 1..39, 4C = 40..69, 4D = 70..99, 4E = 100..129, 4F = 130..159.
OPCODES = [
    ("OP_URL_PARSE", "JAM_WEB_OP_URL_PARSE", 1),
    ("OP_URL_SET", "JAM_WEB_OP_URL_SET", 2),
    ("OP_URL_CAN_PARSE", "JAM_WEB_OP_URL_CAN_PARSE", 3),
    ("OP_URLSP_PARSE", "JAM_WEB_OP_URLSP_PARSE", 4),
    ("OP_URLSP_SERIALIZE", "JAM_WEB_OP_URLSP_SERIALIZE", 5),
    ("OP_URLSP_SORT", "JAM_WEB_OP_URLSP_SORT", 6),
    ("OP_TEXT_ENCODE", "JAM_WEB_OP_TEXT_ENCODE", 10),
    ("OP_TEXT_ENCODE_INTO", "JAM_WEB_OP_TEXT_ENCODE_INTO", 11),
    ("OP_TEXT_DECODER_INIT", "JAM_WEB_OP_TEXT_DECODER_INIT", 12),
    ("OP_TEXT_DECODE", "JAM_WEB_OP_TEXT_DECODE", 13),
    ("OP_BTOA", "JAM_WEB_OP_BTOA", 14),
    ("OP_ATOB", "JAM_WEB_OP_ATOB", 15),
    ("OP_JSON_CANONICALIZE", "JAM_WEB_OP_JSON_CANONICALIZE", 20),
    ("OP_BUF_ENCODE", "JAM_WEB_OP_BUF_ENCODE", 21),
    ("OP_BUF_DECODE", "JAM_WEB_OP_BUF_DECODE", 22),
]

STATUS_CODES = [
    ("RC_OK", "JAM_WEB_OK", 0),
    ("RC_UNREGISTERED", "JAM_WEB_ERR_UNREGISTERED", -1),
    ("RC_BUF_TOO_SMALL", "JAM_WEB_ERR_BUF_TOO_SMALL", -2),
    ("RC_TYPE_ERROR", "JAM_WEB_ERR_TYPE_ERROR", -3),
    ("RC_RANGE_ERROR", "JAM_WEB_ERR_RANGE_ERROR", -4),
    ("RC_INVALID_CHAR", "JAM_WEB_ERR_INVALID_CHAR", -5),
    ("RC_SYNTAX_ERROR", "JAM_WEB_ERR_SYNTAX_ERROR", -6),
    ("RC_NOT_SUPPORTED", "JAM_WEB_ERR_NOT_SUPPORTED", -7),
    ("RC_OPERATION", "JAM_WEB_ERR_OPERATION", -8),
    ("RC_DATA_ERROR", "JAM_WEB_ERR_DATA_ERROR", -9),
]

JS_IDENT_RE = re.compile(r"^[A-Za-z_$][A-Za-z0-9_$]*$")


def escape_blood_str(s: str) -> str:
    """Escape a Python string for a Blood double-quoted string literal (`$$` for `$`)."""
    out = []
    for ch in s:
        if ch == "\\":
            out.append("\\\\")
        elif ch == '"':
            out.append('\\"')
        elif ch == "$":
            out.append("$$")
        elif ch == "\n":
            out.append("\\n")
        elif ch == "\r":
            out.append("\\r")
        elif ch == "\t":
            out.append("\\t")
        elif ord(ch) < 0x20 or ord(ch) == 0x7F:
            out.append(f"\\u{{{ord(ch):x}}}")
        else:
            out.append(ch)
    return "".join(out)


def strip_c_comments(src: str) -> str:
    src = re.sub(r"/\*.*?\*/", "", src, flags=re.S)
    return re.sub(r"//[^\n]*", "", src)


def render_js_opcodes_for(body: str) -> str:
    """Emit only the OP_*/RC_* constants actually referenced by `body` (zero dead boilerplate)."""
    used_ops = [(n, v) for n, _, v in OPCODES if re.search(rf"\b{re.escape(n)}\b", body)]
    used_rcs = [(n, v) for n, _, v in STATUS_CODES if re.search(rf"\b{re.escape(n)}\b", body)]
    if not used_ops and not used_rcs:
        return ""
    lines = ["  // ---- Auto-generated WebBridge opcodes & status codes ----"]
    for name, val in used_ops:
        lines.append(f"  const {name} = {val};")
    for name, val in used_rcs:
        lines.append(f"  const {name} = {val};")
    lines.append("\n")
    return "\n".join(lines)


def render_boot_table() -> str:
    lines = ["  // ---- Auto-generated lazy Web module table ----"]
    for mod_id, const_name, _, _ in MODULES:
        lines.append(f"  const {const_name} = {mod_id};")
    lines.append("  const LAZY_GLOBALS = [")
    for _, const_name, _, exports in MODULES:
        for gname, enum_flag, skip_flag in exports:
            e = "true" if enum_flag else "false"
            s = "true" if skip_flag else "false"
            lines.append(f"    ['{gname}', {const_name}, {e}, {s}],")
    lines.append("  ];\n")
    return "\n".join(lines)


def wrap_module_source(mod_id: int, body: str) -> str:
    if not body.endswith("\n"):
        body += "\n"
    if mod_id == 0:
        return (
            "(function(loadMod) {\n"
            "  'use strict';\n\n"
            + render_boot_table()
            + "\n"
            + body
            + "})\n"
        )
    if mod_id == 1:
        return (
            "(function(I, bridge) {\n"
            "  'use strict';\n\n"
            + render_js_opcodes_for(body)
            + body
            + "})\n"
        )
    return (
        "(function(rt) {\n"
        "  'use strict';\n\n"
        + render_js_opcodes_for(body)
        + body
        + "})\n"
    )


def render_opcodes_blood() -> str:
    lines = [
        "namespace jam_web",
        "",
        "// AUTO-GENERATED by `scripts/gen_web_globals.py`.",
        "// Single source of truth shared with `packages/web/js/*.js` and `packages/runtime/c/web_bridge.h`.",
        "",
        f"pub const MOD_COUNT: u32 = {len(MODULES)}",
    ]
    for mod_id, const_name, _, _ in MODULES:
        lines.append(f"pub const {const_name}: u32 = {mod_id}")
    lines.append("")
    for name, _, val in OPCODES:
        lines.append(f"pub const {name}: u32 = {val}")
    lines.append("")
    for name, _, val in STATUS_CODES:
        lines.append(f"pub const {name}: i32 = {val}")
    lines.append("")
    return "\n".join(lines)


def verify_module_files() -> None:
    if len(MODULES) < 2 or MODULES[0][1] != "MOD_BOOT" or MODULES[0][3] != [] or MODULES[1][1] != "MOD_WEBIDL":
        raise SystemExit("ERROR: MODULES[0] must be MOD_BOOT with no exports and MODULES[1] must be MOD_WEBIDL")
    expected_ids = list(range(len(MODULES)))
    actual_ids = [m[0] for m in MODULES]
    if actual_ids != expected_ids:
        raise SystemExit(f"ERROR: MODULES IDs must be contiguous 0..{len(MODULES)-1}, got {actual_ids}")
    seen_consts = set()
    seen_globals = set()
    for _, const_name, _, exports in MODULES:
        if const_name in seen_consts or not JS_IDENT_RE.match(const_name):
            raise SystemExit(f"ERROR: duplicate or invalid module constant {const_name!r}")
        seen_consts.add(const_name)
        for gname, _, _ in exports:
            if gname in seen_globals or not JS_IDENT_RE.match(gname):
                raise SystemExit(f"ERROR: duplicate or invalid global name {gname!r}")
            seen_globals.add(gname)
    disk_files = sorted(os.path.basename(p) for p in glob.glob(os.path.join(WEB_DIR, "*.js")))
    manifest_files = sorted(m[2] for m in MODULES)
    if disk_files != manifest_files:
        raise SystemExit(
            f"ERROR: packages/web/js/*.js ({disk_files}) does not match MODULES ({manifest_files})"
        )


def render_globals_blood() -> str:
    verify_module_files()
    lines = [
        "namespace jam_web",
        "",
        "// AUTO-GENERATED from `packages/web/js/*.js` by `scripts/gen_web_globals.py`.",
        "// Edit the modular files under `packages/web/js/` and run `make gen-web-js`.",
        "// Emitted as static `.rodata` string constants (zero runtime string-building allocations).",
        "",
    ]
    for mod_id, const_name, filename, _ in MODULES:
        path = os.path.join(WEB_DIR, filename)
        with open(path, "r", encoding="utf-8") as f:
            wrapped = wrap_module_source(mod_id, f.read())
        lines.append(f'priv const {const_name}_JS: str = "{escape_blood_str(wrapped)}"')
    lines.append("")
    lines.append("pub fn web_module_js(mod_id: u32) -> Option<str> {")
    for _, const_name, _, _ in MODULES:
        lines.append(f"    if mod_id == {const_name} {{ return .Some({const_name}_JS) }}")
    lines.append("    .None")
    lines.append("}")
    lines.append("")
    return "\n".join(lines)


def check_c_headers() -> bool:
    ok = True
    with open(WEB_BRIDGE_H_PATH, "r", encoding="utf-8") as f:
        hdr = strip_c_comments(f.read())
    for _, c_name, val in OPCODES:
        if not re.search(rf"\b{re.escape(c_name)}\s*=\s*{val}(?![0-9A-Za-z_])", hdr):
            print(f"FAIL: packages/runtime/c/web_bridge.h missing or mismatched {c_name} = {val}", file=sys.stderr)
            ok = False
    for _, c_name, val in STATUS_CODES:
        pat = rf"#define\s+{re.escape(c_name)}\s+(?:\(\s*{val}\s*\)|{val})(?![0-9A-Za-z_])"
        if not re.search(pat, hdr):
            print(f"FAIL: packages/runtime/c/web_bridge.h missing or mismatched {c_name} = {val}", file=sys.stderr)
            ok = False

    # Two-way set check against stray C opcodes / status codes.
    c_ops = set(re.findall(r"\bJAM_WEB_OP_[A-Z0-9_]+\b", hdr))
    py_ops = {c_name for _, c_name, _ in OPCODES}
    if c_ops != py_ops:
        print(f"FAIL: packages/runtime/c/web_bridge.h opcodes ({sorted(c_ops)}) != gen_web_globals.py ({sorted(py_ops)})", file=sys.stderr)
        ok = False
    c_rcs = set(re.findall(r"\bJAM_WEB_(?:OK|ERR_[A-Z0-9_]+)\b", hdr))
    py_rcs = {c_name for _, c_name, _ in STATUS_CODES}
    if c_rcs != py_rcs:
        print(f"FAIL: packages/runtime/c/web_bridge.h status codes ({sorted(c_rcs)}) != gen_web_globals.py ({sorted(py_rcs)})", file=sys.stderr)
        ok = False

    # Cross-check JAM_WEB_MAX_MODULES in packages/runtime/c/web_qjs.h.
    with open(WEB_QJS_H_PATH, "r", encoding="utf-8") as f:
        qjs_hdr = strip_c_comments(f.read())
    m = re.search(r"#define\s+JAM_WEB_MAX_MODULES\s+(\d+)u?(?![0-9A-Za-z_])", qjs_hdr)
    if not m:
        print("FAIL: packages/runtime/c/web_qjs.h missing #define JAM_WEB_MAX_MODULES", file=sys.stderr)
        ok = False
    else:
        c_max = int(m.group(1))
        if len(MODULES) > c_max:
            print(f"FAIL: MODULES count ({len(MODULES)}) exceeds JAM_WEB_MAX_MODULES ({c_max})", file=sys.stderr)
            ok = False
    return ok


def main() -> int:
    check_only = "--check" in sys.argv[1:]
    expected_globals = render_globals_blood()
    expected_opcodes = render_opcodes_blood()

    if check_only:
        if not check_c_headers():
            return 1
        for path, expected, label in [
            (OUT_GLOBALS_PATH, expected_globals, "packages/web/src/web_globals.blood"),
            (OUT_OPCODES_PATH, expected_opcodes, "packages/web/src/web_opcodes.blood"),
        ]:
            if not os.path.exists(path):
                print(f"FAIL: {label} is missing; run `make gen-web-js`", file=sys.stderr)
                return 1
            with open(path, "r", encoding="utf-8") as f:
                if f.read() != expected:
                    print(f"FAIL: {label} is out of sync; run `make gen-web-js`", file=sys.stderr)
                    return 1
        print("check-web-js: packages/web/src/web_globals.blood, packages/web/src/web_opcodes.blood, web_bridge.h, and web_qjs.h are in sync")
        return 0

    if not check_c_headers():
        return 1
    with open(OUT_GLOBALS_PATH, "w", encoding="utf-8") as f:
        f.write(expected_globals)
    with open(OUT_OPCODES_PATH, "w", encoding="utf-8") as f:
        f.write(expected_opcodes)
    print(f"gen-web-js: wrote {OUT_GLOBALS_PATH} and {OUT_OPCODES_PATH}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
