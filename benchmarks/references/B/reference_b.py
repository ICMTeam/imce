# SPDX-License-Identifier: Apache-2.0
"""Independent reference for benchmark B (spatial heterogeneity at M2).

This script uses only the Python standard library and no IMCE code. From
``docs/mathematics/benchmarks.md`` (section B) it computes, for
``-(a u')' = 1`` on ``[0, 1]`` with ``u(0) = u(1) = 0`` and
``a(x) = 2 + sin(2 pi x / eps)``, at the periods ``eps = 1/4, 1/16, 1/64``:

* the flux constant ``C = int y/a / int 1/a`` by period-split Gauss-Legendre
  quadrature (each period cut into equal sub-intervals, a fixed number of
  nodes on each), checked against ``1/2 + eps/12`` to 1e-15, and the mean
  inverse coefficient against ``1/sqrt(3)``;
* the finite-scale solution ``u_eps(x) = int_0^x (C - y)/a(y) dy`` on a
  frozen observation set of 16 phases per period, both boundary values,
  and the flux ``q = a u_eps' = C - x`` with ``q' = -1``, the flux being
  recovered from the quadrature-built ``u_eps`` by a local central
  difference;
* the effective solution ``u_0 = x (1 - x) / (2 sqrt 3)``, ``q_0 = 1/2 - x``,
  and the model errors: the mean ``|int u_eps - int u_0|`` (order eps^2,
  0.66 % of the finite-scale mean at eps = 1/4), the pointwise
  maximum ``|u_eps - u_0|`` (order eps), the gradient maximum
  ``|u_eps' - u_0'|`` (order 1) and the flux ``q_eps - q_0 = C - 1/2``
  (order eps), with the agreement ``u_eps = u_0`` at period boundaries;
* the reference error allowance: the largest change of every stored
  quantity when the sub-intervals per period are halved.

The frozen inputs are in ``cases.json``; the generated reference is
``expected.json``; ``mutation_test.py`` shows that each listed defect makes
the check fail; ``SHA256SUMS`` pins the bytes of these four files.

Usage::

    python3 -I -B reference_b.py            # check; JSON report on stdout
    python3 -I -B reference_b.py --write    # regenerate expected.json and SHA256SUMS only
    python3 -I -B reference_b.py --interface research/interfaces/ref-B.json

The check exits 0 only when every check passes. ``--write`` (which does not
check, and refuses a non-finite number) is used when freezing; after that the
files change only by reopening CTX-REF-B.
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
PINNED = ("cases.json", "expected.json", "mutation_test.py", "reference_b.py")

# The specification the frozen files must satisfy, transcribed from
# benchmarks.md section B and fixed here independently of cases.json and of
# generate(), so that a regenerated, smaller or relaxed reference fails.
SPEC_PERIODS = ("1/4", "1/16", "1/64")
SPEC_COEFFICIENT = "a(x) = 2 + sin(2 pi x / epsilon)"
SPEC_FLUX_TOL = 1e-15            # "C = 1/2 + eps/12 ... to 1e-15" (CTX-REF-B A1)
SPEC_MEAN_RELATIVE_PERCENT = 0.66  # "about 0.66 % relative at eps = 1/4"
SPEC_MEAN_DECIMALS = 2
SPEC_ORDERS = {"mean": 2, "pointwise": 1, "gradient": 0, "flux": 1}
SPEC_PHASES = 16                 # observation phases per period ("several")
SPEC_MIN_PHASES = 8
# Quadrature: nodes per sub-interval, sub-intervals per period for the
# reference and for the coarser run that bounds its error.
SPEC_NODES = 20
SPEC_SUBINTERVALS = 32
SPEC_COARSE_SUBINTERVALS = 16

# Tolerances of the checks, each with its origin.
# The mean inverse coefficient over whole periods is 1/sqrt(3) exactly; the
# quadrature reproduces it to a few units in the last place.
INVERSE_MEAN_TOL = 4e-16
# u(1) = C int 1/a - int y/a vanishes by the definition of C; its value is
# the rounding of the two sums (about 1e-16 of quantities near 0.3).
BOUNDARY_TOL = 1e-15
# u_eps = u_0 at every period boundary (benchmarks.md); the difference is
# the rounding of sums of size 0.05.
PERIOD_BOUNDARY_TOL = 1e-15
# Reference error allowance: the halving of the sub-intervals per period
# must change no stored quantity by more than this (absolute; the
# quantities are below 1 and the integrands analytic).
ALLOWANCE_TOL = 1e-14
# Flux recovered by a central difference of the quadrature-built u_eps with
# step h = eps/4096 and one Richardson extrapolation: truncation O(h^4)
# times derivatives of 1/a that grow like (2 pi/eps)^4, and cancellation
# about 1e-16/h. Observed at most 4e-14; the bound leaves a factor 25.
FLUX_RECOVERY_TOL = 1e-12
# Slope of the recovered flux between neighbouring observation points
# (spacing eps/16 >= 1/1024): the recovery error divided by the spacing.
# Observed at most 4e-11.
FLUX_SLOPE_TOL = 1e-9
# Observed order between consecutive periods (ratio 4). The pointwise error
# is pre-asymptotic at eps = 1/4 (observed 0.86); the bounds accept
# 0.75 <= p <= 1.25 for order 1, 1.9 <= p <= 2.1 for order 2 and
# |p| <= 0.25 for order 0, with the gradient error at least 0.1.
ORDER_BOUNDS = {"mean": (1.9, 2.1), "pointwise": (0.75, 1.25),
                "gradient": (-0.25, 0.25), "flux": (0.999, 1.001)}
GRADIENT_FLOOR = 0.1
# Agreement between a recomputation and expected.json, relative 1e-13 or
# absolute 1e-17 (for values near zero): the values are deterministic IEEE
# computations; the slack absorbs last-digit differences of the platform's
# sin. The checks of the stated tolerances below read the stored arrays and
# a fresh coarse computation, not the stored summaries.
RECOMPUTE_RTOL = 1e-13
RECOMPUTE_ATOL = 1e-17


def gauss_legendre(n: int) -> tuple[list[float], list[float]]:
    """Nodes and weights of the n-point Gauss-Legendre rule on [-1, 1].

    Newton's method on the Legendre polynomial from the Chebyshev guess.
    """
    nodes, weights = [], []
    for i in range(1, n + 1):
        x = math.cos(math.pi * (i - 0.25) / (n + 0.5))
        dp = 1.0
        for _ in range(100):
            p0, p1 = 1.0, x
            for k in range(2, n + 1):
                p0, p1 = p1, ((2 * k - 1) * x * p1 - (k - 1) * p0) / k
            dp = n * (x * p1 - p0) / (x * x - 1.0)
            step = p1 / dp
            x -= step
            if abs(step) < 1e-17:
                break
        nodes.append(x)
        weights.append(2.0 / ((1.0 - x * x) * dp * dp))
    return nodes, weights


class Problem:
    """Benchmark B at one period, with a given period-split quadrature."""

    def __init__(self, period: Fraction, subintervals: int, nodes: int) -> None:
        self.period = period
        self.eps = float(period)
        self.count = int(round(1 / period)) * subintervals  # sub-intervals on [0, 1]
        self.edges = [Fraction(j, self.count) for j in range(self.count + 1)]
        self.rule = gauss_legendre(nodes)
        self.inverse_mean = self.integral(lambda y: 1.0 / self.a(y))
        self.first_moment = self.integral(lambda y: y / self.a(y))
        self.c = self.first_moment / self.inverse_mean

    def a(self, x: float) -> float:
        """The coefficient a(x) = 2 + sin(2 pi x / eps)."""
        return 2.0 + math.sin(2.0 * math.pi * x / self.eps)

    def piece(self, f: Callable[[float], float], lo: float, hi: float) -> float:
        """Gauss-Legendre approximation of the integral of f over [lo, hi]."""
        mid, half = (lo + hi) / 2, (hi - lo) / 2
        return half * math.fsum(w * f(mid + half * x) for x, w in zip(*self.rule))

    def pieces(self, f: Callable[[float], float]) -> list[float]:
        """The integral of f over each sub-interval, in order."""
        return [self.piece(f, float(lo), float(hi))
                for lo, hi in zip(self.edges, self.edges[1:])]

    def integral(self, f: Callable[[float], float]) -> float:
        """The integral of f over [0, 1], summed over the sub-intervals."""
        return math.fsum(self.pieces(f))

    def flux_integrand(self, y: float) -> float:
        """u_eps'(y) = (C - y) / a(y)."""
        return (self.c - y) / self.a(y)

    def solution(self, points: list[Fraction]) -> list[float]:
        """u_eps at points that are sub-interval edges, by accumulated pieces."""
        parts = self.pieces(self.flux_integrand)
        index = {edge: j for j, edge in enumerate(self.edges)}
        return [math.fsum(parts[:index[x]]) for x in points]

    def mean(self) -> float:
        """int_0^1 u_eps = int_0^1 (1 - y)(C - y)/a(y) dy (by parts)."""
        return self.integral(lambda y: (1.0 - y) * self.flux_integrand(y))

    def recovered_flux(self, x: float) -> float:
        """a(x) times the central difference of u_eps around x.

        The difference of u_eps over [x - h, x + h] is integrated directly
        (the same rule on that interval), with h = eps/4096 and h/2 combined
        by one Richardson step.
        """
        def diff(h: float) -> float:
            return self.piece(self.flux_integrand, x - h, x + h) / (2 * h)
        h = self.eps / 4096
        return self.a(x) * (4 * diff(h / 2) - diff(h)) / 3


