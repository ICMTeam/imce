# SPDX-License-Identifier: Apache-2.0
"""Independent references for benchmarks D1 and D2 (kinetic transport at M4).

This script uses only the Python standard library and no IMCE code. From
``docs/mathematics/benchmarks.md`` (sections D1 and D2) it verifies and
tabulates:

* **D1, periodic free transport.** The exact cosine moment
  ``J(1/8) = cos(pi/4)/4 = sqrt(2)/8`` of the translated intensities, by
  composite midpoint quadrature of ``rho(x, 1/8) cos(2 pi x)`` at 32, 64, 128
  and 256 cells (80 digits, own pi and cosine). The Fourier errors of the
  upwind and Lax-Wendroff schemes at CFL 1/2 after ``N/4`` steps,
  ``|Re(G^(N/4))/4 - sqrt(2)/8|``, at 80 digits (the documented 32-cell
  values 0.00669615442 and 0.000615510708 included) and cross-checked by
  stepping each scheme's stencil for both velocities on the grid at 50
  digits, independently of the amplification factor.
* **D2, scattering across regimes.** The three-regime binary64 evaluator of
  the moment amplitude ``A(t)`` of
  ``A'' + A'/eps^2 + (2 pi/eps)^2 A = 0, A(0) = 1, A'(0) = 0``, compared at
  ``t = 1/32`` with an 80-digit scaling-and-squaring matrix exponential of
  the 2 by 2 first-order system at every tabulated eps: 1, 0.1, 0.01, 0.004
  and 0.001, ``(1 +- 10^-k)/(4 pi)`` for k = 3..9 (both sides of critical
  damping), 241 values from 10^-3 to 1 and 101 values around ``s t = 1``.
  The matrix exponential is itself cross-checked against the closed form
  at 80 digits, which is checked to solve the equation and the initial data.

The frozen inputs are in ``cases.json``; the generated reference is
``expected.json``; ``mutation_test.py`` shows that each listed defect makes
the check fail; ``SHA256SUMS`` pins the bytes of these four files.

Usage::

    python3 -I -B reference_d.py            # check; JSON report on stdout
    python3 -I -B reference_d.py --write    # regenerate expected.json and SHA256SUMS only
    python3 -I -B reference_d.py --interface research/interfaces/ref-D.json

The check exits 0 only when every check passes. ``--write`` (which does not
check, and refuses a non-finite number) is used when freezing; after that the
files change only by reopening CTX-REF-D.
"""

from __future__ import annotations

import argparse
import cmath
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
PINNED = ("cases.json", "expected.json", "mutation_test.py", "reference_d.py")

# The specification of benchmarks.md, fixed here so that an edit of
# cases.json that changes the benchmark is a failing check, not a new truth.
SPEC = {'comment': 'Frozen inputs of benchmarks D1 and D2 (CTX-REF-D). Edited only by reopening '
            'CTX-REF-D; reference_d.py checks every invariant and SHA256SUMS pins the bytes.',
 'sources': ['docs/mathematics/benchmarks.md#d1-periodic-free-transport-at-m4',
             'docs/mathematics/benchmarks.md#d2-scattering-across-kinetic-regimes-at-m4'],
 'digits': 80,
 'd1': {'problem': 'f_t + v f_x = 0 on the periodic unit interval, v = -1 and +1 with weights '
                   '1/2, f_v(0, x) = 1 + cos(2 pi x)/2; J(t) = int_0^1 rho cos(2 pi x) dx = '
                   'cos(2 pi t)/4',
        't': '1/8',
        'exact_moment': 'sqrt(2)/8',
        'cfl': '1/2',
        'cells': [32, 64, 128, 256],
        'target': '0.001',
        'schemes': {'upwind': 'G = 1 - r (1 - exp(-i theta))',
                    'lax_wendroff': 'G = 1 - i r sin(theta) + r^2 (cos(theta) - 1)'},
        'fourier_cells': 32,
        'fourier_errors': {'upwind': '0.00669615442', 'lax_wendroff': '0.000615510708'}},
 'd2': {'problem': "A'' + A'/eps^2 + (2 pi/eps)^2 A = 0, A(0) = 1, A'(0) = 0; density cosine "
                   'moment A(t)/4',
        't': '1/32',
        'named_epsilons': ['1', '0.1', '0.01', '0.004', '0.001'],
        'critical_k': [3, 4, 5, 6, 7, 8, 9],
        'critical_rule': 'eps = (1 + side 10^-k) / (4 pi) in binary64, side = +1 and -1',
        'sweep': {'count': 241,
                  'rule': 'eps_j = 10^(-3 + 3 j / 240) in binary64, j = 0 .. 240'},
        'st_one': {'count': 101,
                   'rule': 'eps_j = eps_1 (1 + (j - 50) 10^-4) in binary64, j = 0 .. 100, '
                           'eps_1 the root of s t = 1 at 80 digits'},
        'tolerance': '2e-15',
        'documented': {'quarter_A': {'1': '0.2452459380',
                                     '0.1': '0.08342433618',
                                     '0.01': '0.07273613736',
                                     '0.004': '0.07279248799',
                                     '0.001': '0.07280256162'},
                       'st': {'1': '0.196',
                              '0.1': '1.189',
                              '0.01': '155.011',
                              '0.004': '975.328',
                              '0.001': '15623.8'},
                       'critical_quarter_A': ['0.07349036', '0.07353619'],
                       'critical_st': ['1.1e-4', '1.1e-1'],
                       'limit_quarter': '0.07280323330'}}}
