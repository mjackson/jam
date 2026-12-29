"""Unit tests for scripts/check_c.py."""

from __future__ import annotations

from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_c  # noqa: E402


class TestCheckC(unittest.TestCase):
    def test_check_no_symlinks(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            c_dir = root / "packages" / "runtime" / "c"
            c_dir.mkdir(parents=True)
            real = c_dir / "real.c"
            real.write_text("int ok(void) { return 0; }\n", encoding="utf-8")
            self.assertEqual(check_c.check_no_symlinks(c_dir), [])

            link = c_dir / "link.c"
            link.symlink_to(real)
            self.assertEqual(check_c.check_no_symlinks(c_dir), [str(link)])

            link.unlink()
            sub = c_dir / "sub"
            sub.symlink_to(root)
            self.assertEqual(check_c.check_no_symlinks(c_dir), [str(sub)])

    def test_find_repo_c_files(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for rel in (
                "packages/runtime/c/os_shim.c",
                "packages/runtime/c/os_shim.h",
                "bench/qjs_bench.c",
                "packages/runtime/vendor/quickjs-ng/quickjs.c",
                ".cache/generated.c",
                "packages/compiler/stray.cpp",
                "tools/asm/extra.S",
                "packages/runtime/c/evil.h",
            ):
                p = root / rel
                p.parent.mkdir(parents=True, exist_ok=True)
                p.write_text("", encoding="utf-8")

            allowed, unapproved = check_c.find_repo_c_files(root)
            self.assertEqual(
                allowed,
                ["packages/runtime/c/os_shim.c", "packages/runtime/c/os_shim.h"],
            )
            self.assertEqual(
                unapproved,
                [
                    "packages/compiler/stray.cpp",
                    "packages/runtime/c/evil.h",
                    "tools/asm/extra.S",
                ],
            )

    def test_check_package_blood_c_sources(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            pkg = Path(tmp) / "package.blood"
            pkg.write_text(
                """Package {
    c_sources: [
        "c/os_shim.c",
        "vendor/quickjs-ng/quickjs.c",
        "c/unapproved.c",
        "vendor/quickjs-ng/../evil.c",
        "vendor/quickjs-ng/nested/deep.c",
    ],
    other: ["ignored.c"],
}
""",
                encoding="utf-8",
            )
            self.assertEqual(
                check_c.check_package_blood_c_sources(pkg),
                [
                    "c/unapproved.c",
                    "vendor/quickjs-ng/../evil.c",
                    "vendor/quickjs-ng/nested/deep.c",
                ],
            )

            # Single-line, opening-line, `]` inside `//` comment, and whitespace before colon.
            edge_pkg = Path(tmp) / "edge.blood"
            edge_pkg.write_text(
                """Package {
    c_sources: ["vendor/evil/backdoor.c"]
}
""",
                encoding="utf-8",
            )
            self.assertEqual(
                check_c.check_package_blood_c_sources(edge_pkg),
                ["vendor/evil/backdoor.c"],
            )

            edge_pkg.write_text(
                """Package {
    c_sources : ["vendor/evil/open.c",
        // [comment with bracket]
        "c/os_shim.c",
        /* [block bracket] */
        "c/after_comment.c",
    ],
}
""",
                encoding="utf-8",
            )
            self.assertEqual(
                check_c.check_package_blood_c_sources(edge_pkg),
                ["vendor/evil/open.c", "c/after_comment.c"],
            )

    def test_scan_forbidden_patterns(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            rel = "packages/runtime/c/sample.c"
            p = root / rel
            p.parent.mkdir(parents=True)
            p.write_text(
                "\n".join(
                    [
                        "int ok = my_strcpy(a, b);",
                        "strcpy(a, b);",
                        "snprintf(a, 10, \"%s\", b);",
                        "#pragma clang diagnostic ignored \"-Wshadow\"",
                        "#ifndef __clang_analyzer__",
                        "#pragma GCC diagnostic ignored \"-Wall\"",
                    ]
                )
                + "\n",
                encoding="utf-8",
            )
            api_hits, pragma_hits = check_c.scan_forbidden_patterns(root, [rel])
            self.assertEqual(api_hits, [f"{rel}:2:strcpy(a, b);"])
            self.assertEqual(
                pragma_hits,
                [
                    f'{rel}:4:#pragma clang diagnostic ignored "-Wshadow"',
                    f"{rel}:5:#ifndef __clang_analyzer__",
                    f'{rel}:6:#pragma GCC diagnostic ignored "-Wall"',
                ],
            )

    def test_check_nm_output(self) -> None:
        nm_out = "\n".join(
            [
                "U _printf",
                "U _strcpy",
                "U strcpy",
                "U _sprintf$UNIX2003",
                "U my_strcpy",
                "U _snprintf",
                "                 U system",
                "U gets.constprop.0",
            ]
        )
        self.assertEqual(
            check_c.check_nm_output(nm_out),
            [
                "U _strcpy",
                "U strcpy",
                "U _sprintf$UNIX2003",
                "                 U system",
                "U gets.constprop.0",
            ],
        )

    def test_host_c_files(self) -> None:
        files = [
            "packages/runtime/c/os_shim.c",
            "packages/runtime/c/os_shim.h",
            "packages/runtime/c/sandbox_linux.c",
            "packages/runtime/c/sandbox_macos.c",
        ]
        self.assertEqual(
            check_c.host_c_files(files, "Darwin"),
            [
                "packages/runtime/c/os_shim.c",
                "packages/runtime/c/sandbox_macos.c",
            ],
        )
        self.assertEqual(
            check_c.host_c_files(files, "Linux"),
            [
                "packages/runtime/c/os_shim.c",
                "packages/runtime/c/sandbox_linux.c",
            ],
        )


if __name__ == "__main__":
    unittest.main()
