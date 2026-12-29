# SPDX-License-Identifier: Apache-2.0
"""Exact reference matrices of the preconditioners of CTX-K-PRECOND.

For small fixture matrices A this script forms, in exact rational
arithmetic (fractions.Fraction, standard library only, no IMCE code), the
matrix M ~ A^-1 that each preconditioner of kernels/algebra/precondition
applies, from the textbook definition stated below for each one, and
writes them as the C++ header tests/precondition_cases.h. Run with
--check <header> (the ctest imce.kernels.algebra.precondition.cases) it
recomputes everything and requires the committed header to be exactly
this output, so the expected values of the C++ tests come from this
independent computation, never from the code under test.

Definitions (A = D + L + U, D its diagonal, L and U its strict lower and
upper parts; "stored" means present in the CSR pattern, the fixtures
store exactly their nonzero entries):

- Jacobi: M = D^-1.
- Block Jacobi(s): M = blockdiag(A_kk)^-1 over the diagonal blocks of
  rows and columns [k s, min((k + 1) s, n)).
- SSOR(omega): M = omega (2 - omega) (D + omega U)^-1 D (D + omega L)^-1.
- ILU(0): A ~ L U with unit lower L and upper U restricted to the pattern
  of A (IKJ elimination, updates outside the pattern dropped),
  M = U^-1 L^-1.
- ILUT(tau, p): Saad's ILUT (Iterative Methods for Sparse Linear Systems,
  2nd ed., Algorithm 10.6) row by row: w = row i of A, t = tau ||a_i||_2;
  for k < i in increasing order with w_k != 0: w_k = w_k / u_kk, dropped
  (set to 0) when |w_k| < t, otherwise w = w - w_k u_k (the strict upper
  part of row k of U); then every off-diagonal entry with |w_j| < t or
  w_j = 0 is dropped, the p largest in magnitude (ties: the smaller
  column) of the strict lower and of the strict upper part are kept, and
  the diagonal always. M = U^-1 L^-1.
- IC(0): the incomplete Cholesky factor L of the symmetric matrix defined
  by the lower triangle of A, restricted to its pattern. It is computed
  here as the incomplete L D L^T with the same pattern (L unit lower,
  rational), whose dropping is the same, so M = L^-T D^-1 L^-1 exactly.
- Chebyshev(lambda_min, lambda_max, k): M = p(A) with p the polynomial
  of degree k - 1 for which 1 - lambda p(lambda) =
  T_k((theta - lambda) / delta) / T_k(theta / delta), theta and delta the
  centre and half width of [lambda_min, lambda_max].
- SPAI: column j of M minimises ||A m_j - e_j||_2 over m_j supported on
  the pattern of column j of A; computed from the normal equations.

The ILUT cases are chosen so that no decision is close: every magnitude
|w| compared with the threshold t differs from it by at least a factor
1.02 (checked exactly on squares, |w|^2 against 1.02^2 t^2, as t^2 =
tau^2 sum a_ij^2 is rational), every kept magnitude at the cut of the p
largest exceeds the first dropped one by that factor, and no entry
cancels to exactly zero, so rounding cannot change the pattern of the
factors. The exceptions are exact ties at the cut between two entries of
A that the elimination did not change, which are exact in floating point
too and where the tie rule keeps the smaller column; the script requires
them to be exactly these two: F1 row 0 with tau = 0, p = 1 (columns 1 and
3, both -1) and F4 row 1 with tau = 1/8, p = 1 (columns 2 and 4, both -1,
after its multiplier -1/6 was dropped).

The entries count is that of the stored entries of the preconditioner as
PreconditionerReport::entries states it.
"""

from __future__ import annotations

import sys
from fractions import Fraction as Q

MARGIN = Q(102, 100)
# Exact ties at the selection cut of ILUT (fixture, tau, p, row): the only
# ones the cases contain, checked to be exactly these.
EXPECTED_TIES = {("F1", Q(0), 1, 0), ("F4", Q(1, 8), 1, 1)}
TIES = set()


# ------------------------------------------------------------ matrices


