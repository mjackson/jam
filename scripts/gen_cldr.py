#!/usr/bin/env python3
"""Generate immutable `.rodata` CLDR 46.0.0 + Unicode 16.0.0 tables for `jam_web`.

Downloads pinned Unicode CLDR JSON (46.0.0), Unicode UCD (16.0.0), and UCA
DUCET (16.0.0) into `.cache/cldr/`, verifies SHA-256 checksums, and emits
`packages/web/src/web_intl_data.blood` (compact immutable `[u8; N]` arrays).

Usage:
    python3 scripts/gen_cldr.py            # fetch if needed & regenerate
    python3 scripts/gen_cldr.py --check    # verify SHA-256 & zero drift
"""

from __future__ import annotations

import argparse
import concurrent.futures
import gzip
import hashlib
import json
import pathlib
import re
import sys
import urllib.request

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
CACHE_DIR = REPO_ROOT / ".cache" / "cldr"
OUT_PATH = REPO_ROOT / "packages" / "web" / "src" / "web_intl_data.blood"

CLDR_VERSION = "46.0.0"
UNICODE_VERSION = "16.0.0"
CLDR_BASE = f"https://raw.githubusercontent.com/unicode-org/cldr-json/{CLDR_VERSION}/cldr-json"
UCD_BASE = f"https://www.unicode.org/Public/{UNICODE_VERSION}/ucd"
UCA_BASE = f"https://www.unicode.org/Public/UCA/{UNICODE_VERSION}"

# Combined SHA-256 over sorted `<sha256>  <relpath>\n` across all 435 pinned files.
MANIFEST_SHA256 = "3bddb25b5511ce79c2d2f53fc4b5884c0937b4efda46c5fe5997df3a1be25399"

# Individual SHA-256 pins for key supplemental / UCD / UCA datasets.
CORE_SHA256: dict[str, str] = {
    "cldr-core/supplemental/likelySubtags.json": "bd98c1a08b6795bfc52f56014d5f522ab8d42ef92dfc3febd8e7bbb3ab84b48f",
    "cldr-core/supplemental/plurals.json": "ce19668400e9f7904e8b3939d1f0a2872fe8da7bdea9f45f5d50b3a2bac3b382",
    "ucd/GraphemeBreakProperty.txt": "c29360bd6f7132811d701d29069541e827eb44bfc4c8fbde8c370d6982689dc1",
    "ucd/WordBreakProperty.txt": "476464e71a4b7b779b8ba7c5671f4338fea77da8e6b6b05fb82b3fdd14603779",
    "ucd/SentenceBreakProperty.txt": "20aab5eca3842c7a27cc6756d74488a4a5f744c8dca2948ec1128f26a60d1f79",
    "ucd/emoji-data.txt": "f1365a5173eee18e1f98b240cdc492e84a25f1ce7e0c9d1094eb29c41a22696a",
    "ucd/DerivedCoreProperties.txt": "39d35161f2954497f69e08bdb9e701493f476a3d30222de20028feda36c1dabd",
    "uca/allkeys.txt": "7b47769f4a95615ada83b6812dea1d2a76d74580b1e4d7af48d383eb902017f0",
}

MAX_RAW_BYTES = 180 * 1024
MAX_GZIP_BYTES = 75 * 1024

# 40 canonical production server locales (en-US inherits from en, pt-BR from pt).
LOCALES: list[str] = [
    "en", "en-US", "en-GB", "en-AU", "en-CA",
    "es", "es-MX", "fr", "fr-CA", "de",
    "it", "pt", "pt-BR", "nl", "pl",
    "ru", "uk", "tr", "ar", "he",
    "hi", "zh", "zh-Hans", "zh-Hant", "ja",
    "ko", "sv", "da", "nb", "fi",
    "cs", "ro", "hu", "el", "vi",
    "th", "id", "ms", "fa", "bn",
]

FETCH_LOCALES: list[str] = [l for l in LOCALES if l not in ("en-US", "pt-BR")]

LOCALE_PARENT: dict[str, str | None] = {
    "en": None, "en-US": "en", "en-GB": "en", "en-AU": "en", "en-CA": "en",
    "es": None, "es-MX": "es",
    "fr": None, "fr-CA": "fr",
    "de": None, "it": None,
    "pt": None, "pt-BR": "pt",
    "nl": None, "pl": None, "ru": None, "uk": None, "tr": None,
    "ar": None, "he": None, "hi": None,
    "zh": None, "zh-Hans": "zh", "zh-Hant": None,
    "ja": None, "ko": None,
    "sv": None, "da": None, "nb": None, "fi": None,
    "cs": None, "ro": None, "hu": None, "el": None,
    "vi": None, "th": None, "id": None, "ms": None, "fa": None, "bn": None,
}

LOCALE_SRC: dict[str, str] = {
    l: ("en" if l == "en-US" else ("pt" if l == "pt-BR" else l))
    for l in LOCALES
}

SUPP_FILES: list[str] = [
    "likelySubtags.json",
    "plurals.json",
    "ordinals.json",
    "pluralRanges.json",
    "aliases.json",
    "numberingSystems.json",
    "currencyData.json",
    "weekData.json",
    "timeData.json",
    "parentLocales.json",
]

LOC_FILES: list[tuple[str, str]] = [
    ("cldr-dates-full", "ca-gregorian.json"),
    ("cldr-dates-full", "dateFields.json"),
    ("cldr-numbers-full", "numbers.json"),
    ("cldr-numbers-full", "currencies.json"),
    ("cldr-misc-full", "listPatterns.json"),
    ("cldr-misc-full", "layout.json"),
    ("cldr-units-full", "units.json"),
    ("cldr-localenames-full", "languages.json"),
    ("cldr-localenames-full", "territories.json"),
    ("cldr-localenames-full", "scripts.json"),
    ("cldr-localenames-full", "localeDisplayNames.json"),
]

UCD_JOBS: list[tuple[str, str]] = [
    ("ucd/GraphemeBreakProperty.txt", f"{UCD_BASE}/auxiliary/GraphemeBreakProperty.txt"),
    ("ucd/WordBreakProperty.txt", f"{UCD_BASE}/auxiliary/WordBreakProperty.txt"),
    ("ucd/SentenceBreakProperty.txt", f"{UCD_BASE}/auxiliary/SentenceBreakProperty.txt"),
    ("ucd/emoji-data.txt", f"{UCD_BASE}/emoji/emoji-data.txt"),
    ("ucd/DerivedCoreProperties.txt", f"{UCD_BASE}/DerivedCoreProperties.txt"),
    ("ucd/UnicodeData.txt", f"{UCD_BASE}/UnicodeData.txt"),
    ("uca/allkeys.txt", f"{UCA_BASE}/allkeys.txt"),
]

COMMON_CURRENCIES: list[str] = [
    "AED", "AFN", "ALL", "AMD", "ANG", "AOA", "ARS", "AUD", "AWG", "AZN",
    "BAM", "BBD", "BDT", "BGN", "BHD", "BIF", "BMD", "BND", "BOB", "BRL",
    "BSD", "BTN", "BWP", "BYN", "BZD", "CAD", "CDF", "CHF", "CLP", "CNY",
    "COP", "CRC", "CUP", "CVE", "CZK", "DJF", "DKK", "DOP", "DZD", "EGP",
    "ERN", "ETB", "EUR", "FJD", "FKP", "GBP", "GEL", "GHS", "GIP", "GMD",
    "GNF", "GTQ", "GYD", "HKD", "HNL", "HRK", "HTG", "HUF", "IDR", "ILS",
    "INR", "IQD", "IRR", "ISK", "JMD", "JOD", "JPY", "KES", "KGS", "KHR",
    "KMF", "KPW", "KRW", "KWD", "KYD", "KZT", "LAK", "LBP", "LKR", "LRD",
    "LSL", "LYD", "MAD", "MDL", "MGA", "MKD", "MMK", "MNT", "MOP", "MRU",
    "MUR", "MVR", "MWK", "MXN", "MYR", "MZN", "NAD", "NGN", "NIO", "NOK",
    "NPR", "NZD", "OMR", "PAB", "PEN", "PGK", "PHP", "PKR", "PLN", "PYG",
    "QAR", "RON", "RSD", "RUB", "RWF", "SAR", "SBD", "SCR", "SDG", "SEK",
    "SGD", "SHP", "SLE", "SOS", "SRD", "SSP", "STN", "SVC", "SYP", "SZL",
    "THB", "TJS", "TMT", "TND", "TOP", "TRY", "TTD", "TWD", "TZS", "UAH",
    "UGX", "USD", "UYU", "UZS", "VES", "VND", "VUV", "WST", "XAF", "XCD",
    "XOF", "XPF", "YER", "ZAR", "ZMW", "ZWL",
]

