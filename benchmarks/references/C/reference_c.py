# SPDX-License-Identifier: Apache-2.0
"""Independent reference for benchmark C (a coupled evolution problem at M3).

This script uses only the Python standard library and no IMCE code. From
``docs/mathematics/benchmarks.md`` (section C) it verifies and tabulates the
manufactured solution of

    u_t - (a_eps u_x)_x = -u/delta + f   on [0, 1] (space) x [0, 1] (time),

with ``a_eps(x) = 2 + sin(2 pi x / eps)`` (the coefficient of benchmark B),
``g(x) = sin(pi x) + eps sin(2 pi x / eps)`` (``1/eps`` an integer),
``b(t) = 1 + exp(-t/delta)``, ``u(0, x) = 2 g(x)``, zero endpoint values and
``f = b' g - b (a_eps' g' + a_eps g'') + b g / delta``, whose solution is
``u = b g``:

* **Symbolic substitution.** A small exact algebra (polynomials with
  rational coefficients in pi, eps^(+-1), delta^(+-1) and the atoms
  sin(pi x), cos(pi x), sin(2 pi x/eps), cos(2 pi x/eps), exp(-t/delta),
  with the chain rule for d/dx and d/dt) substitutes ``u = b g`` into the
  operator and shows, for every eps and delta, that the residual
  ``u_t - (a u_x)_x + u/delta - f`` is the zero polynomial, that the source
  of benchmarks.md equals the expanded form
  ``f = g/delta - (1 + exp(-t/delta)) (a' g' + a g'')`` written out by hand,
  that ``u(0, x) = 2 g`` and that ``u`` vanishes at ``x = 0`` and, for
  ``1/eps`` an integer, at ``x = 1``.
* **Values on the frozen points.** For every pair (eps, delta) of
  {1/4, 1/16} x {1/10, 1/100}, the solution ``u``, its gradient ``u_x``
  and the source ``f`` in double precision at ``x = j/128`` (j = 0..128) and
  at the initial-layer times ``t = s delta`` (s = 0, 1/8, 1/4, 1/2, 1, 2, 4)
  and the times 1/4, 1/2, 1. Each value is compared with an evaluation of
  the expanded form at 60 significant digits (``decimal``, with its own pi,
  sin, cos and exp), and the source is confirmed numerically by central
  differences of ``u`` at 60 digits. The largest difference between the
  stored doubles and the 60-digit values is the reference error allowance.

The frozen inputs are in ``cases.json``; the generated reference is
``expected.json``; ``mutation_test.py`` shows that each listed defect makes
the check fail; ``SHA256SUMS`` pins the bytes of these four files.

Usage::

    python3 -I -B reference_c.py            # check; JSON report on stdout
    python3 -I -B reference_c.py --write    # regenerate expected.json and SHA256SUMS only
    python3 -I -B reference_c.py --interface research/interfaces/ref-C.json

The check exits 0 only when every check passes. ``--write`` (which does not
check, and refuses a non-finite number) is used when freezing; after that the
files change only by reopening CTX-REF-C.
"""

from __future__ import annotations

import argparse
import decimal
import hashlib
import json
import math
import sys
from decimal import Decimal
from fractions import Fraction
from pathlib import Path
from typing import Any

HERE = Path(__file__).resolve().parent
CASES = HERE / "cases.json"
EXPECTED = HERE / "expected.json"
SUMS = HERE / "SHA256SUMS"
PINNED = ("cases.json", "expected.json", "mutation_test.py", "reference_c.py")

# The specification the frozen files must satisfy, transcribed from
# benchmarks.md section C and fixed here independently of cases.json and of
# generate(), so that a regenerated, smaller or relaxed reference fails.
SPEC_EPSILONS = ("1/4", "1/16")        # "the Cartesian product of {1/4, 1/16}
SPEC_DELTAS = ("1/10", "1/100")        #  and {0.1, 0.01}"
SPEC_COEFFICIENT = "a(x) = 2 + sin(2 pi x / epsilon)"  # "the coefficient from B"
SPEC_SPACE_INTERVALS = 128             # x = j/128: 8 phases per period at eps = 1/16
SPEC_LAYER = ("0", "1/8", "1/4", "1/2", "1", "2", "4")  # t = s delta (initial layer)
SPEC_FIXED_TIMES = ("1/4", "1/2", "1")
SPEC_QUANTITIES = ("u", "du_dx", "f")  # "both solution and gradient observations"
SPEC_DIGITS = 60

