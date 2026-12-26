# SPDX-License-Identifier: Apache-2.0
"""Independent references for the extended solver families (CTX-REF-E).

This script uses only the Python standard library and no IMCE code. For each
problem class of ``docs/PLAN.md`` section 3.3 (stiff, oscillatory and
stochastic ODEs, elliptic, parabolic and hyperbolic problems, radiation, gas
kinetics and plasma) it computes exact, manufactured or independently
computed reference values in decimal arithmetic, each by two independent
methods (or as an exact solution whose residual in the equation is
computed), and states the accuracy of every stored value.

* Every entry of ``ENTRIES`` names its problem class, its dimension, the
  method that produces the stored values, the independent cross-check, the
  relative tolerance the two must meet at working precision, the stated
  relative accuracy of the stored 30-digit decimal values (which the stored
  values must meet against the cross-check), and, where the entry has them,
  absolute residuals of its equations with their tolerance. Its inputs are
  ``PARAMETERS``; ``SPEC`` fixes the inventory (entries, classes, dimensions,
  tolerances, accuracies, parameters, result keys and published figures),
  and a published figure must be reproduced to its printed digits by its
  stated rule (rounded or truncated). Every Newton or bisection loop refuses
  to return an unconverged iterate.
* The primitives that a method and its cross-check share (pi, sin and cos,
  erf, Bessel J, Euler's constant) are checked against published constants.
* ``expected.json`` is the generated table. Decimal arithmetic is exact and
  deterministic at a given precision, so the check requires it to equal a
  fresh generation byte for byte.
* ``mutation_test.py`` shows that each listed defect makes the check fail;
  ``SHA256SUMS`` pins the bytes of the three other files; the directory holds
  exactly these four plain files; ``--interface`` checks that the interface
  file states exactly the exported facts, its directory digest recomputed by
  the repository tool's rule.

Usage::

    python3 -I -B reference_e.py                 # check; JSON report on stdout
    python3 -I -B reference_e.py --write         # regenerate expected.json and SHA256SUMS
    python3 -I -B reference_e.py --interface research/interfaces/ref-E.json

The check exits 0 only when every check passes. ``--write`` does not check;
after freezing, the files change only by reopening CTX-REF-E.
"""

from __future__ import annotations

import argparse
import decimal
import hashlib
import json
import sys
from decimal import Decimal as D
from pathlib import Path
from typing import Any, Callable

HERE = Path(__file__).resolve().parent
EXPECTED = HERE / "expected.json"
SUMS = HERE / "SHA256SUMS"
PINNED = ("expected.json", "mutation_test.py", "reference_e.py")
REL = "benchmarks/references/extended"  # this directory in the repository
PREC = 60          # working digits of every computation unless an entry states more
STORED_DIGITS = 30  # significant digits of every stored value
CLASSES = ("stiff ODE", "oscillatory ODE", "stochastic ODE", "elliptic", "parabolic",
           "hyperbolic", "radiation", "gas kinetics", "plasma")

decimal.getcontext().prec = PREC
decimal.getcontext().Emin = -999999999
decimal.getcontext().Emax = 999999999


# ------------------------------------------------------------ real functions

def prec() -> int:
    return decimal.getcontext().prec


_PI: dict[int, D] = {}


def pi() -> D:
    """pi by Machin's formula at the current precision."""
    p = prec()
    if p not in _PI:
        with decimal.localcontext() as ctx:
            ctx.prec = p + 10

            def atan_inv(n: int) -> D:
                x = D(1) / n
                x2 = x * x
                term, total, k = x, x, 1
                eps = D(10) ** (-(p + 12))
                while abs(term) > eps:
                    term *= -x2
                    total += term / (2 * k + 1)
                    k += 1
                return total
            value = 16 * atan_inv(5) - 4 * atan_inv(239)
        _PI[p] = +value
    return _PI[p]


def sin_cos(x: D) -> tuple[D, D]:
    """sin and cos by argument reduction modulo 2 pi and Taylor series."""
    with decimal.localcontext() as ctx:
        ctx.prec = prec() + 10 + max(0, x.adjusted())
        two_pi = 2 * pi()
        r = x - two_pi * (x / two_pi).to_integral_value(rounding=decimal.ROUND_FLOOR)
        if r > pi():
            r -= two_pi
        r2 = r * r
        s = term = r
        k = 1
        eps = D(10) ** (-(ctx.prec + 2))
        while abs(term) > eps:
            term *= -r2 / ((2 * k) * (2 * k + 1))
            s += term
            k += 1
        c = term = D(1)
        k = 1
        while abs(term) > eps:
            term *= -r2 / ((2 * k - 1) * (2 * k))
            c += term
            k += 1
    return +s, +c


def sin(x: D) -> D:
    return sin_cos(x)[0]


def cos(x: D) -> D:
    return sin_cos(x)[1]


def erf(x: D) -> D:
    """erf by its Taylor series, carried with the digits its cancellation needs;
    +-1 where erfc is below the working precision."""
    if x * x > D(2.31) * prec() + 10:
        return D(1) if x > 0 else D(-1)
    with decimal.localcontext() as ctx:
        ctx.prec = prec() + 10 + int(x * x / D("2.3"))
        x2 = x * x
        term = x
        total = x
        k = 0
        eps = D(10) ** (-(ctx.prec + 2))
        while abs(term) > eps * abs(total) or k < 2:
            k += 1
            term *= -x2 / k
            total += term / (2 * k + 1)
        value = 2 * total / pi().sqrt()
    return +value


def bessel_j(n: int, x: D) -> D:
    """J_n(x) by its power series, with the digits its cancellation needs."""
    with decimal.localcontext() as ctx:
        ctx.prec = prec() + 20 + int(x * D("0.87"))
        half = x / 2
        h2 = half * half
        fact = D(1)
        for j in range(2, n + 1):
            fact *= j
        term = half ** n / fact
        total = term
        k = 0
        eps = D(10) ** (-(ctx.prec + 2))
        while abs(term) > eps * abs(total) or k <= x:
            k += 1
            term *= -h2 / (k * (n + k))
            total += term
    return +total


def tanh_sinh(f: Callable[[D, D, D], D], a: D, b: D, level: int = 7) -> D:
    """Double-exponential quadrature of f over [a, b]. f receives the node x and
    its distances x - a and b - x, so integrands singular at an end keep their
    digits. Step 2^-level; the tail is cut where the weight is below the
    working precision."""
    half = (b - a) / 2
    h = D(1) / (2 ** level)
    eps = D(10) ** (-(prec() + 5))
    half_pi = pi() / 2
    total = D(0)
    k = 0
    while True:
        t = k * h
        et = t.exp()
        sinh_t = (et - 1 / et) / 2
        cosh_t = (et + 1 / et) / 2
        u = (half_pi * sinh_t).exp()
        cosh_u = (u + 1 / u) / 2
        weight = half * half_pi * cosh_t / (cosh_u * cosh_u)
        # distance of the node t to the nearer end: half * (1 - tanh) = 2 half / (1 + e^(2u'))
        near = half * 2 / (1 + u * u)       # node at +t: distance to b
        if k == 0:
            total += weight * f(a + half, half, half)
        else:
            # node at +t: x = b - near; node at -t: x = a + near
            total += weight * (f(b - near, b - a - near, near) + f(a + near, near, b - a - near))
        if weight < eps and k > 0:
            break
        k += 1
    return total * h


def trapezoid_line(f: Callable[[D], D], h: D, half_width: D) -> D:
    """Trapezoid rule on [-half_width, half_width] with step h, for integrands
    analytic in a strip and negligible at the ends (exponentially accurate)."""
    n = int(half_width / h)
    return h * sum(f(h * j) for j in range(-n, n + 1))


def matrix_exp(a: list[list[D]], t: D) -> list[list[D]]:
    """exp(a t) by scaling, Taylor series and squaring, for small matrices."""
    n = len(a)
    norm = max(sum(abs(a[i][j] * t) for j in range(n)) for i in range(n))
    s = 0
    while norm > D("0.5"):
        norm /= 2
        s += 1
    with decimal.localcontext() as ctx:
        ctx.prec = prec() + 10 + s
        scale = t / (2 ** s)
        m = [[a[i][j] * scale for j in range(n)] for i in range(n)]
        result = [[D(int(i == j)) for j in range(n)] for i in range(n)]
        term = [row[:] for row in result]
        eps = D(10) ** (-(ctx.prec + 2))
        k = 0
        while True:
            k += 1
            term = [[sum(term[i][l] * m[l][j] for l in range(n)) / k for j in range(n)]
                    for i in range(n)]
            result = [[result[i][j] + term[i][j] for j in range(n)] for i in range(n)]
            if max(abs(x) for row in term for x in row) < eps:
                break
        for _ in range(s):
            result = [[sum(result[i][l] * result[l][j] for l in range(n)) for j in range(n)]
                      for i in range(n)]
    return [[+x for x in row] for row in result]


# --------------------------------------------------------- complex functions

class C:
    """A complex number with Decimal parts (only what the plasma entries need)."""

    __slots__ = ("re", "im")

    def __init__(self, re: D | int, im: D | int = 0) -> None:
        self.re, self.im = D(re), D(im)

    def __add__(self, o: "C") -> "C":
        o = o if isinstance(o, C) else C(o)
        return C(self.re + o.re, self.im + o.im)

    __radd__ = __add__

    def __sub__(self, o: "C") -> "C":
        o = o if isinstance(o, C) else C(o)
        return C(self.re - o.re, self.im - o.im)

    def __rsub__(self, o: Any) -> "C":
        return C(o) - self

    def __neg__(self) -> "C":
        return C(-self.re, -self.im)

    def __mul__(self, o: "C") -> "C":
        o = o if isinstance(o, C) else C(o)
        return C(self.re * o.re - self.im * o.im, self.re * o.im + self.im * o.re)

    __rmul__ = __mul__

    def __truediv__(self, o: "C") -> "C":
        o = o if isinstance(o, C) else C(o)
        d = o.re * o.re + o.im * o.im
        return C((self.re * o.re + self.im * o.im) / d, (self.im * o.re - self.re * o.im) / d)

    def __rtruediv__(self, o: Any) -> "C":
        return C(o) / self

    def abs(self) -> D:
        return (self.re * self.re + self.im * self.im).sqrt()

    def exp(self) -> "C":
        s, c = sin_cos(self.im)
        r = self.re.exp()
        return C(r * c, r * s)


I = C(0, 1)


def erf_complex(z: C) -> C:
    """erf(z) for complex z by its Taylor series (an entire function)."""
    with decimal.localcontext() as ctx:
        ctx.prec = prec() + 10 + int(abs(z.re * z.re - z.im * z.im) / D("2.3")) + 5
        z2 = z * z
        term = z
        total = z
        k = 0
        eps = D(10) ** (-(ctx.prec + 2))
        while term.abs() > eps * total.abs() or k < 2:
            k += 1
            term = term * (-z2) / k
            total = total + term / (2 * k + 1)
        value = total * (2 / pi().sqrt())
    return C(+value.re, +value.im)


def z_series(zeta: C) -> C:
    """Plasma dispersion function Z(zeta) = i sqrt(pi) exp(-zeta^2) (1 + erf(i zeta)),
    the analytic continuation of the Landau contour, from the erf series."""
    w = (-(zeta * zeta)).exp() * (1 + erf_complex(I * zeta))
    return I * pi().sqrt() * w


