# SPDX-License-Identifier: Apache-2.0
"""The exact breakdown cases of tests/breakdown_test.cc (CTX-K-KRYLOV).

    python3 -I breakdown_cases.py

Runs the recurrences of BiCGSTAB, BiCGSTAB(2), CGS and TFQMR, as
include/imce/kernels/algebra/krylov.h states them, on M_L A y = M_L b from
y = 0 (standard library only, no IMCE code), for each case of the test, and
checks:

  * the method stops at the breakdown the test expects (the quantity it
    divides by is exactly 0), at the step given;
  * the rational recurrence quantities, computed in exact rational
    arithmetic: the vectors and coefficients of BiCGSTAB, BiCGSTAB(2) and
    CGS (r, rhat, p, u, q, v, t, s, y, the BiCGSTAB(2) arrays and every
    rho, sigma, alpha, beta, omega, tau_ij, sigma_j and gamma), and of
    TFQMR the ones that decide its breakdowns (u, v, w, A u, rho, sigma,
    alpha, beta), each with every product and every partial sum, in any
    order, of the inner products, the matrix-vector products M_L (A x)
    and the vector updates that form it, are dyadic rationals whose
    numerator and denominator are below 2^20, so float and double compute
    them exactly. Not covered, and not exact: the Euclidean norms (square
    roots) of the start and of the recursive residuals and the cycle
    targets they give, which decide no breakdown in these cases; and the
    quasi-minimal-residual part of TFQMR (theta, tau, eta, d and its
    iterate), computed in 50-digit decimal arithmetic;
  * the iterate y = x there (the solve starts from x = 0 without a right
    preconditioner) equals the one written in CASES, which
    breakdown_test.cc expects: exactly for BiCGSTAB, BiCGSTAB(2) and CGS,
    and within 1e-40 for TFQMR, whose iterates are (2/3, -1/3) and
    (-1/4, 7/6) to that accuracy;
  * the true residual b - A x of the iterate there is not 0 (so the solve
    reports the breakdown, not convergence), except for the case "judged",
    where its squared norm is 1/8 and every recursive residual norm checked
    before it is above the cycle target for the threshold 3/8, so only the
    true-residual judgement reports convergence (and 1/4 < sqrt(1/8)
    reports the breakdown).

The cases were found by a search over small integer matrices with these
recurrences. Exit status 0 when every check holds, 1 otherwise.
"""
from decimal import Decimal as D, getcontext
from fractions import Fraction as F
import sys

getcontext().prec = 50


def dec(q):
    """A Fraction as a 50-digit Decimal."""
    return D(q.numerator) / D(q.denominator)


class NotExact(Exception):
    """A value that float would round."""


def exact(*values):
    for v in values:
        if isinstance(v, list):
            exact(*v)
            continue
        d = v.denominator
        if d & (d - 1) or abs(v.numerator) >= 1 << 20 or d >= 1 << 20:
            raise NotExact(v)


CHECK = [False]  # set while a method runs: check every intermediate


def summed(terms):
    """The sum of `terms`; while checking, every partial sum in any order
    (every sum of a subset; the cases have at most 3 terms) is checked."""
    if CHECK[0]:
        exact(*terms)
        k = len(terms)
        for mask in range(1, 1 << k):
            exact(sum((terms[i] for i in range(k) if mask >> i & 1), F(0)))
    return sum(terms, F(0))


def mv(a, x):
    return [summed([a[i][j] * x[j] for j in range(len(x))])
            for i in range(len(x))]


def bmv(b_op, x):
    """M_L A x as krylov.h forms it: A x, then the diagonal M_L applied."""
    a, d = b_op
    ax = mv(a, x)
    return [summed([d[i] * ax[i]]) for i in range(len(x))]


def dot(a, b):
    return summed([x * y for x, y in zip(a, b)])


def axpy(a, x, y):
    return [summed([a * xi, yi]) for xi, yi in zip(x, y)]


