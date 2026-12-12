# SPDX-License-Identifier: Apache-2.0
"""Unit tests of the parsing in judge_consumer.py (CTX-ARCH-TESTS A2).

    python3 -I test_judge_consumer.py --ninja <ninja>

Each case is a command line or a Ninja query reply that the judge must read
as written here; the expected parts are stated by hand, not taken from the
judge. The refusals follow the lead's ruling of 2026-12-13: a build command
holding a character outside [A-Za-z0-9 &+,-./:=_] and a Ninja graph node
whose name begins with "|" are refused, not interpreted; the cases include
those the review raised (command substitution with quotes, a trailing
backslash, a multi-line quoted command printed by Ninja, a phony input named
"| extra.o"), the last two produced by the given Ninja itself. Exit status 0
when every case passes; a skipped case is a failure.
"""

import os
import shutil
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import judge_consumer as judge  # noqa: E402

NINJA = None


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


class Refusals(unittest.TestCase):
    def refused(self, command):
        with self.assertRaises(judge.Violation) as caught:
            judge.command_paths([command], "/build")
        self.assertIn(repr(command), str(caught.exception))

    def test_command_substitution_with_quotes(self):
        self.refused(': "$(printf "%s" "a # b")" && test -d /repo/kernels')

    def test_trailing_backslash(self):
        self.refused(": /repo/kernels\\")

    def test_other_characters(self):
        for command in ("g++-15 '-I/repo/kernels'", "g++-15 -I/repo/ker\rnels",
                        "g++-15\t-I/repo/kernels", "g++-15 @/repo/k.rsp",
                        "g++-15 a.o > /repo/kernels/log", "g++-15 a.o # x",
                        "g++-15 -I$HOME/kernels", "(g++-15 a.o)"):
            self.refused(command)

    def test_plain_commands_are_read(self):
        found = judge.command_paths(
            [": && /usr/bin/g++-15 -O2 -Wl,-L/repo/kernels a.o -o x && :",
             "/usr/bin/g++-15 -I/repo/solvers -c a.cc"], "/build")
        self.assertIn("/repo/kernels", found)
        self.assertIn("/repo/solvers", found)

    def test_marker_like_names(self):
        for name in ("| extra.o", "|| extra.o", "|extra.o"):
            with self.assertRaises(judge.Violation) as caught:
                judge.refuse_marker_names(["first.o", name, "last.o"])
            self.assertIn(repr(name), str(caught.exception))
        self.assertEqual(judge.refuse_marker_names(["a.o", "b|c.o"]),
                         ["a.o", "b|c.o"])


class WithNinja(unittest.TestCase):
    """Cases whose input Ninja itself prints, from a small build.ninja."""

    def setUp(self):
        self.assertTrue(NINJA, "no Ninja program given (--ninja)")
        self.directory = tempfile.mkdtemp()

    def tearDown(self):
        shutil.rmtree(self.directory)

    def write(self, text):
        with open(os.path.join(self.directory, "build.ninja"), "w",
                  encoding="utf-8") as handle:
            handle.write(text)

    def refused_command(self, rule, expected):
        self.write(f"rule nl\n  command = {rule}\n"
                   "build out: nl /bin/true /bin/true\n")
        commands = judge.edge_commands(self.directory, NINJA, "out")
        self.assertEqual(commands, [expected])
        with self.assertRaises(judge.Violation) as caught:
            judge.command_paths(commands, "/build")
        self.assertIn(repr(expected), str(caught.exception))

    def test_multi_line_quoted_command_is_refused_whole(self):
        self.refused_command(': "$in_newline"', ': "/bin/true\n/bin/true"')

    def test_multi_line_plain_command_is_refused_whole(self):
        self.refused_command(": $in_newline", ": /bin/true\n/bin/true")

    def test_plain_chain_is_read_edge_by_edge(self):
        self.write("rule cc\n  command = : -c $in -o $out\n"
                   "rule ld\n  command = : $in -o $out\n"
                   "build a.o: cc a.c\nbuild x: ld a.o\n"
                   "build alias: phony x\n")
        commands = judge.edge_commands(self.directory, NINJA, "alias")
        self.assertEqual(sorted(commands),
                         [": -c a.c -o a.o", ": a.o -o x"])
        self.assertEqual(judge.refuse_marker_names(
            judge.graph_names(self.directory, NINJA)),
            judge.graph_names(self.directory, NINJA))

    MARKER_GRAPHS = {
        "a phony explicit input": "build ${p}: phony\n"
                                  "build lib.a: cc first.o ${p}\n",
        "a validation only": "build lib.a: cc first.o |@ ${p}\n",
        "an input of an unrelated target": "build lib.a: cc first.o\n"
                                           "build other.o: cc ${p}\n",
    }

    def test_node_named_like_a_marker_is_refused(self):
        for case, edges in self.MARKER_GRAPHS.items():
            with self.subTest(case):
                self.write("p = |$ extra.o\n"
                           "rule cc\n  command = : $in > $out\n"
                           "build first.o: cc\n" + edges)
                names = judge.graph_names(self.directory, NINJA)
                self.assertIn("| extra.o", names)
                with self.assertRaises(judge.Violation) as caught:
                    judge.refuse_marker_names(names)
                self.assertIn(repr("| extra.o"), str(caught.exception))

    def test_query_reply_alone_would_cut_the_objects_short(self):
        self.write("p = |$ extra.o\n"
                   "rule cc\n  command = : $in > $out\n"
                   "build first.o: cc\nbuild last.o: cc\n"
                   "build ${p}: phony\n"
                   "build lib.a: cc first.o ${p} last.o\n")
        reply = judge.ninja(["query", "lib.a"], self.directory, NINJA)
        self.assertEqual(judge.archive_objects(reply, "/build"),
                         ["/build/first.o"])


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
    if len(sys.argv) >= 3 and sys.argv[1] == "--ninja":
        NINJA = sys.argv[2]
        del sys.argv[1:3]
    RESULT = unittest.main(exit=False, verbosity=2).result
    if RESULT.skipped or not RESULT.wasSuccessful():
        sys.exit(1)
    print(f"OK: {RESULT.testsRun} judge parsing cases")
