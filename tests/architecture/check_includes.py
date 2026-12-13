# SPDX-License-Identifier: Apache-2.0
"""Architecture check of CTX-ARCH-TESTS A1: no layer includes a higher layer.

    python3 -I check_includes.py --root <dir> --layers a,b,c,d [--require-all]

The layers are given lowest first (OS.md binding rule 6: foundation <
kernels < solvers < engine). A file belongs to layer L when it lies below
<root>/L or <root>/tests/L. Every file there with a C, C++ or CUDA source
or header suffix (SUFFIXES) is read, and every #include, #include_next and
#import directive in it is judged. A directive is upward, and the check
fails, when its header name, with "." and ".." resolved by name,

  * contains the path imce/H/ or ends with imce/H.h (a public header or the
    umbrella of a higher layer H), or
  * names, relative to the including file's directory (for "..." only), to
    <root> or as an absolute path, a place below <root>/H or <root>/tests/H,
    either by name or, where it exists, by its real path;

and a file below a layer whose real path lies in a higher layer's
directories (a symbolic link into it) is upward too. The directives are
found by a lexer of translation phases 1 to 3: a leading UTF-8 byte order
mark dropped, CR LF and a lone CR taken as line ends, lines joined by a backslash
at the end, comments, string and character literals (raw strings
included), digit separators in numbers, and directives introduced by "#"
or "%:" as the first token of a line, also after a comment. Conditional
compilation is not evaluated: a directive inside "#if 0" counts. A
directive whose header name is not "<...>" or "\"...\"" (a computed
include) cannot be judged and is refused, and so is a file or directory
that cannot be read.

Exit status 0 when no upward include is found, 1 when one is (each is
printed as "upward include: <file>:<line>: ..."), 2 when the check refuses
its input. On success it prints, per layer, the files and directives it
judged; with --require-all a layer without a judged file is a refusal, so
the check is never vacuous.
"""

import argparse
import os
import posixpath
import re
import sys

SUFFIXES = {
    ".h", ".hh", ".hpp", ".hxx", ".h++", ".inc", ".inl", ".ipp", ".tpp",
    ".c", ".cc", ".cpp", ".cxx", ".c++", ".cu", ".cuh", ".m", ".mm",
}
DIRECTIVES = {"include", "include_next", "import"}
RAW_PREFIXES = {"R", "LR", "uR", "UR", "u8R"}
IDENT = re.compile(r"[A-Za-z_\x80-\U0010ffff][0-9A-Za-z_\x80-\U0010ffff]*")
PP_NUMBER = re.compile(
    r"\.?[0-9](?:'[0-9A-Za-z_]|[eEpP][+-]|[0-9A-Za-z_.\x80-\U0010ffff])*")


class Refused(Exception):
    """The input cannot be judged."""


def splice(text):
    """Joins lines ending in a backslash (phase 2).

    Returns the joined text and, for each of its characters, the 1-based
    line of the original text it came from. A backslash followed only by
    blanks before the line end also joins, as GCC and Clang do.
    """
    out = []
    lines = []
    line = 1
    i = 0
    n = len(text)
    while i < n:
        c = text[i]
        if c == "\\":
            j = i + 1
            while j < n and text[j] in " \t":
                j += 1
            if j < n and text[j] == "\n":
                line += 1
                i = j + 1
                continue
            if j + 1 < n and text[j] == "\r" and text[j + 1] == "\n":
                line += 1
                i = j + 2
                continue
        out.append(c)
        lines.append(line)
        if c == "\n":
            line += 1
        i += 1
    return "".join(out), lines


