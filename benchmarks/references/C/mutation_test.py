# SPDX-License-Identifier: Apache-2.0
"""Mutation test of reference_c.py: each mutation must make the check fail.

Every case copies this directory and the interface file
research/interfaces/ref-C.json to a temporary directory, applies one defect
(a wrong source in the symbolic part, a wrong chain-rule factor, a wrong
coefficient, source or gradient in the doubles, a wrong 60-digit source,
another delta set, fewer initial-layer times, a non-integer 1/eps, fewer
space points, a tampered stored value, stored values moved by 1e-9 or 1e-14
with every file checksum refreshed, a stale checksum, or a wrong interface
field), regenerates the frozen files where the defect is in the generator
or in cases.json (so the checksums agree with the defect), and runs the
check with ``--interface``. The test passes only when the unmodified copy
passes and every mutated copy fails with each check it names.

Usage::

    python3 -I -B mutation_test.py    # JSON report on stdout; exit 0 on pass
"""

from __future__ import annotations

import hashlib
import json
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from typing import Callable

HERE = Path(__file__).resolve().parent
INTERFACE = HERE.parents[2] / "research" / "interfaces" / "ref-C.json"
ALL_PAIRS = ("1/4,1/10", "1/4,1/100", "1/16,1/10", "1/16,1/100")


def replace(name: str, old: str, new: str) -> Callable[[Path], None]:
    """A defect that replaces one exact occurrence of ``old`` in a file."""
    def apply(root: Path) -> None:
        path = root / "C" / name
        text = path.read_text(encoding="utf-8")
        if text.count(old) != 1:
            raise AssertionError(f"{name}: {old!r} occurs {text.count(old)} times")
        path.write_text(text.replace(old, new), encoding="utf-8")
    return apply


def edit_json(name: str, edit: Callable[[dict], None]) -> Callable[[Path], None]:
    """A defect that edits a JSON file of the reference or the interface."""
    def apply(root: Path) -> None:
        path = root / name if name == "ref-C.json" else root / "C" / name
        data = json.loads(path.read_text(encoding="utf-8"))
        edit(data)
        path.write_text(json.dumps(data, indent=1) + "\n", encoding="utf-8")
    return apply


def refresh_sums(root: Path) -> None:
    """Rewrites SHA256SUMS and the interface's file hashes for the current
    bytes of the four pinned files, so only the tampered value is wrong."""
    names = ("cases.json", "expected.json", "mutation_test.py", "reference_c.py")
    sums = {n: hashlib.sha256((root / "C" / n).read_bytes()).hexdigest() for n in names}
    (root / "C" / "SHA256SUMS").write_text(
        "".join(f"{sums[n]}  {n}\n" for n in names), encoding="utf-8")
    sums["SHA256SUMS"] = hashlib.sha256((root / "C" / "SHA256SUMS").read_bytes()).hexdigest()
    edit_json("ref-C.json", lambda d: d["files"].update(sums))(root)


def tamper(quantity: str, index: tuple[int, int, int], delta: float) -> Callable[[Path], None]:
    """Adds delta to cases[i][quantity][row][column] of expected.json and
    refreshes every file checksum."""
    def apply(root: Path) -> None:
        def edit(data: dict) -> None:
            i, row, column = index
            data["cases"][i][quantity][row][column] += delta
        edit_json("expected.json", edit)(root)
        refresh_sums(root)
    return apply


def set_f(data: dict) -> None:
    data["cases"][3]["f"][2][7] += 1e-6


def set_iface(data: dict) -> None:
    data["quantities"] = ["u", "f"]