# Tolerances of the checks, each with its origin.
# Stored doubles against the 60-digit values, absolute. The arguments
# 2 pi x/eps reach 32 pi, so the rounding of the argument (about 1e-14)
# dominates: u is that times eps (observed 1.6e-15), u_x that times 2 pi
# and b <= 2 (observed 1.1e-13), f that times 4 pi^2/eps (630 at
# eps = 1/16), a <= 3 and b <= 2 (observed 2.7e-11). Each bound leaves a
# factor of about 10.
VALUE_TOL = {"u": 2e-14, "du_dx": 1e-12, "f": 3e-10}
# The source from central differences of u at 60 digits (step 1e-20):
# truncation h^2 times fourth derivatives of size (32 pi)^4 (1e-32) and
# cancellation 1e-60/h^2 (1e-20). Observed 2.4e-18.
DIFFERENCE_TOL = 1e-15
DIFFERENCE_STEP = Decimal("1e-20")
# The exact solution at the boundary and at t = 0, at 60 digits.
EXACT_TOL = Decimal("1e-50")
# Agreement between a recomputation and expected.json, relative 1e-13 or
# absolute 1e-15 (values near zero, such as sin(pi) = 1.2e-16): the values
# are deterministic IEEE computations; the slack absorbs last-digit
# differences of the platform's sin, cos and exp.
RECOMPUTE_RTOL = 1e-13
RECOMPUTE_ATOL = 1e-15


# ------------------------------------------------------------ symbolic part
# Symbols: pi, eps, delta (exponents of any sign) and the atoms
# s1 = sin(pi x), c1 = cos(pi x), s2 = sin(2 pi x/eps), c2 = cos(2 pi x/eps),
# e = exp(-t/delta) (exponents >= 0). A polynomial is a dict from exponent
# tuples to nonzero Fractions; the zero polynomial is the empty dict, so an
# expression that reduces to it vanishes identically.
SYMBOLS = ("pi", "eps", "delta", "s1", "c1", "s2", "c2", "e")


class Poly:
    """A polynomial in SYMBOLS with rational coefficients."""

    def __init__(self, terms: dict[tuple[int, ...], Fraction] | None = None) -> None:
        self.terms = {k: v for k, v in (terms or {}).items() if v != 0}

    @staticmethod
    def const(value: int | Fraction) -> "Poly":
        return Poly({(0,) * len(SYMBOLS): Fraction(value)})

    @staticmethod
    def sym(name: str, power: int = 1) -> "Poly":
        key = [0] * len(SYMBOLS)
        key[SYMBOLS.index(name)] = power
        return Poly({tuple(key): Fraction(1)})

    def __add__(self, other: Any) -> "Poly":
        other = lift(other)
        terms = dict(self.terms)
        for k, v in other.terms.items():
            terms[k] = terms.get(k, Fraction(0)) + v
        return Poly(terms)

    __radd__ = __add__

    def __neg__(self) -> "Poly":
        return Poly({k: -v for k, v in self.terms.items()})

    def __sub__(self, other: Any) -> "Poly":
        return self + (-lift(other))

    def __rsub__(self, other: Any) -> "Poly":
        return lift(other) - self

    def __mul__(self, other: Any) -> "Poly":
        other = lift(other)
        terms: dict[tuple[int, ...], Fraction] = {}
        for k1, v1 in self.terms.items():
            for k2, v2 in other.terms.items():
                k = tuple(a + b for a, b in zip(k1, k2))
                terms[k] = terms.get(k, Fraction(0)) + v1 * v2
        return Poly(terms)

    __rmul__ = __mul__

    def is_zero(self) -> bool:
        return not self.terms


