#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Writes ../reference_cases.h, the fixed reference cases of
kernels.mesh.geometry (acceptance A2 of CTX-K-GEOMETRY).

Every expected value is computed here from the definitions, independently of
the C++ code under test: rational quantities exactly with fractions.Fraction
(measures of orthotopes, simplices and polytopes, affine maps and their
inverses, intersection points), the others with decimal.Decimal at 60
digits (square roots, pi, sin, cos and atan by their series). A polytope's
measure comes from exact vertex enumeration and the convex hull of the
vertices (not from Lasserre's recursion, which the C++ code uses). Each
value is written as the double nearest to it (hexadecimal literal).

The inputs are dyadic numbers, so the C++ test receives them exactly. Each
case is also written scaled by 2^-136 and 2^136 (exactly; inputs stay in
[2^-150, 2^150]): every length is multiplied by the power of two, every
dimensionless quantity (reference coordinates, angles, normals) is drawn
once per case and kept. Every case is checked here to be well-shaped by
the documented shape measure (threshold 2^-16), and each classification
point to lie at least twice the band 2^-24 S away from the boundary, or on
it. Quantities a test needs for its comparison scale (a polytope's S_P and
diameter, normalised half-spaces and hyperplanes) are computed here too, so
no budget is taken from the code under test.

Usage: python3 -I make_reference.py && clang-format-21 -i ../reference_cases.h
(deterministic: the seed is fixed; the repository format check needs the
second step)
"""

import decimal
import functools
import itertools
import os
import random
from decimal import Decimal as Dec
from fractions import Fraction as Fr

decimal.getcontext().prec = 60
TAU = Fr(1, 2**24)
THETA = Fr(1, 2**16)
SCALES = (-136, 0, 136)
rng = random.Random(20261226)

PI = Dec("3.14159265358979323846264338327950288419716939937510582097494459230781640628620899")


def dsin(x):
    x = Dec(x)
    term, s, n = x, x, 1
    while abs(term) > Dec(10) ** -70:
        term = -term * x * x / ((2 * n) * (2 * n + 1))
        s += term
        n += 1
    return s


def dcos(x):
    x = Dec(x)
    term, s, n = Dec(1), Dec(1), 1
    while abs(term) > Dec(10) ** -70:
        term = -term * x * x / ((2 * n - 1) * (2 * n))
        s += term
        n += 1
    return s


def datan(z):
    z = Dec(z)
    if z < 0:
        return -datan(-z)
    if z > 1:
        return PI / 2 - datan(1 / z)
    k = 0
    while z > Dec("0.1"):  # atan z = 2 atan(z / (1 + sqrt(1 + z^2)))
        z = z / (1 + (1 + z * z).sqrt())
        k += 1
    term, s, n = z, z, 1
    while abs(term) > Dec(10) ** -70:
        term = -term * z * z
        s += term / (2 * n + 1)
        n += 1
    return s * (2**k)


def datan2(y, x):
    y, x = Dec(y), Dec(x)
    if x > 0:
        return datan(y / x)
    if x < 0:
        return datan(y / x) + (PI if y >= 0 else -PI)
    if y > 0:
        return PI / 2
    if y < 0:
        return -PI / 2
    return Dec(0)


def D(v):
    """Decimal of a Fraction or Decimal."""
    if isinstance(v, Fr):
        return Dec(v.numerator) / Dec(v.denominator)
    return Dec(v)


def h(v):
    """The nearest double of an exact value, as a C++ hexadecimal literal."""
    if isinstance(v, Dec):
        f = float(v)
    else:
        f = float(Fr(v))
    return f.hex() if f != 0 else "0.0"


def dyadic(lo, hi, bits=12):
    """A random dyadic number k / 2^bits in [lo, hi], nonzero."""
    while True:
        k = rng.randint(int(lo * 2**bits), int(hi * 2**bits))
        if k != 0:
            return Fr(k, 2**bits)


def point(dim, lo, hi, bits=12):
    return [dyadic(lo, hi, bits) for _ in range(dim)]


def sub(a, b):
    return [x - y for x, y in zip(a, b)]


def add(a, b):
    return [x + y for x, y in zip(a, b)]


def mul(a, s):
    return [x * s for x in a]


def dot(a, b):
    return sum((x * y for x, y in zip(a, b)), Fr(0) if isinstance(a[0], Fr) else Dec(0))


def cross(a, b):
    return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]


def det(cols):
    n = len(cols)
    if n == 1:
        return cols[0][0]
    if n == 2:
        return cols[0][0] * cols[1][1] - cols[0][1] * cols[1][0]
    return dot(cols[0], cross(cols[1], cols[2]))


def solve(cols, w):
    d = det(cols)
    out = []
    for k in range(len(cols)):
        m = list(cols)
        m[k] = w
        out.append(det(m) / d)
    return out


def dnorm(a):
    return sum((D(x) * D(x) for x in a), Dec(0)).sqrt()


def maxabs(a):
    return max(abs(x) for x in a)


def arr(v, n=3):
    vals = [h(x) for x in v] + ["0.0"] * (n - len(v))
    return "{" + ", ".join(vals) + "}"


def scaled(v, k):
    return [x * Fr(2) ** k for x in v]


out = []


def emit(line):
    out.append(line)


# ---------------------------------------------------------------- orthotope
def orthotope_cases():
    rows = []
    for dim in (1, 2, 3):
        for _ in range(6):
            lo = point(dim, -4, 4)
            up = [l + dyadic(2**-6, 8) for l in lo]
            up = [u if u > l else l + Fr(1, 64) for u, l in zip(up, lo)]
            t = point(dim, -0.5, 1.5)
            x = point(dim, -6, 6)
            for k in SCALES:
                L, U, X = scaled(lo, k), scaled(up, k), scaled(x, k)
                meas = Fr(1)
                for a, b in zip(L, U):
                    meas *= b - a
                mp = [a + tt * (b - a) for a, b, tt in zip(L, U, t)]
                inv = [(xx - a) / (b - a) for a, b, xx in zip(L, U, X)]
                rows.append(f"    {{{dim}, {arr(L)}, {arr(U)}, {h(meas)}, {arr(t)}, {arr(mp)}, "
                            f"{arr(X)}, {arr(inv)}}},")
    emit("struct OrthotopeCase {\n  int dim;\n  double lower[3], upper[3];\n  double measure;\n"
         "  double t[3], map[3];\n  double x[3], inverse[3];\n};")
    emit("inline constexpr OrthotopeCase kOrthotopeCases[] = {")
    out.extend(rows)
    emit("};\n")


# ---------------------------------------------------------------- simplex
def simplex_normals(v):
    dim = len(v) - 1
    ns = []
    for i in range(dim + 1):
        f = [v[j] for j in range(dim + 1) if j != i]
        a = f[0]
        if dim == 1:
            n = [Fr(1)]
        elif dim == 2:
            t = sub(f[1], a)
            n = [t[1], -t[0]]
        else:
            n = cross(sub(f[1], a), sub(f[2], a))
        if dot(n, sub(v[i], a)) > 0:
            n = mul(n, -1)
        ln = dnorm(n)
        ns.append([D(c) / ln for c in n])
    return ns


def simplex_level(v, ns, x):
    dim = len(v) - 1
    best = None
    for i in range(dim + 1):
        w = v[1] if i == 0 else v[0]
        s = sum((n * D(c) for n, c in zip(ns[i], sub(x, w))), Dec(0))
        best = s if best is None else max(best, s)
    return best


def simplex_q(v):
    dim = len(v) - 1
    e = [sub(v[k + 1], v[0]) for k in range(dim)]
    L = max(dnorm(sub(v[j], v[i])) for i in range(dim + 1) for j in range(i + 1, dim + 1))
    return abs(D(det(e))) / L**dim


LOC = {-1: "PointLocation::kInside", 0: "PointLocation::kBoundary", 1: "PointLocation::kOutside"}


def simplex_cases():
    rows = []
    for dim in (1, 2, 3):
        made = 0
        while made < 7:
            if made < 5:
                v = [point(dim, -4, 4) for _ in range(dim + 1)]
            else:  # thin simplices, q between theta and 2^-12
                base = [[Fr(0)] * dim] + [[Fr(int(j == k)) for k in range(dim)] for j in range(dim)]
                squash = Fr(1, 2 ** rng.randint(10, 13))
                v = [[c * (squash if k == dim - 1 else 1) for k, c in enumerate(p)] for p in base]
                shift = point(dim, -2, 2)
                v = [add(p, shift) for p in v]
                rng.shuffle(v)
            q = simplex_q(v)
            if q < D(THETA):
                continue
            # ToPolytope's measure also has the margin L / max |v| (vertex
            # magnitude over size, for the offsets); checked, never binding
            # for these cases.
            size = max(dnorm(sub(b, a)) for a, b in itertools.combinations(v, 2))
            assert q * min(Dec(1), size / D(max(maxabs(p) for p in v))) >= D(THETA)
            made += 1
            xi = point(dim, -0.5, 1.2)
            x = point(dim, -5, 5)
            on = mul(sum_points([v[j] for j in range(dim + 1) if j != 0]), Fr(1, dim))  # on facet 0
            for k in SCALES:
                V = [scaled(p, k) for p in v]
                X, ON = scaled(x, k), scaled(on, k)
                e = [sub(V[j + 1], V[0]) for j in range(dim)]
                meas = abs(det(e)) / [1, 1, 2, 6][dim]
                mp = list(V[0])
                for j in range(dim):
                    mp = add(mp, mul(e[j], xi[j]))
                inv = solve(e, sub(X, V[0]))
                bary = [1 - sum(inv)] + inv
                ns = simplex_normals(V)
                # ToPolytope offsets: n_i . v for a vertex v of facet i.
                offs = [sum((n * D(c) for n, c in zip(ns[i], V[1 if i == 0 else 0])), Dec(0))
                        for i in range(dim + 1)]
                lev = simplex_level(V, ns, X)
                S = max(max(maxabs(p) for p in V), maxabs(X))
                band = D(TAU * S)
                loc = 0 if abs(lev) <= 2 * band else (1 if lev > 0 else -1)
                if loc == 0:
                    continue  # x lies in the doubled band: not a decisive case
                norms = ", ".join(arr(n) for n in ns) + ", {0.0, 0.0, 0.0}" * (3 - dim)
                verts = ", ".join(arr(p) for p in V) + ", {0.0, 0.0, 0.0}" * (3 - dim)
                rows.append(f"    {{{dim}, {{{verts}}}, {h(meas)}, {{{norms}}}, {arr(offs, 4)}, {arr(xi)}, "
                            f"{arr(mp)}, {arr(X)}, {arr(inv)}, {arr(bary, 4)}, {h(lev)}, {LOC[loc]}, {arr(ON)}}},")
    emit("struct SimplexCase {\n  int dim;\n  double vertices[4][3];\n  double measure;\n"
         "  double normals[4][3];\n  double offsets[4];\n  double xi[3], map[3];\n  double x[3], inverse[3], barycentric[4];\n"
         "  double level;\n  PointLocation location;\n  double on_facet0[3];\n};")
    emit("inline constexpr SimplexCase kSimplexCases[] = {")
    out.extend(rows)
    emit("};\n")


def sum_points(ps):
    s = [Fr(0)] * len(ps[0])
    for p in ps:
        s = add(s, p)
    return s


# ---------------------------------------------------------------- ball, sphere
def round_cases():
    rows = []
    for dim in (1, 2, 3):
        for _ in range(5):
            c = point(dim, -4, 4)
            r = dyadic(2**-4, 4)
            u = point(dim, -1, 1)
            x = point(dim, -6, 6)
            if all(a == b for a, b in zip(x, c)):
                continue
            ang = [dyadic(0.1, 3.0, 16)] + ([dyadic(-3.0, 3.0, 16)] if dim == 3 else [])
            for k in SCALES:
                C, R, X = scaled(c, k), r * Fr(2) ** k, scaled(x, k)
                omega = {1: Dec(2), 2: PI, 3: 4 * PI / 3}[dim]
                bmeas = omega * D(R) ** dim
                bmap = add(C, mul(u, R))
                binv = [(a - b) / R for a, b in zip(X, C)]
                d = sub(X, C)
                nd = dnorm(d)
                normal = [D(a) / nd for a in d]
                lev = nd - D(R)
                S = max(maxabs(C), R, maxabs(X))
                band = D(TAU * S)
                loc = 0 if abs(lev) <= 2 * band else (1 if lev > 0 else -1)
                if loc == 0:
                    continue
                if dim >= 2:
                    smeas = 2 * PI * D(R) if dim == 2 else 4 * PI * D(R) ** 2
                    if dim == 2:
                        smap = [D(C[0]) + D(R) * dcos(D(ang[0])), D(C[1]) + D(R) * dsin(D(ang[0]))]
                        sinv = [datan2(D(d[1]), D(d[0]))]
                        area = D(R)
                    else:
                        st = dsin(D(ang[0]))
                        smap = [D(C[0]) + D(R) * st * dcos(D(ang[1])), D(C[1]) + D(R) * st * dsin(D(ang[1])),
                                D(C[2]) + D(R) * dcos(D(ang[0]))]
                        sinv = [datan2((D(d[0]) ** 2 + D(d[1]) ** 2).sqrt(), D(d[2])), datan2(D(d[1]), D(d[0]))]
                        area = D(R) ** 2 * abs(st)
                else:
                    smeas, smap, sinv, area = Dec(0), [], [], Dec(0)
                rows.append(f"    {{{dim}, {arr(C)}, {h(R)}, {h(bmeas)}, {arr(u)}, {arr(bmap)}, {arr(X)}, "
                            f"{arr(binv)}, {arr(normal)}, {h(lev)}, {LOC[loc]}, {h(smeas)}, {arr(ang, 2)}, "
                            f"{arr(smap)}, {arr(sinv, 2)}, {h(area)}}},")
    emit("struct RoundCase {\n  int dim;\n  double centre[3];\n  double radius;\n  double ball_measure;\n"
         "  double u[3], ball_map[3];\n  double x[3], ball_inverse[3], normal[3];\n  double level;\n"
         "  PointLocation location;\n  double sphere_measure;\n  double angles[2], sphere_map[3];\n"
         "  double sphere_inverse[2];\n  double area_element;\n};")
    emit("inline constexpr RoundCase kRoundCases[] = {")
    out.extend(rows)
    emit("};\n")


# ---------------------------------------------------------------- polytopes
def vertices(normals, offsets):
    dim = len(normals[0])
    vs = []
    for combo in itertools.combinations(range(len(normals)), dim):
        rows = [normals[i] for i in combo]
        # Solve rows . x = b: columns are the transposed rows.
        cols = [[rows[r][c] for r in range(dim)] for c in range(dim)]
        if det(cols) == 0:
            continue
        x = solve(cols, [offsets[i] for i in combo])
        if all(dot(n, x) <= b for n, b in zip(normals, offsets)) and x not in vs:
            vs.append(x)
    return vs


def bounded(normals, offsets):
    """Whether the polyhedron is bounded, exactly: clipped to the box
    |x_k| <= 2^20 (far beyond every generated polytope), no vertex may lie
    on the box (an unbounded polyhedron leaves through it)."""
    dim = len(normals[0])
    big = Fr(2**20)
    ns, bs = list(normals), list(offsets)
    for k in range(dim):
        e = [Fr(int(j == k)) for j in range(dim)]
        ns += [e, mul(e, -1)]
        bs += [big, big]
    return all(maxabs(v) < big for v in vertices(ns, bs))


def angle_key(centre, e1, e2):
    def half(p):
        a, b = dot(sub(p, centre), e1), dot(sub(p, centre), e2)
        return (0 if (b > 0 or (b == 0 and a > 0)) else 1), a, b

    def cmp(p, q):
        hp, ap, bp = half(p)
        hq, aq, bq = half(q)
        if hp != hq:
            return hp - hq
        c = ap * bq - bp * aq
        return -1 if c > 0 else (1 if c < 0 else 0)

    return functools.cmp_to_key(cmp)


def hull_measure(normals, offsets, vs):
    dim = len(normals[0])
    if not vs:
        return Fr(0)
    if dim == 1:
        return max(v[0] for v in vs) - min(v[0] for v in vs)
    if dim == 2:
        c = mul(sum_points(vs), Fr(1, len(vs)))
        ordered = sorted(vs, key=angle_key(c, [Fr(1), Fr(0)], [Fr(0), Fr(1)]))
        a = Fr(0)
        for p, q in zip(ordered, ordered[1:] + ordered[:1]):
            a += p[0] * q[1] - p[1] * q[0]
        return abs(a) / 2
    c = mul(sum_points(vs), Fr(1, len(vs)))
    vol = Fr(0)
    seen = []
    for n, b in zip(normals, offsets):
        face = [v for v in vs if dot(n, v) == b]
        key = sorted(tuple(v) for v in face)
        if len(face) < 3 or key in seen:  # a repeated facet: count its face once
            continue
        seen.append(key)
        fc = mul(sum_points(face), Fr(1, len(face)))
        e1 = sub(face[0], fc)
        e2 = cross(n, e1)
        ordered = sorted(face, key=angle_key(fc, e1, e2))
        for p, q in zip(ordered, ordered[1:] + ordered[:1]):
            vol += det([sub(fc, c), sub(p, c), sub(q, c)])
    return abs(vol) / 6


def polytope_q(normals, offsets, vs):
    dim = len(normals[0])
    if len(vs) < 2:
        return Dec(0), Dec(0)
    diam = max(dnorm(sub(a, b)) for a, b in itertools.combinations(vs, 2))
    sp = max(abs(D(b)) / dnorm(n) for n, b in zip(normals, offsets))
    sigma = Dec(1)
    for a, b in itertools.combinations(normals, 2):
        if dim >= 2:
            c = cross(a + [Fr(0)] * (3 - dim), b + [Fr(0)] * (3 - dim))
            if any(x != 0 for x in c):
                sigma = min(sigma, dnorm(c) / dnorm(a) / dnorm(b))
    delta = Dec(1)
    if dim == 3:
        for a, b, cc in itertools.combinations(normals, 3):
            d = det([a, b, cc])
            if d != 0:
                delta = min(delta, abs(D(d)) / dnorm(a) / dnorm(b) / dnorm(cc))
    return sigma, delta, diam, sp


def parallel_gap(normals, offsets, sp):
    """The decision margin of the measure: the smaller of 1 and the smallest
    nonzero gap |b_i/|n_i| - s b_j/|n_j|| / S_P over pairs of parallel
    (s = 1) or opposite (s = -1) normals (1 when there is none). An opposite
    gap can reach 2; the cap keeps every factor of the product at most 1."""
    gap = Dec(1)
    for (a, b), (c, d) in itertools.combinations(zip(normals, offsets), 2):
        k = next(i for i in range(len(a)) if a[i] != 0)
        r = c[k] / a[k]
        if all(ci == r * ai for ai, ci in zip(a, c)):
            sgn = 1 if r > 0 else -1
            g = abs(D(b) / dnorm(a) - sgn * D(d) / dnorm(c)) / sp
            if g != 0:
                gap = min(gap, g)
    return gap


def random_normals(dim, m):
    ns = []
    while len(ns) < m:
        n = point(dim, -1, 1, 10)
        if any(c != 0 for c in n):
            ns.append(n)
    return ns


def check_polytope_measure():
    """Self-check of the shape measure (review 10, finding 44): the
    parallelogram |x| <= 1, |x + a y| <= 1, a = 3 * 2^-18, has sigma =
    a / sqrt(1 + a^2) < theta and opposite gaps 2 and 2 / sqrt(1 + a^2)
    above 1: capped, q = sigma < theta (ill-shaped); uncapped it would be
    about 1.5 theta. Control: a 1D case whose gap and diameter factors
    each exceed theta while their product does not."""
    a = Fr(3, 2**18)
    ns = [[Fr(1), Fr(0)], [Fr(-1), Fr(0)], [Fr(1), a], [Fr(-1), -a]]
    bs = [Fr(1)] * 4
    vs = vertices(ns, bs)
    sigma, delta, diam, sp = polytope_q(ns, bs, vs)
    gamma = parallel_gap(ns, bs, sp)
    assert gamma == 1 and sigma < D(THETA) and delta == 1 and diam / sp >= 1
    assert sigma * delta * gamma * min(Dec(1), diam / sp) < D(THETA)
    assert sigma * delta * min(Dec(2), 2 / (1 + D(a) ** 2).sqrt()) >= D(THETA)
    # Control: the interval 1 - w <= x <= 1 with a looser copy x <= 1 + g,
    # w = 2^-7, g = 2^-10: gamma = g / S_P and d / S_P = w / S_P (S_P =
    # 1 + g) each exceed theta, their product (about 2^-17) does not.
    ns = [[Fr(1)], [Fr(1)], [Fr(-1)]]
    bs = [Fr(1), 1 + Fr(1, 2**10), -(1 - Fr(1, 2**7))]
    vs = vertices(ns, bs)
    sigma, delta, diam, sp = polytope_q(ns, bs, vs)
    gamma = parallel_gap(ns, bs, sp)
    assert sigma == 1 and delta == 1 and gamma >= D(THETA) and diam / sp >= D(THETA)
    assert sigma * delta * gamma * min(Dec(1), diam / sp) < D(THETA)


def polytope_cases():
    check_polytope_measure()
    rows = []
    maps = []
    for dim in (1, 2, 3):
        made = 0
        tries = 0
        while made < (3 if dim == 1 else 8):
            tries += 1
            kind = made % 4
            if kind == 0:  # a box
                lo = point(dim, -3, 1)
                up = [l + dyadic(0.25, 3) for l in lo]
                normals, offsets = [], []
                for k in range(dim):
                    e = [Fr(int(j == k)) for j in range(dim)]
                    normals += [mul(e, -1), e]
                    offsets += [-lo[k], up[k]]
            elif kind == 1:  # random half-spaces about the origin, translated
                m = rng.randint(dim + 2, 4 * dim + 2)
                normals = random_normals(dim, m)
                offsets = [dyadic(0.5, 2) * dnorm_fr(n) for n in normals]
                shift = point(dim, -3, 3)
                offsets = [b + dot(n, shift) for n, b in zip(normals, offsets)]
            elif kind == 2:  # a box and a rotated box (a convex-cell intersection)
                normals, offsets = [], []
                for k in range(dim):
                    e = [Fr(int(j == k)) for j in range(dim)]
                    normals += [mul(e, -1), e]
                    offsets += [Fr(1), Fr(1)]
                rot = random_normals(dim, dim)
                for n in rot:
                    normals += [n, mul(n, -1)]
                    offsets += [dyadic(0.5, 1.2) * dnorm_fr(n)] * 2
            else:  # a simplex given by half-spaces and a redundant copy of one
                v = [point(dim, -2, 2, 4) for _ in range(dim + 1)]
                normals, offsets = [], []
                for i in range(dim + 1):
                    f = [v[j] for j in range(dim + 1) if j != i]
                    if dim == 1:
                        n = [Fr(1)]
                    elif dim == 2:
                        t = sub(f[1], f[0])
                        n = [t[1], -t[0]]
                    else:
                        n = cross(sub(f[1], f[0]), sub(f[2], f[0]))
                    if dot(n, sub(v[i], f[0])) > 0:
                        n = mul(n, -1)
                    normals.append(n)
                    offsets.append(dot(n, f[0]))
                if not all(maxabs(n) <= 64 and all(c.denominator <= 2**30 for c in n) for n in normals):
                    continue
                normals.append(mul(normals[0], 2))
                offsets.append(offsets[0] * 2)
            if not all(is_dyadic(c) for n in normals for c in n) or not all(is_dyadic(b) for b in offsets):
                continue
            if not bounded(normals, offsets):
                continue
            vs = vertices(normals, offsets)
            if len(vs) < dim + 1:
                continue
            sigma, delta, diam, sp = polytope_q(normals, offsets, vs)
            # The documented measure: the whole product, gamma capped at 1.
            gamma = parallel_gap(normals, offsets, sp)
            if sigma * delta * gamma * min(Dec(1), diam / sp) < D(THETA):
                continue
            centre = mul(sum_points(vs), Fr(1, len(vs)))
            if not all(is_dyadic(c) for c in centre):
                centre = [Fr(round(c * 2**20), 2**20) for c in centre]
            # The radial map about the (rounded) vertex mean must be
            # well-shaped too: q = sigma delta g / max(|c|, S_P, d).
            g0 = min((D(b) - D(dot(n, centre))) / dnorm(n) for n, b in zip(normals, offsets))
            if sigma * delta * g0 / max(D(maxabs(centre)), sp, diam) < D(THETA):
                continue
            made += 1
            meas = hull_measure(normals, offsets, vs)
            # Drawn once per polytope; only lengths are scaled below.
            u = point(dim, -0.7, 0.7)
            off = point(dim, -0.3, 0.3)
            for k in SCALES:
                N = normals
                B = [b * Fr(2) ** k for b in offsets]
                C = scaled(centre, k)
                M = meas * Fr(2) ** (k * dim)
                DI = diam * D(Fr(2) ** k)
                units = [dnorm(n) for n in N]
                facets = ", ".join("{" + arr(n) + ", " + h(b) + "}" for n, b in zip(N, B))
                unit = ", ".join("{" + arr([D(c) / un for c in n]) + ", " + h(D(b) / un) + "}"
                                 for n, b, un in zip(N, B, units))
                SP = max(abs(D(b)) / un for b, un in zip(B, units))
                rows.append(f"    {{{dim}, {len(N)}, {{{facets}}}, {{{unit}}}, {h(SP)}, {h(M)}, {h(DI)}}},")
                gaps = [(D(b) - sum((D(a) * D(c) for a, c in zip(n, C)), Dec(0))) / un
                        for n, b, un in zip(N, B, units)]
                nu = dnorm(u)
                gauge = max(sum((D(a) * D(c) for a, c in zip(n, u)), Dec(0)) / un / nu / g
                            for n, un, g in zip(N, units, gaps))
                x = [D(c) + D(a) / gauge for c, a in zip(C, u)]
                y = add(C, scaled(off, k))
                v = [D(a) - D(c) for a, c in zip(y, C)]
                nv = sum((a * a for a in v), Dec(0)).sqrt()
                gv = max(sum((D(a) * c for a, c in zip(n, v)), Dec(0)) / un / nv / g
                         for n, un, g in zip(N, units, gaps))
                inv = [a * gv for a in v]
                # The level of y: its largest signed distance to a facet.
                lev = max(-g for g in [(D(b) - sum((D(a) * D(c) for a, c in zip(n, y)), Dec(0))) / un
                                       for n, b, un in zip(N, B, units)])
                maps.append(f"    {{{len(rows) - 1}, {arr(C)}, {arr(u)}, {arr(x)}, {arr(y)}, {arr(inv)}, "
                            f"{h(lev)}}},")
    emit("struct PolytopeFacet {\n  double normal[3];\n  double offset;\n};")
    emit(f"struct PolytopeCase {{\n  int dim;\n  int count;\n  PolytopeFacet facets[{32}];\n"
         f"  PolytopeFacet unit[{32}];\n  double scale;\n  double measure;\n  double diameter;\n}};")
    emit("inline constexpr PolytopeCase kPolytopeCases[] = {")
    out.extend(rows)
    emit("};\n")
    emit("struct PolytopeMapCase {\n  int polytope;\n  double centre[3];\n  double u[3], map[3];\n"
         "  double x[3], inverse[3];\n  double level;\n};")
    emit("inline constexpr PolytopeMapCase kPolytopeMapCases[] = {")
    out.extend(maps)
    emit("};\n")


def dnorm_fr(n):
    """A dyadic number close to |n| (to scale offsets; any positive value
    works, the exact computations use the given numbers)."""
    return Fr(round(float(dnorm(n)) * 2**10), 2**10)


def is_dyadic(x):
    d = Fr(x).denominator
    return d & (d - 1) == 0 and abs(Fr(x)) <= 2**14 and (x == 0 or abs(Fr(x)) >= Fr(1, 2**14))


# ---------------------------------------------------------------- segments
def seg_dist2(p1, q1, p2, q2):
    """The exact squared distance of two segments in 1D to 3D: the minimum of
    the end-point-to-segment distances. That is the distance whenever the
    closest points of the two lines do not both lie inside the segments,
    which the disjoint cases below are built to satisfy (the lines meet, or
    come closest, beyond an end of the second segment)."""
    def pt_seg(x, p, q):
        d = sub(q, p)
        t = dot(sub(x, p), d) / dot(d, d)
        t = min(Fr(1), max(Fr(0), t))
        c = add(p, mul(d, t))
        return dot(sub(x, c), sub(x, c))
    return min(pt_seg(p1, p2, q2), pt_seg(q1, p2, q2), pt_seg(p2, p1, q1), pt_seg(q2, p1, q1))


KIND = {0: "IntersectionKind::kNone", 1: "IntersectionKind::kPoint", 2: "IntersectionKind::kSegment"}


def segment_cases():
    planes = []
    pairs = []
    for dim in (1, 2, 3):
        # A segment and a hyperplane: crossing, parallel in the plane,
        # parallel off it, and both ends on one side.
        for c in range(8):
            n = random_normals(dim, 1)[0]
            x0 = point(dim, -3, 3, 6)
            b = dot(n, x0)  # x0 lies on the plane exactly
            if b != 0 and not is_dyadic(b):
                continue
            k0 = max(range(dim), key=lambda i: abs(n[i]))
            if c % 4 == 0 or dim == 1:
                d = point(dim, -2, 2)
                if dot(n, d) == 0:
                    continue
                p, q = sub(x0, mul(d, dyadic(0.1, 1))), add(x0, mul(d, dyadic(0.1, 1)))
            else:
                # A direction orthogonal to n (exact): swap two components.
                if dim == 1:
                    continue
                k1 = (k0 + 1) % dim
                d = [Fr(0)] * dim
                d[k0], d[k1] = -n[k1], n[k0]
                if all(v == 0 for v in d):
                    continue
                p, q = sub(x0, mul(d, dyadic(0.2, 1))), add(x0, mul(d, dyadic(0.2, 1)))
                if c % 4 == 2:  # off the plane
                    p, q = add(p, mul(n, Fr(1, 4))), add(q, mul(n, Fr(1, 4)))
                elif c % 4 == 3:  # crossing segment moved to one side
                    d = point(dim, -2, 2)
                    if dot(n, d) == 0:
                        continue
                    p, q = x0, add(x0, d)
                    side = Fr(1, 2) * (1 if dot(n, d) > 0 else -1)
                    p, q = add(p, mul(n, side)), add(q, mul(n, side))
            if not all(is_dyadic(v) for v in p + q):
                continue
            dd = sub(q, p)
            sine = abs(D(dot(n, dd))) / dnorm(n) / dnorm(dd)
            if 0 < sine < D(THETA):
                continue
            for k in SCALES:
                P, Q, B = scaled(p, k), scaled(q, k), b * Fr(2) ** k
                un = dnorm(n)
                dp = (dot(n, P) - B)
                dq = (dot(n, Q) - B)
                S = max(D(maxabs(P)), D(maxabs(Q)), abs(D(B)) / un)
                band = D(TAU) * S
                if dp == 0 and dq == 0:
                    kind, pts = 2, [P, Q]
                elif dp == 0 or dq == 0:
                    kind, pts = 1, [P, P] if dp == 0 else [Q, Q]
                elif (dp < 0) != (dq < 0):
                    t = dp / (dp - dq)
                    x = add(P, mul(sub(Q, P), t))
                    kind, pts = 1, [x, x]
                else:
                    if min(abs(D(dp)), abs(D(dq))) / un <= 2 * band:
                        continue
                    kind, pts = 0, [[Fr(0)] * dim] * 2
                unit = [D(c) / un for c in n]
                rows = (f"    {{{dim}, {arr(n)}, {h(B)}, {arr(unit)}, {h(D(B) / un)}, {arr(P)}, {arr(Q)}, "
                        f"{KIND[kind]}, {pair(pts)}}},")
                planes.append(rows)
        # Two segments: crossing at an interior point, touching at an end,
        # disjoint, and parallel (collinear overlap, touching, apart).
        for c in range(10):
            d1, d2 = point(dim, -2, 2), point(dim, -2, 2)
            X = point(dim, -3, 3)
            mode = c % 5
            if dim == 1:
                mode = 3 + (c % 2)
            if mode in (3, 4):
                d2 = mul(d1, dyadic(-2, 2, 3))
            if all(v == 0 for v in d1) or all(v == 0 for v in d2):
                continue
            if mode == 0:  # interior crossing
                p1, q1 = sub(X, mul(d1, dyadic(0.2, 1))), add(X, mul(d1, dyadic(0.2, 1)))
                p2, q2 = sub(X, mul(d2, dyadic(0.2, 1))), add(X, mul(d2, dyadic(0.2, 1)))
            elif mode == 1:  # T junction: the second segment ends on the first
                p1, q1 = sub(X, mul(d1, dyadic(0.2, 1))), add(X, mul(d1, dyadic(0.2, 1)))
                p2, q2 = X, add(X, d2)
            elif mode == 2:  # lines cross outside the second segment
                p1, q1 = sub(X, mul(d1, dyadic(0.2, 1))), add(X, mul(d1, dyadic(0.2, 1)))
                p2, q2 = add(X, mul(d2, dyadic(0.3, 1))), add(X, mul(d2, dyadic(1.2, 2)))
                if dim == 3:  # and lift it off the first line
                    off = cross(d1, d2)
                    p2, q2 = add(p2, mul(off, Fr(1, 8))), add(q2, mul(off, Fr(1, 8)))
            elif mode == 3:  # collinear, overlapping
                p1, q1 = X, add(X, d1)
                p2, q2 = add(X, mul(d1, dyadic(0.25, 0.75))), add(X, mul(d1, dyadic(1.25, 2)))
            else:  # collinear, touching at q1, or apart
                p1, q1 = X, add(X, d1)
                far = dyadic(1.5, 2) if c % 3 == 0 else Fr(1)
                p2, q2 = add(X, mul(d1, far)), add(X, mul(d1, far + dyadic(0.5, 1)))
            if not all(is_dyadic(v) for v in p1 + q1 + p2 + q2):
                continue
            if p1 == q1 or p2 == q2:
                continue
            a, b = sub(q1, p1), sub(q2, p2)
            if dim >= 2:
                cr = cross(a + [Fr(0)] * (3 - dim), b + [Fr(0)] * (3 - dim))
                sine = dnorm(cr) / dnorm(a) / dnorm(b)
                if 0 < sine < D(THETA):
                    continue
            for k in SCALES:
                P1, Q1, P2, Q2 = (scaled(v, k) for v in (p1, q1, p2, q2))
                S = max(maxabs(v) for v in (P1, Q1, P2, Q2))
                band = TAU * S
                if mode in (0, 1):
                    x = scaled(X, k)
                    kind, pts = 1, [x, x]
                elif mode == 2:
                    if seg_dist2(P1, Q1, P2, Q2) <= (2 * band) ** 2:
                        continue
                    kind, pts = 0, [[Fr(0)] * dim] * 2
                else:
                    A = sub(Q1, P1)
                    AA = dot(A, A)
                    ta, tb = dot(sub(P2, P1), A) / AA, dot(sub(Q2, P1), A) / AA
                    lo2, hi2 = min(ta, tb), max(ta, tb)
                    lo, hi = max(Fr(0), lo2), min(Fr(1), hi2)
                    if lo > hi:
                        gap = (lo - hi) ** 2 * AA
                        if gap <= (2 * band) ** 2:
                            continue
                        kind, pts = 0, [[Fr(0)] * dim] * 2
                    else:
                        lp = (P2 if ta <= tb else Q2) if lo2 > 0 else P1
                        hp = (Q2 if ta <= tb else P2) if hi2 < 1 else Q1
                        if lo == hi:
                            kind, pts = 1, [lp, lp]
                        elif (hi - lo) ** 2 * AA > (2 * band) ** 2:
                            kind, pts = 2, [lp, hp]
                        else:
                            continue
                pairs.append(f"    {{{dim}, {arr(P1)}, {arr(Q1)}, {arr(P2)}, {arr(Q2)}, {KIND[kind]}, "
                             f"{pair(pts)}}},")
    emit("struct SegmentPlaneCase {\n  int dim;\n  double normal[3];\n  double offset;\n"
         "  double unit_normal[3];\n  double unit_offset;\n  double p[3], q[3];\n  IntersectionKind kind;\n  double points[2][3];\n};")
    emit("inline constexpr SegmentPlaneCase kSegmentPlaneCases[] = {")
    out.extend(planes)
    emit("};\n")
    emit("struct SegmentPairCase {\n  int dim;\n  double p1[3], q1[3], p2[3], q2[3];\n"
         "  IntersectionKind kind;\n  double points[2][3];\n};")
    emit("inline constexpr SegmentPairCase kSegmentPairCases[] = {")
    out.extend(pairs)
    emit("};\n")


def pair(pts):
    return "{" + arr(pts[0]) + ", " + arr(pts[1]) + "}"


def main():
    emit("// SPDX-License-Identifier: Apache-2.0")
    emit("// Generated by tests/reference/make_reference.py (python3 -I); do not edit.")
    emit("// The fixed reference cases of kernels.mesh.geometry: inputs (dyadic, exact")
    emit("// as doubles) and expected values computed independently of the code under")
    emit("// test (exact rationals, or 60-digit decimals), rounded to the nearest double.")
    emit("#ifndef IMCE_KERNELS_MESH_GEOMETRY_TESTS_REFERENCE_CASES_H_")
    emit("#define IMCE_KERNELS_MESH_GEOMETRY_TESTS_REFERENCE_CASES_H_\n")
    emit('#include "imce/kernels/mesh/segment_intersection.h"')
    emit('#include "imce/kernels/mesh/shapes.h"\n')
    emit("namespace imce::geometry_reference {\n")
    emit("// Expected values may lie near mathematical constants by chance, and the")
    emit("// layout of test data does not matter.")
    emit("// NOLINTBEGIN(modernize-use-std-numbers,clang-analyzer-optin.performance.Padding)\n")
    orthotope_cases()
    simplex_cases()
    round_cases()
    polytope_cases()
    segment_cases()
    emit("// NOLINTEND(modernize-use-std-numbers,clang-analyzer-optin.performance.Padding)\n")
    emit("}  // namespace imce::geometry_reference\n")
    emit("#endif  // IMCE_KERNELS_MESH_GEOMETRY_TESTS_REFERENCE_CASES_H_")
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "reference_cases.h")
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(out) + "\n")


if __name__ == "__main__":
    main()
