# SPDX-License-Identifier: Apache-2.0
"""Mutation test of reference_a.py: each mutation must make the check fail.

Every case copies this directory to a temporary directory, applies one
defect (a wrong metric, missing or reordered data, a smaller search space,
a moved request, a conflicting checksum and so on), regenerates the frozen
files where the defect is in the generator or in cases.json (so the hashes
agree with the defect), and runs the check. The test passes only when the
unmodified copy passes and every mutated copy fails with the named check.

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
from pathlib import Path
from typing import Any, Callable

HERE = Path(__file__).resolve().parent
PINNED = ("cases.json", "expected.json", "mutation_test.py", "reference_a.py")

Mutation = Callable[[Path], None]


def _replace(path: Path, old: str, new: str) -> None:
    """Replaces one occurrence of old in a file; old must be present."""
    text = path.read_text(encoding="utf-8")
    if old not in text:
        raise AssertionError(f"mutation anchor missing in {path.name}: {old!r}")
    path.write_text(text.replace(old, new, 1), encoding="utf-8")


def _code(old: str, new: str) -> Mutation:
    """A mutation of reference_a.py."""
    return lambda d: _replace(d / "reference_a.py", old, new)


def _cases(edit: Callable[[dict[str, Any]], None]) -> Mutation:
    """A mutation of cases.json."""
    def apply(d: Path) -> None:
        cases = json.loads((d / "cases.json").read_text(encoding="utf-8"))
        edit(cases)
        (d / "cases.json").write_text(json.dumps(cases, indent=2, ensure_ascii=False) + "\n",
                                      encoding="utf-8")
    return apply


def _resum(d: Path) -> None:
    """Rewrites SHA256SUMS for the current bytes, as a careless freeze would."""
    (d / "SHA256SUMS").write_text(
        "".join(f"{hashlib.sha256((d / n).read_bytes()).hexdigest()}  {n}\n" for n in PINNED),
        encoding="utf-8")


def _rename_row(d: Path) -> None:
    expected = json.loads((d / "expected.json").read_text(encoding="utf-8"))
    for case in expected["estimator_cases"]:
        if case["id"] == "A-EST-backward_euler-0p1-10-endpoint":
            case["id"] += "-renamed"
            case["effectivity"] = 0.0
    (d / "expected.json").write_text(json.dumps(expected, indent=1) + "\n", encoding="utf-8")
    _resum(d)


def _move_pair(cases: dict[str, Any]) -> None:
    for request in cases["requests"]:
        if request["id"] in ("A-TEST-10", "A-TEST-12"):
            request["split"] = "calibration"


def _conflicting_sum(d: Path) -> None:
    text = (d / "SHA256SUMS").read_text(encoding="utf-8")
    (d / "SHA256SUMS").write_text("0" * 64 + "  cases.json\n" + text, encoding="utf-8")


# (name, mutation, regenerate with --write, check ids that must fail)
MUTATIONS: list[tuple[str, Mutation, bool, set[str]]] = [
    ("difference-of-peaks-estimator",
     _code("diff = sup_diff(observed[coarse], observed[fine])",
           "diff = abs(max(observed[coarse]) - max(observed[fine]))"),
     True, {"A1-counterexample-frozen-case"}),
    ("reversed-values-eps-0.01",
     _code('"u": [exact(float(t), epsf) for t in times],',
           '"u": [exact(float(t), epsf) for t in times][:: -1 if eps_s == "0.01" else 1],'),
     True, {"A1-observation-set"}),
    ("epsilon-0.01-dropped", _cases(lambda c: c["epsilons"].remove("0.01")),
     True, {"A1-epsilons", "A1-observation-set"}),
    ("non-finite-residual",
     _code("    return -(u - math.cos(t)) / eps - math.sin(t)",
           '    return float("nan") if 0.74 < t < 0.76 else -(u - math.cos(t)) / eps - math.sin(t)'),
     True, {"A1-exact-solves-ode"}),
    ("table-row-dropped",
     _cases(lambda c: c["documented_values"]["effectivity_table"]["rows"].pop("0.01")),
     True, {"A2-effectivity-table", "A2-table-matches-estimator-cases"}),
    ("table-cell-wrong",
     _cases(lambda c: c["documented_values"]["effectivity_table"]["rows"]["0.1"].__setitem__(0, 0.75)),
     True, {"A2-effectivity-table"}),
    ("estimator-row-renamed-zero-effectivity", _rename_row,
     False, {"A2-table-matches-estimator-cases", "A3-estimator-split"}),
    ("request-dropped",
     _cases(lambda c: c.__setitem__("requests", [r for r in c["requests"] if r["id"] != "A-CAL-02"])),
     True, {"A3-requests"}),
    ("tolerance-not-positive",
     _cases(lambda c: c["requests"][0]["tolerances"].__setitem__("endpoint_abs", 0.0)),
     True, {"A3-requests"}),
    ("ladder-shortened", _cases(lambda c: c["step_ladder"].__setitem__("k_max", 13)),
     True, {"A3-ladder", "A3-estimator-split"}),
    ("distinguishing-pair-moved", _cases(_move_pair),
     True, {"A3-distinguishing-request"}),
    ("expected-edited-without-regeneration",
     lambda d: _replace(d / "expected.json", '"count": 165', '"count": 164'),
     False, {"A3-sha256sums"}),
    ("conflicting-checksum", _conflicting_sum, False, {"A3-sha256sums"}),
]


def _check(d: Path, write: bool) -> tuple[int, list[str]]:
    """Runs the reference check in directory d; returns (exit code, failed ids)."""
    script = str(d / "reference_a.py")
    if write:
        subprocess.run([sys.executable, "-I", "-B", script, "--write"],
                       capture_output=True, check=False)
    run = subprocess.run([sys.executable, "-I", "-B", script],
                         capture_output=True, text=True, check=False)
    try:
        return run.returncode, json.loads(run.stdout)["failed"]
    except (ValueError, KeyError):
        return run.returncode, ["unreadable report"]


def main() -> int:
    """Runs the baseline and every mutation; prints a JSON report."""
    results = []
    with tempfile.TemporaryDirectory() as tmp:
        cases = [("baseline", lambda d: None, False, set())] + MUTATIONS
        for name, mutate, write, must_fail in cases:
            d = Path(tmp) / name
            shutil.copytree(HERE, d, ignore=shutil.ignore_patterns("__pycache__"))
            mutate(d)
            code, failed = _check(d, write)
            if name == "baseline":
                ok = code == 0 and not failed
            else:
                ok = code != 0 and must_fail <= set(failed)
            results.append({"mutation": name, "exit": code, "failed": failed,
                            "must_fail": sorted(must_fail), "pass": ok})
    bad = [r["mutation"] for r in results if not r["pass"]]
    print(json.dumps({"script": "benchmarks/references/A/mutation_test.py", "results": results,
                      "failed": bad, "verdict": "fail" if bad else "pass"}, indent=1))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
