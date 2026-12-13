# SPDX-License-Identifier: Apache-2.0
"""Judges a built layer consumer (CTX-ARCH-TESTS A2), for run_consumer.cmake.

    python3 -I judge_consumer.py --binary <build dir> --source <repository>
        --layer <layer> --layers a,b,c,d --ninja <ninja>

The consumer project in <build dir> has been configured with the Ninja
generator and its target imce_layer_consumer built. From CMake's file-API
codemodel it takes, per target, the type, the artifact and the compiled
sources (those with a compile group); from Ninja it takes the transitive
inputs of the consumer (ninja -t inputs -E), the object files of each layer
archive (the explicit inputs of its edge, ninja -t query) and the commands
that build the consumer (ninja -t commands), split into words by the POSIX
shell's rules with the shell operators split off. Every path, the
repository root included, is compared in one normal absolute form (a
leading "//" is "/").

By the lead's ruling of 2026-12-13 (scope narrowed again after reviews 7 and
8, option (a)) the judge interprets no shell syntax beyond plain words and
no Ninja graph beyond plain names: it refuses, as a failure naming the
command, node, line or file,

  * any command of an edge that builds the consumer (read whole, edge by
    edge, with ninja -t commands -s) that holds a character outside
    ALLOWED, [A-Za-z0-9 &+,-./:=_] (the consumers of this repository use
    only these), so quotes, $, backslashes, #, parentheses, redirections,
    tabs, carriage returns and newlines are refused, not interpreted;
  * any node of the Ninja graph whose name is not plain, that is, does not
    match NAME: [A-Za-z0-9_./+,=] then [A-Za-z0-9_./+,=-] (so no name begins
    with "-" or holds "|", "^", ":", a blank or a newline, and Ninja's tools
    never read one as an option, a dependency marker or a caret query).
    The names checked are every output (ninja -t targets all), every input
    of an output (ninja -t inputs, which also lists sources used only by an
    unrelated target), every node in the ninja -t query replies of all
    outputs, and every dependency in Ninja's deps log (ninja -t deps); each
    of these replies must have exactly the line grammar Ninja prints for
    plain names, or it is refused;
  * any validation (a "validations" or "validation for" section in those
    query replies) and any dyndep binding or include of a non-plain file in
    the manifest (build.ninja and the files it includes or loads with
    subninja, with Ninja's "$" line continuations joined): the consumers of
    this repository use neither, and Ninja's inputs and commands tools do
    not follow them.

It requires:

  * imce_layer_consumer is an executable whose artifact exists and exits 0
    when run (it exits 0 only when the layer's index is the expected one);
  * every layer target imce_<layer> is a static library;
  * for the layer and each layer below it: its archive, its object files
    and its compiled sources are inputs of the consumer, and the archive
    and the object files are regular files;
  * for each layer above it: its archive and object files do not exist;
    none of them and none of its compiled sources is an input of the
    consumer; and no input of the consumer and no path in a command
    argument is or lies below its source directories <layer>/ and
    tests/<layer>/, its build directory, its generated umbrella, its
    archive, an object file or a compiled source of it. A path in an
    argument is the argument itself and every part reached by splitting at
    "," and "=" and removing an option prefix such as -I, -L, -isystem or
    -o, repeatedly (so -Wp,-I<dir> and -Wl,-L<dir> are decoded), each
    resolved against the build directory (prefixes: PREFIXES, among them
    -T of a linker script).

The scan of command arguments is a check of their text only: it does not
read scripts or other files, and an option form that is not in PREFIXES is
not decoded.

Prints one line per layer and, on success, "consumer of <layer>: links only
IMCE::<layer> and passed". Exit status 0 on success, 1 on a violation.
"""

import argparse
import glob
import json
import os
import re
import string
import subprocess
import sys

# Lead ruling 2026-12-13: the only characters a consumer build command may
# hold; any other one is refused, not interpreted.
ALLOWED = frozenset(string.ascii_letters + string.digits + " &+,-./:=_")

# Lead ruling 2026-12-13, option (a): a Ninja graph node name the judge
# reads; any other one is refused, not interpreted.
NAME = re.compile(r"[A-Za-z0-9_./+,=][A-Za-z0-9_./+,=-]*\Z")
RULE = r"[A-Za-z0-9_.-]+"

PREFIXES = (
    "-isystem", "-iquote", "-idirafter", "-include", "-imacros", "-iprefix",
    "-iwithprefixbefore", "-iwithprefix", "-isysroot", "--sysroot", "-MF",
    "-MT", "-MQ", "-I", "-L", "-B", "-F", "-T", "-o", "-l:", "@",
)


class Violation(Exception):
    """The consumer breaks a requirement."""


