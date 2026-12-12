# SPDX-License-Identifier: Apache-2.0
"""Independent reference for benchmark A (temporal relaxation at M1).

This script uses only the Python standard library and no IMCE code. It
reproduces, from ``docs/mathematics/benchmarks.md`` (section A) and
``docs/mathematics/error-and-cost.md`` (pre-implementation check for M1):

* the exact solution ``u(t) = cos t + exp(-t/eps)`` of
  ``u' = -(u - cos t)/eps - sin t``, ``u(0) = 2``, on the frozen
  observation set of each ``eps``;
* the sampled-maximum counterexample (backward Euler, ``eps = 0.001``,
  ``N = 10`` and ``N = 20``, linear interpolation): difference of peaks 0,
  pointwise difference 0.484094, true sampled maximum error 0.903174;
* the backward Euler step-doubling effectivity table and the forward and
  backward Euler endpoint errors at ``eps = 1``, ``N = 100``;
* the reference errors, step-doubling estimates and effectivities of every
  frozen estimator case, and the frozen requests with their split.

The frozen inputs are in ``cases.json``; the generated reference is
``expected.json``; ``mutation_test.py`` shows that each of its listed defects
makes the check fail; ``SHA256SUMS`` pins the bytes of these four files.

Usage::

    python3 -I -B reference_a.py            # check; JSON report on stdout
    python3 -I -B reference_a.py --write    # regenerate expected.json and SHA256SUMS only
    python3 -I -B reference_a.py --interface research/interfaces/ref-A.json

The check exits 0 only when every check passes. ``--write`` (which does not
check, and refuses a non-finite number) is used when freezing; after that the
files change only by reopening CTX-REF-A.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import math
import sys
from fractions import Fraction
from pathlib import Path
from typing import Any, Callable

HERE = Path(__file__).resolve().parent
CASES = HERE / "cases.json"
EXPECTED = HERE / "expected.json"
SUMS = HERE / "SHA256SUMS"
PINNED = ("cases.json", "expected.json", "mutation_test.py", "reference_a.py")

# Relative agreement between a recomputation and expected.json. The values
# are deterministic IEEE double computations; the slack only absorbs
# last-digit differences of the platform's cos and exp.
RECOMPUTE_RTOL = 1e-9

Trajectory = list[float]


def exact(t: float, eps: float) -> float:
    """Returns the exact solution u(t) = cos t + exp(-t/eps)."""
    return math.cos(t) + math.exp(-t / eps)


def rhs(t: float, u: float, eps: float) -> float:
    """Returns f(t, u) = -(u - cos t)/eps - sin t."""
    return -(u - math.cos(t)) / eps - math.sin(t)


def forward_euler(eps: float, n: int) -> Trajectory:
    """Forward Euler with n uniform steps on [0, 1], u(0) = 2."""
    h = 1.0 / n
    u = 2.0
    out = [u]
    for i in range(n):
        u = u + h * rhs(i / n, u, eps)
        out.append(u)
    return out


def backward_euler(eps: float, n: int) -> Trajectory:
    """Backward Euler with n uniform steps; the linear stage is solved exactly.

    u_{i+1} (1 + h/eps) = u_i + h (cos t_{i+1}/eps - sin t_{i+1}).
    """
    h = 1.0 / n
    u = 2.0
    out = [u]
    for i in range(n):
        t = (i + 1) / n
        u = (u + h * (math.cos(t) / eps - math.sin(t))) / (1.0 + h / eps)
        out.append(u)
    return out


def heun_euler(eps: float, n: int) -> Trajectory:
    """Heun's method (the order-2 solution of Heun-Euler 2(1)), n uniform steps."""
    h = 1.0 / n
    u = 2.0
    out = [u]
    for i in range(n):
        t = i / n
        k1 = rhs(t, u, eps)
        k2 = rhs((i + 1) / n, u + h * k1, eps)
        u = u + 0.5 * h * (k1 + k2)
        out.append(u)
    return out


METHODS: dict[str, Callable[[float, int], Trajectory]] = {
    "forward_euler": forward_euler,
    "backward_euler": backward_euler,
    "heun_euler_21": heun_euler,
}


def observation_set(eps: Fraction, spec: dict[str, Any]) -> list[Fraction]:
    """Returns the ordered observation set as exact rationals."""
    uni = spec["uniform"]
    lay = spec["layer"]
    times = {Fraction(k, uni["denominator"]) for k in range(uni["k_max"] + 1)}
    times |= {eps * j / lay["divisor"] for j in range(lay["j_max"] + 1)
              if eps * j / lay["divisor"] <= 1}
    return sorted(times)


def sample(traj: Trajectory, n: int, t: Fraction) -> float:
    """Linear interpolation of a uniform trajectory at t (index found exactly)."""
    x = t * n
    i = min(math.floor(x), n - 1)
    w = float(x - i)
    return traj[i] * (1.0 - w) + traj[i + 1] * w


def observe(traj: Trajectory, n: int, times: list[Fraction]) -> list[float]:
    """Returns the observation vector O(u) on the given times."""
    return [sample(traj, n, t) for t in times]


def sup_diff(a: list[float], b: list[float]) -> float:
    """Returns max_i |a_i - b_i| (the sampled-maximum metric)."""
    return max(abs(x - y) for x, y in zip(a, b, strict=True))


def ladder(spec: dict[str, Any]) -> list[int]:
    """Returns the frozen step ladder N = base * 2^k."""
    return [spec["base"] * 2 ** k for k in range(spec["k_max"] + 1)]


def regime(r: Fraction) -> str:
    """Classifies r = dt/eps as frozen in cases.json."""
    if r < Fraction(1, 4):
        return "non_stiff"
    if r <= 4:
        return "near_one"
    return "stiff"


def fmt_eps(eps: str) -> str:
    """Returns an identifier-safe spelling of eps."""
    return eps.replace(".", "p")