def lift(value: Any) -> Poly:
    """A number as a constant polynomial."""
    return value if isinstance(value, Poly) else Poly.const(value)


PI, EPS, DELTA = Poly.sym("pi"), Poly.sym("eps"), Poly.sym("delta")
INV_EPS, INV_DELTA = Poly.sym("eps", -1), Poly.sym("delta", -1)
S1, C1, S2, C2, E = (Poly.sym(n) for n in ("s1", "c1", "s2", "c2", "e"))

# Derivatives of the atoms (chain rule): d/dx sin(k x) = k cos(k x), ...
DX = {"s1": PI * C1, "c1": -PI * S1,
      "s2": 2 * PI * INV_EPS * C2, "c2": -2 * PI * INV_EPS * S2}
DT = {"e": -INV_DELTA * E}


def derivative(p: Poly, rules: dict[str, Poly]) -> Poly:
    """The derivative of p by the product and chain rules."""
    out = Poly()
    for key, coefficient in p.terms.items():
        for name, rule in rules.items():
            i = SYMBOLS.index(name)
            if key[i] > 0:
                rest = list(key)
                rest[i] -= 1
                out = out + Poly({tuple(rest): coefficient * key[i]}) * rule
    return out


def substitute(p: Poly, values: dict[str, int]) -> Poly:
    """p with atoms replaced by integers (sin and cos at multiples of pi/2)."""
    out = Poly()
    for key, coefficient in p.terms.items():
        rest, factor = list(key), Fraction(coefficient)
        for name, value in values.items():
            i = SYMBOLS.index(name)
            factor *= Fraction(value) ** rest[i]
            rest[i] = 0
        out = out + Poly({tuple(rest): factor})
    return out


def dx(p: Poly) -> Poly:
    return derivative(p, DX)


def dt(p: Poly) -> Poly:
    return derivative(p, DT)


def symbolic_checks() -> dict[str, bool]:
    """The identities of the manufactured solution, as exact polynomials."""
    a = 2 + S2
    g = S1 + EPS * S2
    b = 1 + E
    u = b * g
    # The source as benchmarks.md writes it.
    f_doc = dt(b) * g - b * (dx(a) * dx(g) + a * dx(dx(g))) + b * g * INV_DELTA
    # The expanded source, derivatives written out by hand:
    # a' = (2 pi/eps) cos(2 pi x/eps), g' = pi cos(pi x) + 2 pi cos(2 pi x/eps),
    # g'' = -pi^2 sin(pi x) - (4 pi^2/eps) sin(2 pi x/eps).
    da = 2 * PI * INV_EPS * C2
    dg = PI * C1 + 2 * PI * C2
    d2g = -PI * PI * S1 - 4 * PI * PI * INV_EPS * S2
    f_hand = g * INV_DELTA - (1 + E) * (da * dg + a * d2g)
    # The operator applied to u = b g as one function.
    residual = dt(u) - dx(a * dx(u)) + u * INV_DELTA - f_doc
    # Endpoints: x = 0 (s = 0, c = 1); x = 1 with 1/eps an integer
    # (sin(pi) = 0, cos(pi) = -1, sin(2 pi/eps) = 0, cos(2 pi/eps) = 1).
    at0 = substitute(u, {"s1": 0, "c1": 1, "s2": 0, "c2": 1})
    at1 = substitute(u, {"s1": 0, "c1": -1, "s2": 0, "c2": 1})
    return {
        "residual of u = b g is zero": residual.is_zero(),
        "source of benchmarks.md equals the expanded source": (f_doc - f_hand).is_zero(),
        "u(0, x) = 2 g(x)": (substitute(u, {"e": 1}) - 2 * g).is_zero(),
        "u(t, 0) = 0": at0.is_zero(),
        "u(t, 1) = 0 for 1/eps an integer": at1.is_zero(),
    }