# (name, defect, regenerate expected.json and SHA256SUMS, checks that must fail)
CASES: list[tuple[str, Callable[[Path], None], bool, list[str]]] = [
    ("source of benchmarks.md with -b g/delta", replace("reference_c.py",
     "f_doc = dt(b) * g - b * (dx(a) * dx(g) + a * dx(dx(g))) + b * g * INV_DELTA",
     "f_doc = dt(b) * g - b * (dx(a) * dx(g) + a * dx(dx(g))) - b * g * INV_DELTA"), False,
     ["symbolic: residual of u = b g is zero",
      "symbolic: source of benchmarks.md equals the expanded source"]),
    ("expanded source without a' g'", replace("reference_c.py",
     "f_hand = g * INV_DELTA - (1 + E) * (da * dg + a * d2g)",
     "f_hand = g * INV_DELTA - (1 + E) * (a * d2g)"), False,
     ["symbolic: source of benchmarks.md equals the expanded source"]),
    ("chain rule without the factor 2", replace("reference_c.py",
     '"s2": 2 * PI * INV_EPS * C2', '"s2": PI * INV_EPS * C2'), False,
     # The residual holds for any derivation obeying the product rule; the
     # chain-rule factors are checked against the source expanded by hand.
     ["symbolic: source of benchmarks.md equals the expanded source"]),
    ("coefficient amplitude in the doubles", replace("reference_c.py",
     "a, da = 2.0 + s2, k * c2", "a, da = 2.0 + 0.9 * s2, k * c2"), True,
     [f"values-{p}" for p in ALL_PAIRS]),
    ("double source off by 1e-12 relative", replace("reference_c.py",
     "db * g - b * (da * dg + a * d2g) + b * g / delta",
     "(db * g - b * (da * dg + a * d2g) + b * g / delta) * (1 + 1e-12)"), True,
     ["values-1/16,1/10", "values-1/16,1/100"]),
    ("gradient without b", replace("reference_c.py",
     "return b * g, b * dg, db * g", "return b * g, dg, db * g"), True,
     [f"values-{p}" for p in ALL_PAIRS]),
    ("60-digit source off by 1e-6 relative", replace("reference_c.py",
     "return b * g, b * dg, g / self.delta - b * (da * dg + a * d2g)",
     'return b * g, b * dg, (g / self.delta - b * (da * dg + a * d2g)) * Decimal("1.000001")'),
     True, [f"values-{p}" for p in ALL_PAIRS] + [f"differences-{p}" for p in ALL_PAIRS]),
    ("another delta set", replace("cases.json", '"1/100"]', '"1/1000"]'), True,
     ["cases-spec", "pairs"]),
    ("fewer initial-layer times", replace("cases.json", '"1", "2", "4"]', '"1", "2"]'), True,
     ["cases-spec"] + [f"times-{p}" for p in ALL_PAIRS]),
    ("non-integer 1/eps", replace("cases.json", '"epsilons": ["1/4"', '"epsilons": ["3/10"'),
     True, ["cases-spec", "integer-periods", "pairs", "boundary-initial-3/10,1/10"]),
    ("fewer space points", replace("cases.json", '"space_intervals": 128', '"space_intervals": 32'),
     True, ["cases-spec", "space-points"]),
    ("tampered stored value", edit_json("expected.json", set_f), False,
     ["recompute", "frozen-sums"]),
    ("f + 1e-9, file checksums refreshed", tamper("f", (3, 2, 7), 1e-9), False,
     ["recompute", "values-1/16,1/100", "allowance"]),
    ("u + 1e-14, file checksums refreshed", tamper("u", (3, 2, 40), 1e-14), False,
     ["allowance"]),
    ("stale checksum", replace("cases.json", "section C (a coupled", "section C  (a coupled"),
     False, ["frozen-sums"]),
    ("wrong interface field", edit_json("ref-C.json", set_iface), False, ["interface"]),
]


def run(root: Path, *args: str) -> subprocess.CompletedProcess:
    """Runs the copied reference script with the given arguments."""
    return subprocess.run([sys.executable, "-I", "-B", str(root / "C" / "reference_c.py"), *args],
                          capture_output=True, text=True, timeout=1200, check=False)


def failed_checks(root: Path) -> tuple[int, list[str]]:
    """Exit code and failed check ids of the copied reference's check."""
    proc = run(root, "--interface", str(root / "ref-C.json"))
    try:
        return proc.returncode, json.loads(proc.stdout)["failed"]
    except (ValueError, KeyError):
        return proc.returncode, ["unparsable report"]


def trial(defect: Callable[[Path], None] | None, regenerate: bool) -> tuple[int, list[str]]:
    """Copies the reference, applies the defect, regenerates if asked, checks."""
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        shutil.copytree(HERE, root / "C", ignore=shutil.ignore_patterns("__pycache__"))
        shutil.copy(INTERFACE, root / "ref-C.json")
        if defect is not None:
            defect(root)
        if regenerate:
            proc = run(root, "--write")
            if proc.returncode != 0:
                return -1, [f"regeneration failed: {proc.stderr.strip()[-200:]}"]
        return failed_checks(root)


def main() -> int:
    """Runs the unmodified copy and every mutation (in parallel processes);
    prints a JSON report."""
    with ThreadPoolExecutor(max_workers=8) as pool:
        unmodified = pool.submit(trial, None, False)
        mutated = [pool.submit(trial, defect, regenerate) for _, defect, regenerate, _ in CASES]
        code, failed = unmodified.result()
        results = [{"case": "unmodified", "pass": code == 0 and not failed, "failed": failed}]
        for (name, _, _, must), future in zip(CASES, mutated):
            code, failed = future.result()
            missing = [m for m in must if m not in failed]
            results.append({"case": name, "pass": code == 1 and not missing,
                            "failed": failed, "missing": missing})
    bad = [r["case"] for r in results if not r["pass"]]
    print(json.dumps({"script": "benchmarks/references/C/mutation_test.py",
                      "cases": results, "failed": bad, "verdict": "fail" if bad else "pass"},
                     indent=1))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