def load_codemodel(binary):
    reply = os.path.join(binary, ".cmake", "api", "v1", "reply")
    indexes = sorted(glob.glob(os.path.join(reply, "index-*.json")))
    if not indexes:
        raise Violation(f"no file-API reply in {binary}")
    with open(indexes[-1], encoding="utf-8") as handle:
        index = json.load(handle)
    name = index["reply"]["codemodel-v2"]["jsonFile"]
    with open(os.path.join(reply, name), encoding="utf-8") as handle:
        model = json.load(handle)
    source_root = absolute("/", model["paths"]["source"])
    build_root = absolute("/", model["paths"]["build"])
    targets = {}
    for entry in model["configurations"][0]["targets"]:
        with open(os.path.join(reply, entry["jsonFile"]),
                  encoding="utf-8") as handle:
            target = json.load(handle)
        artifacts = target.get("artifacts", [])
        targets[entry["name"]] = {
            "type": target["type"],
            "artifact": (absolute(build_root, artifacts[0]["path"])
                         if artifacts else None),
            "build": absolute(build_root, target["paths"]["build"]),
            "sources": [absolute(source_root, s["path"])
                        for s in target.get("sources", [])
                        if "compileGroupIndex" in s],
        }
    return build_root, targets


def absolute(base, path):
    """The normal absolute form; a leading "//" is "/" on Linux."""
    path = os.path.normpath(os.path.join(base, path))
    if path.startswith("//"):
        path = "/" + path.lstrip("/")
    return path


def ninja(tool_args, binary, program, empty=False):
    result = subprocess.run([program, "-C", binary, "-t"] + tool_args,
                            capture_output=True, check=False)
    if result.returncode != 0 or not (result.stdout or empty):
        raise Violation(f"ninja -t {' '.join(tool_args)} failed: "
                        f"{result.stderr.decode(errors='replace').strip()}")
    return result.stdout.decode("utf-8", errors="surrogateescape")


def archive_objects(text, build_root):
    """The explicit inputs of the edge printed by ninja -t query."""
    objects = []
    in_input = False
    for line in text.split("\n"):
        if line.startswith("  input: "):
            in_input = True
        elif line.startswith("  ") and not line.startswith("    "):
            in_input = False
        elif in_input and line.startswith("    "):
            item = line[4:]
            # Ninja prints implicit inputs after "| " and order-only ones
            # after "|| "; a name may itself begin with "|".
            if item.startswith("| ") or item.startswith("|| "):
                in_input = False
            else:
                objects.append(absolute(build_root, item))
    return objects


OPERATORS = "()<>;|&"


def command_arguments(command):
    """The words of one command line by the POSIX shell's rules: blanks
    (space, tab, newline) separate words; a word is quoted by '...', by
    "..." (in which a backslash escapes only $ ` " \\ and a newline) or by
    a backslash; '#' at the start of a word begins a comment; the operator
    characters ( ) < > ; | & form words of their own. Expansions are not
    performed. An unterminated quote is refused."""
    words, word, i, end = [], None, 0, len(command)
    while i < end:
        char = command[i]
        if char in " \t\n":
            if word is not None:
                words.append(word)
                word = None
            i += 1
        elif char in OPERATORS:
            if word is not None:
                words.append(word)
                word = None
            j = i
            while j < end and command[j] in OPERATORS:
                j += 1
            words.append(command[i:j])
            i = j
        elif char == "#" and word is None:
            newline = command.find("\n", i)
            i = end if newline < 0 else newline
        elif char == "\\":
            if i + 1 < end and command[i + 1] != "\n":
                word = (word or "") + command[i + 1]
            i += 2
        elif char == "'":
            close = command.find("'", i + 1)
            if close < 0:
                raise Violation(f"unterminated quote in command: {command}")
            word = (word or "") + command[i + 1:close]
            i = close + 1
        elif char == '"':
            word = word or ""
            i += 1
            while True:
                if i >= end:
                    raise Violation(
                        f"unterminated quote in command: {command}")
                char = command[i]
                if char == '"':
                    i += 1
                    break
                if (char == "\\" and i + 1 < end
                        and command[i + 1] in '$`"\\\n'):
                    if command[i + 1] != "\n":
                        word += command[i + 1]
                    i += 2
                    continue
                word += char
                i += 1
        else:
            word = (word or "") + char
            i += 1
    if word is not None:
        words.append(word)
    return words


def plain(name, where):
    """Refuses a graph node name that is not plain (lead ruling
    2026-12-13, option (a))."""
    if not NAME.match(name):
        raise Violation(f"refused: the Ninja graph node {name!r} ({where}) is "
                        "not a plain name [A-Za-z0-9_./+,=][A-Za-z0-9_./+,=-]*")
    return name