# Agreement with the high-precision references: the matrix exponential
# against the 80-digit closed form, the stencil against the amplification
# factor (50 digits) and the quadrature against sqrt(2)/8.
HIGH_TOL = Decimal("1e-60")
STENCIL_TOL = Decimal("1e-40")
EXACT_TOL = Decimal("1e-70")
RECOMPUTE_RTOL = 1e-13
TAYLOR_CUT = 1e-3


# ---------------------------------------------------------------- decimals

def dpi() -> Decimal:
    """pi at the current precision (Machin: 16 atan(1/5) - 4 atan(1/239))."""
    with decimal.localcontext() as ctx:
        ctx.prec += 10

        def atan_inv(n: int) -> Decimal:
            x = Decimal(1) / n
            x2, term, total, k = x * x, x, x, 1
            eps = Decimal(10) ** -(ctx.prec + 2)
            while abs(term) > eps:
                term *= -x2
                total += term / (2 * k + 1)
                k += 1
            return total
        value = 16 * atan_inv(5) - 4 * atan_inv(239)
    return +value


def dsincos(x: Decimal) -> tuple[Decimal, Decimal]:
    """(sin x, cos x) by Taylor series after reduction modulo 2 pi."""
    with decimal.localcontext() as ctx:
        ctx.prec += 15
        two_pi = 2 * dpi()
        x = x - two_pi * (x / two_pi).to_integral_value(rounding=decimal.ROUND_HALF_EVEN)
        eps = Decimal(10) ** -(ctx.prec + 2)
        s, c, term, k = Decimal(0), Decimal(0), Decimal(1), 0
        while True:
            if k % 2 == 0:
                c += term if k % 4 == 0 else -term
            else:
                s += term if k % 4 == 1 else -term
            k += 1
            term = term * x / k
            if abs(term) < eps and k > 2:
                break
    return +s, +c


def dsqrt2() -> Decimal:
    return Decimal(2).sqrt()


# ---------------------------------------------------------------- D1

def d1_exact_quadrature(n: int, t: Fraction) -> Decimal:
    """Composite midpoint quadrature over n cells of rho(x, t) cos(2 pi x),
    rho = 1 + cos(2 pi x) cos(2 pi t)/2 the average of the translated
    intensities 1 + cos(2 pi (x -+ t))/2."""
    pi = dpi()
    total = Decimal(0)
    for j in range(n):
        x = (Decimal(2 * j + 1) / (2 * n))
        f_plus = 1 + dsincos(2 * pi * (x - Decimal(t.numerator) / t.denominator))[1] / 2
        f_minus = 1 + dsincos(2 * pi * (x + Decimal(t.numerator) / t.denominator))[1] / 2
        total += (f_plus + f_minus) / 2 * dsincos(2 * pi * x)[1]
    return total / n


def amplification(scheme: str, r: Decimal, theta: Decimal) -> tuple[Decimal, Decimal]:
    """(real, imaginary) part of the one-step factor for velocity +1."""
    s, c = dsincos(theta)
    if scheme == "upwind":       # 1 - r (1 - exp(-i theta))
        return 1 - r * (1 - c), -r * s
    if scheme == "lax_wendroff":  # 1 - i r sin(theta) + r^2 (cos(theta) - 1)
        return 1 + r * r * (c - 1), -r * s
    raise ValueError(scheme)


def fourier_moment(scheme: str, n: int, r: Fraction, steps: int) -> Decimal:
    """Re(G^steps)/4, the discrete cosine moment (80 digits)."""
    pi = dpi()
    gr, gi = amplification(scheme, Decimal(r.numerator) / r.denominator, 2 * pi / n)
    pr, pi_ = Decimal(1), Decimal(0)
    for _ in range(steps):
        pr, pi_ = pr * gr - pi_ * gi, pr * gi + pi_ * gr
    return pr / 4


