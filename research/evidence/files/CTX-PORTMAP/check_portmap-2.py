#!/usr/bin/env python3
"""Checks docs/port-map.md and NOTICE against the pinned reference repositories.

Usage: check_portmap_v2.py <imce-root> <refs-root> <out.json>

Expected values come from docs/architecture/modules.csv, docs/references.lock,
the fixed source classification below and the Git objects of the reference
repositories at their pinned commits, never from the port map itself.

The documents and the copy scan are read from the Git objects of IMCE's HEAD;
the check refuses to run while the working tree differs from HEAD, so the
recorded commit identifies every byte that was checked. The JSON output lists
the commit and a manifest of the scanned blobs.

Mutants of the port map, NOTICE and the scanned tree are checked too: each
must be refused for a reason the unaltered input does not have. Exit 0 only if every check passes and every mutant is
refused.
"""
import collections
import csv
import hashlib
import io
import json
import pathlib
import re
import subprocess
import sys

DECISIONS = {"port", "rewrite", "drop"}
# Fixed classification of the pinned sources (the specification of A3),
# independent of the documents under test.
CLEARED = {"asc-cpp", "asc-cmake", "asc-os", "MdeMat"}
NOT_CLEARED = {"MdeCpp"}
PERMISSIVE = {"Apache-2.0", "MIT"}
MDE_TEAM = "Copyright (C) 2025, MdeCpp team."
MDE_XMU = "Copyright (C) 2025, Xiamen University, School of Mathematical Sciences."
CODE_RE = re.compile(r"(\.(h|cc|cpp|cu|cuh|hpp|cmake|mk|py|in|ini)|(^|/)CMakeLists\.txt|(^|/)Makefile)$")
C_LIKE_RE = re.compile(r"\.(h|cc|cpp|cu|cuh|hpp)$")
MIN_LEN = 40


def git(repo, *args, binary=False):
    out = subprocess.run(["git", "-C", str(repo), *args], capture_output=True, check=True).stdout
    return out if binary else out.decode("utf-8", "replace")


def exists_at(repo, commit, path):
    return subprocess.run(["git", "-C", str(repo), "cat-file", "-e", f"{commit}:{path}"],
                          capture_output=True).returncode == 0


def read_lock(text):
    pins = {}
    for line in text.splitlines():
        if line.strip() and not line.startswith("#"):
            name, url, commit = line.split()
            pins[name] = (url, commit)
    return pins


def baseline_modules(text):
    return [r["id"] for r in csv.DictReader(io.StringIO(text)) if r["tier"] == "baseline"]


def licence_of(text):
    head = text[:400]
    if "GNU GENERAL PUBLIC LICENSE" in head and "Version 3" in head:
        return "GPL-3.0"
    if "Apache License" in head and "Version 2.0" in head:
        return "Apache-2.0"
    if head.startswith("MIT License"):
        return "MIT"
    return "unknown"


def section(doc, heading):
    """Text from the line '## <heading>' to the next '## ' heading."""
    m = re.search(r"^## " + re.escape(heading) + r"\n(.*?)(?=^## |\Z)", doc, re.S | re.M)
    return m.group(1) if m else None


def table_rows(text):
    """Heading and body rows of the first Markdown table in text, as lists of cells."""
    lines = [l for l in text.splitlines() if l.startswith("|")]
    if len(lines) < 2:
        return None, []
    split = lambda l: [c.strip() for c in l.strip().strip("|").split("|")]
    return split(lines[0]), [split(l) for l in lines[2:]]


def parse_cell(cell):
    """'port: `a`, `b`; drop: `c`' -> [('port', ['a','b']), ('drop', ['c'])]; 'none' -> []."""
    if cell == "none":
        return []
    entries = []
    for seg in cell.split("; "):
        m = re.fullmatch(r"(port|rewrite|drop): (`[^`]+`(?:, `[^`]+`)*)", seg)
        if not m:
            raise ValueError(f"malformed cell segment: {seg!r}")
        entries.append((m.group(1), re.findall(r"`([^`]+)`", m.group(2))))
    return entries