def scale(a, x):
    return [summed([a * e]) for e in x]


def bicgstab(b_op, c):
    """Returns (kind, step, y, recursive squared norms)."""
    n = len(c)
    r = c[:]
    rh = r[:]
    y = [F(0)] * n
    p = [F(0)] * n
    v = p[:]
    rp = al = om = F(1)
    norms = []
    for k in range(6):
        rho = dot(rh, r)
        exact(rho)
        if rho == 0:
            return "biorthogonality", k, y, norms
        beta = (rho / rp) * (al / om)
        exact(rho / rp, al / om, beta)
        p = axpy(1, r, scale(beta, axpy(-om, v, p)))
        v = bmv(b_op, p)
        sg = dot(rh, v)
        exact(p, v, sg)
        if sg == 0:
            return "pivot", k, y, norms
        al = rho / sg
        r = axpy(-al, v, r)
        y = axpy(al, p, y)
        exact(al, r, y)
        norms.append(dot(r, r))
        t = bmv(b_op, r)
        tt, ts = dot(t, t), dot(t, r)
        exact(t, tt, ts)
        if tt == 0 or ts == 0:
            return "stabilisation", k, y, norms
        om = ts / tt
        y = axpy(om, r, y)
        r = axpy(-om, t, r)
        exact(om, y, r)
        norms.append(dot(r, r))
        rp = rho
    return None, 6, y, norms


def cgs(b_op, c):
    n = len(c)
    r = c[:]
    rh = r[:]
    y = [F(0)] * n
    p = y[:]
    q = y[:]
    rp = None
    for k in range(6):
        rho = dot(rh, r)
        exact(rho)
        if rho == 0:
            return "biorthogonality", k, y
        beta = F(0) if rp is None else rho / rp
        u = axpy(beta, q, r)
        p = axpy(1, u, scale(beta, axpy(1, q, scale(beta, p))))
        v = bmv(b_op, p)
        sg = dot(rh, v)
        exact(beta, u, p, v, sg)
        if sg == 0:
            return "pivot", k, y
        al = rho / sg
        q = axpy(-al, v, u)
        u = axpy(1, q, u)
        y = axpy(al, u, y)
        r = axpy(-al, bmv(b_op, u), r)
        exact(al, q, u, y, r)
        rp = rho
    return None, 6, y


def tfqmr(b_op, c):
    """The u, v, w and rho recurrences, which decide the breakdowns, exactly;
    and the quasi-minimal-residual part (theta, tau, eta, d and the iterate
    y), which needs square roots and does not enter them, in 50-digit
    decimal arithmetic. Returns (kind, half step, y as Decimals)."""
    n = len(c)
    w = c[:]
    rh = c[:]
    u = c[:]
    au = bmv(b_op, u)
    v = au[:]
    rho = dot(rh, w)
    al = None
    exact(au, rho)
    tau = dec(dot(c, c)).sqrt()
    theta = eta = D(0)
    d = [D(0)] * n
    y = [D(0)] * n
    for m in range(12):
        if m % 2 == 0:
            sg = dot(v, rh)
            exact(sg)
            if sg == 0:
                return "pivot", m, y
            al = rho / sg
            un = axpy(-al, v, u)
            exact(al, un)
        w = axpy(-al, au, w)
        exact(w)
        # The common part of half step m (krylov.h, TfqmrState::Common).
        scale_d = theta * theta / dec(al) * eta
        d = [dec(ui) + scale_d * di for ui, di in zip(u, d)]
        theta = dec(dot(w, w)).sqrt() / tau
        cm = 1 / (1 + theta * theta).sqrt()
        tau = tau * theta * cm
        eta = cm * cm * dec(al)
        y = [yi + eta * di for yi, di in zip(y, d)]
        if m % 2 == 0:
            u = un
            au = bmv(b_op, u)
            exact(au)
        else:
            rn = dot(w, rh)
            exact(rn)
            if rn == 0:
                return "biorthogonality", m, y
            beta = rn / rho
            rho = rn
            auo = au
            u = axpy(1, w, scale(beta, u))
            au = bmv(b_op, u)
            v = axpy(1, au, scale(beta, axpy(1, auo, scale(beta, v))))
            exact(beta, u, au, v)
    return None, 12, y


