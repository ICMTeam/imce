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
that build the consumer (ninja -t commands), split into arguments by shell
quoting rules with the shell operators ( ) ; < > | & split off. It
requires:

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
    resolved against the build directory (prefixes: PREFIXES, including "@"
    of a response file and -T of a linker script).

The scan of command arguments is a check of their text only: it does not
expand variables or read response files, scripts or other files, and an
option form that is not in PREFIXES is not decoded.

Prints one line per layer and, on success, "consumer of <layer>: links only
IMCE::<layer> and passed". Exit status 0 on success, 1 on a violation.
"""

import argparse
import glob
import json
import os
import shlex
import subprocess
import sys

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
    source_root = model["paths"]["source"]
    build_root = model["paths"]["build"]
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


def ninja(tool_args, binary, program):
    result = subprocess.run([program, "-C", binary, "-t"] + tool_args,
                            capture_output=True, check=False)
    if result.returncode != 0 or not result.stdout:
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


def command_arguments(command):
    """The arguments of one command line, split by shell quoting rules with
    the shell operators ( ) ; < > | & split off."""
    lexer = shlex.shlex(command, posix=True, punctuation_chars=True)
    lexer.whitespace_split = True
    return list(lexer)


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
    source = os.path.normpath(os.path.abspath(args.source))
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
    paths = set()
    for command in ninja(["commands", "imce_layer_consumer"], binary,
                         args.ninja).split("\n"):
        for argument in command_arguments(command):
            for part in decoded(argument):
                paths.add(absolute(build_root, part))

    for index, layer in enumerate(layers):
        target = targets.get(f"imce_{layer}")
        if target is None or target["type"] != "STATIC_LIBRARY":
            raise Violation(f"imce_{layer} is not a static library target")
        archive = target["artifact"]
        objects = archive_objects(
            ninja(["query", query_node(archive, build_root)], binary,
                  args.ninja), build_root)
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
        places = [os.path.join(source, layer),
                  os.path.join(source, "tests", layer), target["build"],
                  os.path.join(build_root, "imce_umbrella", layer),
                  archive] + objects + target["sources"]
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
