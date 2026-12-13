# SPDX-License-Identifier: Apache-2.0
"""Unit tests of the parsing in judge_consumer.py (CTX-ARCH-TESTS A2).

    python3 -I test_judge_consumer.py --ninja <ninja>

Each case is a command line or a Ninja query reply that the judge must read
as written here; the expected parts are stated by hand, not taken from the
judge. The refusals follow the lead's ruling of 2026-12-13 (option (a)): a
build command holding a character outside [A-Za-z0-9 &+,-./:=_], a Ninja
graph node whose name is not plain, a validation and a dyndep binding are
refused, not interpreted; the cases include those the reviews raised
(command substitution with quotes, a trailing backslash, multi-line
commands, a node named "| extra.o" as an explicit input, a validation and an
input of an unrelated target, a validation with its own command, an input
added by a dyndep file, outputs named "-E" and "-h", a caret-suffixed output,
a name only in the deps log, and an empty command as a passing control),
the Ninja ones produced by the given Ninja itself. Exit status 0 when every
case passes; a skipped case is a failure.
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

    @staticmethod
    def deps_log_bytes(paths, records, checksum_error=False):
        """A version 4 Ninja deps log, written here by its format."""
        import struct
        data = b"# ninjadeps\n" + struct.pack("<i", 4)
        for index, name in enumerate(paths):
            raw = name.encode("utf-8")
            raw += b"\0" * (-len(raw) % 4)
            check = (~index) & 0xFFFFFFFF
            if checksum_error:
                check ^= 1
            data += struct.pack("<I", len(raw) + 4) + raw + struct.pack(
                "<I", check)
        for out, deps in records:
            body = struct.pack("<iQ", out, 7) + struct.pack(
                f"<{len(deps)}i", *deps)
            data += struct.pack("<I", len(body) | 0x80000000) + body
        return data

    def nul_padded(self):
        """A path record for b.h with four NUL bytes beyond the one byte of
        legal padding."""
        import struct
        raw = b"b.h\0" + b"\0" * 4
        return (b"# ninjadeps\n" + struct.pack("<i", 4) +
                struct.pack("<I", len(raw) + 4) + raw +
                struct.pack("<I", (~0) & 0xFFFFFFFF))

    def read_log(self, data):
        directory = tempfile.mkdtemp()
        try:
            path = os.path.join(directory, ".ninja_deps")
            with open(path, "wb") as handle:
                handle.write(data)
            return judge.deps_log(path)[0]
        finally:
            shutil.rmtree(directory)

    def test_deps_log_is_read_by_its_binary_format(self):
        self.assertEqual(
            self.read_log(self.deps_log_bytes(
                ["a.o", "a.h", "bb.h", "x"],
                [(0, [1]), (3, []), (0, [1, 2])])),
            {"a.o": ["a.h", "bb.h"], "x": []})

    def test_deps_log_names_keep_their_bytes(self):
        for name in ("a.h\n", "a.h\n\nfoo.o: #deps 0, deps mtime 1 (VALID)",
                     "a.h\n    b.h", "| x.h"):
            with self.subTest(name):
                with self.assertRaises(judge.Violation) as caught:
                    self.read_log(self.deps_log_bytes(["a.o", name],
                                                      [(0, [1])]))
                self.assertIn(repr(name), str(caught.exception))

    def test_deps_log_damage_is_refused(self):
        for data in (self.deps_log_bytes(["a.o"], [], checksum_error=True),
                     self.deps_log_bytes(["a.o"], [(0, [5])]),
                     self.deps_log_bytes(["a.o"], [(0, [])])[:-3],
                     b"# ninjadeps\n" + bytes([3, 0, 0, 0]),
                     b"# ninjadeps\n" + bytes([4, 0, 0, 0]) +
                     bytes([0, 0, 0, 0]),
                     self.nul_padded()):
            with self.subTest(data):
                with self.assertRaises(judge.Violation) as caught:
                    self.read_log(data)
                self.assertIn(".ninja_deps", str(caught.exception))

    def test_names_that_are_not_plain(self):
        for name in ("| extra.o", "|| extra.o", "|extra.o", "b|c.o", "-E",
                     "-h", "foo^", "a b.o", "a:b", "x\ny", ""):
            with self.assertRaises(judge.Violation) as caught:
                judge.plain(name, "a test")
            self.assertIn(repr(name), str(caught.exception))
        for name in ("a.o", "/repo/build/x-y_z.o", "lib+x,y=z.a", "a-"):
            self.assertEqual(judge.plain(name, "a test"), name)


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
        self.assertEqual(sorted(set(judge.graph_names(self.directory,
                                                       NINJA))),
                         ["a.c", "a.o", "alias", "x"])

    def test_empty_command_is_one_empty_command(self):
        self.write("rule e\n  command = $unused\n"
                   "rule ld\n  command = : $in -o $out\n"
                   "build stamp: e\nbuild x: ld a.o || stamp\n"
                   "rule cc\n  command = : -c $in -o $out\n"
                   "build a.o: cc a.c\n")
        commands = judge.edge_commands(self.directory, NINJA, "x")
        self.assertEqual(sorted(commands), ["", ": -c a.c -o a.o",
                                            ": a.o -o x"])
        self.assertEqual(judge.command_paths([""], "/build"), set())

    def refused_graph(self, text, *expected):
        self.write(text)
        with self.assertRaises(judge.Violation) as caught:
            judge.graph_names(self.directory, NINJA)
        for part in expected:
            self.assertIn(part, str(caught.exception))

    CC = "rule cc\n  command = : $in > $out\nbuild first.o: cc\n"

    def test_validation_with_its_own_command_is_refused(self):
        self.refused_graph(self.CC + "build check-review: cc\n"
                           "build lib.a: cc first.o |@ check-review\n",
                           "validation")

    def test_input_added_by_dyndep_is_refused(self):
        with open(os.path.join(self.directory, "x.dd"), "w",
                  encoding="utf-8") as handle:
            handle.write("ninja_dyndep_version = 1\n"
                         "build lib.a: dyndep | check-review\n")
        self.refused_graph(self.CC + "rule dd\n  command = :\n"
                           "build x.dd: dd\n"
                           "build lib.a: cc first.o || x.dd\n"
                           "  dyndep = x.dd\n", "binds dyndep")

    def accepted_by_ninja(self):
        reply = judge.ninja(["query", "lib.a"], self.directory, NINJA)
        self.assertTrue(reply.startswith("lib.a:\n"), reply)
        return reply

    def test_line_continuation_is_refused(self):
        self.write(self.CC + "build second.o: cc\n"
                   "build lib.a: cc first.o $\n    second.o\n")
        self.assertIn("second.o", self.accepted_by_ninja())
        with self.assertRaises(judge.Violation) as caught:
            judge.graph_names(self.directory, NINJA)
        self.assertIn("build.ninja:5 'build lib.a: cc first.o $' ends in a "
                      "'$' line continuation", str(caught.exception))

    def test_dyndep_after_an_escaped_dollar_is_refused(self):
        with open(os.path.join(self.directory, "x.dd"), "w",
                  encoding="utf-8") as handle:
            handle.write("ninja_dyndep_version = 1\n"
                         "build lib.a: dyndep | hidden.h\n")
        self.write(self.CC + "rule dd\n  command = :\n"
                   "build x.dd: dd\n"
                   "build lib.a: cc first.o || x.dd\n"
                   "  description = trailing$$\n  dyndep = x.dd\n")
        self.assertIn("hidden.h", self.accepted_by_ninja())
        with self.assertRaises(judge.Violation) as caught:
            judge.graph_names(self.directory, NINJA)
        self.assertIn("binds dyndep", str(caught.exception))

    def test_compact_keyword_spellings_are_refused(self):
        with open(os.path.join(self.directory, "more.ninja"), "w",
                  encoding="utf-8") as handle:
            handle.write("build other.o: cc\n")
        for line, shown in (("f = more.ninja\ninclude${f}\n", "include${f}"),
                            ("f = more.ninja\nsubninja${f}\n",
                             "subninja${f}"),
                            ("o = more.o\nbuild${o}: cc\n", "build${o}: cc")):
            with self.subTest(shown):
                self.write(self.CC + "build lib.a: cc first.o\n" + line)
                self.accepted_by_ninja()
                with self.assertRaises(judge.Violation) as caught:
                    judge.graph_names(self.directory, NINJA)
                self.assertIn(repr(shown), str(caught.exception))

    def test_carriage_return_is_refused(self):
        self.write(self.CC + "build lib.a: cc first.o\n"
                   "# comment\r  deps = gcc\n")
        self.accepted_by_ninja()
        with self.assertRaises(judge.Violation) as caught:
            judge.graph_names(self.directory, NINJA)
        self.assertIn("build.ninja:5 '# comment\\r  deps = gcc' holds a "
                      "carriage return", str(caught.exception))

    def test_same_file_under_two_spellings_is_refused(self):
        with open(os.path.join(self.directory, "a.ninja"), "w",
                  encoding="utf-8") as handle:
            handle.write("# nothing\n")
        self.write(self.CC + "build lib.a: cc first.o\n"
                   "include a.ninja\ninclude ./a.ninja\n")
        self.accepted_by_ninja()
        with self.assertRaises(judge.Violation) as caught:
            judge.graph_names(self.directory, NINJA)
        self.assertIn("twice", str(caught.exception))
        self.assertIn("./a.ninja", str(caught.exception))

    def test_deps_value_is_compared_whole(self):
        self.write("rule cc\n  command = : > $out\n  depfile = $out.d\n"
                   "  deps = gcc \n"
                   "build first.o: cc\nbuild lib.a: cc first.o\n")
        self.accepted_by_ninja()
        with self.assertRaises(judge.Violation) as caught:
            judge.graph_names(self.directory, NINJA)
        self.assertIn(repr("deps = gcc "), str(caught.exception))

    def test_rule_identity_across_scopes(self):
        with open(os.path.join(self.directory, "sub.ninja"), "w",
                  encoding="utf-8") as handle:
            handle.write("rule phony\n  command = :\n  depfile = $out.d\n"
                         "build other.o: phony\n")
        with open(os.path.join(self.directory, "rules.ninja"), "w",
                  encoding="utf-8") as handle:
            handle.write("rule cc\n  command = : $in > $out\n")
        for tail, expected in (("subninja sub.ninja\n", "'phony'"),
                               ("include rules.ninja\n"
                                "subninja rules.ninja\n",
                                "twice, as rules.ninja and rules.ninja")):
            with self.subTest(expected):
                self.write(("" if "rules" in tail else
                            "rule cc\n  command = : $in > $out\n") +
                           tail.split("\n")[0] + "\nbuild first.o: cc\n"
                           "build lib.a: cc first.o\n" +
                           "\n".join(tail.split("\n")[1:]))
                self.accepted_by_ninja()
                with self.assertRaises(judge.Violation) as caught:
                    judge.graph_names(self.directory, NINJA)
                self.assertIn(expected, str(caught.exception))

    def test_unlogged_depfile_is_refused(self):
        self.write("rule cc\n  command = : > $out\n  depfile = $out.d\n"
                   "build first.o: cc\nbuild lib.a: cc first.o\n")
        self.accepted_by_ninja()
        with self.assertRaises(judge.Violation) as caught:
            judge.graph_names(self.directory, NINJA)
        self.assertIn("binds depfile without exactly", str(caught.exception))

    def test_unused_rule_with_unlogged_depfile_is_accepted(self):
        self.write(self.CC + "rule scan\n  command = :\n"
                   "  depfile = $out.d\nbuild lib.a: cc first.o\n")
        self.assertIn("lib.a", judge.graph_names(self.directory, NINJA))

    def test_file_scope_and_statement_depfile_are_refused(self):
        for text in ("depfile = x.d\n" + self.CC +
                     "build lib.a: cc first.o\n",
                     "deps = gcc\n" + self.CC + "build lib.a: cc first.o\n",
                     self.CC + "build lib.a: cc first.o\n  depfile = x.d\n",
                     self.CC + "build lib.a: cc first.o\n  deps = gcc\n"):
            with self.subTest(text):
                self.write(text)
                self.accepted_by_ninja()
                with self.assertRaises(judge.Violation) as caught:
                    judge.graph_names(self.directory, NINJA)
                self.assertIn("binds dep", str(caught.exception))

    def test_option_like_outputs_are_refused(self):
        for name in ("-E", "-h"):
            with self.subTest(name):
                self.refused_graph(self.CC + f"build {name}: phony first.o\n"
                                   "build lib.a: cc first.o\n", repr(name))

    def test_caret_suffixed_output_is_refused(self):
        self.refused_graph(self.CC + "build foo: cc\nbuild x: cc foo\n"
                           "build foo^: phony first.o\n", repr("foo^"))

    def test_name_only_in_the_deps_log_is_refused(self):
        with open(os.path.join(self.directory, "dep.txt"), "w",
                  encoding="utf-8") as handle:
            handle.write("first.o: a\\ b.h\n")
        self.write("rule cc\n  command = cp dep.txt $out.d && : > $out\n"
                   "  depfile = $out.d\n  deps = gcc\n"
                   "build first.o: cc\n")
        built = __import__("subprocess").run(
            [NINJA, "-C", self.directory, "first.o"], capture_output=True,
            check=False)
        self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
        self.assertIn("\n    a b.h\n",
                      judge.ninja(["deps"], self.directory, NINJA))
        with self.assertRaises(judge.Violation) as caught:
            judge.graph_names(self.directory, NINJA)
        self.assertIn(repr("a b.h"), str(caught.exception))
        self.assertIn("deps log", str(caught.exception))

    def test_generated_header_only_in_the_deps_log_is_refused(self):
        with open(os.path.join(self.directory, "dep.txt"), "w",
                  encoding="utf-8") as handle:
            handle.write("first.o: gen.h\n")
        self.write("rule gen\n  command = : '/repo/kernels' > $out\n"
                   "rule cc\n  command = cp dep.txt $out.d && : > $out\n"
                   "  depfile = $out.d\n  deps = gcc\n"
                   "rule ld\n  command = : $in -o $out\n"
                   "build gen.h: gen\nbuild first.o: cc\n"
                   "build x: ld first.o\n")
        built = __import__("subprocess").run(
            [NINJA, "-C", self.directory, "x", "gen.h"], capture_output=True,
            check=False)
        self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
        graph = judge.Graph(self.directory, NINJA)
        self.assertEqual(graph.deps["first.o"], ["gen.h"])
        with self.assertRaises(judge.Violation) as caught:
            judge.consumer_inputs(graph, self.directory, NINJA, "x",
                                  self.directory)
        self.assertIn(repr(os.path.join(self.directory, "gen.h")),
                      str(caught.exception))
        self.assertIn("deps log", str(caught.exception))

    def test_consumer_recorded_as_a_dependency_is_refused(self):
        with open(os.path.join(self.directory, "dep.txt"), "w",
                  encoding="utf-8") as handle:
            handle.write("first.o: x\n")
        self.write("rule cc\n  command = cp dep.txt $out.d && : > $out\n"
                   "  depfile = $out.d\n  deps = gcc\n"
                   "rule ld\n  command = : $in -o $out\n"
                   "build first.o: cc\nbuild x: ld first.o\n")
        built = __import__("subprocess").run(
            [NINJA, "-C", self.directory, "x"], capture_output=True,
            check=False)
        self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
        graph = judge.Graph(self.directory, NINJA)
        self.assertEqual(graph.deps["first.o"], ["x"])
        with self.assertRaises(judge.Violation) as caught:
            judge.consumer_inputs(graph, self.directory, NINJA, "x",
                                  self.directory)
        self.assertIn(repr(os.path.join(self.directory, "x")),
                      str(caught.exception))

    def test_discovered_dependencies_are_inputs(self):
        with open(os.path.join(self.directory, "dep.txt"), "w",
                  encoding="utf-8") as handle:
            handle.write("first.o: /repo/foundation/a.h\n")
        self.write("rule cc\n  command = cp dep.txt $out.d && : > $out\n"
                   "  depfile = $out.d\n  deps = gcc\n"
                   "rule ld\n  command = : $in -o $out\n"
                   "build first.o: cc\nbuild x: ld first.o\n")
        built = __import__("subprocess").run(
            [NINJA, "-C", self.directory, "x"], capture_output=True,
            check=False)
        self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
        graph = judge.Graph(self.directory, NINJA)
        self.assertEqual(judge.consumer_inputs(graph, self.directory, NINJA,
                                               "x", self.directory),
                         ([os.path.join(self.directory, "first.o")],
                          ["/repo/foundation/a.h"]))

    def build_with_deps(self, deps_text, target="x"):
        with open(os.path.join(self.directory, "dep.txt"), "w",
                  encoding="utf-8") as handle:
            handle.write(deps_text)
        built = __import__("subprocess").run(
            [NINJA, "-C", self.directory, target], capture_output=True,
            check=False)
        self.assertEqual(built.returncode, 0, built.stdout + built.stderr)

    LOGGED = ("rule cc\n  command = cp dep.txt $out.d && : > $out\n"
              "  depfile = $out.d\n  deps = gcc\n"
              "rule ld\n  command = : $in -o $out\n")

    def test_logged_dependency_of_a_leaf_input_is_judged(self):
        self.write(self.LOGGED + "build first.o: cc\nbuild x: ld first.o\n")
        self.build_with_deps("first.o: gen.h\n")
        # first.o becomes a prebuilt input; its deps record stays in the log.
        self.write(self.LOGGED + "rule gen\n  command = : '/r' > $out\n"
                   "build gen.h: gen\nbuild x: ld first.o\n")
        graph = judge.Graph(self.directory, NINJA)
        self.assertEqual(graph.deps["first.o"], ["gen.h"])
        with self.assertRaises(judge.Violation) as caught:
            judge.consumer_inputs(graph, self.directory, NINJA, "x",
                                  self.directory)
        self.assertIn("gen.h", str(caught.exception))

    def test_alias_only_in_a_superseded_record_is_refused(self):
        self.write(self.LOGGED + "build first.o: cc\nbuild x: ld first.o\n")
        self.build_with_deps("first.o: a.h\n")
        open(os.path.join(self.directory, "a.h"), "w",
             encoding="utf-8").close()
        __import__("time").sleep(0.01)
        os.utime(os.path.join(self.directory, "dep.txt"))
        self.write(self.LOGGED + "build first.o: cc dep.txt\n"
                   "build x: ld first.o\n")
        self.build_with_deps(
            f"first.o: {os.path.join(self.directory, 'a.h')}\n")
        records, paths = judge.deps_log(os.path.join(self.directory,
                                                     ".ninja_deps"))
        self.assertEqual(records["first.o"],
                         [os.path.join(self.directory, "a.h")])
        self.assertIn("a.h", paths)
        with self.assertRaises(judge.Violation) as caught:
            judge.Graph(self.directory, NINJA)
        self.assertIn(repr(sorted([os.path.join(self.directory, "a.h"),
                                   "a.h"])), str(caught.exception))

    def test_two_spellings_of_one_path_are_refused(self):
        generated = os.path.join(self.directory, "gen.h")
        self.write(self.LOGGED + "rule gen\n  command = : '/r' > $out\n"
                   f"build {generated}: gen\n"
                   "build first.o: cc gen.h\nbuild x: ld first.o\n")
        self.accepted_by_ninja_for("x")
        with self.assertRaises(judge.Violation) as caught:
            judge.Graph(self.directory, NINJA)
        self.assertIn(repr(sorted([generated, "gen.h"])),
                      str(caught.exception))

    def test_logged_dependency_of_a_primary_output_is_judged(self):
        with open(os.path.join(self.directory, "dep.txt"), "w",
                  encoding="utf-8") as handle:
            handle.write("first.o: gen.h\n")
        self.write("rule cc2\n  command = cp dep.txt first.o.d && : > first.o"
                   " && : > second.o\n  depfile = first.o.d\n  deps = gcc\n"
                   "rule ld\n  command = : $in -o $out\n"
                   "rule gen\n  command = : '/r' > $out\n"
                   "build gen.h: gen\nbuild first.o second.o: cc2\n"
                   "build x: ld second.o\n")
        built = __import__("subprocess").run(
            [NINJA, "-C", self.directory, "x"], capture_output=True,
            check=False)
        self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
        graph = judge.Graph(self.directory, NINJA)
        self.assertEqual(graph.deps["first.o"], ["gen.h"])
        with self.assertRaises(judge.Violation) as caught:
            judge.consumer_inputs(graph, self.directory, NINJA, "x",
                                  self.directory)
        self.assertIn(repr(os.path.join(self.directory, "gen.h")),
                      str(caught.exception))

    def accepted_by_ninja_for(self, target):
        reply = judge.ninja(["query", target], self.directory, NINJA)
        self.assertTrue(reply.startswith(target + ":\n"), reply)

    def test_generated_header_under_another_spelling_is_refused(self):
        self.write(self.LOGGED + "rule gen\n  command = : '/r' > $out\n"
                   "build gen.h: gen\nbuild first.o: cc\n"
                   "build x: ld first.o\n")
        self.build_with_deps(
            f"first.o: {os.path.join(self.directory, 'gen.h')}\n")
        with self.assertRaises(judge.Violation) as caught:
            judge.Graph(self.directory, NINJA)
        self.assertIn(repr(sorted([os.path.join(self.directory, "gen.h"),
                                   "gen.h"])), str(caught.exception))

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
                with self.assertRaises(judge.Violation) as caught:
                    judge.graph_names(self.directory, NINJA)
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