def check_docs(docs, refs, failures):
    """docs: dict of path -> text for the IMCE files the check reads."""
    portmap, notice = docs["docs/port-map.md"], docs["NOTICE"]
    pins = read_lock(docs["docs/references.lock"])
    modules = baseline_modules(docs["docs/architecture/modules.csv"])
    if set(pins) != CLEARED | NOT_CLEARED:
        failures.append(f"lock: sources {sorted(pins)} != classified {sorted(CLEARED | NOT_CLEARED)}")
        return
    licences = {}
    for name, (_, commit) in pins.items():
        raw = git(refs / name, "show", f"{commit}:LICENSE", binary=True)
        licences[name] = (licence_of(raw.decode("utf-8", "replace")), hashlib.sha256(raw).hexdigest())
    for name in CLEARED:
        if licences[name][0] not in PERMISSIVE:
            failures.append(f"spec: {name} classified cleared but its licence is {licences[name][0]}")

    # Section 2: the sources table.
    sec2 = section(portmap, "2. Sources")
    if sec2 is None:
        failures.append("sources: section 2 missing")
        return
    head, rows = table_rows(sec2)
    if head != ["Source", "Commit", "Licence at the commit", "SHA-256 of `LICENSE`", "Copying"]:
        failures.append(f"sources: unexpected heading {head}")
    names = collections.Counter()
    for row in rows:
        if len(row) != 5:
            failures.append(f"sources: malformed row {row}")
            continue
        name, commit, lic, sha, copying = row
        names[name] += 1
        if name not in pins:
            failures.append(f"sources: {name} not in references.lock")
            continue
        if commit != f"`{pins[name][1]}`":
            failures.append(f"sources: {name} commit differs from lock")
        if lic != licences[name][0]:
            failures.append(f"sources: {name} licence {lic} != {licences[name][0]}")
        if sha != f"`{licences[name][1]}`":
            failures.append(f"sources: {name} LICENSE hash mismatch")
        expected = "cleared" if name in CLEARED else "not cleared"
        if not (copying == expected or copying.startswith(expected + ",")):
            failures.append(f"sources: {name} copying {copying!r}, expected {expected}")
    if names != collections.Counter(pins.keys()):
        failures.append(f"sources: table names {dict(names)} != one row per pinned source")

    # Section 4: the port map, every body row of the table under the heading.
    asc_pin, mde_pin = pins["asc-cpp"][1], pins["MdeCpp"][1]
    sec4 = section(portmap, "4. Port map")
    if sec4 is None:
        failures.append("map: section 4 missing")
        return
    head, rows = table_rows(sec4)
    if head != ["Module", "Decision", f"asc-cpp at `{asc_pin}`", f"MdeCpp at `{mde_pin}`", "Notes"]:
        failures.append(f"map: heading {head} does not name the lock commits")
    seen = collections.Counter()
    port_sources = set()
    for row in rows:
        if len(row) != 5 or not re.fullmatch(r"`[^`]+`", row[0]):
            failures.append(f"map: malformed row {row[:2]}")
            continue
        mod, decision, asc_cell, mde_cell, _ = row
        mod = mod.strip("`")
        seen[mod] += 1
        if decision not in DECISIONS:
            failures.append(f"map: {mod} decision {decision!r}")
            continue
        try:
            asc, mde = parse_cell(asc_cell), parse_cell(mde_cell)
        except ValueError as e:
            failures.append(f"map: {mod}: {e}")
            continue
        actions = [a for a, _ in asc + mde]
        expected = "port" if "port" in actions else "rewrite"
        if decision != expected:
            failures.append(f"map: {mod} decision {decision} but entries imply {expected}")
        for repo, pin, entries in (("asc-cpp", asc_pin, asc), ("MdeCpp", mde_pin, mde)):
            for action, paths in entries:
                if action == "port":
                    port_sources.add(repo)
                for p in paths:
                    if not exists_at(refs / repo, pin, p):
                        failures.append(f"map: {mod}: {repo}:{p} absent at pin")
    if seen != collections.Counter(modules):
        failures.append(f"map: modules {sorted(seen.elements())} != baseline {sorted(modules)}")
    for repo in port_sources - CLEARED:
        failures.append(f"map: ports from {repo}, which is not cleared")

    # Section 3: the MdeCpp licence record against the pinned Git objects.
    sec3 = section(portmap, "3. MdeCpp licence status")
    if sec3 is None:
        failures.append("A2: section 3 missing")
        return
    mde = refs / "MdeCpp"
    if licences["MdeCpp"][0] != "GPL-3.0":
        failures.append(f"A2: MdeCpp licence at pin is {licences['MdeCpp'][0]}; record says GPL-3.0")
    status = ("**Status: not established as Apache-2.0. MdeCpp is not a source IMCE may\n"
              "copy from.**")
    if not sec3.startswith("\n" + status):
        failures.append("A2: status sentence missing")
    if f"### Evidence at `{mde_pin}`\n" not in sec3:
        failures.append("A2: evidence heading does not name the lock commit")
    item1 = ("1. `LICENSE` is the GNU General Public License, version 3, 29 June 2007,\n"
             f"   SHA-256 `{licences['MdeCpp'][1]}`.")
    if item1 not in sec3:
        failures.append("A2: item 1 (licence and hash) differs from the pinned LICENSE")
    team = len(git(mde, "grep", "-l", "-F", MDE_TEAM, mde_pin).split())
    xmu = len(git(mde, "grep", "-l", "-F", MDE_XMU, mde_pin).split())
    spdx_run = subprocess.run(["git", "-C", str(mde), "grep", "-l", "SPDX-License-Identifier", mde_pin],
                              capture_output=True, text=True)
    spdx = len(spdx_run.stdout.split())
    item2 = (f"2. {team} files carry the line `{MDE_TEAM}` and {xmu}\n"
             f"   carry `Copyright (C) 2025, Xiamen University, School of Mathematical\n"
             f"   Sciences.`;")
    if item2 not in sec3:
        failures.append(f"A2: item 2 differs from the pin ({team} team, {xmu} Xiamen headers)")
    if spdx != 0 or "No file carries an SPDX identifier." not in sec3:
        failures.append(f"A2: SPDX statement wrong ({spdx} files)")
    readme = git(mde, "show", f"{mde_pin}:README.md")
    if "Yi CAI" not in readme or "Liang PAN" not in readme or \
            "names the team as Yi CAI and Liang PAN" not in sec3:
        failures.append("A2: README team statement")

    # A3: NOTICE section, every entry parsed and compared with the fixed classification.
    m = re.search(r"\nSources cleared for copying\n=+\n(.*?)(?:\n=+\n|\Z)", notice, re.S)
    if not m:
        failures.append("A3: NOTICE section missing")
        return
    body = m.group(1)
    cleared_part, sep, not_cleared_part = body.partition("\nNot cleared:\n")
    if not sep:
        failures.append("A3: no 'Not cleared:' part")
    entry_re = re.compile(r"^(\S+)\n  Source:\s+(\S+)\n  Commit:\s+([0-9a-f]{40})\n  Licence:\s+(\S+)", re.M)

    def entries(part):
        found = collections.Counter()
        parsed = {}
        heads = re.findall(r"^(\S+)\n  Source:", part, re.M)
        for blk in entry_re.finditer(part):
            found[blk.group(1)] += 1
            parsed[blk.group(1)] = blk.groups()[1:]
        if collections.Counter(heads) != found:
            failures.append(f"A3: malformed NOTICE entry among {heads}")
        for k, v in found.items():
            if v > 1:
                failures.append(f"A3: duplicate NOTICE entry {k}")
        return parsed

    listed = entries(cleared_part)
    refused = entries(not_cleared_part)
    if set(listed) != CLEARED:
        failures.append(f"A3: NOTICE cleared {sorted(listed)} != {sorted(CLEARED)}")
    if set(refused) != NOT_CLEARED:
        failures.append(f"A3: NOTICE not-cleared {sorted(refused)} != {sorted(NOT_CLEARED)}")
    for name, (url, commit, lic) in {**listed, **refused}.items():
        if name not in pins:
            failures.append(f"A3: {name} not pinned")
            continue
        if pins[name][0].removesuffix(".git") != url or pins[name][1] != commit:
            failures.append(f"A3: {name} source or commit differs from lock")
        if name in listed and lic != licences[name][0]:
            failures.append(f"A3: {name} licence {lic} != {licences[name][0]}")
    if "MdeMat" in listed and "third_party/ is excluded" not in cleared_part:
        failures.append("A3: MdeMat third_party exclusion missing")
    if "asc-cpp" in listed and "LICENSE.joe-kuo" not in cleared_part:
        failures.append("A3: Joe-Kuo note missing")


