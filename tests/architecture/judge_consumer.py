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
    outputs (each reply must have exactly the line grammar Ninja prints for
    plain names) and every path of Ninja's deps log, .ninja_deps, read in
    its length-delimited, checksummed binary format (version 4);
  * any validation (a "validations" or "validation for" section in those
    query replies), naming the node and the validation;
  * in the manifest (build.ninja and the files it includes or loads with
    subninja, each named plainly and each file, by its identity, loaded
    once), read by a strict line
    grammar (MANIFEST_LINE: a comment, a keyword followed by a blank, a
    file-scope binding "name =", or a binding "  name =" indented by two
    blanks), so every keyword and binding name is read from one line as
    written: any other line, a carriage return or a "$" line continuation
    (naming the file and line),
    any dyndep binding, a depfile, deps or builddir binding at file scope,
    a depfile or deps binding on a build statement, a rule named phony or
    defined twice, and a rule used by an edge that binds depfile without
    exactly "deps = gcc" or "deps = msvc" (whose depfile Ninja would read
    without logging it).
    The consumers of this repository use none of these, and Ninja's
    inputs and commands tools do not follow dyndep files or depfiles;
  * two names of one path in the normal absolute form (distinct Ninja
    nodes), and a dependency that the deps log records for the consumer,
    any input of it or another output of an edge producing one of them
    (same rule and inputs in ninja -t query) that is an output of the graph
    but not an input of the consumer, all compared in the normal absolute
    form (a
    generated file found only through the deps log, whose command the judge
    would not read, or the consumer itself). The dependencies the deps log
    records for the consumer and its inputs are judged with its inputs in
    the check of the layers above; the layers it needs are judged on its
    inputs alone.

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
import struct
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


def query_reply(text):
    """The nodes of a ninja -t query reply of plain names, read by the
    reply's line grammar: a list of (node, rule or None, [input names]),
    plus every name it holds. A validation is refused, naming the node and
    the validation."""
    nodes, names, node, section = [], [], None, None
    for line in text.split("\n"):
        if not line:
            continue
        if line.endswith(":") and not line.startswith(" "):
            node = plain(line[:-1], "a queried node")
            nodes.append([node, None, []])
            names.append(node)
            section = None
        elif node and re.fullmatch("  input: " + RULE, line):
            nodes[-1][1] = line[len("  input: "):]
            section = "input"
        elif node and line == "  outputs:":
            section = "output"
        elif node and line in ("  validations:", "  validation for:"):
            section = line.strip()
        elif node and section and line.startswith("    "):
            item = line[4:]
            if section == "input":
                for marker in ("|| ", "| "):
                    if item.startswith(marker):
                        item = item[len(marker):]
                        break
                nodes[-1][2].append(plain(item, "an input of a queried node"))
            elif section == "output":
                names.append(plain(item, "an output of a queried node"))
            elif section == "validations:":
                raise Violation(f"refused: the Ninja graph node {node!r} has "
                                f"the validation {item!r}")
            else:
                raise Violation(f"refused: the Ninja graph node {node!r} is "
                                f"a validation for {item!r}")
            names.append(item)
        else:
            raise Violation(f"refused: the ninja -t query line {line!r} is "
                            "not one Ninja prints for plain names")
    return nodes, names


DEPS_SIGNATURE = b"# ninjadeps\n"