def z_trapezoid(zeta: C) -> C:
    """Z(zeta) for Im zeta < 0 from w(z) = (i/pi) int exp(-t^2)/(z - t) dt at
    z = -zeta in the upper half plane (trapezoid rule, step below the pole
    distance) and the reflection w(zeta) = 2 exp(-zeta^2) - w(-zeta)."""
    z = -zeta
    h = z.im / 40
    n = int(D(12) / h)
    total = C(0)
    for j in range(-n, n + 1):
        t = h * j
        total = total + C((-(t * t)).exp()) / (z - C(t))
    w_minus = I * total * (h / pi())
    w = 2 * (-(zeta * zeta)).exp() - w_minus
    return I * pi().sqrt() * w


# --------------------------------------------------------------- the entries
# Each entry function takes its parameters (PARAMETERS[id], decimal strings)
# and returns (values, cross, residuals): the method and the independent
# cross-check as two dicts with equal keys, and absolute residuals of the
# entry's equations (possibly empty), all Decimal.

def newton_failed(name: str) -> ArithmeticError:
    return ArithmeticError(f"{name}: the iteration did not converge")


def stiff_prothero_robinson(par: dict) -> tuple[dict, dict, dict]:
    """y' = lam (y - sin t) + cos t, y(0) = 1: y = sin t + exp(lam t).
    Cross-check: the equation solved for y, sin t + (y' - cos t)/lam, with y'
    a central difference of the closed form (step 1e-25 t, 90 digits).
    Residual: y(0) - y0 of the closed form."""
    values, cross, residuals = {}, {}, {}
    for lam_text in par["lambda"]:
        lam = D(lam_text)

        def y(s: D) -> D:
            return sin(s) + (lam * s).exp()
        for t_text in par["t"]:
            t = D(t_text)
            key = f"y,lam={lam_text},t={t_text}"
            value = y(t)
            with decimal.localcontext() as ctx:
                ctx.prec = 90
                h = t * D("1e-25")
                dy = (y(t + h) - y(t - h)) / (2 * h)
                check = sin(t) + (dy - cos(t)) / lam
            values[key], cross[key] = value, +check
        residuals[f"y(0) - y0,lam={lam_text}"] = y(D(0)) - D(par["y0"])
    return values, cross, residuals


def stiff_linear(par: dict) -> tuple[dict, dict, dict]:
    """y' = A y, A = [[998, 1998], [-999, -1999]] (eigenvalues -1, -1000),
    y(0) = (1, 0): y1 = 2 e^-t - e^-1000t, y2 = -e^-t + e^-1000t. Cross-check:
    the first column of the matrix exponential by scaling and squaring."""
    a = [[D(x) for x in row] for row in par["A"]]
    values, cross = {}, {}
    for t_text in par["t"]:
        t = D(t_text)
        e1, e2 = (-t).exp(), (-1000 * t).exp()
        m = matrix_exp(a, t)
        values[f"y1,t={t_text}"], cross[f"y1,t={t_text}"] = 2 * e1 - e2, m[0][0]
        values[f"y2,t={t_text}"], cross[f"y2,t={t_text}"] = -e1 + e2, m[1][0]
    return values, cross, {}


def oscillatory_harmonic(par: dict) -> tuple[dict, dict, dict]:
    """y'' + w^2 y = 0, y(0) = 1, y'(0) = 0: y = cos(w t), y' = -w sin(w t).
    Cross-check: the first column of the matrix exponential of [[0, 1], [-w^2, 0]] t."""
    w = D(par["omega"])
    values, cross = {}, {}
    for t_text in par["t"]:
        t = D(t_text)
        s, c = sin_cos(w * t)
        m = matrix_exp([[D(0), D(1)], [-w * w, D(0)]], t)
        values[f"y,t={t_text}"], cross[f"y,t={t_text}"] = c, m[0][0]
        values[f"dy,t={t_text}"], cross[f"dy,t={t_text}"] = -w * s, m[1][0]
    return values, cross, {}


def complete_k_agm(k: D) -> D:
    a, b = D(1), (1 - k * k).sqrt()
    for _ in range(100):  # quadratic convergence: about 8 steps reach 60 digits
        a, b = (a + b) / 2, (a * b).sqrt()
        if abs(a - b) <= D(10) ** (2 - prec()) * a:
            return pi() / (2 * a)
    raise newton_failed("arithmetic-geometric mean")


def complete_k_series(k: D) -> D:
    """K(k) = pi/2 sum ((2n)!/(2^2n n!^2))^2 k^2n."""
    k2 = k * k
    coef = D(1)
    power = D(1)
    total = D(1)
    n = 0
    eps = D(10) ** (-(prec() + 2))
    while True:
        n += 1
        coef *= D(2 * n - 1) / (2 * n)
        power *= k2
        term = coef * coef * power
        total += term
        if term < eps:
            break
    return pi() / 2 * total


def oscillatory_pendulum(par: dict) -> tuple[dict, dict, dict]:
    """theta'' = -sin(theta), theta(0) = a, theta'(0) = 0: period T = 4 K(sin(a/2)).
    Stored: T/(2 pi). Method: the arithmetic-geometric mean; cross-check: the
    hypergeometric series of K."""
    values, cross = {}, {}
    for frac in par["amplitude_over_pi"]:
        num, den = frac.split("/")
        k = sin(pi() * D(num) / D(den) / 2)
        values[f"T/2pi,a={frac}pi"] = 4 * complete_k_agm(k) / (2 * pi())
        cross[f"T/2pi,a={frac}pi"] = 4 * complete_k_series(k) / (2 * pi())
    return values, cross, {}


def gaussian_expectation(g: Callable[[D], D]) -> D:
    """E[g(Z)], Z standard normal, by the trapezoid rule (step 1/8 on [-24, 24])."""
    norm = 1 / (2 * pi()).sqrt()
    return trapezoid_line(lambda z: g(z) * (-(z * z) / 2).exp() * norm, D("0.125"), D(24))


def stochastic_gbm(par: dict) -> tuple[dict, dict, dict]:
    """dX = mu X dt + sigma X dW: E X_T = x0 e^(mu T), E X_T^2 = x0^2 e^((2 mu +
    sigma^2) T); Euler-Maruyama with N steps h = T/N: E X_N = x0 (1 + mu h)^N,
    E X_N^2 = x0^2 ((1 + mu h)^2 + sigma^2 h)^N. Cross-check: expectations by
    the trapezoid rule over the standard normal density, of the exact solution
    x0 exp((mu - sigma^2/2) T + sigma sqrt(T) Z) and of one Euler step raised to
    the N-th power (the steps are independent)."""
    x0, mu, sig, T = (D(par[k]) for k in ("x0", "mu", "sigma", "T"))
    values, cross = {}, {}
    drift, vol = (mu - sig * sig / 2) * T, sig * T.sqrt()
    values["E X_T"] = x0 * (mu * T).exp()
    cross["E X_T"] = gaussian_expectation(lambda z: x0 * (drift + vol * z).exp())
    values["E X_T^2"] = x0 * x0 * ((2 * mu + sig * sig) * T).exp()
    cross["E X_T^2"] = gaussian_expectation(lambda z: (x0 * (drift + vol * z).exp()) ** 2)
    for n in par["N"]:
        h = T / n
        values[f"EM E X_N,N={n}"] = x0 * (1 + mu * h) ** n
        values[f"EM E X_N^2,N={n}"] = x0 * x0 * ((1 + mu * h) ** 2 + sig * sig * h) ** n
        one = gaussian_expectation(lambda z: 1 + mu * h + sig * h.sqrt() * z)
        two = gaussian_expectation(lambda z: (1 + mu * h + sig * h.sqrt() * z) ** 2)
        cross[f"EM E X_N,N={n}"] = x0 * one ** n
        cross[f"EM E X_N^2,N={n}"] = x0 * x0 * two ** n
    return values, cross, {}


def stochastic_ou(par: dict) -> tuple[dict, dict, dict]:
    """dX = theta (m - X) dt + sigma dW: mean m + (x0 - m) e^(-theta t),
    variance sigma^2 (1 - e^(-2 theta t))/(2 theta). Cross-check:
    x0 e^(-theta t) + theta m int_0^t e^(-theta (t-s)) ds and the Ito isometry
    int_0^t sigma^2 e^(-2 theta (t-s)) ds by double-exponential quadrature."""
    x0, th, m, sig = (D(par[k]) for k in ("x0", "theta", "m", "sigma"))
    values, cross = {}, {}
    for t_text in par["t"]:
        t = D(t_text)
        values[f"mean,t={t_text}"] = m + (x0 - m) * (-th * t).exp()
        values[f"var,t={t_text}"] = sig * sig * (1 - (-2 * th * t).exp()) / (2 * th)
        cross[f"mean,t={t_text}"] = x0 * (-th * t).exp() + th * m * tanh_sinh(
            lambda s, da, db: (-th * db).exp(), D(0), t)
        cross[f"var,t={t_text}"] = tanh_sinh(
            lambda s, da, db: sig * sig * (-2 * th * db).exp(), D(0), t)
    return values, cross, {}


def second_difference(u: Callable[..., D], x: list[D], i: int, j: int, h: D) -> D:
    """d^2 u/dx_i dx_j at x by central differences (step h)."""
    def at(di: int, dj: int) -> D:
        y = x[:]
        y[i] += di * h
        y[j] += dj * h
        return u(*y)
    if i == j:
        return (at(1, 0) - 2 * u(*x) + at(-1, 0)) / (h * h)
    return (at(1, 1) - at(1, -1) - at(-1, 1) + at(-1, -1)) / (4 * h * h)


def first_difference(u: Callable[..., D], x: list[D], i: int, h: D) -> D:
    y1, y2 = x[:], x[:]
    y1[i] += h
    y2[i] -= h
    return (u(*y1) - u(*y2)) / (2 * h)


def elliptic_manufactured_2d(par: dict) -> tuple[dict, dict, dict]:
    """-div(K grad u) + b.grad u + c u = f on the unit square, K = [[2, 1/2],
    [1/2, 1]], b = (1, -1/2), c = 1, u = sin(pi x) sin(2 pi y) (zero on the
    boundary): f = 6 pi^2 u - 2 pi^2 cos(pi x) cos(2 pi y) + pi cos(pi x)
    sin(2 pi y) - pi sin(pi x) cos(2 pi y) + u. Cross-check: the operator applied
    to u by central differences (step 1e-20, 90 digits)."""
    p = pi()
    kk = [[D(x) for x in row] for row in par["K"]]
    bb = [D(x) for x in par["b"]]
    cc = D(par["c"])

    def u(x: D, y: D) -> D:
        return sin(p * x) * sin(2 * p * y)
    values, cross = {}, {}
    for x_text, y_text in par["points"]:
        x, y = D(x_text), D(y_text)
        sx, cx = sin_cos(p * x)
        sy, cy = sin_cos(2 * p * y)
        uu = sx * sy
        f = 6 * p * p * uu - 2 * p * p * cx * cy + p * cx * sy - p * sx * cy + uu
        with decimal.localcontext() as ctx:
            ctx.prec = 90
            h = D("1e-20")
            pt = [x, y]
            div = sum(kk[i][j] * second_difference(u, pt, i, j, h)
                      for i in range(2) for j in range(2))
            adv = sum(bb[i] * first_difference(u, pt, i, h) for i in range(2))
            g = -div + adv + cc * u(x, y)
        key = f"f({x_text},{y_text})"
        values[key], cross[key] = f, +g
    return values, cross, {}