def command_paths(commands, build_root):
    """Every path in the given build commands, one command per edge; a
    command holding a character outside ALLOWED (a newline included) is
    refused, named in full (lead ruling 2026-12-13)."""
    paths = set()
    for command in commands:
        outside = sorted(set(command) - ALLOWED)
        if outside:
            raise Violation(f"refused: the build command {command!r} holds "
                            f"{''.join(outside)!r}, outside the allowed "
                            "characters [A-Za-z0-9 &+,-./:=_]")
        for argument in command_arguments(command):
            for part in decoded(argument):
                paths.add(absolute(build_root, part))
    return paths


def graph_outputs(binary, program):
    """Every output of the Ninja graph, phony ones included, each plain."""
    outputs = []
    for line in ninja(["targets", "all"], binary, program).split("\n"):
        if not line:
            continue
        match = re.fullmatch(r"(.*): " + RULE, line)
        if not match:
            raise Violation(f"refused: the ninja -t targets line {line!r} is "
                            "not '<name>: <rule>'")
        outputs.append(plain(match.group(1), "an output"))
    return outputs


QUERY_SECTIONS = {"  outputs:": "an output of a queried node",
                  "  validations:": None, "  validation for:": None}


def query_names(text):
    """Every node in a ninja -t query reply of plain names, read by the
    reply's line grammar; a validation is refused."""
    names, section = [], None
    for line in text.split("\n"):
        if not line:
            continue
        if line.endswith(":") and not line.startswith(" "):
            names.append(plain(line[:-1], "a queried node"))
            section = None
        elif re.fullmatch("  input: " + RULE, line):
            section = "an input of a queried node"
        elif line in QUERY_SECTIONS:
            section = QUERY_SECTIONS[line]
            if section is None:
                raise Violation(f"refused: the Ninja graph has a validation "
                                f"({line.strip()!r} in ninja -t query)")
        elif section and line.startswith("    "):
            item = line[4:]
            for marker in ("|| ", "| "):
                if section.startswith("an input") and item.startswith(marker):
                    item = item[len(marker):]
                    break
            names.append(plain(item, section))
        else:
            raise Violation(f"refused: the ninja -t query line {line!r} is "
                            "not one Ninja prints for plain names")
    return names


DEPS_HEADER = re.compile(r"(.*): #deps [0-9]+, deps mtime [0-9]+ "
                         r"\((VALID|STALE)\)")


def deps_names(text):
    """Every target and dependency in a ninja -t deps reply of plain
    names, read by the reply's line grammar."""
    names = []
    for line in text.split("\n"):
        if not line:
            continue
        header = DEPS_HEADER.fullmatch(line)
        if header:
            names.append(plain(header.group(1), "a target in the deps log"))
        elif line.startswith("    "):
            names.append(plain(line[4:], "a dependency in the deps log"))
        else:
            raise Violation(f"refused: the ninja -t deps line {line!r} is "
                            "not one Ninja prints for plain names")
    return names


def manifest_files(binary):
    """build.ninja and every file it includes or loads with subninja,
    each named plainly; Ninja's "$" line continuations are joined."""
    files, todo = {}, ["build.ninja"]
    while todo:
        name = todo.pop()
        if name in files:
            continue
        with open(os.path.join(binary, name), encoding="utf-8",
                  errors="surrogateescape") as handle:
            text = re.sub(r"\$\r?\n[ ]*", "", handle.read())
        files[name] = text
        for match in re.finditer(r"^(?:include|subninja)[ ]+(.*?)[ ]*$", text,
                                 re.MULTILINE):
            todo.append(plain(match.group(1), f"a file included in {name}"))
    return files


def refuse_dyndep(binary):
    """Refuses a dyndep binding anywhere in the manifest."""
    for name, text in sorted(manifest_files(binary).items()):
        match = re.search(r"^[ ]*dyndep[ ]*=.*$", text, re.MULTILINE)
        if match:
            raise Violation(f"refused: {name} binds dyndep "
                            f"({match.group(0).strip()!r})")


def graph_names(binary, program):
    """The name of every node of the Ninja graph, each plain: every output
    (ninja -t targets all), every input of an output (ninja -t inputs),
    every node in the query replies of all outputs (a validation refused)
    and every name in the deps log (ninja -t deps); a dyndep binding in
    the manifest is refused."""
    refuse_dyndep(binary)
    outputs = graph_outputs(binary, program)
    names = list(outputs)
    names += [plain(name, "an input of an output") for name in ninja(
        ["inputs", "-E", "-0", "--"] + outputs, binary, program,
        empty=True).split("\0") if name]
    names += query_names(ninja(["query"] + outputs, binary, program))
    names += deps_names(ninja(["deps"], binary, program, empty=True))
    return names


