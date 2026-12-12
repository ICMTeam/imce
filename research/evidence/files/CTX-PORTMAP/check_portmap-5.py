#!/usr/bin/env python3
"""Checks docs/port-map.md and NOTICE against the pinned reference repositories.

Usage: check_portmap-5.py <imce-root> <refs-root> <out.json>

Expected values come from docs/architecture/modules.csv, docs/references.lock,
the fixed source classification and texts below and the Git objects of the
reference repositories at their pinned commits, never from the documents
under test. The port map and ADR 0001 must keep to a restricted Markdown in
which every block structure is visible line by line (see `restricted`): no
carriage return, tab, backslash, `<` or `>`, no fence, no line indented four
or more spaces, no indented ATX heading, no setext underline or thematic
break. In it, a line `## title` at the start of a line is a heading and a
contiguous block of lines starting and ending with `|`, set off by blank
lines, with a delimiter row, is a table, exactly as CommonMark with GFM tables
renders them, so the check needs no Markdown library. Where a document part has one correct form (the
sources table of section 2, the status and evidence items of section 3, the
whole NOTICE section up to the next banner), the check renders that form from
those inputs and requires the document to hold it byte for byte; every fact
the rendered text states about MdeCpp and ADR 0001 is verified first. The port
map table of section 4 is the one table under its heading.

The documents and the copy scan are read from the Git objects of IMCE's HEAD;
the check refuses to run while the working tree differs from HEAD (status,
assume-unchanged or skip-worktree flags, and the content and mode of every
tracked file compared with its HEAD blob), so the commit identifies every
byte that was checked. The JSON output lists the commit and a manifest of the
scanned blobs.

Mutants of the documents and of the scanned tree are checked too: each must be
refused for a reason the unaltered input does not have. Exit 0 only if every
check passes and every mutant is refused.
"""
import collections
import csv
import hashlib
import io
import json
import os
import pathlib
import re
import subprocess
import sys

DECISIONS = {"port", "rewrite", "drop"}
# Fixed classification of the pinned sources (the specification of A3).
CLEARED = ["asc-cpp", "asc-cmake", "asc-os", "MdeMat"]
NOT_CLEARED = ["MdeCpp"]
PERMISSIVE = {"Apache-2.0", "MIT"}
NOTES = {
    "asc-cpp": ("data/random/new-joe-kuo-6.21201 is under the BSD-style licence\n"
                "            of data/random/LICENSE.joe-kuo (Frances Y. Kuo and Stephen Joe),\n"
                "            which a copy reproduces."),
    "MdeMat": "third_party/ is excluded; its parts have their own licences.",
}
COPYING = {"asc-cpp": "cleared", "asc-cmake": "cleared", "asc-os": "cleared",
           "MdeMat": "cleared, except `third_party/`", "MdeCpp": "not cleared"}
ADR_ITEM_1 = ("**Licence.** Apache-2.0 for everything in `imce`. All MdeCpp authors have "
              "agreed to Apache-2.0.")
MDE_TEAM = "Copyright (C) 2025, MdeCpp team."
MDE_XMU = "Copyright (C) 2025, Xiamen University, School of Mathematical Sciences."
MDE_CONT = "All rights reserved. See files LICENSE for details."
C_LIKE_RE = re.compile(r"\.(h|cc|cpp|cu|cuh|hpp)(\.in)?$")
CODE_RE = re.compile(r"(\.(h|cc|cpp|cu|cuh|hpp|cmake|mk|py|in|ini)|(^|/)CMakeLists\.txt|(^|/)Makefile)$")
MIN_LEN = 40


def run(repo, *args):
    return subprocess.run(["git", "-C", str(repo), *args], capture_output=True)


def git(repo, *args, binary=False):
    r = run(repo, *args)
    if r.returncode != 0:
        raise RuntimeError(f"git {' '.join(args)} failed: {r.stderr.decode()}")
    return r.stdout if binary else r.stdout.decode("utf-8", "replace")


def grep_files(repo, commit, fixed):
    """Files at commit containing the fixed string; git grep exit 1 means none."""
    r = run(repo, "grep", "-l", "-F", fixed, commit)
    if r.returncode not in (0, 1):
        raise RuntimeError(f"git grep failed: {r.stderr.decode()}")
    return [l.split(":", 1)[1] for l in r.stdout.decode().split()] if r.returncode == 0 else []