def generate(cases: dict[str, Any]) -> dict[str, Any]:
    """Computes the full reference from the frozen inputs."""
    obs_spec = cases["observation_set"]
    orders = {m["id"]: m["order"] for m in cases["methods"]}
    steps = ladder(cases["step_ladder"])
    out: dict[str, Any] = {"generated_by": "benchmarks/references/A/reference_a.py",
                           "observation_sets": {}, "errors": [], "estimator_cases": []}
    trajectories: dict[tuple[str, str, int], Trajectory] = {}
    observed: dict[tuple[str, str, int], list[float]] = {}
    for eps_s in cases["epsilons"]:
        eps = Fraction(eps_s)
        epsf = float(eps)
        times = observation_set(eps, obs_spec)
        out["observation_sets"][eps_s] = {
            "count": len(times),
            "t": [float(t) for t in times],
            "t_exact": [f"{t.numerator}/{t.denominator}" for t in times],
            "u": [exact(float(t), epsf) for t in times],
        }
        u_exact = out["observation_sets"][eps_s]["u"]
        for method, step in METHODS.items():
            for n in steps:
                traj = step(epsf, n)
                obs = observe(traj, n, times)
                trajectories[(method, eps_s, n)] = traj
                observed[(method, eps_s, n)] = obs
                out["errors"].append({
                    "method": method, "epsilon": eps_s, "N": n,
                    "r": float(1 / (n * eps)),
                    "endpoint_error": abs(traj[-1] - exact(1.0, epsf)),
                    "sampled_max_error": sup_diff(obs, u_exact),
                })
    err = {(e["method"], e["epsilon"], e["N"]): e for e in out["errors"]}
    split_rule = cases["estimator_split"]
    for method in METHODS:
        p = orders[method]
        for eps_s in cases["epsilons"]:
            eps = Fraction(eps_s)
            for k, n in enumerate(steps[:-1]):
                r = 1 / (n * eps)
                for qoi in split_rule["observations"]:
                    coarse, fine = (method, eps_s, n), (method, eps_s, 2 * n)
                    if qoi == "endpoint":
                        diff = abs(trajectories[coarse][-1] - trajectories[fine][-1])
                        true = err[fine]["endpoint_error"]
                    else:
                        diff = sup_diff(observed[coarse], observed[fine])
                        true = err[fine]["sampled_max_error"]
                    estimate = diff / (2 ** p - 1)
                    out["estimator_cases"].append({
                        "id": f"A-EST-{method}-{fmt_eps(eps_s)}-{n}-{qoi}",
                        "split": "test" if k % 2 == 0 else "calibration",
                        "method": method, "order": p, "epsilon": eps_s,
                        "N_coarse": n, "N_fine": 2 * n, "observation": qoi,
                        "r": float(r), "regime": regime(r),
                        "explicit_stable": not (method != "backward_euler" and r >= 2),
                        "difference": diff, "estimate": estimate,
                        "true_error_fine": true, "effectivity": estimate / true,
                    })
    out["documented"] = documented(cases, observed)
    out["distinguishing"] = distinguishing(cases, err)
    return out


def documented(cases: dict[str, Any], observed: dict) -> dict[str, Any]:
    """Recomputes the values the documents state, from scratch."""
    doc = cases["documented_values"]
    ce = doc["counterexample"]
    eps = Fraction(ce["epsilon"])
    epsf = float(eps)
    times = observation_set(eps, cases["observation_set"])
    step = METHODS[ce["method"]]
    nc, nf = ce["N_coarse"], ce["N_fine"]
    oc = observe(step(epsf, nc), nc, times)
    of = observe(step(epsf, nf), nf, times)
    u = [exact(float(t), epsf) for t in times]
    table = {}
    tab = doc["effectivity_table"]
    for eps_s in tab["rows"]:
        e = float(Fraction(eps_s))
        row = []
        for n in tab["N"]:
            un = METHODS[tab["method"]](e, n)[-1]
            u2n = METHODS[tab["method"]](e, 2 * n)[-1]
            row.append(abs(un - u2n) / abs(u2n - exact(1.0, e)))
        table[eps_s] = row
    ee = doc["endpoint_errors"]
    e1 = float(Fraction(ee["epsilon"]))
    return {
        "counterexample": {
            "peak_coarse": max(oc), "peak_fine": max(of),
            "difference_of_peaks": abs(max(oc) - max(of)),
            "pointwise_difference": sup_diff(oc, of),
            "true_sampled_max_error_fine": sup_diff(of, u),
        },
        "effectivity_table": table,
        "endpoint_errors": {
            m: abs(METHODS[m](e1, ee["N"])[-1] - exact(1.0, e1))
            for m in ("forward_euler", "backward_euler")
        },
    }


def meets(entry: dict[str, Any], tolerances: dict[str, float]) -> bool:
    """True when an error entry meets every target of a request."""
    ok = True
    if "endpoint_abs" in tolerances:
        ok &= entry["endpoint_error"] <= tolerances["endpoint_abs"]
    if "sampled_max_abs" in tolerances:
        ok &= entry["sampled_max_error"] <= tolerances["sampled_max_abs"]
    return ok


def distinguishing(cases: dict[str, Any], err: dict) -> dict[str, Any]:
    """Evaluates the request that separates coarse damping from transients."""
    spec = cases["distinguishing_request"]
    reqs = {r["id"]: r for r in cases["requests"]}
    end, joint = reqs[spec["endpoint_only"]], reqs[spec["joint"]]
    coarse = err[(spec["coarse_method"], end["epsilon"], spec["coarse_N"])]
    feasible = sorted(
        (m, n) for (m, e, n), entry in err.items()
        if e == joint["epsilon"] and meets(entry, joint["tolerances"])
        and not (m != "backward_euler" and entry["r"] >= 2))
    return {
        "coarse_meets_endpoint_only": meets(coarse, end["tolerances"]),
        "coarse_meets_joint": meets(coarse, joint["tolerances"]),
        "joint_feasible_in_ladder": [f"{m}:{n}" for m, n in feasible],
    }


