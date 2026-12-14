# SPDX-License-Identifier: Apache-2.0
"""Exact references for the tests of foundation.linalg (CTX-F-LINALG A1).

Writes tests/exact_reference.h: fixed inputs (drawn once from Python's
random.Random with a fixed seed) and the exact results for them, each
rounded once to the nearest double, every double as the 64-bit pattern of
its IEEE 754 binary64 value. The script uses the Python standard library
only. The inputs are doubles drawn in floating point (random.uniform,
scaled by powers of ten); from them on, the references are computed without
binary floating point:

    dot, asum, axpy, scal  exact rational sums and products (fractions),
                           rounded once (float of a Fraction is correctly
                           rounded)
    nrm2                   the square root of the exact sum of squares,
                           computed in 80-digit decimal arithmetic (exact
                           to far below half an ulp of a double), then
                           rounded
    iamax                  the first index of the largest exact magnitude
                           (-1 when empty)
    tridiagonal solution   exact rational elimination, checked by an exact
                           residual of zero, each component then rounded

    python3 exact_reference.py           writes the header
    python3 exact_reference.py --check   fails unless a regeneration equals
                                         the header (imce.foundation.linalg
                                         .references runs this)

The references never use the code under test, nor any binary
floating-point arithmetic that could share its rounding.
"""

import argparse
import decimal
import pathlib
import random
import struct
import sys
from fractions import Fraction

SEED = 20261214
HEADER = pathlib.Path(__file__).resolve().parent.parent / "exact_reference.h"


def bits(value):
    value = float(value)
    if value != value or value in (float("inf"), float("-inf")):
        raise ValueError("references are finite")
    return f"0x{struct.unpack('<Q', struct.pack('<d', value))[0]:016x}"


def scalar(value):
    return f"Value({bits(value)})"


def vector(values):
    return "Values({" + ", ".join(bits(v) for v in values) + "})"


def rounded(fraction):
    """The double nearest to `fraction` (ties to even)."""
    return float(Fraction(fraction))


def exact_norm(values):
    square = sum((Fraction(v) * Fraction(v) for v in values), Fraction(0))
    if square == 0:
        return 0.0
    with decimal.localcontext() as context:
        context.prec = 80
        root = decimal.Decimal(square.numerator).sqrt() / decimal.Decimal(
            square.denominator
        ).sqrt()
        # 80 digits leave the double rounding of str() far below half an
        # ulp of a double.
        return float(str(root))


def vector_cases(rng):
    def uniform(low, high, n):
        return [rng.uniform(low, high) for _ in range(n)]

    def scaled(n):
        return [rng.uniform(-1, 1) * 10.0 ** rng.uniform(-3, 3) for _ in range(n)]

    return [
        ("empty", [], [], 1.5),
        ("single", [-2.5], [4.0], 3.0),
        ("n7_mixed", uniform(-1, 1, 7), uniform(0.5, 2, 7), -0.75),
        ("n64_positive", uniform(0.5, 2, 64), uniform(0.5, 2, 64), 1.25),
        ("n257_positive", uniform(0.5, 2, 257), uniform(0.5, 2, 257), 0.3),
        ("n100_scaled", scaled(100), uniform(0.5, 2, 100), 2.0),
        ("tie", [1.0, -3.0, 3.0, 2.0], [1.0] * 4, 0.5),
        ("huge", [3e300, -4e300], [1.0, 1.0], 0.5),
        ("tiny", [3e-300, 4e-300], [1.0, 1.0], 2.0),
    ]


def vector_entry(name, x, y, alpha):
    fx = [Fraction(v) for v in x]
    fy = [Fraction(v) for v in y]
    fa = Fraction(alpha)
    dot = rounded(sum((a * b for a, b in zip(fx, fy, strict=True)), Fraction(0)))
    asum = rounded(sum((abs(a) for a in fx), Fraction(0)))
    nrm2 = exact_norm(x)
    magnitudes = [abs(a) for a in fx]
    iamax = magnitudes.index(max(magnitudes)) if fx else -1
    axpy = [rounded(fa * a + b) for a, b in zip(fx, fy, strict=True)]
    scal = [rounded(fa * a) for a in fx]
    if not fx and (dot, asum, nrm2, iamax) != (0.0, 0.0, 0.0, -1):
        raise SystemExit(f"{name}: empty results are not 0, 0, 0, -1")
    return (
        f'      {{"{name}", {vector(x)},\n'
        f"       {vector(y)},\n"
        f"       {scalar(alpha)}, {scalar(dot)}, {scalar(asum)},\n"
        f"       {scalar(nrm2)}, {iamax},\n"
        f"       {vector(axpy)},\n"
        f"       {vector(scal)}}},\n"
    )