def observation_points(period: Fraction, phases: int) -> list[Fraction]:
    """x = j eps / phases for j = 0 .. phases / eps: every phase of every period."""
    count = int(round(phases / period))
    return [Fraction(j, 1) * period / phases for j in range(count + 1)]


def effective(x: float) -> tuple[float, float, float]:
    """u_0, u_0' and q_0 of the effective medium (harmonic mean sqrt 3)."""
    s3 = math.sqrt(3.0)
    return x * (1.0 - x) / (2 * s3), (1.0 - 2 * x) / (2 * s3), 0.5 - x


def period_case(period: Fraction, cases: dict[str, Any]) -> dict[str, Any]:
    """The stored reference of one period."""
    quad = cases["quadrature"]
    fine = Problem(period, quad["subintervals_per_period"], quad["nodes"])
    coarse = Problem(period, quad["coarse_subintervals_per_period"], quad["nodes"])
    points = observation_points(period, cases["observation"]["phases_per_period"])
    xs = [float(x) for x in points]
    u = fine.solution(points)
    u_coarse = coarse.solution(points)
    du = [fine.flux_integrand(x) for x in xs]
    eff = [effective(x) for x in xs]
    mean, mean_coarse = fine.mean(), coarse.mean()
    mean0 = 1.0 / (12.0 * math.sqrt(3.0))
    boundaries = [j for j, x in enumerate(points) if (x / period).denominator == 1]
    return {
        "epsilon": str(period),
        "flux_constant": fine.c,
        "flux_constant_check": 0.5 + float(period) / 12,
        "inverse_mean": fine.inverse_mean,
        "first_moment": fine.first_moment,
        "u_at_1": u[-1],
        "allowance": {
            "flux_constant": abs(fine.c - coarse.c),
            "inverse_mean": abs(fine.inverse_mean - coarse.inverse_mean),
            "mean": abs(mean - mean_coarse),
            "solution": max(abs(p - q) for p, q in zip(u, u_coarse)),
        },
        "observation": {
            "x": [str(x) for x in points],
            "u_eps": u,
            "du_eps": du,
            "u_0": [e[0] for e in eff],
            "du_0": [e[1] for e in eff],
            "q_eps": [fine.c - x for x in xs],
            "q_0": [e[2] for e in eff],
        },
        "mean": {"u_eps": mean, "u_0": mean0, "relative_percent": 100 * abs(mean - mean0) / abs(mean)},
        "model_error": {
            "mean": abs(mean - mean0),
            "pointwise": max(abs(p - e[0]) for p, e in zip(u, eff)),
            "gradient": max(abs(d - e[1]) for d, e in zip(du, eff)),
            "flux": abs(fine.c - 0.5),
        },
        "period_boundary_difference": max(abs(u[j] - eff[j][0]) for j in boundaries),
    }


