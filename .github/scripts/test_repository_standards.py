#!/usr/bin/env python3
"""Regression tests for repository-maintenance source policy helpers."""

from __future__ import annotations

import importlib.util
import tempfile
import unittest
from pathlib import Path

SCRIPT = Path(__file__).with_name("check_repository_standards.py")
SPEC = importlib.util.spec_from_file_location("check_repository_standards", SCRIPT)
assert SPEC is not None and SPEC.loader is not None
CHECKER = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(CHECKER)


class MetadataPolicyTests(unittest.TestCase):
    """Keep canonical label checks aligned with the shared policy module."""

    def test_missing_shared_type_label_is_reported(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / "docs").mkdir()
            (root / "docs" / "contributing.md").write_text(
                "exactly one `type:*`, one `area:*`, and one `priority:*`\n"
                "`compat:breaking` <area>/<issue-number>-<short-summary> A GitHub milestone means\n",
                encoding="utf-8",
            )
            scripts = root / ".github" / "scripts"
            scripts.mkdir(parents=True)
            (scripts / "pr-standards.js").write_text("compat:breaking", encoding="utf-8")
            (scripts / "label-policy.js").write_text("type:bug type:feature type:task type:decision", encoding="utf-8")
            previous_root = CHECKER.ROOT
            CHECKER.ROOT = root

            try:
                failures: list[str] = []
                CHECKER.check_github_metadata_policy(failures)
                self.assertEqual(failures, [".github/scripts/label-policy.js: canonical metadata value is missing: type:release"])
            finally:
                CHECKER.ROOT = previous_root


class UnicodeAuthorityTests(unittest.TestCase):
    """Keep the direct-converter policy covered without polluting maintained source."""

    def check_fixture(self, relative: str, contents: str) -> list[str]:
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            fixture = root / relative
            fixture.parent.mkdir(parents=True, exist_ok=True)
            fixture.write_text(contents, encoding="utf-8")
            previous_root = CHECKER.ROOT
            CHECKER.ROOT = root

            try:
                failures: list[str] = []
                CHECKER.check_unicode_conversion_authority(failures, [fixture])
                return failures

            finally:
                CHECKER.ROOT = previous_root

    def test_direct_multibyte_converter_is_rejected(self) -> None:
        failures = self.check_fixture("fixture.cpp", "auto value = MultiByteToWideChar();\n")
        self.assertEqual(len(failures), 1)
        self.assertIn("fixture.cpp:1:", failures[0])

    def test_direct_wide_converter_is_rejected(self) -> None:
        failures = self.check_fixture("fixture.cpp", "auto value = WideCharToMultiByte();\n")
        self.assertEqual(len(failures), 1)

    def test_ipp_is_checked_for_direct_converters(self) -> None:
        failures = self.check_fixture("fixture.ipp", "auto value = MultiByteToWideChar();\n")
        self.assertEqual(len(failures), 1)

    def test_codecvt_family_is_rejected_case_sensitively(self) -> None:
        failures = self.check_fixture("fixture.hpp", "std::wstring_convert converter;\nstd::codecvt facet;\n")
        self.assertEqual(len(failures), 2)

    def test_c_runtime_conversion_family_is_rejected(self) -> None:
        contents = "\n".join(
            f"auto value{index} = {name}();" for index, name in enumerate(("mbstowcs", "wcstombs", "mbrtoc16", "c16rtomb", "mbrtoc32", "c32rtomb"))
        )
        self.assertEqual(len(self.check_fixture("fixture.cpp", contents)), 6)

    def test_policy_is_case_sensitive(self) -> None:
        self.assertEqual(self.check_fixture("fixture.cpp", "std::CODECVT facet;\nmultibytetowidechar();\n"), [])

    def test_digit_separators_do_not_hide_later_converter(self) -> None:
        failures = self.check_fixture("fixture.cpp", "auto value = 1'000;\nMultiByteToWideChar(...);\n")
        self.assertEqual(len(failures), 1)
        self.assertIn("fixture.cpp:2:", failures[0])

    def test_hex_digit_separators_do_not_hide_later_converter(self) -> None:
        failures = self.check_fixture("fixture.cpp", "auto value = 0xAB'CD;\nMultiByteToWideChar(...);\n")
        self.assertEqual(len(failures), 1)
        self.assertIn("fixture.cpp:2:", failures[0])

    def test_codecvt_spacing_with_comments_is_rejected(self) -> None:
        failures = self.check_fixture("fixture.cpp", "std /* comment */ :: codecvt_utf8<char32_t> facet;\n")
        self.assertEqual(len(failures), 1)

    def test_character_literals_do_not_corrupt_scanning(self) -> None:
        for literal in ("'x'", "L'x'", "u'x'", "U'x'", "u8'x'", "'\\''"):
            with self.subTest(literal=literal):
                failures = self.check_fixture("fixture.cpp", f"auto value = {literal};\nMultiByteToWideChar(...);\n")
                self.assertEqual(len(failures), 1)
                self.assertIn("fixture.cpp:2:", failures[0])

    def test_u8_digit_character_literal_does_not_corrupt_scanning(self) -> None:
        failures = self.check_fixture("fixture.cpp", "const char8_t value = u8'0';\nMultiByteToWideChar(...);\n")
        self.assertEqual(len(failures), 1)
        self.assertIn("fixture.cpp:2:", failures[0])

    def test_multiline_codecvt_is_rejected_at_its_first_line(self) -> None:
        failures = self.check_fixture("fixture.cpp", "std\n::\ncodecvt_utf8<char32_t> facet;\n")
        self.assertEqual(len(failures), 1)
        self.assertIn("fixture.cpp:1:", failures[0])

    def test_comments_and_literals_are_ignored(self) -> None:
        contents = (
            "// MultiByteToWideChar() and std::codecvt are policy examples.\n"
            "/* WideCharToMultiByte() */\n"
            'const char *text = "don\'t mention MultiByteToWideChar here";\n'
            'const char *raw = R"(raw std::codecvt and wcstombs)";\n'
            "const char marker = '\\'';\n"
        )
        self.assertEqual(self.check_fixture("fixture.cpp", contents), [])

    def test_excluded_trees_are_not_maintained(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / "fixture.cpp").write_text("auto value = MultiByteToWideChar();\n", encoding="utf-8")

            for excluded in (".git", "build", "external", "generated", "vendor"):
                path = root / excluded / "fixture.cpp"
                path.parent.mkdir(parents=True)
                path.write_text("auto value = MultiByteToWideChar();\n", encoding="utf-8")
            previous_root = CHECKER.ROOT
            CHECKER.ROOT = root

            try:
                self.assertEqual([path.relative_to(root).as_posix() for path in CHECKER.maintained_files()], ["fixture.cpp"])

            finally:
                CHECKER.ROOT = previous_root

    def test_unicode_implementation_is_also_checked(self) -> None:
        failures = self.check_fixture("foundation/unicode/fixture.cpp", "auto value = MultiByteToWideChar();\n")
        self.assertEqual(len(failures), 1)

    def test_non_cpp_documentation_is_allowed(self) -> None:
        self.assertEqual(self.check_fixture("notes.md", "MultiByteToWideChar is intentionally mentioned here.\n"), [])

    def test_compliant_unicode_usage_passes(self) -> None:
        self.assertEqual(self.check_fixture("fixture.cpp", "return GameWIP::Unicode::Utf8::measureToUtf16(text);\n"), [])