def close(a: Any, b: Any, path: str, bad: list[str]) -> None:
    """Compares two JSON values, floats within RECOMPUTE_RTOL."""
    if isinstance(a, dict) and isinstance(b, dict):
        if a.keys() != b.keys():
            bad.append(f"{path}: keys differ")
            return
        for key in a:
            close(a[key], b[key], f"{path}/{key}", bad)
    elif isinstance(a, list) and isinstance(b, list):
        if len(a) != len(b):
            bad.append(f"{path}: length {len(a)} != {len(b)}")
            return
        for i, (x, y) in enumerate(zip(a, b)):
            close(x, y, f"{path}/{i}", bad)
    elif isinstance(a, float) and isinstance(b, float):
        if not (math.isfinite(a) and math.isfinite(b)
                and math.isclose(a, b, rel_tol=RECOMPUTE_RTOL, abs_tol=0.0)):
            bad.append(f"{path}: {a!r} != {b!r}")
    elif a != b or type(a) is not type(b):
        bad.append(f"{path}: {a!r} != {b!r}")


def rounds_to(value: float, stated: float, decimals: int) -> bool:
    """True when value, rounded half-up to the stated decimals, equals stated."""
    half = 0.5 * 10.0 ** -decimals
    return stated - half <= value < stated + half


def sig_rounds_to(value: float, stated: float, digits: int) -> bool:
    """True when value rounds to stated at the given significant digits."""
    return float(f"{value:.{digits - 1}e}") == stated


def sha256(path: Path) -> str:
    """Returns the SHA-256 of a file's raw bytes."""
    return hashlib.sha256(path.read_bytes()).hexdigest()


# The specification the frozen files must satisfy, fixed here independently
# of cases.json and of generate(), so that a regenerated, smaller, relaxed or
# reassembled reference fails. The numbers are transcribed from the documents.
SPEC_EPSILONS = ("1", "0.1", "0.01", "0.001")  # benchmarks.md, section A
SPEC_LADDER = tuple(10 * 2 ** k for k in range(15))  # frozen at M0 by CTX-REF-A
SPEC_ORDERS = {"forward_euler": 1, "backward_euler": 1, "heun_euler_21": 2}
SPEC_METHODS = [
    {"id": "forward_euler", "order": 1, "explicit": True, "stability": "r = dt/epsilon < 2"},
    {"id": "backward_euler", "order": 1, "explicit": False, "stability": "unconditional"},
    {"id": "heun_euler_21", "order": 2, "explicit": True, "stability": "r = dt/epsilon < 2",
     "embedded_order": 1, "embedded_use": "local step control only (E5)"},
]
SPEC_TARGETS = {"endpoint": {"endpoint_abs"}, "sampled_max": {"sampled_max_abs"},
                "joint": {"endpoint_abs", "sampled_max_abs"}}
SPEC_SPLITS = ("calibration", "test")
SPEC_REGIMES = ("non_stiff", "near_one", "stiff")
SPEC_OBSERVATIONS = ("endpoint", "sampled_max")
# benchmarks.md, section A: the sampled-maximum counterexample.
SPEC_COUNTEREXAMPLE = {"method": "backward_euler", "epsilon": "0.001", "N_coarse": 10,
                       "N_fine": 20, "difference_of_peaks": 0.0, "pointwise_difference": 0.484094,
                       "true_sampled_max_error_fine": 0.903174, "decimals": 6}
SPEC_COUNTEREXAMPLE_CASE = "A-EST-backward_euler-0p001-10-sampled_max"
# error-and-cost.md, pre-implementation check for M1.
SPEC_TABLE_N = (10, 20, 100)
SPEC_TABLE = {"1": (0.97, 0.99, 1.00), "0.1": (0.72, 0.90, 0.99),
              "0.01": (1.05, 1.02, 1.01), "0.001": (1.05, 1.03, 1.01)}
SPEC_TABLE_DECIMALS = 2
SPEC_ENDPOINT = {"epsilon": "1", "N": 100, "significant_digits": 3,
                 "forward_euler": 6.97e-4, "backward_euler": 6.93e-4}
# Agreement of a dispatched stepper with its update written out below,
# relative to the trajectory's scale (rounding of two algebraic forms).
UPDATE_RTOL = 1e-10
# Within-row arithmetic of a stored estimator case.
ROW_RTOL = 1e-15
# Agreement of the stored table cells and their estimator cases with the
# check's own computation (the same floating-point operations on the
# recording host; another libm may need a reopened, re-recorded node).
TABLE_RTOL = 1e-12


def strict_equal(a: Any, b: Any) -> bool:
    """JSON equality that also requires equal types (a bool is not a number)."""
    if type(a) is not type(b):
        return False
    if isinstance(a, dict):
        return a.keys() == b.keys() and all(strict_equal(a[k], b[k]) for k in a)
    if isinstance(a, (list, tuple)):
        return len(a) == len(b) and all(strict_equal(x, y) for x, y in zip(a, b))
    return a == b


def spec_update(method: str, eps: float, n: int) -> Trajectory:
    """The three methods written as one-step maps of the linear problem.

    With r = h/eps and g(t) = cos t/eps - sin t, so that f(t, u) = -u/eps + g(t):
    forward Euler u+ = (1 - r) u + h g_i; backward Euler
    u+ = (u + h g_{i+1}) / (1 + r); Heun u+ = (1 - r + r^2/2) u
    + (h/2) ((1 - r) g_i + g_{i+1}).
    """
    h = 1.0 / n
    r = h / eps
    u = 2.0
    out = [u]
    for i in range(n):
        gi = math.cos(i / n) / eps - math.sin(i / n)
        gj = math.cos((i + 1) / n) / eps - math.sin((i + 1) / n)
        if method == "forward_euler":
            u = (1.0 - r) * u + h * gi
        elif method == "backward_euler":
            u = (u + h * gj) / (1.0 + r)
        else:
            u = (1.0 - r + 0.5 * r * r) * u + 0.5 * h * ((1.0 - r) * gi + gj)
        out.append(u)
    return out