def stencil_moment(scheme: str, n: int, r: Fraction, steps: int) -> Decimal:
    """Steps the scheme's stencil for v = +1 and v = -1 from the cell-centre
    samples 1 + cos(2 pi x_j)/2 and returns the midpoint quadrature of
    rho cos(2 pi x), rho the average of the two intensities (50 digits)."""
    with decimal.localcontext() as ctx:
        ctx.prec = 50
        pi = dpi()
        rr = Decimal(r.numerator) / r.denominator
        cosx = [dsincos(2 * pi * Decimal(2 * j + 1) / (2 * n))[1] for j in range(n)]
        fields = []
        for v in (1, -1):
            u = [1 + c / 2 for c in cosx]
            a = v * rr  # signed Courant number
            for _ in range(steps):
                if scheme == "upwind":
                    if v > 0:
                        u = [u[j] - a * (u[j] - u[j - 1]) for j in range(n)]
                    else:
                        u = [u[j] - a * (u[(j + 1) % n] - u[j]) for j in range(n)]
                else:
                    u = [u[j] - a / 2 * (u[(j + 1) % n] - u[j - 1])
                         + a * a / 2 * (u[(j + 1) % n] - 2 * u[j] + u[j - 1]) for j in range(n)]
            fields.append(u)
        rho = [(fields[0][j] + fields[1][j]) / 2 for j in range(n)]
        return +(sum(rho[j] * cosx[j] for j in range(n)) / n)


def d1_table(cases: dict[str, Any]) -> list[dict[str, Any]]:
    d1 = cases["d1"]
    t, r = Fraction(d1["t"]), Fraction(d1["cfl"])
    rows = []
    with decimal.localcontext() as ctx:
        ctx.prec = cases["digits"]
        exact = dsqrt2() / 8
        for n in d1["cells"]:
            steps = t * n / r  # dt = r dx = r / n
            if steps.denominator != 1:
                raise ValueError(f"t is not an integral number of steps at {n} cells")
            row = {"cells": n, "steps": int(steps)}
            for scheme in ("upwind", "lax_wendroff"):
                row[scheme] = abs(fourier_moment(scheme, n, r, int(steps)) - exact)
            rows.append(row)
    return rows


# ---------------------------------------------------------------- D2

def evaluator(eps: float, t: float, force: int | None = None) -> tuple[float, str, float]:
    """The three-regime binary64 evaluator of benchmarks.md (D2).

    Returns (A(t), regime, s t or sigma t). ``force`` selects regime 2 or 3
    for s^2 >= 0 regardless of s t (used to compare both rows near s t = 1).
    """
    mu = -1.0 / (2.0 * eps * eps)
    omega = 2.0 * math.pi / eps
    s2 = (1.0 - 4.0 * math.pi * eps) * (1.0 + 4.0 * math.pi * eps) / (4.0 * eps ** 4)
    if s2 < 0.0:
        sigma = math.sqrt(-s2)
        x = sigma * t
        sinc = 1.0 - x * x / 6.0 + x ** 4 / 120.0 if abs(x) < TAYLOR_CUT else math.sin(x) / x
        return math.exp(mu * t) * (math.cos(x) - mu * t * sinc), "oscillatory", x
    s = math.sqrt(s2)
    x = s * t
    if (force is None and x <= 1.0) or force == 2:
        sinhc = 1.0 + x * x / 6.0 + x ** 4 / 120.0 if abs(x) < TAYLOR_CUT else math.sinh(x) / x
        return math.exp(mu * t) * (math.cosh(x) - mu * t * sinhc), "overdamped", x
    lam2 = mu - s
    lam1 = omega * omega / lam2
    return (-lam2 * math.exp(lam1 * t) + lam1 * math.exp(lam2 * t)) / (2.0 * s), "overdamped, scaled", x


def dparams(eps: Decimal) -> tuple[Decimal, Decimal, Decimal]:
    """(mu, omega^2, s^2) at the current precision."""
    pi = dpi()
    mu = -1 / (2 * eps * eps)
    w2 = (2 * pi / eps) ** 2
    s2 = (1 - 4 * pi * eps) * (1 + 4 * pi * eps) / (4 * eps ** 4)
    return mu, w2, s2


def matrix_exponential_A(eps: Decimal, t: Decimal) -> Decimal:
    """A(t) = [exp(M t)]_00, M = [[0, 1], [-omega^2, -1/eps^2]], by scaling and
    squaring with a Taylor series at the current precision."""
    _, w2, _ = dparams(eps)
    m = [[Decimal(0), t], [-w2 * t, -t / (eps * eps)]]
    norm = max(abs(m[0][0]) + abs(m[0][1]), abs(m[1][0]) + abs(m[1][1]))
    squarings = 0
    while norm > Decimal("0.5"):
        norm /= 2
        squarings += 1
    scale = Decimal(2) ** squarings
    x = [[m[i][j] / scale for j in range(2)] for i in range(2)]

    def mul(a: list[list[Decimal]], b: list[list[Decimal]]) -> list[list[Decimal]]:
        return [[a[i][0] * b[0][j] + a[i][1] * b[1][j] for j in range(2)] for i in range(2)]
    total = [[Decimal(1), Decimal(0)], [Decimal(0), Decimal(1)]]
    term = [row[:] for row in total]
    cut = Decimal(10) ** -(decimal.getcontext().prec + 5)
    k = 0
    while True:
        k += 1
        term = [[v / k for v in row] for row in mul(term, x)]
        total = [[total[i][j] + term[i][j] for j in range(2)] for i in range(2)]
        if max(abs(v) for row in term for v in row) < cut:
            break
    for _ in range(squarings):
        total = mul(total, total)
    return total[0][0]