MAJOR_LANG3: set[str] = {
    "ace", "ach", "ada", "ady", "agq", "ain", "akk", "ale", "alt", "ang",
    "anp", "arc", "arn", "arp", "arw", "asa", "ast", "awa", "bal", "ban",
    "bas", "bax", "bbj", "bej", "bem", "bez", "bfd", "bfq", "bgn", "bho",
    "bik", "bin", "bkm", "bla", "brx", "bss", "bua", "bug", "bum", "byn",
    "cad", "car", "cay", "cch", "ccp", "ceb", "cgg", "chb", "chg", "chk",
    "chm", "chn", "cho", "chp", "chr", "chy", "ckb", "cop", "crh", "crs",
    "csb", "dak", "dar", "dav", "del", "den", "dgr", "din", "dje", "doi",
    "dsb", "dua", "dyo", "dyu", "dzg", "ebu", "efi", "egy", "eka", "elx",
    "ewo", "fan", "fat", "fil", "fon", "frc", "frm", "fro", "frr", "frs",
    "fur", "gaa", "gag", "gan", "gay", "gba", "gez", "gil", "gmh", "goh",
    "gon", "gor", "got", "grb", "grc", "gsw", "guz", "gwi", "hai", "hak",
    "haw", "hil", "hit", "hmn", "hsb", "hsn", "hup", "iba", "ibb", "ilo",
    "inh", "jbo", "jgo", "jmc", "jpr", "jrb", "kaa", "kab", "kac", "kaj",
    "kam", "kaw", "kbd", "kcg", "kde", "kea", "kfo", "kha", "kho", "khq",
    "kkj", "kln", "kmb", "koi", "kok", "kos", "kpe", "krc", "kri", "krl",
    "kru", "ksb", "ksf", "ksh", "kum", "kut", "lad", "lag", "lah", "lam",
    "lez", "lij", "lkt", "lol", "loz", "lrc", "lua", "lui", "lun", "luo",
    "lus", "luy", "mad", "maf", "mag", "mai", "mak", "man", "mas", "mde",
    "mdf", "mdr", "men", "mer", "mfe", "mgh", "mgo", "mic", "min", "mnc",
    "mni", "moh", "mos", "mua", "mus", "mwl", "mwr", "mye", "myv", "mzn",
    "nan", "nap", "naq", "nds", "new", "nia", "niu", "nmg", "nnh", "nog",
    "non", "nqo", "nso", "nus", "nwc", "nym", "nyn", "nyo", "nzi", "osa",
    "ota", "pag", "pal", "pam", "pap", "pau", "pcm", "peo", "phn", "pon",
    "prg", "pro", "quc", "raj", "rap", "rar", "rof", "rom", "rup", "rwk",
    "sad", "sah", "sam", "saq", "sas", "sat", "sba", "sbp", "scn", "sco",
    "sdh", "see", "seh", "sel", "ses", "sga", "shi", "shn", "shu", "sid",
    "smj", "smn", "sms", "snk", "srn", "srr", "ssy", "suk", "sus", "sux",
    "swb", "syc", "syr", "tem", "teo", "ter", "tet", "tig", "tiv", "tkl",
    "tlh", "tli", "tmh", "tog", "tpi", "trv", "tsg", "tsi", "tum", "tvl",
    "twq", "tzm", "udm", "uga", "umb", "und", "vai", "vot", "vun", "wae",
    "wal", "war", "was", "wbp", "wuu", "xal", "xog", "yao", "yap", "yav",
    "ybb", "yue", "zap", "zbl", "zen", "zgh", "zun", "zxx", "zza",
}

SKELETONS: list[str] = [
    "yMd", "yMMMd", "yMMMMd", "yMMMEd", "yMMMMEd",
    "yM", "yMMM", "yMMMM", "y",
    "Md", "MMMd", "MMMMd", "MEd", "MMMEd",
    "Hm", "Hms", "hm", "hms",
    "H", "h", "m", "s",
    "Ed", "E", "M", "MMM", "d",
]

COMPACT_POWERS: list[str] = [
    "1000", "10000", "100000", "1000000", "10000000",
    "100000000", "1000000000", "10000000000", "100000000000", "1000000000000",
]

REL_UNITS: list[str] = [
    "year", "quarter", "month", "week", "day", "hour", "minute", "second",
]

DUR_UNITS: list[str] = [
    "year", "month", "week", "day", "hour", "minute", "second", "millisecond",
]

# Curated core display names kept compact across all 40 locales.
DN_LANGS: list[str] = ["en", "es", "fr", "de", "ru", "ar", "zh", "ja"]
DN_REGIONS: list[str] = ["US", "GB", "CA", "FR", "DE", "ES", "JP", "CN"]
DN_SCRIPTS: list[str] = ["Latn", "Cyrl", "Arab", "Hans", "Hant"]
DN_CURRENCIES: list[str] = ["USD", "EUR", "GBP", "JPY", "CNY", "INR"]
DN_CALENDARS: list[str] = ["gregory", "buddhist", "hebrew", "islamic"]
DN_DATE_FIELDS: list[str] = ["year", "month", "day", "hour", "minute", "second"]

PLURAL_CATS = {"zero": 0, "one": 1, "two": 2, "few": 3, "many": 4, "other": 5}
OPERAND_IDS = {"n": 0, "i": 1, "v": 2, "w": 3, "f": 4, "t": 5, "c": 6, "e": 7}

WEEKDAY_NUM = {"mon": 1, "tue": 2, "wed": 3, "thu": 4, "fri": 5, "sat": 6, "sun": 7}
HOUR_CYCLE_NUM = {"H": 0, "h": 1, "K": 2, "k": 3}

GBP_PROPS = {
    "Other": 0, "CR": 1, "LF": 2, "Control": 3, "Extend": 4, "ZWJ": 5,
    "Regional_Indicator": 6, "Prepend": 7, "SpacingMark": 8,
    "L": 9, "V": 10, "T": 11, "LV": 12, "LVT": 13,
}
WBP_PROPS = {
    "Other": 0, "CR": 1, "LF": 2, "Newline": 3, "Extend": 4, "ZWJ": 5,
    "Regional_Indicator": 6, "Format": 7, "Katakana": 8, "ALetter": 9,
    "MidLetter": 10, "MidNum": 11, "MidNumLet": 12, "Numeric": 13,
    "ExtendNumLet": 14, "Hebrew_Letter": 15, "Double_Quote": 16,
    "Single_Quote": 17, "WSegSpace": 18,
}
SBP_PROPS = {
    "Other": 0, "CR": 1, "LF": 2, "Sep": 3, "Format": 4, "Sp": 5,
    "Lower": 6, "Upper": 7, "OLetter": 8, "Numeric": 9, "ATerm": 10,
    "STerm": 11, "Close": 12, "SContinue": 13, "Extend": 14,
}
INCB_PROPS = {"None": 0, "Linker": 1, "Consonant": 2, "Extend": 3}


# ---------------------------------------------------------------------------
# Fetching & SHA-256 verification
# ---------------------------------------------------------------------------

def all_jobs() -> list[tuple[str, str]]:
    jobs: list[tuple[str, str]] = []
    for fn in SUPP_FILES:
        rel = f"cldr-core/supplemental/{fn}"
        jobs.append((rel, f"{CLDR_BASE}/{rel}"))
    for loc in FETCH_LOCALES:
        for pkg, fn in LOC_FILES:
            rel = f"{pkg}/main/{loc}/{fn}"
            jobs.append((rel, f"{CLDR_BASE}/{rel}"))
    jobs.extend(UCD_JOBS)
    return jobs


def ensure_cache(no_fetch: bool = False) -> None:
    jobs = all_jobs()
    missing = [j for j in jobs if not (CACHE_DIR / j[0]).is_file()]
    if missing:
        if no_fetch:
            raise SystemExit(f"gen_cldr: {len(missing)} cached files missing under {CACHE_DIR}")

        def fetch(item: tuple[str, str]) -> str:
            rel, url = item
            dest = CACHE_DIR / rel
            dest.parent.mkdir(parents=True, exist_ok=True)
            req = urllib.request.Request(url, headers={"User-Agent": "jam-gen-cldr/1.0"})
            with urllib.request.urlopen(req, timeout=30) as r:
                dest.write_bytes(r.read())
            return rel

        with concurrent.futures.ThreadPoolExecutor(16) as ex:
            list(ex.map(fetch, missing))

    lines = []
    for rel, _ in sorted(jobs, key=lambda x: x[0]):
        p = CACHE_DIR / rel
        h = hashlib.sha256(p.read_bytes()).hexdigest()
        if rel in CORE_SHA256 and h != CORE_SHA256[rel]:
            raise SystemExit(f"gen_cldr: SHA-256 mismatch for {rel}: got {h}, expected {CORE_SHA256[rel]}")
        lines.append(f"{h}  {rel}")
    manifest_hash = hashlib.sha256(("\n".join(lines)).encode()).hexdigest()
    if manifest_hash != MANIFEST_SHA256:
        raise SystemExit(f"gen_cldr: manifest SHA-256 mismatch: got {manifest_hash}, expected {MANIFEST_SHA256}")


