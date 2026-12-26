# SPDX-License-Identifier: Apache-2.0
"""Mutation test of reference_d.py: each mutation must make the check fail.

Every case copies this directory and the interface file
research/interfaces/ref-D.json to a temporary directory, applies one defect
(an unstable or wrong evaluator formula, a too-wide Taylor cut, a truncated
matrix exponential, a wrong closed form, a wrong amplification factor or
step count in D1, another CFL, time, tolerance or eps set, a wrong
documented figure, source, scheme formula or sampling rule, a tampered stored
value or eps
(also inside the recomputation tolerance) with every file checksum
refreshed, a stale checksum, an extra file or a wrong interface field),
regenerates the frozen files where the defect is in the generator or in
cases.json (so the checksums agree with the defect), and runs the check
with ``--interface``. The test passes only when the unmodified copy passes
and every mutated copy fails with each check it names.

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
from decimal import Decimal
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from typing import Callable

HERE = Path(__file__).resolve().parent
INTERFACE = HERE.parents[2] / "research" / "interfaces" / "ref-D.json"
NAMES = ("cases.json", "expected.json", "mutation_test.py", "reference_d.py")


def replace(name: str, old: str, new: str) -> Callable[[Path], None]:
    """A defect that replaces one exact occurrence of ``old`` in a file."""
    def apply(root: Path) -> None:
        path = root / "D" / name
        text = path.read_text(encoding="utf-8")
        if text.count(old) != 1:
            raise AssertionError(f"{name}: {old!r} occurs {text.count(old)} times")
        path.write_text(text.replace(old, new), encoding="utf-8")
    return apply


def edit_json(name: str, edit: Callable[[dict], None]) -> Callable[[Path], None]:
    """A defect that edits a JSON file of the reference or the interface."""
    def apply(root: Path) -> None:
        path = root / name if name == "ref-D.json" else root / "D" / name
        data = json.loads(path.read_text(encoding="utf-8"))
        edit(data)
        path.write_text(json.dumps(data, indent=1) + "\n", encoding="utf-8")
    return apply


def refresh_sums(root: Path) -> None:
    """Rewrites SHA256SUMS and the interface's file hashes for the current
    bytes of the four pinned files, so only the defect itself is wrong."""
    sums = {n: hashlib.sha256((root / "D" / n).read_bytes()).hexdigest() for n in NAMES}
    (root / "D" / "SHA256SUMS").write_text(
        "".join(f"{sums[n]}  {n}\n" for n in NAMES), encoding="utf-8")
    sums["SHA256SUMS"] = hashlib.sha256((root / "D" / "SHA256SUMS").read_bytes()).hexdigest()
    edit_json("ref-D.json", lambda d: d["files"].update(sums))(root)


def refreshed(defect: Callable[[Path], None]) -> Callable[[Path], None]:
    """The defect followed by refreshed checksums."""
    def apply(root: Path) -> None:
        defect(root)
        refresh_sums(root)
    return apply


def set_case(path: tuple, value) -> Callable[[dict], None]:
    def edit(data: dict) -> None:
        node = data
        for key in path[:-1]:
            node = node[key]
        node[path[-1]] = value
    return edit


def scale_point(index: int, field: str, factor: str) -> Callable[[dict], None]:
    """Multiplies a stored D2 value by the decimal factor (exactly for A_ref)."""
    def edit(data: dict) -> None:
        point = data["d2"]["points"][index]
        if field == "A_ref":
            point[field] = format(Decimal(point[field]) * Decimal(factor), ".30e")
        else:
            point[field] *= float(factor)
    return edit


def add_file(root: Path) -> None:
    (root / "D" / "notes.txt").write_text("extra\n", encoding="utf-8")


# (name, defect, regenerate, checks that must fail)
CASES: list[tuple[str, Callable[[Path], None], bool, list[str]]] = [
    ("lambda1 as mu + s (cancellation)",
     replace("reference_d.py", "lam1 = omega * omega / lam2", "lam1 = mu + s"), True,
     ["d2-evaluator"]),
    ("two-root form below s t = 1",
     replace("reference_d.py", "(force is None and x <= 1.0)", "(force is None and x <= 0.0)"), True,
     ["d2-evaluator"]),
    ("factored form above s t = 1 (cosh overflow)",
     replace("reference_d.py", "(force is None and x <= 1.0)", "(force is None and x <= 1e9)"), False,
     ["check-raised"]),
    ("wrong sign of the sinc term",
     replace("reference_d.py", "(math.cos(x) - mu * t * sinc)", "(math.cos(x) + mu * t * sinc)"), True,
     ["d2-evaluator"]),
    ("Taylor cut 1 instead of 1e-3",
     replace("reference_d.py", "TAYLOR_CUT = 1e-3", "TAYLOR_CUT = 1.0"), True,
     ["d2-evaluator"]),
    ("matrix exponential truncated after 8 terms",
     replace("reference_d.py", "        if max(abs(v) for row in term for v in row) < cut:",
             "        if k >= 8:"), True,
     ["d2-reference-cross-check"]),
    ("closed form without the mu t sinc term",
     replace("reference_d.py", "return (mu * t).exp() * (cs - mu * t * sinc)",
             "return (mu * t).exp() * cs"), True,
     ["d2-reference-cross-check", "d2-oracle-equation"]),
    ("Lax-Wendroff with + r^2 (1 - cos)",
     replace("reference_d.py", "return 1 + r * r * (c - 1), -r * s", "return 1 - r * r * (c - 1), -r * s"),
     True, ["d1-fourier-documented", "d1-stencil"]),
    ("one step too many in D1",
     replace("reference_d.py", "steps = t * n / r  #", "steps = t * n / r + 1  #"), True,
     ["d1-fourier-documented"]),
    ("CFL 1", edit_json("cases.json", set_case(("d1", "cfl"), "1")), True,
     ["d1-spec", "d1-fourier-documented"]),
    ("eps 0.004 dropped", edit_json("cases.json", set_case(("d2", "named_epsilons"),
                                                           ["1", "0.1", "0.01", "0.001"])), True,
     ["d2-spec", "d2-regimes", "d2-documented", "d2-overflow-avoided"]),
    ("critical k = 9 dropped", edit_json("cases.json", set_case(("d2", "critical_k"),
                                                               [3, 4, 5, 6, 7, 8])), True,
     ["d2-spec", "d2-regimes", "d2-documented"]),
    ("t = 1/16", edit_json("cases.json", set_case(("d2", "t"), "1/16")), True,
     ["d2-spec", "d2-documented"]),
    ("tolerance loosened to 1e-10", edit_json("cases.json", set_case(("d2", "tolerance"), "1e-10")),
     True, ["d2-spec"]),
    ("wrong documented A/4 at 0.004",
     refreshed(edit_json("cases.json", set_case(("d2", "documented", "quarter_A", "0.004"),
                                                "0.07279248798"))), False,
     ["d2-documented"]),
    ("stored A moved by relative 1e-12",
     refreshed(edit_json("expected.json", scale_point(3, "A", "1.000000000001"))), False,
     ["expected-recompute"]),
    ("stored A moved by relative 5e-14 (within the recompute tolerance)",
     refreshed(edit_json("expected.json", scale_point(3, "A", "1.00000000000005"))), False,
     ["allowance"]),
    ("Lax-Wendroff formula of cases.json with - r^2",
     refreshed(edit_json("cases.json", set_case(
         ("d1", "schemes", "lax_wendroff"), "G = 1 - i r sin(theta) - r^2 (cos(theta) - 1)"))), False,
     ["d1-spec"]),
    ("sweep rule of cases.json linear",
     refreshed(edit_json("cases.json", set_case(
         ("d2", "sweep", "rule"), "eps_j = 0.001 + 0.999 j / 240 in binary64, j = 0 .. 240"))), False,
     ["d2-spec"]),
    ("stored eps moved by relative 5e-14 (within the recompute tolerance)",
     refreshed(edit_json("expected.json", scale_point(1, "eps", "1.00000000000005"))), False,
     ["expected-recompute", "allowance"]),
    ("D2 source of cases.json replaced",
     refreshed(edit_json("cases.json", set_case(
         ("sources",), ["docs/mathematics/benchmarks.md#d1-periodic-free-transport-at-m4",
                        "docs/mathematics/benchmarks.md#c-a-coupled-evolution-problem-at-m3"]))), False,
     ["d1-spec"]),
    ("stored 80-digit reference moved by relative 1e-20",
     refreshed(edit_json("expected.json", scale_point(10, "A_ref", "1.00000000000000000001"))), False,
     ["expected-recompute"]),
    ("stale checksum", edit_json("cases.json", set_case(("comment",), "changed")), False,
     ["sha256sums", "interface"]),
    ("extra file", add_file, False, ["directory", "interface"]),
    ("wrong interface tolerance",
     edit_json("ref-D.json", lambda d: d["d2"].update(tolerance="1e-15")), False,
     ["interface"]),
]


def run(root: Path, *args: str) -> subprocess.CompletedProcess:
    return subprocess.run([sys.executable, "-I", "-B", str(root / "D" / "reference_d.py"), *args],
                          capture_output=True, text=True, timeout=600, check=False)


def failed_checks(root: Path) -> tuple[int, list[str]]:
    proc = run(root, "--interface", str(root / "ref-D.json"))
    try:
        return proc.returncode, json.loads(proc.stdout)["failed"]
    except (ValueError, KeyError):
        return proc.returncode, ["unparsable report"]


def trial(defect: Callable[[Path], None] | None, regenerate: bool) -> tuple[int, list[str]]:
    """Copies the reference, applies the defect, regenerates if asked, checks."""
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        shutil.copytree(HERE, root / "D", ignore=shutil.ignore_patterns("__pycache__"))
        shutil.copy(INTERFACE, root / "ref-D.json")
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
    with ThreadPoolExecutor(max_workers=4) as pool:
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
    print(json.dumps({"script": "benchmarks/references/D/mutation_test.py",
                      "cases": results, "failed": bad, "verdict": "fail" if bad else "pass"},
                     indent=1))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