def significant(path, line):
    n = re.sub(r"\s+", " ", line).strip()
    if len(n) < MIN_LEN:
        return None
    comment = ("//", "/*", "*") if C_LIKE_RE.search(path) else ("#",)
    return None if n.startswith(comment) else n


def mdecpp_lines(refs, pin):
    lines = set()
    for f in git(refs / "MdeCpp", "ls-tree", "-r", "--name-only", pin).split("\n"):
        if not CODE_RE.search(f):
            continue
        for l in git(refs / "MdeCpp", "show", f"{pin}:{f}").splitlines():
            n = significant(f, l)
            if n:
                lines.add(n)
    return lines


def scan(tree, lines):
    """tree: dict path -> text. Returns (common-line hits, identifier hits)."""
    hits, idents = [], []
    for f, text in sorted(tree.items()):
        for i, l in enumerate(text.splitlines(), 1):
            if re.sub(r"\s+", " ", l).strip() in lines:
                hits.append(f"{f}:{i}")
            if not f.endswith(".md") and re.search(r"\bMDECPP_\w+|\bmdecpp::", l):
                idents.append(f"{f}:{i}")
    return hits, idents


def _move_assess(s):
    row = re.search(r"^\| `engine\.assess` .*\n", s, re.M).group(0)
    return s.replace(row, row.replace("`engine.assess`", "`engine.extra2`")) + "\n" + row