def directives(text):
    """Yields (line, keyword, header name or None) for each directive.

    The header name keeps its delimiters, for example '<a/b.h>' or '"c.h"';
    None marks a computed include.
    """
    if text.startswith("\ufeff"):
        text = text[1:]
    text = text.replace("\r\n", "\n").replace("\r", "\n")
    s, lines = splice(text)
    n = len(s)
    i = 0
    line_start = True

    def skip_block(k):
        """Skips a block comment starting at k; returns (end, had newline)."""
        end = s.find("*/", k + 2)
        end = n if end < 0 else end + 2
        return end, "\n" in s[k:end]

    def skip_blanks(k):
        """Skips blanks and comments within one logical line."""
        while k < n:
            if s[k] in " \t\f\v\r":
                k += 1
            elif s.startswith("/*", k):
                k, newline = skip_block(k)
                if newline:
                    # A comment spanning lines inside a directive: the
                    # directive still ends at the next real line end.
                    pass
            elif s.startswith("//", k):
                k = s.find("\n", k)
                k = n if k < 0 else k
            else:
                break
        return k

    while i < n:
        c = s[i]
        if c == "\n":
            line_start = True
            i += 1
        elif c in " \t\f\v\r":
            i += 1
        elif s.startswith("/*", i):
            i, newline = skip_block(i)
            if newline:
                # Counted as a line start: reports more directives, never
                # fewer.
                line_start = True
        elif s.startswith("//", i):
            j = s.find("\n", i)
            i = n if j < 0 else j
        elif line_start and (c == "#" or s.startswith("%:", i)):
            start = i
            i = skip_blanks(i + (1 if c == "#" else 2))
            m = IDENT.match(s, i)
            line_start = False
            if not m or m.group(0) not in DIRECTIVES:
                continue
            keyword = m.group(0)
            i = skip_blanks(m.end())
            end_of_line = s.find("\n", i)
            end_of_line = n if end_of_line < 0 else end_of_line
            name = None
            if i < n and s[i] in "<\"":
                close = ">" if s[i] == "<" else "\""
                j = s.find(close, i + 1, end_of_line)
                if j < 0:
                    raise Refused(
                        f"line {lines[start]}: unterminated header name")
                name = s[i:j + 1]
                i = j + 1
            yield lines[start], keyword, name
        else:
            line_start = False
            m = IDENT.match(s, i)
            if m:
                i = m.end()
                if m.group(0) in RAW_PREFIXES and i < n and s[i] == "\"":
                    i = skip_raw(s, i)
                continue
            m = PP_NUMBER.match(s, i)
            if m:
                i = m.end()
                continue
            if c in "\"'":
                i = skip_literal(s, i)
                continue
            i += 1


def skip_raw(s, i):
    """Skips a raw string literal whose opening quote is at i."""
    m = re.compile(r'"([^ ()\\\t\v\f\n]{0,16})\(').match(s, i)
    if not m:
        return skip_literal(s, i)
    end = s.find(")" + m.group(1) + "\"", m.end())
    return len(s) if end < 0 else end + len(m.group(1)) + 2


def skip_literal(s, i):
    """Skips a string or character literal starting at i.

    An ordinary literal cannot span lines, so it also ends at the line end:
    a malformed literal never hides a directive on a later line.
    """
    quote = s[i]
    j = i + 1
    n = len(s)
    while j < n:
        if s[j] == "\\":
            j += 2
        elif s[j] == quote:
            return j + 1
        elif s[j] == "\n":
            return j
        else:
            j += 1
    return n


def inside(path, directory):
    """Whether path lies at or below directory (both normal and absolute)."""
    return path == directory or path.startswith(directory + "/")