def mat(rows):
    return [[Q(v) for v in r] for r in rows]


def identity(n):
    return [[Q(1) if i == j else Q(0) for j in range(n)] for i in range(n)]


def mul(a, b):
    n, m, p = len(a), len(b), len(b[0])
    return [[sum((a[i][k] * b[k][j] for k in range(m)), Q(0)) for j in range(p)]
            for i in range(n)]


def add(a, b, s=Q(1)):
    return [[a[i][j] + s * b[i][j] for j in range(len(a[0]))]
            for i in range(len(a))]


def scale(a, s):
    return [[s * v for v in r] for r in a]


def transpose(a):
    return [list(r) for r in zip(*a)]


def inverse(a):
    """Gauss-Jordan in exact arithmetic (a must be nonsingular)."""
    n = len(a)
    w = [list(a[i]) + identity(n)[i] for i in range(n)]
    for c in range(n):
        p = next(r for r in range(c, n) if w[r][c] != 0)
        w[c], w[p] = w[p], w[c]
        piv = w[c][c]
        w[c] = [v / piv for v in w[c]]
        for r in range(n):
            if r != c and w[r][c] != 0:
                f = w[r][c]
                w[r] = [w[r][j] - f * w[c][j] for j in range(2 * n)]
    return [r[n:] for r in w]


def pattern(a):
    return [[j for j in range(len(a)) if a[i][j] != 0] for i in range(len(a))]


def stored(a):
    return sum(1 for r in a for v in r if v != 0)


# ------------------------------------------------------- the methods


def jacobi(a):
    n = len(a)
    m = [[Q(0)] * n for _ in range(n)]
    for i in range(n):
        assert a[i][i] != 0
        m[i][i] = 1 / a[i][i]
    return m, n


def block_jacobi(a, s):
    n = len(a)
    m = [[Q(0)] * n for _ in range(n)]
    entries = 0
    for start in range(0, n, s):
        end = min(start + s, n)
        block = [row[start:end] for row in a[start:end]]
        inv = inverse(block)
        for i in range(end - start):
            for j in range(end - start):
                m[start + i][start + j] = inv[i][j]
        entries += (end - start) ** 2
    return m, entries


def ssor(a, omega):
    n = len(a)
    d = [[a[i][j] if i == j else Q(0) for j in range(n)] for i in range(n)]
    low = [[a[i][j] if j < i else Q(0) for j in range(n)] for i in range(n)]
    up = [[a[i][j] if j > i else Q(0) for j in range(n)] for i in range(n)]
    lower = add(d, low, omega)
    upper = add(d, up, omega)
    m = mul(mul(inverse(upper), d), inverse(lower))
    return scale(m, omega * (2 - omega)), stored(a)


def ilu0(a):
    n = len(a)
    w = [list(r) for r in a]
    pat = [set(p) for p in pattern(a)]
    for i in range(n):
        for k in sorted(c for c in pat[i] if c < i):
            assert w[k][k] != 0
            w[i][k] = w[i][k] / w[k][k]
            for j in sorted(c for c in pat[k] if c > k):
                if j in pat[i]:
                    w[i][j] -= w[i][k] * w[k][j]
        assert i in pat[i] and w[i][i] != 0
    lo = [[w[i][j] if j < i else (Q(1) if i == j else Q(0)) for j in range(n)]
          for i in range(n)]
    up = [[w[i][j] if j >= i else Q(0) for j in range(n)] for i in range(n)]
    for i in range(n):
        for j in range(n):
            if j not in pat[i]:
                assert (j == i and lo[i][j] == 1) or (lo[i][j] == 0 and up[i][j] == 0)
    return mul(inverse(up), inverse(lo)), stored(a)


def far(x, t2):
    """|x| and t differ by the factor MARGIN (or t = 0 and x != 0),
    compared on squares: |x|^2 versus MARGIN^2 t^2."""
    x2 = x * x
    if t2 == 0:
        return x2 > 0
    m2 = MARGIN * MARGIN
    return x2 >= m2 * t2 or x2 * m2 <= t2