def closed_form_A(eps: Decimal, t: Decimal) -> Decimal:
    """The closed form at the current precision: two real roots
    mu +- s for s^2 > 0, e^(mu t)(cos sigma t - mu t sin(sigma t)/(sigma t))
    for s^2 < 0, e^(mu t)(1 - mu t) at s = 0."""
    mu, _, s2 = dparams(eps)
    if s2 > 0:
        s = s2.sqrt()
        l1, l2 = mu + s, mu - s
        return (l2 * (l1 * t).exp() - l1 * (l2 * t).exp()) / (l2 - l1)
    if s2 < 0:
        sigma = (-s2).sqrt()
        sn, cs = dsincos(sigma * t)
        sinc = sn / (sigma * t) if t != 0 else Decimal(1)
        return (mu * t).exp() * (cs - mu * t * sinc)
    return (mu * t).exp() * (1 - mu * t)


def dst(eps: Decimal, t: Decimal) -> Decimal:
    """s t (or sigma t) at the current precision."""
    s2 = dparams(eps)[2]
    return abs(s2).sqrt() * t


def st_one_root(t: Decimal) -> Decimal:
    """eps in (0.05, 1/(4 pi)) with s t = 1, by bisection (s t decreases in eps)."""
    lo, hi = Decimal("0.05"), 1 / (4 * dpi())
    for _ in range(300):
        mid = (lo + hi) / 2
        if dst(mid, t) > 1:
            lo = mid
        else:
            hi = mid
    return (lo + hi) / 2


def d2_epsilons(cases: dict[str, Any]) -> list[tuple[str, float]]:
    """Every tabulated eps as (set, binary64 value), in table order."""
    d2 = cases["d2"]
    out = [("named", float(e)) for e in d2["named_epsilons"]]
    for k in d2["critical_k"]:
        for side in (1, -1):
            out.append((f"critical {'+' if side > 0 else '-'}{k}",
                        (1.0 + side * 10.0 ** -k) / (4.0 * math.pi)))
    count = d2["sweep"]["count"]
    out += [("sweep", 10.0 ** (-3.0 + 3.0 * j / (count - 1))) for j in range(count)]
    with decimal.localcontext() as ctx:
        ctx.prec = cases["digits"]
        root = st_one_root(Decimal(Fraction(d2["t"]).numerator) / Fraction(d2["t"]).denominator)
        half = d2["st_one"]["count"] // 2
        out += [("st_one", float(root * (1 + (j - half) * Decimal("1e-4"))))
                for j in range(d2["st_one"]["count"])]
    return out


def d2_point(eps: float, t: Fraction, digits: int) -> dict[str, Any]:
    """Evaluator, references and relative error at one eps."""
    a, regime, x = evaluator(eps, float(t))
    with decimal.localcontext() as ctx:
        ctx.prec = digits
        de, dt = Decimal(eps), Decimal(t.numerator) / t.denominator
        ref = matrix_exponential_A(de, dt)
        closed = closed_form_A(de, dt)
        st = dst(de, dt)
        stored_ref = Decimal(format(ref, ".30e"))  # the stored 31-significant-digit rounding
        rel = abs((Decimal(a) - stored_ref) / stored_ref)
        agree = abs((closed - ref) / ref)
    return {"eps": eps, "regime": regime, "x": x, "A": a, "A_ref": format(ref, ".30e"),
            "rel_error": float(rel), "_ref": ref, "_closed_agree": agree, "_st": st}


def generate(cases: dict[str, Any]) -> dict[str, Any]:
    """The reference tables of expected.json."""
    rows = d1_table(cases)
    t = Fraction(cases["d2"]["t"])
    points = []
    for which, eps in d2_epsilons(cases):
        p = d2_point(eps, t, cases["digits"])
        points.append({"set": which, **{k: v for k, v in p.items() if not k.startswith("_")}})
    out = {
        "d1": {"exact_moment": math.sqrt(2.0) / 8.0,
               "rows": [{"cells": r["cells"], "steps": r["steps"],
                         "upwind_error": float(r["upwind"]),
                         "lax_wendroff_error": float(r["lax_wendroff"])} for r in rows]},
        "d2": {"t": cases["d2"]["t"], "points": points},
        "reference_error_allowance": max(p["rel_error"] for p in points),
    }
    if not finite_numbers(out):
        raise ValueError("a generated value is not finite")
    return out


# ---------------------------------------------------------------- checks

def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def finite_numbers(value: Any) -> bool:
    if isinstance(value, dict):
        return all(finite_numbers(v) for v in value.values())
    if isinstance(value, list):
        return all(finite_numbers(v) for v in value)
    if isinstance(value, float):
        return math.isfinite(value)
    return True


def sig_round(value: Decimal, stated: str) -> bool:
    """Whether value rounds (half even) to the stated decimal string at the
    stated number of significant digits."""
    want = Decimal(stated)
    digits = len(want.as_tuple().digits)
    exp = want.adjusted() - digits + 1
    return value.quantize(Decimal(1).scaleb(exp), rounding=decimal.ROUND_HALF_EVEN) == want


