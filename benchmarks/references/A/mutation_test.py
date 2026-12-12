# SPDX-License-Identifier: Apache-2.0
"""Mutation test of reference_a.py: each mutation must make the check fail.

Every case copies this directory and the interface file
research/interfaces/ref-A.json to a temporary directory, applies one defect
(a wrong metric, step pair, method or error, missing or reordered data,
relaxed documented precision, a boolean in place of a number, non-finite
numbers, a smaller search space, a moved, infeasible or boundary request, a
conflicting checksum, a wrong interface field and so on), regenerates the
frozen files where the defect is in the generator or in cases.json (so the
hashes agree with the defect), and runs the check with ``--interface``. The
test passes only when the unmodified copy passes and every mutated copy
fails with each named check; a regeneration must succeed, except where the
writer must refuse (a non-finite number).

Usage::

    python3 -I -B mutation_test.py    # JSON report on stdout; exit 0 on pass
"""

from __future__ import annotations

import hashlib
import json
import math
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path
from typing import Any, Callable

HERE = Path(__file__).resolve().parent
INTERFACE = HERE.parents[2] / "research" / "interfaces" / "ref-A.json"
PINNED = ("cases.json", "expected.json", "mutation_test.py", "reference_a.py")
IFACE_NAME = "ref-A.json"  # placed beside the copy, outside it

Mutation = Callable[[Path], Any]  # may return the exit code of its own regeneration


def _replace(path: Path, old: str, new: str) -> None:
    """Replaces one occurrence of old in a file; old must be present."""
    text = path.read_text(encoding="utf-8")
    if old not in text:
        raise AssertionError(f"mutation anchor missing in {path.name}: {old!r}")
    path.write_text(text.replace(old, new, 1), encoding="utf-8")


def _code(old: str, new: str) -> Mutation:
    """A mutation of reference_a.py."""
    return lambda d: _replace(d / "reference_a.py", old, new)


def _edit_json(path_of: Callable[[Path], Path], edit: Callable[[Any], None], indent: int) -> Mutation:
    """A mutation of a JSON file of the copy."""
    def apply(d: Path) -> None:
        path = path_of(d)
        data = json.loads(path.read_text(encoding="utf-8"))
        edit(data)
        path.write_text(json.dumps(data, indent=indent, ensure_ascii=False) + "\n", encoding="utf-8")
    return apply


def _cases(edit: Callable[[dict[str, Any]], None]) -> Mutation:
    """A mutation of cases.json."""
    return _edit_json(lambda d: d / "cases.json", edit, 2)


def _iface(edit: Callable[[dict[str, Any]], None]) -> Mutation:
    """A mutation of the interface file."""
    return _edit_json(lambda d: d.parent / f"{d.name}.{IFACE_NAME}", edit, 2)


def _resum(d: Path) -> None:
    """Rewrites SHA256SUMS for the current bytes, as a careless freeze would."""
    (d / "SHA256SUMS").write_text(
        "".join(f"{hashlib.sha256((d / n).read_bytes()).hexdigest()}  {n}\n" for n in PINNED),
        encoding="utf-8")


def _expected(edit: Callable[[dict[str, Any]], None]) -> Mutation:
    """A hand edit of expected.json followed by a fresh SHA256SUMS."""
    def apply(d: Path) -> None:
        _edit_json(lambda x: x / "expected.json", edit, 1)(d)
        _resum(d)
    return apply


def _row(expected: dict[str, Any], case_id: str) -> dict[str, Any]:
    return next(c for c in expected["estimator_cases"] if c["id"] == case_id)


def _err(expected: dict[str, Any], method: str, eps: str, n: int) -> dict[str, Any]:
    return next(x for x in expected["errors"]
                if (x["method"], x["epsilon"], x["N"]) == (method, eps, n))


def _rename_row(e: dict[str, Any]) -> None:
    row = _row(e, "A-EST-backward_euler-0p1-10-endpoint")
    row["id"] += "-renamed"
    row["effectivity"] = 0.0


def _row_arithmetic(e: dict[str, Any]) -> None:
    row = _row(e, "A-EST-heun_euler_21-1-10-endpoint")
    row["difference"] *= 1 - 8e-10
    row["estimate"] *= 1 + 8e-10