# ------------------------------------------------------------ double values
def double_fields(eps: float, delta: float, x: float, t: float) -> tuple[float, float, float]:
    """u, u_x and f in double precision, f as benchmarks.md writes it."""
    pi = math.pi
    k = 2.0 * pi / eps
    s1, c1 = math.sin(pi * x), math.cos(pi * x)
    s2, c2 = math.sin(k * x), math.cos(k * x)
    e = math.exp(-t / delta)
    b, db = 1.0 + e, -e / delta
    g = s1 + eps * s2
    dg = pi * c1 + 2.0 * pi * c2
    d2g = -pi * pi * s1 - 4.0 * pi * pi / eps * s2
    a, da = 2.0 + s2, k * c2
    return b * g, b * dg, db * g - b * (da * dg + a * d2g) + b * g / delta


# ---------------------------------------------------------- 60-digit values
def dec(value: Fraction) -> Decimal:
    return Decimal(value.numerator) / Decimal(value.denominator)


def dec_atan_inverse(n: int) -> Decimal:
    """atan(1/n) by its Taylor series."""
    x, total, k = Decimal(1) / n, Decimal(0), 0
    power = x
    while True:
        term = power / (2 * k + 1)
        if term == 0:
            return total
        total += -term if k % 2 else term
        power *= x * x
        k += 1


def dec_pi() -> Decimal:
    """pi by Machin's formula 16 atan(1/5) - 4 atan(1/239)."""
    return 16 * dec_atan_inverse(5) - 4 * dec_atan_inverse(239)


def dec_sin_cos(x: Decimal, pi: Decimal) -> tuple[Decimal, Decimal]:
    """sin and cos by their Taylor series after reduction to [-pi, pi]."""
    turns = (x / (2 * pi)).to_integral_value(rounding=decimal.ROUND_HALF_EVEN)
    r = x - 2 * pi * turns
    sin, cos = Decimal(0), Decimal(0)
    term, n = Decimal(1), 0          # term = r^n / n!
    while True:
        if n % 4 == 0:
            cos += term
        elif n % 4 == 1:
            sin += term
        elif n % 4 == 2:
            cos -= term
        else:
            sin -= term
        n += 1
        term = term * r / n
        if abs(term) < Decimal(10) ** (-(SPEC_DIGITS + 10)) and n > 2:
            return sin, cos


def dec_exp_negative(y: Decimal) -> Decimal:
    """exp(-y) for y >= 0: 1 / exp(y), exp(y) by halving and squaring."""
    halvings = 0
    while y > Decimal("0.5"):
        y /= 2
        halvings += 1
    total, term, n = Decimal(1), Decimal(1), 0
    while True:
        n += 1
        term = term * y / n
        if term < Decimal(10) ** (-(SPEC_DIGITS + 10)):
            break
        total += term
    for _ in range(halvings):
        total *= total
    return 1 / total


class Exact:
    """The expanded form of benchmark C at 60 digits for one (eps, delta)."""

    def __init__(self, eps: Fraction, delta: Fraction) -> None:
        self.eps, self.delta = dec(eps), dec(delta)
        self.pi = dec_pi()

    def parts(self, x: Decimal, t: Decimal) -> dict[str, Decimal]:
        pi, eps = self.pi, self.eps
        s1, c1 = dec_sin_cos(pi * x, pi)
        s2, c2 = dec_sin_cos(2 * pi * x / eps, pi)
        e = dec_exp_negative(t / self.delta) if t >= 0 else 1 / dec_exp_negative(-t / self.delta)
        return {"s1": s1, "c1": c1, "s2": s2, "c2": c2, "e": e}

    def u(self, x: Decimal, t: Decimal) -> Decimal:
        p = self.parts(x, t)
        return (1 + p["e"]) * (p["s1"] + self.eps * p["s2"])

    def fields(self, x: Decimal, t: Decimal) -> tuple[Decimal, Decimal, Decimal]:
        """u, u_x and the expanded source g/delta - (1 + e)(a' g' + a g'')."""
        p, pi, eps = self.parts(x, t), self.pi, self.eps
        g = p["s1"] + eps * p["s2"]
        dg = pi * p["c1"] + 2 * pi * p["c2"]
        d2g = -pi * pi * p["s1"] - 4 * pi * pi / eps * p["s2"]
        a, da = 2 + p["s2"], 2 * pi / eps * p["c2"]
        b = 1 + p["e"]
        return b * g, b * dg, g / self.delta - b * (da * dg + a * d2g)

    def a(self, x: Decimal) -> Decimal:
        return 2 + dec_sin_cos(2 * self.pi * x / self.eps, self.pi)[0]

    def differenced_source(self, x: Decimal, t: Decimal) -> Decimal:
        """u_t - (a u_x)_x + u/delta by central differences of u."""
        h = DIFFERENCE_STEP
        u0 = self.u(x, t)
        u_t = (self.u(x, t + h) - self.u(x, t - h)) / (2 * h)
        flux_right = self.a(x + h / 2) * (self.u(x + h, t) - u0)
        flux_left = self.a(x - h / 2) * (u0 - self.u(x - h, t))
        return u_t - (flux_right - flux_left) / (h * h) + u0 / self.delta


