#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Writes ../reference_rules.h, the reference nodes and weights of
kernels.quadrature.rules (acceptance A2 of CTX-K-QUAD-2).

Every value is computed here from the definitions, independently of the C++
code under test and by other routes than it takes:

- Gauss-Jacobi, Gauss-Hermite and Gauss-Laguerre: the monic three-term
  recurrence with exact rational coefficients (fractions.Fraction), its zeros
  found by bisection in decimal.Decimal at 70 digits inside the brackets
  that the zeros of the previous polynomial give (interlacing), and the
  Christoffel weights mu_0 / sum_k p_k(x)^2 / (beta_1 ... beta_k) with the
  exact zeroth moment (half-integer and integer parameters only, so mu_0 is
  a rational multiple of 1 or pi). The C++ code instead finds the eigenvalues
  of the Jacobi matrix in double precision and polishes them by Newton's
  method.
- Gauss-Lobatto and Gauss-Radau (Legendre weight): the nodes are the zeros of
  P'_{n-1} and of (P_{n-1} + P_n) / (1 + x), polynomials built with exact
  rational coefficients, and the weights solve the moment equations
  sum_j w_j x_j^k = int_{-1}^{1} x^k dx (k < n) in 70-digit arithmetic. The
  C++ code takes the nodes from a Gauss-Jacobi rule and the weights from
  closed formulas.
- Closed Newton-Cotes: the weights int_{-1}^{1} l_j(t) dt of the Lagrange
  basis, exactly as fractions.
- Clenshaw-Curtis: the moment equations in 70-digit arithmetic at the nodes
  cos(j pi / N) (the cosine by its series); the C++ code uses the explicit
  cosine sum.
- Gauss-Kronrod: the Stieltjes polynomial E_{n+1}, exactly as a fraction
  polynomial in the monomial basis from the conditions
  int P_n E x^j dx = 0 (j <= n), its zeros by bisection between the Gauss
  nodes, and the weights from the moment equations of all 2n + 1 nodes in
  70-digit arithmetic. The C++ code works in the Legendre basis in double
  precision.
  The embedded Gauss rule of each pair: the same Gauss nodes (zeros of P_n
  by bisection) with weights from their own moment equations.
- Composite rules, built here from the definitions in product_rules.h,
  simplex_rules.h and sphere_rules.h with this script's own 70-digit
  one-dimensional rules: Smolyak rules (d = 2, level 3; d = 3, level 2) by
  the combination formula over Gauss-Legendre rules (the jacobi() route
  above), coinciding points merged by comparing coordinates to 50 digits
  and merged weights below 1e-50 in magnitude dropped, points in
  lexicographic order; conical-product simplex rules (D = 2 with 3 points
  per axis, D = 3 with 2) from the Gauss-Jacobi rules alpha = D - 1 - k,
  beta = 0 of jacobi() and the collapsed-coordinate map; and the
  Gauss-trapezoidal sphere rule of 3 polar points and 5 azimuths with the
  cosine and sine by their series.
- Lebedev (6, 14, 26, 38 and 50 points): the orbit points from the closed
  forms (p^2 = (3 - sqrt 3) / 6, q^2 = (3 + sqrt 3) / 6, l = 1 / sqrt 11,
  m = 3 / sqrt 11), the weights by solving the moment equations of the
  sphere (exact moments, normalised to total weight 1) for the orbit
  weights in 70-digit arithmetic; the script checks that every monomial up
  to the rule's degree is integrated to 1e-50.

Each value is written as the double nearest to it (hexadecimal literal), one
per line, between clang-format off and on markers, so formatting the file
leaves it as generated.

Usage: python3 -I make_reference.py         (writes ../reference_rules.h)
       python3 -I make_reference.py --check (exit 1 unless the file equals
                                             the generated text)