def _fine_mismatch(e: dict[str, Any]) -> None:
    """Only the 2N errors row moves; the estimator row stays self-consistent."""
    _err(e, "heun_euler_21", "1", 20)["endpoint_error"] *= 1 - 8e-10


def _table_and_row_shift(e: dict[str, Any]) -> None:
    """The table cell and its estimator case move apart by 1.6e-9 relative."""
    e["documented"]["effectivity_table"]["1"][0] *= 1 - 8e-10
    row = _row(e, "A-EST-backward_euler-1-10-endpoint")
    for key in ("difference", "estimate", "effectivity"):
        row[key] *= 1 + 8e-10


def _infinite_row(e: dict[str, Any]) -> None:
    row = _row(e, "A-EST-heun_euler_21-1-10-endpoint")
    row["difference"] = row["estimate"] = row["effectivity"] = math.inf


def _write(d: Path) -> int:
    return subprocess.run([sys.executable, "-I", "-B", str(d / "reference_a.py"), "--write"],
                          capture_output=True, check=False).returncode


def _boundary_decision(d: Path) -> int:
    """Endpoint tolerance at the coarse error; the stored error just above it."""
    expected = json.loads((d / "expected.json").read_text(encoding="utf-8"))
    coarse = _err(expected, "backward_euler", "0.001", 10)["endpoint_error"]

    def edit(c: dict[str, Any]) -> None:
        for r in c["requests"]:
            if r["id"] in ("A-TEST-10", "A-TEST-12"):
                r["tolerances"]["endpoint_abs"] = coarse
    _cases(edit)(d)
    code = _write(d)
    if code != 0:
        return code
    _expected(lambda e: _err(e, "backward_euler", "0.001", 10).__setitem__(
        "endpoint_error", coarse * (1 + 5e-10)))(d)
    return code


def _move_pair(cases: dict[str, Any]) -> None:
    for request in cases["requests"]:
        if request["id"] in ("A-TEST-10", "A-TEST-12"):
            request["split"] = "calibration"


def _conflicting_sum(d: Path) -> None:
    text = (d / "SHA256SUMS").read_text(encoding="utf-8")
    (d / "SHA256SUMS").write_text("0" * 64 + "  cases.json\n" + text, encoding="utf-8")


def _both(*mutations: Mutation) -> Mutation:
    def apply(d: Path) -> None:
        for m in mutations:
            m(d)
    return apply


INF_GENERATOR = _code(
    "diff = abs(trajectories[coarse][-1] - trajectories[fine][-1])",
    "diff = (math.inf if (method, eps_s, n) == ('heun_euler_21', '1', 10)\n"
    "                                else abs(trajectories[coarse][-1] - trajectories[fine][-1]))")