def exists_at(repo, commit, path):
    return run(repo, "cat-file", "-e", f"{commit}:{path}").returncode == 0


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
    if "GNU GENERAL PUBLIC LICENSE" in head and "Version 3, 29 June 2007" in head:
        return "GPL-3.0"
    if "Apache License" in head and "Version 2.0, January 2004" in head:
        return "Apache-2.0"
    if head.startswith("MIT License"):
        return "MIT"
    return "unknown"


def norm(s):
    return re.sub(r"\s+", " ", s).strip()


def restricted(text, what, failures):
    """Refuse every construct that could hide or move a heading or table from a line reader."""
    if any(c in text for c in "\r\t\\<>"):
        failures.append(f"{what}: carriage return, tab, backslash, '<' or '>' present")
    for i, l in enumerate(text.split("\n"), 1):
        if re.match(r" {0,3}(```|~~~)", l):
            failures.append(f"{what}:{i}: fence")
        if re.match(r" {4,}\S", l):
            failures.append(f"{what}:{i}: line indented four or more spaces")
        if re.match(r" {1,3}#", l):
            failures.append(f"{what}:{i}: indented heading")
        if re.fullmatch(r" {0,3}([-*_=] *){2,}", l) or re.fullmatch(r" {0,3}=+ *", l):
            failures.append(f"{what}:{i}: setext underline or thematic break")


class Doc:
    """A document in the restricted Markdown of `restricted`, read line by line."""

    def __init__(self, text):
        self.text, self.lines = text, text.split("\n")

    def section(self, level, title):
        """Line range (start of heading, start of next heading of this or a higher level)."""
        marks = "#" * level + " "
        found = [i for i, l in enumerate(self.lines) if l == marks + title]
        if len(found) != 1:
            return None
        start = found[0]
        end = next((j for j in range(start + 1, len(self.lines))
                    if re.match(r"#{1,%d} " % level, self.lines[j])), len(self.lines))
        return start, end


def one_table(doc, title, failures, what):
    """Rows (heading first) and source text of the one table under '## title'."""
    sec = doc.section(2, title)
    if sec is None:
        failures.append(f"{what}: heading '## {title}' missing or repeated")
        return None, None
    lines = doc.lines[sec[0] + 1:sec[1]]
    idx = [i for i, l in enumerate(lines) if "|" in l]
    if not idx:
        failures.append(f"{what}: no table under the heading")
        return None, None
    first, last = idx[0], idx[-1]
    ok = idx == list(range(first, last + 1)) and lines[first - 1] == "" and \
        (last + 1 == len(lines) or lines[last + 1] == "")
    block = lines[first:last + 1]
    ok = ok and all(l.startswith("|") and l.endswith("|") for l in block)
    ncols = block[0].count("|") - 1
    ok = ok and len(block) >= 2 and block[1] == "|" + "---|" * ncols
    if not ok:
        failures.append(f"{what}: not exactly one well-formed table under the heading")
        return None, None
    rows = [[c.strip() for c in l[1:-1].split("|")] for l in block]
    rows = rows[:1] + rows[2:]
    return rows, "\n".join(block) + "\n"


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


def expected_sources_table(pins, licences):
    rows = ["| Source | Commit | Licence at the commit | SHA-256 of `LICENSE` | Copying |",
            "|---|---|---|---|---|"]
    for name in CLEARED + NOT_CLEARED:
        rows.append(f"| {name} | `{pins[name][1]}` | {licences[name][0]} | `{licences[name][1]}` | {COPYING[name]} |")
    return "\n".join(rows) + "\n"


def expected_notice(pins, licences):
    out = []
    for name in CLEARED:
        url, commit = pins[name]
        out += [name, f"  Source:   {url.removesuffix('.git')}", f"  Commit:   {commit}",
                f"  Licence:  {licences[name][0]}"]
        if name in NOTES:
            out.append(f"  Note:     {NOTES[name]}")
        out.append("")
    out += ["Not cleared:", ""]
    url, commit = pins["MdeCpp"]
    out += ["MdeCpp", f"  Source:   {url.removesuffix('.git')}", f"  Commit:   {commit}",
            f"  Licence:  {licences['MdeCpp'][0]} at this commit; Apache-2.0 not established",
            "            (docs/port-map.md, section 3). Read only; nothing is copied."]
    return "\n".join(out) + "\n"


NOTICE_PREAMBLE = ("IMCE\n"
                   "Copyright 2026 The IMCE Authors\n"
                   "\n"
                   "This product is licensed under the Apache License, Version 2.0.\n"
                   "See the LICENSE file for the full text.\n"
                   "\n")