def ilut(a, tau, p, name=""):
    n = len(a)
    lrows, urows = [], []  # dict col -> value
    for i in range(n):
        w = {j: a[i][j] for j in range(n) if a[i][j] != 0}
        t2 = tau * tau * sum((v * v for v in w.values()), Q(0))
        done = set()
        while True:
            pending = [k for k in w if k < i and k not in done]
            if not pending:
                break
            k = min(pending)
            done.add(k)
            if w[k] == 0:
                continue
            w[k] = w[k] / urows[k][k]
            assert far(w[k], t2), ("close drop decision", i, k)
            if w[k] * w[k] < t2:
                w[k] = Q(0)
                continue
            for j, u in urows[k].items():
                if j > k:
                    w[j] = w.get(j, Q(0)) - w[k] * u
                    assert w[j] != 0, ("cancellation", i, j)
        diag = w.get(i, Q(0))
        assert diag != 0
        keep_l = [(j, v) for j, v in w.items() if j < i and v != 0 and v * v >= t2]
        keep_u = [(j, v) for j, v in w.items() if j > i and v != 0 and v * v >= t2]
        for j, v in w.items():
            if j != i and v != 0:
                assert far(v, t2), ("close final drop", i, j)
        lrow, urow = {}, {i: diag}
        for part, dest in ((keep_l, lrow), (keep_u, urow)):
            part.sort(key=lambda e: (-abs(e[1]), e[0]))
            if len(part) > p:
                if p > 0:
                    (j0, v0), (j1, v1) = part[p - 1], part[p]
                    # An exact tie between entries of A that elimination
                    # did not change is exact in floating point too (the
                    # smaller column is kept); any other cut has the margin.
                    tie = (abs(v0) == abs(v1) and v0 == a[i][j0]
                           and v1 == a[i][j1])
                    assert tie or abs(v0) >= MARGIN * abs(v1), ("close cut", i)
                    if tie:
                        TIES.add((name, tau, p, i))
                part = part[:p]
            for j, v in part:
                dest[j] = v
        lrows.append(lrow)
        urows.append(urow)
    lo = [[lrows[i].get(j, Q(1) if i == j else Q(0)) for j in range(n)]
          for i in range(n)]
    up = [[urows[i].get(j, Q(0)) for j in range(n)] for i in range(n)]
    entries = sum(len(r) for r in lrows) + sum(len(r) for r in urows)
    return mul(inverse(up), inverse(lo)), entries


def ic0(a):
    n = len(a)
    pat = [set(j for j in range(i + 1) if a[i][j] != 0) for i in range(n)]
    lo = [[Q(0)] * n for _ in range(n)]
    d = [Q(0)] * n
    for i in range(n):
        assert i in pat[i]
        for j in sorted(c for c in pat[i] if c < i):
            s = a[i][j] - sum((lo[i][k] * d[k] * lo[j][k] for k in range(j)), Q(0))
            lo[i][j] = s / d[j]
        lo[i][i] = Q(1)
        d[i] = a[i][i] - sum((lo[i][k] * lo[i][k] * d[k] for k in range(i)), Q(0))
        assert d[i] > 0
    dinv = [[1 / d[i] if i == j else Q(0) for j in range(n)] for i in range(n)]
    linv = inverse(lo)
    m = mul(mul(transpose(linv), dinv), linv)
    return m, sum(len(p) for p in pat)