"""

import decimal
import itertools
import os
import sys
from decimal import Decimal as Dec
from fractions import Fraction as Fr

decimal.getcontext().prec = 70
EPS = Dec(10) ** -60


def machin_pi():
    def atan_inv(k):
        x = Dec(1) / k
        x2 = x * x
        term, s, n = x, x, 1
        while abs(term) > Dec(10) ** -75:
            term = -term * x2
            s += term / (2 * n + 1)
            n += 1
        return s
    return 16 * atan_inv(5) - 4 * atan_inv(239)


PI = machin_pi()


def dcos(x):
    x = Dec(x)
    term, s, n = Dec(1), Dec(1), 1
    while abs(term) > Dec(10) ** -75:
        term = -term * x * x / ((2 * n - 1) * (2 * n))
        s += term
        n += 1
    return s


def dsin(x):
    return dcos(PI / 2 - Dec(x))


def dsqrt(x):
    return Dec(x).sqrt() if x > 0 else Dec(0)


def dpow(x, k):
    """x^k for an integer k >= 0 (Decimal 0 ** 0 is undefined)."""
    v = Dec(1)
    for _ in range(k):
        v *= x
    return v


def to_dec(q):
    return Dec(q.numerator) / Dec(q.denominator)


# Polynomials as lists of Fractions, coefficient k of x^k.
def padd(p, q):
    n = max(len(p), len(q))
    return [(p[i] if i < len(p) else 0) + (q[i] if i < len(q) else 0)
            for i in range(n)]


def pscale(p, c):
    return [c * a for a in p]


def pmulx(p):
    return [Fr(0)] + list(p)


def pmul(p, q):
    r = [Fr(0)] * (len(p) + len(q) - 1)
    for i, a in enumerate(p):
        for j, b in enumerate(q):
            r[i + j] += a * b
    return r


def pderiv(p):
    return [i * p[i] for i in range(1, len(p))]


def peval(p, x):
    s = Dec(0)
    for a in reversed(p):
        s = s * x + to_dec(a)
    return s


def legendre(n):
    p0, p1 = [Fr(1)], [Fr(0), Fr(1)]
    if n == 0:
        return p0
    for k in range(1, n):
        p0, p1 = p1, padd(pscale(pmulx(p1), Fr(2 * k + 1, k + 1)),
                          pscale(p0, Fr(-k, k + 1)))
    return p1


def legendre_moment(k):
    return Fr(2, k + 1) if k % 2 == 0 else Fr(0)


def bisect(f, lo, hi):
    flo = f(lo)
    for _ in range(240):
        mid = (lo + hi) / 2
        fm = f(mid)
        if fm == 0:
            return mid
        if (fm > 0) == (flo > 0):
            lo, flo = mid, fm
        else:
            hi = mid
        if hi - lo < EPS * (1 + abs(lo)):
            break
    return (lo + hi) / 2


def roots_in(f, brackets):
    out = []
    for lo, hi in brackets:
        if (f(lo) > 0) == (f(hi) > 0):
            raise SystemExit(f"no sign change in [{lo}, {hi}]")
        out.append(bisect(f, lo, hi))
    return out


def scan_roots(p, lo, hi, count):
    """Zeros of polynomial p in (lo, hi): sign changes on a fine grid."""
    grid = 40 * count * count + 400
    xs = [Dec(lo) + (Dec(hi) - Dec(lo)) * i / grid for i in range(1, grid)]
    brackets = []
    prev_x, prev_v = xs[0], peval(p, xs[0])
    for x in xs[1:]:
        v = peval(p, x)
        if (v > 0) != (prev_v > 0):
            brackets.append((prev_x, x))
        prev_x, prev_v = x, v
    if len(brackets) != count:
        raise SystemExit(f"found {len(brackets)} zeros, expected {count}")
    return roots_in(lambda x: peval(p, x), brackets)


def solve(matrix, rhs):
    """Gaussian elimination with partial pivoting in Decimal."""
    n = len(rhs)
    a = [list(row) + [rhs[i]] for i, row in enumerate(matrix)]
    for c in range(n):
        piv = max(range(c, n), key=lambda r: abs(a[r][c]))
        a[c], a[piv] = a[piv], a[c]
        for r in range(c + 1, n):
            f = a[r][c] / a[c][c]
            for k in range(c, n + 1):
                a[r][k] -= f * a[c][k]
    x = [Dec(0)] * n
    for r in reversed(range(n)):
        s = a[r][n] - sum(a[r][k] * x[k] for k in range(r + 1, n))
        x[r] = s / a[r][r]
    return x


def interpolatory_weights(nodes):
    """Weights of the interpolatory rule on [-1, 1] at the nodes."""
    n = len(nodes)
    matrix = [[dpow(x, k) for x in nodes] for k in range(n)]
    rhs = [to_dec(legendre_moment(k)) for k in range(n)]
    return solve(matrix, rhs)


# ---- Gauss rules from the monic recurrence ----------------------------------


def gauss_from_recurrence(n, alpha, beta, mu0, bounds):
    """alpha[k], beta[k] (beta[0] unused) as Fractions; mu0 as Decimal."""
    def monic(k, x):
        p0, p1 = Dec(0), Dec(1)
        for i in range(k):
            p0, p1 = p1, (x - to_dec(alpha[i])) * p1 - (
                to_dec(beta[i]) * p0 if i > 0 else Dec(0))
        return p1

    lo, hi = bounds
    roots = []
    for k in range(1, n + 1):
        edges = [lo] + roots + [hi]
        brackets = list(zip(edges[:-1], edges[1:]))
        roots = roots_in(lambda x, k=k: monic(k, x), brackets)
    weights = []
    for x in roots:
        s, norm = Dec(0), Fr(1)
        p0, p1 = Dec(0), Dec(1)
        for k in range(n):
            if k > 0:
                norm *= beta[k]
            s += p1 * p1 / to_dec(norm)
            p0, p1 = p1, (x - to_dec(alpha[k])) * p1 - (
                to_dec(beta[k]) * p0 if k > 0 else Dec(0))
        weights.append(mu0 / s)
    return roots, weights


def gamma_half(two_x):
    """Gamma(two_x / 2) for a positive integer two_x, as Decimal."""
    if two_x % 2 == 0:
        v = Dec(1)
        for i in range(1, two_x // 2):
            v *= i
        return v
    v = PI.sqrt()
    k = Fr(1, 2)
    while k < Fr(two_x, 2):
        v *= to_dec(k)
        k += 1
    return v


def jacobi(n, a, b):
    """a, b Fractions with 2a, 2b integers, > -1."""
    alpha, beta = [], [Fr(0)]
    for k in range(n):
        s = 2 * k + a + b
        if k == 0:
            alpha.append((b - a) / (a + b + 2))
        else:
            alpha.append((b * b - a * a) / (s * (s + 2)))
        if k >= 1:
            if k == 1:
                beta.append(4 * (1 + a) * (1 + b) /
                            ((2 + a + b) ** 2 * (3 + a + b)))
            else:
                beta.append(4 * k * (k + a) * (k + b) * (k + a + b) /
                            (s * s * (s + 1) * (s - 1)))
    mu0 = Dec(2) ** int(a + b + 1) if (a + b + 1).denominator == 1 else None
    if mu0 is None:
        raise SystemExit("a + b must be an integer here")
    mu0 *= gamma_half(int(2 * (a + 1))) * gamma_half(int(2 * (b + 1)))
    mu0 /= gamma_half(int(2 * (a + b + 2)))
    return gauss_from_recurrence(n, alpha, beta, mu0, (Dec(-1), Dec(1)))


def hermite(n):
    alpha = [Fr(0)] * n
    beta = [Fr(0)] + [Fr(k, 2) for k in range(1, n)]
    bound = Dec(4 * n + 4).sqrt()
    return gauss_from_recurrence(n, alpha, beta, PI.sqrt(), (-bound, bound))


def laguerre(n, a):
    alpha = [2 * k + a + 1 for k in range(n)]
    beta = [Fr(0)] + [k * (k + a) for k in range(1, n)]
    mu0 = gamma_half(int(2 * (a + 1)))
    return gauss_from_recurrence(n, alpha, beta, mu0,
                                 (Dec(0), Dec(4 * n + 2 * float(a) + 10)))


def lobatto(n):
    interior = scan_roots(pderiv(legendre(n - 1)), -1, 1, n - 2)
    nodes = [Dec(-1)] + interior + [Dec(1)]
    return nodes, interpolatory_weights(nodes)


def radau(n):
    """Left Radau: fixed node -1."""
    p = padd(legendre(n - 1), legendre(n))
    # Divide by (1 + x): synthetic division at x = -1.
    d = len(p) - 1
    q = [Fr(0)] * d
    q[d - 1] = p[d]
    for i in range(d - 1, 0, -1):
        q[i - 1] = p[i] - q[i]
    # Check: (1 + x) q == p
    check = padd(q, pmulx(q))
    assert all(c == d for c, d in zip(check, p)), "division by 1 + x"
    nodes = [Dec(-1)] + scan_roots(q, -1, 1, n - 1)
    return nodes, interpolatory_weights(nodes)


def newton_cotes(n):
    """Closed Newton-Cotes, n points on [-1, 1]: exact Fractions."""
    xs = [Fr(-1) + Fr(2 * j, n - 1) for j in range(n)]
    weights = []
    for j in range(n):
        poly = [Fr(1)]
        for m in range(n):
            if m != j:
                poly = pscale(pmul(poly, [-xs[m], Fr(1)]), 1 / (xs[j] - xs[m]))
        weights.append(sum(c * legendre_moment(k) for k, c in enumerate(poly)))
    return xs, weights


def clenshaw_curtis(n):
    big_n = n - 1
    nodes = [-dcos(PI * j / big_n) for j in range(n)]
    nodes = [Dec(0) if abs(x) < Dec(10) ** -65 else x for x in nodes]
    return nodes, interpolatory_weights(nodes)


def kronrod(n):
    pn = legendre(n)
    # E = x^{n+1} + sum_{i<=n} c_i x^i with int P_n E x^j = 0, j = 0..n.
    def moment(poly, j):
        return sum(c * legendre_moment(k + j) for k, c in enumerate(poly))
    rows, rhs = [], []
    for j in range(n + 1):
        rows.append([moment(pmul(pn, [Fr(0)] * i + [Fr(1)]), j)
                     for i in range(n + 1)])
        rhs.append(-moment(pmul(pn, [Fr(0)] * (n + 1) + [Fr(1)]), j))
    # Exact solve with Fractions (the system is singular in the parity of
    # the unknowns that vanish; solve by least change: Gaussian elimination
    # with zero columns fixed to 0).
    m = len(rhs)
    a = [list(r) + [rhs[i]] for i, r in enumerate(rows)]
    pivots, row = [], 0
    for c in range(m):
        piv = next((r for r in range(row, m) if a[r][c] != 0), None)
        if piv is None:
            continue
        a[row], a[piv] = a[piv], a[row]
        for r in range(m):
            if r != row and a[r][c] != 0:
                f = a[r][c] / a[row][c]
                a[r] = [x - f * y for x, y in zip(a[r], a[row])]
        pivots.append((row, c))
        row += 1
    for r in range(row, m):
        assert a[r][m] == 0, "inconsistent Stieltjes system"
    coef = [Fr(0)] * m
    for r, c in pivots:
        coef[c] = a[r][m] / a[r][c]
    e = coef + [Fr(1)]
    gauss_nodes = scan_roots(pn, -1, 1, n)
    edges = [Dec(-1)] + gauss_nodes + [Dec(1)]
    new = roots_in(lambda x: peval(e, x), list(zip(edges[:-1], edges[1:])))
    nodes = sorted(gauss_nodes + new)
    return nodes, interpolatory_weights(nodes), gauss_nodes


# ---- Lebedev -----------------------------------------------------------------


def orbit(kind, params):
    pts = set()
    if kind == "a1":
        base = [(1, 0, 0)]
    elif kind == "a2":
        r = 1 / Dec(2).sqrt()
        base = [(0, r, r)]
    elif kind == "a3":
        r = 1 / Dec(3).sqrt()
        base = [(r, r, r)]
    elif kind == "c1":
        p, q = params
        base = [(p, q, 0)]
    elif kind == "b1":
        l, m = params
        base = [(l, l, m)]
    for b in base:
        for perm in itertools.permutations(b):
            for signs in itertools.product((1, -1), repeat=3):
                pts.add(tuple(Dec(s) * Dec(v) for s, v in zip(signs, perm)))
    return sorted(pts)


def sphere_moment(a, b, c):
    """int over S^2 of x^a y^b z^c divided by 4 pi."""
    if a % 2 or b % 2 or c % 2:
        return Dec(0)
    num = gamma_half(a + 1) * gamma_half(b + 1) * gamma_half(c + 1)
    return 2 * num / gamma_half(a + b + c + 3) / (4 * PI)


LEBEDEV = {
    3: [("a1", None)],
    5: [("a1", None), ("a3", None)],
    7: [("a1", None), ("a2", None), ("a3", None)],
    9: [("a1", None), ("a3", None),
        ("c1", (((3 - Dec(3).sqrt()) / 6).sqrt(),
                ((3 + Dec(3).sqrt()) / 6).sqrt()))],
    11: [("a1", None), ("a2", None), ("a3", None),
         ("b1", (1 / Dec(11).sqrt(), 3 / Dec(11).sqrt()))],
}


def lebedev(degree):
    orbits = [orbit(k, p) for k, p in LEBEDEV[degree]]
    monos = [(a, b, c) for a in range(0, degree + 1, 2)
             for b in range(0, degree + 1 - a, 2)
             for c in range(0, degree + 1 - a - b, 2)]
    # Least squares through the normal equations (overdetermined, consistent).
    m = [[sum(dpow(x, a) * dpow(y, b) * dpow(z, c) for x, y, z in o) for o in orbits]
         for a, b, c in monos]
    rhs = [sphere_moment(*mono) for mono in monos]
    k = len(orbits)
    normal = [[sum(m[r][i] * m[r][j] for r in range(len(monos)))
               for j in range(k)] for i in range(k)]
    nrhs = [sum(m[r][i] * rhs[r] for r in range(len(monos))) for i in range(k)]
    w = solve(normal, nrhs)
    for a in range(degree + 1):
        for b in range(degree + 1 - a):
            for c in range(degree + 1 - a - b):
                q = sum(wi * sum(dpow(x, a) * dpow(y, b) * dpow(z, c) for x, y, z in o)
                        for wi, o in zip(w, orbits))
                if abs(q - sphere_moment(a, b, c)) > Dec(10) ** -50:
                    raise SystemExit(f"Lebedev {degree}: moment {a} {b} {c}")
    return [(o[-1], wi, len(o)) for o, wi in zip(orbits, w)]


# ---- output ------------------------------------------------------------------


# ---- Composite rules ---------------------------------------------------------


def snap(v):
    """A bisection zero within 1e-50 of 0 (the middle node) is 0."""
    return Dec(0) if abs(v) < Dec(10) ** -50 else v


def smolyak(d, level):
    q = d + level
    gauss = {i: jacobi(i, Fr(0), Fr(0)) for i in range(1, level + 2)}
    merged = {}
    for idx in itertools.product(range(1, level + 2), repeat=d):
        total = sum(idx)
        if not q - d + 1 <= total <= q:
            continue
        c = q - total
        coef = (-1) ** c * binom(d - 1, c)
        for js in itertools.product(*[range(i) for i in idx]):
            point = tuple(snap(gauss[i][0][j]) for i, j in zip(idx, js))
            w = Dec(coef)
            for i, j in zip(idx, js):
                w *= gauss[i][1][j]
            key = tuple(round(x, 50) for x in point)
            if key in merged:
                merged[key] = (merged[key][0], merged[key][1] + w)
            else:
                merged[key] = (point, w)
    out = [(k, v) for k, v in merged.items() if abs(v[1]) >= Dec(10) ** -50]
    out.sort(key=lambda kv: kv[0])
    return [v[0] for _, v in out], [v[1] for _, v in out]


def binom(n, k):
    v = 1
    for i in range(k):
        v = v * (n - i) // (i + 1)
    return v


def simplex(d, n):
    axes = []
    for k in range(d):
        a = d - 1 - k
        x, w = jacobi(n, Fr(a), Fr(0))
        axes.append(([(1 + t) / 2 for t in x],
                     [v / dpow(Dec(2), a + 1) for v in w]))
    points, weights = [], []
    for js in itertools.product(range(n), repeat=d):
        remaining, weight, point = Dec(1), Dec(1), []
        for k, j in enumerate(js):
            t = axes[k][0][j]
            point.append(t * remaining)
            remaining *= 1 - t
            weight *= axes[k][1][j]
        points.append(tuple(point))
        weights.append(weight)
    return points, weights


def sphere_product(n, m):
    z, w = jacobi(n, Fr(0), Fr(0))
    points, weights = [], []
    for zj, wj in zip(z, w):
        zj = snap(zj)
        r = dsqrt((1 - zj) * (1 + zj))
        for k in range(m):
            phi = 2 * PI * k / m
            points.append((r * dcos(phi), r * dsin(phi), zj))
            weights.append(2 * PI * wj / m)
    return points, weights


SMOLYAK_CASES = [(2, 3), (3, 2)]
SIMPLEX_CASES = [(2, 3), (3, 2)]
SPHERE_PRODUCT_CASES = [(3, 5)]


def hexd(v):
    if isinstance(v, Fr):
        v = to_dec(v)
    # A zero found by bisection to 60 digits (the middle node of a symmetric
    # rule) is written as 0.
    if abs(Dec(v)) < Dec(10) ** -50:
        v = Dec(0)
    return float(v).hex()


def emit_array(lines, name, values):
    lines.append(f"inline constexpr double {name}[] = {{")
    for v in values:
        lines.append(f"    {hexd(v)},")
    lines.append("};")


JACOBI_CASES = [(5, Fr(0), Fr(0)), (8, Fr(-1, 2), Fr(-1, 2)),
                (7, Fr(1, 2), Fr(3, 2)), (10, Fr(2), Fr(1)),
                (12, Fr(-1, 2), Fr(1, 2)), (20, Fr(0), Fr(0))]
HERMITE_CASES = [1, 5, 10, 20]
LAGUERRE_CASES = [(1, Fr(0)), (6, Fr(0)), (8, Fr(1, 2)), (10, Fr(3)),
                  (15, Fr(-1, 2))]
LOBATTO_CASES = [2, 3, 5, 10]
RADAU_CASES = [2, 4, 9]
NEWTON_COTES_CASES = list(range(2, 11))
CLENSHAW_CURTIS_CASES = [2, 3, 5, 9, 17]
KRONROD_CASES = [1, 2, 3, 7, 10, 15]


def generate():
    lines = [
        "// SPDX-License-Identifier: Apache-2.0",
        "// Generated by tests/reference/make_reference.py; do not edit.",
        "// Reference nodes and weights of kernels.quadrature.rules, computed",
        "// independently of the code under test (see the script). Each value",
        "// is the double nearest to the 70-digit or exact result.",
        "#ifndef IMCE_KERNELS_QUADRATURE_RULES_TESTS_REFERENCE_RULES_H_",
        "#define IMCE_KERNELS_QUADRATURE_RULES_TESTS_REFERENCE_RULES_H_",
        "",
        "#include <span>",
        "",
        "namespace imce::reference_rules {",
        "",
        "// Generated data, not formulas: the check would replace literals that",
        "// happen to equal a constant.",
        "// NOLINTBEGIN(modernize-use-std-numbers)",
        "// One value per line, as generated (--check compares the text).",
        "// clang-format off",
        "",
        "// A reference rule: its parameters, nodes and weights.",
        "struct Rule {",
        "  int points;",
        "  double alpha;",
        "  double beta;",
        "  std::span<const double> nodes;",
        "  std::span<const double> weights;",
        "};",
        "",
    ]
    tables = {}

    def add(family, key, n, a, b, nodes, weights):
        name = f"k{family}{key}"
        emit_array(lines, name + "Nodes", nodes)
        emit_array(lines, name + "Weights", weights)
        tables.setdefault(family, []).append(
            f"    Rule{{{n}, {hexd(Dec(a))}, {hexd(Dec(b))}, {name}Nodes, "
            f"{name}Weights}},")

    for i, (n, a, b) in enumerate(JACOBI_CASES):
        x, w = jacobi(n, a, b)
        add("Jacobi", i, n, to_dec(a), to_dec(b), x, w)
    for i, n in enumerate(HERMITE_CASES):
        x, w = hermite(n)
        add("Hermite", i, n, 0, 0, x, w)
    for i, (n, a) in enumerate(LAGUERRE_CASES):
        x, w = laguerre(n, a)
        add("Laguerre", i, n, to_dec(a), 0, x, w)
    for i, n in enumerate(LOBATTO_CASES):
        x, w = lobatto(n)
        add("Lobatto", i, n, 0, 0, x, w)
    for i, n in enumerate(RADAU_CASES):
        x, w = radau(n)
        add("Radau", i, n, 0, 0, x, w)
    for i, n in enumerate(NEWTON_COTES_CASES):
        x, w = newton_cotes(n)
        add("NewtonCotes", i, n, 0, 0, [to_dec(v) for v in x], w)
    for i, n in enumerate(CLENSHAW_CURTIS_CASES):
        x, w = clenshaw_curtis(n)
        add("ClenshawCurtis", i, n, 0, 0, x, w)
    for i, n in enumerate(KRONROD_CASES):
        x, w, _ = kronrod(n)
        add("Kronrod", i, n, 0, 0, x, w)
    for i, n in enumerate(KRONROD_CASES):
        _, _, g = kronrod(n)
        add("KronrodGauss", i, n, 0, 0, g, interpolatory_weights(g))

    for family, entries in tables.items():
        lines.append(f"inline constexpr Rule k{family}[] = {{")
        lines.extend(entries)
        lines.append("};")
        lines.append("")

    lines.append("// A composite reference rule: its dimension, a parameter pair")
    lines.append("// (Smolyak: d, level; simplex: D, points per axis; sphere: n, M),")
    lines.append("// the coordinates of each point in turn and the weights.")
    lines.append("struct Composite {")
    lines.append("  int dimension;")
    lines.append("  int first;")
    lines.append("  int second;")
    lines.append("  std::span<const double> coordinates;")
    lines.append("  std::span<const double> weights;")
    lines.append("};")
    lines.append("")
    for family, cases, make in (("Smolyak", SMOLYAK_CASES, smolyak),
                                ("Simplex", SIMPLEX_CASES, simplex),
                                ("SphereProduct", SPHERE_PRODUCT_CASES,
                                 sphere_product)):
        entries = []
        for i, (a, b) in enumerate(cases):
            points, weights = make(a, b)
            dim = len(points[0])
            name = f"k{family}{i}"
            emit_array(lines, name + "Coordinates",
                       [x for p in points for x in p])
            emit_array(lines, name + "Weights", weights)
            entries.append(f"    Composite{{{dim}, {a}, {b}, "
                           f"{name}Coordinates, {name}Weights}},")
        lines.append(f"inline constexpr Composite k{family}[] = {{")
        lines.extend(entries)
        lines.append("};")
        lines.append("")

    lines.append("// A Lebedev orbit: one generating point, the weight of each of")
    lines.append("// its points (total weight 1) and its number of points.")
    lines.append("struct LebedevOrbit {")
    lines.append("  double x;")
    lines.append("  double y;")
    lines.append("  double z;")
    lines.append("  double weight;")
    lines.append("  int points;")
    lines.append("};")
    lines.append("")
    for degree in sorted(LEBEDEV):
        lines.append(f"inline constexpr LebedevOrbit kLebedev{degree}[] = {{")
        for point, w, count in lebedev(degree):
            lines.append(f"    {{{hexd(point[0])}, {hexd(point[1])},")
            lines.append(f"     {hexd(point[2])}, {hexd(w)}, {count}}},")
        lines.append("};")
        lines.append("")
    lines.append("// clang-format on")
    lines.append("// NOLINTEND(modernize-use-std-numbers)")
    lines.append("")
    lines.append("}  // namespace imce::reference_rules")
    lines.append("")
    lines.append(
        "#endif  // IMCE_KERNELS_QUADRATURE_RULES_TESTS_REFERENCE_RULES_H_")
    return "\n".join(lines) + "\n"


def main():
    target = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..",
                          "reference_rules.h")
    text = generate()
    if "--check" in sys.argv[1:]:
        with open(target, encoding="utf-8") as f:
            if f.read() != text:
                print("reference_rules.h differs from the generated text")
                return 1
        print("reference_rules.h: ok")
        return 0
    with open(target, "w", encoding="utf-8") as f:
        f.write(text)
    return 0


if __name__ == "__main__":
    sys.exit(main())