def bicgstab_l(b_op, c, l=2):
    n = len(c)
    rr = [c[:]] + [[F(0)] * n for _ in range(l)]
    uu = [[F(0)] * n for _ in range(l + 1)]
    rh = c[:]
    y = [F(0)] * n
    rho0, al, om = F(1), F(0), F(1)
    for k in range(4):
        rho0 = -om * rho0
        exact(rho0)
        for j in range(l):
            rho1 = dot(rh, rr[j])
            exact(rho1)
            if rho0 == 0:
                return "biorthogonality", (k, j), y
            beta = al * (rho1 / rho0)
            exact(rho1 / rho0, beta)
            rho0 = rho1
            for i in range(j + 1):
                uu[i] = axpy(1, rr[i], scale(-beta, uu[i]))
            uu[j + 1] = bmv(b_op, uu[j])
            g = dot(uu[j + 1], rh)
            exact(uu, g)
            if g == 0:
                return "pivot", (k, j), y
            al = rho0 / g
            for i in range(j + 1):
                rr[i] = axpy(-al, uu[i + 1], rr[i])
            rr[j + 1] = bmv(b_op, rr[j])
            y = axpy(al, uu[0], y)
            exact(al, rr, y)
        tau, sig, gp = {}, {}, {}
        for j in range(1, l + 1):
            for i in range(1, j):
                tau[i, j] = dot(rr[j], rr[i]) / sig[i]
                rr[j] = axpy(-tau[i, j], rr[i], rr[j])
                exact(tau[i, j], rr[j])
            s, d0 = dot(rr[j], rr[j]), dot(rr[0], rr[j])
            exact(s, d0)
            if s == 0:
                return "stabilisation", (k, j), y
            sig[j] = s
            gp[j] = d0 / s
            exact(gp[j])
        g = {l: gp[l]}
        om = g[l]
        for j in range(l - 1, 0, -1):
            g[j] = summed([gp[j]] + [-(tau[j, i] * g[i])
                                     for i in range(j + 1, l + 1)])
        gpp = {j: summed([g[j + 1]] + [tau[j, i] * g[i + 1]
                                       for i in range(j + 1, l)])
               for j in range(1, l)}
        y = axpy(g[1], rr[0], y)
        rr[0] = axpy(-gp[l], rr[l], rr[0])
        uu[0] = axpy(-g[l], uu[l], uu[0])
        for j in range(1, l):
            uu[0] = axpy(-g[j], uu[j], uu[0])
            y = axpy(gpp[j], rr[j], y)
            rr[0] = axpy(-gp[j], rr[j], rr[0])
        exact(list(g.values()), list(gpp.values()), y, rr[0], uu[0])
        if om == 0:
            return "stabilisation-omega", (k, None), y
    return None, None, y


def fr(rows):
    return [[F(e) for e in row] for row in rows]