def strict_equal(a: Any, b: Any) -> bool:
    """Equality that also requires equal JSON types (1 != 1.0 != True)."""
    if type(a) is not type(b):
        return False
    if isinstance(a, dict):
        return a.keys() == b.keys() and all(strict_equal(a[k], b[k]) for k in a)
    if isinstance(a, list):
        return len(a) == len(b) and all(strict_equal(x, y) for x, y in zip(a, b))
    return a == b


def agree(a: Any, b: Any, path: str, bad: list[str]) -> None:
    """Stored and recomputed tables agree: numbers to RECOMPUTE_RTOL, the rest exactly."""
    if isinstance(a, dict) and isinstance(b, dict):
        if a.keys() != b.keys():
            bad.append(f"{path}: keys differ")
            return
        for k in a:
            agree(a[k], b[k], f"{path}/{k}", bad)
    elif isinstance(a, list) and isinstance(b, list):
        if len(a) != len(b):
            bad.append(f"{path}: lengths differ")
            return
        for i, (x, y) in enumerate(zip(a, b)):
            agree(x, y, f"{path}/{i}", bad)
    elif isinstance(a, float) and isinstance(b, float) and path.endswith("/eps"):
        if a != b:  # a reference belongs to exactly this binary64 eps
            bad.append(f"{path}: {a!r} != {b!r}")
    elif isinstance(a, float) and isinstance(b, float):
        if not (math.isfinite(a) and abs(a - b) <= RECOMPUTE_RTOL * max(abs(a), abs(b), 1e-300)):
            bad.append(f"{path}: {a!r} != {b!r}")
    elif isinstance(a, str) and isinstance(b, str) and path.endswith("/A_ref"):
        if abs(Decimal(a) - Decimal(b)) > Decimal("1e-28") * abs(Decimal(b)):
            bad.append(f"{path}: {a} != {b}")
    elif not strict_equal(a, b):
        bad.append(f"{path}: {a!r} != {b!r}")


def interface_facts(cases: dict[str, Any], stored: dict[str, Any]) -> dict[str, Any]:
    """The facts research/interfaces/ref-D.json states, except its directory digest."""
    named = [p for p in stored["d2"]["points"] if p["set"] == "named"]
    return {
        "context": "CTX-REF-D",
        "path": "benchmarks/references/D",
        "digest_rule": "tools/imce-os directory hash of benchmarks/references/D "
                       "(OVL-REFD-TRANSPORT, OVL-REFD-KINETIC check it with digest_of)",
        "files": {p.name: sha256(p) for p in sorted(HERE.iterdir()) if p.name != "__pycache__"},
        "check_command": "python3 -I -B benchmarks/references/D/reference_d.py "
                         "--interface research/interfaces/ref-D.json",
        "mutation_test_command": "python3 -I -B benchmarks/references/D/mutation_test.py",
        "independent_of": "IMCE C++ code; Python standard library only",
        "d1": {"problem": cases["d1"]["problem"], "t": cases["d1"]["t"],
               "exact_moment": cases["d1"]["exact_moment"], "cfl": cases["d1"]["cfl"],
               "cells": cases["d1"]["cells"], "target": cases["d1"]["target"],
               "fourier_errors": {str(r["cells"]): {"upwind": r["upwind_error"],
                                                    "lax_wendroff": r["lax_wendroff_error"]}
                                  for r in stored["d1"]["rows"]}},
        "d2": {"problem": cases["d2"]["problem"], "t": cases["d2"]["t"],
               "reference": f"{cases['digits']}-digit scaling-and-squaring matrix exponential",
               "tolerance": cases["d2"]["tolerance"],
               "quarter_A": {cases["d2"]["named_epsilons"][i]: p["A"] / 4.0
                             for i, p in enumerate(named)},
               "limit_quarter": cases["d2"]["documented"]["limit_quarter"],
               "points": len(stored["d2"]["points"])},
        "reference_error_allowance": stored["reference_error_allowance"],
    }