def chebyshev(a, lmin, lmax, k):
    theta = (lmax + lmin) / 2
    delta = (lmax - lmin) / 2
    # Polynomials as coefficient lists in lambda; s(lambda) = (theta -
    # lambda) / delta.
    s = [theta / delta, -1 / delta]

    def pmul(p, q):
        r = [Q(0)] * (len(p) + len(q) - 1)
        for i, x in enumerate(p):
            for j, y in enumerate(q):
                r[i + j] += x * y
        return r

    def padd(p, q, c=Q(1)):
        r = [Q(0)] * max(len(p), len(q))
        for i, x in enumerate(p):
            r[i] += x
        for i, y in enumerate(q):
            r[i] += c * y
        return r

    t_prev, t_cur = [Q(1)], s
    for _ in range(1, k):
        t_prev, t_cur = t_cur, padd(pmul([Q(2)], pmul(s, t_cur)), t_prev, Q(-1))
    tk_sigma = t_cur[0]  # T_k(s(0)) = T_k(theta / delta)
    r = [c / tk_sigma for c in t_cur]  # r(0) = 1
    assert r[0] == 1
    one_minus = padd([Q(1)], r, Q(-1))  # 1 - r, zero constant term
    assert one_minus[0] == 0
    poly = one_minus[1:]  # p = (1 - r) / lambda
    n = len(a)
    m = [[Q(0)] * n for _ in range(n)]
    for c in reversed(poly):  # Horner
        m = add(mul(m, a), scale(identity(n), c))
    return m, 0


def spai(a):
    n = len(a)
    m = [[Q(0)] * n for _ in range(n)]
    for j in range(n):
        rows_j = [i for i in range(n) if a[i][j] != 0]
        rows_i = sorted({r for c in rows_j for r in range(n) if a[r][c] != 0})
        b = [[a[r][c] for c in rows_j] for r in rows_i]
        e = [[Q(1) if r == j else Q(0)] for r in rows_i]
        bt = transpose(b)
        sol = mul(inverse(mul(bt, b)), mul(bt, e))
        for idx, c in enumerate(rows_j):
            m[c][j] = sol[idx][0]
    return m, stored(a)


# ------------------------------------------------------------ fixtures

F1 = mat([[4, -1, 0, -1],
          [-2, 5, -1, 0],
          [0, -1, 6, -2],
          [-1, 0, -3, 7]])
F2 = mat([[4, -1, -1, 0],
          [-1, 4, 0, -1],
          [-1, 0, 4, -1],
          [0, -1, -1, 4]])
F3 = mat([[1, 2, 0, 0, 1],
          [3, 4, 1, 0, 0],
          [0, 1, 5, -2, 0],
          [0, 0, 1, 3, 0],
          [1, 0, 0, 1, 2]])
F4 = mat([[6, -1, 0, -2, 0],
          [-1, 5, -1, 0, -1],
          [0, -1, 4, 0, -1],
          [-2, 0, 0, 7, -2],
          [0, -1, -1, -2, 8]])
T4 = mat([[2, -1, 0, 0],
          [-1, 3, -1, 0],
          [0, -1, 2, -1],
          [0, 0, -1, 4]])
D4 = mat([[1, 0, 0, 0],
          [0, 2, 0, 0],
          [0, 0, 3, 0],
          [0, 0, 0, 4]])
B3 = mat([[2, 1, 0],
          [1, 1, 0],
          [0, 0, 3]])
# Its first block of order 2 has a zero leading pivot: an LU without row
# exchanges fails on it.
P3 = mat([[0, 2, 1],
          [3, 1, 0],
          [0, 1, 4]])
# F2's lower triangle with other upper values: IC(0) reads only the lower
# triangle, so it gives IC(0) of F2.
N4 = mat([[4, -3, 5, 0],
          [-1, 4, 0, 7],
          [-1, 0, 4, -2],
          [0, -1, -1, 4]])
FIXTURES = {"F1": F1, "F2": F2, "F3": F3, "F4": F4, "T4": T4, "D4": D4,
            "B3": B3, "P3": P3, "N4": N4}