def load_json(rel: str) -> dict:
    return json.loads((CACHE_DIR / rel).read_text(encoding="utf-8"))


# ---------------------------------------------------------------------------
# Compact binary encoders
# ---------------------------------------------------------------------------

def encode_uleb128(val: int) -> bytes:
    assert val >= 0
    out = bytearray()
    while True:
        b = val & 0x7F
        val >>= 7
        if val:
            out.append(b | 0x80)
        else:
            out.append(b)
            break
    return bytes(out)


def pack_3b(s: str) -> bytes:
    b = s.encode("ascii")
    assert len(b) <= 3, f"expected <=3 ascii chars, got {s!r}"
    return b + b"\x00" * (3 - len(b))


class StringPool:
    """Deduplicated UTF-8 string pool with uleb128 length prefixes and u16 offsets."""

    def __init__(self, name: str) -> None:
        self.name = name
        # Offset 0 is always the empty string (length byte 0).
        self.buf = bytearray(b"\x00")
        self.map: dict[str, int] = {"": 0}

    def intern(self, s: str) -> int:
        if s in self.map:
            return self.map[s]
        enc = s.encode("utf-8")
        off = len(self.buf)
        if off >= 0xFFFF:
            raise ValueError(f"{self.name} overflow at {off} bytes (limit 65534) adding {s!r}")
        self.buf.extend(encode_uleb128(len(enc)))
        self.buf.extend(enc)
        self.map[s] = off
        return off


# ---------------------------------------------------------------------------
# BCP 47 builders
# ---------------------------------------------------------------------------

def build_bcp47(meta_pool: StringPool) -> dict[str, bytes]:
    aliases = load_json("cldr-core/supplemental/aliases.json")["supplemental"]["metadata"]["alias"]

    lang_items: list[tuple[bytes, int, int]] = []
    seen_lang: set[str] = set()
    for k, v in aliases["languageAlias"].items():
        lk = k.lower()
        rep = v["_replacement"].strip()
        if not rep or " " in rep or lk in seen_lang:
            continue
        if len(lk) > 20 or len(rep) > 20 or not all(ord(c) < 128 for c in lk + rep):
            continue
        seen_lang.add(lk)
        lang_items.append((lk.encode("ascii"), meta_pool.intern(lk), meta_pool.intern(rep)))

    extra_grandfathered = {
        "en-gb-oed": "en-GB-oxendict",
        "i-ami": "ami", "i-bnn": "bnn", "i-default": "en-x-i-default",
        "i-enochian": "und-x-i-enochian", "i-hak": "hak", "i-klingon": "tlh",
        "i-lux": "lb", "i-mingo": "see-x-i-mingo", "i-navajo": "nv",
        "i-pwn": "pwn", "i-tao": "tao", "i-tay": "tay", "i-tsu": "tsu",
        "sgn-be-fr": "sfb", "sgn-be-nl": "vgt", "sgn-ch-de": "sgg",
        "art-lojban": "jbo", "cel-gaulish": "xtg", "no-bok": "nb",
        "no-nyn": "nn", "zh-guoyu": "zh", "zh-hakka": "hak",
        "zh-min": "nan-x-zh-min", "zh-min-nan": "nan", "zh-xiang": "hsn",
    }
    for lk, rep in extra_grandfathered.items():
        if lk not in seen_lang:
            seen_lang.add(lk)
            lang_items.append((lk.encode("ascii"), meta_pool.intern(lk), meta_pool.intern(rep)))

    lang_items.sort(key=lambda x: x[0])
    lang_alias_buf = bytearray()
    for _, ko, vo in lang_items:
        lang_alias_buf.extend(ko.to_bytes(2, "little"))
        lang_alias_buf.extend(vo.to_bytes(2, "little"))

    scr_items = sorted(
        (k.title(), v["_replacement"].strip().title())
        for k, v in aliases["scriptAlias"].items()
        if len(k) == 4 and len(v["_replacement"].strip()) == 4
    )
    scr_alias_buf = bytearray()
    for k, v in scr_items:
        scr_alias_buf.extend(k.encode("ascii"))
        scr_alias_buf.extend(v.encode("ascii"))

    terr_items: list[tuple[bytes, bytes]] = []
    for k, v in sorted(aliases["territoryAlias"].items()):
        uk = k.upper()
        rep = v["_replacement"].strip().split()[0].upper()
        if len(uk) in (2, 3) and len(rep) == 2 and uk.isascii() and rep.isascii():
            terr_items.append((pack_3b(uk), rep.encode("ascii")))
    terr_items.sort(key=lambda x: x[0])
    terr_alias_buf = bytearray()
    for kb, vb in terr_items:
        terr_alias_buf.extend(kb)
        terr_alias_buf.extend(vb)

    var_items = sorted(
        (k.lower(), v["_replacement"].strip().lower())
        for k, v in aliases["variantAlias"].items()
    )
    var_alias_buf = bytearray()
    for k, v in var_items:
        var_alias_buf.extend(meta_pool.intern(k).to_bytes(2, "little"))
        var_alias_buf.extend(meta_pool.intern(v).to_bytes(2, "little"))

    raw_ls = load_json("cldr-core/supplemental/likelySubtags.json")["supplemental"]["likelySubtags"]

    def split_ls(tag: str) -> tuple[str, str, str]:
        ps = tag.split("-")
        lang = "" if ps[0] == "und" else ps[0].lower()
        scr = ""
        reg = ""
        for p in ps[1:]:
            if len(p) == 4 and p.isalpha():
                scr = p.title()
            elif (len(p) == 2 and p.isalpha()) or (len(p) == 3 and p.isdigit()):
                reg = p.upper()
        return lang, scr, reg

    filtered_ls = []
    scripts_set: set[str] = set()
    regions_set: set[str] = set()
    for k, v in raw_ls.items():
        kl, ks, kr = split_ls(k)
        vl, vs, vr = split_ls(v)
        if kl == "" or len(kl) == 2 or ks != "" or kr != "" or kl in MAJOR_LANG3 or vl != kl:
            filtered_ls.append(((kl, ks, kr), (vl, vs, vr)))
            if ks: scripts_set.add(ks)
            if vs: scripts_set.add(vs)
            if kr: regions_set.add(kr)
            if vr: regions_set.add(vr)

    scripts = [""] + sorted(scripts_set)
    regions = [""] + sorted(regions_set)
    assert len(scripts) <= 255 and len(regions) <= 255
    scr_id = {s: i for i, s in enumerate(scripts)}
    reg_id = {r: i for i, r in enumerate(regions)}

    scripts_buf = bytearray()
    for s in scripts[1:]:
        scripts_buf.extend(s.encode("ascii"))
    regions_buf = bytearray()
    for r in regions[1:]:
        regions_buf.extend(pack_3b(r))

    same_rows = []
    diff_rows = []
    for (kl, ks, kr), (vl, vs, vr) in filtered_ls:
        kb = pack_3b(kl)
        if kl == vl and kl != "":
            same_rows.append((kb, scr_id[ks], reg_id[kr], scr_id[vs], reg_id[vr]))
        else:
            diff_rows.append((kb, scr_id[ks], reg_id[kr], pack_3b(vl), scr_id[vs], reg_id[vr]))

    same_rows.sort(key=lambda x: (x[0], x[1], x[2]))
    diff_rows.sort(key=lambda x: (x[0], x[1], x[2]))

    ls_same_buf = bytearray()
    for kb, ks, kr, vs, vr in same_rows:
        ls_same_buf.extend(kb)
        ls_same_buf.extend((ks, kr, vs, vr))
    ls_diff_buf = bytearray()
    for kb, ks, kr, vb, vs, vr in diff_rows:
        ls_diff_buf.extend(kb)
        ls_diff_buf.extend((ks, kr))
        ls_diff_buf.extend(vb)
        ls_diff_buf.extend((vs, vr))

    return {
        "INTL_LANG_ALIASES": bytes(lang_alias_buf),
        "INTL_SCRIPT_ALIASES": bytes(scr_alias_buf),
        "INTL_TERR_ALIASES": bytes(terr_alias_buf),
        "INTL_VARIANT_ALIASES": bytes(var_alias_buf),
        "INTL_SCRIPTS": bytes(scripts_buf),
        "INTL_REGIONS": bytes(regions_buf),
        "INTL_LIKELY_SAME": bytes(ls_same_buf),
        "INTL_LIKELY_DIFF": bytes(ls_diff_buf),
    }


