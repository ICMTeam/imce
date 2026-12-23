#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Checks docs/port-map-2.md against the pinned references (CTX-SCOPE-2, A2).

Usage: check_port_map_2.py <imce-root> <refs-root>

<refs-root> holds clones of the references named in docs/references.lock
(tools/fetch-refs.sh). The rules are those of docs/port-map-2.md section 4. Files that
docs/port-map.md itself places under two of its rows are not resolved.
Paths are read from Git objects at the pins, never from working files.
"""

from __future__ import annotations

import re
import subprocess
import sys
from pathlib import Path

SOURCES = ("asc-cpp", "MdeCpp", "MdeMat")
DECISIONS = {"rewrite", "drop"}
LICENCE_FILE = re.compile(
    r"^(LICEN[CS]E[^/]*|COPYING[^/]*|NOTICE[^/]*|THIRD_PARTY[^/]*|COPYRIGHT[^/]*)$", re.IGNORECASE)


def needs_finding(path: str) -> bool:
    """A licence, notice, copying, copyright or third-party file below the
    root (one at the root is the reference's own, in NOTICE), or a
    provenance record anywhere (a name containing "provenance" or a file in
    a directory named `provenance`)."""
    parts = path.split("/")
    if "provenance" in parts[-1].lower() or any(p.lower() == "provenance" for p in parts[:-1]):
        return True
    return len(parts) > 1 and bool(LICENCE_FILE.match(parts[-1]))
CTX = re.compile(r"CTX-[A-Z0-9-]+")


def git(repo: Path, *args: str) -> str:
    return subprocess.run(["git", "-C", str(repo), *args], capture_output=True, check=True,
                          text=True).stdout


def pins(root: Path) -> dict[str, str]:
    found = {}
    for line in (root / "docs/references.lock").read_text(encoding="utf-8").splitlines():
        parts = line.split()
        if parts and not parts[0].startswith("#"):
            found[parts[0]] = parts[2]
    return found


def section(text: str, heading: str) -> str:
    """The lines after the `## ` heading line `heading` up to the next `## ` line."""
    lines = text.splitlines()
    try:
        start = lines.index(heading)
    except ValueError:
        return ""
    body = []
    for line in lines[start + 1:]:
        if line.startswith("## "):
            break
        body.append(line)
    return "\n".join(body)


def ticks(cell: str) -> list[str]:
    return re.findall(r"`([^`]+)`", cell)


def cells(line: str) -> list[str]:
    return [c.strip() for c in line.strip().strip("|").split("|")]


def canonical(path: str) -> bool:
    return bool(path) and not path.startswith("/") and not path.endswith("/") \
        and "//" not in path and all(seg not in (".", "..") for seg in path.split("/"))


def inside(path: str, outer: str) -> bool:
    return path == outer or path.startswith(outer + "/")


def decided_in_port_map(text: str) -> dict[str, set[str]]:
    """Paths docs/port-map.md decides: section 4 columns 3 and 4, section 6."""
    decided: dict[str, set[str]] = {s: set() for s in SOURCES}
    for line in section(text, "## 4. Port map").splitlines():
        if line.startswith("| `"):
            c = cells(line)
            decided["asc-cpp"] |= set(ticks(c[2]))
            decided["MdeCpp"] |= set(ticks(c[3]))
    for line in section(text, "## 6. Reference code outside the baseline modules").splitlines():
        c = cells(line) if line.startswith("|") else []
        if len(c) == 2 and c[0] in SOURCES:
            decided[c[0]] |= set(ticks(c[1]))
    return decided


def parse_map(text: str) -> tuple[dict[str, str], dict[str, list[tuple[list[str], str, str]]]]:
    """Commit per source heading and rows (paths, decision, nodes) of section 3."""
    heads: dict[str, str] = {}
    rows: dict[str, list[tuple[list[str], str, str]]] = {}
    current = None
    for line in section(text, "## 3. Port map").splitlines():
        m = re.fullmatch(r"### (\S+) at `([0-9a-f]{40})`", line)
        if m:
            current = m.group(1)
            if current in heads:
                raise ValueError(f"section 3: {current} has two tables")
            heads[current], rows[current] = m.group(2), []
            continue
        if line.startswith("### "):
            current = None
            continue
        if current and line.startswith("| `"):
            c = cells(line)
            if len(c) != 4:
                raise ValueError(f"section 3, {current}: row without four columns: {line[:60]}")
            rows[current].append((ticks(c[0]), c[1], c[2]))
    return heads, rows


def parse_findings(text: str) -> dict[str, list[str]]:
    found: dict[str, list[str]] = {s: [] for s in SOURCES}
    for line in section(text, "## 2. Licence findings").splitlines():
        c = cells(line) if line.startswith("|") else []
        if len(c) == 5 and c[0] in SOURCES:
            p = ticks(c[1])
            found[c[0]].append(p[0] if len(p) == 1 else "")
    return found


def check(root: Path, refs: Path) -> list[str]:
    failures: list[str] = []
    pin = pins(root)
    contexts = {p.stem for p in (root / "research/contexts").glob("CTX-*.yaml")}
    text = (root / "docs/port-map-2.md").read_text(encoding="utf-8")
    decided = decided_in_port_map((root / "docs/port-map.md").read_text(encoding="utf-8"))
    try:
        heads, rows = parse_map(text)
    except ValueError as exc:
        return [str(exc)]
    if set(heads) != set(SOURCES):
        failures.append(f"section 3: tables {sorted(heads)}, expected {sorted(SOURCES)}")
    findings = parse_findings(text)
    for source in SOURCES:
        if source not in heads:
            continue
        repo, commit = refs / source, pin[source]
        if heads[source] != commit:
            failures.append(f"{source}: heading names {heads[source]}, pin is {commit}")
        files = [f for f in git(repo, "ls-tree", "-r", "-z", "--name-only", commit).split("\0") if f]
        dirs = {"/".join(f.split("/")[:i]) for f in files for i in range(1, f.count("/") + 1)}
        present = set(files) | dirs
        mine: list[str] = []
        for paths, decision, nodes in rows[source]:
            where = f"{source} row {', '.join(paths)[:60]}"
            if not paths:
                failures.append(f"{where}: no path")
            if decision not in DECISIONS:
                failures.append(f"{where}: decision {decision!r} is not rewrite or drop")
            named = CTX.findall(nodes)
            if decision == "drop" and nodes != "none":
                failures.append(f"{where}: a drop row names none")
            if decision == "rewrite":
                if not named or ", ".join(named) != nodes:
                    failures.append(f"{where}: a rewrite row names contexts, comma-separated")
                for n in named:
                    if n not in contexts:
                        failures.append(f"{where}: {n} is not a context")
            for p in paths:
                if not canonical(p):
                    failures.append(f"{source}: path {p!r} is not canonical")
                elif p not in present:
                    failures.append(f"{source}: path {p} does not exist at {commit}")
                mine.append(p)
        for i, p in enumerate(mine):
            for q in mine[i + 1:]:
                if inside(p, q) or inside(q, p):
                    failures.append(f"{source}: {p} and {q} overlap in this page")
            for q in sorted(decided[source]):
                if inside(p, q) or inside(q, p):
                    failures.append(f"{source}: {p} overlaps {q}, decided in docs/port-map.md")
        everything = mine + sorted(decided[source])
        for f in files:
            if not any(inside(f, p) for p in everything):
                failures.append(f"{source}: {f} has no decision")
        for p in findings[source]:
            if not p or not canonical(p) or p not in present:
                failures.append(f"{source}: licence finding path {p!r} missing at {commit}")
        for f in files:
            if needs_finding(f) and not any(inside(f, p) for p in findings[source] if p):
                failures.append(f"{source}: {f} lies in no licence finding of section 2")
    return failures


def main() -> int:
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    root, refs = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
    failures = check(root, refs)
    for f in failures:
        print(f"FAIL {f}")
    if failures:
        print(f"{len(failures)} failure(s)")
        return 1
    heads, rows = parse_map((root / "docs/port-map-2.md").read_text(encoding="utf-8"))
    counts = ", ".join(f"{s}: {sum(len(r[0]) for r in rows[s])} paths in {len(rows[s])} rows"
                       for s in SOURCES)
    print(f"OK: every file of {', '.join(SOURCES)} lies in a path decided by docs/port-map.md "
          f"or docs/port-map-2.md, and no path of the second page overlaps another path of "
          f"either page ({counts})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