def deps_log(path):
    """The records of Ninja's binary deps log (version 4), read by its
    length-delimited, checksummed format rather than from ninja -t deps
    text: (target -> [dependencies], the last record of a target winning;
    every path of the log, superseded records' included). Every name must
    be plain."""
    if not os.path.exists(path):
        return {}, []
    with open(path, "rb") as handle:
        data = handle.read()
    if data[:len(DEPS_SIGNATURE) + 4] != DEPS_SIGNATURE + struct.pack(
            "<i", 4):
        raise Violation(f"refused: {path} is not a version 4 Ninja deps log")
    names, records, at = [], {}, len(DEPS_SIGNATURE) + 4
    while at < len(data):
        if at + 4 > len(data):
            raise Violation(f"refused: {path} ends inside a record header")
        (size,) = struct.unpack_from("<I", data, at)
        is_deps, size = size >> 31, size & 0x7FFFFFFF
        body = data[at + 4:at + 4 + size]
        at += 4 + size
        if len(body) != size or size % 4 or size < 4:
            raise Violation(f"refused: {path} has a truncated record")
        if is_deps:
            if size < 12:
                raise Violation(f"refused: {path} has a short deps record")
            ids = struct.unpack_from(f"<i8x{size // 4 - 3}i", body)
            if not all(0 <= i < len(names) for i in ids):
                raise Violation(f"refused: {path} has a deps record naming "
                                "an unknown path")
            records[names[ids[0]]] = [names[i] for i in ids[1:]]
        else:
            raw, (checksum,) = body[:-4], struct.unpack_from("<I", body,
                                                              size - 4)
            # At most three NUL bytes pad a path to a multiple of four.
            for _ in range(3):
                if raw.endswith(b"\0"):
                    raw = raw[:-1]
            if b"\0" in raw or checksum != (~len(names)) & 0xFFFFFFFF:
                raise Violation(f"refused: {path} has a path record with a "
                                "NUL byte beyond its padding or a wrong "
                                "checksum")
            name = raw.decode("utf-8", errors="surrogateescape")
            names.append(plain(name, "a path in the deps log"))
    return records, names


MANIFEST_LINE = re.compile(
    r"#.*|(?:rule|build|pool|default|include|subninja) .*"
    r"|[A-Za-z0-9_.-]+ =(?: .*)?|  [A-Za-z0-9_.-]+ =(?: .*)?")


def manifest_blocks(binary):
    """build.ninja and every file it includes or loads with subninja (each
    named plainly, each loaded once), as (file, statement line, [binding
    lines]) blocks, read by a strict line grammar (MANIFEST_LINE): a
    comment, a keyword followed by a blank, a file-scope binding "name =",
    or a binding "  name =" indented by two blanks. Anything else, a
    carriage return and a "$" line continuation are refused, so every
    keyword and binding name is read from one line as written."""
    blocks, loaded, todo = [], {}, ["build.ninja"]
    while todo:
        name = todo.pop()
        with open(os.path.join(binary, name), "rb") as handle:
            status = os.fstat(handle.fileno())
            identity = (status.st_dev, status.st_ino)
            if identity in loaded:
                raise Violation(f"refused: the manifest loads the same file "
                                f"twice, as {loaded[identity]} and {name}")
            loaded[identity] = name
            text = handle.read().decode("utf-8", errors="surrogateescape")
        for number, line in enumerate(text.split("\n"), 1):
            if "\r" in line:
                raise Violation(f"refused: {name}:{number} {line!r} holds a "
                                "carriage return")
            # An odd run of "$" before the newline continues the line ("$$"
            # is an escaped "$").
            if re.search(r"(?<!\$)(?:\$\$)*\$\Z", line):
                raise Violation(f"refused: {name}:{number} {line!r} ends in "
                                "a '$' line continuation")
            if not line or line.startswith("#"):
                continue
            if not MANIFEST_LINE.fullmatch(line):
                raise Violation(f"refused: {name}:{number} {line!r} is not "
                                "a manifest line the judge reads")
            if line.startswith("  "):
                if not blocks or blocks[-1][0] != name:
                    raise Violation(f"refused: {name}:{number} {line!r} is "
                                    "indented outside a statement")
                blocks[-1][2].append(line[2:])
                continue
            blocks.append((name, line, []))
            keyword = line.split(" ", 1)[0]
            if keyword in ("include", "subninja"):
                todo.append(plain(line.split(" ", 1)[1],
                                  f"a file included in {name}"))
    return blocks


def binding_name(line):
    match = re.match(r"([A-Za-z0-9_.-]+)[ ]*=", line)
    return match.group(1) if match else None


