#!/usr/bin/env python3
"""Checks docs/port-map.md and NOTICE against the pinned reference repositories.

Usage: check_portmap-6.py <imce-root> <refs-root> <out.json>

Expected values come from docs/architecture/modules.csv, docs/references.lock,
the fixed source classification and texts below, the lead's decision record
EVD-PORTMAP-LEAD-1 and the Git objects of the reference repositories at their
pinned commits, never from the documents under test.

The documents are read as committed and as they are written (lead decision of
2026-12-12, "Document checks"): a section is the lines from its `## title`
line to the next line starting with `# ` or `## `, and its table is the run of
lines starting with `|` in it, header and delimiter row first. The check is
not a CommonMark parser. Where a document part has one correct form (the
sources table of section 2, the status and evidence items of section 3, the
NOTICE section of cleared sources) the check renders it from the inputs above
and requires the document to hold it byte for byte; every fact the rendered
text states is verified first.

Everything is read from the Git objects of IMCE's HEAD; the check refuses to
run while the working tree differs from HEAD, so the commit identifies every
byte checked. The JSON output lists the commit and a manifest of the scanned
blobs. Mutants of the documents and of the scanned tree must each be refused
for a reason the unaltered input does not have. Exit 0 only if every check
passes and every mutant is refused.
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
# Fixed classification of the pinned sources (the specification of A3), in NOTICE order.
CLEARED = ["asc-cpp", "asc-cmake", "asc-os", "MdeCpp", "MdeMat"]
PERMISSIVE = {"Apache-2.0", "MIT"}
COPYING = {"asc-cpp": "cleared", "asc-cmake": "cleared", "asc-os": "cleared",
           "MdeCpp": "cleared, except the third-party files of section 3",
           "MdeMat": "cleared, except `third_party/`"}
# MdeCpp files excluded from copying (third-party material, section 3 item 5).
MDECPP_EXCLUDED = ["CMakeLists.txt", "config/cmake/modules/MdeCppCmakeUtilities.cmake",
                   "config/test.mk", "config/cmake/modules/FindMKL.cmake",
                   "random/data/sobol.txt", "random/data/sobol.bin"]
NOTES = {
    "asc-cpp": ["data/random/new-joe-kuo-6.21201 is under the BSD-style licence",
                "of data/random/LICENSE.joe-kuo (Frances Y. Kuo and Stephen Joe),",
                "which a copy reproduces."],
    "MdeCpp": ["Third-party files are excluded: CMakeLists.txt and",
               "config/cmake/modules/MdeCppCmakeUtilities.cmake (modified from",
               "MFEM), config/test.mk (Lawrence Livermore National Security,",
               "BSD-3), config/cmake/modules/FindMKL.cmake (CMake, BSD-3),",
               "random/data/sobol.txt and random/data/sobol.bin (origin not",
               "stated). The PCG32 code in random/generator.h is Apache-2.0 by",
               "Melissa O'Neill; a copy keeps her attribution."],
    "MdeMat": ["third_party/ is excluded; its parts have their own licences."],
}
ADR_SENTENCE = "All MdeCpp authors have agreed to Apache-2.0."
LEAD_ID = "EVD-PORTMAP-LEAD-1"
LEAD_QUOTE = "MdeCpp所有权利都是我自己的。"
LEAD_SOURCE = "research/evidence/files/CTX-PORTMAP/lead-decision-2026-12-12.md"
MDE_TEAM = "Copyright (C) 2025, MdeCpp team."
MDE_XMU = "Copyright (C) 2025, Xiamen University, School of Mathematical Sciences."
MDE_CONT = "All rights reserved. See files LICENSE for details."
C_LIKE_RE = re.compile(r"\.(h|cc|cpp|cu|cuh|hpp)(\.in)?$")
CODE_RE = re.compile(r"(\.(h|cc|cpp|cu|cuh|hpp|cmake|mk|py|in|ini)|(^|/)CMakeLists\.txt|(^|/)Makefile)$")
MIN_LEN = 40
BANNER = "=" * 80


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
    return [l.split(":", 1)[1] for l in r.stdout.decode().split("\n") if l] if r.returncode == 0 else []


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


def section(text, title):
    """Lines of the section '## title' (heading excluded), or None if absent or repeated."""
    lines = text.split("\n")
    found = [i for i, l in enumerate(lines) if l == "## " + title]
    if len(found) != 1:
        return None
    end = next((j for j in range(found[0] + 1, len(lines))
                if lines[j].startswith(("# ", "## "))), len(lines))
    return lines[found[0] + 1:end]


def table(lines, what, failures):
    """Rows (header first, delimiter dropped) and source of the one table in the lines."""
    idx = [i for i, l in enumerate(lines) if l.startswith("|")]
    if not idx or idx != list(range(idx[0], idx[-1] + 1)) or len(idx) < 2:
        failures.append(f"{what}: not one contiguous table")
        return None, None
    block = [lines[i] for i in idx]
    ncols = block[0].count("|") - 1
    if block[1] != "|" + "---|" * ncols or not all(l.endswith("|") for l in block):
        failures.append(f"{what}: malformed table")
        return None, None
    rows = [[c.strip() for c in l[1:-1].split("|")] for l in block]
    return rows[:1] + rows[2:], "\n".join(block) + "\n"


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
    for name in CLEARED:
        rows.append(f"| {name} | `{pins[name][1]}` | {licences[name][0]} | `{licences[name][1]}` | {COPYING[name]} |")
    return "\n".join(rows) + "\n"


NOTICE_PREAMBLE = ("IMCE\n"
                   "Copyright 2026 The IMCE Authors\n"
                   "\n"
                   "This product is licensed under the Apache License, Version 2.0.\n"
                   "See the LICENSE file for the full text.\n"
                   "\n")
NOTICE_HEAD = (BANNER + "\nSources cleared for copying\n" + BANNER + "\n"
               "\n"
               "A node may copy code only from a source listed here, at the commit listed\n"
               "(docs/references.lock), and records what it copied under \"Carried-over\n"
               "code\". The evidence and the per-module decisions are in docs/port-map.md.\n"
               "Entry of node CTX-PORTMAP.\n"
               "\n")


def expected_notice(pins, licences):
    out = [NOTICE_PREAMBLE + NOTICE_HEAD.rstrip("\n")]
    for name in CLEARED:
        url, commit = pins[name]
        out += ["", name, f"  Source:   {url.removesuffix('.git')}", f"  Commit:   {commit}",
                f"  Licence:  {licences[name][0]}"]
        if name in NOTES:
            out.append("  Note:     " + NOTES[name][0])
            out += ["            " + l for l in NOTES[name][1:]]
    out += ["", BANNER, "Carried-over code", BANNER, ""]
    return "\n".join(out)


def verify_mdecpp_facts(refs, pins, licences, docs, lead, failures):
    """Verify every fact of the section 3 evidence items; return the counts rendered."""
    mde, pin = refs / "MdeCpp", pins["MdeCpp"][1]
    raw = git(mde, "show", f"{pin}:LICENSE", binary=True)
    asc = git(refs / "asc-cpp", "show", f"{pins['asc-cpp'][1]}:LICENSE", binary=True)
    if licences["MdeCpp"][0] != "Apache-2.0" or b"\r\n" not in raw or raw.replace(b"\r\n", b"\n") != asc:
        failures.append("A2: MdeCpp LICENSE at the pin is not the asc-cpp Apache-2.0 text with CRLF line endings")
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
    decision = section(docs["docs/decisions/0001-founding-decisions.md"], "Decision")
    if decision is None or ADR_SENTENCE not in norm(" ".join(decision)):
        failures.append("A2: the Decision section of ADR 0001 lacks the MdeCpp agreement sentence")
    # The lead's decision record: a passing decision by the lead about this claim whose
    # pinned source is the committed file quoting the statement.
    rec, source = lead
    rec_lines = rec.split("\n") if rec is not None else []
    want = ["type: decision", "by: lead", "verdict: pass", f"id: {LEAD_ID}",
            f"- path: {LEAD_SOURCE}",
            f"  sha256: {hashlib.sha256(source).hexdigest() if source is not None else '-'}"]
    sup = rec_lines[rec_lines.index("supports:") + 1:] if "supports:" in rec_lines else []
    sup = [l for l in sup[:next((i for i, l in enumerate(sup) if not l.startswith("- ")), len(sup))]]
    if rec is None or source is None or any(w not in rec_lines for w in want) \
            or "- CLM-PORTMAP-MDECPP" not in sup:
        failures.append(f"A2: {LEAD_ID} is not a passing decision by the lead pinning {LEAD_SOURCE}")
    elif LEAD_QUOTE not in source.decode("utf-8", "replace") or "Date: 2026-12-12" not in source.decode():
        failures.append(f"A2: {LEAD_SOURCE} does not quote the statement with its date")
    for f, needle in (("CMakeLists.txt", "Modified from https://github.com/mfem/mfem/"),
                      ("config/cmake/modules/MdeCppCmakeUtilities.cmake", "# Modified from # https://github.com/mfem/mfem/"),
                      ("config/test.mk", "Copyright (c) 2010-2025, Lawrence Livermore National Security, LLC"),
                      ("config/test.mk", "terms of the BSD-3 license"),
                      ("config/cmake/modules/FindMKL.cmake", "# Distributed under the OSI-approved BSD 3-Clause License."),
                      ("config/cmake/modules/FindMKL.cmake", "https://cmake.org/licensing"),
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
**Status: Apache-2.0. MdeCpp is a source IMCE may copy from, except the
third-party files of item 5.**

### Evidence at `{pin}`

1. `LICENSE` is the Apache License, Version 2.0, January 2004,
   SHA-256 `{sha}`:
   the `asc-*` licence text with CRLF line endings.
2. {team} files carry the line `{MDE_TEAM}` and {xmu}
   carry `Copyright (C) 2025, Xiamen University, School of Mathematical
   Sciences.`; both lines continue `All rights reserved. See files LICENSE
   for details.` No file carries an SPDX identifier.
3. `README.md` names the team as Yi CAI and Liang PAN.
4. The project lead, owner of the MdeCpp repository on GitHub
   (`escapetiger`), stated on 12 December 2026: "{LEAD_QUOTE}"
   ("All rights in MdeCpp are my own."). The statement is recorded as
   `{LEAD_ID}`, a decision by the lead, with its context in
   `{LEAD_SOURCE}`. It
   covers the files of item 2, the {xmu} Xiamen University files included:
   their rights are the lead's, licensed under item 1. It also backs the
   sentence of [ADR 0001](decisions/0001-founding-decisions.md) decision 1
   that "all MdeCpp authors have agreed to Apache-2.0".
5. Parts of MdeCpp come from third parties under their own terms, which
   the statement of item 4 does not cover:
   `CMakeLists.txt` and `config/cmake/modules/MdeCppCmakeUtilities.cmake`
   say they were modified from MFEM; `config/test.mk` carries a Lawrence
   Livermore National Security copyright and a BSD-3 notice;
   `config/cmake/modules/FindMKL.cmake` is distributed under CMake's BSD
   3-Clause licence; `random/generator.h` contains a PCG32 implementation
   credited to Melissa O'Neill under Apache-2.0; `random/data/sobol.txt`
   holds only direction-number assignments and `random/data/sobol.bin`
   exactly those values, and neither states their origin. The six files
   other than `random/generator.h` are excluded from copying; the PCG32
   code is cleared under its own Apache-2.0 terms and keeps its
   attribution.

### Decision
"""