NOTICE_HEAD = ("================================================================================\n"
               "Sources cleared for copying\n"
               "================================================================================\n"
               "\n"
               "A node may copy code only from a source listed here, at the commit listed\n"
               "(docs/references.lock), and records what it copied under \"Carried-over\n"
               "code\". The evidence and the per-module decisions are in docs/port-map.md.\n"
               "Entry of node CTX-PORTMAP.\n"
               "\n")


def verify_mdecpp_facts(refs, pins, licences, imce_docs, failures):
    """Verify every fact of the section 3 evidence items; return the counts rendered."""
    mde, pin = refs / "MdeCpp", pins["MdeCpp"][1]
    if licences["MdeCpp"][0] != "GPL-3.0":
        failures.append(f"A2: MdeCpp LICENSE at the pin is {licences['MdeCpp'][0]}, not GPL-3.0")
    team, xmu = grep_files(mde, pin, MDE_TEAM), grep_files(mde, pin, MDE_XMU)
    for holder, files in ((MDE_TEAM, team), (MDE_XMU, xmu)):
        for f in files:
            lines = git(mde, "show", f"{pin}:{f}").splitlines()
            at = [i for i, l in enumerate(lines) if holder in l]
            if len(at) != 1 or at[0] + 1 >= len(lines) or MDE_CONT not in lines[at[0] + 1]:
                failures.append(f"A2: {f}: holder line not followed by '{MDE_CONT}'")
    if grep_files(mde, pin, "SPDX-License-Identifier"):
        failures.append("A2: an MdeCpp file carries an SPDX identifier")
    readme = git(mde, "show", f"{pin}:README.md")
    team_part = readme.split("## Team", 1)[1].split("\n## ", 1)[0] if "## Team" in readme else ""
    if "Yi CAI" not in team_part or "Liang PAN" not in team_part:
        failures.append("A2: README team")
    adr = Doc(imce_docs["docs/decisions/0001-founding-decisions.md"])
    sec = adr.section(2, "Decision")
    item = None
    if sec is not None:
        lines = adr.lines[sec[0] + 1:sec[1]]
        starts = [i for i, l in enumerate(lines) if re.match(r"\d+\. ", l)]
        if starts and lines[starts[0]].startswith("1. ") and \
                all(not re.match(r"[-*+] |\d+[.)] ", l) for l in lines[:starts[0]]):
            body = [lines[starts[0]][3:]]
            for l in lines[starts[0] + 1:]:
                if not l.startswith("   ") or l.strip() == "":
                    break
                body.append(l)
            item = norm(" ".join(body))
    if item != ADR_ITEM_1:
        failures.append("A2: ADR 0001 decision 1 is not the expected licence decision")
    for f, needle in (("CMakeLists.txt", "Modified from https://github.com/mfem/mfem/"),
                      ("config/cmake/modules/MdeCppCmakeUtilities.cmake", "# Modified from # https://github.com/mfem/mfem/"),
                      ("config/test.mk", "Copyright (c) 2010-2025, Lawrence Livermore National Security, LLC"),
                      ("config/test.mk", "terms of the BSD-3 license"),
                      ("random/generator.h", "Original C implementation Copyright (c) 2014 Melissa O'Neill"),
                      ("random/generator.h", "Licensed under the Apache License, Version 2.0"),
                      ("random/generator.h", "Pcg32 random number generator")):
        if needle not in norm(git(mde, "show", f"{pin}:{f}")):
            failures.append(f"A2: {f} lacks {needle!r}")
    # sobol.txt holds only assignments v[i][j] = n; and sobol.bin is exactly those values
    # as 1111 x 62 little-endian int64 in row-major order, so neither states an origin.
    txt = git(mde, "show", f"{pin}:random/data/sobol.txt")
    values = [[0] * 62 for _ in range(1111)]
    ok = True
    for l in txt.split("\n"):
        if l == "":
            continue
        m = re.fullmatch(r"v\[(\d+)\]\[(\d+)\] = (\d+);", l)
        if not m or int(m.group(1)) >= 1111 or int(m.group(2)) >= 62:
            ok = False
            break
        values[int(m.group(1))][int(m.group(2))] = int(m.group(3))
    binary = git(mde, "show", f"{pin}:random/data/sobol.bin", binary=True)
    if not ok or binary != b"".join(v.to_bytes(8, "little", signed=True) for row in values for v in row):
        failures.append("A2: Sobol data files hold more than the direction numbers")
    return len(team), len(xmu)