def edge_commands(binary, program, target):
    """The command of every edge that builds target, each whole (ninja -t
    commands -s on target and on each input that is an output), refused
    unless their lines are exactly those of ninja -t commands target,
    counted, with only Ninja's final line terminator removed (an empty
    command is one empty line, no command is none)."""
    outputs = set(graph_outputs(binary, program))
    chain = [target] + [name for name in ninja(
        ["inputs", "-E", "-0", "--", target], binary, program).split("\0")
        if name in outputs]
    commands = []
    for node in chain:
        text = ninja(["commands", "-s", node], binary, program, empty=True)
        if text:
            commands.append(text[:-1] if text.endswith("\n") else text)
    every = ninja(["commands", target], binary, program, empty=True)
    lines = (every[:-1] if every.endswith("\n") else every).split("\n") \
        if every else []
    if sorted(lines) != sorted(line for command in commands
                               for line in command.split("\n")):
        raise Violation(f"refused: the commands of the edges building "
                        f"{target} are not those of ninja -t commands")
    return commands


def query_node(archive, build_root):
    """Ninja's name of an archive: relative inside the build root, absolute
    outside it."""
    node = os.path.relpath(archive, build_root)
    return archive if node == ".." or node.startswith("../") else node


def decoded(argument):
    """Every path-like part of one command argument."""
    found = set()
    todo = [argument]
    while todo:
        item = todo.pop()
        if not item or item in found:
            continue
        found.add(item)
        for separator in (",", "="):
            if separator in item:
                todo.extend(item.split(separator))
        for prefix in PREFIXES:
            if item.startswith(prefix) and len(item) > len(prefix):
                todo.append(item[len(prefix):])
    return found


def below(path, place):
    return path == place or path.startswith(place.rstrip("/") + "/")


def judge(args):
    binary = os.path.abspath(args.binary)
    source = absolute("/", os.path.abspath(args.source))
    layers = args.layers.split(",")
    if args.layer not in layers:
        raise Violation(f"{args.layer} is not one of {layers}")
    rank = layers.index(args.layer)
    build_root, targets = load_codemodel(binary)

    consumer = targets.get("imce_layer_consumer")
    if consumer is None or consumer["type"] != "EXECUTABLE":
        raise Violation("imce_layer_consumer is not an executable target")
    if not os.path.isfile(consumer["artifact"]):
        raise Violation(f"the consumer {consumer['artifact']} was not built")
    run = subprocess.run([consumer["artifact"]], check=False)
    if run.returncode != 0:
        raise Violation(f"the {args.layer} consumer exited {run.returncode}")

    inputs = [absolute(build_root, line) for line in ninja(
        ["inputs", "-E", "-0", "imce_layer_consumer"], binary,
        args.ninja).split("\0") if line]
    graph_names(binary, args.ninja)
    paths = command_paths(edge_commands(binary, args.ninja,
                                        "imce_layer_consumer"), build_root)

    for index, layer in enumerate(layers):
        target = targets.get(f"imce_{layer}")
        if target is None or target["type"] != "STATIC_LIBRARY":
            raise Violation(f"imce_{layer} is not a static library target")
        archive = target["artifact"]
        node = query_node(archive, build_root)
        objects = archive_objects(
            ninja(["query", node], binary, args.ninja), build_root)
        if not objects or not target["sources"]:
            raise Violation(f"imce_{layer} has no object file or compiled "
                            "source")
        if index <= rank:
            for needed in [archive] + objects + target["sources"]:
                if needed not in inputs:
                    raise Violation(f"the {args.layer} consumer does not "
                                    f"build {needed} of the {layer} layer "
                                    "it needs")
            for built in [archive] + objects:
                if not os.path.isfile(built):
                    raise Violation(f"{built} of the {layer} layer is not a "
                                    "built file")
            print(f"built: {layer} ({os.path.relpath(archive, build_root)})")
            continue
        for built in [archive] + objects:
            if os.path.lexists(built):
                raise Violation(f"the {args.layer} consumer built the "
                                f"{layer} layer above it: {built}")
        places = [absolute("/", place) for place in [
            os.path.join(source, layer), os.path.join(source, "tests", layer),
            target["build"], os.path.join(build_root, "imce_umbrella", layer),
            archive] + objects + target["sources"]]
        for what, found in (("an input of the consumer", inputs),
                            ("a path in its build commands", sorted(paths))):
            for path in found:
                for place in places:
                    if below(path, place):
                        raise Violation(
                            f"building the {args.layer} consumer uses {path} "
                            f"({what}), in {place} of the {layer} layer "
                            "above it")
        print(f"not built: {layer} ({os.path.relpath(archive, build_root)})")
    print(f"consumer of {args.layer}: links only IMCE::{args.layer} and "
          "passed")


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    for option in ("--binary", "--source", "--layer", "--layers", "--ninja"):
        parser.add_argument(option, required=True)
    args = parser.parse_args(argv)
    try:
        judge(args)
    except Violation as error:
        print(f"run_consumer: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
