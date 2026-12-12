#!/usr/bin/env python3
"""Checks docs/port-map.md and NOTICE against the pinned reference repositories.

Usage: check_portmap.py <imce-root> <refs-root> <out.json>

Expected values come from modules.csv, docs/references.lock and the Git
objects of the reference repositories at their pinned commits, never from
the port map itself. Mutants of the port map and NOTICE are checked too:
each must be refused. Exit 0 only if every check passes and every mutant
is refused.
"""
import collections
import hashlib
import json
import pathlib
import re
import subprocess
import sys

DECISIONS = {"port", "rewrite", "drop"}


def git(repo, *args, binary=False):
    out = subprocess.run(["git", "-C", str(repo), *args], capture_output=True, check=True).stdout
    return out if binary else out.decode("utf-8", "replace")


def exists_at(repo, commit, path):
    return subprocess.run(["git", "-C", str(repo), "cat-file", "-e", f"{commit}:{path}"],
                          capture_output=True).returncode == 0


def read_lock(root):
    pins = {}
    for line in (root / "docs/references.lock").read_text().splitlines():
        if line.strip() and not line.startswith("#"):
            name, url, commit = line.split()
            pins[name] = (url, commit)
    return pins


def baseline_modules(root):
    import csv
    with open(root / "docs/architecture/modules.csv", newline="") as f:
        return [r["id"] for r in csv.DictReader(f) if r["tier"] == "baseline"]


def licence_of(text):
    head = text[:400]
    if "GNU GENERAL PUBLIC LICENSE" in head and "Version 3" in head:
        return "GPL-3.0"
    if "Apache License" in head and "Version 2.0" in head:
        return "Apache-2.0"
    if head.startswith("MIT License"):
        return "MIT"
    return "unknown"


def parse_cell(cell):
    """'port: `a`, `b`; drop: `c`' -> [('port', ['a','b']), ('drop', ['c'])]; 'none' -> []."""
    cell = cell.strip()
    if cell == "none":
        return []
    entries = []
    for seg in cell.split("; "):
        m = re.fullmatch(r"(port|rewrite|drop): (`[^`]+`(?:, `[^`]+`)*)", seg)
        if not m:
            raise ValueError(f"malformed cell segment: {seg!r}")
        entries.append((m.group(1), re.findall(r"`([^`]+)`", m.group(2))))
    return entries