def generate(cases: dict[str, Any]) -> dict[str, Any]:
    """The full reference: every period and the observed orders."""
    periods = [period_case(Fraction(p), cases) for p in cases["periods"]]
    orders = {}
    for kind in SPEC_ORDERS:
        errs = [c["model_error"][kind] for c in periods]
        ratio = [float(Fraction(cases["periods"][i]) / Fraction(cases["periods"][i + 1]))
                 for i in range(len(errs) - 1)]
        orders[kind] = [math.log(errs[i] / errs[i + 1]) / math.log(ratio[i])
                        for i in range(len(errs) - 1)]
    return {"periods": periods, "observed_orders": orders}


def sha256(path: Path) -> str:
    """Returns the SHA-256 of a file's raw bytes."""
    return hashlib.sha256(path.read_bytes()).hexdigest()


def strict_equal(a: Any, b: Any) -> bool:
    """JSON equality that also requires equal types (a bool is not a number)."""
    if type(a) is not type(b):
        return False
    if isinstance(a, dict):
        return a.keys() == b.keys() and all(strict_equal(a[k], b[k]) for k in a)
    if isinstance(a, list):
        return len(a) == len(b) and all(strict_equal(x, y) for x, y in zip(a, b))
    return a == b


def close(stored: Any, fresh: Any, path: str, bad: list[str]) -> None:
    """Compares a stored and a recomputed JSON value: same structure and
    types, strings equal, numbers within RECOMPUTE_RTOL (or ATOL)."""
    if type(stored) is not type(fresh):
        bad.append(f"{path}: type {type(stored).__name__} != {type(fresh).__name__}")
    elif isinstance(stored, dict):
        if stored.keys() != fresh.keys():
            bad.append(f"{path}: keys differ")
        for k in stored.keys() & fresh.keys():
            close(stored[k], fresh[k], f"{path}/{k}", bad)
    elif isinstance(stored, list):
        if len(stored) != len(fresh):
            bad.append(f"{path}: length {len(stored)} != {len(fresh)}")
        for i, (x, y) in enumerate(zip(stored, fresh)):
            close(x, y, f"{path}/{i}", bad)
    elif isinstance(stored, float):
        if not (math.isfinite(stored)
                and abs(stored - fresh) <= max(RECOMPUTE_ATOL, RECOMPUTE_RTOL * abs(fresh))):
            bad.append(f"{path}: {stored!r} != {fresh!r}")
    elif stored != fresh:
        bad.append(f"{path}: {stored!r} != {fresh!r}")