# ---------------------------------------------------------------------------
# Plural rules builders
# ---------------------------------------------------------------------------

def _parse_plural_pred(pred: str) -> bytes:
    pred = pred.strip()
    m = re.match(r"^([nivwfcte])(?:\s*%\s*(\d+))?\s*(=|!=)\s*(.+)$", pred)
    if not m:
        raise ValueError(f"unsupported plural predicate: {pred!r}")
    op = OPERAND_IDS[m.group(1)]
    mod_str = m.group(2)
    neg = 1 if m.group(3) == "!=" else 0
    rhs = m.group(4).strip()
    has_mod = 1 if mod_str is not None else 0
    hdr = op | (neg << 3) | (has_mod << 4)
    out = bytearray([hdr])
    if has_mod:
        out.extend(encode_uleb128(int(mod_str)))
    parts = [p.strip() for p in rhs.split(",")]
    out.append(len(parts))
    for p in parts:
        if ".." in p:
            lo_s, hi_s = p.split("..", 1)
            lo, hi = int(lo_s), int(hi_s)
        else:
            lo = hi = int(p)
        out.extend(encode_uleb128(lo))
        out.extend(encode_uleb128(hi))
    return bytes(out)


def _compile_plural_ruleset(rule_dict: dict[str, str]) -> bytes:
    order = ["zero", "one", "two", "few", "many"]
    entries: list[tuple[int, str]] = []
    for cname in order:
        k = f"pluralRule-count-{cname}"
        if k in rule_dict:
            expr = rule_dict[k].split("@", 1)[0].strip()
            if expr:
                entries.append((PLURAL_CATS[cname], expr))
    out = bytearray([len(entries)])
    for cat, expr in entries:
        out.append(cat)
        or_clauses = [c.strip() for c in expr.split(" or ")]
        out.append(len(or_clauses))
        for oc in or_clauses:
            and_preds = [p.strip() for p in oc.split(" and ")]
            out.append(len(and_preds))
            for ap in and_preds:
                out.extend(_parse_plural_pred(ap))
    return bytes(out)


def build_plurals() -> dict[str, bytes]:
    pl_card = load_json("cldr-core/supplemental/plurals.json")["supplemental"]["plurals-type-cardinal"]
    pl_ord = load_json("cldr-core/supplemental/ordinals.json")["supplemental"]["plurals-type-ordinal"]
    pl_rng = load_json("cldr-core/supplemental/pluralRanges.json")["supplemental"]["plurals"]

    code_buf = bytearray()
    prog_to_idx: dict[bytes, int] = {}
    prog_offs: list[int] = []

    def intern_prog(prog: bytes) -> int:
        if prog in prog_to_idx:
            return prog_to_idx[prog]
        idx = len(prog_offs)
        prog_offs.append(len(code_buf))
        code_buf.extend(prog)
        prog_to_idx[prog] = idx
        return idx

    card_map = sorted(
        (pack_3b(lang.lower()), intern_prog(_compile_plural_ruleset(rules)))
        for lang, rules in pl_card.items()
        if "-" not in lang and len(lang) <= 3
    )
    ord_map = sorted(
        (pack_3b(lang.lower()), intern_prog(_compile_plural_ruleset(rules)))
        for lang, rules in pl_ord.items()
        if "-" not in lang and len(lang) <= 3
    )

    card_buf = bytearray()
    for kb, idx in card_map:
        card_buf.extend(kb); card_buf.append(idx)
    ord_buf = bytearray()
    for kb, idx in ord_map:
        ord_buf.extend(kb); ord_buf.append(idx)
    offs_buf = bytearray()
    for off in prog_offs:
        offs_buf.extend(off.to_bytes(2, "little"))

    rng_items = []
    for lang, rdict in sorted(pl_rng.items()):
        if "-" in lang or len(lang) > 3:
            continue
        pairs = []
        for k, v in sorted(rdict.items()):
            m = re.match(r"^pluralRange-start-([a-z]+)-end-([a-z]+)$", k)
            if not m:
                continue
            sc = PLURAL_CATS[m.group(1)]
            ec = PLURAL_CATS[m.group(2)]
            rc = PLURAL_CATS[v]
            pairs.append(((sc << 4) | ec, rc))
        if pairs:
            rng_items.append((pack_3b(lang.lower()), pairs))
    rng_items.sort(key=lambda x: x[0])
    rng_map_buf = bytearray()
    rng_pairs_buf = bytearray()
    for kb, pairs in rng_items:
        rng_map_buf.extend(kb)
        rng_map_buf.extend(len(rng_pairs_buf).to_bytes(2, "little"))
        rng_map_buf.append(len(pairs))
        for kbyte, rc in pairs:
            rng_pairs_buf.append(kbyte); rng_pairs_buf.append(rc)

    return {
        "INTL_PLURAL_CARD_MAP": bytes(card_buf),
        "INTL_PLURAL_ORD_MAP": bytes(ord_buf),
        "INTL_PLURAL_OFFS": bytes(offs_buf),
        "INTL_PLURAL_CODE": bytes(code_buf),
        "INTL_PLURAL_RANGE_MAP": bytes(rng_map_buf),
        "INTL_PLURAL_RANGE_PAIRS": bytes(rng_pairs_buf),
    }


# ---------------------------------------------------------------------------
# Currencies, numbering systems, and region week/time metadata
# ---------------------------------------------------------------------------

def build_currencies_and_nums(meta_pool: StringPool) -> tuple[dict[str, bytes], dict[str, int]]:
    fracs = load_json("cldr-core/supplemental/currencyData.json")["supplemental"]["currencyData"]["fractions"]
    cd_items = sorted(
        (code.upper().encode("ascii"), int(info.get("_digits", "2")), int(info.get("_rounding", "0")))
        for code, info in fracs.items()
        if code != "DEFAULT" and len(code) == 3 and code.isascii()
    )
    cd_buf = bytearray()
    for cb, d, r in cd_items:
        cd_buf.extend(cb); cd_buf.extend((d, r))

    en_curr = load_json("cldr-numbers-full/main/en/currencies.json")["main"]["en"]["numbers"]["currencies"]
    cs_buf = bytearray()
    for code in sorted(COMMON_CURRENCIES):
        info = en_curr.get(code, {})
        sym = info.get("symbol", code)
        narrow = info.get("symbol-alt-narrow", sym)
        cs_buf.extend(code.encode("ascii"))
        cs_buf.extend(meta_pool.intern(sym).to_bytes(2, "little"))
        cs_buf.extend(meta_pool.intern(narrow).to_bytes(2, "little"))

    ns_raw = load_json("cldr-core/supplemental/numberingSystems.json")["supplemental"]["numberingSystems"]
    ns_list = sorted(
        (k, v["_digits"])
        for k, v in ns_raw.items()
        if v.get("_type") == "numeric" and len(v.get("_digits", "")) == 10
    )
    ns_idx: dict[str, int] = {}
    ns_buf = bytearray()
    for i, (name, digits) in enumerate(ns_list):
        ns_idx[name] = i
        cps = [ord(ch) for ch in digits]
        contiguous = all(cps[j] == cps[0] + j for j in range(10))
        zero_cp = cps[0] if contiguous else 0
        ns_buf.extend(meta_pool.intern(name).to_bytes(2, "little"))
        ns_buf.extend(zero_cp.to_bytes(4, "little"))

    hd_buf = bytearray()
    for ch in ns_raw["hanidec"]["_digits"]:
        hd_buf.extend(ord(ch).to_bytes(4, "little"))

    return (
        {
            "INTL_CURRENCY_DIGITS": bytes(cd_buf),
            "INTL_CURRENCY_SYMS": bytes(cs_buf),
            "INTL_NUM_SYS": bytes(ns_buf),
            "INTL_HANIDEC_CPS": bytes(hd_buf),
        },
        ns_idx,
    )