# ------------------------------------------------------------
# Validation module discovery
# ------------------------------------------------------------


class ValidationModuleDiscoveryTests(unittest.TestCase):
    def test_discovers_registered_modules_and_ignores_support_folders(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            fixtures = {
                "alpha": "gamewip_add_test_module(\n    NAME alpha\n    SOURCES alpha.cpp\n)\n",
                "internal": "add_library(SharedTestSupport OBJECT support.cpp)\n",
                "platform": "# gamewip_add_test_module(NAME ignored SOURCES ignored.cpp)\ngamewip_add_platform_backend(TARGET Tests ROOT .)\n",
                "zeta": "gamewip_add_test_module(NAME zeta SOURCES zeta.cpp)\n",
            }

            for name, contents in fixtures.items():
                module = root / "game/validation/tests" / name
                module.mkdir(parents=True)
                (module / "CMakeLists.txt").write_text(contents, encoding="utf-8")

            previous_root = CHECKER.ROOT
            CHECKER.ROOT = root

            try:
                failures: list[str] = []
                module_names = CHECKER.validation_test_module_names(failures)
                self.assertEqual(failures, [])
                self.assertEqual(module_names, ["alpha", "zeta"])

            finally:
                CHECKER.ROOT = previous_root


# ------------------------------------------------------------
# Validation tool references
# ------------------------------------------------------------


class ValidationToolReferenceTests(unittest.TestCase):
    def test_discovers_only_explicit_tool_ensure_commands(self) -> None:
        workflow = """
        run: ./scripts/GameWIP.ps1 tool ensure llvm-mingw -Yes -NonInteractive
        run: ./scripts/GameWIP.ps1 build dev -Yes -NonInteractive
        """
        self.assertEqual(CHECKER.validation_tool_ids(workflow), {"llvm-mingw"})

    def test_tool_reference_is_case_insensitive(self) -> None:
        self.assertEqual(CHECKER.validation_tool_ids("tool ENSURE Zig"), {"zig"})


if __name__ == "__main__":
    unittest.main()
