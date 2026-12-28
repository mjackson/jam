#!/usr/bin/env python3
"""Verify two-way parity between Blood WebBridge constants (`web_opcodes.blood`,
`web_json_buffer.blood`) and `packages/runtime/c/web_bridge.h`."""

import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BLOOD_OPCODES_PATH = os.path.join(ROOT, "packages", "web", "src", "web_opcodes.blood")
BLOOD_JSON_BUF_PATH = os.path.join(ROOT, "packages", "web", "src", "web_json_buffer.blood")
WEB_BRIDGE_H_PATH = os.path.join(ROOT, "packages", "runtime", "c", "web_bridge.h")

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

URL_FIELDS = [
    ("URL_FIELD_HREF", "JAM_URL_FIELD_HREF", 0),
    ("URL_FIELD_PROTOCOL", "JAM_URL_FIELD_PROTOCOL", 1),
    ("URL_FIELD_USERNAME", "JAM_URL_FIELD_USERNAME", 2),
    ("URL_FIELD_PASSWORD", "JAM_URL_FIELD_PASSWORD", 3),
    ("URL_FIELD_HOST", "JAM_URL_FIELD_HOST", 4),
    ("URL_FIELD_HOSTNAME", "JAM_URL_FIELD_HOSTNAME", 5),
    ("URL_FIELD_PORT", "JAM_URL_FIELD_PORT", 6),
    ("URL_FIELD_PATHNAME", "JAM_URL_FIELD_PATHNAME", 7),
    ("URL_FIELD_SEARCH", "JAM_URL_FIELD_SEARCH", 8),
    ("URL_FIELD_HASH", "JAM_URL_FIELD_HASH", 9),
]

BUF_ENCODINGS = [
    ("WEB_BUF_UTF8", "JAM_BUF_ENC_UTF8", 0),
    ("WEB_BUF_HEX", "JAM_BUF_ENC_HEX", 1),
    ("WEB_BUF_BASE64", "JAM_BUF_ENC_BASE64", 2),
    ("WEB_BUF_BASE64URL", "JAM_BUF_ENC_BASE64URL", 3),
    ("WEB_BUF_LATIN1", "JAM_BUF_ENC_LATIN1", 4),
    ("WEB_BUF_ASCII", "JAM_BUF_ENC_ASCII", 5),
    ("WEB_BUF_LATIN1_UTF16", "JAM_BUF_ENC_LATIN1_UTF16", 6),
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


def strip_comments(src: str) -> str:
    src = re.sub(r"/\*.*?\*/", "", src, flags=re.S)
    return re.sub(r"//[^\n]*", "", src)


def main() -> int:
    ok = True
    with open(WEB_BRIDGE_H_PATH, "r", encoding="utf-8") as f:
        hdr = strip_comments(f.read())
    with open(BLOOD_OPCODES_PATH, "r", encoding="utf-8") as f:
        bld = strip_comments(f.read())
    with open(BLOOD_JSON_BUF_PATH, "r", encoding="utf-8") as f:
        jbuf = strip_comments(f.read())

    for b_name, c_name, val in OPCODES:
        if not re.search(rf"\b{re.escape(c_name)}\s*=\s*{val}(?![0-9A-Za-z_])", hdr):
            print(f"FAIL: web_bridge.h missing/mismatched {c_name} = {val}", file=sys.stderr)
            ok = False
        if not re.search(rf"pub\s+const\s+{re.escape(b_name)}\s*:\s*u32\s*=\s*{val}(?![0-9A-Za-z_])", bld):
            print(f"FAIL: web_opcodes.blood missing/mismatched {b_name} = {val}", file=sys.stderr)
            ok = False

    for b_name, c_name, val in URL_FIELDS:
        if not re.search(rf"\b{re.escape(c_name)}\s*=\s*{val}(?![0-9A-Za-z_])", hdr):
            print(f"FAIL: web_bridge.h missing/mismatched {c_name} = {val}", file=sys.stderr)
            ok = False
        if not re.search(rf"pub\s+const\s+{re.escape(b_name)}\s*:\s*u8\s*=\s*{val}(?![0-9A-Za-z_])", bld):
            print(f"FAIL: web_opcodes.blood missing/mismatched {b_name} = {val}", file=sys.stderr)
            ok = False

    for b_name, c_name, val in BUF_ENCODINGS:
        if not re.search(rf"\b{re.escape(c_name)}\s*=\s*{val}(?![0-9A-Za-z_])", hdr):
            print(f"FAIL: web_bridge.h missing/mismatched {c_name} = {val}", file=sys.stderr)
            ok = False
        if not re.search(rf"pub\s+const\s+{re.escape(b_name)}\s*:\s*u8\s*=\s*{val}(?![0-9A-Za-z_])", jbuf):
            print(f"FAIL: web_json_buffer.blood missing/mismatched {b_name} = {val}", file=sys.stderr)
            ok = False

    for b_name, c_name, val in STATUS_CODES:
        c_pat = rf"#define\s+{re.escape(c_name)}\s+(?:\(\s*{val}\s*\)|{val})(?![0-9A-Za-z_])"
        if not re.search(c_pat, hdr):
            print(f"FAIL: web_bridge.h missing/mismatched {c_name} = {val}", file=sys.stderr)
            ok = False
        if not re.search(rf"pub\s+const\s+{re.escape(b_name)}\s*:\s*i32\s*=\s*{val}(?![0-9A-Za-z_])", bld):
            print(f"FAIL: web_opcodes.blood missing/mismatched {b_name} = {val}", file=sys.stderr)
            ok = False

    checks = [
        ("C opcodes", set(re.findall(r"\bJAM_WEB_OP_[A-Z0-9_]+\b", hdr)), {c for _, c, _ in OPCODES}),
        ("Blood opcodes", set(re.findall(r"\bOP_[A-Z0-9_]+\b", bld)), {b for b, _, _ in OPCODES}),
        ("C URL fields", set(re.findall(r"\bJAM_URL_FIELD_[A-Z0-9_]+\b", hdr)), {c for _, c, _ in URL_FIELDS}),
        ("Blood URL fields", set(re.findall(r"\bURL_FIELD_[A-Z0-9_]+\b", bld)), {b for b, _, _ in URL_FIELDS}),
        ("C Buffer encodings", set(re.findall(r"\bJAM_BUF_ENC_[A-Z0-9_]+\b", hdr)), {c for _, c, _ in BUF_ENCODINGS}),
        ("Blood Buffer encodings", set(re.findall(r"\bWEB_BUF_[A-Z0-9_]+\b", jbuf)), {b for b, _, _ in BUF_ENCODINGS}),
        ("C status codes", set(re.findall(r"\bJAM_WEB_(?:OK|ERR_[A-Z0-9_]+)\b", hdr)), {c for _, c, _ in STATUS_CODES}),
        ("Blood status codes", set(re.findall(r"\bRC_[A-Z0-9_]+\b", bld)), {b for b, _, _ in STATUS_CODES}),
    ]
    for label, actual, expected in checks:
        if actual != expected:
            print(f"FAIL: {label} mismatch: got {sorted(actual)}, expected {sorted(expected)}", file=sys.stderr)
            ok = False

    if not ok:
        return 1
    print("check-web-opcodes: Blood opcodes/fields/encodings and web_bridge.h are in sync")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