def interface_facts(cases: dict[str, Any], stored: dict[str, Any]) -> dict[str, Any]:
    """The facts research/interfaces/ref-B.json states, except its directory digest."""
    return {
        "context": "CTX-REF-B",
        "path": "benchmarks/references/B",
        "digest_rule": "tools/imce-os directory hash of benchmarks/references/B "
                       "(OVL-REFB-SPACE, OVL-REFB-ESTIMATE check it with digest_of)",
        "files": {p.name: sha256(p) for p in sorted(HERE.iterdir()) if p.name != "__pycache__"},
        "check_command": "python3 -I -B benchmarks/references/B/reference_b.py "
                         "--interface research/interfaces/ref-B.json",
        "mutation_test_command": "python3 -I -B benchmarks/references/B/mutation_test.py",
        "independent_of": "IMCE C++ code; Python standard library only",
        "problem": cases["problem"],
        "coefficient": SPEC_COEFFICIENT,
        "periods": list(SPEC_PERIODS),
        "flux_constant": {c["epsilon"]: c["flux_constant"] for c in stored["periods"]},
        "observation": {"phases_per_period": SPEC_PHASES,
                        "rule": cases["observation"]["rule"],
                        "counts": {c["epsilon"]: len(c["observation"]["x"])
                                   for c in stored["periods"]}},
        "quadrature": cases["quadrature"],
        "model_error_orders": dict(SPEC_ORDERS),
        "reference_error_allowance": max(v for c in stored["periods"]
                                         for v in c["allowance"].values()),
    }