def check_docs(docs, refs, lead, failures):
    """docs: dict path -> text of the IMCE files read; lead: (record text, source bytes)."""
    portmap, notice = docs["docs/port-map.md"], docs["NOTICE"]
    pins = read_lock(docs["docs/references.lock"])
    modules = baseline_modules(docs["docs/architecture/modules.csv"])
    if sorted(pins) != sorted(CLEARED):
        failures.append(f"lock: sources {sorted(pins)} != classified sources")
        return
    licences = {}
    for name, (_, commit) in pins.items():
        raw = git(refs / name, "show", f"{commit}:LICENSE", binary=True)
        licences[name] = (licence_of(raw.decode("utf-8", "replace")), hashlib.sha256(raw).hexdigest())
    for name in CLEARED:
        if licences[name][0] not in PERMISSIVE:
            failures.append(f"spec: {name} classified cleared but its licence is {licences[name][0]}")

    # Section 2: the sources table, rendered from the lock and the LICENSE blobs.
    sec2 = section(portmap, "2. Sources")
    if sec2 is None:
        failures.append("sources: heading '## 2. Sources' missing or repeated")
    else:
        _, source = table(sec2, "sources", failures)
        if source is not None and source != expected_sources_table(pins, licences):
            failures.append("sources: section 2 table differs from the rendered table")

    # Section 4: the port map.
    asc_pin, mde_pin = pins["asc-cpp"][1], pins["MdeCpp"][1]
    sec4 = section(portmap, "4. Port map")
    rows = None
    if sec4 is None:
        failures.append("map: heading '## 4. Port map' missing or repeated")
    else:
        rows, _ = table(sec4, "map", failures)
    if rows is not None:
        head, rows = rows[0], rows[1:]
        if head != ["Module", "Decision", f"asc-cpp at `{asc_pin}`", f"MdeCpp at `{mde_pin}`", "Notes"]:
            failures.append(f"map: heading {head} does not name the lock commits")
        seen = collections.Counter()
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
                    for p in paths:
                        if not exists_at(refs / repo, pin, p):
                            failures.append(f"map: {mod}: {repo}:{p} absent at pin")
                        if action == "port" and repo == "MdeCpp" and any(
                                x == p or x.startswith(p + "/") for x in MDECPP_EXCLUDED):
                            failures.append(f"map: {mod}: ports excluded MdeCpp file(s) under {p}")
        if seen != collections.Counter(modules):
            failures.append(f"map: module rows {sorted(seen.elements())} != baseline modules")

    # Section 3: status and evidence items, every fact verified, then the source compared.
    team, xmu = verify_mdecpp_facts(refs, pins, licences, docs, lead, failures)
    sec3 = section(portmap, "3. MdeCpp licence status")
    if sec3 is None or "### Decision" not in sec3:
        failures.append("A2: section 3 or its Decision heading missing or repeated")
    else:
        source = "\n".join(sec3[:sec3.index("### Decision") + 1]) + "\n"
        if source != expected_section3_head(mde_pin, licences["MdeCpp"][1], team, xmu):
            failures.append("A2: section 3 status or evidence items differ from the verified text")

    # A3: NOTICE from its first byte through the "Carried-over code" banner.
    if not notice.startswith(expected_notice(pins, licences)):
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


