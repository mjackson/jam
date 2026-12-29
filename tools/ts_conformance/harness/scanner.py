#!/usr/bin/env python3
"""Compare jam_ts's scanner against upstream TypeScript 7.1.2's scanner in isolation."""

from __future__ import annotations

from pathlib import Path
import sys
import tempfile
import unittest

for _p in (
    str(Path(__file__).resolve().parents[3] / "scripts"),
    str(Path(__file__).resolve().parent),
):
    if _p not in sys.path:
        sys.path.insert(0, _p)
from driver import build_driver  # noqa: E402
from jam_lib.common import run_checked  # noqa: E402
from upstream import build_reference, inputs, numeric_cases, scanner_cases  # noqa: E402


def _run_text(cmd: list[str], *, timeout: int = 10) -> str:
    return run_checked(cmd, timeout=timeout).decode("utf-8", errors="replace")


class TestScannerConformance(unittest.TestCase):
    reference: str
    driver: str

    @classmethod
    def setUpClass(cls) -> None:
        cls.reference = build_reference("scanner")
        cls.driver = build_driver()

    def _compare(self, sources: list[str]) -> None:
        with tempfile.TemporaryDirectory(prefix="jam-ts-scan-") as tmp_str:
            file_path = Path(tmp_str) / "input.ts"
            for source in sources:
                file_path.write_text(source, encoding="utf-8", newline="")
                expected = _run_text([self.reference, str(file_path)], timeout=10)
                actual = _run_text([self.driver, "--scan", str(file_path)], timeout=10)
                self.assertEqual(actual, expected)

    def test_upstream_scanner_and_numeric_fixtures(self) -> None:
        for path in (*scanner_cases(), *numeric_cases()):
            with self.subTest(fixture=path):
                self._compare([unit["source"] for unit in inputs(path)])

    def test_all_upstream_keywords_and_near_misses(self) -> None:
        words = _run_text([self.reference, "--keywords"], timeout=10).strip().split("\n")
        self.assertIn("source", words)
        tokens = " ".join(
            variant
            for word in words
            for variant in (word, f"{word}s", word[:-1], word.upper(), f"_{word}")
        )
        self._compare([tokens])

    def test_surrogates_invalid_escapes_conflict_markers_and_line_breaks(self) -> None:
        self._compare(
            [
                r'"🦀\ud7ff\ud800\ud801\uD83E\uDD80" "\u{110000}" "\xG" "\u{}" "\08"',
                "a\u2028<<<<<<< ours\r\nb\n=======\nc\n>>>>>>> theirs\u2029d",
                'a\u0301\u00a0π #name \\u{10400} 🦀 "foo\\',
            ]
        )

    def test_punctuation_lookahead_and_numeric_boundaries(self) -> None:
        punctuation = list("(){}[],;:>@~.+-=*!%&|^?/<")
        pairs = [" ".join(first + second for second in punctuation) for first in punctuation]
        self._compare(
            [
                *pairs,
                "a?.b a?.5 ??= ?= !== === **= &&= ||= <<= >>>= ... .. .0",
                "0 1 09 010 1. 1..x 2.5 3e+4 4e- 0x 0b1010 1_000 1__0 123n 123abc 123π 1\\u005F0",
            ]
        )

    def test_ascii_runs_entering_unicode_escapes_and_comments(self) -> None:
        self._compare(
            [
                r"x_0 $i xπ π2 val\u0075e \u0061sync a\u{62}c a\u00G #field #π",
                "a\v\fb\t123\u00a0var\ufeffid//中\u2028x/*π\u2029*/y",
                '#!/usr/bin/env node\r\nlet x = "café"; // π\n\'unterminated',
            ]
        )


if __name__ == "__main__":
    unittest.main()