# ---------------------------------------------------------------- reference
def space_points(cases: dict[str, Any]) -> list[Fraction]:
    n = cases["observation"]["space_intervals"]
    return [Fraction(j, n) for j in range(n + 1)]


def times(cases: dict[str, Any], delta: Fraction) -> list[Fraction]:
    """The initial-layer times s delta and the fixed times, in order."""
    obs = cases["observation"]
    layer = [Fraction(s) * delta for s in obs["initial_layer"]]
    return sorted(set(layer) | {Fraction(t) for t in obs["fixed_times"]})


def pairs(cases: dict[str, Any]) -> list[tuple[Fraction, Fraction]]:
    return [(Fraction(e), Fraction(d)) for e in cases["epsilons"] for d in cases["deltas"]]


def case_values(cases: dict[str, Any], eps: Fraction, delta: Fraction) -> dict[str, Any]:
    """The stored doubles of one (eps, delta)."""
    xs, ts = space_points(cases), times(cases, delta)
    table: dict[str, list[list[float]]] = {q: [] for q in SPEC_QUANTITIES}
    for t in ts:
        rows = [double_fields(float(eps), float(delta), float(x), float(t)) for x in xs]
        for i, q in enumerate(SPEC_QUANTITIES):
            table[q].append([r[i] for r in rows])
    return {"epsilon": str(eps), "delta": str(delta), "t": [str(t) for t in ts], **table}


def generate(cases: dict[str, Any]) -> dict[str, Any]:
    """The full reference: every pair, its doubles and the allowance."""
    with decimal.localcontext() as ctx:
        ctx.prec = cases["digits"]
        out = [case_values(cases, e, d) for e, d in pairs(cases)]
        allowance = {q: 0.0 for q in SPEC_QUANTITIES}
        for c in out:
            for q, err in value_errors(cases, c).items():
                allowance[q] = max(allowance[q], err)
    return {"x": [str(x) for x in space_points(cases)], "cases": out,
            "reference_error_allowance": allowance}


def value_errors(cases: dict[str, Any], c: dict[str, Any]) -> dict[str, float]:
    """The largest |stored double - 60-digit value| of each quantity."""
    exact = Exact(Fraction(c["epsilon"]), Fraction(c["delta"]))
    errors = {q: 0.0 for q in SPEC_QUANTITIES}
    for i, t in enumerate(c["t"]):
        for j, x in enumerate(space_points(cases)):
            values = exact.fields(dec(x), dec(Fraction(t)))
            for q, v in zip(SPEC_QUANTITIES, values):
                err = float(abs(Decimal(c[q][i][j]) - v))
                errors[q] = max(errors[q], err)
    return errors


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
    """The facts research/interfaces/ref-C.json states."""
    return {
        "context": "CTX-REF-C",
        "path": "benchmarks/references/C",
        "files": {p.name: sha256(p) for p in sorted(HERE.iterdir()) if p.name != "__pycache__"},
        "check_command": "python3 -I -B benchmarks/references/C/reference_c.py "
                         "--interface research/interfaces/ref-C.json",
        "mutation_test_command": "python3 -I -B benchmarks/references/C/mutation_test.py",
        "independent_of": "IMCE C++ code; Python standard library only",
        "problem": cases["problem"],
        "coefficient": SPEC_COEFFICIENT,
        "epsilons": list(SPEC_EPSILONS),
        "deltas": list(SPEC_DELTAS),
        "observation": cases["observation"],
        "quantities": list(SPEC_QUANTITIES),
        "symbolic_identities": sorted(symbolic_checks()),
        "reference_error_allowance": stored["reference_error_allowance"],
    }


