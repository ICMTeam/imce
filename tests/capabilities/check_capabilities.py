#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Checks docs/capabilities.yaml against PLAN section 3.3 and the tree.

Usage: check_capabilities.py --root <imce-root> [--files-from <list>]

The manifest lists every capability of the table in docs/PLAN.md section
3.3 ("Capability scope"). The check fails when

- an entry is malformed: unknown or missing keys, a duplicate id, a gate
  the table does not have, an `item` that is not verbatim text of its
  gate's row, a tier other than library or engine, dimensions other than a
  sorted subset of 1 to 3, unknown scalar types, backends without `cpu`,
  providers outside ADR 0016 or a device provider without the `cuda`
  backend, an owner that is no context; backends other than the rule
  below;
- a `tests` path is not canonical, does not lie in its owner's outputs, or
  lies in a later node's output nested inside them; two entries of one
  owner name overlapping `tests` paths; `tests` is empty although the
  owner's outputs name a directory;
- a word of a gate's row lies inside no single occurrence of one entry's
  `item` (the connectives "and" and "then" excepted): a capability of the
  plan is unlisted;
- a context that builds a module (`modules` in its manifest) owns no
  entry;
- a test source of a context lies in no `tests` path of an entry that the
  context owns: an implemented capability is unlisted;
- an entry whose owner's lifecycle status is `glued` names a `tests` path
  that does not exist or a file that is not a test source of that owner,
  or its `tests` paths hold no test source of that owner: a listed
  capability has no test.

Backends: `cuda` is listed exactly when the owner's acceptance names a
device, CUDA, a GPU, a memory space or a CUDA library (cuBLAS, cuSOLVER,
cuSPARSE, cuFFT), and `openmp` exactly when it names OpenMP. The entry of
the capability manifest itself is exempt: its acceptance names those
libraries as providers to decide, not as targets.