def elliptic_manufactured_3d(par: dict) -> tuple[dict, dict, dict]:
    """-Laplace u = f on the unit cube, u = sin(pi x) sin(2 pi y) sin(3 pi z):
    f = 14 pi^2 u. Cross-check: -Laplace u by central differences."""
    p = pi()

    def u(x: D, y: D, z: D) -> D:
        return sin(p * x) * sin(2 * p * y) * sin(3 * p * z)
    values, cross = {}, {}
    for point in par["points"]:
        x, y, z = (D(v) for v in point)
        key = f"f({','.join(point)})"
        values[key] = 14 * p * p * u(x, y, z)
        with decimal.localcontext() as ctx:
            ctx.prec = 90
            h = D("1e-20")
            g = -sum(second_difference(u, [x, y, z], i, i, h) for i in range(3))
        cross[key] = +g
    return values, cross, {}


def torsion_series(x: D, y: D) -> D:
    """-Laplace u = 1 on the unit square, u = 0 on the boundary:
    u = x(1-x)/2 - sum over odd n of 4/(pi^3 n^3) sin(n pi x)
    cosh(n pi (y - 1/2))/cosh(n pi/2) (series in x)."""
    p = pi()
    u_value = x * (1 - x) / 2
    n = 1
    eps = D(10) ** (-(prec() + 2))
    while True:
        a = n * p
        ratio = ((a * (y - D("0.5"))).exp() + (-a * (y - D("0.5"))).exp()) / \
                ((a / 2).exp() + (-a / 2).exp())
        u_value -= 4 / (p ** 3 * n ** 3) * sin(a * x) * ratio
        if abs(ratio) / n ** 3 < eps:
            break
        n += 2
    return u_value


def torsion_four_sided(x: D, y: D) -> D:
    """The same solution as u = q - w with q = (x(1-x) + y(1-y))/4 (-Laplace q = 1)
    and w harmonic with w = q on the boundary, summed over the four sides:
    w = sum over odd n of b_n [sin(n pi y) cosh(n pi (x - 1/2)) + sin(n pi x)
    cosh(n pi (y - 1/2))]/cosh(n pi/2), b_n = 2/(pi^3 n^3), from the sine series
    y(1-y) = sum over odd n of 8/(pi^3 n^3) sin(n pi y)."""
    p = pi()
    q = (x * (1 - x) + y * (1 - y)) / 4
    half = D("0.5")
    w = D(0)
    n = 1
    eps = D(10) ** (-(prec() + 2))
    while True:
        a = n * p
        den = (a * half).exp() + (-a * half).exp()
        rx = ((a * (x - half)).exp() + (-a * (x - half)).exp()) / den
        ry = ((a * (y - half)).exp() + (-a * (y - half)).exp()) / den
        b = 2 / (p ** 3 * n ** 3)
        w += b * (sin(a * y) * rx + sin(a * x) * ry)
        if max(rx, ry) / n ** 3 < eps:
            break
        n += 2
    return q - w


def elliptic_torsion(par: dict) -> tuple[dict, dict, dict]:
    """-Laplace u = 1 on the unit square with zero Dirichlet data (the torsion
    problem). Method: the single series in x (torsion_series); cross-check: the
    separately implemented four-sided expansion (torsion_four_sided).
    Residuals of the method: -Laplace u - 1 at the points, by central
    differences of the series (step 1e-20, 100 digits), and u on the sides
    x = 0 and x = 1 at y = 1/4, 1/2, 3/4 (where the series decays)."""
    values, cross, residuals = {}, {}, {}
    for x_text, y_text in par["points"]:
        x, y = D(x_text), D(y_text)
        values[f"u({x_text},{y_text})"] = torsion_series(x, y)
        cross[f"u({x_text},{y_text})"] = torsion_four_sided(x, y)
        with decimal.localcontext() as ctx:
            ctx.prec = 100
            h = D("1e-20")
            lap = sum(second_difference(torsion_series, [x, y], i, i, h) for i in range(2))
            residuals[f"-Laplace u - 1 at ({x_text},{y_text})"] = +(-lap - 1)
    for side in ("0", "1"):
        for y_text in ("0.25", "0.5", "0.75"):
            residuals[f"u({side},{y_text})"] = torsion_series(D(side), D(y_text))
    return values, cross, residuals


def heat_fourier(x: D, t: D) -> D:
    """u_t = u_xx on (0, 1), u(0) = u(1) = 0, u(x, 0) = 1:
    u = sum over odd n of 4/(n pi) sin(n pi x) e^(-n^2 pi^2 t)."""
    p = pi()
    total = D(0)
    n = 1
    eps = D(10) ** (-(prec() + 2))
    while True:
        decay = (-(n * n) * p * p * t).exp()
        total += 4 / (n * p) * sin(n * p * x) * decay
        if decay < eps:
            break
        n += 2
    return total


def heat_images(x: D, t: D) -> D:
    """The same solution as the heat kernel applied to the odd 2-periodic
    extension of the initial data: sum over m of the kernel mass on
    (2m, 2m+1) minus that on (2m-1, 2m), each from erf."""
    s = 2 * t.sqrt()

    def mass(a: D, b: D) -> D:
        return (erf((x - a) / s) - erf((x - b) / s)) / 2
    total = D(0)
    for m in range(-12, 13):
        total += mass(D(2 * m), D(2 * m + 1)) - mass(D(2 * m - 1), D(2 * m))
    return total


def parabolic_heat(par: dict) -> tuple[dict, dict, dict]:
    """u_t = Laplace u in (0,1)^d with zero Dirichlet data and u(0) = 1, d = 1, 2,
    3: u_d(x, t) = prod_i u_1(x_i, t) (separation of variables). Method: the
    Fourier sine series; cross-check: the sum of images of the heat kernel (erf)."""
    values, cross = {}, {}
    for t_text in par["t"]:
        t = D(t_text)
        for x_text in par["x"]:
            x = D(x_text)
            values[f"u1({x_text},t={t_text})"] = heat_fourier(x, t)
            cross[f"u1({x_text},t={t_text})"] = heat_images(x, t)
        centre_f, centre_i = heat_fourier(D("0.5"), t), heat_images(D("0.5"), t)
        for d in par["product_dimensions"]:
            values[f"u{d}(centre,t={t_text})"] = centre_f ** d
            cross[f"u{d}(centre,t={t_text})"] = centre_i ** d
    return values, cross, {}


def burgers_characteristic(x: D, t: D) -> D:
    """u = sin(x - u t) by Newton's method from u = sin(x) (t < 1: unique root)."""
    u = sin(x)
    for _ in range(200):
        s, c = sin_cos(x - u * t)
        step = (u - s) / (1 + t * c)
        u -= step
        if abs(step) <= D(10) ** (2 - prec()):
            return u
    raise newton_failed("Burgers characteristic")


def burgers_fubini(x: D, t: D) -> D:
    """u = sum_n 2 (-1)^(n+1) J_n(n t)/(n t) sin(n x)."""
    total = D(0)
    eps = D(10) ** (-(prec() + 2))
    n = 0
    small = 0
    while small < 3:
        n += 1
        term = 2 * (-1 if n % 2 == 0 else 1) * bessel_j(n, n * t) / (n * t) * sin(n * x)
        total += term
        small = small + 1 if abs(term) < eps else 0
    return total


def hyperbolic_burgers(par: dict) -> tuple[dict, dict, dict]:
    """u_t + u u_x = 0, 2 pi-periodic, u(x, 0) = sin x, before the shock (t < 1).
    Method: the characteristic equation u = sin(x - u t) by Newton; cross-check:
    the Fubini (Bessel) series of the Fourier coefficients (110 digits)."""
    values, cross = {}, {}
    t = D(par["t"])
    for x_text in par["x"]:
        x = D(x_text)
        values[f"u({x_text},t={par['t']})"] = burgers_characteristic(x, t)
        with decimal.localcontext() as ctx:
            ctx.prec = 110
            series = burgers_fubini(x, t)
        cross[f"u({x_text},t={par['t']})"] = +series
    return values, cross, {}


def sod_states(par: dict) -> tuple[D, tuple[D, D, D], tuple[D, D, D]]:
    return D(par["gamma"]), tuple(D(v) for v in par["left"]), tuple(D(v) for v in par["right"])


def sod_toro(par: dict) -> dict[str, D]:
    """Exact Riemann solution by Newton on Toro's pressure function
    f_L(p) + f_R(p) + u_R - u_L (left rarefaction, right shock), with Toro's
    star densities and shock speed."""
    g, (rl, ul, pl), (rr, ur, pr) = sod_states(par)
    cl, cr = (g * pl / rl).sqrt(), (g * pr / rr).sqrt()

    def side(p: D, rk: D, pk: D, ck: D) -> tuple[D, D]:
        """Toro's f_K and its derivative (shock for p > p_K, else rarefaction)."""
        if p > pk:
            a, b = 2 / ((g + 1) * rk), (g - 1) / (g + 1) * pk
            q = (a / (p + b)).sqrt()
            return (p - pk) * q, q * (1 - (p - pk) / (2 * (b + p)))
        r = (p / pk) ** ((g - 1) / (2 * g))
        return 2 * ck / (g - 1) * (r - 1), (p / pk) ** (-(g + 1) / (2 * g)) / (rk * ck)

    p = (pl + pr) / 2
    for _ in range(200):
        fl, dl = side(p, rl, pl, cl)
        fr, dr = side(p, rr, pr, cr)
        step = (fl + fr + ur - ul) / (dl + dr)
        p -= step
        if abs(step) <= D(10) ** (2 - prec()) * p:
            break
    else:
        raise newton_failed("Sod pressure")
    fl, _ = side(p, rl, pl, cl)
    fr, _ = side(p, rr, pr, cr)
    u = (ul + ur) / 2 + (fr - fl) / 2
    ratio = p / pr
    gm = (g - 1) / (g + 1)
    return {"p*": p, "u*": u, "rho*L": rl * (p / pl) ** (1 / g),
            "rho*R": rr * (ratio + gm) / (gm * ratio + 1),
            "shock speed": ur + cr * ((g + 1) / (2 * g) * ratio + (g - 1) / (2 * g)).sqrt()}