def spec_times(eps: Fraction) -> list[Fraction]:
    """Builds the observation set directly from the document's wording."""
    times = {Fraction(k, 100) for k in range(101)}
    times |= {eps * j / 8 for j in range(65) if eps * j / 8 <= 1}
    return sorted(times)


def spec_regime(r: Fraction) -> str:
    """The regime of r = dt/eps as written in cases.json and the claim."""
    return "non_stiff" if r < Fraction(1, 4) else ("near_one" if r <= 4 else "stiff")


def spec_observe(traj: Trajectory, n: int, times: list[Fraction]) -> list[float]:
    """Linear interpolation on uniform levels, written out again for the check."""
    out = []
    for t in times:
        i = min(math.floor(t * n), n - 1)
        w = float(t * n - i)
        out.append(traj[i] * (1.0 - w) + traj[i + 1] * w)
    return out


def finite_numbers(value: Any) -> bool:
    """True when every number in a JSON value is finite."""
    if isinstance(value, dict):
        return all(finite_numbers(v) for v in value.values())
    if isinstance(value, list):
        return all(finite_numbers(v) for v in value)
    if isinstance(value, float):
        return math.isfinite(value)
    return True


def agree(a: Any, b: float, rtol: float = RECOMPUTE_RTOL) -> bool:
    """True when a is a finite float within rtol of the finite b."""
    return (type(a) is float and math.isfinite(a) and math.isfinite(b)
            and math.isclose(a, b, rel_tol=rtol, abs_tol=0.0))


def interface_facts(cases: dict[str, Any], stored: dict[str, Any]) -> dict[str, Any]:
    """The facts research/interfaces/ref-A.json states, except its directory digest.

    Built from the specification and the frozen files; the check requires the
    interface file to equal it (types included) apart from ``sha256``.
    """
    est = stored["estimator_cases"]
    return {
        "context": "CTX-REF-A",
        "path": "benchmarks/references/A",
        "digest_rule": "tools/imce-os directory hash of benchmarks/references/A "
                       "(OVL-REFA-TIME, OVL-REFA-ESTIMATE check it with digest_of)",
        "files": {p.name: sha256(p) for p in sorted(HERE.iterdir()) if p.name != "__pycache__"},
        "check_command": "python3 -I -B benchmarks/references/A/reference_a.py "
                         "--interface research/interfaces/ref-A.json",
        "independent_of": "IMCE C++ code; Python standard library only",
        "problem": cases["problem"],
        "epsilons": list(SPEC_EPSILONS),
        "methods": list(SPEC_ORDERS),
        "observation_set_counts": {e: stored["observation_sets"][e]["count"] for e in SPEC_EPSILONS},
        "interpolation": cases["observation_set"]["interpolation"],
        "step_ladder": list(SPEC_LADDER),
        "counterexample": {**{k: v for k, v in SPEC_COUNTEREXAMPLE.items() if k != "decimals"},
                           "estimator_case": SPEC_COUNTEREXAMPLE_CASE},
        "requests": {s: [r["id"] for r in cases["requests"] if r["split"] == s] for s in SPEC_SPLITS},
        "estimator_cases": {**{s: sum(c["split"] == s for c in est) for s in SPEC_SPLITS},
                            "regimes": [g for g in SPEC_REGIMES if any(c["regime"] == g for c in est)]},
        "distinguishing_request": {"endpoint_only": cases["distinguishing_request"]["endpoint_only"],
                                   "joint": cases["distinguishing_request"]["joint"]},
        "resource_caps_provisional": cases["resource_caps_provisional"],
        "mutation_test_command": "python3 -I -B benchmarks/references/A/mutation_test.py",
    }


