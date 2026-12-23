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
  backend, an owner that is no context;
- a word of a gate's row lies in no entry's `item` (the connectives "and"
  and "then" excepted): a capability of the plan is unlisted;
- a context that builds a module (`modules` in its manifest) owns no
  entry;
- a test file lies in the outputs of a context that owns no entry: an
  implemented capability is unlisted;
- a context whose lifecycle status is `glued` owns an entry but no test
  file: a listed capability has no test.

A test file is a file inside a directory named `tests`, or one whose name
is `test_*.py`, `*_test.py`, `*_test.cc`, `*_test.cpp`, `*_test.cu` or
`*.test.js`/`*.test.ts`/`*.test.mjs`; paths with a `fixtures` segment are
data of a test, not tests. A file belongs to the context with the longest
output path that equals it or contains it (docs/OS.md, "Ownership of
outputs"). Which test covers which capability of an owner is not judged.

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
KEYS = {"id", "gate", "item", "tier", "dimensions", "scalars", "backends", "owner"}
OPTIONAL = {"providers"}
TIERS = {"library", "engine"}
SCALARS = ["double", "float", "complex-double", "complex-float", "integer"]
BACKENDS = ["cpu", "openmp", "cuda"]
PROVIDERS = {"lapack": False, "fftw": False, "hdf5": False,
             "cublas": True, "cusolver": True, "cusparse": True, "cufft": True}
CONNECTIVES = {"and", "then"}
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
    return sorted({p for p in out.decode("utf-8").split("\0") if p})


def is_test_file(path: str) -> bool:
    parts = path.split("/")
    if "fixtures" in parts[:-1]:
        return False
    return "tests" in parts[:-1] or bool(TEST_NAME.search(parts[-1]))


def owner_of(path: str, outputs: list[tuple[str, str]]) -> str | None:
    best, best_len = None, -1
    for out, ctx in outputs:
        if (path == out or path.startswith(out + "/")) and len(out) > best_len:
            best, best_len = ctx, len(out)
    return best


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
    covered = {gate: [False] * len(cell) for gate, cell in rows.items()}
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
            cell = rows[gate]
            for m in re.finditer(re.escape(item), cell):
                for i in range(m.start(), m.end()):
                    covered[gate][i] = True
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
        if e["owner"] not in contexts:
            failures.append(f"{where}: owner {e['owner']} is not a context")
        else:
            owners.add(e["owner"])

    for gate, cell in rows.items():
        for m in re.finditer(r"\w+", cell):
            if m.group(0).lower() in CONNECTIVES:
                continue
            if not all(covered[gate][m.start():m.end()]):
                failures.append(f"PLAN {gate}: '{m.group(0)}' at {m.start()} is in no entry's item")

    for c, data in sorted(contexts.items()):
        if data.get("modules") and c not in owners:
            failures.append(f"{c}: builds {', '.join(data['modules'])} but owns no capability")

    outputs = [(p, c) for c, d in contexts.items()
               for p in (d.get("outputs") or {}).get("paths", []) or []]
    tested: dict[str, int] = {}
    for path in files:
        if not is_test_file(path):
            continue
        owner = owner_of(path, outputs)
        if owner is None:
            failures.append(f"{path}: test file outside every context's outputs")
        elif owner not in owners:
            failures.append(f"{path}: test of {owner}, which owns no capability (unlisted)")
        else:
            tested[owner] = tested.get(owner, 0) + 1
    for c in sorted(owners):
        if status.get(c) == "glued" and not tested.get(c):
            failures.append(f"{c}: glued and owns capabilities but has no test file")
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
    print(f"OK: {n} capabilities, {len(owners)} owners, "
          f"{sum(tested.values())} test files in {len(tested)} owners")
    return 0


if __name__ == "__main__":
    sys.exit(main())