def expected_section3_head(pin, sha, team, xmu):
    return f"""
**Status: not established as Apache-2.0. MdeCpp is not a source IMCE may
copy from.** It is read only, under `rewrite`.

### Evidence at `{pin}`

1. `LICENSE` is the GNU General Public License, version 3, 29 June 2007,
   SHA-256 `{sha}`.
2. {team} files carry the line `{MDE_TEAM}` and {xmu}
   carry `Copyright (C) 2025, Xiamen University, School of Mathematical
   Sciences.`; both lines continue `All rights reserved. See files LICENSE
   for details.` No file carries an SPDX identifier.
3. `README.md` names the team as Yi CAI and Liang PAN.
4. In IMCE, [ADR 0001](decisions/0001-founding-decisions.md) decision 1
   states that "all MdeCpp authors have agreed to Apache-2.0". The
   repository holds no written grant from the copyright holders named in
   item 2, and the pinned commit was not relicensed.
5. Parts of MdeCpp come from third parties under their own terms:
   `CMakeLists.txt` and `config/cmake/modules/MdeCppCmakeUtilities.cmake`
   say they were modified from MFEM; `config/test.mk` carries a Lawrence
   Livermore National Security copyright and a BSD-3 notice;
   `random/generator.h` contains a PCG32 implementation credited to
   Melissa O'Neill under Apache-2.0; `random/data/sobol.txt` holds only
   direction-number assignments and `random/data/sobol.bin` exactly those
   values, and neither states their origin.

### Options
"""


def check_docs(docs, refs, failures):
    """docs: dict of path -> text for the IMCE files the check reads."""
    portmap, notice = docs["docs/port-map.md"], docs["NOTICE"]
    pins = read_lock(docs["docs/references.lock"])
    modules = baseline_modules(docs["docs/architecture/modules.csv"])
    if sorted(pins) != sorted(CLEARED + NOT_CLEARED):
        failures.append(f"lock: sources {sorted(pins)} != classified sources")
        return
    licences = {}
    for name, (_, commit) in pins.items():
        raw = git(refs / name, "show", f"{commit}:LICENSE", binary=True)
        licences[name] = (licence_of(raw.decode("utf-8", "replace")), hashlib.sha256(raw).hexdigest())
    for name in CLEARED:
        if licences[name][0] not in PERMISSIVE:
            failures.append(f"spec: {name} classified cleared but its licence is {licences[name][0]}")

    restricted(portmap, "docs/port-map.md", failures)
    restricted(docs["docs/decisions/0001-founding-decisions.md"], "ADR 0001", failures)
    doc = Doc(portmap)

    # Section 2: the sources table, rendered from the lock and the LICENSE blobs.
    rows, source = one_table(doc, "2. Sources", failures, "sources")
    if source is not None and source != expected_sources_table(pins, licences):
        failures.append("sources: section 2 table differs from the rendered table")

    # Section 4: the port map, the one table under its heading.
    asc_pin, mde_pin = pins["asc-cpp"][1], pins["MdeCpp"][1]
    rows, _ = one_table(doc, "4. Port map", failures, "map")
    if rows is not None:
        head, rows = rows[0], rows[1:]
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
            failures.append(f"map: module rows {sorted(seen.elements())} != baseline modules")
        for repo in port_sources - set(CLEARED):
            failures.append(f"map: ports from {repo}, which is not cleared")

    # Section 3: status and evidence items, every fact verified, then the source compared.
    team, xmu = verify_mdecpp_facts(refs, pins, licences, docs, failures)
    sec3 = doc.section(2, "3. MdeCpp licence status")
    opts = doc.section(3, "Options")
    if sec3 is None or opts is None or not (sec3[0] < opts[0] < sec3[1]):
        failures.append("A2: section 3 or its Options heading missing or repeated")
    else:
        source = "\n".join(doc.lines[sec3[0] + 1:opts[0] + 1]) + "\n"
        if source != expected_section3_head(mde_pin, licences["MdeCpp"][1], team, xmu):
            failures.append("A2: section 3 status or evidence items differ from the verified text")

    # A3: NOTICE from its first byte through the title of the next section: the fixed
    # preamble, the rendered section, then the "Carried-over code" banner.
    banner = "=" * 80
    want = (NOTICE_PREAMBLE + NOTICE_HEAD + expected_notice(pins, licences) + "\n"
            + banner + "\nCarried-over code\n" + banner + "\n")
    if not notice.startswith(want) or notice.count("Sources cleared for copying") != 1:
        failures.append("A3: NOTICE up to the Carried-over code heading differs from the rendered text")