def check(root, refs, portmap, notice, failures):
    pins = read_lock(root)
    modules = baseline_modules(root)
    licences = {}
    for name, (_, commit) in pins.items():
        raw = git(refs / name, "show", f"{commit}:LICENSE", binary=True)
        licences[name] = (licence_of(raw.decode("utf-8", "replace")), hashlib.sha256(raw).hexdigest())

    # Section 2: sources table agrees with the pinned LICENSE blobs.
    src_rows = re.findall(r"^\| (\S+) \| `([0-9a-f]{40})` \| ([^|]+) \| `([0-9a-f]{64})` \| ([^|]+) \|$",
                          portmap, re.M)
    seen = set()
    for name, commit, lic, sha, copying in src_rows:
        seen.add(name)
        if name not in pins:
            failures.append(f"sources: {name} not in references.lock")
            continue
        if commit != pins[name][1]:
            failures.append(f"sources: {name} commit {commit} != lock")
        if lic.strip() != licences[name][0]:
            failures.append(f"sources: {name} licence {lic.strip()} != {licences[name][0]}")
        if sha != licences[name][1]:
            failures.append(f"sources: {name} LICENSE hash mismatch")
        cleared = copying.strip().startswith("cleared")
        if cleared and licences[name][0] not in ("Apache-2.0", "MIT"):
            failures.append(f"sources: {name} cleared under {licences[name][0]}")
    if seen != set(pins):
        failures.append(f"sources: table names {sorted(seen)} != lock {sorted(pins)}")

    # Section 4: port map rows.
    asc_pin, mde_pin = pins["asc-cpp"][1], pins["MdeCpp"][1]
    head = re.search(r"^\| Module \| Decision \| asc-cpp at `([0-9a-f]{40})` \| MdeCpp at `([0-9a-f]{40})` \| Notes \|$",
                     portmap, re.M)
    if not head:
        failures.append("map: heading row missing")
        return
    if head.group(1) != asc_pin or head.group(2) != mde_pin:
        failures.append("map: heading commits differ from references.lock")
    rows = re.findall(r"^\| `([a-z_.]+)` \| (\w+) \| ([^|]+) \| ([^|]+) \| [^|]+ \|$", portmap, re.M)
    counts = collections.Counter(r[0] for r in rows)
    for mod in modules:
        if counts[mod] != 1:
            failures.append(f"map: {mod} appears {counts[mod]} times")
    for mod in counts:
        if mod not in modules:
            failures.append(f"map: {mod} is not a baseline module")
    for mod, decision, asc_cell, mde_cell in rows:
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
        for action, paths in mde:
            if action == "port":
                failures.append(f"map: {mod} ports from MdeCpp, which is not cleared")
        for repo, pin, entries in (("asc-cpp", asc_pin, asc), ("MdeCpp", mde_pin, mde)):
            for _, paths in entries:
                for p in paths:
                    if not exists_at(refs / repo, pin, p):
                        failures.append(f"map: {mod}: {repo}:{p} absent at pin")

    # Section 3: MdeCpp licence facts.
    mde = refs / "MdeCpp"
    if licences["MdeCpp"][0] == "Apache-2.0":
        failures.append("A2: MdeCpp is Apache-2.0 at the pin; the record says otherwise")
    m = re.search(r"(\d+) files carry the line `Copyright \(C\) 2025, MdeCpp team\.` and (\d+)\s+carry `Copyright",
                  portmap)
    team = len(git(mde, "grep", "-l", "Copyright (C) 2025, MdeCpp team.", mde_pin).split())
    xmu = len(git(mde, "grep", "-l", "Copyright (C) 2025, Xiamen University, School of Mathematical Sciences.",
                  mde_pin).split())
    if not m or (int(m.group(1)), int(m.group(2))) != (team, xmu):
        failures.append(f"A2: header counts in record != ({team}, {xmu})")
    if "**Status: not established as Apache-2.0. MdeCpp is not a source IMCE may\ncopy from.**" not in portmap:
        failures.append("A2: status sentence missing")

    # A3: NOTICE lists exactly the cleared sources, with lock commits and licences.
    m = re.search(r"Sources cleared for copying\n=+\n(.*?)\n=+\n", notice, re.S)
    if not m:
        failures.append("A3: NOTICE section missing")
        return
    section = m.group(1)
    cleared_part, _, not_cleared_part = section.partition("\nNot cleared:\n")
    listed = {}
    for blk in re.finditer(r"^(\S+)\n  Source:\s+(\S+)\n  Commit:\s+([0-9a-f]{40})\n  Licence:\s+(\S+)",
                           cleared_part, re.M):
        listed[blk.group(1)] = blk.groups()[1:]
    cleared_in_map = {name for name, _, _, _, c in src_rows if c.strip().startswith("cleared")}
    if set(listed) != cleared_in_map:
        failures.append(f"A3: NOTICE cleared {sorted(listed)} != port map cleared {sorted(cleared_in_map)}")
    for name, (url, commit, lic) in listed.items():
        if name not in pins:
            failures.append(f"A3: {name} not pinned")
            continue
        if pins[name][0].removesuffix(".git") != url or pins[name][1] != commit:
            failures.append(f"A3: {name} source or commit differs from lock")
        if lic != licences[name][0]:
            failures.append(f"A3: {name} licence {lic} != {licences[name][0]}")
    ported_from = {"asc-cpp"} if any("port" in [a for a, _ in parse_cell(r[2])] for r in rows) else set()
    for name in ported_from - set(listed):
        failures.append(f"A3: map ports from {name}, not cleared in NOTICE")
    if "MdeCpp" in listed or not re.search(r"^MdeCpp\n  Source:", not_cleared_part, re.M):
        failures.append("A3: MdeCpp not listed as not cleared")


def scan_copies(root, refs, pins, failures, report):
    """No MdeCpp code line (>= 40 chars, not a comment) in any IMCE file Git lists outside research/,
    and no MdeCpp identifier outside Markdown (documents may name MdeCpp symbols in prose)."""
    mde, pin = refs / "MdeCpp", pins["MdeCpp"][1]
    lines = set()
    for f in git(mde, "ls-tree", "-r", "--name-only", pin).split("\n"):
        if not re.search(r"(\.(h|cc|cu|cmake|txt|mk|py|in)|Makefile)$", f):
            continue
        for l in git(mde, "show", f"{pin}:{f}").splitlines():
            n = re.sub(r"\s+", " ", l).strip()
            if len(n) >= 40 and not n.startswith(("//", "#", "*", "/*")):
                lines.add(n)
    files = [f for f in git(root, "ls-files", "--cached", "--others", "--exclude-standard").split("\n") if f and not f.startswith("research/")]
    hits, idents = [], []
    for f in files:
        p = root / f
        if p.is_symlink() or not p.is_file():
            continue
        text = p.read_bytes().decode("utf-8", "replace")
        for i, l in enumerate(text.splitlines(), 1):
            if re.sub(r"\s+", " ", l).strip() in lines:
                hits.append(f"{f}:{i}")
            if not f.endswith(".md") and re.search(r"\bMDECPP_\w+|\bmdecpp::", l):
                idents.append(f"{f}:{i}")
    report["copy_scan"] = {"mdecpp_lines": len(lines), "imce_files": len(files),
                           "common_lines": hits, "mdecpp_identifiers": idents}
    if hits:
        failures.append(f"A2: MdeCpp lines found in IMCE: {hits[:10]}")
    if idents:
        failures.append(f"A2: MdeCpp identifiers found in IMCE: {idents[:10]}")


