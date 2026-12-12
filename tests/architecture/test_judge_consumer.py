# SPDX-License-Identifier: Apache-2.0
"""Unit tests of the parsing in judge_consumer.py (CTX-ARCH-TESTS A2).

    python3 -I test_judge_consumer.py

Each case is a command line or a Ninja query reply that the judge must read
as written here; the expected parts are stated by hand, not taken from the
judge. Exit status 0 when every case passes.
"""

import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import judge_consumer as judge  # noqa: E402


def parts(command, build_root="/build"):
    """Every absolute path the judge takes from one command line."""
    return {judge.absolute(build_root, part)
            for argument in judge.command_arguments(command)
            for part in judge.decoded(argument)}


class CommandArguments(unittest.TestCase):
    def test_shell_operator_is_split_off(self):
        found = parts("g++-15 -c a.cc && test -d /repo/kernels&& :")
        self.assertIn("/repo/kernels", found)

    def test_redirection_is_split_off(self):
        self.assertIn("/repo/kernels/log",
                      parts("g++-15 -c a.cc >/repo/kernels/log"))

    def test_quoted_punctuation_stays_in_its_argument(self):
        arguments = list(judge.command_arguments(
            "g++-15 '-I/repo/a&&b' \"-I/repo/c;d\" -c a.cc"))
        self.assertIn("-I/repo/a&&b", arguments)
        self.assertIn("-I/repo/c;d", arguments)
        self.assertNotIn("/repo/a", parts("g++-15 '-I/repo/a&&b'"))

    def test_words_as_the_shell_splits_them(self):
        self.assertEqual(
            judge.command_arguments(": tag#1 && test -d /repo/kernels"),
            [":", "tag#1", "&&", "test", "-d", "/repo/kernels"])
        self.assertEqual(judge.command_arguments("cmd 2>&1;x|y"),
                         ["cmd", "2", ">&", "1", ";", "x", "|", "y"])

    def test_comment_only_at_the_start_of_a_word(self):
        self.assertEqual(
            judge.command_arguments("g++-15 a.o # -I/repo/kernels"),
            ["g++-15", "a.o"])
        self.assertIn("/repo/kernels", parts("g++-15 a#b -I/repo/kernels"))

    def test_carriage_return_is_part_of_a_word(self):
        self.assertEqual(judge.command_arguments("g++-15 -I/repo/ker\rnels"),
                         ["g++-15", "-I/repo/ker\rnels"])

    def test_backslashes(self):
        self.assertEqual(
            judge.command_arguments(
                'g++-15 "/else/lib\\$x.a" "a\\b" /repo/ker\\nels \'c\\d\''),
            ["g++-15", "/else/lib$x.a", "a\\b", "/repo/kernels", "c\\d"])

    def test_unterminated_quote_is_refused(self):
        for command in ("g++-15 '-I/repo/kernels", 'g++-15 "-I/repo/kernels'):
            with self.assertRaises(judge.Violation):
                judge.command_arguments(command)

    def test_quoted_space(self):
        self.assertIn("/repo/kernels dir",
                      parts("g++-15 '-I/repo/kernels dir' -c a.cc"))


class Decoded(unittest.TestCase):
    def test_response_file(self):
        self.assertIn("/repo/kernels/compile.rsp",
                      parts("g++-15 @/repo/kernels/compile.rsp"))

    def test_forwarded_linker_script(self):
        self.assertIn("/repo/engine/layout.ld",
                      parts("g++-15 -Wl,-T/repo/engine/layout.ld a.o"))

    def test_forwarded_include_and_library_directories(self):
        found = parts("g++-15 -Wp,-I/repo/kernels -Wl,-L/repo/solvers a.o")
        self.assertIn("/repo/kernels", found)
        self.assertIn("/repo/solvers", found)

    def test_equals_and_separate_prefix(self):
        found = parts("g++-15 --sysroot=/repo/engine -isystem/repo/kernels")
        self.assertIn("/repo/engine", found)
        self.assertIn("/repo/kernels", found)


class Absolute(unittest.TestCase):
    def test_double_slash_root_is_the_root(self):
        self.assertEqual(judge.absolute("/build", "//repo/kernels"),
                         "/repo/kernels")
        self.assertIn("/repo/kernels", parts("g++-15 -I//repo/kernels"))
        self.assertTrue(judge.below(
            judge.absolute("/build", "//repo/kernels/x.h"), "/repo/kernels"))

    def test_root_spellings_agree(self):
        self.assertEqual(judge.absolute("/", "//home/x/imce"),
                         "/home/x/imce")
        self.assertEqual(judge.absolute("/", "/home/x/imce"), "/home/x/imce")

    def test_relative_to_the_build_root(self):
        self.assertEqual(judge.absolute("/build", "../repo/kernels"),
                         "/repo/kernels")


class ArchiveObjects(unittest.TestCase):
    REPLY = ("libimce_foundation.a:\n"
             "  input: CXX_STATIC_LIBRARY_LINKER__imce_foundation_Debug\n"
             "    first.o\n"
             "    |extra.o\n"
             "    last\u2028name.o\n"
             "    | implicit.o\n"
             "    || order.o\n"
             "  outputs:\n"
             "    other.o\n")

    def test_explicit_inputs_only(self):
        self.assertEqual(judge.archive_objects(self.REPLY, "/build"),
                         ["/build/first.o", "/build/|extra.o",
                          "/build/last\u2028name.o"])


class Unambiguous(unittest.TestCase):
    def test_marker_like_input_name_is_refused(self):
        for name in ("| extra.o", "|| extra.o"):
            with self.assertRaises(judge.Violation):
                judge.unambiguous(["first.o", name, "last.o"])

    def test_plain_names_pass(self):
        names = ["first.o", "|extra.o", "last.o"]
        self.assertEqual(judge.unambiguous(names), names)


class OrderOnly(unittest.TestCase):
    def test_order_only_marker_after_an_explicit_input(self):
        reply = ("libimce_foundation.a:\n"
                 "  input: CXX_STATIC_LIBRARY_LINKER__imce_foundation_Debug\n"
                 "    first.o\n"
                 "    || order.o\n"
                 "  outputs:\n")
        self.assertEqual(judge.archive_objects(reply, "/build"),
                         ["/build/first.o"])


class QueryNode(unittest.TestCase):
    def test_archive_inside_the_build_root(self):
        self.assertEqual(judge.query_node("/build/lib/libx.a", "/build"),
                         "lib/libx.a")

    def test_archive_outside_the_build_root(self):
        self.assertEqual(judge.query_node("/elsewhere/libx.a", "/build"),
                         "/elsewhere/libx.a")


if __name__ == "__main__":
    RESULT = unittest.main(exit=False, verbosity=2).result
    if RESULT.skipped or not RESULT.wasSuccessful():
        sys.exit(1)
    print(f"OK: {RESULT.testsRun} judge parsing cases")