def check(cases: dict[str, Any], interface: Path | None = None) -> list[dict[str, Any]]:
    """Runs every check on the stored files; returns one result per check.

    The checks read the stored ``expected.json`` and ``cases.json`` and test
    every stored number against the documents (the SPEC_* constants) and an
    assembly of the reference written separately from generate(), whose
    steppers are first checked against the one-step maps of spec_update().
    Separately, ``expected.json`` must equal generate()'s recomputation.
    """
    results: list[dict[str, Any]] = []

    def record(cid: str, acceptance: str, ok: bool, detail: Any) -> None:
        results.append({"id": cid, "acceptance": acceptance, "pass": bool(ok), "detail": detail})

    if not EXPECTED.exists():
        record("A3-expected-present", "A3", False, "expected.json missing")
        return results
    stored = json.loads(EXPECTED.read_text(encoding="utf-8"))
    doc = cases["documented_values"]

    # The documented values in cases.json are the documents' values (types included).
    dce, tab, ee = doc["counterexample"], doc["effectivity_table"], doc["endpoint_errors"]
    record("A1-documented-transcription", "A1",
           all(strict_equal(dce.get(k), v) for k, v in SPEC_COUNTEREXAMPLE.items())
           and strict_equal(dce.get("estimator_case"), SPEC_COUNTEREXAMPLE_CASE),
           {k: dce.get(k) for k in list(SPEC_COUNTEREXAMPLE) + ["estimator_case"]})
    record("A2-documented-transcription", "A2",
           strict_equal(tab.get("method"), "backward_euler")
           and strict_equal(tab.get("N"), list(SPEC_TABLE_N))
           and strict_equal(tab.get("decimals"), SPEC_TABLE_DECIMALS)
           and strict_equal(tab.get("rows"), {e: list(r) for e, r in SPEC_TABLE.items()})
           and all(strict_equal(ee.get(k), v) for k, v in SPEC_ENDPOINT.items()),
           {"table": tab.get("rows"), "endpoint_errors": ee})

    # The methods: declared as specified, and each dispatched stepper is the
    # method's one-step map (so no method can stand in for another).
    upd_bad = []
    if not strict_equal(cases["methods"], SPEC_METHODS) or \
            [m["id"] for m in SPEC_METHODS] != list(SPEC_ORDERS) or \
            any(m["order"] != SPEC_ORDERS[m["id"]] for m in SPEC_METHODS):
        upd_bad.append(f"cases.json methods {cases['methods']} differ from the specification")
    if list(METHODS) != list(SPEC_ORDERS):
        upd_bad.append(f"dispatch {list(METHODS)}")
    worst = 0.0
    for m in SPEC_ORDERS:
        for eps_s in SPEC_EPSILONS:
            e = float(Fraction(eps_s))
            for n in SPEC_LADDER:
                a = METHODS[m](e, n) if m in METHODS else []
                b = spec_update(m, e, n)
                if len(a) != len(b) or not all(math.isfinite(x) for x in a):
                    upd_bad.append(f"{m} eps={eps_s} N={n}: length or non-finite")
                    continue
                scale = max(1.0, max(abs(x) for x in b))
                dev = max(abs(x - y) for x, y in zip(a, b)) / scale
                worst = max(worst, dev)
                if not dev <= UPDATE_RTOL:
                    upd_bad.append(f"{m} eps={eps_s} N={n}: deviation {dev:.3e}")
    record("A3-method-updates", "A3", not upd_bad,
           upd_bad[:20] or {"worst_relative_deviation": worst, "tolerance": UPDATE_RTOL})

    # Frozen inputs cover exactly the documented epsilons.
    record("A1-epsilons", "A1",
           strict_equal(cases["epsilons"], list(SPEC_EPSILONS))
           and list(stored["observation_sets"]) == list(SPEC_EPSILONS),
           {"cases": cases["epsilons"], "expected": list(stored["observation_sets"])})

    # A1: the exact solution solves the problem (in-domain stencil, finite).
    ode_bad = []
    for eps_s in SPEC_EPSILONS:
        e = float(Fraction(eps_s))
        if exact(0.0, e) != 2.0:
            ode_bad.append(f"u(0) != 2 at eps={eps_s}")
        h = 1e-5 * min(e, 1.0)
        for t in (0.1 * e, 0.5 * e, 0.25, 0.5, 0.75):
            du = (exact(t + h, e) - exact(t - h, e)) / (2 * h)
            res = du - rhs(t, exact(t, e), e)
            if not (math.isfinite(res) and abs(res) <= 1e-5 / e):
                ode_bad.append(f"residual {res!r} at eps={eps_s}, t={t}")
    record("A1-exact-solves-ode", "A1", not ode_bad,
           ode_bad or "u(0)=2; finite central-difference residual within 1e-5/eps at interior points")

    # A1: stored observation sets: every rational time, float time and value.
    obs_bad = []
    times_of = {e: spec_times(Fraction(e)) for e in SPEC_EPSILONS}
    for eps_s in SPEC_EPSILONS:
        entry = stored["observation_sets"].get(eps_s)
        if entry is None:
            obs_bad.append(f"{eps_s}: missing")
            continue
        times = times_of[eps_s]
        e = float(Fraction(eps_s))
        want_exact = [f"{t.numerator}/{t.denominator}" for t in times]
        if entry["t_exact"] != want_exact or not strict_equal(entry["count"], len(times)):
            obs_bad.append(f"{eps_s}: rational times or count differ")
            continue
        if not strict_equal(entry["t"], [float(t) for t in times]):
            obs_bad.append(f"{eps_s}: float times differ")
        if len(entry["u"]) != len(times) or not all(
                agree(u, math.cos(float(t)) + math.exp(-float(t) / e), 1e-13)
                for u, t in zip(entry["u"], times)):
            obs_bad.append(f"{eps_s}: values are not cos t + exp(-t/eps) at their times")
    record("A1-observation-set", "A1", not obs_bad,
           obs_bad or {e: stored["observation_sets"][e]["count"] for e in SPEC_EPSILONS})

    # A1: the counterexample, computed here from the fixed specification, and
    # the stored documented block and frozen case compared with it.
    sc = SPEC_COUNTEREXAMPLE
    ce_eps = Fraction(sc["epsilon"])
    ce_times = spec_times(ce_eps)
    oc = spec_observe(backward_euler(float(ce_eps), sc["N_coarse"]), sc["N_coarse"], ce_times)
    of = spec_observe(backward_euler(float(ce_eps), sc["N_fine"]), sc["N_fine"], ce_times)
    ue = [exact(float(t), float(ce_eps)) for t in ce_times]
    pointwise = max(abs(a - b) for a, b in zip(oc, of))
    true_fine = max(abs(a - b) for a, b in zip(of, ue))
    sdoc = stored["documented"]
    sce = sdoc["counterexample"]
    record("A1-counterexample-peaks", "A1",
           max(oc) == 2.0 and max(of) == 2.0 and abs(max(oc) - max(of)) == sc["difference_of_peaks"]
           and strict_equal(sce.get("peak_coarse"), 2.0) and strict_equal(sce.get("peak_fine"), 2.0)
           and strict_equal(sce.get("difference_of_peaks"), 0.0),
           {"peak_coarse": max(oc), "peak_fine": max(of), "stored": sce})
    record("A1-counterexample-pointwise", "A1",
           rounds_to(pointwise, sc["pointwise_difference"], sc["decimals"])
           and agree(sce.get("pointwise_difference"), pointwise),
           {"computed": pointwise, "stored": sce.get("pointwise_difference"),
            "documented": sc["pointwise_difference"]})
    record("A1-counterexample-true-error", "A1",
           rounds_to(true_fine, sc["true_sampled_max_error_fine"], sc["decimals"])
           and agree(sce.get("true_sampled_max_error_fine"), true_fine),
           {"computed": true_fine, "stored": sce.get("true_sampled_max_error_fine"),
            "documented": sc["true_sampled_max_error_fine"]})
    key = (sc["method"], sc["epsilon"], sc["N_coarse"], sc["N_fine"], "sampled_max")
    rows = [c for c in stored["estimator_cases"]
            if (c["method"], c["epsilon"], c["N_coarse"], c["N_fine"], c["observation"]) == key]
    named = [c for c in stored["estimator_cases"] if c["id"] == SPEC_COUNTEREXAMPLE_CASE]
    row = rows[0] if len(rows) == 1 else None
    record("A1-counterexample-frozen-case", "A1",
           row is not None and named == [row] and row["split"] == "test"
           and strict_equal(row["order"], 1)
           and agree(row["difference"], pointwise) and agree(row["true_error_fine"], true_fine)
           and row["estimate"] == row["difference"] and row["estimate"] > 0,
           row if row is not None else f"{len(rows)} rows with the pair, {len(named)} with the id")

    # A2: the effectivity table and endpoint errors, computed here, and the
    # stored documented block compared with them.
    cells = []
    table_value = {}
    stab = sdoc["effectivity_table"]
    for eps_s, stated_row in SPEC_TABLE.items():
        e = float(Fraction(eps_s))
        srow = stab.get(eps_s, [])
        for i, (n, stated) in enumerate(zip(SPEC_TABLE_N, stated_row)):
            un = backward_euler(e, n)[-1]
            u2n = backward_euler(e, 2 * n)[-1]
            value = abs(un - u2n) / abs(u2n - exact(1.0, e))
            table_value[(eps_s, n)] = value
            st = srow[i] if i < len(srow) else None
            cells.append({"epsilon": eps_s, "N": n, "documented": stated, "computed": value,
                          "stored": st,
                          "pass": rounds_to(value, stated, SPEC_TABLE_DECIMALS)
                          and agree(st, value, TABLE_RTOL)})
    record("A2-effectivity-table", "A2",
           len(cells) == 12 and all(c["pass"] for c in cells)
           and list(stab) == list(SPEC_TABLE) and all(len(r) == 3 for r in stab.values()), cells)
    e1 = float(Fraction(SPEC_ENDPOINT["epsilon"]))
    errs = {}
    see = sdoc["endpoint_errors"]
    for m in ("forward_euler", "backward_euler"):
        value = abs(METHODS[m](e1, SPEC_ENDPOINT["N"])[-1] - exact(1.0, e1))
        errs[m] = {"documented": SPEC_ENDPOINT[m], "computed": value, "stored": see.get(m),
                   "pass": sig_rounds_to(value, SPEC_ENDPOINT[m], SPEC_ENDPOINT["significant_digits"])
                   and agree(see.get(m), value)}
    record("A2-endpoint-errors", "A2",
           all(v["pass"] for v in errs.values()) and list(see) == list(errs), errs)
    link = []
    for eps_s, stated_row in SPEC_TABLE.items():
        for n, stated in zip(SPEC_TABLE_N, stated_row):
            if n not in SPEC_LADDER[:-1]:
                continue
            match = [c for c in stored["estimator_cases"]
                     if (c["method"], c["epsilon"], c["N_coarse"], c["N_fine"], c["observation"])
                     == ("backward_euler", eps_s, n, 2 * n, "endpoint")]
            cell = stab.get(eps_s, [None] * 3)[SPEC_TABLE_N.index(n)] if eps_s in stab else None
            ok = (len(match) == 1
                  and rounds_to(match[0]["effectivity"], stated, SPEC_TABLE_DECIMALS)
                  and agree(match[0]["effectivity"], table_value[(eps_s, n)], TABLE_RTOL)
                  and type(cell) is float and agree(match[0]["effectivity"], cell, TABLE_RTOL))
            link.append({"epsilon": eps_s, "N": n, "matches": len(match), "pass": ok})
    record("A2-table-matches-estimator-cases", "A2",
           len(link) == 8 and all(c["pass"] for c in link), link)

    # A3: requests.
    reqs = cases["requests"]
    combos = [(r["split"], r["epsilon"], r["target"]) for r in reqs]
    want = {(s, e, t) for s in SPEC_SPLITS for e in SPEC_EPSILONS for t in SPEC_TARGETS}
    tol_ok = all(type(v) is float and math.isfinite(v) and v > 0
                 for r in reqs for v in r["tolerances"].values())
    targets_ok = all(set(r["tolerances"]) == SPEC_TARGETS.get(r["target"]) for r in reqs)
    keys: dict[tuple, set] = {}
    for r in reqs:
        keys.setdefault((r["epsilon"], r["target"], json.dumps(r["tolerances"], sort_keys=True)),
                        set()).add(r["split"])
    disjoint = all(len(s) == 1 for s in keys.values())
    ids = [r["id"] for r in reqs]
    record("A3-requests", "A3",
           len(reqs) == 24 and len(set(ids)) == 24 and len(set(combos)) == 24
           and set(combos) == want and tol_ok and targets_ok and disjoint,
           {"requests": len(reqs), "unique_ids": len(set(ids)),
            "split_eps_target_complete": set(combos) == want and len(set(combos)) == len(combos),
            "positive_tolerances": tol_ok, "targets_match_tolerances": targets_ok, "disjoint": disjoint})

    # A3: ladder.
    steps = ladder(cases["step_ladder"])
    record("A3-ladder", "A3", strict_equal(steps, list(SPEC_LADDER)), steps)

    # The reference solutions assembled again, separately from generate().
    traj: dict[tuple[str, str, int], Trajectory] = {}
    obs: dict[tuple[str, str, int], list[float]] = {}
    true_err: dict[tuple[str, str, int], dict[str, float]] = {}
    for m in SPEC_ORDERS:
        if m not in METHODS:
            continue
        for eps_s in SPEC_EPSILONS:
            e = float(Fraction(eps_s))
            for n in SPEC_LADDER:
                t_ = METHODS[m](e, n)
                o_ = spec_observe(t_, n, times_of[eps_s])
                traj[(m, eps_s, n)], obs[(m, eps_s, n)] = t_, o_
                true_err[(m, eps_s, n)] = {
                    "endpoint": abs(t_[-1] - exact(1.0, e)),
                    "sampled_max": max(abs(a - exact(float(t), e)) for a, t in zip(o_, times_of[eps_s]))}

    # A3: stored errors: each (method, eps, N) of the ladder once, equal to the assembly.
    err_bad = []
    keys_err = [(x["method"], x["epsilon"], x["N"]) for x in stored["errors"]]
    want_err = {(m, e, n) for m in SPEC_ORDERS for e in SPEC_EPSILONS for n in SPEC_LADDER}
    if len(keys_err) != len(want_err) or set(keys_err) != want_err or set(true_err) != want_err:
        err_bad.append(f"{len(keys_err)} rows; expected the {len(want_err)} combinations once each")
    for x in stored["errors"]:
        k = (x["method"], x["epsilon"], x["N"])
        if k in true_err and not (agree(x["endpoint_error"], true_err[k]["endpoint"])
                                  and agree(x["sampled_max_error"], true_err[k]["sampled_max"])
                                  and x["r"] == float(1 / (x["N"] * Fraction(x["epsilon"])))):
            err_bad.append(f"{k}: errors or r")
    record("A3-errors", "A3", not err_bad, err_bad[:20] or {"rows": len(keys_err)})
    stored_err = {(x["method"], x["epsilon"], x["N"]): x for x in stored["errors"]}

    # A3: estimator cases: the full set, each row's split, regime and numbers.
    est = stored["estimator_cases"]
    est_bad = []
    combos_e = [(c["method"], c["epsilon"], c["N_coarse"], c["N_fine"], c["observation"]) for c in est]
    want_e = {(m, e, n, 2 * n, o) for m in SPEC_ORDERS for e in SPEC_EPSILONS
              for n in SPEC_LADDER[:-1] for o in SPEC_OBSERVATIONS}
    if len(est) != len(want_e) or len(set(combos_e)) != len(est) or set(combos_e) != want_e:
        est_bad.append(f"{len(est)} rows; expected the {len(want_e)} combinations once each")
    if len({c["id"] for c in est}) != len(est):
        est_bad.append("duplicate ids")
    for c, combo in zip(est, combos_e):
        if combo not in want_e or (combo[0], combo[1], combo[3]) not in true_err:
            continue
        m, eps_s, n, n2, o = combo
        k = SPEC_LADDER.index(n)
        r = 1 / (n * Fraction(eps_s))
        p = SPEC_ORDERS[m]
        expect = {"split": "test" if k % 2 == 0 else "calibration", "regime": spec_regime(r),
                  "order": p, "explicit_stable": m == "backward_euler" or r < 2, "r": float(r)}
        if any(not strict_equal(c[key], val) for key, val in expect.items()):
            est_bad.append(f"{c['id']}: split, regime, order, r or stability flag")
            continue
        if o == "endpoint":
            diff = abs(traj[(m, eps_s, n)][-1] - traj[(m, eps_s, n2)][-1])
        else:
            diff = max(abs(a - b) for a, b in zip(obs[(m, eps_s, n)], obs[(m, eps_s, n2)]))
        fine = true_err[(m, eps_s, n2)][o]
        stored_fine = stored_err.get((m, eps_s, n2), {}).get(
            "endpoint_error" if o == "endpoint" else "sampled_max_error")
        independent = (agree(c["difference"], diff) and agree(c["true_error_fine"], fine)
                       and diff > 0 and fine > 0
                       and agree(c["estimate"], diff / (2 ** p - 1))
                       and agree(c["effectivity"], diff / (2 ** p - 1) / fine))
        within = (agree(c["estimate"], c["difference"] / (2 ** p - 1), ROW_RTOL)
                  and agree(c["effectivity"], c["estimate"] / c["true_error_fine"], ROW_RTOL)
                  and strict_equal(c["true_error_fine"], stored_fine))
        if not (independent and within):
            est_bad.append(f"{c['id']}: " + ("" if independent else "differs from the assembly; ")
                           + ("" if within else "row arithmetic or fine error differs from its errors row"))
    cover = {(c["split"], c["regime"]) for c in est}
    if not all((s, g) in cover for s in SPEC_SPLITS for g in SPEC_REGIMES):
        est_bad.append("a split lacks a regime")
    record("A3-estimator-split", "A3", not est_bad,
           est_bad[:20] or {"cases": len(est), "split_regimes": sorted(cover)})

    # A3: the distinguishing pair, decided from the assembly and from the
    # stored errors by direct comparison; both must give the published decisions.
    spec = cases["distinguishing_request"]
    by_id = {r["id"]: r for r in reqs}
    end, joint = by_id.get(spec["endpoint_only"]), by_id.get(spec["joint"])
    dist_ok = False
    detail: Any = "requests missing"
    if end is not None and joint is not None and joint["epsilon"] in SPEC_EPSILONS:
        te = end["tolerances"].get("endpoint_abs")
        je = joint["tolerances"].get("endpoint_abs")
        js = joint["tolerances"].get("sampled_max_abs")
        pair_ok = (end["split"] == joint["split"] == "test" and end["epsilon"] == joint["epsilon"]
                   and end["target"] == "endpoint" and joint["target"] == "joint"
                   and te is not None and te == je and js is not None
                   and spec["coarse_method"] == "backward_euler" and spec["coarse_N"] == 10)
        if pair_ok and set(true_err) == want_err and set(stored_err) == want_err:
            decisions = {}
            for source, endpoint, sampled in (
                    ("assembly", lambda k: true_err[k]["endpoint"], lambda k: true_err[k]["sampled_max"]),
                    ("stored", lambda k: stored_err[k]["endpoint_error"],
                     lambda k: stored_err[k]["sampled_max_error"])):
                ck = ("backward_euler", end["epsilon"], 10)
                decisions[source] = {
                    "coarse_meets_endpoint_only": endpoint(ck) <= te,
                    "coarse_meets_joint": endpoint(ck) <= je and sampled(ck) <= js,
                    "joint_feasible_in_ladder": [
                        f"{m}:{n}" for m in sorted(SPEC_ORDERS) for n in SPEC_LADDER
                        if (m == "backward_euler" or 1 / (n * Fraction(joint["epsilon"])) < 2)
                        and endpoint((m, joint["epsilon"], n)) <= je
                        and sampled((m, joint["epsilon"], n)) <= js]}
            sd = stored["distinguishing"]
            a = decisions["assembly"]
            dist_ok = (a["coarse_meets_endpoint_only"] is True and a["coarse_meets_joint"] is False
                       and bool(a["joint_feasible_in_ladder"])
                       and strict_equal(decisions["stored"], a) and strict_equal(sd, a))
            detail = {"decisions": decisions, "published": sd}
        else:
            detail = "pair not in test with equal epsilon and endpoint tolerance, wrong targets, or errors incomplete"
    record("A3-distinguishing-request", "A3", dist_ok, detail)

    # A3: expected.json is finite and equals generate()'s recomputation.
    bad: list[str] = []
    try:
        fresh = generate(cases)
        close(stored, fresh, "", bad)
    except (KeyError, ValueError, ZeroDivisionError) as error:
        bad.append(f"generate() failed: {error!r}")
    finite = finite_numbers(stored)
    record("A3-expected-recomputes", "A3", finite and not bad,
           (bad[:20] + ([] if finite else ["non-finite number"])) or f"finite; rtol {RECOMPUTE_RTOL}")

    # A3: SHA256SUMS lists each pinned file exactly once with its digest.
    sums_bad = []
    entries: list[tuple[str, str]] = []
    if SUMS.exists():
        for line in SUMS.read_text(encoding="utf-8").splitlines():
            digest, sep, name = line.partition("  ")
            if not sep or len(digest) != 64 or any(ch not in "0123456789abcdef" for ch in digest):
                sums_bad.append(f"malformed line {line!r}")
            entries.append((name, digest))
    else:
        sums_bad.append("SHA256SUMS missing")
    names = [n for n, _ in entries]
    if sorted(names) != sorted(PINNED):
        sums_bad.append(f"listed {names}, expected each of {list(PINNED)} once")
    for name, digest in entries:
        if name in PINNED and digest != sha256(HERE / name):
            sums_bad.append(f"{name}: digest differs")
    record("A3-sha256sums", "A3", not sums_bad, sums_bad or dict(entries))

    if interface is not None:
        record(*interface_check(interface, cases, stored))
    return results