DOC_MUTANTS = [
    ("drop a module row", "docs/port-map.md", lambda s: re.sub(r"^\| `engine\.assess` .*\n", "", s, flags=re.M)),
    ("duplicate a module row", "docs/port-map.md", lambda s: re.sub(r"^(\| `engine\.run` .*\n)", r"\1\1", s, flags=re.M)),
    ("move a row out of section 4, unknown module in its place", "docs/port-map.md", _move_assess),
    ("module name with a dash", "docs/port-map.md", lambda s: s.replace("| `engine.record` |", "| `engine-record` |")),
    ("wrong MdeCpp commit in map heading", "docs/port-map.md", lambda s: s.replace("MdeCpp at `f6294e9079262682ce63ae7ff2d8a643e658bf5d`", "MdeCpp at `" + "0" * 40 + "`")),
    ("port from MdeCpp", "docs/port-map.md", lambda s: s.replace("rewrite: `odeint/explicit.h`", "port: `odeint/explicit.h`", 1)),
    ("nonexistent reference path", "docs/port-map.md", lambda s: s.replace("`include/asc/core/status.h`", "`include/asc/core/state.h`", 1)),
    ("decision inconsistent with entries", "docs/port-map.md", lambda s: s.replace("| `foundation.core` | port |", "| `foundation.core` | rewrite |")),
    ("unknown decision", "docs/port-map.md", lambda s: s.replace("| `engine.select` | rewrite |", "| `engine.select` | new |")),
    ("section 2 claims MdeCpp Apache-2.0", "docs/port-map.md", lambda s: s.replace("| MdeCpp | `f6294e9079262682ce63ae7ff2d8a643e658bf5d` | GPL-3.0 |", "| MdeCpp | `f6294e9079262682ce63ae7ff2d8a643e658bf5d` | Apache-2.0 |")),
    ("section 2 marks MdeCpp cleared", "docs/port-map.md", lambda s: s.replace("| not cleared |", "| cleared |")),
    ("section 2 marks asc-cmake not cleared", "docs/port-map.md", lambda s: re.sub(r"(\| asc-cmake \|.*\| )cleared \|", r"\1not cleared |", s)),
    ("section 3 wrong header count", "docs/port-map.md", lambda s: s.replace("182 files carry", "181 files carry")),
    ("section 3 says GPL version 2", "docs/port-map.md", lambda s: s.replace("General Public License, version 3,", "General Public License, version 2,")),
    ("section 3 evidence commit zeroed", "docs/port-map.md", lambda s: s.replace("### Evidence at `f6294e9079262682ce63ae7ff2d8a643e658bf5d`", "### Evidence at `" + "0" * 40 + "`")),
    ("section 3 wrong Xiamen holder", "docs/port-map.md", lambda s: s.replace("carry `Copyright (C) 2025, Xiamen University", "carry `Copyright (C) 2025, Fudan University")),
    ("section 3 wrong licence hash", "docs/port-map.md", lambda s: s.replace("   SHA-256 `230184f6", "   SHA-256 `330184f6")),
    ("section 3 status changed", "docs/port-map.md", lambda s: s.replace("**Status: not established as Apache-2.0.", "**Status: Apache-2.0.")),
    ("NOTICE drops asc-cpp", "NOTICE", lambda s: re.sub(r"\nasc-cpp\n  Source:   https://github.com/AI4SciComp/asc-cpp\n  Commit:   956a0c98a54daf271ea7369aae6874c08667412a\n  Licence:  Apache-2.0\n  Note:[^\n]*\n[^\n]*\n[^\n]*\n", "\n", s, count=1)),
    ("NOTICE duplicate entry", "NOTICE", lambda s: s.replace("\nasc-os\n  Source:", "\nasc-os\n  Source:   https://github.com/AI4SciComp/asc-os\n  Commit:   8f01fd8e13b5fba055ddebe1e1f740e402550cae\n  Licence:  Apache-2.0\n\nasc-os\n  Source:", 1)),
    ("NOTICE malformed entry", "NOTICE", lambda s: s.replace("  Commit:   8f01fd8e13b5fba055ddebe1e1f740e402550cae\n", "  Commit:   8f01fd8e\n", 1)),
    ("NOTICE wrong MdeMat commit", "NOTICE", lambda s: s.replace("e223978f52bd30519488f24e7e8f0d52409e9d18", "e223978f52bd30519488f24e7e8f0d52409e9d19")),
    ("NOTICE wrong licence", "NOTICE", lambda s: s.replace("Commit:   8f01fd8e13b5fba055ddebe1e1f740e402550cae\n  Licence:  Apache-2.0", "Commit:   8f01fd8e13b5fba055ddebe1e1f740e402550cae\n  Licence:  MIT")),
    ("NOTICE clears MdeCpp", "NOTICE", lambda s: s.replace("\nNot cleared:\n", "\n")),
    ("NOTICE drops MdeMat third_party exclusion", "NOTICE", lambda s: s.replace("third_party/ is excluded", "third_party/ is included")),
]