def check(cases: dict[str, Any], interface: Path | None = None) -> list[dict[str, Any]]:
    """Runs every check; returns one result per check."""
    results: list[dict[str, Any]] = []

    def record(cid: str, ok: bool, detail: Any) -> None:
        results.append({"id": cid, "acceptance": "A1", "pass": bool(ok), "detail": detail})

    # Frozen bytes.
    sums = {}
    for line in SUMS.read_text(encoding="utf-8").splitlines():
        digest, name = line.split("  ", 1)
        sums[name] = digest
    record("frozen-sums", list(sums) == list(PINNED)
           and all(sums[n] == sha256(HERE / n) for n in PINNED),
           {n: sums.get(n) == sha256(HERE / n) for n in PINNED})

    # cases.json transcribes the specification unchanged (types included).
    spec_cases = {"epsilons": list(SPEC_EPSILONS), "deltas": list(SPEC_DELTAS),
                  "coefficient": SPEC_COEFFICIENT,
                  "observation": {"space_intervals": SPEC_SPACE_INTERVALS,
                                  "space_rule": "x = j / space_intervals, j = 0 .. space_intervals",
                                  "initial_layer": list(SPEC_LAYER),
                                  "initial_layer_rule": "t = s delta for s in initial_layer",
                                  "fixed_times": list(SPEC_FIXED_TIMES)},
                  "quantities": list(SPEC_QUANTITIES), "digits": SPEC_DIGITS}
    diffs = [k for k in spec_cases if not strict_equal(cases.get(k), spec_cases[k])]
    record("cases-spec", not diffs, diffs or "cases.json equals the specification")

    # Symbolic substitution.
    for name, ok in symbolic_checks().items():
        record(f"symbolic: {name}", ok, "zero polynomial" if ok else "nonzero")
    record("integer-periods", all((1 / Fraction(e)).denominator == 1 for e in cases["epsilons"]),
           [str(1 / Fraction(e)) for e in cases["epsilons"]])

    stored = json.loads(EXPECTED.read_text(encoding="utf-8"))
    fresh = generate(cases)
    bad: list[str] = []
    close(stored, fresh, "expected", bad)
    record("recompute", not bad, bad[:20] or "expected.json equals a fresh computation")

    want_pairs = [(e, d) for e in SPEC_EPSILONS for d in SPEC_DELTAS]
    got_pairs = [(c["epsilon"], c["delta"]) for c in stored["cases"]]
    record("pairs", got_pairs == want_pairs, got_pairs)
    xs = [Fraction(x) for x in stored["x"]]
    record("space-points", xs == [Fraction(j, SPEC_SPACE_INTERVALS)
                                  for j in range(SPEC_SPACE_INTERVALS + 1)], len(xs))

    allowance = {q: 0.0 for q in SPEC_QUANTITIES}
    with decimal.localcontext() as ctx:
        ctx.prec = SPEC_DIGITS
        for c in stored["cases"]:
            name = f"{c['epsilon']},{c['delta']}"
            eps, delta = Fraction(c["epsilon"]), Fraction(c["delta"])
            ts = [Fraction(t) for t in c["t"]]
            layer = [Fraction(s) * delta for s in SPEC_LAYER]
            fixed = [Fraction(t) for t in SPEC_FIXED_TIMES]
            record(f"times-{name}", ts == sorted(set(layer) | set(fixed)),
                   {"initial layer": [str(t) for t in layer], "count": len(ts)})
            shapes = all(len(c[q]) == len(ts) and all(len(row) == len(xs) for row in c[q])
                         for q in SPEC_QUANTITIES)
            record(f"shape-{name}", shapes, {q: len(c[q]) for q in SPEC_QUANTITIES})
            if not shapes:
                continue
            # Stored doubles against the 60-digit expanded form.
            errors = value_errors(cases, c)
            for q in SPEC_QUANTITIES:
                allowance[q] = max(allowance[q], errors[q])
            record(f"values-{name}", all(errors[q] <= VALUE_TOL[q] for q in SPEC_QUANTITIES),
                   {"max |stored - 60 digits|": errors, "bounds": VALUE_TOL})
            # The source from differences of u (60 digits), every point.
            exact = Exact(eps, delta)
            worst = Decimal(0)
            for t in ts:
                for x in xs:
                    diff = exact.differenced_source(dec(x), dec(t)) - exact.fields(dec(x), dec(t))[2]
                    worst = max(worst, abs(diff))
            record(f"differences-{name}", worst <= Decimal(DIFFERENCE_TOL),
                   {"max |differenced - expanded source|": float(worst),
                    "bound": DIFFERENCE_TOL})
            # The exact solution vanishes at both ends and is 2 g at t = 0.
            ends = max(abs(exact.u(dec(x), dec(t))) for t in ts for x in (xs[0], xs[-1]))
            initial = max(abs(exact.u(dec(x), Decimal(0))
                              - 2 * (exact.parts(dec(x), Decimal(0))["s1"]
                                     + exact.eps * exact.parts(dec(x), Decimal(0))["s2"]))
                          for x in xs)
            record(f"boundary-initial-{name}", ends <= EXACT_TOL and initial <= EXACT_TOL
                   and ts[0] == 0,
                   {"max |u| at x = 0, 1": float(ends), "max |u(0, x) - 2 g|": float(initial)})
    record("allowance", stored["reference_error_allowance"] == allowance,
           {"stored": stored["reference_error_allowance"], "recomputed": allowance})

    if interface is not None:
        record(*interface_check(interface, cases, stored))
    return results