def _move_assess(s):
    row = re.search(r"^\| `engine\.assess` .*\n", s, re.M).group(0)
    return s.replace(row, row.replace("`engine.assess`", "`engine.extra2`")) + "\n" + row


PM = "docs/port-map.md"
ADR = "docs/decisions/0001-founding-decisions.md"
MDE_PIN_TEXT = "29ceef487397beb5d65022a3757cd20f03abf60e"
DOC_MUTANTS = [
    ("drop a module row", PM, lambda s: re.sub(r"^\| `engine\.assess` .*\n", "", s, flags=re.M)),
    ("duplicate a module row", PM, lambda s: re.sub(r"^(\| `engine\.run` .*\n)", r"\1\1", s, flags=re.M)),
    ("move a row out of section 4, unknown module in its place", PM, _move_assess),
    ("module name with a dash", PM, lambda s: s.replace("| `engine.record` |", "| `engine-record` |")),
    ("broken delimiter row in section 4", PM, lambda s: s.replace("| Notes |\n|---|---|---|---|---|", "| Notes |\n|---|---|---|---|", 1)),
    ("old MdeCpp commit in map heading", PM, lambda s: s.replace(f"MdeCpp at `{MDE_PIN_TEXT}`", "MdeCpp at `f6294e9079262682ce63ae7ff2d8a643e658bf5d`")),
    ("nonexistent reference path", PM, lambda s: s.replace("`include/asc/core/status.h`", "`include/asc/core/state.h`", 1)),
    ("decision inconsistent with entries", PM, lambda s: s.replace("| `foundation.core` | port |", "| `foundation.core` | rewrite |")),
    ("unknown decision", PM, lambda s: s.replace("| `engine.select` | rewrite |", "| `engine.select` | new |")),
    ("port an excluded MdeCpp file", PM, lambda s: s.replace("| `solvers.common` | rewrite | none | none |", "| `solvers.common` | port | none | port: `config/test.mk` |")),
    ("port the excluded MdeCpp config directory", PM, lambda s: s.replace("| `solvers.common` | rewrite | none | none |", "| `solvers.common` | port | none | port: `config` |")),
    ("section 2 table drops MdeCpp", PM, lambda s: re.sub(r"^\| MdeCpp \| .*\n", "", s, count=1, flags=re.M)),
    ("section 2 marks MdeCpp GPL-3.0", PM, lambda s: re.sub(r"(\| MdeCpp \| `[0-9a-f]+` \| )Apache-2.0", r"\1GPL-3.0", s)),
    ("section 2 marks MdeCpp not cleared", PM, lambda s: s.replace("| cleared, except the third-party files of section 3 |", "| not cleared |")),
    ("section 2 marks asc-cmake not cleared", PM, lambda s: re.sub(r"(\| asc-cmake \|.*\| )cleared \|", r"\1not cleared |", s)),
    ("section 3 wrong header count", PM, lambda s: s.replace("182 files carry", "181 files carry")),
    ("section 3 old evidence commit", PM, lambda s: s.replace(f"### Evidence at `{MDE_PIN_TEXT}`", "### Evidence at `f6294e9079262682ce63ae7ff2d8a643e658bf5d`")),
    ("section 3 wrong licence hash", PM, lambda s: s.replace("   SHA-256 `1eb85fc9", "   SHA-256 `2eb85fc9")),
    ("section 3 status says not established", PM, lambda s: s.replace("**Status: Apache-2.0.", "**Status: not established as Apache-2.0.")),
    ("section 3 wrong Xiamen holder", PM, lambda s: s.replace("carry `Copyright (C) 2025, Xiamen University", "carry `Copyright (C) 2025, Fudan University")),
    ("section 3 lead statement altered", PM, lambda s: s.replace(LEAD_QUOTE, "MdeCpp部分权利是我自己的。")),
    ("section 3 says the statement covers the MFEM files", PM, lambda s: s.replace("the statement of item 4 does not cover:", "the statement of item 4 also covers:")),
    ("section 3 clears the Sobol data", PM, lambda s: s.replace("The six files\n   other than `random/generator.h` are excluded", "The four files\n   other than `random/generator.h` and the Sobol data are excluded")),
    ("section 3 drops FindMKL", PM, lambda s: s.replace("   `config/cmake/modules/FindMKL.cmake` is distributed under CMake's BSD\n   3-Clause licence;", "")),
    ("section 3 heading repeated", PM, lambda s: s.replace("## 4. Port map\n", "## 3. MdeCpp licence status\n\nCleared without exception.\n\n## 4. Port map\n", 1)),
    ("ADR 0001 agreement sentence removed", ADR, lambda s: s.replace(" All MdeCpp authors have\n   agreed to Apache-2.0.", "")),
    ("ADR 0001 agreement moved out of the Decision section", ADR, lambda s: s.replace(" All MdeCpp authors have\n   agreed to Apache-2.0.", "").replace("## Consequences\n", "## Consequences\n\nAll MdeCpp authors have agreed to Apache-2.0.\n")),
    ("NOTICE drops MdeCpp", "NOTICE", lambda s: re.sub(r"\nMdeCpp\n  Source:[^\n]*\n  Commit:[^\n]*\n  Licence:[^\n]*\n  Note:[^\n]*\n(            [^\n]*\n)+", "\n", s, count=1)),
    ("NOTICE marks MdeCpp not cleared", "NOTICE", lambda s: s.replace("\nMdeCpp\n  Source:", "\nNot cleared:\n\nMdeCpp\n  Source:", 1)),
    ("NOTICE MdeCpp at the old commit", "NOTICE", lambda s: s.replace(f"Commit:   {MDE_PIN_TEXT}", "Commit:   f6294e9079262682ce63ae7ff2d8a643e658bf5d")),
    ("NOTICE drops the MdeCpp Sobol exclusion", "NOTICE", lambda s: s.replace("            random/data/sobol.txt and random/data/sobol.bin (origin not\n            stated). ", "            ")),
    ("NOTICE drops asc-cpp", "NOTICE", lambda s: re.sub(r"\nasc-cpp\n  Source:   https://github.com/AI4SciComp/asc-cpp\n  Commit:   956a0c98a54daf271ea7369aae6874c08667412a\n  Licence:  Apache-2.0\n  Note:[^\n]*\n[^\n]*\n[^\n]*\n", "\n", s, count=1)),
    ("NOTICE wrong MdeMat commit", "NOTICE", lambda s: s.replace("e223978f52bd30519488f24e7e8f0d52409e9d18", "e223978f52bd30519488f24e7e8f0d52409e9d19")),
    ("NOTICE wrong asc-os licence", "NOTICE", lambda s: s.replace("Commit:   8f01fd8e13b5fba055ddebe1e1f740e402550cae\n  Licence:  Apache-2.0", "Commit:   8f01fd8e13b5fba055ddebe1e1f740e402550cae\n  Licence:  MIT")),
    ("NOTICE extra entry before Carried-over code", "NOTICE", lambda s: s.replace("\n" + BANNER + "\nCarried-over code", "\nasc-xde\n  Source:   https://github.com/AI4SciComp/asc-xde\n  Commit:   0000000000000000000000000000000000000000\n  Licence:  MIT\n\n" + BANNER + "\nCarried-over code", 1)),
    ("NOTICE drops MdeMat third_party exclusion", "NOTICE", lambda s: s.replace("third_party/ is excluded", "third_party/ is included")),
]
LEAD_MUTANTS = [
    ("lead record missing", lambda r, s: (None, s)),
    ("lead record by claude", lambda r, s: (r.replace("\nby: lead\n", "\nby: claude\n"), s)),
    ("lead record type test", lambda r, s: (r.replace("\ntype: decision\n", "\ntype: test\n"), s)),
    ("lead record failing", lambda r, s: (r.replace("\nverdict: pass\n", "\nverdict: fail\n"), s)),
    ("lead record supports another claim", lambda r, s: (r.replace("- CLM-PORTMAP-MDECPP", "- CLM-PORTMAP-MAP"), s)),
    ("lead source altered after recording", lambda r, s: (r, s + b"\n")),
    ("lead source without the statement", lambda r, s: (r, s.replace(LEAD_QUOTE.encode(), "MdeCpp部分权利是我自己的。".encode()))),
    ("lead source without the statement, record re-pinned", lambda r, s: _repin(r, s, s.replace(LEAD_QUOTE.encode(), "MdeCpp部分权利是我自己的。".encode()))),
    ("lead source without its date, record re-pinned", lambda r, s: _repin(r, s, s.replace(b"Date: 2026-12-12", b"Date: unknown"))),
]