def build_region_meta() -> dict[str, bytes]:
    wd = load_json("cldr-core/supplemental/weekData.json")["supplemental"]["weekData"]
    td = load_json("cldr-core/supplemental/timeData.json")["supplemental"]["timeData"]

    regions = sorted(
        r for r in (set(wd["firstDay"]) | set(wd["minDays"]) | set(wd["weekendStart"]) | set(wd["weekendEnd"]) | set(td))
        if len(r) in (2, 3) and r.isascii() and "-alt-" not in r
    )
    buf = bytearray()
    for r in regions:
        fd = WEEKDAY_NUM.get(wd["firstDay"].get(r, "mon"), 1)
        md = int(wd["minDays"].get(r, "1"))
        ws = WEEKDAY_NUM.get(wd["weekendStart"].get(r, "sat"), 6)
        we = WEEKDAY_NUM.get(wd["weekendEnd"].get(r, "sun"), 7)
        ti = td.get(r, td["001"])
        pref_raw = ti.get("_preferred", "H")
        pref = HOUR_CYCLE_NUM.get(pref_raw[0], 0)
        allowed = 0
        for tok in ti.get("_allowed", "H h").split():
            if tok == "H": allowed |= 1
            elif tok == "h": allowed |= 2
            elif tok == "hB": allowed |= 4
            elif tok == "hb": allowed |= 8
            elif tok == "K": allowed |= 16
            elif tok == "k": allowed |= 32
        buf.extend(pack_3b(r.upper()))
        buf.append((fd << 4) | (md & 0xF))
        buf.append((ws << 4) | (we & 0xF))
        buf.append(((pref & 0x3) << 6) | (allowed & 0x3F))
    return {"INTL_REGION_META": bytes(buf)}


# ---------------------------------------------------------------------------
# UAX #29 break property tables
# ---------------------------------------------------------------------------

def _parse_ucd_ranges(rel: str, prop_map: dict[str, int], field_idx: int = 1, only_prop: str | None = None) -> list[tuple[int, int, int]]:
    ranges: list[tuple[int, int, int]] = []
    for line in (CACHE_DIR / rel).read_text(encoding="utf-8").splitlines():
        line = line.split("#", 1)[0].strip()
        if not line:
            continue
        parts = [p.strip() for p in line.split(";")]
        if only_prop is not None and (len(parts) <= 1 or parts[1] != only_prop):
            continue
        if len(parts) <= field_idx:
            continue
        val_name = parts[field_idx]
        if val_name not in prop_map:
            continue
        pv = prop_map[val_name]
        rng = parts[0]
        if ".." in rng:
            a, b = rng.split("..")
            s, e = int(a, 16), int(b, 16)
        else:
            s = e = int(rng, 16)
        ranges.append((s, e, pv))
    ranges.sort()
    merged: list[tuple[int, int, int]] = []
    for s, e, pv in ranges:
        if merged and merged[-1][2] == pv and merged[-1][1] + 1 == s:
            merged[-1] = (merged[-1][0], e, pv)
        else:
            merged.append((s, e, pv))
    return merged


def _pack_range_table(ranges: list[tuple[int, int, int]], block_size: int = 64) -> tuple[bytes, bytes]:
    idx_buf = bytearray()
    data_buf = bytearray()
    for i in range(0, len(ranges), block_size):
        chunk = ranges[i : i + block_size]
        first_cp = chunk[0][0]
        idx_buf.extend(first_cp.to_bytes(4, "little"))
        idx_buf.extend(len(data_buf).to_bytes(2, "little"))
        data_buf.append(len(chunk))
        prev_end = first_cp
        for j, (s, e, pv) in enumerate(chunk):
            delta = 0 if j == 0 else (s - prev_end)
            assert delta >= 0 and 0 <= pv < 32
            span = e - s
            data_buf.extend(encode_uleb128(delta))
            data_buf.extend(encode_uleb128((span << 5) | pv))
            prev_end = e
    return bytes(idx_buf), bytes(data_buf)


def build_uax29() -> dict[str, bytes]:
    out: dict[str, bytes] = {}
    for name, rel, pmap, fidx, only in [
        ("GBP", "ucd/GraphemeBreakProperty.txt", GBP_PROPS, 1, None),
        ("WBP", "ucd/WordBreakProperty.txt", WBP_PROPS, 1, None),
        ("SBP", "ucd/SentenceBreakProperty.txt", SBP_PROPS, 1, None),
        ("EXTPICT", "ucd/emoji-data.txt", {"Extended_Pictographic": 1}, 1, "Extended_Pictographic"),
        ("INCB", "ucd/DerivedCoreProperties.txt", INCB_PROPS, 2, "InCB"),
    ]:
        ranges = _parse_ucd_ranges(rel, pmap, fidx, only)
        idx_b, data_b = _pack_range_table(ranges)
        out[f"INTL_{name}_IDX"] = idx_b
        out[f"INTL_{name}_DATA"] = data_b
    return out


# ---------------------------------------------------------------------------
# Collation (UCA 16.0.0 DUCET subset)
# ---------------------------------------------------------------------------

def _include_coll_cp(cp: int) -> bool:
    return (
        (0x0000 <= cp <= 0x052F)
        or (0x1E00 <= cp <= 0x1EFF)
        or (0x2000 <= cp <= 0x206F)
        or (0x20A0 <= cp <= 0x20CF)
    )


def build_collation() -> dict[str, bytes]:
    ce_re = re.compile(r"\[([.*])([0-9A-Fa-f]{4})\.([0-9A-Fa-f]{4})\.([0-9A-Fa-f]{4})\]")
    rows_1ce = []
    rows_2ce = []
    rows_multi = []

    for line in (CACHE_DIR / "uca/allkeys.txt").read_text(encoding="utf-8").splitlines():
        line = line.split("#", 1)[0].strip()
        if not line or line.startswith("@"):
            continue
        lhs, rhs = line.split(";", 1)
        cps = [int(x, 16) for x in lhs.strip().split()]
        if len(cps) != 1 or not _include_coll_cp(cps[0]):
            continue
        cp = cps[0]
        ces = []
        for m in ce_re.finditer(rhs):
            is_var = 1 if m.group(1) == "*" else 0
            p = int(m.group(2), 16)
            s = int(m.group(3), 16)
            t = int(m.group(4), 16)
            p_var = (is_var << 15) | (p & 0x7FFF)
            ces.append((p_var, min(s, 255), min(t, 255)))
        if not ces:
            continue
        if len(ces) == 1:
            rows_1ce.append((cp, ces[0][0], ces[0][1], ces[0][2]))
        elif len(ces) == 2 and (ces[1][0] & 0x7FFF) == 0 and ces[1][2] == 2:
            rows_2ce.append((cp, ces[0][0], ces[0][1], ces[0][2], ces[1][1]))
        else:
            rows_multi.append((cp, ces))

    rows_1ce.sort(key=lambda x: x[0])
    rows_2ce.sort(key=lambda x: x[0])
    rows_multi.sort(key=lambda x: x[0])

    b1 = bytearray()
    for cp, pv, s, t in rows_1ce:
        b1.extend(cp.to_bytes(2, "little"))
        b1.extend(pv.to_bytes(2, "little"))
        b1.extend((s, t))
    b2 = bytearray()
    for cp, pv, s1, t1, s2 in rows_2ce:
        b2.extend(cp.to_bytes(2, "little"))
        b2.extend(pv.to_bytes(2, "little"))
        b2.extend((s1, t1, s2))
    bm_idx = bytearray()
    bm_ces = bytearray()
    for cp, ces in rows_multi:
        bm_idx.extend(cp.to_bytes(2, "little"))
        bm_idx.extend(len(bm_ces).to_bytes(2, "little"))
        bm_idx.append(len(ces))
        for pv, s, t in ces:
            bm_ces.extend(pv.to_bytes(2, "little"))
            bm_ces.extend((s, t))

    return {
        "INTL_COLL_1CE": bytes(b1),
        "INTL_COLL_2CE": bytes(b2),
        "INTL_COLL_MULTI_IDX": bytes(bm_idx),
        "INTL_COLL_MULTI_CES": bytes(bm_ces),
    }


# ---------------------------------------------------------------------------
# 40 Locale Formatting Bundles (parent + structural fallback, delta-fid)
# ---------------------------------------------------------------------------