def check(cases: dict[str, Any], interface: Path | None = None) -> list[dict[str, Any]]:
    """Every check of the reference; each result names its acceptance item."""
    results: list[dict[str, Any]] = []

    def record(cid: str, ok: bool, detail: Any, acceptance: str = "A1") -> None:
        results.append({"id": cid, "acceptance": acceptance, "pass": bool(ok), "detail": detail})

    # The frozen inputs transcribe the benchmark.
    d1, d2 = cases["d1"], cases["d2"]
    spec_bad = [k for k in sorted(set(d1) | set(SPEC["d1"]))
                if k not in d1 or k not in SPEC["d1"] or not strict_equal(d1[k], SPEC["d1"][k])]
    top_bad = [k for k in sorted(set(cases) | set(SPEC)) if k not in ("d1", "d2")
               and (k not in cases or k not in SPEC or not strict_equal(cases[k], SPEC[k]))]
    record("d1-spec", not spec_bad and not top_bad, spec_bad + top_bad or "as specified")
    d2_bad = [k for k in sorted(set(d2) | set(SPEC["d2"]))
              if k not in d2 or k not in SPEC["d2"] or not strict_equal(d2[k], SPEC["d2"][k])]
    record("d2-spec", not d2_bad, d2_bad or "as specified", "A2")

    digits = cases["digits"]
    with decimal.localcontext() as ctx:
        ctx.prec = digits
        exact = dsqrt2() / 8
        # D1: sqrt(2)/8 is cos(pi/4)/4 and the moment of the translated intensities.
        cos_form = dsincos(dpi() / 4)[1] / 4
        t1 = Fraction(d1["t"])
        quad = {n: d1_exact_quadrature(n, t1) for n in d1["cells"]}
        qerr = {n: float(abs(q - exact)) for n, q in quad.items()}
        record("d1-exact-moment", abs(cos_form - exact) <= EXACT_TOL
               and all(abs(q - exact) <= EXACT_TOL for q in quad.values())
               and abs(math.sqrt(2.0) / 8.0 - float(exact)) <= 2.0 ** -55,
               {"sqrt(2)/8": format(exact, ".25e"), "midpoint quadrature error": qerr})

    rows = d1_table(cases)
    r = Fraction(d1["cfl"])
    fourier = {}
    stencil_bad = []
    for row in rows:
        for scheme in ("upwind", "lax_wendroff"):
            with decimal.localcontext() as ctx:
                ctx.prec = digits
                f = fourier_moment(scheme, row["cells"], r, row["steps"])
            s = stencil_moment(scheme, row["cells"], r, row["steps"])
            if abs(s - f) > STENCIL_TOL:
                stencil_bad.append(f"{scheme} at {row['cells']}: {float(abs(s - f)):.3e}")
            fourier[f"{scheme} {row['cells']}"] = float(row[scheme])
    record("d1-stencil", not stencil_bad, stencil_bad or "stencil moments equal Re(G^(N/4))/4")
    at32 = next(rw for rw in rows if rw["cells"] == d1["fourier_cells"])
    doc_ok = {s: sig_round(at32[s], d1["fourier_errors"][s]) for s in ("upwind", "lax_wendroff")}
    record("d1-fourier-documented", all(doc_ok.values()),
           {"computed": {s: format(at32[s], ".15e") for s in doc_ok}, "rounds_to_documented": doc_ok})
    # binary64 cross-check with cmath
    b64_bad = []
    for row in rows:
        n, steps = row["cells"], row["steps"]
        th, rf = 2.0 * math.pi / n, float(r)
        g = {"upwind": 1.0 - rf * (1.0 - cmath.exp(-1j * th)),
             "lax_wendroff": 1.0 - 1j * rf * math.sin(th) + rf * rf * (math.cos(th) - 1.0)}
        for scheme, gs in g.items():
            e = abs((gs ** steps).real / 4.0 - math.sqrt(2.0) / 8.0)
            if abs(e - float(row[scheme])) > 1e-14:
                b64_bad.append(f"{scheme} at {n}")
    record("d1-fourier-binary64", not b64_bad, b64_bad or "cmath agrees within 1e-14")
    last = rows[-1]
    target = Decimal(d1["target"])
    record("d1-target-256", last["cells"] == 256 and last["upwind"] < target
           and last["lax_wendroff"] < target and at32["upwind"] > target,
           {"256": {s: float(last[s]) for s in ("upwind", "lax_wendroff")},
            "32 upwind": float(at32["upwind"])})

    # D2
    t2 = Fraction(d2["t"])
    points = []
    for which, eps in d2_epsilons(cases):
        points.append((which, d2_point(eps, t2, digits)))
    tol = float(d2["tolerance"])
    worst = max(p["rel_error"] for _, p in points)
    bad = [f"{w} eps={p['eps']!r}: {p['rel_error']:.2e}" for w, p in points if not p["rel_error"] <= tol]
    by_set: dict[str, float] = {}
    for w, p in points:
        key = w.split(" ")[0]
        by_set[key] = max(by_set.get(key, 0.0), p["rel_error"])
    record("d2-evaluator", not bad and len(points) == 5 + 14 + 241 + 101,
           {"tolerance": tol, "largest": worst, "largest by set": by_set, "points": len(points),
            "failing": bad[:10]}, "A2")
    disagree = [f"{w} eps={p['eps']!r}" for w, p in points if not p["_closed_agree"] <= HIGH_TOL]
    record("d2-reference-cross-check", not disagree,
           {"largest |closed - expm| / |expm|": f"{max(p['_closed_agree'] for _, p in points):.2e}",
            "failing": disagree[:10]}, "A2")

    named_list = [p for w, p in points if w == "named"]
    regimes = [p["regime"] for p in named_list]
    crit = [(w, p) for w, p in points if w.startswith("critical")]
    crit_ok = all((p["regime"] == "oscillatory") == ("+" in w) for w, p in crit) and \
        all(p["regime"] != "overdamped, scaled" for _, p in crit)
    taylor = {g: sum(1 for _, p in crit if p["regime"] == g and abs(p["x"]) < TAYLOR_CUT)
              for g in ("oscillatory", "overdamped")}
    record("d2-regimes", regimes == ["oscillatory", "oscillatory", "overdamped, scaled",
                                     "overdamped, scaled", "overdamped, scaled"] and crit_ok
           and len(crit) == 14 and all(taylor.values()),
           {"named": regimes, "critical": {w: p["regime"] for w, p in crit},
            "Taylor-branch points": taylor}, "A2")

    doc = d2["documented"]
    doc_bad = [] if len(named_list) == 5 else ["named set"]
    with decimal.localcontext() as ctx:
        ctx.prec = digits
        if not (set(doc["quarter_A"]) == set(doc["st"]) == set(d2["named_epsilons"])):
            doc_bad.append("documented eps set")
        for e, p in zip(d2["named_epsilons"], named_list):
            if e not in doc["quarter_A"] or not sig_round(p["_ref"] / 4, doc["quarter_A"][e]):
                doc_bad.append(f"A/4 at {e}")
            if e not in doc["st"] or not sig_round(p["_st"], doc["st"][e]):
                doc_bad.append(f"st at {e}")
        cq = [p["_ref"] / 4 for _, p in crit]
        cs = [p["_st"] for _, p in crit]
        if not (sig_round(min(cq), doc["critical_quarter_A"][0])
                and sig_round(max(cq), doc["critical_quarter_A"][1])):
            doc_bad.append("critical A/4 range")
        if not (sig_round(min(cs), doc["critical_st"][0]) and sig_round(max(cs), doc["critical_st"][1])):
            doc_bad.append("critical st range")
        dt2 = Decimal(t2.numerator) / t2.denominator
        limit = (-4 * dpi() ** 2 * dt2).exp() / 4
        if not sig_round(limit, doc["limit_quarter"]):
            doc_bad.append("limit")
        gaps = [abs(p["_ref"] / 4 - limit) for p in named_list[2:]]
    record("d2-documented", not doc_bad, doc_bad or "every documented figure reproduced", "A2")
    record("d2-limit", len(gaps) == 3 and gaps[0] > gaps[1] > gaps[2] and gaps[2] < Decimal("1e-6"),
           {"|A/4 - exp(-4 pi^2 t)/4| at 0.01, 0.004, 0.001": [float(g) for g in gaps]}, "A2")

    # The factored form overflows at eps = 0.004 while the evaluator is finite.
    p004 = next((p for w, p in points if w == "named" and p["eps"] == 0.004), None)
    overflow = False
    if p004 is not None:
        try:
            math.cosh(p004["x"])
        except OverflowError:
            overflow = True
    record("d2-overflow-avoided", p004 is not None and overflow and math.isfinite(p004["A"]),
           p004 and {"st": p004["x"], "cosh overflows": overflow, "A": p004["A"]}, "A2")

    # Both overdamped rows agree around s t = 1.
    row_gap = 0.0
    for w, p in points:
        if w == "st_one":
            a2 = evaluator(p["eps"], float(t2), force=2)[0]
            a3 = evaluator(p["eps"], float(t2), force=3)[0]
            row_gap = max(row_gap, abs(a2 - a3) / abs(p["A"]))
    sides = [p["x"] > 1.0 for w, p in points if w == "st_one"]
    record("d2-rows-at-st-one", row_gap <= tol and any(sides) and not all(sides),
           {"largest relative difference of rows 2 and 3": row_gap, "both sides": any(sides) and not all(sides)},
           "A2")

    # The oracle solves the equation with A(0) = 1, A'(0) = 0 (80-digit differences).
    ode_bad = []
    with decimal.localcontext() as ctx:
        ctx.prec = digits
        h = Decimal("1e-20")
        for w, p in points:
            if w not in ("named",) and not w.startswith("critical"):
                continue
            de = Decimal(p["eps"])
            _, w2, _ = dparams(de)
            dt2 = Decimal(t2.numerator) / t2.denominator
            am, a0, ap = (closed_form_A(de, dt2 + k * h) for k in (-1, 0, 1))
            d1v, d2v = (ap - am) / (2 * h), (ap - 2 * a0 + am) / (h * h)
            res = d2v + d1v / (de * de) + w2 * a0
            scale = abs(d2v) + abs(d1v / (de * de)) + abs(w2 * a0)
            init = closed_form_A(de, Decimal(0))
            slope = (closed_form_A(de, h) - init) / h
            if not (abs(res) <= Decimal("1e-15") * scale and abs(init - 1) <= EXACT_TOL
                    and abs(slope) <= 2 * w2 * h):
                ode_bad.append(f"{w} eps={p['eps']!r}")
            init_eval = evaluator(p["eps"], 0.0)[0]
            if init_eval != 1.0:
                ode_bad.append(f"evaluator A(0) = {init_eval!r} at {p['eps']!r}")
    record("d2-oracle-equation", not ode_bad, ode_bad or "residual, A(0) and A'(0) checked", "A2")

    # The stored tables.
    stored = json.loads(EXPECTED.read_text(encoding="utf-8"))
    fresh = generate(cases)
    rec_bad: list[str] = []
    agree(stored, fresh, "expected", rec_bad)
    record("expected-recompute", finite_numbers(stored) and not rec_bad, rec_bad[:10] or "equal", "A2")
    # Each stored error is recomputed from the stored amplitude and the fresh
    # 80-digit reference; the allowance is their maximum and within tolerance.
    err_bad: list[str] = []
    errors: list[float] = []
    sp, fp = stored["d2"]["points"], fresh["d2"]["points"]
    if len(sp) != len(fp):
        err_bad.append("point count differs")
    for i, (a, b) in enumerate(zip(sp, fp)):
        with decimal.localcontext() as ctx:
            ctx.prec = digits
            ref = Decimal(b["A_ref"])
            rel = float(abs((Decimal(a["A"]) - ref) / ref))
        errors.append(rel)
        if a.get("eps") != b["eps"] or a.get("set") != b["set"]:
            err_bad.append(f"point {i}: eps or set differs from the fresh table")
        if a["rel_error"] != rel or not rel <= tol:
            err_bad.append(f"point {i}: stored {a['rel_error']!r}, recomputed {rel!r}")
    allowance_ok = bool(errors) and stored.get("reference_error_allowance") == max(errors) <= tol
    record("allowance", not err_bad and allowance_ok,
           {"stored": stored.get("reference_error_allowance"),
            "recomputed": max(errors) if errors else None, "failing": err_bad[:10]}, "A2")

    sums_bad = []
    entries = []
    for line in SUMS.read_text(encoding="utf-8").splitlines():
        digest, sep, name = line.partition("  ")
        if not sep or len(digest) != 64 or any(ch not in "0123456789abcdef" for ch in digest):
            sums_bad.append(f"malformed line {line!r}")
            continue
        entries.append((name, digest))
    if sorted(n for n, _ in entries) != sorted(PINNED) or len(entries) != len(PINNED):
        sums_bad.append("the pinned set differs")
    for name, digest in entries:
        if name in PINNED and digest != sha256(HERE / name):
            sums_bad.append(f"{name}: digest differs")
    record("sha256sums", not sums_bad, sums_bad or dict(entries), "A2")
    files = sorted(p.name for p in HERE.iterdir() if p.name != "__pycache__")
    record("directory", files == sorted(PINNED + ("SHA256SUMS",)), files, "A2")

    if interface is not None:
        cid, ok, detail = interface_check(interface, cases, stored)
        record(cid, ok, detail, "A2")
    return results