def _repin(record, old, new):
    """A record and source changed together, so only the source's content is wrong."""
    return (record.replace(hashlib.sha256(old).hexdigest(), hashlib.sha256(new).hexdigest()), new)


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
            (PM, "NOTICE", "docs/references.lock", "docs/architecture/modules.csv", ADR)}
    rec_path = f"research/evidence/{LEAD_ID}.yaml"
    lead = (git(root, "show", f"{head}:{rec_path}") if exists_at(root, head, rec_path) else None,
            git(root, "show", f"{head}:{LEAD_SOURCE}", binary=True) if exists_at(root, head, LEAD_SOURCE) else None)
    pins = read_lock(docs["docs/references.lock"])
    for name, (_, commit) in pins.items():
        git(refs / name, "cat-file", "-e", f"{commit}^{{commit}}")

    failures = []
    check_docs(docs, refs, lead, failures)
    lines = mdecpp_lines(refs, pins["MdeCpp"][1])
    hits, idents = scan(tree, lines)
    if hits:
        failures.append(f"A2: MdeCpp lines found in IMCE: {hits[:10]}")
    if idents:
        failures.append(f"A2: MdeCpp identifiers found in IMCE: {idents[:10]}")

    mutants = []
    variants = [(n, {**docs, t: f(docs[t])}, lead) for n, t, f in DOC_MUTANTS]
    variants += [(n, docs, f(*lead) if lead[0] is not None and lead[1] is not None else lead)
                 for n, f in LEAD_MUTANTS]
    for name, mdocs, mlead in variants:
        applied = mdocs != docs or mlead != lead
        mf = []
        try:
            check_docs(mdocs, refs, mlead, mf)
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
        "lead_record": {"id": LEAD_ID, "source": LEAD_SOURCE,
                        "source_sha256": hashlib.sha256(lead[1]).hexdigest() if lead[1] is not None else None},
        "failures": failures,
        "copy_scan": {"rule": f"MdeCpp code and build lines of >= {MIN_LEN} characters after collapsing "
                              "white space, comment lines excluded; every IMCE file of the commit outside research/",
                      "mdecpp_significant_lines": len(lines), "imce_files_scanned": len(tree),
                      "common_lines": hits, "mdecpp_identifiers": idents},
        "mutants": mutants,
        "scanned_manifest": manifest,
    }
    out.write_text(json.dumps(report, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(report["result"], "commit", head, "failures:", len(failures), "mutants refused:",
          sum(m["applied"] and m["refused"] for m in mutants), "/", len(mutants))
    for f in failures:
        print("  failure:", f)
    for m in mutants:
        if not (m["applied"] and m["refused"]):
            print("  mutant not refused:", m["mutant"], "applied" if m["applied"] else "not applied")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