def interface_check(path: Path, cases: dict[str, Any], stored: dict[str, Any]) -> tuple:
    """Checks that the interface file states exactly this directory's facts.

    The directory digest itself is the repository tool's hash and is checked
    by the overlaps (digest_of); every other field must equal interface_facts().
    """
    try:
        iface = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as error:
        return "A3-interface", "A3", False, f"unreadable: {error}"
    try:
        want = interface_facts(cases, stored)
    except (KeyError, TypeError) as error:
        return "A3-interface", "A3", False, f"the frozen files lack an interface fact: {error!r}"
    rest = {k: v for k, v in iface.items() if k != "sha256"}
    bad = [k for k in sorted(set(rest) | set(want))
           if k not in rest or k not in want or not strict_equal(rest[k], want[k])]
    if not strict_equal(rest, want) and not bad:
        bad.append("fields differ")
    digest = iface.get("sha256")
    if not (isinstance(digest, str) and len(digest) == 64
            and all(ch in "0123456789abcdef" for ch in digest)):
        bad.append("sha256 is not a SHA-256 digest")
    named = [c for c in stored["estimator_cases"]
             if c["id"] == iface.get("counterexample", {}).get("estimator_case")]
    if len(named) != 1:
        bad.append("counterexample.estimator_case does not resolve to one frozen case")
    return "A3-interface", "A3", not bad, bad or "equal to the facts of the frozen files"