def check(cases: dict[str, Any], interface: Path | None = None) -> list[dict[str, Any]]:
    """Runs every check; returns one result per check."""
    results: list[dict[str, Any]] = []

    def record(cid: str, acceptance: str, ok: bool, detail: Any) -> None:
        results.append({"id": cid, "acceptance": acceptance, "pass": bool(ok), "detail": detail})

    # Frozen bytes.
    sums = {}
    for line in SUMS.read_text(encoding="utf-8").splitlines():
        digest, name = line.split("  ", 1)
        sums[name] = digest
    record("frozen-sums", "A1", list(sums) == list(PINNED)
           and all(sums[n] == sha256(HERE / n) for n in PINNED),
           {n: sums.get(n) == sha256(HERE / n) for n in PINNED})

    # cases.json transcribes the specification unchanged (types included).
    spec_cases = {"periods": list(SPEC_PERIODS),
                  "coefficient": SPEC_COEFFICIENT,
                  "observation": {"phases_per_period": SPEC_PHASES,
                                  "rule": "x = j epsilon / phases_per_period, j = 0 .. phases_per_period / epsilon"},
                  "quadrature": {"nodes": SPEC_NODES, "subintervals_per_period": SPEC_SUBINTERVALS,
                                 "coarse_subintervals_per_period": SPEC_COARSE_SUBINTERVALS}}
    diffs = [k for k in spec_cases if not strict_equal(cases.get(k), spec_cases[k])]
    record("cases-spec", "A1", not diffs, diffs or "cases.json equals the specification")

    stored = json.loads(EXPECTED.read_text(encoding="utf-8"))
    fresh = generate(cases)
    bad: list[str] = []
    close(stored, fresh, "expected", bad)
    record("recompute", "A1", not bad, bad[:20] or "expected.json equals a fresh computation")

    by_eps = {c["epsilon"]: c for c in stored["periods"]}
    record("periods", "A1", list(by_eps) == list(SPEC_PERIODS), list(by_eps))

    for p in SPEC_PERIODS:
        c = by_eps.get(p)
        if c is None:
            continue
        eps = Fraction(p)
        exact_c = 0.5 + float(eps) / 12
        record(f"A1-flux-constant-{p}", "A1",
               c["flux_constant_check"] == exact_c
               and abs(c["flux_constant"] - exact_c) <= SPEC_FLUX_TOL,
               {"C": c["flux_constant"], "1/2+eps/12": exact_c,
                "difference": c["flux_constant"] - exact_c})
        record(f"A1-inverse-mean-{p}", "A1",
               abs(c["inverse_mean"] - 1 / math.sqrt(3.0)) <= INVERSE_MEAN_TOL,
               c["inverse_mean"] - 1 / math.sqrt(3.0))
        obs = c["observation"]
        xs = [Fraction(x) for x in obs["x"]]
        record(f"A1-boundaries-{p}", "A1",
               xs[0] == 0 and xs[-1] == 1 and obs["u_eps"][0] == 0.0
               and abs(obs["u_eps"][-1]) <= BOUNDARY_TOL and c["u_at_1"] == obs["u_eps"][-1],
               {"u(0)": obs["u_eps"][0], "u(1)": obs["u_eps"][-1]})
        # q = a u' = C - x recovered from the quadrature-built u_eps, and q' = -1.
        prob = Problem(eps, cases["quadrature"]["subintervals_per_period"],
                       cases["quadrature"]["nodes"])
        rec = [prob.recovered_flux(float(x)) for x in xs[1:-1]]
        flux_err = max(abs(q - (c["flux_constant"] - float(x))) for q, x in zip(rec, xs[1:-1]))
        slopes = [(rec[i + 1] - rec[i]) / float(xs[i + 2] - xs[i + 1]) for i in range(len(rec) - 1)]
        slope_err = max(abs(s + 1.0) for s in slopes)
        record(f"A1-flux-{p}", "A1",
               flux_err <= FLUX_RECOVERY_TOL and slope_err <= FLUX_SLOPE_TOL
               and all(q == c["flux_constant"] - float(x) for q, x in zip(obs["q_eps"], xs)),
               {"max |q - (C - x)|": flux_err, "max |q' + 1|": slope_err})
        # The allowance from the stored values and a fresh computation with
        # half the sub-intervals per period.
        coarse = Problem(eps, cases["quadrature"]["coarse_subintervals_per_period"],
                         cases["quadrature"]["nodes"])
        allowance = {
            "flux_constant": abs(c["flux_constant"] - coarse.c),
            "inverse_mean": abs(c["inverse_mean"] - coarse.inverse_mean),
            "mean": abs(c["mean"]["u_eps"] - coarse.mean()),
            "solution": max(abs(s - q) for s, q in zip(obs["u_eps"], coarse.solution(xs))),
        }
        record(f"A1-allowance-{p}", "A1",
               all(v <= ALLOWANCE_TOL for v in allowance.values())
               and c["allowance"] == allowance, allowance)
        # Observation points: every phase of every period.
        phases = {}
        for x in xs[:-1]:
            k = math.floor(x / eps)
            phases.setdefault(k, set()).add((x / eps) - k)
        want = {Fraction(j, SPEC_PHASES) for j in range(SPEC_PHASES)}
        record(f"A2-phases-{p}", "A2",
               len(phases) == int(1 / eps) and all(s == want for s in phases.values())
               and len(want) >= SPEC_MIN_PHASES and xs == sorted(set(xs)),
               {"periods": len(phases), "phases per period": sorted({len(s) for s in phases.values()})})
        # Stored arrays against the formulas of benchmarks.md, written out
        # here apart from effective(), at the stored points; the same
        # floating-point expressions, so equality is exact.
        s3 = math.sqrt(3.0)
        record(f"A2-effective-{p}", "A2",
               all(u0 == float(x) * (1.0 - float(x)) / (2 * s3)
                   and d0 == (1.0 - 2 * float(x)) / (2 * s3)
                   and q0 == 0.5 - float(x)
                   for u0, d0, q0, x in zip(obs["u_0"], obs["du_0"], obs["q_0"], xs))
               and obs["du_eps"] == [prob.flux_integrand(float(x)) for x in xs],
               "u_0, u_0', q_0 and u_eps' equal the formulas at the stored points")
        at_boundaries = [abs(obs["u_eps"][j] - obs["u_0"][j])
                         for j, x in enumerate(xs) if (x / eps).denominator == 1]
        record(f"A2-period-boundaries-{p}", "A2",
               len(at_boundaries) == int(1 / eps) + 1
               and max(at_boundaries) <= PERIOD_BOUNDARY_TOL
               and c["period_boundary_difference"] == max(at_boundaries),
               max(at_boundaries))
        me = c["model_error"]
        record(f"A2-model-errors-{p}", "A2",
               me["pointwise"] == max(abs(a - b) for a, b in zip(obs["u_eps"], obs["u_0"]))
               and me["gradient"] == max(abs(a - b) for a, b in zip(obs["du_eps"], obs["du_0"]))
               and me["mean"] == abs(c["mean"]["u_eps"] - c["mean"]["u_0"])
               and me["flux"] == abs(c["flux_constant"] - 0.5)
               and me["gradient"] >= GRADIENT_FLOOR,
               me)

    first = by_eps.get(SPEC_PERIODS[0])
    if first is not None:
        rel = first["mean"]["relative_percent"]
        record("A2-mean-relative", "A2",
               round(rel, SPEC_MEAN_DECIMALS) == SPEC_MEAN_RELATIVE_PERCENT
               and rel == 100 * abs(first["mean"]["u_eps"] - first["mean"]["u_0"])
               / abs(first["mean"]["u_eps"])
               and all(c["mean"]["u_0"] == 1.0 / (12.0 * math.sqrt(3.0))
                       for c in stored["periods"]),
               {"relative_percent": rel})
    orders = stored.get("observed_orders", {})
    for kind, (lo, hi) in ORDER_BOUNDS.items():
        got = orders.get(kind, [])
        record(f"A2-order-{kind}", "A2",
               len(got) == len(SPEC_PERIODS) - 1 and all(lo <= g <= hi for g in got),
               {"order": SPEC_ORDERS[kind], "observed": got, "bounds": [lo, hi]})

    if interface is not None:
        record(*interface_check(interface, cases, stored))
    return results