def interface_check(path: Path, cases: dict[str, Any], stored: dict[str, Any]) -> tuple:
    """Checks that the interface file states exactly this directory's facts."""
    try:
        iface = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as error:
        return "interface", False, f"unreadable: {error}"
    want = interface_facts(cases, stored)
    bad = [k for k in sorted(set(iface) | set(want))
           if k not in iface or k not in want or not strict_equal(iface[k], want[k])]
    return "interface", not bad, bad or "equal to the facts of the frozen files"


def dump(value: Any, indent: int = 0) -> str:
    """JSON with one line per list of numbers (rows of the tables)."""
    pad = " " * indent
    if isinstance(value, dict):
        items = [f'{pad} {json.dumps(k)}: {dump(v, indent + 1).lstrip()}' for k, v in value.items()]
        return pad + "{\n" + ",\n".join(items) + "\n" + pad + "}"
    if isinstance(value, list) and value and all(isinstance(v, (list, dict)) for v in value):
        return pad + "[\n" + ",\n".join(dump(v, indent + 1) for v in value) + "\n" + pad + "]"
    return pad + json.dumps(value, allow_nan=False)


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
                        help="also check this interface file (research/interfaces/ref-C.json)")
    parser.add_argument("--print-interface", action="store_true",
                        help="print the interface facts")
    args = parser.parse_args(argv)
    cases = json.loads(CASES.read_text(encoding="utf-8"))
    if args.write:
        EXPECTED.write_text(dump(generate(cases)) + "\n", encoding="utf-8")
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
    report = {"script": "benchmarks/references/C/reference_c.py", "python": sys.version.split()[0],
              "checks": results, "failed": failed, "verdict": "fail" if failed else "pass"}
    print(json.dumps(printable(report), indent=1, allow_nan=False))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