def tridiagonal_cases(rng):
    cases = []
    for n in (1, 2, 3, 10, 100):
        lower = [rng.uniform(-1, 1) for _ in range(n - 1)]
        upper = [rng.uniform(-1, 1) for _ in range(n - 1)]
        diagonal = [4.0 + rng.uniform(0, 1) for _ in range(n)]
        rhs = [rng.uniform(-1, 1) for _ in range(n)]
        cases.append((f"dominant_n{n}", lower, diagonal, upper, rhs))
    # Not diagonally dominant; the pivots are 1 and 4 - 3 * 2 = -2.
    cases.append(("not_dominant_n2", [3.0], [1.0, 4.0], [2.0], [5.0, 6.0]))
    return cases


def exact_solution(lower, diagonal, upper, rhs):
    """The exact solution, by rational elimination, checked by its residual."""
    n = len(diagonal)
    ell = [Fraction(v) for v in lower]
    b = [Fraction(v) for v in diagonal]
    u = [Fraction(v) for v in upper]
    d = [Fraction(v) for v in rhs]
    w = [Fraction(0)] * n
    y = [Fraction(0)] * n
    beta = b[0]
    y[0] = d[0] / beta
    for i in range(1, n):
        w[i - 1] = u[i - 1] / beta
        beta = b[i] - ell[i - 1] * w[i - 1]
        if beta == 0:
            raise SystemExit("a reference system needs pivoting")
        y[i] = (d[i] - ell[i - 1] * y[i - 1]) / beta
    x = y[:]
    for i in range(n - 2, -1, -1):
        x[i] = y[i] - w[i] * x[i + 1]
    for i in range(n):
        row = b[i] * x[i]
        if i > 0:
            row += ell[i - 1] * x[i - 1]
        if i < n - 1:
            row += u[i] * x[i + 1]
        if row != d[i]:
            raise SystemExit("the exact solution has a nonzero residual")
    return x


def tridiagonal_entry(name, lower, diagonal, upper, rhs):
    solution = [rounded(v) for v in exact_solution(lower, diagonal, upper, rhs)]
    return (
        f'      {{"{name}", {vector(lower)},\n'
        f"       {vector(diagonal)},\n"
        f"       {vector(upper)},\n"
        f"       {vector(rhs)},\n"
        f"       {vector(solution)}}},\n"
    )


def generate():
    rng = random.Random(SEED)
    vectors = "".join(vector_entry(*case) for case in vector_cases(rng))
    systems = "".join(tridiagonal_entry(*case) for case in tridiagonal_cases(rng))
    return f"""// SPDX-License-Identifier: Apache-2.0
// Generated by tests/references/exact_reference.py (seed {SEED}); do not
// edit. The inputs and the exact results, each rounded once to the nearest
// double, of the BLAS level 1 and tridiagonal tests.
// clang-format off
#ifndef IMCE_FOUNDATION_LINALG_TESTS_EXACT_REFERENCE_H_
#define IMCE_FOUNDATION_LINALG_TESTS_EXACT_REFERENCE_H_

#include <bit>
#include <cstdint>
#include <initializer_list>
#include <vector>

#include "imce/foundation/core/types.h"

namespace imce::internal_linalg_test {{

// The double of the IEEE 754 binary64 bit pattern `bits`.
constexpr double Value(std::uint64_t bits) {{
  return std::bit_cast<double>(bits);
}}

// The doubles of the bit patterns `bits`.
inline std::vector<double> Values(std::initializer_list<std::uint64_t> bits) {{
  std::vector<double> values;
  values.reserve(bits.size());
  for (const std::uint64_t pattern : bits) {{
    values.push_back(Value(pattern));
  }}
  return values;
}}

// A vector case: inputs x, y and alpha and the exact results.
struct VectorCase {{
  const char* name;
  std::vector<double> x;
  std::vector<double> y;
  double alpha;
  double dot;
  double asum;
  double nrm2;
  index_t iamax;
  std::vector<double> axpy;  // alpha x + y
  std::vector<double> scal;  // alpha x
}};

// A tridiagonal system and its exact solution.
struct TridiagonalCase {{
  const char* name;
  std::vector<double> lower;
  std::vector<double> diagonal;
  std::vector<double> upper;
  std::vector<double> rhs;
  std::vector<double> solution;
}};

inline std::vector<VectorCase> VectorCases() {{
  return {{
{vectors}  }};
}}

inline std::vector<TridiagonalCase> TridiagonalCases() {{
  return {{
{systems}  }};
}}

}}  // namespace imce::internal_linalg_test

#endif  // IMCE_FOUNDATION_LINALG_TESTS_EXACT_REFERENCE_H_
// clang-format on
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true")
    arguments = parser.parse_args()
    data = generate().encode("utf-8")
    if arguments.check:
        if HEADER.read_bytes() != data:
            print(f"{HEADER.name} differs from a regeneration", file=sys.stderr)
            return 1
        print(f"{HEADER.name} matches a regeneration")
        return 0
    HEADER.write_bytes(data)
    print(f"wrote {HEADER.name}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