def drop_asc_cmake(docs):
    d = dict(docs)
    d["docs/port-map.md"] = re.sub(r"(\| asc-cmake \|.*\| )cleared \|", r"\1not cleared |", d["docs/port-map.md"])
    d["NOTICE"] = re.sub(r"\nasc-cmake\n  Source:[^\n]*\n  Commit:[^\n]*\n  Licence:[^\n]*\n", "\n", d["NOTICE"], count=1)
    return d


def main():
    root, refs, out = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2]), pathlib.Path(sys.argv[3])
    dirty = git(root, "status", "--porcelain", "--untracked-files=all")
    if dirty.strip():
        print("refused: the working tree differs from HEAD:\n" + dirty, file=sys.stderr)
        return 2
    head = git(root, "rev-parse", "HEAD").strip()
    tree, manifest = {}, {}
    for entry in git(root, "ls-tree", "-r", "-z", head).split("\0"):
        if not entry:
            continue
        meta, path = entry.split("\t", 1)
        mode, kind, blob = meta.split()
        if kind != "blob" or path.startswith("research/"):
            continue
        manifest[path] = blob
        if mode != "120000":
            tree[path] = git(root, "cat-file", "blob", blob)
    docs = {p: git(root, "show", f"{head}:{p}") for p in
            ("docs/port-map.md", "NOTICE", "docs/references.lock", "docs/architecture/modules.csv")}
    pins = read_lock(docs["docs/references.lock"])
    for name, (_, commit) in pins.items():
        git(refs / name, "cat-file", "-e", f"{commit}^{{commit}}")

    failures = []
    check_docs(docs, refs, failures)
    lines = mdecpp_lines(refs, pins["MdeCpp"][1])
    hits, idents = scan(tree, lines)
    if hits:
        failures.append(f"A2: MdeCpp lines found in IMCE: {hits[:10]}")
    if idents:
        failures.append(f"A2: MdeCpp identifiers found in IMCE: {idents[:10]}")

    mutants = []
    variants = [(n, {**docs, t: f(docs[t])}) for n, t, f in DOC_MUTANTS]
    variants.append(("NOTICE and section 2 both drop asc-cmake", drop_asc_cmake(docs)))
    for name, mdocs in variants:
        applied = mdocs != docs
        mf = []
        try:
            check_docs(mdocs, refs, mf)
        except Exception as e:  # a crash is not a refusal
            mf, name = [], name + f" (crashed: {e!r})"
        new = [f for f in mf if f not in failures]  # refused for a reason the original does not have
        mutants.append({"mutant": name, "applied": applied, "refused": bool(new), "reasons": new[:3]})
    # Scanner mutants: a known MdeCpp line planted in an IMCE file must be found.
    code_line = next(l for l in git(refs / "MdeCpp", "show", f"{pins['MdeCpp'][1]}:odeint/explicit.h").splitlines()
                     if significant("odeint/explicit.h", l))
    planted = [
        ("preprocessor line of config/config.h", "foundation/src/planted.cc",
         "#if defined(__GNUC__) || defined(__clang__)"),
        ("code line of odeint/explicit.h, reindented", "kernels/src/planted.cc", "      " + code_line.strip()),
        ("MDECPP_ identifier in a CMake file", "cmake/planted.cmake", "set(MDECPP_USE_CUDA ON)"),
    ]
    for name, path, line in planted:
        h, i = scan({**tree, path: "int x;\n" + line + "\n"}, lines)
        new = [x for x in h + i if x not in hits + idents]
        mutants.append({"mutant": f"scan: {name}", "applied": True, "refused": bool(new),
                        "reasons": new[:3]})

    ok = not failures and all(m["applied"] and m["refused"] for m in mutants)
    report = {
        "result": "pass" if ok else "fail",
        "imce_commit": head,
        "pins": {k: v[1] for k, v in pins.items()},
        "modules_checked": len(baseline_modules(docs["docs/architecture/modules.csv"])),
        "failures": failures,
        "copy_scan": {"rule": f"MdeCpp code and build lines of >= {MIN_LEN} characters after collapsing "
                              "white space, comment lines excluded; IMCE files of the commit outside research/",
                      "mdecpp_significant_lines": len(lines), "imce_files_scanned": len(tree),
                      "common_lines": hits, "mdecpp_identifiers": idents},
        "mutants": mutants,
        "scanned_manifest": manifest,
    }
    out.write_text(json.dumps(report, indent=2) + "\n")
    print(report["result"], "commit", head, "failures:", len(failures), "mutants refused:",
          sum(m["applied"] and m["refused"] for m in mutants), "/", len(mutants))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