def significant(path, line):
    """Normalised line if it counts for the scan: >= MIN_LEN characters and not a comment."""
    n = norm(line)
    if len(n) < MIN_LEN:
        return None
    if C_LIKE_RE.search(path):
        comment = n.startswith(("//", "/*", "* ", "*/")) or n == "*"
    else:
        comment = n.startswith("#")
    return None if comment else n


def mdecpp_lines(refs, pin):
    lines = set()
    for f in git(refs / "MdeCpp", "ls-tree", "-r", "--name-only", pin).split("\n"):
        if CODE_RE.search(f):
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
            if norm(l) in lines:
                hits.append(f"{f}:{i}")
            if not f.endswith(".md") and re.search(r"\bMDECPP_\w+|\bmdecpp::", l):
                idents.append(f"{f}:{i}")
    return hits, idents


def _move_assess(s):
    row = re.search(r"^\| `engine\.assess` .*\n", s, re.M).group(0)
    return s.replace(row, row.replace("`engine.assess`", "`engine.extra2`")) + "\n" + row


def _fence_section4(s):
    a = s.index("| Module | Decision |")
    b = s.index("\n\n", a)
    return s[:a] + "```text\n" + s[a:b] + "\n```" + s[b:]


PM = "docs/port-map.md"
ROW_REC = "| `engine.record` | rewrite | none | none | No counterpart |\n"
DOC_MUTANTS = [
    ("drop a module row", PM, lambda s: re.sub(r"^\| `engine\.assess` .*\n", "", s, flags=re.M)),
    ("duplicate a module row", PM, lambda s: re.sub(r"^(\| `engine\.run` .*\n)", r"\1\1", s, flags=re.M)),
    ("move a row out of section 4, unknown module in its place", PM, _move_assess),
    ("module name with a dash", PM, lambda s: s.replace("| `engine.record` |", "| `engine-record` |")),
    ("extra row without a leading pipe", PM, lambda s: s.replace(ROW_REC, ROW_REC + "`engine.extra2` | rewrite | none | none | x |\n")),
    ("section 4 table fenced as code", PM, _fence_section4),
    ("section 4 table inside an HTML comment", PM, lambda s: s.replace("| Module | Decision |", "<!--\n| Module | Decision |", 1)),
    ("broken delimiter row in section 4", PM, lambda s: s.replace("| Notes |\n|---|---|---|---|---|", "| Notes |\n|---|---|---|---|", 1)),
    ("wrong MdeCpp commit in map heading", PM, lambda s: s.replace("MdeCpp at `f6294e9079262682ce63ae7ff2d8a643e658bf5d`", "MdeCpp at `" + "0" * 40 + "`")),
    ("port from MdeCpp", PM, lambda s: s.replace("rewrite: `odeint/explicit.h`", "port: `odeint/explicit.h`", 1)),
    ("nonexistent reference path", PM, lambda s: s.replace("`include/asc/core/status.h`", "`include/asc/core/state.h`", 1)),
    ("decision inconsistent with entries", PM, lambda s: s.replace("| `foundation.core` | port |", "| `foundation.core` | rewrite |")),
    ("unknown decision", PM, lambda s: s.replace("| `engine.select` | rewrite |", "| `engine.select` | new |")),
    ("section 2 claims MdeCpp Apache-2.0", PM, lambda s: s.replace("| GPL-3.0 |", "| Apache-2.0 |")),
    ("section 2 marks MdeCpp cleared", PM, lambda s: s.replace("| not cleared |", "| cleared |")),
    ("section 2 marks asc-cmake not cleared", PM, lambda s: re.sub(r"(\| asc-cmake \|.*\| )cleared \|", r"\1not cleared |", s)),
    ("section 2 table fenced", PM, lambda s: s.replace("\n| Source | Commit |", "\n```\n| Source | Commit |", 1)),
    ("section 3 wrong header count", PM, lambda s: s.replace("182 files carry", "181 files carry")),
    ("section 3 says GPL version 2", PM, lambda s: s.replace("General Public License, version 3,", "General Public License, version 2,")),
    ("section 3 evidence commit zeroed", PM, lambda s: s.replace("### Evidence at `f6294e9079262682ce63ae7ff2d8a643e658bf5d`", "### Evidence at `" + "0" * 40 + "`")),
    ("section 3 wrong Xiamen holder", PM, lambda s: s.replace("carry `Copyright (C) 2025, Xiamen University", "carry `Copyright (C) 2025, Fudan University")),
    ("section 3 rights waived", PM, lambda s: s.replace("continue `All rights reserved.", "continue `All rights waived.")),
    ("section 3 wrong licence hash", PM, lambda s: s.replace("   SHA-256 `230184f6", "   SHA-256 `330184f6")),
    ("section 3 status changed", PM, lambda s: s.replace("**Status: not established as Apache-2.0.", "**Status: Apache-2.0.")),
    ("section 3 ADR statement reversed", PM, lambda s: s.replace("\"all MdeCpp authors have agreed to Apache-2.0\"", "\"no MdeCpp author has agreed to Apache-2.0\"")),
    ("section 3 MFEM changed to Linux", PM, lambda s: s.replace("say they were modified from MFEM;", "say they were modified from Linux;")),
    ("section 4 table wrapped in <pre>", PM, lambda s: s.replace("\n| Module | Decision |", "\n<pre>\n\n| Module | Decision |", 1).replace("| No counterpart |\n\n## 5.", "| No counterpart |\n\n</pre>\n\n## 5.", 1)),
    ("fence from before section 4 to after section 5 heading", PM, lambda s: s.replace("\n## 4. Port map\n", "\n```\n## 4. Port map\n", 1).replace("\n## 5. Rules for a node that copies\n", "\n## 5. Rules for a node that copies\n```\n", 1)),
    ("section 2 table wrapped in <pre>", PM, lambda s: s.replace("\n| Source | Commit |", "\n<pre>\n\n| Source | Commit |", 1).replace("| not cleared |\n\n", "| not cleared |\n\n</pre>\n\n", 1)),
    ("section 3 item 5 restores \"MFEM's\" for test.mk", PM, lambda s: s.replace("`config/test.mk` carries a Lawrence\n   Livermore National Security copyright", "`config/test.mk` carries MFEM's Lawrence\n   Livermore National Security copyright")),
    ("section 3 item hidden in an HTML comment", PM, lambda s: s.replace("3. `README.md` names", "<!-- x -->3. `README.md` names")),
    ("ADR 0001 decision 1 reversed, old text in a comment", "docs/decisions/0001-founding-decisions.md", lambda s: s.replace("All MdeCpp authors have\n   agreed to Apache-2.0.", "The MdeCpp authors have\n   yet to agree. <!-- All MdeCpp authors have agreed to Apache-2.0. -->")),
    ("ADR 0001 agreement moved out of decision 1", "docs/decisions/0001-founding-decisions.md", lambda s: s.replace(" All MdeCpp authors have\n   agreed to Apache-2.0.", "").replace("## Consequences\n", "## Consequences\n\nAll MdeCpp authors have agreed to Apache-2.0.\n")),
    ("NOTICE trailing entry after a short rule", "NOTICE", lambda s: s.replace("\n" + "=" * 80 + "\nCarried-over code", "\n================ additional entry\nasc-os\n  Source:   https://github.com/AI4SciComp/asc-os\n  Commit:   8f01fd8e13b5fba055ddebe1e1f740e402550cae\n  Licence:  MIT\n\n" + "=" * 80 + "\nCarried-over code", 1)),
    ("ADR decision 1 fenced, licence moved to item 2", "docs/decisions/0001-founding-decisions.md", lambda s: s.replace("1. **Licence.** Apache-2.0 for everything in `imce`. All MdeCpp authors have\n   agreed to Apache-2.0.\n2. ", "1. ```\n   No agreement recorded.\n   ```\n2. **Licence.** Apache-2.0 for everything in `imce`. All MdeCpp authors have\n   agreed to Apache-2.0.\n3. ")),
    ("ADR decision 1 calls the agreement false", "docs/decisions/0001-founding-decisions.md", lambda s: s.replace("   agreed to Apache-2.0.\n2. ", "   agreed to Apache-2.0. This sentence is false.\n2. ")),
    ("bare carriage returns before section 3 and a fenced copy", PM, lambda s: s.replace("\n## 3. MdeCpp licence status\n", "\r" * 29 + "\n## 3. MdeCpp licence status\n", 1).replace("**Status: not established as Apache-2.0.", "**Status: established as Apache-2.0.", 1)),
    ("NOTICE untitled 80-= rule and extra entry before Carried-over code", "NOTICE", lambda s: s.replace("\n" + "=" * 80 + "\nCarried-over code", "\n" + "=" * 80 + "\nThe clearance list continues.\n\nasc-os\n  Source:   https://github.com/AI4SciComp/asc-os\n  Commit:   8f01fd8e13b5fba055ddebe1e1f740e402550cae\n  Licence:  MIT\n\n" + "=" * 80 + "\nCarried-over code", 1)),
    ("NOTICE opening banner with 81 '='", "NOTICE", lambda s: s.replace("\n" + "=" * 80 + "\nSources cleared", "\n" + "=" * 81 + "\nSources cleared", 1)),
    ("section 4 heading indented", PM, lambda s: s.replace("\n## 4. Port map\n", "\n  ## 4. Port map\n", 1)),
    ("setext underline turning a paragraph into a heading", PM, lambda s: s.replace("\n## 5. Rules", "\n===\n\n## 5. Rules", 1)),
    ("NOTICE drops asc-cpp", "NOTICE", lambda s: re.sub(r"\nasc-cpp\n  Source:   https://github.com/AI4SciComp/asc-cpp\n  Commit:   956a0c98a54daf271ea7369aae6874c08667412a\n  Licence:  Apache-2.0\n  Note:[^\n]*\n[^\n]*\n[^\n]*\n", "\n", s, count=1)),
    ("NOTICE duplicate entry, odd indentation", "NOTICE", lambda s: s.replace("\nasc-os\n  Source:", "\nasc-os\n   Source:   https://github.com/AI4SciComp/asc-os\n  Commit:   8f01fd8e13b5fba055ddebe1e1f740e402550cae\n  Licence:  Apache-2.0\n\nasc-os\n  Source:", 1)),
    ("NOTICE malformed entry", "NOTICE", lambda s: s.replace("  Commit:   8f01fd8e13b5fba055ddebe1e1f740e402550cae\n", "  Commit:   8f01fd8e\n", 1)),
    ("NOTICE wrong MdeMat commit", "NOTICE", lambda s: s.replace("e223978f52bd30519488f24e7e8f0d52409e9d18", "e223978f52bd30519488f24e7e8f0d52409e9d19")),
    ("NOTICE wrong licence", "NOTICE", lambda s: s.replace("Commit:   8f01fd8e13b5fba055ddebe1e1f740e402550cae\n  Licence:  Apache-2.0", "Commit:   8f01fd8e13b5fba055ddebe1e1f740e402550cae\n  Licence:  MIT")),
    ("NOTICE licence with exception", "NOTICE", lambda s: s.replace("Commit:   8a7dcbad3a97267cce59810aff24de800a3497a7\n  Licence:  Apache-2.0\n\nasc-os", "Commit:   8a7dcbad3a97267cce59810aff24de800a3497a7\n  Licence:  Apache-2.0 WITH LLVM-exception\n\nasc-os")),
    ("NOTICE clears MdeCpp", "NOTICE", lambda s: s.replace("\nNot cleared:\n", "\n")),
    ("NOTICE drops MdeMat third_party exclusion", "NOTICE", lambda s: s.replace("third_party/ is excluded", "third_party/ is included")),
    ("NOTICE says Joe-Kuo notice may be omitted", "NOTICE", lambda s: s.replace("which a copy reproduces.", "which a copy may omit.")),
]