# (name, method, A, b, diagonal of M_L or None, expected kind, step, the
# iterate y = x there, derived here and written into breakdown_test.cc)
CASES = [
    ("later pivot", "bicgstab", [[-2, -2], [-2, -2]], [-2, 0], None,
     "pivot", 1,
     [1, F(-1, 2)]),
    ("later pivot", "cgs", [[-2, -2], [-2, -2]], [-2, 0], None, "pivot", 1,
     [1, -1]),
    ("later pivot", "tfqmr", [[-2, -2], [-2, -2]], [-2, 0], None, "pivot", 2,
     [F(2, 3), F(-1, 3)]),
    ("later pivot", "bicgstab_l", [[-2, 0, 2], [2, 0, -2], [-1, -2, -1]],
     [1, 0, 0], None, "pivot", (1, 0),
     [F(-3, 4), F(5, 8), F(-1, 2)]),
    ("rhat^T r = 0", "bicgstab", [[1, 2, 0], [2, 1, 2], [1, -2, 1]],
     [0, -1, 0], None, "biorthogonality", 1,
     [2, -1, -2]),
    ("rhat^T r = 0", "cgs", [[-2, -2], [0, -1]], [-1, -2], None,
     "biorthogonality", 1,
     [F(-1, 2), F(3, 2)]),
    ("rhat^T r = 0", "tfqmr", [[-2, -2], [0, -1]], [-1, -2], None,
     "biorthogonality", 1,
     [F(-1, 4), F(7, 6)]),
    ("rhat^T r = 0", "bicgstab_l", [[-1, -2, 2], [-1, -2, 2], [-1, 2, 2]],
     [1, 0, 0], None, "biorthogonality", (1, 0),
     [-1, F(-1, 8), F(-3, 8)]),
    ("t^T s = 0", "bicgstab", [[-2, -2], [-2, 0]], [-2, 0], None,
     "stabilisation", 0,
     [1, 0]),
    ("sigma_j = 0", "bicgstab_l", [[0, -1, 1], [0, 1, -1], [1, 2, -2]],
     [0, 2, -2], None, "stabilisation", (0, 1),
     [-4, 6, 6]),
    ("omega = 0", "bicgstab_l", [[1, -1, -2], [2, 0, -2], [2, -1, -1]],
     [-1, -1, 0], None, "stabilisation-omega", (0, None),
     [1, 1, 1]),
    ("judged", "bicgstab", [[-2, 2, 1], [2, 2, 0], [0, -2, 2]], [0, 0, -1],
     [4, 4, F(1, 2)], "biorthogonality", 1,
     [F(-1, 8), 0, F(-1, 2)]),
]


def main():
    failures = 0
    for name, method, a, b, ml, kind, step, iterate in CASES:
        a, b = fr(a), [F(e) for e in b]
        d = [F(1)] * len(b) if ml is None else [F(e) for e in ml]
        b_op = (a, d)
        c = [d[i] * b[i] for i in range(len(b))]
        exact(c)
        norms = []
        y = None
        CHECK[0] = True
        try:
            if method == "bicgstab":
                got, at, y, norms = bicgstab(b_op, c)
            elif method == "cgs":
                got, at, y = cgs(b_op, c)
            elif method == "tfqmr":
                got, at, y = tfqmr(b_op, c)
            else:
                got, at, y = bicgstab_l(b_op, c)
        except NotExact as e:
            print(f"FAIL {name} {method}: {e} is not exact in float")
            failures += 1
            continue
        finally:
            CHECK[0] = False
        ok = got == kind and at == step
        print(f"     iterate {[str(e) for e in y]}")
        expected = [F(e) for e in iterate]
        if method == "tfqmr":
            ok = ok and all(abs(yi - dec(e)) < D("1e-40")
                            for yi, e in zip(y, expected))
        else:
            ok = ok and y == expected
        if method == "tfqmr":
            r = [dec(bi) - sum(dec(a[i][j]) * y[j] for j in range(len(y)))
                 for i, bi in enumerate(b)]
            ok = ok and sum(e * e for e in r) > 0
        elif y is not None:
            r = axpy(-1, mv(a, y), b)
            rr = dot(r, r)
            if name == "judged":
                c2 = dot(c, c)
                b2 = dot(b, b)
                theta2 = F(9, 64)
                target2 = theta2 / b2 * c2
                ok = ok and rr == F(1, 8) and F(1, 16) < rr <= theta2 and all(
                    n2 > target2 for n2 in norms)
            else:
                ok = ok and rr != 0
        print(("ok  " if ok else "FAIL") + f" {name} {method}: {got} at {at}")
        failures += 0 if ok else 1
    print(f"{len(CASES) - failures} of {len(CASES)} cases hold")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