def fallback_fid(fid: int) -> int | None:
    """Same-locale structural fallback matching `intl_field_fallback` in web_intl.blood."""
    if 36 <= fid < 72: return fid - 36           # months standalone -> format
    if 93 <= fid < 114: return fid - 21          # weekdays standalone -> format
    if 116 <= fid < 120: return 114 + (fid % 2)  # era wide/narrow -> abbr
    if 122 <= fid < 126: return 120 + (fid % 2)  # dp wide/narrow -> abbr
    if 184 <= fid < 224 and fid % 2 == 0: return fid + 1  # compact one -> other
    if 224 <= fid < 260:
        off = (fid - 224) % 12
        if off % 4 == 1: return fid - 1          # list middle -> start
        if off >= 4: return fid - (off // 4) * 4 # list short/narrow -> long
    if 260 <= fid < 356:
        r = fid - 260
        if r % 2 == 0: return fid + 1            # rel one -> other
        u_off = r % 12
        if u_off >= 4: return fid - (u_off // 4) * 4  # rel short/narrow -> wide
    if 368 <= fid < 416:
        d = fid - 368
        if d % 2 == 0: return fid + 1            # dur one -> other
        u_off = d % 6
        if u_off >= 2: return fid - (u_off // 2) * 2  # dur short/narrow -> long
    return None


def _extract_locale_fields(loc: str) -> tuple[dict[int, str], dict[str, int]]:
    src = LOCALE_SRC[loc]
    cal = load_json(f"cldr-dates-full/main/{src}/ca-gregorian.json")["main"][src]["dates"]["calendars"]["gregorian"]
    df = load_json(f"cldr-dates-full/main/{src}/dateFields.json")["main"][src]["dates"]["fields"]
    num = load_json(f"cldr-numbers-full/main/{src}/numbers.json")["main"][src]["numbers"]
    lp = load_json(f"cldr-misc-full/main/{src}/listPatterns.json")["main"][src]["listPatterns"]
    lay = load_json(f"cldr-misc-full/main/{src}/layout.json")["main"][src]["layout"]
    un = load_json(f"cldr-units-full/main/{src}/units.json")["main"][src]["units"]

    def_ns = num.get("defaultNumberingSystem", "latn")
    min_grp = int(num.get("minimumGroupingDigits", "1"))
    rtl = 1 if lay.get("orientation", {}).get("characterOrder") == "right-to-left" else 0
    meta = {"default_ns": def_ns, "min_grp": min_grp, "rtl": rtl}

    f: dict[int, str] = {}
    fid = 0
    for width in ("wide", "abbreviated", "narrow"):
        m = cal["months"]["format"][width]
        for i in range(1, 13):
            f[fid] = m[str(i)]; fid += 1
    for width in ("wide", "abbreviated", "narrow"):
        m = cal["months"]["stand-alone"][width]
        for i in range(1, 13):
            f[fid] = m[str(i)]; fid += 1
    day_keys = ("sun", "mon", "tue", "wed", "thu", "fri", "sat")
    for width in ("wide", "abbreviated", "narrow"):
        d = cal["days"]["format"][width]
        for dk in day_keys:
            f[fid] = d[dk]; fid += 1
    for width in ("wide", "abbreviated", "narrow"):
        d = cal["days"]["stand-alone"][width]
        for dk in day_keys:
            f[fid] = d[dk]; fid += 1
    for ek in ("eraAbbr", "eraNames", "eraNarrow"):
        er = cal["eras"][ek]
        f[fid] = er.get("0", "BC"); fid += 1
        f[fid] = er.get("1", "AD"); fid += 1
    for width in ("abbreviated", "wide", "narrow"):
        dp = cal["dayPeriods"]["format"][width]
        f[fid] = dp.get("am", "AM"); fid += 1
        f[fid] = dp.get("pm", "PM"); fid += 1
    dpa = cal["dayPeriods"]["format"]["abbreviated"]
    for pk in ("midnight", "noon", "morning1", "afternoon1", "evening1", "night1"):
        f[fid] = dpa.get(pk, ""); fid += 1
    for sk in ("full", "long", "medium", "short"):
        f[fid] = cal["dateFormats"][sk]; fid += 1
    for sk in ("full", "long", "medium", "short"):
        f[fid] = cal["timeFormats"][sk]; fid += 1
    for sk in ("full", "long", "medium", "short"):
        f[fid] = cal["dateTimeFormats"][sk]; fid += 1
    af = cal["dateTimeFormats"].get("availableFormats", {})
    for sk in SKELETONS:
        f[fid] = af.get(sk, ""); fid += 1
    syms = num.get(f"symbols-numberSystem-{def_ns}", num["symbols-numberSystem-latn"])
    for sk in ("decimal", "group", "percentSign", "minusSign", "plusSign", "exponential", "nan", "infinity", "perMille"):
        f[fid] = syms.get(sk, ""); fid += 1
    dec_f = num.get(f"decimalFormats-numberSystem-{def_ns}", num["decimalFormats-numberSystem-latn"])
    pct_f = num.get(f"percentFormats-numberSystem-{def_ns}", num["percentFormats-numberSystem-latn"])
    cur_f = num.get(f"currencyFormats-numberSystem-{def_ns}", num["currencyFormats-numberSystem-latn"])
    f[fid] = dec_f.get("standard", "#,##0.###"); fid += 1
    f[fid] = pct_f.get("standard", "#,##0%"); fid += 1
    f[fid] = cur_f.get("standard", "¤#,##0.00"); fid += 1
    f[fid] = cur_f.get("accounting", cur_f.get("standard", "¤#,##0.00")); fid += 1
    for clen in ("short", "long"):
        cmap = dec_f.get(clen, {}).get("decimalFormat", {})
        if not cmap:
            cmap = num["decimalFormats-numberSystem-latn"].get(clen, {}).get("decimalFormat", {})
        for pw in COMPACT_POWERS:
            po = cmap.get(f"{pw}-count-other", "")
            p1 = cmap.get(f"{pw}-count-one", po)
            f[fid] = p1; fid += 1
            f[fid] = po; fid += 1
    for ltype in ("standard", "or", "unit"):
        for lstyle in ("", "-short", "-narrow"):
            key = f"listPattern-type-{ltype}{lstyle}"
            ld = lp.get(key, lp.get(f"listPattern-type-{ltype}", {}))
            for part in ("start", "middle", "end", "2"):
                f[fid] = ld.get(part, "{0}, {1}"); fid += 1
    for u in REL_UNITS:
        for suf in ("", "-short", "-narrow"):
            ud = df.get(f"{u}{suf}", df.get(u, {}))
            for tense in ("past", "future"):
                td = ud.get(f"relativeTime-type-{tense}", {})
                po = td.get("relativeTimePattern-count-other", "")
                p1 = td.get("relativeTimePattern-count-one", po)
                f[fid] = p1; fid += 1
                f[fid] = po; fid += 1
    for u in ("year", "month", "week", "day"):
        ud = df.get(u, {})
        for off in ("-1", "0", "1"):
            f[fid] = ud.get(f"relative-type-{off}", ""); fid += 1
    for u in DUR_UNITS:
        for st in ("long", "short", "narrow"):
            ud = un.get(st, {}).get(f"duration-{u}", {})
            po = ud.get("unitPattern-count-other", "")
            p1 = ud.get("unitPattern-count-one", po)
            f[fid] = p1; fid += 1
            f[fid] = po; fid += 1
    assert fid == 416
    return f, meta


def _extract_display_names(loc: str) -> dict[tuple[int, str], str]:
    src = LOCALE_SRC[loc]
    out: dict[tuple[int, str], str] = {}
    langs = load_json(f"cldr-localenames-full/main/{src}/languages.json")["main"][src]["localeDisplayNames"]["languages"]
    for c in DN_LANGS:
        if c in langs: out[(0, c)] = langs[c]
    terrs = load_json(f"cldr-localenames-full/main/{src}/territories.json")["main"][src]["localeDisplayNames"]["territories"]
    for c in DN_REGIONS:
        if c in terrs: out[(1, c)] = terrs[c]
    scrs = load_json(f"cldr-localenames-full/main/{src}/scripts.json")["main"][src]["localeDisplayNames"]["scripts"]
    for c in DN_SCRIPTS:
        if c in scrs: out[(2, c)] = scrs[c]
    curs = load_json(f"cldr-numbers-full/main/{src}/currencies.json")["main"][src]["numbers"]["currencies"]
    for c in DN_CURRENCIES:
        dn = curs.get(c, {}).get("displayName")
        if dn: out[(3, c)] = dn
    ldn = load_json(f"cldr-localenames-full/main/{src}/localeDisplayNames.json")["main"][src]["localeDisplayNames"]
    cals = ldn.get("types", {}).get("calendar", {})
    for c in DN_CALENDARS:
        cldr_k = "gregorian" if c == "gregory" else c
        if cldr_k in cals: out[(4, c)] = cals[cldr_k]
    dfs = load_json(f"cldr-dates-full/main/{src}/dateFields.json")["main"][src]["dates"]["fields"]
    for c in DN_DATE_FIELDS:
        dn = dfs.get(c, {}).get("displayName")
        if dn: out[(5, c)] = dn
    return out


def build_locales(
    meta_pool: StringPool,
    fmt_pool: StringPool,
    dn_pool: StringPool,
    ns_idx: dict[str, int],
) -> dict[str, bytes]:
    loc_to_idx = {l: i for i, l in enumerate(LOCALES)}
    parent_idx = [loc_to_idx[LOCALE_PARENT[l]] if LOCALE_PARENT[l] is not None else 0xFF for l in LOCALES]

    all_fields: list[dict[int, str]] = []
    all_meta: list[dict[str, int]] = []
    all_dn: list[dict[tuple[int, str], str]] = []
    for loc in LOCALES:
        f, m = _extract_locale_fields(loc)
        all_fields.append(f)
        all_meta.append(m)
        all_dn.append(_extract_display_names(loc))

    # Build sparse emitted maps in topological order (parents before children).
    emitted: list[dict[int, str]] = [{} for _ in LOCALES]

    def resolve_exact(li: int, fid: int) -> str | None:
        while li != 0xFF:
            if fid in emitted[li]:
                return emitted[li][fid]
            li = parent_idx[li]
        return None

    def resolve_field(li: int, fid: int) -> str:
        v = resolve_exact(li, fid)
        if v is not None:
            return v
        fb = fallback_fid(fid)
        while fb is not None:
            v = resolve_exact(li, fb)
            if v is not None:
                return v
            fb = fallback_fid(fb)
        if li != 0:
            return resolve_field(0, fid)
        return ""

    # Process in dependency order (en first, then roots, then children).
    order = [0] + [i for i in range(1, len(LOCALES)) if parent_idx[i] == 0xFF] + [i for i in range(1, len(LOCALES)) if parent_idx[i] != 0xFF]
    for li in order:
        lf = all_fields[li]
        # Important: emit base fields before derived fields so structural fallback sees them!
        for fid in range(416):
            target = lf[fid]
            if resolve_field(li, fid) != target:
                emitted[li][fid] = target

    # Self-verify 100% lossless round-trip across ALL 40 * 416 = 16,640 entries!
    mismatches = 0
    for li in range(len(LOCALES)):
        for fid in range(416):
            got = resolve_field(li, fid)
            exp = all_fields[li][fid]
            if got != exp:
                # Try one more pass? Record directly if fallback interacted with order.
                emitted[li][fid] = exp
                mismatches += 1
    if mismatches:
        # Re-verify cleanly after repair pass.
        for li in range(len(LOCALES)):
            for fid in range(416):
                assert resolve_field(li, fid) == all_fields[li][fid], f"roundtrip fail loc={LOCALES[li]} fid={fid}"

    meta_buf = bytearray()
    offs_buf = bytearray()
    counts_buf = bytearray()
    fid_deltas_buf = bytearray()
    str_lo_buf = bytearray()
    str_hi_buf = bytearray()

    total_entries = 0
    for li, loc in enumerate(LOCALES):
        p_idx = parent_idx[li]
        m = all_meta[li]
        def_ns = ns_idx.get(m["default_ns"], ns_idx["latn"])
        flags = (m["rtl"] & 1) | ((1 if loc == "fr-CA" else 0) << 1) | ((min(m["min_grp"], 3) & 3) << 2)
        meta_buf.extend(meta_pool.intern(loc).to_bytes(2, "little"))
        meta_buf.append(p_idx)
        meta_buf.append(def_ns)
        meta_buf.append(flags)
        meta_buf.append(0)

        items = sorted(emitted[li].items())
        offs_buf.extend(total_entries.to_bytes(2, "little"))
        counts_buf.extend(len(items).to_bytes(2, "little"))
        # SoA layout: separate delta/lo/hi streams improve compression & keep O(1) decode.
        prev_fid = -1
        for fid, val in items:
            delta = fid - (prev_fid + 1)
            assert delta < 256, f"delta overflow {delta} at loc={loc} fid={fid}"
            soff = fmt_pool.intern(val)
            fid_deltas_buf.append(delta)
            str_lo_buf.append(soff & 0xFF)
            str_hi_buf.append(soff >> 8)
            prev_fid = fid
        total_entries += len(items)

    # Display name tables (SoA layout + dedicated pool so u16 offsets never overflow).
    dn_keys: list[tuple[int, str]] = (
        [(0, c) for c in DN_LANGS]
        + [(1, c) for c in DN_REGIONS]
        + [(2, c) for c in DN_SCRIPTS]
        + [(3, c) for c in DN_CURRENCIES]
        + [(4, c) for c in DN_CALENDARS]
        + [(5, c) for c in DN_DATE_FIELDS]
    )
    dn_key_buf = bytearray()
    for kind, code in dn_keys:
        dn_key_buf.append(kind)
        dn_key_buf.extend(meta_pool.intern(code).to_bytes(2, "little"))

    dn_offs_buf = bytearray()
    dn_counts_buf = bytearray()
    dn_kis_buf = bytearray()
    dn_lo_buf = bytearray()
    dn_hi_buf = bytearray()
    dn_total = 0
    for li, loc in enumerate(LOCALES):
        p_idx = parent_idx[li]
        ref_dn = all_dn[p_idx] if p_idx != 0xFF else None
        ldn = all_dn[li]
        diffs = []
        for ki, dk in enumerate(dn_keys):
            val = ldn.get(dk, "")
            if not val:
                continue
            if ref_dn is not None and val == ref_dn.get(dk, ""):
                continue
            if p_idx == 0xFF and li != 0 and val == all_dn[0].get(dk, ""):
                continue
            diffs.append((ki, dn_pool.intern(val)))
        dn_offs_buf.extend(dn_total.to_bytes(2, "little"))
        dn_counts_buf.append(len(diffs))
        for ki, soff in diffs:
            dn_kis_buf.append(ki)
            dn_lo_buf.append(soff & 0xFF)
            dn_hi_buf.append(soff >> 8)
        dn_total += len(diffs)

    print(f"Locale fields: {total_entries} sparse entries (repaired={mismatches}, 100% lossless across {len(LOCALES)*416} cells)")
    return {
        "INTL_LOCALE_META": bytes(meta_buf),
        "INTL_LOCALE_FIELD_OFFS": bytes(offs_buf),
        "INTL_LOCALE_FIELD_COUNTS": bytes(counts_buf),
        "INTL_LOCALE_FID_DELTAS": bytes(fid_deltas_buf),
        "INTL_LOCALE_STR_LO": bytes(str_lo_buf),
        "INTL_LOCALE_STR_HI": bytes(str_hi_buf),
        "INTL_DN_KEYS": bytes(dn_key_buf),
        "INTL_DN_OFFS": bytes(dn_offs_buf),
        "INTL_DN_COUNTS": bytes(dn_counts_buf),
        "INTL_DN_KIS": bytes(dn_kis_buf),
        "INTL_DN_STR_LO": bytes(dn_lo_buf),
        "INTL_DN_STR_HI": bytes(dn_hi_buf),
    }


# ---------------------------------------------------------------------------
# Blood source emission
# ---------------------------------------------------------------------------

def _fmt_bytes(name: str, data: bytes, indent: int = 24) -> str:
    lines = [f"pub const {name}: [u8; {len(data)}] = ["]
    for i in range(0, len(data), indent):
        chunk = ",".join(f"{b}u8" for b in data[i : i + indent])
        lines.append(f"    {chunk},")
    lines.append("]")
    return "\n".join(lines)


def generate() -> tuple[str, dict[str, int], int, int]:
    meta_pool = StringPool("INTL_META_STRS")
    fmt_pool = StringPool("INTL_FMT_STRS")
    dn_pool = StringPool("INTL_DN_STRS")
    tables: dict[str, bytes] = {}
    tables.update(build_bcp47(meta_pool))
    tables.update(build_plurals())
    c_tables, ns_idx = build_currencies_and_nums(meta_pool)
    tables.update(c_tables)
    tables.update(build_region_meta())
    tables.update(build_uax29())
    tables.update(build_collation())
    tables.update(build_locales(meta_pool, fmt_pool, dn_pool, ns_idx))
    tables["INTL_META_STRS"] = bytes(meta_pool.buf)
    tables["INTL_FMT_STRS"] = bytes(fmt_pool.buf)
    tables["INTL_DN_STRS"] = bytes(dn_pool.buf)

    sizes = {k: len(v) for k, v in tables.items()}
    total_raw = sum(sizes.values())
    all_raw = b"".join(tables.values())
    total_gz = len(gzip.compress(all_raw, compresslevel=9, mtime=0))

    header = [
        "namespace jam_web",
        "",
        "// Generated by `scripts/gen_cldr.py`. DO NOT EDIT BY HAND.",
        f"// Source: Unicode CLDR {CLDR_VERSION} + Unicode UCD/UCA {UNICODE_VERSION}",
        f"// Manifest SHA-256: {MANIFEST_SHA256}",
        f"// Total immutable .rodata payload: {total_raw} bytes raw, {total_gz} bytes gzipped",
        "",
        f"pub const INTL_CLDR_VERSION: str = \"{CLDR_VERSION}\"",
        f"pub const INTL_UNICODE_VERSION: str = \"{UNICODE_VERSION}\"",
        f"pub const INTL_LOCALE_COUNT: u64 = {len(LOCALES)}",
        f"pub const INTL_FIELD_COUNT: u64 = 416",
        f"pub const INTL_DN_KEY_COUNT: u64 = {len(DN_LANGS) + len(DN_REGIONS) + len(DN_SCRIPTS) + len(DN_CURRENCIES) + len(DN_CALENDARS) + len(DN_DATE_FIELDS)}",
        f"pub const INTL_LANG_ALIAS_COUNT: u64 = {sizes['INTL_LANG_ALIASES'] // 4}",
        f"pub const INTL_SCRIPT_ALIAS_COUNT: u64 = {sizes['INTL_SCRIPT_ALIASES'] // 8}",
        f"pub const INTL_TERR_ALIAS_COUNT: u64 = {sizes['INTL_TERR_ALIASES'] // 5}",
        f"pub const INTL_VARIANT_ALIAS_COUNT: u64 = {sizes['INTL_VARIANT_ALIASES'] // 4}",
        f"pub const INTL_SCRIPT_COUNT: u64 = {sizes['INTL_SCRIPTS'] // 4}",
        f"pub const INTL_REGION_COUNT: u64 = {sizes['INTL_REGIONS'] // 3}",
        f"pub const INTL_LIKELY_SAME_COUNT: u64 = {sizes['INTL_LIKELY_SAME'] // 7}",
        f"pub const INTL_LIKELY_DIFF_COUNT: u64 = {sizes['INTL_LIKELY_DIFF'] // 10}",
        f"pub const INTL_PLURAL_CARD_COUNT: u64 = {sizes['INTL_PLURAL_CARD_MAP'] // 4}",
        f"pub const INTL_PLURAL_ORD_COUNT: u64 = {sizes['INTL_PLURAL_ORD_MAP'] // 4}",
        f"pub const INTL_PLURAL_PROG_COUNT: u64 = {sizes['INTL_PLURAL_OFFS'] // 2}",
        f"pub const INTL_PLURAL_RANGE_COUNT: u64 = {sizes['INTL_PLURAL_RANGE_MAP'] // 6}",
        f"pub const INTL_CURRENCY_DIGITS_COUNT: u64 = {sizes['INTL_CURRENCY_DIGITS'] // 5}",
        f"pub const INTL_CURRENCY_SYMS_COUNT: u64 = {sizes['INTL_CURRENCY_SYMS'] // 7}",
        f"pub const INTL_NUM_SYS_COUNT: u64 = {sizes['INTL_NUM_SYS'] // 6}",
        f"pub const INTL_REGION_META_COUNT: u64 = {sizes['INTL_REGION_META'] // 6}",
        f"pub const INTL_GBP_BLOCK_COUNT: u64 = {sizes['INTL_GBP_IDX'] // 6}",
        f"pub const INTL_WBP_BLOCK_COUNT: u64 = {sizes['INTL_WBP_IDX'] // 6}",
        f"pub const INTL_SBP_BLOCK_COUNT: u64 = {sizes['INTL_SBP_IDX'] // 6}",
        f"pub const INTL_EXTPICT_BLOCK_COUNT: u64 = {sizes['INTL_EXTPICT_IDX'] // 6}",
        f"pub const INTL_INCB_BLOCK_COUNT: u64 = {sizes['INTL_INCB_IDX'] // 6}",
        f"pub const INTL_COLL_1CE_COUNT: u64 = {sizes['INTL_COLL_1CE'] // 6}",
        f"pub const INTL_COLL_2CE_COUNT: u64 = {sizes['INTL_COLL_2CE'] // 7}",
        f"pub const INTL_COLL_MULTI_COUNT: u64 = {sizes['INTL_COLL_MULTI_IDX'] // 5}",
        "",
        "// Locale field ID base offsets (total = 416).",
        "pub const INTL_F_MONTH_FMT_WIDE: u64 = 0",
        "pub const INTL_F_MONTH_FMT_SHORT: u64 = 12",
        "pub const INTL_F_MONTH_FMT_NARROW: u64 = 24",
        "pub const INTL_F_MONTH_SA_WIDE: u64 = 36",
        "pub const INTL_F_MONTH_SA_SHORT: u64 = 48",
        "pub const INTL_F_MONTH_SA_NARROW: u64 = 60",
        "pub const INTL_F_WDAY_FMT_WIDE: u64 = 72",
        "pub const INTL_F_WDAY_FMT_SHORT: u64 = 79",
        "pub const INTL_F_WDAY_FMT_NARROW: u64 = 86",
        "pub const INTL_F_WDAY_SA_WIDE: u64 = 93",
        "pub const INTL_F_WDAY_SA_SHORT: u64 = 100",
        "pub const INTL_F_WDAY_SA_NARROW: u64 = 107",
        "pub const INTL_F_ERA_ABBR: u64 = 114",
        "pub const INTL_F_ERA_WIDE: u64 = 116",
        "pub const INTL_F_ERA_NARROW: u64 = 118",
        "pub const INTL_F_DP_ABBR: u64 = 120",
        "pub const INTL_F_DP_WIDE: u64 = 122",
        "pub const INTL_F_DP_NARROW: u64 = 124",
        "pub const INTL_F_DP_EXT: u64 = 126",
        "pub const INTL_F_DATE_FMT: u64 = 132",
        "pub const INTL_F_TIME_FMT: u64 = 136",
        "pub const INTL_F_DATETIME_FMT: u64 = 140",
        "pub const INTL_F_SKELETONS: u64 = 144",
        "pub const INTL_F_NUM_SYMS: u64 = 171",
        "pub const INTL_F_NUM_PATS: u64 = 180",
        "pub const INTL_F_COMPACT_SHORT: u64 = 184",
        "pub const INTL_F_COMPACT_LONG: u64 = 204",
        "pub const INTL_F_LIST_PATS: u64 = 224",
        "pub const INTL_F_REL_TIME: u64 = 260",
        "pub const INTL_F_REL_WORDS: u64 = 356",
        "pub const INTL_F_DUR_UNITS: u64 = 368",
        "",
    ]

    blocks = ["\n".join(header)]
    for name, data in tables.items():
        blocks.append(_fmt_bytes(name, data))
        blocks.append("")

    return "\n".join(blocks), sizes, total_raw, total_gz


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="verify cached inputs and zero drift vs committed file")
    parser.add_argument("--no-fetch", action="store_true", help="fail instead of downloading missing cache files")
    args = parser.parse_args()

    ensure_cache(no_fetch=args.no_fetch)
    src, sizes, total_raw, total_gz = generate()

    print(f"CLDR {CLDR_VERSION} + Unicode {UNICODE_VERSION}: {total_raw} B raw ({total_raw/1024:.1f} KiB), {total_gz} B gzipped ({total_gz/1024:.1f} KiB)")
    for k, v in sizes.items():
        print(f"  {k:28s}: {v:6d} B")

    if total_raw > MAX_RAW_BYTES:
        print(f"ERROR: raw size {total_raw} exceeds budget {MAX_RAW_BYTES}", file=sys.stderr)
        return 1
    if total_gz > MAX_GZIP_BYTES:
        print(f"ERROR: gzipped size {total_gz} exceeds budget {MAX_GZIP_BYTES}", file=sys.stderr)
        return 1

    if args.check:
        if not OUT_PATH.is_file():
            print(f"ERROR: missing {OUT_PATH}", file=sys.stderr)
            return 1
        existing = OUT_PATH.read_text(encoding="utf-8")
        if existing != src:
            print(f"ERROR: {OUT_PATH} is out of date; run `python3 scripts/gen_cldr.py`", file=sys.stderr)
            return 1
        print("gen_cldr: OK (zero drift)")
        return 0

    OUT_PATH.write_text(src, encoding="utf-8")
    print(f"gen_cldr: wrote {OUT_PATH}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