def sod_physical(par: dict) -> dict[str, D]:
    """The same star state from the defining relations, by bisection on p:
    behind the left rarefaction the Riemann invariant and the isentrope give
    u_L(p) = u_L + 2 c_L/(gamma-1) (1 - (p/p_L)^((gamma-1)/(2 gamma))); behind the
    right shock the Hugoniot (energy) density rho_H(p) = rho_R ((gamma+1) p +
    (gamma-1) p_R)/((gamma-1) p + (gamma+1) p_R) with mass and momentum give
    u_R(p) = u_R + sqrt((p - p_R)(1/rho_R - 1/rho_H(p))). Then, with p* and u*:
    rho*L = gamma p*/c*^2 with c* = c_L - (gamma-1)(u* - u_L)/2 (Riemann
    invariant), and from mass and momentum alone the mass flux
    j = (p* - p_R)/(u_R - u*), the shock speed S = u_R - j/rho_R and
    rho*R = j/(u* - S)."""
    g, (rl, ul, pl), (rr, ur, pr) = sod_states(par)
    cl = (g * pl / rl).sqrt()

    def left(p: D) -> D:
        return ul + 2 * cl / (g - 1) * (1 - (p / pl) ** ((g - 1) / (2 * g)))

    def right(p: D) -> D:
        rho_h = rr * ((g + 1) * p + (g - 1) * pr) / ((g - 1) * p + (g + 1) * pr)
        return ur + ((p - pr) * (1 / rr - 1 / rho_h)).sqrt()

    lo, hi = pr, pl          # left - right decreases from positive to negative
    for _ in range(400):
        mid = (lo + hi) / 2
        if left(mid) > right(mid):
            lo = mid
        else:
            hi = mid
        if hi - lo <= D(10) ** (1 - prec()) * hi:
            break
    else:
        raise newton_failed("Sod bisection")
    p = (lo + hi) / 2
    u = left(p)
    c_star = cl - (g - 1) * (u - ul) / 2
    j = (p - pr) / (ur - u)
    shock = ur - j / rr
    return {"p*": p, "u*": u, "rho*L": g * p / (c_star * c_star),
            "rho*R": j / (u - shock), "shock speed": shock}


def sod_fan(par: dict, xi: D) -> tuple[D, D, D]:
    """Toro's formulas (4.56) inside the left rarefaction fan."""
    g, (rl, ul, pl), _ = sod_states(par)
    cl = (g * pl / rl).sqrt()
    base = 2 / (g + 1) + (g - 1) / ((g + 1) * cl) * (ul - xi)
    return (rl * base ** (2 / (g - 1)), 2 / (g + 1) * (cl + (g - 1) / 2 * ul + xi),
            pl * base ** (2 * g / (g - 1)))


def hyperbolic_sod(par: dict) -> tuple[dict, dict, dict]:
    """Euler equations, gamma = 1.4, (rho, u, p) = (1, 0, 1) left and (0.125, 0, 0.1)
    right (Sod): the star state, the shock speed and the left fan at the listed
    x/t. Method: Newton on Toro's pressure function, Toro's star densities and
    fan formulas. Cross-check: bisection on the defining relations (see
    sod_physical); in the fan, c = (gamma-1)/(gamma+1) (u_L + 2 c_L/(gamma-1) - x/t)
    from u - c = x/t and the Riemann invariant, u = x/t + c, rho = rho_L (c/c_L)^(2/(gamma-1))
    and p = p_L (rho/rho_L)^gamma. Residuals: the self-similar Euler equations
    (u - x/t) rho' + rho u' = 0, (u - x/t) u' + p'/rho = 0 and (u - x/t) p' +
    gamma p u' = 0 at each fan point (derivatives in x/t by central differences,
    step 1e-20, 100 digits), and the fan's matching with the left state at its
    head u_L - c_L and with (rho*L, u*, p*) of the cross-check at its tail u* - c*."""
    g, (rl, ul, pl), _ = sod_states(par)
    cl = (g * pl / rl).sqrt()
    values, cross = sod_toro(par), sod_physical(par)
    residuals: dict[str, D] = {}
    for xi_text in par["fan_x_over_t"]:
        xi = D(xi_text)
        rho, u, p = sod_fan(par, xi)
        values[f"rho(x/t={xi_text})"], values[f"u(x/t={xi_text})"] = rho, u
        values[f"p(x/t={xi_text})"] = p
        c = (g - 1) / (g + 1) * (ul + 2 * cl / (g - 1) - xi)
        rho_c = rl * (c / cl) ** (2 / (g - 1))
        cross[f"rho(x/t={xi_text})"], cross[f"u(x/t={xi_text})"] = rho_c, xi + c
        cross[f"p(x/t={xi_text})"] = pl * (rho_c / rl) ** g
        with decimal.localcontext() as ctx:
            ctx.prec = 100
            h = D("1e-20")
            r0, u0, p0 = sod_fan(par, xi)
            rp, up, pp = sod_fan(par, xi + h)
            rm, um, pm = sod_fan(par, xi - h)
            dr, du, dp = (rp - rm) / (2 * h), (up - um) / (2 * h), (pp - pm) / (2 * h)
            residuals[f"mass at x/t={xi_text}"] = +((u0 - xi) * dr + r0 * du)
            residuals[f"momentum at x/t={xi_text}"] = +((u0 - xi) * du + dp / r0)
            residuals[f"energy at x/t={xi_text}"] = +((u0 - xi) * dp + g * p0 * du)
    head = sod_fan(par, ul - cl)
    star = sod_physical(par)
    c_star = (g * star["p*"] / star["rho*L"]).sqrt()
    tail = sod_fan(par, star["u*"] - c_star)
    for name, got, want in zip(("rho", "u", "p"), head, (rl, ul, pl)):
        residuals[f"{name} at the fan head"] = got - want
    for name, got, want in zip(("rho", "u", "p"), tail, (star["rho*L"], star["u*"], star["p*"])):
        residuals[f"{name} at the fan tail"] = got - want
    return values, cross, residuals


_EULER: dict[int, D] = {}


def euler_gamma() -> D:
    """Euler's constant by the Brent-McMillan formula (B1)."""
    p = prec()
    if p not in _EULER:
        with decimal.localcontext() as ctx:
            ctx.prec = p + 15
            n = int(p * D("0.6")) + 10
            a = -D(n).ln()
            b = D(1)
            u, v = a, b
            k = 0
            eps = D(10) ** (-(ctx.prec + 2))
            while True:
                k += 1
                b = b * n * n / (k * k)
                a = (a * n * n / k + b) / k
                u += a
                v += b
                if abs(a) < eps * abs(u) and abs(b) < eps * abs(v) and k > n:
                    break
            _EULER[p] = +(u / v)
    return _EULER[p]


def exp_integral_series(n: int, x: D) -> D:
    """E_n(x) for x > 0 by its convergent series (Abramowitz-Stegun 5.1.12)."""
    psi = -euler_gamma() + sum(D(1) / k for k in range(1, n))
    fact = D(1)
    for k in range(1, n):
        fact *= k
    total = (-x) ** (n - 1) / fact * (psi - x.ln())
    term_fact = D(1)
    eps = D(10) ** (-(prec() + 5))
    k = 0
    while True:
        if k > 0:
            term_fact *= k
        if k != n - 1:
            term = (-x) ** k / (term_fact * (k - n + 1)) if k > 0 else D(1) / (1 - n)
            total -= term
            if k > n and abs(term) < eps:
                break
        k += 1
    return total


def radiation_slab(par: dict) -> tuple[dict, dict, dict]:
    """Purely absorbing slab of optical thickness tau with isotropic incident
    intensity: transmission T = 2 E_3(tau). Method: the series of E_3;
    cross-check: 2 int_0^1 mu exp(-tau/mu) dmu by double-exponential quadrature."""
    values, cross = {}, {}
    for tau_text in par["tau"]:
        tau = D(tau_text)
        values[f"T(tau={tau_text})"] = 2 * exp_integral_series(3, tau)
        cross[f"T(tau={tau_text})"] = 2 * tanh_sinh(
            lambda mu, da, db: mu * (-tau / mu).exp() if mu > 0 else D(0), D(0), D(1))
    return values, cross, {}


def one_minus_theta_cot(theta: D) -> D:
    """1 - theta cot(theta) = (sin theta - theta cos theta)/sin theta, the numerator
    by its series sum_n>=1 (-1)^(n+1) 2n theta^(2n+1)/(2n+1)! below 1 (no cancellation)."""
    s, c = sin_cos(theta)
    if theta >= 1:
        return 1 - theta * c / s
    t2 = theta * theta
    term = theta          # (-1)^n theta^(2n+1)/(2n+1)!
    total = D(0)
    n = 0
    while True:
        n += 1
        term *= -t2 / ((2 * n) * (2 * n + 1))
        piece = -2 * n * term
        total += piece
        if abs(piece) <= D(10) ** (-(prec() + 2)) * abs(total):
            break
    return total / s


def h_closed(mu: D, c: D, level: int) -> D:
    """Chandrasekhar's H for isotropic scattering of albedo c:
    ln H(mu) = -(mu/pi) int_0^(pi/2) ln(1 - c theta cot theta)/(cos^2 + mu^2 sin^2) dtheta,
    with 1 - c theta cot theta = 1 - c + c (1 - theta cot theta)."""
    def f(theta: D, da: D, db: D) -> D:
        if theta <= 0:
            return D(0)
        s, co = sin_cos(theta)
        q = 1 - c + c * one_minus_theta_cot(theta)
        return q.ln() / (co * co + mu * mu * s * s)
    integral = tanh_sinh(f, D(0), pi() / 2, level=level)
    return (-(mu / pi()) * integral).exp()


def tanh_sinh_rule(level: int) -> list[tuple[D, D]]:
    """Nodes and weights of the double-exponential rule on [0, 1] (as tanh_sinh)."""
    half = D("0.5")
    h = D(1) / (2 ** level)
    half_pi = pi() / 2
    eps = D(10) ** (-(prec() + 5))
    rule: list[tuple[D, D]] = []
    k = 0
    while True:
        t = k * h
        et = t.exp()
        u = (half_pi * (et - 1 / et) / 2).exp()
        cosh_u = (u + 1 / u) / 2
        w = half * half_pi * (et + 1 / et) / 2 / (cosh_u * cosh_u)
        near = half * 2 / (1 + u * u)
        if k == 0:
            rule.append((half, w * h))
        else:
            rule.append((1 - near, w * h))
            rule.append((near, w * h))
        if w < eps and k > 0:
            break
        k += 1
    return rule


def solve_linear(a: list[list[D]], b: list[D]) -> list[D]:
    """Gaussian elimination with partial pivoting."""
    n = len(b)
    m = [row[:] + [b[i]] for i, row in enumerate(a)]
    for col in range(n):
        piv = max(range(col, n), key=lambda r: abs(m[r][col]))
        m[col], m[piv] = m[piv], m[col]
        for r in range(col + 1, n):
            f = m[r][col] / m[col][col]
            if f:
                row_r, row_c = m[r], m[col]
                for k in range(col, n + 1):
                    row_r[k] -= f * row_c[k]
    x = [D(0)] * n
    for r in range(n - 1, -1, -1):
        x[r] = (m[r][n] - sum(m[r][k] * x[k] for k in range(r + 1, n))) / m[r][r]
    return x


def h_nystrom(c: D, points: list[D], level: int) -> tuple[dict[D, D], list[tuple[D, D]]]:
    """H from 1/H(mu) = sqrt(1 - c) + (c/2) int_0^1 mu' H(mu')/(mu + mu') dmu'
    discretised on the nodes of the double-exponential rule and solved by
    Newton's method from H = 1 until the step is below 10^-(digits-5), then
    evaluated at the points by the same rule. Returns H at the points and the
    (node, weight * H) pairs."""
    rule = tanh_sinh_rule(level)
    n = len(rule)
    root = (1 - c).sqrt()
    kernel = [[c / 2 * w * x / (mu + x) for x, w in rule] for mu, _ in rule]
    hv = [D(1)] * n
    for _ in range(60):
        inv = [root + sum(kr[j] * hv[j] for j in range(n)) for kr in kernel]
        resid = [hv[i] * inv[i] - 1 for i in range(n)]
        jac = [[hv[i] * kernel[i][j] + (inv[i] if i == j else 0) for j in range(n)]
               for i in range(n)]
        step = solve_linear(jac, resid)
        hv = [h - d for h, d in zip(hv, step)]
        if max(abs(d) for d in step) < D(10) ** (5 - prec()):
            break
    else:
        raise newton_failed("H function")

    def at(mu: D) -> D:
        return 1 / (root + c / 2 * sum(w * x * hh / (mu + x) for (x, w), hh in zip(rule, hv)))
    return {mu: at(mu) for mu in points}, [(x, w * hh) for (x, w), hh in zip(rule, hv)]