class Checker:
    def __init__(self, root, layers):
        self.root = posixpath.normpath(os.path.abspath(root))
        self.real_root = os.path.realpath(self.root)
        self.layers = layers
        self.violations = []

    def dirs(self, layer):
        """The directories that belong to a layer, by name and real path."""
        named = [posixpath.join(self.root, layer),
                 posixpath.join(self.root, "tests", layer)]
        real = [posixpath.join(self.real_root, layer),
                posixpath.join(self.real_root, "tests", layer)]
        return named + real

    def owner(self, path):
        """The highest layer whose directories hold path, or None."""
        for layer in reversed(self.layers):
            if any(inside(path, d) for d in self.dirs(layer)):
                return layer
        return None

    def higher_place(self, path, rank):
        """The higher layer a path lies in, by name or real path."""
        norm = posixpath.normpath(path)
        candidates = [norm]
        if os.path.lexists(norm):
            candidates.append(os.path.realpath(norm))
        for candidate in candidates:
            owner = self.owner(candidate)
            if owner is not None and self.layers.index(owner) > rank:
                return owner
        return None

    def judge(self, file, rank, line, keyword, name):
        rel = posixpath.relpath(file, self.root)
        if name is None:
            raise Refused(f"{rel}:{line}: #{keyword} with a computed header "
                          "name cannot be judged")
        header = name[1:-1]
        layer = self.layers[rank]
        normal = posixpath.normpath(header) if header else header
        for higher in self.layers[rank + 1:]:
            if re.search(rf"(^|/)imce/{re.escape(higher)}(/|\.h$)", normal):
                self.violations.append(
                    f"upward include: {rel}:{line}: #{keyword} {name} names "
                    f"the {higher} layer's headers (imce/{higher}), above "
                    f"{layer}")
                return
        places = []
        if name.startswith("\""):
            places.append(posixpath.join(posixpath.dirname(file), header))
        if posixpath.isabs(header):
            places.append(header)
        else:
            places.append(posixpath.join(self.root, header))
        for place in places:
            higher = self.higher_place(place, rank)
            if higher is not None:
                self.violations.append(
                    f"upward include: {rel}:{line}: #{keyword} {name} "
                    f"reaches {posixpath.relpath(posixpath.normpath(place), self.root)}"
                    f" in the {higher} layer, above {layer}")
                return

    def files(self, layer):
        """The source files below a layer's directories, each once."""
        seen_dirs = set()
        found = []
        for top in (posixpath.join(self.root, layer),
                    posixpath.join(self.root, "tests", layer)):
            if not os.path.lexists(top):
                continue
            if not os.path.isdir(top):
                raise Refused(f"{top} is not a directory")
            for current, subdirs, names in os.walk(
                    top, followlinks=True, onerror=self.walk_error):
                real = os.path.realpath(current)
                if real in seen_dirs:
                    subdirs[:] = []
                    continue
                seen_dirs.add(real)
                subdirs.sort()
                for name in sorted(names):
                    path = posixpath.join(current, name)
                    if posixpath.splitext(name)[1].lower() in SUFFIXES:
                        found.append(path)
                for name in subdirs:
                    self.check_link(posixpath.join(current, name), layer)
        return found

    @staticmethod
    def walk_error(error):
        raise Refused(f"cannot list {error.filename}: {error.strerror}")

    def check_link(self, path, layer):
        """A file or directory of a layer that resolves into a higher one."""
        rank = self.layers.index(layer)
        real = os.path.realpath(path)
        owner = self.owner(real)
        if owner is not None and self.layers.index(owner) > rank:
            rel = posixpath.relpath(path, self.root)
            self.violations.append(
                f"upward include: {rel}:0: is a link into the {owner} layer "
                f"({posixpath.relpath(real, self.real_root)}), above {layer}")
            return True
        return False

    def run(self, require_all):
        summary = []
        for rank, layer in enumerate(self.layers):
            files = self.files(layer)
            count = 0
            for file in files:
                if self.check_link(file, layer):
                    continue
                try:
                    with open(file, "rb") as handle:
                        data = handle.read()
                except OSError as error:
                    raise Refused(f"cannot read {file}: {error.strerror}")
                text = data.decode("utf-8", errors="surrogateescape")
                try:
                    found = list(directives(text))
                except Refused as error:
                    raise Refused(
                        f"{posixpath.relpath(file, self.root)}: {error}")
                for line, keyword, name in found:
                    self.judge(file, rank, line, keyword, name)
                    count += 1
            if require_all and not files:
                raise Refused(f"layer {layer} has no source file to judge")
            summary.append(f"{layer}: {len(files)} files, {count} directives")
        return summary


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--root", required=True)
    parser.add_argument("--layers", required=True,
                        help="comma-separated, lowest layer first")
    parser.add_argument("--require-all", action="store_true")
    args = parser.parse_args(argv)
    layers = args.layers.split(",")
    if len(layers) < 2 or len(set(layers)) != len(layers) or not all(
            re.fullmatch(r"[a-z][a-z0-9_]*", layer) for layer in layers):
        print("refused: --layers needs two or more distinct names",
              file=sys.stderr)
        return 2
    if not os.path.isdir(args.root):
        print(f"refused: {args.root} is not a directory", file=sys.stderr)
        return 2
    checker = Checker(args.root, layers)
    try:
        summary = checker.run(args.require_all)
    except Refused as error:
        print(f"refused: {error}", file=sys.stderr)
        return 2
    for line in checker.violations:
        print(line)
    if checker.violations:
        print(f"FAILED: {len(checker.violations)} upward include(s)")
        return 1
    for line in summary:
        print(line)
    print("OK: no layer includes a layer above it")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