# (name, mutation, regenerate with --write, writer must refuse, check ids that must fail)
MUTATIONS: list[tuple[str, Mutation, bool, bool, set[str]]] = [
    ("difference-of-peaks-estimator",
     _code("diff = sup_diff(observed[coarse], observed[fine])",
           "diff = abs(max(observed[coarse]) - max(observed[fine]))"),
     True, False, {"A1-counterexample-frozen-case"}),
    ("reversed-values-eps-0.01",
     _code('"u": [exact(float(t), epsf) for t in times],',
           '"u": [exact(float(t), epsf) for t in times][:: -1 if eps_s == "0.01" else 1],'),
     True, False, {"A1-observation-set"}),
    ("epsilon-0.01-dropped", _cases(lambda c: c["epsilons"].remove("0.01")),
     True, False, {"A1-epsilons", "A1-observation-set"}),
    ("non-finite-residual",
     _code("    return -(u - math.cos(t)) / eps - math.sin(t)",
           '    return float("nan") if 0.74 < t < 0.76 else -(u - math.cos(t)) / eps - math.sin(t)'),
     True, True, {"A1-exact-solves-ode"}),
    ("method-dispatch-swapped",
     _code('"heun_euler_21": heun_euler,', '"heun_euler_21": forward_euler,'),
     True, False, {"A3-method-updates"}),
    ("method-declared-extra",
     _cases(lambda c: c["methods"].append({"id": "rk4", "order": 4})),
     True, False, {"A3-method-updates"}),
    ("documented-block-wrong-pair",
     _code('nc, nf = ce["N_coarse"], ce["N_fine"]', 'nc, nf = ce["N_coarse"], 2 * ce["N_fine"]'),
     True, False, {"A1-counterexample-pointwise", "A1-counterexample-true-error"}),
    ("documented-table-wrong-N",
     _code('        for n in tab["N"]:', '        for n in [10 if x == 100 else x for x in tab["N"]]:'),
     True, False, {"A2-effectivity-table"}),
    ("documented-endpoint-wrong-N",
     _code('m: abs(METHODS[m](e1, ee["N"])[-1]', 'm: abs(METHODS[m](e1, ee["N"] // 2)[-1]'),
     True, False, {"A2-endpoint-errors"}),
    ("table-row-dropped",
     _cases(lambda c: c["documented_values"]["effectivity_table"]["rows"].pop("0.01")),
     True, False, {"A2-documented-transcription"}),
    ("table-cell-wrong",
     _cases(lambda c: c["documented_values"]["effectivity_table"]["rows"]["0.1"].__setitem__(0, 0.75)),
     True, False, {"A2-documented-transcription"}),
    ("table-precision-relaxed",
     _cases(lambda c: c["documented_values"]["effectivity_table"].__setitem__("decimals", 1)),
     True, False, {"A2-documented-transcription"}),
    ("endpoint-precision-relaxed",
     _cases(lambda c: c["documented_values"]["endpoint_errors"].update(
         significant_digits=1, forward_euler=7e-4, backward_euler=7e-4)),
     True, False, {"A2-documented-transcription"}),
    ("boolean-for-number",
     _cases(lambda c: (c["documented_values"]["effectivity_table"]["rows"]["1"].__setitem__(2, True),
                       c["documented_values"]["counterexample"].__setitem__("difference_of_peaks", False))),
     True, False, {"A1-documented-transcription", "A2-documented-transcription"}),
    ("counterexample-wrong-pair",
     _cases(lambda c: c["documented_values"]["counterexample"].update(N_fine=40, decimals=0)),
     True, False, {"A1-documented-transcription"}),
    ("counterexample-id-renamed",
     _code('"id": f"A-EST-{method}', '"id": f"EST-{method}'),
     True, False, {"A1-counterexample-frozen-case"}),
    ("coarse-error-as-fine-error",
     _code('true = err[fine]["endpoint_error"]', 'true = err[coarse]["endpoint_error"]'),
     True, False, {"A3-estimator-split"}),
    ("row-arithmetic-perturbed", _expected(_row_arithmetic), False, False, {"A3-estimator-split"}),
    ("fine-error-mismatch", _expected(_fine_mismatch), False, False, {"A3-estimator-split"}),
    ("writer-refuses-infinity", INF_GENERATOR, True, True, {"A3-expected-recomputes"}),
    ("infinity-stored-and-recomputed", _both(INF_GENERATOR, _expected(_infinite_row)),
     False, False, {"A3-expected-recomputes", "A3-estimator-split"}),
    ("infinity-stored-only", _expected(_infinite_row),
     False, False, {"A3-expected-recomputes", "A3-estimator-split"}),
    ("estimator-row-renamed-zero-effectivity", _expected(_rename_row),
     False, False, {"A2-table-matches-estimator-cases", "A3-estimator-split"}),
    ("feasibility-test-relaxed",
     _code('ok &= entry["sampled_max_error"] <= tolerances["sampled_max_abs"]',
           'ok &= entry["sampled_max_error"] <= 10 * tolerances["sampled_max_abs"]'),
     True, False, {"A3-distinguishing-request"}),
    ("coarse-decision-flipped",
     _code('"coarse_meets_joint": meets(coarse, joint["tolerances"]),', '"coarse_meets_joint": True,'),
     True, False, {"A3-distinguishing-request"}),
    ("coarse-decision-at-boundary", _boundary_decision, False, False, {"A3-distinguishing-request"}),
    ("joint-request-infeasible",
     _cases(lambda c: [r["tolerances"].__setitem__("sampled_max_abs", 1e-6)
                       for r in c["requests"] if r["id"] == "A-TEST-12"]),
     True, False, {"A3-distinguishing-request"}),
    ("request-dropped",
     _cases(lambda c: c.__setitem__("requests", [r for r in c["requests"] if r["id"] != "A-CAL-02"])),
     True, False, {"A3-requests"}),
    ("tolerance-not-positive",
     _cases(lambda c: c["requests"][0]["tolerances"].__setitem__("endpoint_abs", 0.0)),
     True, False, {"A3-requests"}),
    ("ladder-shortened", _cases(lambda c: c["step_ladder"].__setitem__("k_max", 13)),
     True, False, {"A3-ladder", "A3-estimator-split"}),
    ("distinguishing-pair-moved", _cases(_move_pair),
     True, False, {"A3-distinguishing-request"}),
    ("expected-edited-without-regeneration",
     lambda d: _replace(d / "expected.json", '"count": 165', '"count": 164'),
     False, False, {"A3-sha256sums"}),
    ("conflicting-checksum", _conflicting_sum, False, False, {"A3-sha256sums"}),
    ("table-cell-and-case-shifted", _expected(_table_and_row_shift),
     False, False, {"A2-effectivity-table", "A2-table-matches-estimator-cases"}),
    ("method-metadata-contradicted",
     _cases(lambda c: (c["methods"][2].__setitem__("embedded_order", 5),
                       c["methods"][1].__setitem__("explicit", True))),
     True, False, {"A3-method-updates"}),
    ("interface-extra-null-field", _iface(lambda i: i.__setitem__("extra", None)),
     False, False, {"A3-interface"}),
    ("interface-extra-count",
     _iface(lambda i: i["estimator_cases"].__setitem__("validation", 99)),
     False, False, {"A3-interface"}),
    ("interface-regimes-truncated",
     _iface(lambda i: i["estimator_cases"].__setitem__("regimes", ["non_stiff"])),
     False, False, {"A3-interface"}),
    ("interface-method-added", _iface(lambda i: i["methods"].append("rk4")),
     False, False, {"A3-interface"}),
    ("interface-boolean-for-number",
     _iface(lambda i: i["counterexample"].__setitem__("difference_of_peaks", False)),
     False, False, {"A3-interface"}),
    ("interface-case-id-dangling",
     _iface(lambda i: i["counterexample"].__setitem__("estimator_case", "EST-missing")),
     False, False, {"A3-interface"}),
    ("interface-file-digest-wrong",
     _iface(lambda i: i["files"].__setitem__("cases.json", "0" * 64)),
     False, False, {"A3-interface"}),
]