def radiation_h_function(par: dict) -> tuple[dict, dict, dict]:
    """Diffuse reflection from a half-space with isotropic scattering of albedo c,
    at 30 digits: H(mu) and the moment alpha_0 = int_0^1 H dmu. Method: the
    closed-form integral for H, and for alpha_0 Chandrasekhar's identity
    alpha_0 = (2/c)(1 - sqrt(1 - c)); cross-check: the Nystrom solution of the
    nonlinear integral equation (alpha_0 as its quadrature). The value
    alpha0-closed is the double-exponential quadrature of the closed form H,
    cross-checked by the identity."""
    values, cross = {}, {}
    level = par["nystrom_level"]
    with decimal.localcontext() as ctx:
        ctx.prec = par["digits"]
        for c_text in par["albedo"]:
            c = D(c_text)
            mus = [D(m) for m in par["mu"]]
            ny, weighted = h_nystrom(c, mus, level)
            for mu_text, mu in zip(par["mu"], mus):
                values[f"H({mu_text}),c={c_text}"] = h_closed(mu, c, level)
                cross[f"H({mu_text}),c={c_text}"] = ny[mu]
            identity = 2 / c * (1 - (1 - c).sqrt())
            values[f"alpha0,c={c_text}"] = identity
            cross[f"alpha0,c={c_text}"] = sum(wh for _, wh in weighted)
            values[f"alpha0-closed,c={c_text}"] = tanh_sinh(
                lambda mu, da, db: h_closed(mu, c, level), D(0), D(1), level=level)
            cross[f"alpha0-closed,c={c_text}"] = identity
    return values, cross, {}


def radiation_milne(par: dict) -> tuple[dict, dict, dict]:
    """Milne problem (conservative isotropic scattering), at 30 digits: the
    extrapolation constant q(inf) = 6/pi^2 + (1/pi) int_0^(pi/2) (3/theta^2 -
    1/(1 - theta cot theta)) dtheta (Placzek and Seidel), and alpha_1 = 2/sqrt(3).
    Cross-check: Chandrasekhar's q(inf) = alpha_2/alpha_1 and alpha_1 with the
    moments alpha_n = int_0^1 H mu^n dmu of the Nystrom H (c = 1)."""
    level = par["nystrom_level"]
    with decimal.localcontext() as ctx:
        ctx.prec = par["digits"]

        def f(theta: D, da: D, db: D) -> D:
            # 3/theta^2 - 1/q with q = 1 - theta cot theta = N/sin theta,
            # N = sin theta - theta cos theta: (3 N - theta^2 sin theta)/(theta^2 N).
            # Below 1 both are series without cancellation: N = sum_n>=1
            # (-1)^(n+1) 2n theta^(2n+1)/(2n+1)!, 3 N - theta^2 sin theta =
            # sum_n>=2 (-1)^(n+1) 4n(1-n) theta^(2n+1)/(2n+1)!.
            if theta <= 0:
                return D("0.2")
            if theta >= 1:
                return 3 / (theta * theta) - 1 / one_minus_theta_cot(theta)
            t2 = theta * theta
            term = theta
            big_n = small_m = D(0)
            n = 0
            while True:
                n += 1
                term *= -t2 / ((2 * n) * (2 * n + 1))   # (-1)^n theta^(2n+1)/(2n+1)!
                big_n += -2 * n * term
                piece = -4 * n * (1 - n) * term
                small_m += piece
                if n > 2 and abs(piece) <= D(10) ** (-(prec() + 2)) * abs(small_m):
                    break
            return small_m / (t2 * big_n)
        p = pi()
        value = 6 / (p * p) + tanh_sinh(f, D(0), p / 2, level=level) / p
        _, weighted = h_nystrom(D(1), [], level)
        a1 = sum(wh * x for x, wh in weighted)
        a2 = sum(wh * x * x for x, wh in weighted)
        return {"q(inf)": value, "alpha1": 2 / D(3).sqrt()}, {"q(inf)": a2 / a1, "alpha1": a1}, {}


def gaussian(v: D, mean: D, var: D) -> D:
    return (-(v - mean) ** 2 / (2 * var)).exp() / (2 * pi() * var).sqrt()