def interface_check(path: Path, cases: dict[str, Any], stored: dict[str, Any]) -> tuple:
    """The interface file states exactly this directory's facts; its
    directory digest is the repository tool's hash, which the overlaps check
    with digest_of, so here only its form is checked."""
    try:
        iface = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as error:
        return "interface", False, f"unreadable: {error}"
    want = interface_facts(cases, stored)
    rest = {k: v for k, v in iface.items() if k != "sha256"}
    bad = [k for k in sorted(set(rest) | set(want))
           if k not in rest or k not in want or not strict_equal(rest[k], want[k])]
    digest = iface.get("sha256")
    if not (isinstance(digest, str) and len(digest) == 64
            and all(ch in "0123456789abcdef" for ch in digest)):
        bad.append("sha256 is not a SHA-256 digest")
    return "interface", not bad, bad or "equal to the facts of the frozen files"


def dump(value: Any, indent: int = 0) -> str:
    """JSON with one line per table row."""
    pad = " " * indent
    if isinstance(value, dict) and any(isinstance(v, (list, dict)) for v in value.values()):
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
                        help="also check this interface file (research/interfaces/ref-D.json)")
    parser.add_argument("--print-interface", action="store_true",
                        help="print the interface facts (without the directory digest)")
    args = parser.parse_args(argv)
    cases = json.loads(CASES.read_text(encoding="utf-8"))
    if args.write:
        EXPECTED.write_text(dump(generate(cases)) + "\n", encoding="utf-8")
        SUMS.write_text("".join(f"{sha256(HERE / n)}  {n}\n" for n in PINNED), encoding="utf-8")
        print("wrote expected.json and SHA256SUMS; run without --write to check")
        return 0
    if args.print_interface:
        stored = json.loads(EXPECTED.read_text(encoding="utf-8"))
        print(json.dumps(interface_facts(cases, stored), indent=1, ensure_ascii=False))
        return 0
    try:
        results = check(cases, args.interface)
    except Exception as error:  # a malformed frozen file must fail, never pass
        results = [{"id": "check-raised", "acceptance": "A1", "pass": False, "detail": repr(error)}]
    failed = [r["id"] for r in results if not r["pass"]]
    report = {"script": "benchmarks/references/D/reference_d.py", "python": sys.version.split()[0],
              "checks": results, "failed": failed, "verdict": "fail" if failed else "pass"}
    print(json.dumps(printable(report), indent=1, allow_nan=False))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