def _check(d: Path, iface: Path, write: bool) -> tuple[int | None, int, list[str]]:
    """Runs the check of copy d with --interface; returns (write exit, exit, failed ids)."""
    write_code = _write(d) if write else None
    run = subprocess.run([sys.executable, "-I", "-B", str(d / "reference_a.py"),
                          "--interface", str(iface)],
                         capture_output=True, text=True, check=False)
    try:
        return write_code, run.returncode, json.loads(run.stdout)["failed"]
    except (ValueError, KeyError):
        return write_code, run.returncode, ["unreadable report"]


def main() -> int:
    """Runs the baseline and every mutation; prints a JSON report."""
    results = []
    with tempfile.TemporaryDirectory() as tmp:
        cases = [("baseline", lambda d: None, False, False, set())] + MUTATIONS
        for name, mutate, write, write_refuses, must_fail in cases:
            d = Path(tmp) / name
            shutil.copytree(HERE, d, ignore=shutil.ignore_patterns("__pycache__"))
            iface = d.parent / f"{d.name}.{IFACE_NAME}"
            shutil.copyfile(INTERFACE, iface)
            try:
                returned = mutate(d)
            except Exception as error:  # a mutation that cannot be applied fails the test
                results.append({"mutation": name, "error": repr(error), "pass": False})
                continue
            write_code, code, failed = _check(d, iface, write)
            if isinstance(returned, int):  # the mutation regenerated itself
                write_code = returned
            if name == "baseline":
                ok = code == 0 and not failed
            else:
                ok = code != 0 and must_fail <= set(failed)
                if write_refuses:
                    ok = ok and write_code not in (None, 0)
                elif write or isinstance(returned, int):
                    ok = ok and write_code == 0
            results.append({"mutation": name, "write_exit": write_code, "exit": code,
                            "failed": failed, "must_fail": sorted(must_fail),
                            "writer_must_refuse": write_refuses, "pass": ok})
    bad = [r["mutation"] for r in results if not r["pass"]]
    print(json.dumps({"script": "benchmarks/references/A/mutation_test.py", "results": results,
                      "failed": bad, "verdict": "fail" if bad else "pass"}, indent=1))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