A test source is a file named `test_*.py`, `*_test.py`, `*_test.cc`,
`*_test.cpp`, `*_test.cu`, `*.test.js`, `*.test.ts` or `*.test.mjs`, or a
`CMakeLists.txt` inside a directory named `tests` that invokes the command
`add_test` at its top level, read by `cmake_commands` (not in a comment, a
string or another command's arguments); such a file using CMake outside the
subset that function reads exactly fails the check; paths with a `fixtures` segment are data of a test,
not tests. A file belongs to the context with the longest output path that
equals it or contains it (docs/OS.md, "Ownership of outputs"). Which
assertions of a test source exercise which capability is not judged: the
manifest's assignment of test paths to capabilities is the inventory, and
the check holds the tree to it.

An entry may have empty `tests` only when its owner's outputs name files
alone (every existing output path is a file and every other one has a
file extension): such a capability is a document or record, established by
its owner's evidence rather than by a test source.

The file list is Git's (tracked, and new files not ignored) unless
--files-from names a file with one repository path per line.
"""

from __future__ import annotations

import argparse
import re
import subprocess
import sys
from pathlib import Path

import yaml

PLAN_ANCHOR = "docs/PLAN.md#33-capability-scope"
KEYS = {"id", "gate", "item", "tier", "dimensions", "scalars", "backends", "owner", "tests"}
OPTIONAL = {"providers"}
TIERS = {"library", "engine"}
SCALARS = ["double", "float", "complex-double", "complex-float", "integer"]
BACKENDS = ["cpu", "openmp", "cuda"]
PROVIDERS = {"lapack": False, "fftw": False, "hdf5": False,
             "cublas": True, "cusolver": True, "cusparse": True, "cufft": True}
CONNECTIVES = {"and", "then"}
DEVICE = re.compile(r"\b(device|devices|CUDA|GPU|cuBLAS|cuSOLVER|cuSPARSE|cuFFT)\b|memory space",
                    re.IGNORECASE)
OPENMP = re.compile(r"\bOpenMP\b")
BACKEND_EXEMPT = {"process.capability-manifest"}
CMAKE_BRACKET_OPEN = re.compile(r"\[(=*)\[")
CMAKE_INVOCATION = re.compile(r"([A-Za-z_][A-Za-z0-9_]*)[ \t]*\(")
TEST_NAME = re.compile(r"(^test_.*\.py$)|(_test\.(py|cc|cpp|cu)$)|(\.test\.(js|ts|mjs)$)")


def plan_rows(text: str) -> dict[str, str]:
    """Gate -> capability cell of the table in section 3.3."""
    lines = text.splitlines()
    try:
        start = lines.index("### 3.3 Capability scope")
    except ValueError as exc:
        raise SystemExit("docs/PLAN.md: no heading '### 3.3 Capability scope'") from exc
    rows: dict[str, str] = {}
    in_table = False
    for line in lines[start + 1:]:
        if line.startswith("#"):
            break
        if line.startswith("|"):
            in_table = True
            cells = [c.strip() for c in line.strip().strip("|").split("|")]
            if len(cells) == 3 and re.fullmatch(r"M[0-9]+", cells[0]):
                if cells[0] in rows:
                    raise SystemExit(f"docs/PLAN.md: gate {cells[0]} twice in section 3.3")
                rows[cells[0]] = cells[2]
        elif in_table:
            break
    if not rows:
        raise SystemExit("docs/PLAN.md: section 3.3 has no capability table")
    return rows


def list_files(root: Path, files_from: str | None) -> list[str]:
    if files_from:
        return [l for l in Path(files_from).read_text(encoding="utf-8").splitlines() if l]
    out = subprocess.run(["git", "-C", str(root), "ls-files", "-z", "--cached", "--others",
                          "--exclude-standard"], capture_output=True, check=True).stdout
    # The working tree is what a result is about: an indexed file deleted without
    # staging the deletion is absent.
    return sorted({p for p in out.decode("utf-8").split("\0") if p and (root / p).is_file()})


class CMakeUnsupported(ValueError):
    """A CMake construct outside the subset that cmake_commands reads."""


def cmake_commands(text: str) -> list[str]:
    """Names of the top-level command invocations of a CMake file, in order.

    Reads a subset of cmake-language(7) exactly and refuses (CMakeUnsupported)
    everything else, so a file is either read as CMake reads it or fails the
    check. The subset: characters tab, line feed and printable ASCII (a CR only
    before LF, removed); at the top level spaces, tabs, line endings, line
    comments and invocations ``identifier [ \t]* (``; inside the parentheses
    separators, nested parentheses, escape sequences (backslash and the next
    character), quoted arguments with escapes, line comments and other
    characters of unquoted arguments. Refused: bracket comments, bracket
    arguments and any '[' '='* '[' outside a quoted argument or line comment,
    make-style references '$(' outside a quoted argument, an unterminated
    quoted argument or invocation, and anything else at the top level. So a
    name inside a comment, a string or another command's arguments is not an
    invocation.
    """
    if "\r" in text.replace("\r\n", ""):
        raise CMakeUnsupported("a carriage return not followed by a line feed")
    text = text.replace("\r\n", "\n")
    bad = next((c for c in text if c not in "\t\n" and not " " <= c <= "~"), None)
    if bad is not None:
        raise CMakeUnsupported(f"character U+{ord(bad):04X} outside tab, line feed and printable ASCII")
    commands: list[str] = []
    i, n = 0, len(text)

    def comment(i: int) -> int:  # text[i] == '#'; returns the index of the line end
        if CMAKE_BRACKET_OPEN.match(text, i + 1):
            raise CMakeUnsupported("a bracket comment")
        end = text.find("\n", i)
        return n if end < 0 else end

    while i < n:
        c = text[i]
        if c in " \t\n":
            i += 1
        elif c == "#":
            i = comment(i)
        elif m := CMAKE_INVOCATION.match(text, i):
            commands.append(m.group(1))
            i, depth = m.end(), 1
            while depth:
                if i >= n:
                    raise CMakeUnsupported(f"an unterminated invocation of {m.group(1)}")
                c = text[i]
                if c == "(":
                    i, depth = i + 1, depth + 1
                elif c == ")":
                    i, depth = i + 1, depth - 1
                elif c == "#":
                    i = comment(i)
                elif c == "\\":
                    i += 2
                elif c == '"':
                    i += 1
                    while i < n and text[i] != '"':
                        i += 2 if text[i] == "\\" else 1
                    if i >= n:
                        raise CMakeUnsupported("an unterminated quoted argument")
                    i += 1
                elif c == "[" and CMAKE_BRACKET_OPEN.match(text, i):
                    raise CMakeUnsupported("a bracket argument or '[' '='* '[' in an argument")
                elif c == "$" and text.startswith("$(", i):
                    raise CMakeUnsupported("a make-style reference '$('")
                else:
                    i += 1
        else:
            raise CMakeUnsupported(f"{c!r} at the top level")
    return commands


def is_test_source(root: Path, path: str) -> bool:
    parts = path.split("/")
    if "fixtures" in parts[:-1]:
        return False
    if TEST_NAME.search(parts[-1]):
        return True
    if parts[-1] == "CMakeLists.txt" and "tests" in parts[:-1]:
        f = root / path
        if not f.is_file():
            return False
        with f.open(encoding="utf-8", errors="replace", newline="") as fh:
            text = fh.read()
        return any(c.lower() == "add_test" for c in cmake_commands(text))
    return False


def inside(path: str, outer: str) -> bool:
    return path == outer or path.startswith(outer + "/")


def canonical(path: object) -> bool:
    return isinstance(path, str) and bool(path) and not path.startswith("/") \
        and not path.endswith("/") and "//" not in path \
        and all(seg not in (".", "..") for seg in path.split("/"))


def owner_of(path: str, outputs: list[tuple[str, str]]) -> str | None:
    best, best_len = None, -1
    for out, ctx in outputs:
        if inside(path, out) and len(out) > best_len:
            best, best_len = ctx, len(out)
    return best


def files_only(root: Path, paths: list[str]) -> bool:
    """True when every output path is a file: existing ones are regular files,
    missing ones have a file extension (or are dot files)."""
    for p in paths:
        f = root / p
        if f.is_symlink():
            return False
        if f.exists():
            if not f.is_file():
                return False
        elif "." not in p.rsplit("/", 1)[-1]:
            return False
    return True


def check(root: Path, files: list[str]) -> tuple[list[str], dict[str, int]]:
    failures: list[str] = []
    rows = plan_rows((root / "docs/PLAN.md").read_text(encoding="utf-8"))
    contexts: dict[str, dict] = {}
    for f in sorted((root / "research/contexts").glob("CTX-*.yaml")):
        data = yaml.safe_load(f.read_text(encoding="utf-8"))
        contexts[data["id"]] = data
    status: dict[str, str] = {}
    for c in contexts:
        lf = root / "research/lifecycle" / f"{c}.yaml"
        status[c] = (yaml.safe_load(lf.read_text(encoding="utf-8")) or {}).get("status", "planned") \
            if lf.is_file() else "planned"
    out_paths = {c: (d.get("outputs") or {}).get("paths", []) or [] for c, d in contexts.items()}
    outputs = [(p, c) for c, ps in out_paths.items() for p in ps]
    manifest = yaml.safe_load((root / "docs/capabilities.yaml").read_text(encoding="utf-8"))
    if not isinstance(manifest, dict) or set(manifest) != {"plan", "capabilities"}:
        return ["docs/capabilities.yaml: top level must have exactly 'plan' and 'capabilities'"], {}
    if manifest["plan"] != PLAN_ANCHOR:
        failures.append(f"docs/capabilities.yaml: plan must be {PLAN_ANCHOR}")
    entries = manifest["capabilities"]
    if not isinstance(entries, list) or not entries:
        return failures + ["docs/capabilities.yaml: capabilities must be a non-empty list"], {}

    seen: set[str] = set()
    owners: set[str] = set()
    spans: dict[str, list[tuple[int, int]]] = {gate: [] for gate in rows}
    valid: list[dict] = []
    for n, e in enumerate(entries):
        where = f"capability {n + 1}"
        if not isinstance(e, dict):
            failures.append(f"{where}: not a mapping")
            continue
        where = f"capability {e.get('id', n + 1)}"
        keys = set(e)
        if not KEYS <= keys or not keys <= KEYS | OPTIONAL:
            failures.append(f"{where}: keys must be {sorted(KEYS)} and optionally {sorted(OPTIONAL)}")
            continue
        cid = e["id"]
        if not isinstance(cid, str) or not re.fullmatch(r"[a-z0-9]+(\.[a-z0-9-]+)+", cid):
            failures.append(f"{where}: id must be dotted lower-case words")
        elif cid in seen:
            failures.append(f"{where}: duplicate id")
        seen.add(str(cid))
        gate, item = e["gate"], e["item"]
        if gate not in rows:
            failures.append(f"{where}: gate {gate} is not a row of PLAN section 3.3")
        elif not isinstance(item, str) or not item.strip() or item not in rows[gate]:
            failures.append(f"{where}: item is not verbatim text of the {gate} row")
        else:
            spans[gate] += [(m.start(), m.end()) for m in re.finditer(re.escape(item), rows[gate])]
        if e["tier"] not in TIERS:
            failures.append(f"{where}: tier must be library or engine")
        dims = e["dimensions"]
        if not isinstance(dims, list) or any(type(d) is not int or d not in (1, 2, 3) for d in dims) \
                or dims != sorted(set(dims)):
            failures.append(f"{where}: dimensions must be a sorted subset of [1, 2, 3]")
        sc = e["scalars"]
        if not isinstance(sc, list) or any(s not in SCALARS for s in sc) \
                or sc != [s for s in SCALARS if s in sc]:
            failures.append(f"{where}: scalars must be a subset of {SCALARS} in that order")
        be = e["backends"]
        if not isinstance(be, list) or "cpu" not in be or any(b not in BACKENDS for b in be) \
                or be != [b for b in BACKENDS if b in be]:
            failures.append(f"{where}: backends must include cpu and be a subset of {BACKENDS} "
                            "in that order")
        pv = e.get("providers", [])
        if not isinstance(pv, list) or any(p not in PROVIDERS for p in pv) or len(set(pv)) != len(pv):
            failures.append(f"{where}: providers must be distinct names of {sorted(PROVIDERS)}")
        elif any(PROVIDERS[p] for p in pv) and (not isinstance(be, list) or "cuda" not in be):
            failures.append(f"{where}: a device provider needs the cuda backend")
        owner = e["owner"]
        if owner not in contexts:
            failures.append(f"{where}: owner {owner} is not a context")
            continue
        owners.add(owner)
        if isinstance(be, list) and cid not in BACKEND_EXEMPT:
            text = " ".join(str(a.get("text", "")) for a in contexts[owner].get("acceptance") or [])
            for name, pattern in (("cuda", DEVICE), ("openmp", OPENMP)):
                if bool(pattern.search(text)) != (name in be):
                    failures.append(f"{where}: backend {name} must be listed exactly when "
                                    f"{owner}'s acceptance names it")
        tests = e["tests"]
        if not isinstance(tests, list) or any(not canonical(t) for t in tests) \
                or len(set(map(str, tests))) != len(tests):
            failures.append(f"{where}: tests must be distinct canonical repository paths")
            continue
        for t in tests:
            if owner_of(t, outputs) != owner:
                failures.append(f"{where}: tests path {t} is not in {owner}'s own outputs")
        if not tests and not files_only(root, out_paths[owner]):
            failures.append(f"{where}: tests is empty although {owner}'s outputs name a directory")
        valid.append(e)

    for gate, cell in rows.items():
        for m in re.finditer(r"\w+", cell):
            if m.group(0).lower() in CONNECTIVES:
                continue
            if not any(a <= m.start() and m.end() <= b for a, b in spans[gate]):
                failures.append(f"PLAN {gate}: '{m.group(0)}' at {m.start()} is in no entry's item")

    for c, data in sorted(contexts.items()):
        if data.get("modules") and c not in owners:
            failures.append(f"{c}: builds {', '.join(data['modules'])} but owns no capability")

    by_owner: dict[str, list[dict]] = {}
    for e in valid:
        by_owner.setdefault(e["owner"], []).append(e)
    for owner, es in by_owner.items():
        for i, a in enumerate(es):
            for b in es[i + 1:]:
                for p in a["tests"]:
                    for q in b["tests"]:
                        if inside(p, q) or inside(q, p):
                            failures.append(f"capabilities {a['id']} and {b['id']}: tests paths "
                                            f"{p} and {q} overlap")

    present_files = set(files)
    present_dirs = {"/".join(f.split("/")[:i]) for f in files for i in range(1, f.count("/") + 1)}
    sources: dict[str, list[str]] = {}
    for path in files:
        try:
            if not is_test_source(root, path):
                continue
        except CMakeUnsupported as exc:
            failures.append(f"{path}: {exc}, outside the subset of CMake the check reads")
            continue
        owner = owner_of(path, outputs)
        if owner is None:
            failures.append(f"{path}: test source outside every context's outputs")
            continue
        sources.setdefault(owner, []).append(path)
        if not any(inside(path, t) for e in by_owner.get(owner, []) for t in e["tests"]):
            failures.append(f"{path}: test of {owner} in no tests path of a capability it owns "
                            "(unlisted)")
    tested: dict[str, int] = {}
    for e in valid:
        mine = [p for p in sources.get(e["owner"], []) if any(inside(p, t) for t in e["tests"])]
        tested[e["id"]] = len(mine)
        if status.get(e["owner"]) != "glued":
            continue
        for t in e["tests"]:
            if t in present_files:
                if t not in mine:
                    failures.append(f"capability {e['id']}: tests file {t} is not a test source "
                                    f"of {e['owner']}")
            elif t not in present_dirs:
                failures.append(f"capability {e['id']}: {e['owner']} is glued but its tests path "
                                f"{t} does not exist")
        if e["tests"] and not mine:
            failures.append(f"capability {e['id']}: {e['owner']} is glued but no test source "
                            "lies in its tests paths")
    return failures, tested


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--root", required=True)
    parser.add_argument("--files-from")
    args = parser.parse_args()
    root = Path(args.root).resolve()
    failures, tested = check(root, list_files(root, args.files_from))
    for f in failures:
        print(f"FAIL {f}")
    if failures:
        print(f"{len(failures)} failure(s)")
        return 1
    manifest = yaml.safe_load((root / "docs/capabilities.yaml").read_text(encoding="utf-8"))
    n = len(manifest["capabilities"])
    owners = {e["owner"] for e in manifest["capabilities"]}
    with_tests = sorted(c for c, k in tested.items() if k)
    print(f"OK: {n} capabilities, {len(owners)} owners; {len(with_tests)} capabilities have "
          f"{sum(tested.values())} test sources: {', '.join(with_tests)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