MUTANTS = [
    ("drop a module row", "pm", lambda s: re.sub(r"^\| `engine\.assess` .*\n", "", s, flags=re.M)),
    ("duplicate a module row", "pm", lambda s: re.sub(r"^(\| `engine\.run` .*\n)", r"\1\1", s, flags=re.M)),
    ("wrong MdeCpp commit in heading", "pm", lambda s: s.replace("MdeCpp at `f6294e9079262682ce63ae7ff2d8a643e658bf5d`", "MdeCpp at `" + "0" * 40 + "`")),
    ("port from MdeCpp", "pm", lambda s: s.replace("rewrite: `odeint/explicit.h`", "port: `odeint/explicit.h`", 1)),
    ("nonexistent reference path", "pm", lambda s: s.replace("`include/asc/core/status.h`", "`include/asc/core/state.h`", 1)),
    ("decision inconsistent with entries", "pm", lambda s: s.replace("| `foundation.core` | port |", "| `foundation.core` | rewrite |")),
    ("unknown decision", "pm", lambda s: s.replace("| `engine.select` | rewrite |", "| `engine.select` | new |")),
    ("MdeCpp claimed Apache-2.0", "pm", lambda s: s.replace("| MdeCpp | `f6294e9079262682ce63ae7ff2d8a643e658bf5d` | GPL-3.0 |", "| MdeCpp | `f6294e9079262682ce63ae7ff2d8a643e658bf5d` | Apache-2.0 |")),
    ("MdeCpp marked cleared", "pm", lambda s: s.replace("| `230184f60bae2feaf244f10a8bac053c8ff33a183bcc365b4d8b876d2b7f4809` | not cleared |", "| `230184f60bae2feaf244f10a8bac053c8ff33a183bcc365b4d8b876d2b7f4809` | cleared |")),
    ("wrong header count", "pm", lambda s: s.replace("182 files carry", "181 files carry")),
    ("NOTICE drops asc-cpp", "notice", lambda s: re.sub(r"\nasc-cpp\n  Source:   https://github.com/AI4SciComp/asc-cpp\n  Commit:   956a0c98a54daf271ea7369aae6874c08667412a\n  Licence:  Apache-2.0\n", "\n", s, count=1)),
    ("NOTICE wrong MdeMat commit", "notice", lambda s: s.replace("e223978f52bd30519488f24e7e8f0d52409e9d18", "e223978f52bd30519488f24e7e8f0d52409e9d19")),
    ("NOTICE wrong licence", "notice", lambda s: s.replace("Commit:   8f01fd8e13b5fba055ddebe1e1f740e402550cae\n  Licence:  Apache-2.0", "Commit:   8f01fd8e13b5fba055ddebe1e1f740e402550cae\n  Licence:  MIT")),
    ("NOTICE clears MdeCpp", "notice", lambda s: s.replace("\nNot cleared:\n", "\n")),
]


def main():
    root, refs, out = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2]), pathlib.Path(sys.argv[3])
    portmap = (root / "docs/port-map.md").read_text()
    notice = (root / "NOTICE").read_text()
    pins = read_lock(root)
    for name, (_, commit) in pins.items():
        git(refs / name, "cat-file", "-e", f"{commit}^{{commit}}")
    report = {"pins": {k: v[1] for k, v in pins.items()}}
    failures = []
    check(root, refs, portmap, notice, failures)
    scan_copies(root, refs, pins, failures, report)
    report["failures"] = failures
    mutants = []
    for name, target, fn in MUTANTS:
        pm, nt = (fn(portmap), notice) if target == "pm" else (portmap, fn(notice))
        changed = (pm != portmap) or (nt != notice)
        mf = []
        try:
            check(root, refs, pm, nt, mf)
        except Exception as e:  # a crash is not a refusal
            mf = []
            changed = False
            name += f" (crashed: {e})"
        mutants.append({"mutant": name, "applied": changed, "refused": bool(mf), "reasons": mf[:3]})
    report["mutants"] = mutants
    ok = not failures and all(m["applied"] and m["refused"] for m in mutants)
    report["modules_checked"] = len(baseline_modules(root))
    report["result"] = "pass" if ok else "fail"
    out.write_text(json.dumps(report, indent=2) + "\n")
    print(report["result"], "failures:", len(failures), "mutants refused:",
          sum(m["applied"] and m["refused"] for m in mutants), "/", len(mutants))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