def gaussian_central_moment(order: int, shift: D, var: D) -> D:
    """E[(X - u)^order] for X ~ N(u + shift, var):
    sum over even k of C(order, k) shift^(order-k) var^(k/2) (k-1)!!."""
    total = D(0)
    for k in range(0, order + 1, 2):
        double_fact = D(1)
        for j in range(k - 1, 0, -2):
            double_fact *= j
        binom = D(1)
        for j in range(k):
            binom = binom * (order - j) / (j + 1)
        shift_power = shift ** (order - k) if order > k else D(1)  # Decimal 0**0 is invalid
        total += binom * shift_power * var ** (k // 2) * double_fact
    return total


def gas_bgk(par: dict) -> tuple[dict, dict, dict]:
    """Space-homogeneous BGK relaxation in one velocity dimension, f0 = (1/2)
    N(-1, 1) + (1/2) N(2, 1/4), tau = 1: f(t) = e^(-t/tau) f0 + (1 - e^(-t/tau)) M
    with M the Maxwellian of the same density 1, velocity 1/2 and temperature
    23/8. Stored: the temperature, the central moments of the listed orders and
    f(t, v). Method: closed-form Gaussian moments and the closed form f;
    cross-check: 23/8 computed by hand, the trapezoid rule over v (step 1/16
    on [-40, 40]) of (v - 1/2)^n f(t, v), and the BGK equation solved for f,
    M(v) - tau df/dt, with df/dt a central difference of the closed form
    (step 1e-25, 90 digits)."""
    tau = D(par["tau"])
    w = [D(x) for x in par["weights"]]
    mean = [D(x) for x in par["means"]]
    var = [D(x) for x in par["variances"]]
    rho = sum(w)
    u = sum(wi * mi for wi, mi in zip(w, mean)) / rho
    temp = sum(wi * (vi + (mi - u) ** 2) for wi, mi, vi in zip(w, mean, var)) / rho

    def f0(v: D) -> D:
        return sum(wi * gaussian(v, mi, vi) for wi, mi, vi in zip(w, mean, var))

    def maxwell(v: D) -> D:
        return rho * gaussian(v, u, temp)

    def f(t: D, v: D) -> D:
        e = (-t / tau).exp()
        return e * f0(v) + (1 - e) * maxwell(v)
    values, cross = {}, {}
    values["temperature"], cross["temperature"] = temp, D(23) / 8
    for t_text in par["t"]:
        t = D(t_text)
        e = (-t / tau).exp()
        for order in par["orders"]:
            m0 = sum(wi * gaussian_central_moment(order, mi - u, vi)
                     for wi, mi, vi in zip(w, mean, var))
            mm = rho * gaussian_central_moment(order, D(0), temp)
            values[f"moment{order},t={t_text}"] = e * m0 + (1 - e) * mm
            cross[f"moment{order},t={t_text}"] = trapezoid_line(
                lambda v: (v - u) ** order * f(t, v), D("0.0625"), D(40))
        for v_text in par["v"]:
            v = D(v_text)
            value = f(t, v)
            with decimal.localcontext() as ctx:
                ctx.prec = 90
                hstep = D("1e-25")
                dfdt = (f(t + hstep, v) - f(t - hstep, v)) / (2 * hstep)
                check = maxwell(v) - tau * dfdt
            values[f"f(t={t_text},v={v_text})"] = value
            cross[f"f(t={t_text},v={v_text})"] = +check
    return values, cross, {}


def dispersion(k: D, omega: C, zfun: Callable[[C], C]) -> tuple[C, C]:
    """1 + (1 + zeta Z(zeta))/k^2 at zeta = omega/(sqrt 2 k), and its derivative
    in omega from Z' = -2 (1 + zeta Z)."""
    s2k = D(2).sqrt() * k
    zeta = omega / C(s2k)
    z = zfun(zeta)
    g = 1 + zeta * z
    return 1 + g / C(k * k), (z + zeta * (-2 * g)) / C(k * k * s2k)


def landau_root(k: D, zfun: Callable[[C], C], guess: C) -> C:
    """Root of the dispersion relation by Newton's method; refuses to return
    an iterate whose last step is not below 10^-(digits-15)."""
    omega = guess
    eps = D(10) ** (-(prec() - 15))
    for _ in range(100):
        disp, ddisp = dispersion(k, omega, zfun)
        step = disp / ddisp
        omega = omega - step
        if step.abs() < eps:
            return omega
    raise newton_failed("Landau root")


def plasma_landau(par: dict) -> tuple[dict, dict, dict]:
    """Linear Landau damping of Vlasov-Poisson with a Maxwellian (unit thermal
    speed, plasma frequency 1): the least-damped root omega = omega_r + i gamma of
    1 + (1 + zeta Z(zeta))/k^2 = 0, zeta = omega/(sqrt(2) k). Method: Z from the
    erf series (60 digits); cross-check: Z from a trapezoid integral and the
    reflection formula (45 digits), both by Newton from the same start.
    Residuals: the dispersion relation of each implementation at the other's
    root, |D_trapezoid(omega_series)| and |D_series(omega_trapezoid)|."""
    values, cross, residuals = {}, {}, {}
    for k_text, (gr, gi) in zip(par["k"], par["guesses"]):
        k = D(k_text)
        g = C(D(gr), D(gi))
        a = landau_root(k, z_series, g)
        with decimal.localcontext() as ctx:
            ctx.prec = par["cross_digits"]
            b = landau_root(k, z_trapezoid, g)
            residuals[f"|D_trapezoid(omega_series)|,k={k_text}"] = dispersion(
                k, a, z_trapezoid)[0].abs()
        residuals[f"|D_series(omega_trapezoid)|,k={k_text}"] = dispersion(k, b, z_series)[0].abs()
        values[f"omega_r,k={k_text}"], cross[f"omega_r,k={k_text}"] = a.re, +b.re
        values[f"gamma,k={k_text}"], cross[f"gamma,k={k_text}"] = a.im, +b.im
    return values, cross, residuals


def plasma_two_stream(par: dict) -> tuple[dict, dict, dict]:
    """Two cold counter-streaming electron beams of velocities +-1, each of
    density 1/2 (total plasma frequency 1): 1 = (1/2)/(omega - k)^2 + (1/2)/(omega + k)^2,
    unstable root omega^2 = k^2 + 1/2 - sqrt(1/4 + 2 k^2) < 0 for k < 1, growth
    gamma = sqrt(-omega^2), maximal 1/(2 sqrt 2) at k^2 = 3/8. Cross-check:
    Newton's method on the dispersion relation for omega = i gamma,
    (k^2 - gamma^2)/(gamma^2 + k^2)^2 = 1."""
    values, cross = {}, {}
    for k2_text in par["k_squared"]:
        k2 = D(k2_text)
        w2 = k2 + D("0.5") - (D("0.25") + 2 * k2).sqrt()
        values[f"gamma,k^2={k2_text}"] = (-w2).sqrt()
        g = D("0.3")
        for _ in range(200):
            q = g * g + k2
            fval = (k2 - g * g) / (q * q) - 1
            dval = (-2 * g * q * q - (k2 - g * g) * 4 * g * q) / q ** 4
            step = fval / dval
            g -= step
            if abs(step) <= D(10) ** (2 - prec()):
                break
        else:
            raise newton_failed("two-stream growth")
        cross[f"gamma,k^2={k2_text}"] = g
    values["gamma max"] = values[f"gamma,k^2={par['k_squared'][-1]}"]
    cross["gamma max"] = 1 / (2 * D(2).sqrt())
    return values, cross, {}


# The inputs of every entry (decimal strings), read by its function.
PARAMETERS: dict[str, dict[str, Any]] = {
    "stiff-prothero-robinson": {"lambda": ["-1e2", "-1e6"], "y0": "1",
                                "t": ["1e-7", "1e-6", "1e-5", "1"]},
    "stiff-linear-system": {"A": [["998", "1998"], ["-999", "-1999"]], "y0": ["1", "0"],
                            "t": ["0.001", "0.01", "0.1", "1"]},
    "oscillatory-harmonic": {"omega": "100", "t": ["1", "10", "100"]},
    "oscillatory-pendulum": {"amplitude_over_pi": ["1/3", "1/2", "2/3"]},
    "stochastic-gbm": {"x0": "1", "mu": "0.1", "sigma": "0.5", "T": "1", "N": [4, 16, 64]},
    "stochastic-ou": {"x0": "1", "theta": "2", "m": "0.5", "sigma": "0.3", "t": ["0.1", "1"]},
    "elliptic-manufactured-2d": {"K": [["2", "0.5"], ["0.5", "1"]], "b": ["1", "-0.5"], "c": "1",
                                 "u": "sin(pi x) sin(2 pi y)",
                                 "points": [["0.3", "0.7"], ["0.5", "0.25"], ["0.9", "0.1"]]},
    "elliptic-manufactured-3d": {"u": "sin(pi x) sin(2 pi y) sin(3 pi z)",
                                 "points": [["0.3", "0.7", "0.2"], ["0.5", "0.125", "0.9"]]},
    "elliptic-torsion": {"source": "1", "points": [["0.25", "0.5"], ["0.2", "0.6"], ["0.1", "0.3"]]},
    "parabolic-heat": {"u0": "1", "t": ["0.001", "0.01", "0.1"], "x": ["0.1", "0.5"],
                       "product_dimensions": [2, 3]},
    "hyperbolic-burgers": {"u0": "sin x", "t": "0.5", "x": ["0.5", "1", "2", "3"]},
    "hyperbolic-sod": {"gamma": "1.4", "left": ["1", "0", "1"], "right": ["0.125", "0", "0.1"],
                       "fan_x_over_t": ["-1", "-0.5"]},
    "radiation-slab": {"tau": ["0.1", "1", "5"]},
    "radiation-h-function": {"albedo": ["0.9", "1"], "mu": ["0.5", "1"], "digits": 30,
                             "nystrom_level": 4},
    "radiation-milne": {"digits": 30, "nystrom_level": 4},
    "gas-bgk-relaxation": {"tau": "1", "weights": ["0.5", "0.5"], "means": ["-1", "2"],
                           "variances": ["1", "0.25"], "t": ["0.5", "2"], "orders": [2, 3, 4],
                           "v": ["-1", "0", "2"]},
    "plasma-landau": {"k": ["0.3", "0.4", "0.5"],
                      "guesses": [["1.16", "-0.013"], ["1.29", "-0.066"], ["1.42", "-0.15"]],
                      "cross_digits": 45},
    "plasma-two-stream": {"beam_velocity": "1", "k_squared": ["0.09", "0.25", "0.375"]},
}

TORO = "Toro, Riemann Solvers and Numerical Methods for Fluid Dynamics (3rd ed.), table 4.3, test 1"
LANDAU = ("linear Landau damping at k = 0.5 as commonly quoted, for example "
          "NIFS-792 (National Institute for Fusion Science report)")

# id: class, dimension, function, rtol (working-precision agreement),
# accuracy (relative, of the stored decimal values), residual_tol (absolute,
# None without residuals) and published figures (key, digits, rule, source).
ENTRIES: dict[str, dict[str, Any]] = {
    "stiff-prothero-robinson": {
        "class": "stiff ODE", "dimension": 0, "function": stiff_prothero_robinson,
        "rtol": "1e-30", "accuracy": "1e-29", "residual_tol": "1e-50", "published": []},
    "stiff-linear-system": {
        "class": "stiff ODE", "dimension": 0, "function": stiff_linear,
        "rtol": "1e-45", "accuracy": "1e-29", "residual_tol": None, "published": []},
    "oscillatory-harmonic": {
        "class": "oscillatory ODE", "dimension": 0, "function": oscillatory_harmonic,
        "rtol": "1e-45", "accuracy": "1e-29", "residual_tol": None, "published": []},
    "oscillatory-pendulum": {
        "class": "oscillatory ODE", "dimension": 0, "function": oscillatory_pendulum,
        "rtol": "1e-50", "accuracy": "1e-29", "residual_tol": None,
        "published": [("T/2pi,a=1/2pi", "1.180340599", "rounded",
                       "2 K(m)/pi with K(0.5) = 1.854074677 (Abramowitz and Stegun, "
                       "Handbook of Mathematical Functions, table 17.1, m = 0.5)")]},
    "stochastic-gbm": {
        "class": "stochastic ODE", "dimension": 0, "function": stochastic_gbm,
        "rtol": "1e-45", "accuracy": "1e-29", "residual_tol": None, "published": []},
    "stochastic-ou": {
        "class": "stochastic ODE", "dimension": 0, "function": stochastic_ou,
        "rtol": "1e-45", "accuracy": "1e-29", "residual_tol": None, "published": []},
    "elliptic-manufactured-2d": {
        "class": "elliptic", "dimension": 2, "function": elliptic_manufactured_2d,
        "rtol": "1e-30", "accuracy": "1e-29", "residual_tol": None, "published": []},
    "elliptic-manufactured-3d": {
        "class": "elliptic", "dimension": 3, "function": elliptic_manufactured_3d,
        "rtol": "1e-30", "accuracy": "1e-29", "residual_tol": None, "published": []},
    "elliptic-torsion": {
        "class": "elliptic", "dimension": 2, "function": elliptic_torsion,
        "rtol": "1e-50", "accuracy": "1e-29", "residual_tol": "1e-30", "published": []},
    "parabolic-heat": {
        "class": "parabolic", "dimension": 3, "function": parabolic_heat,
        "rtol": "1e-45", "accuracy": "1e-29", "residual_tol": None, "published": []},
    "hyperbolic-burgers": {
        "class": "hyperbolic", "dimension": 1, "function": hyperbolic_burgers,
        "rtol": "1e-50", "accuracy": "1e-29", "residual_tol": None, "published": []},
    "hyperbolic-sod": {
        "class": "hyperbolic", "dimension": 1, "function": hyperbolic_sod,
        "rtol": "1e-50", "accuracy": "1e-29", "residual_tol": "1e-30",
        "published": [(key, digits, "rounded", TORO)
                      for key, digits in (("p*", "0.30313"), ("u*", "0.92745"),
                                          ("rho*L", "0.42632"), ("rho*R", "0.26557"))]},
    "radiation-slab": {
        "class": "radiation", "dimension": 1, "function": radiation_slab,
        "rtol": "1e-45", "accuracy": "1e-29", "residual_tol": None, "published": []},
    "radiation-h-function": {
        "class": "radiation", "dimension": 1, "function": radiation_h_function,
        "rtol": "1e-12", "accuracy": "1e-12", "residual_tol": None,
        "published": [("H(1),c=1", "2.90781", "rounded",
                       "Chandrasekhar, Radiative Transfer (1950), H function for conservative "
                       "isotropic scattering; also Orchard, ApJ 149 (1967) 665, p. 672")]},
    "radiation-milne": {
        "class": "radiation", "dimension": 1, "function": radiation_milne,
        "rtol": "1e-20", "accuracy": "1e-20", "residual_tol": None,
        "published": [("q(inf)", "0.7104460896", "rounded",
                       "Hopf's constant of the Milne problem; d'Eon and McCormick, "
                       "arXiv:1905.07825, table 2")]},
    "gas-bgk-relaxation": {
        "class": "gas kinetics", "dimension": 1, "function": gas_bgk,
        "rtol": "1e-40", "accuracy": "1e-29", "residual_tol": None, "published": []},
    "plasma-landau": {
        "class": "plasma", "dimension": 1, "function": plasma_landau,
        "rtol": "1e-30", "accuracy": "1e-29", "residual_tol": "1e-30",
        "published": [(key, digits, "truncated", LANDAU)
                      for key, digits in (("omega_r,k=0.5", "1.4156"),
                                          ("gamma,k=0.5", "-0.1533"))]},
    "plasma-two-stream": {
        "class": "plasma", "dimension": 1, "function": plasma_two_stream,
        "rtol": "1e-50", "accuracy": "1e-29", "residual_tol": None, "published": []},
}

FIELDS = ("class", "dimension", "rtol", "accuracy", "residual_tol")

# The specification of the table, fixed here so that a change of an entry,
# its parameters, results or accuracy is a failing check, not a new truth.
SPEC: dict[str, dict[str, Any]] = {'stiff-prothero-robinson': {'class': 'stiff ODE',
                             'dimension': 0,
                             'rtol': '1e-30',
                             'accuracy': '1e-29',
                             'residual_tol': '1e-50',
                             'parameters': {'lambda': ['-1e2', '-1e6'],
                                            'y0': '1',
                                            't': ['1e-7', '1e-6', '1e-5', '1']},
                             'keys': ['y,lam=-1e2,t=1e-7',
                                      'y,lam=-1e2,t=1e-6',
                                      'y,lam=-1e2,t=1e-5',
                                      'y,lam=-1e2,t=1',
                                      'y,lam=-1e6,t=1e-7',
                                      'y,lam=-1e6,t=1e-6',
                                      'y,lam=-1e6,t=1e-5',
                                      'y,lam=-1e6,t=1'],
                             'published': []},
 'stiff-linear-system': {'class': 'stiff ODE',
                         'dimension': 0,
                         'rtol': '1e-45',
                         'accuracy': '1e-29',
                         'residual_tol': None,
                         'parameters': {'A': [['998', '1998'], ['-999', '-1999']],
                                        'y0': ['1', '0'],
                                        't': ['0.001', '0.01', '0.1', '1']},
                         'keys': ['y1,t=0.001',
                                  'y2,t=0.001',
                                  'y1,t=0.01',
                                  'y2,t=0.01',
                                  'y1,t=0.1',
                                  'y2,t=0.1',
                                  'y1,t=1',
                                  'y2,t=1'],
                         'published': []},
 'oscillatory-harmonic': {'class': 'oscillatory ODE',
                          'dimension': 0,
                          'rtol': '1e-45',
                          'accuracy': '1e-29',
                          'residual_tol': None,
                          'parameters': {'omega': '100', 't': ['1', '10', '100']},
                          'keys': ['y,t=1', 'dy,t=1', 'y,t=10', 'dy,t=10', 'y,t=100', 'dy,t=100'],
                          'published': []},
 'oscillatory-pendulum': {'class': 'oscillatory ODE',
                          'dimension': 0,
                          'rtol': '1e-50',
                          'accuracy': '1e-29',
                          'residual_tol': None,
                          'parameters': {'amplitude_over_pi': ['1/3', '1/2', '2/3']},
                          'keys': ['T/2pi,a=1/3pi', 'T/2pi,a=1/2pi', 'T/2pi,a=2/3pi'],
                          'published': [['T/2pi,a=1/2pi', '1.180340599', 'rounded']]},
 'stochastic-gbm': {'class': 'stochastic ODE',
                    'dimension': 0,
                    'rtol': '1e-45',
                    'accuracy': '1e-29',
                    'residual_tol': None,
                    'parameters': {'x0': '1',
                                   'mu': '0.1',
                                   'sigma': '0.5',
                                   'T': '1',
                                   'N': [4, 16, 64]},
                    'keys': ['E X_T',
                             'E X_T^2',
                             'EM E X_N,N=4',
                             'EM E X_N^2,N=4',
                             'EM E X_N,N=16',
                             'EM E X_N^2,N=16',
                             'EM E X_N,N=64',
                             'EM E X_N^2,N=64'],
                    'published': []},
 'stochastic-ou': {'class': 'stochastic ODE',
                   'dimension': 0,
                   'rtol': '1e-45',
                   'accuracy': '1e-29',
                   'residual_tol': None,
                   'parameters': {'x0': '1',
                                  'theta': '2',
                                  'm': '0.5',
                                  'sigma': '0.3',
                                  't': ['0.1', '1']},
                   'keys': ['mean,t=0.1', 'var,t=0.1', 'mean,t=1', 'var,t=1'],
                   'published': []},
 'elliptic-manufactured-2d': {'class': 'elliptic',
                              'dimension': 2,
                              'rtol': '1e-30',
                              'accuracy': '1e-29',
                              'residual_tol': None,
                              'parameters': {'K': [['2', '0.5'], ['0.5', '1']],
                                             'b': ['1', '-0.5'],
                                             'c': '1',
                                             'u': 'sin(pi x) sin(2 pi y)',
                                             'points': [['0.3', '0.7'],
                                                        ['0.5', '0.25'],
                                                        ['0.9', '0.1']]},
                              'keys': ['f(0.3,0.7)', 'f(0.5,0.25)', 'f(0.9,0.1)'],
                              'published': []},
 'elliptic-manufactured-3d': {'class': 'elliptic',
                              'dimension': 3,
                              'rtol': '1e-30',
                              'accuracy': '1e-29',
                              'residual_tol': None,
                              'parameters': {'u': 'sin(pi x) sin(2 pi y) sin(3 pi z)',
                                             'points': [['0.3', '0.7', '0.2'],
                                                        ['0.5', '0.125', '0.9']]},
                              'keys': ['f(0.3,0.7,0.2)', 'f(0.5,0.125,0.9)'],
                              'published': []},
 'elliptic-torsion': {'class': 'elliptic',
                      'dimension': 2,
                      'rtol': '1e-50',
                      'accuracy': '1e-29',
                      'residual_tol': '1e-30',
                      'parameters': {'source': '1',
                                     'points': [['0.25', '0.5'], ['0.2', '0.6'], ['0.1', '0.3']]},
                      'keys': ['u(0.25,0.5)', 'u(0.2,0.6)', 'u(0.1,0.3)'],
                      'published': []},
 'parabolic-heat': {'class': 'parabolic',
                    'dimension': 3,
                    'rtol': '1e-45',
                    'accuracy': '1e-29',
                    'residual_tol': None,
                    'parameters': {'u0': '1',
                                   't': ['0.001', '0.01', '0.1'],
                                   'x': ['0.1', '0.5'],
                                   'product_dimensions': [2, 3]},
                    'keys': ['u1(0.1,t=0.001)',
                             'u1(0.5,t=0.001)',
                             'u2(centre,t=0.001)',
                             'u3(centre,t=0.001)',
                             'u1(0.1,t=0.01)',
                             'u1(0.5,t=0.01)',
                             'u2(centre,t=0.01)',
                             'u3(centre,t=0.01)',
                             'u1(0.1,t=0.1)',
                             'u1(0.5,t=0.1)',
                             'u2(centre,t=0.1)',
                             'u3(centre,t=0.1)'],
                    'published': []},
 'hyperbolic-burgers': {'class': 'hyperbolic',
                        'dimension': 1,
                        'rtol': '1e-50',
                        'accuracy': '1e-29',
                        'residual_tol': None,
                        'parameters': {'u0': 'sin x', 't': '0.5', 'x': ['0.5', '1', '2', '3']},
                        'keys': ['u(0.5,t=0.5)', 'u(1,t=0.5)', 'u(2,t=0.5)', 'u(3,t=0.5)'],
                        'published': []},
 'hyperbolic-sod': {'class': 'hyperbolic',
                    'dimension': 1,
                    'rtol': '1e-50',
                    'accuracy': '1e-29',
                    'residual_tol': '1e-30',
                    'parameters': {'gamma': '1.4',
                                   'left': ['1', '0', '1'],
                                   'right': ['0.125', '0', '0.1'],
                                   'fan_x_over_t': ['-1', '-0.5']},
                    'keys': ['p*',
                             'u*',
                             'rho*L',
                             'rho*R',
                             'shock speed',
                             'rho(x/t=-1)',
                             'u(x/t=-1)',
                             'p(x/t=-1)',
                             'rho(x/t=-0.5)',
                             'u(x/t=-0.5)',
                             'p(x/t=-0.5)'],
                    'published': [['p*', '0.30313', 'rounded'],
                                  ['u*', '0.92745', 'rounded'],
                                  ['rho*L', '0.42632', 'rounded'],
                                  ['rho*R', '0.26557', 'rounded']]},
 'radiation-slab': {'class': 'radiation',
                    'dimension': 1,
                    'rtol': '1e-45',
                    'accuracy': '1e-29',
                    'residual_tol': None,
                    'parameters': {'tau': ['0.1', '1', '5']},
                    'keys': ['T(tau=0.1)', 'T(tau=1)', 'T(tau=5)'],
                    'published': []},
 'radiation-h-function': {'class': 'radiation',
                          'dimension': 1,
                          'rtol': '1e-12',
                          'accuracy': '1e-12',
                          'residual_tol': None,
                          'parameters': {'albedo': ['0.9', '1'],
                                         'mu': ['0.5', '1'],
                                         'digits': 30,
                                         'nystrom_level': 4},
                          'keys': ['H(0.5),c=0.9',
                                   'H(1),c=0.9',
                                   'alpha0,c=0.9',
                                   'alpha0-closed,c=0.9',
                                   'H(0.5),c=1',
                                   'H(1),c=1',
                                   'alpha0,c=1',
                                   'alpha0-closed,c=1'],
                          'published': [['H(1),c=1', '2.90781', 'rounded']]},
 'radiation-milne': {'class': 'radiation',
                     'dimension': 1,
                     'rtol': '1e-20',
                     'accuracy': '1e-20',
                     'residual_tol': None,
                     'parameters': {'digits': 30, 'nystrom_level': 4},
                     'keys': ['q(inf)', 'alpha1'],
                     'published': [['q(inf)', '0.7104460896', 'rounded']]},
 'gas-bgk-relaxation': {'class': 'gas kinetics',
                        'dimension': 1,
                        'rtol': '1e-40',
                        'accuracy': '1e-29',
                        'residual_tol': None,
                        'parameters': {'tau': '1',
                                       'weights': ['0.5', '0.5'],
                                       'means': ['-1', '2'],
                                       'variances': ['1', '0.25'],
                                       't': ['0.5', '2'],
                                       'orders': [2, 3, 4],
                                       'v': ['-1', '0', '2']},
                        'keys': ['temperature',
                                 'moment2,t=0.5',
                                 'moment3,t=0.5',
                                 'moment4,t=0.5',
                                 'f(t=0.5,v=-1)',
                                 'f(t=0.5,v=0)',
                                 'f(t=0.5,v=2)',
                                 'moment2,t=2',
                                 'moment3,t=2',
                                 'moment4,t=2',
                                 'f(t=2,v=-1)',
                                 'f(t=2,v=0)',
                                 'f(t=2,v=2)'],
                        'published': []},
 'plasma-landau': {'class': 'plasma',
                   'dimension': 1,
                   'rtol': '1e-30',
                   'accuracy': '1e-29',
                   'residual_tol': '1e-30',
                   'parameters': {'k': ['0.3', '0.4', '0.5'],
                                  'guesses': [['1.16', '-0.013'],
                                              ['1.29', '-0.066'],
                                              ['1.42', '-0.15']],
                                  'cross_digits': 45},
                   'keys': ['omega_r,k=0.3',
                            'gamma,k=0.3',
                            'omega_r,k=0.4',
                            'gamma,k=0.4',
                            'omega_r,k=0.5',
                            'gamma,k=0.5'],
                   'published': [['omega_r,k=0.5', '1.4156', 'truncated'],
                                 ['gamma,k=0.5', '-0.1533', 'truncated']]},
 'plasma-two-stream': {'class': 'plasma',
                       'dimension': 1,
                       'rtol': '1e-50',
                       'accuracy': '1e-29',
                       'residual_tol': None,
                       'parameters': {'beam_velocity': '1', 'k_squared': ['0.09', '0.25', '0.375']},
                       'keys': ['gamma,k^2=0.09', 'gamma,k^2=0.25', 'gamma,k^2=0.375', 'gamma max'],
                       'published': []}}


# ------------------------------------------------------------------ table

def fmt(x: D) -> str:
    return f"{x:.{STORED_DIGITS - 1}e}"


def relative_difference(a: D, b: D) -> D:
    scale = max(abs(a), abs(b))
    return abs(a - b) / scale if scale else D(0)


def bound(x: D) -> str:
    """An upper bound of x with one significant digit (0 for 0)."""
    if x == 0:
        return "0"
    return f"{x.quantize(D(1).scaleb(x.adjusted()), rounding=decimal.ROUND_CEILING):.0e}"


def generate() -> dict[str, Any]:
    """The reference table: every entry with its parameters, values, binary64
    values (the nearest doubles), agreements, residuals and published figures."""
    out: dict[str, Any] = {
        "comment": "Generated by reference_e.py (CTX-REF-E); edited only by reopening CTX-REF-E.",
        "source": "docs/PLAN.md#33-capability-scope",
        "working_digits": PREC, "stored_digits": STORED_DIGITS, "classes": list(CLASSES),
        "entries": []}
    for eid, spec in ENTRIES.items():
        values, cross, residuals = spec["function"](PARAMETERS[eid])
        if values.keys() != cross.keys():
            raise ValueError(f"{eid}: method and cross-check give different keys")
        working = max(relative_difference(values[k], cross[k]) for k in values)
        stored = max(relative_difference(D(fmt(values[k])), cross[k]) for k in values)
        doc = " ".join((spec["function"].__doc__ or "").split())
        out["entries"].append({
            "id": eid, **{f: spec[f] for f in FIELDS},
            "problem_and_methods": doc, "parameters": PARAMETERS[eid],
            "agreement": bound(working), "stored_agreement": bound(stored),
            "residual": bound(max(abs(r) for r in residuals.values())) if residuals else None,
            "residuals": {k: bound(abs(r)) for k, r in residuals.items()},
            "values": {k: fmt(v) for k, v in values.items()},
            "binary64": {k: float(D(fmt(v))) for k, v in values.items()},
            "published": [{"key": k, "digits": dgt, "rule": rule, "source": src}
                          for k, dgt, rule, src in spec["published"]]})
    return out


# ------------------------------------------------------------------ checks

def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def directory_digest() -> str:
    """The repository tool's digest of this directory of plain files: SHA-256
    of the sorted lines 'benchmarks/references/extended/<name>\\0<sha256>\\n'
    (docs/OS.md: a directory hashes to its sorted path\\0digest lines; the
    recorded digest test compares it with tools/imce-os)."""
    lines = "".join(f"{REL}/{p.name}\0{sha256(p)}\n" for p in sorted(HERE.iterdir(), key=lambda p: p.name))
    return hashlib.sha256(lines.encode("utf-8")).hexdigest()


def sig_round(value: D, stated: str) -> bool:
    """Whether value rounds (half even) to the stated digits."""
    want = D(stated)
    digits = len(want.as_tuple().digits)
    exp = want.adjusted() - digits + 1
    return value.quantize(D(1).scaleb(exp), rounding=decimal.ROUND_HALF_EVEN) == want


def reproduces(value: D, pub: dict[str, str]) -> bool:
    """A published figure is reproduced: the value rounds (half even) to its
    digits ("rounded") or truncates toward zero to them ("truncated")."""
    want = D(pub["digits"])
    if pub["rule"] == "rounded":
        return sig_round(value, pub["digits"])
    if pub["rule"] == "truncated":
        exp = want.adjusted() - len(want.as_tuple().digits) + 1
        return value.quantize(D(1).scaleb(exp), rounding=decimal.ROUND_DOWN) == want
    return False


def strict_equal(a: Any, b: Any) -> bool:
    """Equality that also requires equal JSON types (1 != 1.0 != True)."""
    if type(a) is not type(b):
        return False
    if isinstance(a, dict):
        return list(a) == list(b) and all(strict_equal(a[k], b[k]) for k in a)
    if isinstance(a, list):
        return len(a) == len(b) and all(strict_equal(x, y) for x, y in zip(a, b))
    return a == b


# Published constants that check the primitives the method and the
# cross-check of an entry share (pi, sin/cos, erf, Bessel J, Euler's
# constant), so a defect common to both cannot pass unseen.
PRIMITIVES = (
    ("pi", "3.1415926535897932384626433832795028841971693993751058",
     "OEIS A000796 (decimal expansion of pi)"),
    ("euler_gamma", "0.57721566490153286060651209008240243104215933593992",
     "OEIS A001620 (decimal expansion of Euler's constant)"),
    ("erf(1)", "0.8427007929", "Abramowitz and Stegun, table 7.1"),
    ("J0(1)", "0.7651976866", "Abramowitz and Stegun, table 9.1"),
    ("J1(1)", "0.4400505857", "Abramowitz and Stegun, table 9.1"),
)


def primitive_values() -> dict[str, D]:
    return {"pi": pi(), "euler_gamma": euler_gamma(), "erf(1)": erf(D(1)),
            "J0(1)": bessel_j(0, D(1)), "J1(1)": bessel_j(1, D(1))}


def interface_facts(stored: dict[str, Any]) -> dict[str, Any]:
    """The facts research/interfaces/ref-E.json states."""
    return {
        "context": "CTX-REF-E",
        "path": REL,
        "sha256": directory_digest(),
        "digest_rule": f"tools/imce-os directory hash of {REL}: SHA-256 of the sorted "
                       "'path\\0sha256\\n' lines of its files",
        "files": {p.name: sha256(p) for p in sorted(HERE.iterdir(), key=lambda p: p.name)},
        "check_command": f"python3 -I -B {REL}/reference_e.py --interface research/interfaces/ref-E.json",
        "mutation_test_command": f"python3 -I -B {REL}/mutation_test.py",
        "independent_of": "IMCE C++ code; Python standard library only",
        "accuracy_scope": "accuracy is relative, of the stored 30-digit decimal values; "
                          "binary64 values are their nearest doubles",
        "classes": {c: [e["id"] for e in stored["entries"] if e["class"] == c] for c in CLASSES},
        "entries": {e["id"]: {"class": e["class"], "dimension": e["dimension"],
                              "accuracy": e["accuracy"], "binary64": e["binary64"]}
                    for e in stored["entries"]},
    }


def check(interface: Path | None = None) -> list[dict[str, Any]]:
    """Every check; each result names the acceptance item A1."""
    results: list[dict[str, Any]] = []

    def record(cid: str, ok: bool, detail: Any) -> None:
        results.append({"id": cid, "acceptance": "A1", "pass": bool(ok), "detail": detail})

    computed = primitive_values()
    prim_bad = [name for name, digits, _ in PRIMITIVES if not sig_round(computed[name], digits)]
    s6, c6 = sin_cos(pi() / 6)
    s100, c100 = sin_cos(D(100))
    identities = {"sin(pi/6) - 1/2": abs(s6 - D("0.5")),
                  "cos(pi/6)^2 - 3/4": abs(c6 * c6 - D("0.75")),
                  "sin(100)^2 + cos(100)^2 - 1": abs(s100 * s100 + c100 * c100 - 1)}
    prim_bad += [k for k, v in identities.items() if v > D("1e-55")]
    record("primitives", not prim_bad,
           {"failing": prim_bad,
            "constants": [{"name": n, "digits": d, "source": src} for n, d, src in PRIMITIVES],
            "identities": {k: bound(v) for k, v in identities.items()}})

    fresh = generate()
    for entry in fresh["entries"]:
        rtol, acc = D(entry["rtol"]), D(entry["accuracy"])
        ok = (D(entry["agreement"]) <= rtol <= acc and D(entry["stored_agreement"]) <= acc
              and acc >= D(10) ** (1 - STORED_DIGITS))
        if entry["residual_tol"] is not None or entry["residual"] is not None:
            ok = ok and entry["residual"] is not None and entry["residual_tol"] is not None \
                and D(entry["residual"]) <= D(entry["residual_tol"])
        record(f"cross-check:{entry['id']}", ok,
               {k: entry[k] for k in ("agreement", "rtol", "stored_agreement", "accuracy",
                                      "residual", "residual_tol")})
        for pub in entry["published"]:
            value = D(entry["values"][pub["key"]])
            record(f"published:{entry['id']}:{pub['key']}", reproduces(value, pub),
                   {"value": entry["values"][pub["key"]], "digits": pub["digits"],
                    "rule": pub["rule"], "source": pub["source"]})

    inventory_bad = []
    ids = [e["id"] for e in fresh["entries"]]
    if ids != list(SPEC):
        inventory_bad.append(f"entries {ids} != {list(SPEC)}")
    for entry in fresh["entries"]:
        want = SPEC.get(entry["id"])
        if want is None:
            continue
        got = {**{f: entry[f] for f in FIELDS}, "parameters": entry["parameters"],
               "keys": list(entry["values"]),
               "published": [[p["key"], p["digits"], p["rule"]] for p in entry["published"]]}
        inventory_bad += [f"{entry['id']}: {f}" for f in sorted(set(got) | set(want))
                          if f not in got or f not in want or not strict_equal(got[f], want[f])]
    record("inventory", not inventory_bad, inventory_bad or f"{len(ids)} entries as specified")
    covered = {c: [e["id"] for e in fresh["entries"] if e["class"] == c] for c in CLASSES}
    record("classes", all(covered.values()) and
           {e["class"] for e in fresh["entries"]} == set(CLASSES), covered)
    dims = sorted({e["dimension"] for e in fresh["entries"]})
    record("dimensions", {1, 2, 3} <= set(dims), dims)

    want_bytes = (dump(fresh) + "\n").encode("utf-8")
    stored_bytes = EXPECTED.read_bytes()
    record("expected", stored_bytes == want_bytes,
           "byte-equal to a fresh generation" if stored_bytes == want_bytes
           else "differs from a fresh generation")
    stored = json.loads(stored_bytes.decode("utf-8"))

    canonical = "".join(f"{sha256(HERE / n)}  {n}\n" for n in PINNED).encode("utf-8")
    sums_bytes = SUMS.read_bytes()
    sums_bad = [] if sums_bytes == canonical else [
        "SHA256SUMS differs from the three lines '<sha256>  <name>' of the pinned files"]
    record("sha256sums", not sums_bad, sums_bad or "byte-equal to the canonical manifest")
    listing = sorted(HERE.iterdir(), key=lambda p: p.name)
    names = [p.name for p in listing]
    plain = all(p.is_file() and not p.is_symlink() and not p.stat().st_mode & 0o111
                for p in listing)
    record("directory", names == sorted(PINNED + ("SHA256SUMS",)) and plain,
           {"files": names, "plain non-executable files": plain})

    if interface is not None:
        try:
            iface = json.loads(interface.read_bytes().decode("utf-8"))
            want = interface_facts(stored)
            bad = [k for k in sorted(set(iface) | set(want))
                   if k not in iface or k not in want or not strict_equal(iface[k], want[k])]
        except (OSError, ValueError) as error:
            bad = [f"unreadable: {error}"]
        record("interface", not bad, bad or "equal to the facts of the frozen files")
    return results


def dump(value: Any) -> str:
    return json.dumps(value, indent=1, ensure_ascii=False, allow_nan=False)


def main(argv: list[str] | None = None) -> int:
    """Command-line entry: check by default, regenerate with --write."""
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--write", action="store_true",
                        help="regenerate expected.json and SHA256SUMS")
    parser.add_argument("--interface", type=Path,
                        help="also check this interface file (research/interfaces/ref-E.json)")
    parser.add_argument("--print-interface", action="store_true",
                        help="print the interface facts")
    parser.add_argument("--print-spec", action="store_true",
                        help="print the inventory of the generated table (for SPEC)")
    args = parser.parse_args(argv)
    if args.write:
        EXPECTED.write_bytes((dump(generate()) + "\n").encode("utf-8"))
        SUMS.write_bytes("".join(f"{sha256(HERE / n)}  {n}\n" for n in PINNED).encode("utf-8"))
        print("wrote expected.json and SHA256SUMS; run without --write to check")
        return 0
    if args.print_interface:
        stored = json.loads(EXPECTED.read_bytes().decode("utf-8"))
        print(json.dumps(interface_facts(stored), indent=2, ensure_ascii=False))
        return 0
    if args.print_spec:
        table = generate()
        print(repr({e["id"]: {**{f: e[f] for f in FIELDS}, "parameters": e["parameters"],
                              "keys": list(e["values"]),
                              "published": [[p["key"], p["digits"], p["rule"]]
                                            for p in e["published"]]}
                    for e in table["entries"]}))
        return 0
    try:
        results = check(args.interface)
    except Exception as error:  # a malformed frozen file or a failing computation must fail
        results = [{"id": "check-raised", "acceptance": "A1", "pass": False, "detail": repr(error)}]
    failed = [r["id"] for r in results if not r["pass"]]
    report = {"script": f"{REL}/reference_e.py", "python": sys.version.split()[0],
              "checks": results, "failed": failed, "verdict": "fail" if failed else "pass"}
    print(json.dumps(report, indent=1, allow_nan=False))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