def refuse_manifest(binary, rules_used):
    """Refuses, in the manifest: any dyndep binding; a depfile, deps or
    builddir binding at file scope; a depfile or deps binding on a build
    statement; a rule used by an edge that binds depfile without deps =
    gcc or msvc (Ninja would read that depfile without logging it); a rule
    named phony or defined twice."""
    rules = {}
    for name, line, bindings in manifest_blocks(binary):
        keyword = line.split(" ", 1)[0]
        top = binding_name(line)
        if top in ("dyndep", "depfile", "deps", "builddir"):
            raise Violation(f"refused: {name} binds {top} at file scope "
                            f"({line!r})")
        for binding in bindings:
            key = binding_name(binding)
            if key == "dyndep" or (key in ("depfile", "deps")
                                   and keyword == "build"):
                raise Violation(f"refused: {name} binds {key} on the "
                                f"statement {line!r} ({binding!r})")
        if keyword == "rule":
            rule = line[len("rule "):]
            if not re.fullmatch(RULE, rule) or rule == "phony":
                raise Violation(f"refused: {name} defines the rule {rule!r}")
            if rule in rules:
                raise Violation(f"refused: the rule {rule!r} is defined "
                                "twice")
            rules[rule] = {binding_name(b): b for b in bindings}
    for rule in sorted(rules_used - {"phony"}):
        bindings = rules.get(rule)
        if bindings is None:
            raise Violation(f"refused: the rule {rule!r} of an edge is not "
                            "defined in the manifest the judge reads")
        if "depfile" in bindings and bindings.get("deps") not in (
                "deps = gcc", "deps = msvc"):
            raise Violation(f"refused: the rule {rule!r} binds depfile "
                            "without exactly 'deps = gcc' or 'deps = msvc' "
                            f"({bindings.get('deps')!r})")


class Graph:
    """The Ninja graph, every name plain: every output (ninja -t targets
    all), every input of an output (ninja -t inputs), every node in the
    query replies of all outputs (a validation refused) and every record of
    the deps log (.ninja_deps, read in its binary format); the manifest
    checks of refuse_manifest. Two names of one path in the normal absolute
    form (distinct Ninja nodes) are refused."""

    def __init__(self, binary, program):
        self.outputs = graph_outputs(binary, program)
        self.names = list(self.outputs)
        self.names += [plain(name, "an input of an output") for name in ninja(
            ["inputs", "-E", "-0", "--"] + self.outputs, binary, program,
            empty=True).split("\0") if name]
        nodes, names = query_reply(ninja(["query"] + self.outputs, binary,
                                         program))
        self.names += names
        refuse_manifest(binary, {rule for _, rule, _ in nodes if rule})
        self.signature = {node: (rule, tuple(inputs))
                          for node, rule, inputs in nodes}
        self.deps, paths = deps_log(os.path.join(binary, ".ninja_deps"))
        self.names += paths
        spellings = {}
        for name in set(self.names):
            spellings.setdefault(absolute(binary, name), set()).add(name)
        for path, names in sorted(spellings.items()):
            if len(names) > 1:
                raise Violation(f"refused: the Ninja graph names {path} as "
                                f"the distinct nodes {sorted(names)!r}")


def consumer_inputs(graph, binary, program, target, build_root):
    """The inputs of target (ninja -t inputs) and the dependencies the deps
    log records for target, every input and every output of an edge that
    produces one of them (an output whose ninja -t query reply shows the
    same rule and inputs), all in the normal absolute form; a recorded
    dependency that is an output of the graph but not an input of target
    (a generated file found only through the deps log, whose command the
    judge would not read, or target itself) is refused. Graph refuses two
    spellings of one path, so the absolute form names one node."""
    chain_inputs = [line for line in ninja(
        ["inputs", "-E", "-0", "--", target], binary, program,
        empty=True).split("\0") if line]
    inputs = [absolute(build_root, name) for name in chain_inputs]
    outputs = {absolute(build_root, name) for name in graph.outputs}
    chain = [target] + chain_inputs
    edges = {graph.signature[node] for node in chain
             if node in graph.signature}
    lookup = set(chain) | {node for node, signature in
                           graph.signature.items() if signature in edges}
    discovered = []
    for node in sorted(lookup):
        for item in graph.deps.get(node, []):
            item = absolute(build_root, item)
            if item in outputs and item not in inputs:
                raise Violation(f"refused: the deps log records {item!r}, an "
                                f"output of the graph, for {node!r}, but it is "
                                "not an input of the consumer whose command "
                                "the judge reads")
            discovered.append(item)
    return inputs, discovered


def graph_names(binary, program):
    """Every node name of the Ninja graph, each plain (see Graph)."""
    return Graph(binary, program).names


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

    graph = Graph(binary, args.ninja)
    inputs, logged = consumer_inputs(graph, binary, args.ninja,
                                     "imce_layer_consumer", build_root)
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
                            ("a dependency the deps log records for it",
                             logged),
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