def printable(value: Any) -> Any:
    """Replaces non-finite numbers by strings so the report is strict JSON."""
    if isinstance(value, dict):
        return {k: printable(v) for k, v in value.items()}
    if isinstance(value, (list, tuple)):
        return [printable(v) for v in value]
    if isinstance(value, float) and not math.isfinite(value):
        return repr(value)
    return value


def main(argv: list[str] | None = None) -> int:
    """Command-line entry: check by default, regenerate with --write."""
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--write", action="store_true",
                        help="regenerate expected.json and SHA256SUMS")
    parser.add_argument("--interface", type=Path,
                        help="also check this interface file (research/interfaces/ref-A.json)")
    parser.add_argument("--print-interface", action="store_true",
                        help="print the interface facts (without the directory digest)")
    args = parser.parse_args(argv)
    cases = json.loads(CASES.read_text(encoding="utf-8"))
    if args.write:
        # Serialisation refuses a non-finite number before anything is written.
        text = json.dumps(generate(cases), indent=1, allow_nan=False) + "\n"
        EXPECTED.write_text(text, encoding="utf-8")
        SUMS.write_text("".join(f"{sha256(HERE / n)}  {n}\n" for n in PINNED), encoding="utf-8")
        print("wrote expected.json and SHA256SUMS; run without --write to check")
        return 0
    if args.print_interface:
        stored = json.loads(EXPECTED.read_text(encoding="utf-8"))
        print(json.dumps(interface_facts(cases, stored), indent=2, ensure_ascii=False))
        return 0
    try:
        results = check(cases, args.interface)
    except Exception as error:  # a malformed frozen file must fail, never pass
        results = [{"id": "check-raised", "acceptance": "A3", "pass": False, "detail": repr(error)}]
    failed = [r["id"] for r in results if not r["pass"]]
    report = {"script": "benchmarks/references/A/reference_a.py", "python": sys.version.split()[0],
              "checks": results, "failed": failed, "verdict": "fail" if failed else "pass"}
    print(json.dumps(printable(report), indent=1, allow_nan=False))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
