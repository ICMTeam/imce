#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Check that a change stays inside the paths its work unit allows.

Usage:
  python3 tools/check_scope.py <ID> [--base main]
  python3 tools/check_scope.py --self-test

Compares the base branch with the working tree (committed, staged, unstaged
and untracked files) against the `paths` list in docs/tasks/<ID>.md. A path
ending in "/" covers the directory; any other path must match exactly.
Exit status 0 means every changed file is in scope. Standard library only.
"""

from __future__ import annotations

import argparse
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def unit_paths(unit_file: Path) -> list[str]:
    lines = unit_file.read_text(encoding="utf-8").splitlines()
    paths: list[str] = []
    inside = False
    for raw in lines[1:]:
        if raw.strip() == "---":
            break
        if raw.startswith("paths:"):
            inside = True
            continue
        if inside:
            if raw.startswith("  - "):
                paths.append(raw[4:].strip())
            elif raw.strip():
                inside = False
    return paths


def in_scope(path: str, allowed: list[str]) -> bool:
    for entry in allowed:
        if entry.endswith("/"):
            if path.startswith(entry):
                return True
        elif path == entry:
            return True
    return False


def git(*args: str) -> list[str]:
    out = subprocess.run(
        ["git", *args], cwd=ROOT, check=True, capture_output=True, text=True
    ).stdout
    return [line for line in out.splitlines() if line]


def changed_files(base: str) -> list[str]:
    merge_base = git("merge-base", base, "HEAD")
    start = merge_base[0] if merge_base else base
    files = set(git("diff", "--name-only", start))
    files.update(git("ls-files", "--others", "--exclude-standard"))
    return sorted(files)


def self_test() -> int:
    allowed = ["tools/check_scope.py", "docs/tasks/", "foundation/"]
    cases = [
        ("tools/check_scope.py", True),
        ("tools/check_scope.pyc", False),
        ("docs/tasks/S1.1.md", True),
        ("docs/tasksX/S1.1.md", False),
        ("docs/PLAN.md", False),
        ("foundation/src/version.cc", True),
        ("LICENSE", False),
    ]
    failed = 0
    for path, wanted in cases:
        got = in_scope(path, allowed)
        print(f"{'ok  ' if got == wanted else 'FAIL'} {path} -> {'in' if got else 'out of'} scope")
        failed += got != wanted
    print("self-test passed" if not failed else "self-test FAILED")
    return 1 if failed else 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("unit", nargs="?")
    parser.add_argument("--base", default="main")
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()
    if args.self_test:
        return self_test()
    if not args.unit:
        parser.error("a unit ID is required")
    unit_file = ROOT / "docs" / "tasks" / f"{args.unit}.md"
    if not unit_file.exists():
        print(f"no unit file {unit_file.relative_to(ROOT)}", file=sys.stderr)
        return 2
    allowed = unit_paths(unit_file)
    files = changed_files(args.base)
    outside = [f for f in files if not in_scope(f, allowed)]
    for path in outside:
        print(f"OUT OF SCOPE {path}")
    if outside:
        print(f"{len(outside)} of {len(files)} changed file(s) are outside the paths of {args.unit}")
        return 1
    print(f"OK {len(files)} changed file(s), all inside the paths of {args.unit}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