def drop_asc_cmake(docs):
    d = dict(docs)
    d[PM] = re.sub(r"(\| asc-cmake \|.*\| )cleared \|", r"\1not cleared |", d[PM])
    d["NOTICE"] = re.sub(r"\nasc-cmake\n  Source:[^\n]*\n  Commit:[^\n]*\n  Licence:[^\n]*\n", "\n", d["NOTICE"], count=1)
    return d


def swap_notes(docs):
    d = dict(docs)
    a, b = "  Note:     " + NOTES["asc-cpp"], "  Note:     " + NOTES["MdeMat"]
    d["NOTICE"] = d["NOTICE"].replace(a, "\0").replace(b, a).replace("\0", b)
    return d


def require_clean(root, head):
    """None if every tracked file's working content and mode equal HEAD's blob, else why not."""
    if git(root, "status", "--porcelain", "--untracked-files=all", "--ignore-submodules=none").strip():
        return "git status reports changes"
    for line in git(root, "ls-files", "-v").splitlines():
        tag = line[:1]
        if tag.islower() or tag == "S":
            return f"index flag {tag!r} on {line[2:]}"
    for entry in git(root, "ls-tree", "-r", "-z", head).split("\0"):
        if not entry:
            continue
        meta, path = entry.split("\t", 1)
        mode, kind, blob = meta.split()
        if kind != "blob":
            return f"non-blob entry {path}"
        p = root / path
        if mode == "120000":
            if not p.is_symlink() or os.readlink(p).encode() != git(root, "cat-file", "blob", blob, binary=True):
                return f"link {path} differs"
            continue
        if p.is_symlink() or not p.is_file():
            return f"{path} is not a regular file"
        data = p.read_bytes()
        if hashlib.sha1(b"blob %d\0" % len(data) + data).hexdigest() != blob:
            return f"{path} content differs from HEAD"
        if (mode == "100755") != bool(p.stat().st_mode & 0o100):
            return f"{path} mode differs from HEAD"
    return None


