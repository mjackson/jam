#!/usr/bin/env python3
"""Generate or verify `src/web_globals.blood` from modular `web/*.js` sources."""

import glob
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WEB_DIR = os.path.join(ROOT, "web")
OUT_PATH = os.path.join(ROOT, "src", "web_globals.blood")

HEADER = (
    "(function(webCall, strToUtf16, strToUtf8, utf8ToStr, latin1ToStr, bufSrcFast) {\n"
    "  'use strict';\n\n"
)
FOOTER = "})\n"


def escape_blood_str(s: str) -> str:
    return (
        s.replace("\\", "\\\\")
        .replace('"', '\\"')
        .replace("$", "\\$")
        .replace("\n", "\\n")
        .replace("\r", "\\r")
        .replace("\t", "\\t")
    )


def render_blood() -> str:
    js_files = sorted(glob.glob(os.path.join(WEB_DIR, "*.js")))
    if not js_files:
        raise SystemExit("ERROR: no JS files found under web/")

    parts = [HEADER]
    for path in js_files:
        with open(path, "r", encoding="utf-8") as f:
            parts.append(f.read())
            if not parts[-1].endswith("\n"):
                parts.append("\n")
    parts.append(FOOTER)
    combined = "".join(parts)

    lines = [
        "namespace jam",
        "",
        "// AUTO-GENERATED from `web/*.js` by `scripts/gen_web_globals.py`.",
        "// Edit the modular files under `web/` and run `make gen-web-js`.",
        "// Kept in Blood so `runtime/web_qjs.c` contains zero embedded JS source blobs.",
        "",
        "priv fn web_globals_js() -> str {",
        '    let s = ""',
    ]
    for raw_line in combined.splitlines(keepends=True):
        lines.append(f'    s.push("{escape_blood_str(raw_line)}")')
    lines.append("    move s")
    lines.append("}")
    lines.append("")
    return "\n".join(lines)


def main() -> int:
    check_only = "--check" in sys.argv[1:]
    expected = render_blood()
    if check_only:
        if not os.path.exists(OUT_PATH):
            print("FAIL: src/web_globals.blood is missing; run `make gen-web-js`", file=sys.stderr)
            return 1
        with open(OUT_PATH, "r", encoding="utf-8") as f:
            actual = f.read()
        if actual != expected:
            print("FAIL: src/web_globals.blood is out of sync with web/*.js; run `make gen-web-js`", file=sys.stderr)
            return 1
        print("check-web-js: src/web_globals.blood matches web/*.js")
        return 0

    with open(OUT_PATH, "w", encoding="utf-8") as f:
        f.write(expected)
    print(f"gen-web-js: wrote {OUT_PATH}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
