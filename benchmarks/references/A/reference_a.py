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
``expected.json``; ``SHA256SUMS`` pins the bytes of all three files.

Usage::

    python3 -I -B reference_a.py            # check; JSON report on stdout
    python3 -I -B reference_a.py --write    # regenerate expected.json and SHA256SUMS

The check exits 0 only when every check passes. ``--write`` is used once
when freezing; after that the files change only by reopening CTX-REF-A.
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
PINNED = ("cases.json", "expected.json", "reference_a.py")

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
        if not math.isclose(a, b, rel_tol=RECOMPUTE_RTOL, abs_tol=0.0):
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


def check(cases: dict[str, Any]) -> list[dict[str, Any]]:
    """Runs every check; returns one result per check."""
    results: list[dict[str, Any]] = []

    def record(cid: str, acceptance: str, ok: bool, detail: Any) -> None:
        results.append({"id": cid, "acceptance": acceptance, "pass": bool(ok), "detail": detail})

    fresh = generate(cases)
    doc = cases["documented_values"]
    got = fresh["documented"]

    # A1: exact solution, observation set and counterexample.
    ode_bad = []
    for eps_s in cases["epsilons"]:
        e = float(Fraction(eps_s))
        if exact(0.0, e) != 2.0:
            ode_bad.append(f"u(0) != 2 at eps={eps_s}")
        for t in (0.1 * e, e, 0.5, 0.9):
            h = 1e-5 * min(e, 1.0)
            du = (exact(t + h, e) - exact(t - h, e)) / (2 * h)
            res = du - rhs(t, exact(t, e), e)
            if abs(res) > 1e-5 / e:
                ode_bad.append(f"residual {res:.3e} at eps={eps_s}, t={t}")
    record("A1-exact-solves-ode", "A1", not ode_bad, ode_bad or "u(0)=2 and central-difference residual small")
    obs_bad = []
    for eps_s in cases["epsilons"]:
        eps = Fraction(eps_s)
        times = observation_set(eps, cases["observation_set"])
        must = {Fraction(k, 100) for k in range(101)} | {eps * j / 8 for j in range(65) if eps * j / 8 <= 1}
        if set(times) != must or times != sorted(times) or len(set(times)) != len(times):
            obs_bad.append(eps_s)
        if not all(0 <= t <= 1 for t in times):
            obs_bad.append(f"{eps_s}: outside [0,1]")
    record("A1-observation-set", "A1", not obs_bad,
           obs_bad or {e: fresh["observation_sets"][e]["count"] for e in cases["epsilons"]})
    ce, dce = got["counterexample"], doc["counterexample"]
    record("A1-counterexample-peaks", "A1",
           ce["difference_of_peaks"] == dce["difference_of_peaks"] and ce["peak_coarse"] == 2.0
           and ce["peak_fine"] == 2.0, ce)
    record("A1-counterexample-pointwise", "A1",
           rounds_to(ce["pointwise_difference"], dce["pointwise_difference"], dce["decimals"]),
           {"computed": ce["pointwise_difference"], "documented": dce["pointwise_difference"]})
    record("A1-counterexample-true-error", "A1",
           rounds_to(ce["true_sampled_max_error_fine"], dce["true_sampled_max_error_fine"], dce["decimals"]),
           {"computed": ce["true_sampled_max_error_fine"], "documented": dce["true_sampled_max_error_fine"]})

    # A2: effectivity table and endpoint errors.
    tab = doc["effectivity_table"]
    cells = []
    for eps_s, row in tab["rows"].items():
        for n, stated, value in zip(tab["N"], row, got["effectivity_table"][eps_s], strict=True):
            cells.append({"epsilon": eps_s, "N": n, "documented": stated, "computed": value,
                          "pass": rounds_to(value, stated, tab["decimals"])})
    record("A2-effectivity-table", "A2", all(c["pass"] for c in cells), cells)
    ee = doc["endpoint_errors"]
    errs = {m: {"documented": ee[m], "computed": got["endpoint_errors"][m],
                "pass": sig_rounds_to(got["endpoint_errors"][m], ee[m], ee["significant_digits"])}
            for m in ("forward_euler", "backward_euler")}
    record("A2-endpoint-errors", "A2", all(v["pass"] for v in errs.values()), errs)
    by_id = {c["id"]: c for c in fresh["estimator_cases"]}
    link_bad = []
    for eps_s in tab["rows"]:
        for n, value in zip(tab["N"], got["effectivity_table"][eps_s]):
            case = by_id.get(f"A-EST-backward_euler-{fmt_eps(eps_s)}-{n}-endpoint")
            if case is not None and not math.isclose(case["effectivity"], value, rel_tol=1e-12):
                link_bad.append(case["id"])
    record("A2-table-matches-estimator-cases", "A2", not link_bad, link_bad or "consistent")

    # A3: frozen cases, ladders, tolerances and hashes.
    reqs = cases["requests"]
    ids = [r["id"] for r in reqs]
    keys = {}
    for r in reqs:
        keys.setdefault((r["epsilon"], r["target"], json.dumps(r["tolerances"], sort_keys=True)), set()).add(r["split"])
    tol_ok = all(isinstance(v, float) and v > 0 for r in reqs for v in r["tolerances"].values())
    targets_ok = all(
        set(r["tolerances"]) == {"endpoint": {"endpoint_abs"}, "sampled_max": {"sampled_max_abs"},
                                 "joint": {"endpoint_abs", "sampled_max_abs"}}[r["target"]] for r in reqs)
    splits = {r["split"] for r in reqs}
    kinds = {(r["split"], r["target"]) for r in reqs}
    record("A3-requests", "A3",
           len(ids) == len(set(ids)) and all(len(s) == 1 for s in keys.values()) and tol_ok and targets_ok
           and splits == {"calibration", "test"}
           and all((s, k) in kinds for s in splits for k in ("endpoint", "sampled_max", "joint")),
           {"requests": len(reqs), "unique": len(set(ids)), "positive_tolerances": tol_ok,
            "disjoint": all(len(s) == 1 for s in keys.values())})
    steps = ladder(cases["step_ladder"])
    record("A3-ladder", "A3",
           all(b == 2 * a for a, b in zip(steps, steps[1:])) and steps[0] > 0, steps)
    est = fresh["estimator_cases"]
    est_ids = [c["id"] for c in est]
    cover = {(c["split"], c["regime"]) for c in est}
    record("A3-estimator-split", "A3",
           len(est_ids) == len(set(est_ids))
           and all((s, g) in cover for s in ("calibration", "test") for g in ("non_stiff", "near_one", "stiff"))
           and f"A-EST-backward_euler-{fmt_eps(dce['epsilon'])}-{dce['N_coarse']}-sampled_max"
           in {c["id"] for c in est if c["split"] == "test"},
           {"cases": len(est), "split_regimes": sorted(cover)})
    dist = fresh["distinguishing"]
    record("A3-distinguishing-request", "A3",
           dist["coarse_meets_endpoint_only"] and not dist["coarse_meets_joint"]
           and bool(dist["joint_feasible_in_ladder"]), dist)
    if EXPECTED.exists():
        bad: list[str] = []
        close(json.loads(EXPECTED.read_text(encoding="utf-8")), fresh, "", bad)
        record("A3-expected-recomputes", "A3", not bad, bad[:20] or f"rtol {RECOMPUTE_RTOL}")
    else:
        record("A3-expected-recomputes", "A3", False, "expected.json missing")
    sums_bad = []
    listed = {}
    if SUMS.exists():
        for line in SUMS.read_text(encoding="utf-8").splitlines():
            digest, name = line.split("  ", 1)
            listed[name] = digest
    for name in PINNED:
        if listed.get(name) != sha256(HERE / name):
            sums_bad.append(name)
    if set(listed) != set(PINNED):
        sums_bad.append("listed files differ")
    record("A3-sha256sums", "A3", not sums_bad, sums_bad or listed)
    return results


def main(argv: list[str] | None = None) -> int:
    """Command-line entry: check by default, regenerate with --write."""
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--write", action="store_true",
                        help="regenerate expected.json and SHA256SUMS")
    args = parser.parse_args(argv)
    cases = json.loads(CASES.read_text(encoding="utf-8"))
    if args.write:
        EXPECTED.write_text(json.dumps(generate(cases), indent=1) + "\n", encoding="utf-8")
        SUMS.write_text("".join(f"{sha256(HERE / n)}  {n}\n" for n in PINNED), encoding="utf-8")
    results = check(cases)
    failed = [r["id"] for r in results if not r["pass"]]
    report = {"script": "benchmarks/references/A/reference_a.py", "python": sys.version.split()[0],
              "checks": results, "failed": failed, "verdict": "fail" if failed else "pass"}
    print(json.dumps(report, indent=1))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