def main():
    root, refs, out = pathlib.Path(sys.argv[1]).resolve(), pathlib.Path(sys.argv[2]), pathlib.Path(sys.argv[3])
    head = git(root, "rev-parse", "HEAD").strip()
    reason = require_clean(root, head)
    if reason:
        print(f"refused: the working tree differs from HEAD: {reason}", file=sys.stderr)
        return 2
    tree, manifest = {}, {}
    for entry in git(root, "ls-tree", "-r", "-z", head).split("\0"):
        if not entry:
            continue
        meta, path = entry.split("\t", 1)
        mode, kind, blob = meta.split()
        if path.startswith("research/"):
            continue
        manifest[path] = blob
        if mode != "120000":
            tree[path] = git(root, "cat-file", "blob", blob)
    docs = {p: git(root, "show", f"{head}:{p}") for p in
            (PM, "NOTICE", "docs/references.lock", "docs/architecture/modules.csv",
             "docs/decisions/0001-founding-decisions.md")}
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
    variants.append(("NOTICE notes swapped", swap_notes(docs)))
    for name, mdocs in variants:
        applied = mdocs != docs
        mf = []
        try:
            check_docs(mdocs, refs, mf)
        except Exception as e:  # a crash is not a refusal
            mf, name = [], name + f" (crashed: {e!r})"
        new = [f for f in mf if f not in failures]
        mutants.append({"mutant": name, "applied": applied, "refused": bool(new), "reasons": new[:3]})
    # Scanner mutants: fixed lines of the pinned MdeCpp planted in IMCE files must give a
    # common-line hit (an identifier hit does not count).
    pin = pins["MdeCpp"][1]
    planted = [
        ("config/config.h", "#if defined(__GNUC__) || defined(__clang__)", "foundation/src/planted.cc"),
        ("generic/array/spmarray_impl.h", "*this = coo_result.template ToLayout<Layout>();", "foundation/src/planted2.cc"),
        ("config/cmake/config.h.in", None, "docs/planted.md"),
    ]
    for src, line, dest in planted:
        text = git(refs / "MdeCpp", "show", f"{pin}:{src}")
        if line is None:  # the first #define of the header template with at least MIN_LEN characters
            line = next(l for l in text.splitlines() if l.startswith("#define") and len(norm(l)) >= MIN_LEN)
        present = any(norm(l) == norm(line) for l in text.splitlines())
        h, _ = scan({**tree, dest: "int x;\n   " + line + "  \n"}, lines)
        new = [x for x in h if x not in hits]
        mutants.append({"mutant": f"scan: {norm(line)!r} of {src} planted in {dest}", "applied": present,
                        "refused": bool(new), "reasons": new[:3]})
    _, i = scan({**tree, "cmake/planted.cmake": "set(MDECPP_USE_CUDA ON)\n"}, lines)
    new = [x for x in i if x not in idents]
    mutants.append({"mutant": "scan: MDECPP_ identifier in a CMake file", "applied": True,
                    "refused": bool(new), "reasons": new[:3]})

    ok = not failures and all(m["applied"] and m["refused"] for m in mutants)
    report = {
        "result": "pass" if ok else "fail",
        "imce_commit": head,
        "pins": {k: v[1] for k, v in pins.items()},
        "modules_checked": len(baseline_modules(docs["docs/architecture/modules.csv"])),
        "failures": failures,
        "copy_scan": {"rule": f"MdeCpp code and build lines of >= {MIN_LEN} characters after collapsing "
                              "white space, comment lines excluded; every IMCE file of the commit outside research/",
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
