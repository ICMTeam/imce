#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Checks ADR 0016 and the providers named in docs/capabilities.yaml (A2).

Usage: check_providers.py --root <imce-root>

Fails unless ADR 0016 is Accepted and its Decision table has exactly one
row for each of LAPACK, cuBLAS, cuSOLVER, cuSPARSE, FFTW, cuFFT, HDF5 and
OpenMP, each with the option IMCE_WITH_<NAME> defaulting to OFF, an IMCE
implementation that names foundation modules of
docs/architecture/modules.csv, and an owning context (the node that
implements the provider and its parity test) that builds each of those
modules (its `modules`) or extends it: one of its outputs lies strictly
inside an output of a (transitive) input context that builds the module,
which keeps the module. The owning context has an output under foundation/,
its other outputs being interface files under research/interfaces/; unless the record
states that IMCE's release artifacts are built with FFTW OFF; and unless
the providers named by capabilities are exactly the ADR's providers other
than OpenMP (a backend there), each named only by capabilities its ADR
node owns. It checks the record's form and its agreement with the
contexts and the manifest, not that the providers are built.
"""

from __future__ import annotations

import argparse
import csv
import re
import sys
from pathlib import Path

import yaml

ADR = "docs/decisions/0016-numerical-providers.md"
PROVIDERS = ["LAPACK", "cuBLAS", "cuSOLVER", "cuSPARSE", "FFTW", "cuFFT", "HDF5", "OpenMP"]
FFTW_RELEASE = "IMCE's release artifacts (H4) are built with FFTW OFF"
COLUMNS = ["Provider", "Kind", "Licence", "CMake option", "Default",
           "IMCE implementation without it", "Node"]


def cells(line: str) -> list[str]:
    return [c.strip() for c in line.strip().strip("|").split("|")]


def decision_table(text: str) -> tuple[list[str], list[list[str]]]:
    lines = text.splitlines()
    if "## Decision" not in lines:
        return [], []
    body = lines[lines.index("## Decision") + 1:]
    header: list[str] = []
    rows: list[list[str]] = []
    for line in body:
        if line.startswith("## "):
            break
        if line.startswith("|"):
            if not header:
                header = cells(line)
            elif not re.fullmatch(r"\|(\s*-+\s*\|)+", line.strip()):
                rows.append(cells(line))
        elif header:
            break
    return header, rows


def check(root: Path) -> list[str]:
    failures: list[str] = []
    text = (root / ADR).read_text(encoding="utf-8")
    if not re.search(r"^\| Status \| Accepted \|$", text, re.MULTILINE):
        failures.append(f"{ADR}: status is not Accepted")
    header, rows = decision_table(text)
    if header != COLUMNS:
        return failures + [f"{ADR}: Decision table columns must be {COLUMNS}"]
    if FFTW_RELEASE not in " ".join(text.split()):
        failures.append(f"{ADR}: does not state that {FFTW_RELEASE}")
    with (root / "docs/architecture/modules.csv").open(encoding="utf-8") as f:
        modules = {r["id"] for r in csv.DictReader(f)}
    contexts: dict[str, list[str]] = {}
    builds: dict[str, list[str]] = {}
    inputs: dict[str, list[str]] = {}
    for f in (root / "research/contexts").glob("CTX-*.yaml"):
        d = yaml.safe_load(f.read_text(encoding="utf-8"))
        contexts[d["id"]] = (d.get("outputs") or {}).get("paths", []) or []
        builds[d["id"]] = d.get("modules") or []
        inputs[d["id"]] = d.get("inputs") or []

    def upstream(node: str) -> set[str]:
        seen: set[str] = set()
        todo = list(inputs.get(node, []))
        while todo:
            c = todo.pop()
            if c not in seen:
                seen.add(c)
                todo += inputs.get(c, [])
        return seen

    def extends(node: str, module: str) -> bool:
        # An output of node strictly inside an output of an input that builds module.
        return any(p.startswith(q + "/")
                   for c in upstream(node) if module in builds.get(c, [])
                   for q in contexts.get(c, []) for p in contexts[node])
    names = [r[0] for r in rows]
    if sorted(names) != sorted(PROVIDERS) or len(set(names)) != len(names):
        failures.append(f"{ADR}: providers {names}, expected one row each of {PROVIDERS}")
    node_of: dict[str, str] = {}
    for r in rows:
        if len(r) != len(COLUMNS):
            failures.append(f"{ADR}: row {r[0]} has {len(r)} columns")
            continue
        name, _, licence, option, default, impl, node = r
        if option != f"`IMCE_WITH_{name.upper()}`":
            failures.append(f"{ADR}: {name}: option must be `IMCE_WITH_{name.upper()}`")
        if default != "OFF":
            failures.append(f"{ADR}: {name}: default must be OFF")
        if not licence:
            failures.append(f"{ADR}: {name}: licence is empty")
        named = re.findall(r"`(foundation\.[a-z_]+)`", impl)
        if not named or any(m not in modules for m in named):
            failures.append(f"{ADR}: {name}: the IMCE implementation must name foundation modules")
        if node not in contexts:
            failures.append(f"{ADR}: {name}: node {node} is not a context")
        else:
            outs = contexts[node]
            if not any(p.startswith("foundation/") for p in outs) or any(
                    not p.startswith("foundation/") and not p.startswith("research/interfaces/")
                    for p in outs):
                failures.append(f"{ADR}: {name}: node {node} must have an output under "
                                "foundation/ and no other outputs than interface files")
            for m in named:
                if m not in builds[node] and not extends(node, m):
                    failures.append(f"{ADR}: {name}: node {node} does not build {m} nor extend it "
                                    "inside an input's output")
        node_of[name.lower()] = node
    manifest = yaml.safe_load((root / "docs/capabilities.yaml").read_text(encoding="utf-8"))
    used: set[str] = set()
    for e in manifest["capabilities"]:
        for p in e.get("providers", []) or []:
            used.add(p)
            if p in node_of and e["owner"] != node_of[p]:
                failures.append(f"capability {e['id']}: provider {p} belongs to {node_of[p]}, "
                                f"not {e['owner']}")
    expected = {p.lower() for p in PROVIDERS if p != "OpenMP"}
    if used != expected:
        failures.append(f"docs/capabilities.yaml: providers named {sorted(used)}, "
                        f"expected {sorted(expected)}")
    return failures


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--root", required=True)
    root = Path(parser.parse_args().root).resolve()
    failures = check(root)
    for f in failures:
        print(f"FAIL {f}")
    if failures:
        print(f"{len(failures)} failure(s)")
        return 1
    print(f"OK: ADR 0016 decides {len(PROVIDERS)} optional providers, OFF by default, "
          "each behind a foundation implementation; the manifest agrees")
    return 0


if __name__ == "__main__":
    sys.exit(main())