def cases():
    """(method, fixture, parameters, m, entries, symmetric)."""
    out = []

    def case(method, fix, params, result, symmetric):
        m, entries = result
        out.append((method, fix, params, m, entries, symmetric))

    for f in ("F1", "F2", "F3"):
        case("jacobi", f, {}, jacobi(FIXTURES[f]), f == "F2")
    for f, s in (("F1", 1), ("F1", 2), ("F3", 2), ("F3", 3), ("F2", 4),
                 ("P3", 2)):
        case("block_jacobi", f, {"block_size": s},
             block_jacobi(FIXTURES[f], s), f == "F2")
    for f, w in (("F1", Q(1)), ("F1", Q(1, 2)), ("F2", Q(1)), ("F2", Q(3, 2)),
                 ("F4", Q(5, 4))):
        case("ssor", f, {"omega": w}, ssor(FIXTURES[f], w), f in ("F2", "F4"))
    for f in ("F1", "F2", "F3", "T4"):
        case("ilu0", f, {}, ilu0(FIXTURES[f]), False)
    for f, tau, p in (("F1", Q(0), 4), ("F1", Q(0), 1), ("F1", Q(1, 10), 4),
                      ("F3", Q(1, 4), 2), ("F3", Q(0), 0), ("F4", Q(1, 8), 1)):
        case("ilut", f, {"drop_tolerance": tau, "fill": p},
             ilut(FIXTURES[f], tau, p, f), False)
    assert TIES == EXPECTED_TIES, TIES
    for f in ("F2", "F4", "T4", "N4"):
        case("ic0", f, {}, ic0(FIXTURES[f]), True)
    for f, lo, hi, k in (("D4", Q(1), Q(4), 1), ("D4", Q(1), Q(4), 2),
                         ("D4", Q(1), Q(4), 3), ("D4", Q(1), Q(4), 5),
                         ("F2", Q(2), Q(6), 3), ("F2", Q(1), Q(8), 4)):
        case("chebyshev", f,
             {"lambda_min": lo, "lambda_max": hi, "degree": k},
             chebyshev(FIXTURES[f], lo, hi, k), True)
    for f in ("F1", "F2", "F3", "B3"):
        case("spai", f, {}, spai(FIXTURES[f]), False)
    return out


def self_checks():
    """Facts the definitions imply, checked on the exact matrices."""
    # Exact factorisations give the inverse.
    assert ilu0(T4)[0] == inverse(T4)
    assert ic0(T4)[0] == inverse(T4)
    assert ilut(F1, Q(0), 4)[0] == inverse(F1)
    assert block_jacobi(F2, 4)[0] == inverse(F2)
    assert spai(B3)[0] == inverse(B3)
    # IC(0) reads only the lower triangle; P3's first block needs pivoting.
    assert ic0(N4)[0] == ic0(F2)[0]
    assert P3[0][0] == 0
    # Block size 1 is Jacobi.
    assert block_jacobi(F1, 1)[0] == jacobi(F1)[0]
    # IC(0) and ILU(0) drop fill on F2 (they are not the inverse there).
    assert ic0(F2)[0] != inverse(F2)
    assert ilu0(F1)[0] != inverse(F1)
    # SSOR and IC(0) of a symmetric matrix are symmetric.
    for m in (ssor(F2, Q(3, 2))[0], ic0(F4)[0], chebyshev(F2, Q(1), Q(8), 4)[0]):
        assert m == transpose(m)
    # Chebyshev of degree 1 is the scaled identity 1 / theta.
    assert chebyshev(D4, Q(1), Q(4), 1)[0] == scale(identity(4), Q(2, 5))
    # On a diagonal matrix p(A) is diag(p(lambda_i)); check one value
    # against the closed form T_2(x) = 2 x^2 - 1.
    theta, delta = Q(5, 2), Q(3, 2)
    lam = Q(3)
    t2 = lambda x: 2 * x * x - 1
    p3 = (1 - t2((theta - lam) / delta) / t2(theta / delta)) / lam
    assert chebyshev(D4, Q(1), Q(4), 2)[0][2][2] == p3


def c_number(v):
    f = float(v)
    r = repr(f)
    if "e" not in r and "." not in r:
        r += ".0"
    return r


def wrap(values, indent):
    """The numbers as lines of at most 80 columns."""
    lines, line = [], indent
    for v in values:
        item = v + ","
        if len(line) + 1 + len(item) > 80 and line.strip():
            lines.append(line)
            line = indent
        line += ("" if line == indent else " ") + item
    if line.strip():
        lines.append(line)
    return lines