def interface_check(path: Path, cases: dict[str, Any], stored: dict[str, Any]) -> tuple:
    """Checks that the interface file states exactly this directory's facts.

    The directory digest is the repository tool's hash and is checked by the
    overlaps (digest_of); every other field must equal interface_facts().
    """
    try:
        iface = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as error:
        return "interface", "A1", False, f"unreadable: {error}"
    want = interface_facts(cases, stored)
    rest = {k: v for k, v in iface.items() if k != "sha256"}
    bad = [k for k in sorted(set(rest) | set(want))
           if k not in rest or k not in want or not strict_equal(rest[k], want[k])]
    digest = iface.get("sha256")
    if not (isinstance(digest, str) and len(digest) == 64
            and all(ch in "0123456789abcdef" for ch in digest)):
        bad.append("sha256 is not a SHA-256 digest")
    return "interface", "A1", not bad, bad or "equal to the facts of the frozen files"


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
                        help="also check this interface file (research/interfaces/ref-B.json)")
    parser.add_argument("--print-interface", action="store_true",
                        help="print the interface facts (without the directory digest)")
    args = parser.parse_args(argv)
    cases = json.loads(CASES.read_text(encoding="utf-8"))
    if args.write:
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
        results = [{"id": "check-raised", "acceptance": "A1", "pass": False, "detail": repr(error)}]
    failed = [r["id"] for r in results if not r["pass"]]
    report = {"script": "benchmarks/references/B/reference_b.py", "python": sys.version.split()[0],
              "checks": results, "failed": failed, "verdict": "fail" if failed else "pass"}
    print(json.dumps(printable(report), indent=1, allow_nan=False))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