def render():
    self_checks()
    lines = [
        "// SPDX-License-Identifier: Apache-2.0",
        "// Generated by tests/references/precondition_cases.py; do not edit.",
        "// The exact matrices M of the preconditioners on small fixtures,",
        "// computed in rational arithmetic and rounded to double (see the",
        "// script for the definitions). imce.kernels.algebra.precondition.cases",
        "// checks that this file equals the script's output.",
        "#ifndef IMCE_KERNELS_ALGEBRA_PRECONDITION_TESTS_PRECONDITION_CASES_H_",
        "#define IMCE_KERNELS_ALGEBRA_PRECONDITION_TESTS_PRECONDITION_CASES_H_",
        "",
        "#include <cstddef>",
        "#include <cstdint>",
        "#include <span>",
        "",
        "namespace imce::precondition_cases {",
        "",
        "// A fixture matrix, by rows; a zero is an entry that is not stored.",
        "struct Fixture {",
        "  const char* name;",
        "  std::int64_t n;",
        "  std::span<const double> a;",
        "};",
        "",
        "// One preconditioner on one fixture: its parameters (unused ones 0),",
        "// the exact M by rows, PreconditionerReport::entries (0 for",
        "// Chebyshev, which has no report) and whether M is symmetric.",
        "struct Case {",
        "  const char* method;",
        "  const char* fixture;",
        "  std::int64_t block_size;",
        "  double omega;",
        "  double drop_tolerance;",
        "  std::int64_t fill;",
        "  double lambda_min;",
        "  double lambda_max;",
        "  std::int64_t degree;",
        "  std::span<const double> m;",
        "  std::int64_t entries;",
        "  bool symmetric;",
        "};",
        "",
        "// The data are numbers, not named constants, laid out by the script.",
        "// NOLINTBEGIN(modernize-use-std-numbers)",
        "// clang-format off",
        "",
    ]
    for name, a in FIXTURES.items():
        lines.append(f"inline constexpr double kFixture{name}[] = {{")
        lines += wrap([c_number(v) for r in a for v in r], "    ")
        lines.append("};")
    lines.append("")
    all_cases = cases()
    for k, (method, fix, params, m, entries, symmetric) in enumerate(all_cases):
        lines.append(f"inline constexpr double kCase{k}[] = {{")
        lines += wrap([c_number(v) for r in m for v in r], "    ")
        lines.append("};")
    lines += ["", "inline constexpr Fixture kFixtures[] = {"]
    for name, a in FIXTURES.items():
        lines.append(f'    {{"{name}", {len(a)}, kFixture{name}}},')
    lines += ["};", "", "inline constexpr Case kCases[] = {"]
    for k, (method, fix, params, m, entries, symmetric) in enumerate(all_cases):
        fields = [f'"{method}"', f'"{fix}"', str(params.get("block_size", 0)),
                  c_number(params.get("omega", 0)),
                  c_number(params.get("drop_tolerance", 0)),
                  str(params.get("fill", 0)),
                  c_number(params.get("lambda_min", 0)),
                  c_number(params.get("lambda_max", 0)),
                  str(params.get("degree", 0)), f"kCase{k}", str(entries),
                  "true" if symmetric else "false"]
        body = wrap(fields, "     ")
        body[0] = "    {" + body[0].lstrip()
        body[-1] = body[-1][:-1] + "},"
        lines += body
    lines += ["};", "", "// clang-format on", "// NOLINTEND(modernize-use-std-numbers)", "",
              "inline std::span<const Fixture> Fixtures() { return kFixtures; }",
              "inline std::span<const Case> Cases() { return kCases; }", "",
              "}  // namespace imce::precondition_cases", "",
              "#endif  // IMCE_KERNELS_ALGEBRA_PRECONDITION_TESTS_PRECONDITION_CASES_H_",
              ""]
    return "\n".join(lines)


def main(argv):
    text = render()
    if len(argv) == 3 and argv[1] == "--check":
        with open(argv[2], encoding="utf-8") as f:
            committed = f.read()
        if committed != text:
            print("precondition_cases.h differs from the script's output")
            return 1
        print(f"precondition_cases.h matches ({len(cases())} cases)")
        return 0
    if len(argv) == 1:
        sys.stdout.write(text)
        return 0
    print("usage: precondition_cases.py [--check <header>]")
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
