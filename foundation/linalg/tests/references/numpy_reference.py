# SPDX-License-Identifier: Apache-2.0
"""NumPy references for the tests of foundation.linalg (CTX-F-LINALG A1).

Writes tests/numpy_reference.h: fixed inputs (drawn once from a seeded
NumPy generator) and the results NumPy computes for them, every double as
the 64-bit pattern of its IEEE 754 binary64 value, so that the C++ tests
read exact values and need no Python. Each NumPy result is also checked here against exact arithmetic
(fractions.Fraction, and 80-digit decimals for square roots) and must lie
within 1e-15 relative of it, so a wrong reference fails before it is
written.

    uv run --no-project --with numpy==2.5.5 python numpy_reference.py
        writes the header next to this directory's parent
    ... numpy_reference.py --check
        regenerates it and fails unless the values equal the header's
        (the line naming the versions is not compared)

The references are computed by NumPy, not by the code under test: dot is
numpy.dot, asum numpy.sum(numpy.abs(x)), nrm2 numpy.linalg.norm (for the two
cases whose squares overflow or underflow, numpy.hypot.reduce, as NumPy's
norm squares without scaling), iamax numpy.argmax(numpy.abs(x)) (-1 when
empty), axpy alpha * x + y, scal alpha * x and the tridiagonal solution
numpy.linalg.solve of the dense matrix.
"""

import argparse
import decimal
import math
import pathlib
import platform
import struct
import sys
from fractions import Fraction

import numpy as np

SEED = 20261213
HEADER = pathlib.Path(__file__).resolve().parent.parent / "numpy_reference.h"
EXACT_TOLERANCE = 1e-15
VERSION_PREFIX = "// Generated with NumPy "


def bits(value):
    value = float(value)
    if math.isnan(value) or math.isinf(value):
        raise ValueError("references are finite")
    return f"0x{struct.unpack('<Q', struct.pack('<d', value))[0]:016x}"


def hex_literal(value):
    return f"Value({bits(value)})"


def vector_literal(values):
    return "Values({" + ", ".join(bits(v) for v in values) + "})"


def relative(value, exact):
    exact = Fraction(exact)
    difference = abs(Fraction(value) - exact)
    if difference == 0:
        return 0.0
    return float("inf") if exact == 0 else float(difference / abs(exact))


def exact_sqrt(fraction):
    with decimal.localcontext() as context:
        context.prec = 80
        return decimal.Decimal(fraction.numerator).sqrt() / decimal.Decimal(
            fraction.denominator
        ).sqrt()


def check(name, what, value, exact):
    error = relative(value, exact)
    if error > EXACT_TOLERANCE:
        raise SystemExit(f"{name} {what}: NumPy is {error:.3g} from exact")


def check_vector(name, what, values, exact_values):
    scale = max((abs(Fraction(e)) for e in exact_values), default=Fraction(0))
    for value, exact in zip(values, exact_values, strict=True):
        difference = abs(Fraction(float(value)) - exact)
        if scale == 0:
            if difference != 0:
                raise SystemExit(f"{name} {what}: NumPy is not exactly zero")
        elif difference / scale > Fraction(EXACT_TOLERANCE):
            raise SystemExit(f"{name} {what}: NumPy is far from exact")


def vector_cases(rng):
    def uniform(low, high, n):
        return rng.uniform(low, high, n)

    return [
        ("empty", np.zeros(0), np.zeros(0), 1.5),
        ("single", np.array([-2.5]), np.array([4.0]), 3.0),
        ("n7_mixed", uniform(-1, 1, 7), uniform(0.5, 2, 7), -0.75),
        ("n64_positive", uniform(0.5, 2, 64), uniform(0.5, 2, 64), 1.25),
        ("n257_positive", uniform(0.5, 2, 257), uniform(0.5, 2, 257), 0.3),
        (
            "n100_scaled",
            uniform(-1, 1, 100) * 10.0 ** uniform(-3, 3, 100),
            uniform(0.5, 2, 100),
            2.0,
        ),
        ("tie", np.array([1.0, -3.0, 3.0, 2.0]), np.ones(4), 0.5),
        ("huge", np.array([3e300, -4e300]), np.array([1.0, 1.0]), 0.5),
        ("tiny", np.array([3e-300, 4e-300]), np.array([1.0, 1.0]), 2.0),
    ]


def vector_entry(name, x, y, alpha):
    n = len(x)
    dot = float(np.dot(x, y))
    asum = float(np.sum(np.abs(x)))
    largest = float(np.max(np.abs(x))) if n else 0.0
    if n and (largest > 1e150 or largest < 1e-150):
        nrm2 = float(np.hypot.reduce(x))
    else:
        nrm2 = float(np.linalg.norm(x))
    iamax = int(np.argmax(np.abs(x))) if n else -1
    axpy = alpha * x + y
    scal = alpha * x

    fx = [Fraction(float(v)) for v in x]
    fy = [Fraction(float(v)) for v in y]
    exact_dot = sum((a * b for a, b in zip(fx, fy, strict=True)), Fraction(0))
    exact_asum = sum((abs(a) for a in fx), Fraction(0))
    exact_square = sum((a * a for a in fx), Fraction(0))
    if not n:
        # The empty sums are exactly 0 and there is no largest element.
        if (dot, asum, nrm2, iamax) != (0.0, 0.0, 0.0, -1):
            raise SystemExit(f"{name}: empty results are not 0, 0, 0, -1")
    else:
        check(name, "dot", dot, exact_dot)
        check(name, "asum", asum, exact_asum)
        with decimal.localcontext() as context:
            context.prec = 80
            norm = exact_sqrt(exact_square)
            if abs(decimal.Decimal(nrm2) - norm) / norm > decimal.Decimal(
                EXACT_TOLERANCE
            ):
                raise SystemExit(f"{name} nrm2: far from exact")
        magnitudes = [abs(a) for a in fx]
        if iamax != magnitudes.index(max(magnitudes)):
            raise SystemExit(f"{name} iamax: not the first largest")
    falpha = Fraction(alpha)
    check_vector(
        name, "axpy", axpy, [falpha * a + b for a, b in zip(fx, fy, strict=True)]
    )
    check_vector(name, "scal", scal, [falpha * a for a in fx])
    return (
        f'      {{"{name}", {vector_literal(x)},\n'
        f"       {vector_literal(y)},\n"
        f"       {hex_literal(alpha)}, {hex_literal(dot)}, {hex_literal(asum)},\n"
        f"       {hex_literal(nrm2)}, {iamax},\n"
        f"       {vector_literal(axpy)},\n"
        f"       {vector_literal(scal)}}},\n"
    )


def tridiagonal_cases(rng):
    cases = []
    for n in (1, 2, 3, 10, 100):
        lower = rng.uniform(-1, 1, n - 1)
        upper = rng.uniform(-1, 1, n - 1)
        diagonal = 4.0 + rng.uniform(0, 1, n)
        rhs = rng.uniform(-1, 1, n)
        cases.append((f"dominant_n{n}", lower, diagonal, upper, rhs))
    # Not diagonally dominant; the pivots are 1 and 4 - 3 * 2 = -2.
    cases.append(
        (
            "not_dominant_n2",
            np.array([3.0]),
            np.array([1.0, 4.0]),
            np.array([2.0]),
            np.array([5.0, 6.0]),
        )
    )
    return cases


def exact_tridiagonal(lower, diagonal, upper, rhs):
    n = len(diagonal)
    ell = [Fraction(float(v)) for v in lower]
    b = [Fraction(float(v)) for v in diagonal]
    u = [Fraction(float(v)) for v in upper]
    d = [Fraction(float(v)) for v in rhs]
    w = [Fraction(0)] * n
    beta = b[0]
    d[0] /= beta
    for i in range(1, n):
        w[i - 1] = u[i - 1] / beta
        beta = b[i] - ell[i - 1] * w[i - 1]
        d[i] = (d[i] - ell[i - 1] * d[i - 1]) / beta
    for i in range(n - 2, -1, -1):
        d[i] -= w[i] * d[i + 1]
    return d


def tridiagonal_entry(name, lower, diagonal, upper, rhs):
    n = len(diagonal)
    dense = np.diag(diagonal)
    if n > 1:
        dense += np.diag(lower, -1) + np.diag(upper, 1)
    solution = np.linalg.solve(dense, rhs)
    check_vector(
        name, "solution", solution, exact_tridiagonal(lower, diagonal, upper, rhs)
    )
    return (
        f'      {{"{name}", {vector_literal(lower)},\n'
        f"       {vector_literal(diagonal)},\n"
        f"       {vector_literal(upper)},\n"
        f"       {vector_literal(rhs)},\n"
        f"       {vector_literal(solution)}}},\n"
    )


def generate():
    rng = np.random.default_rng(SEED)
    vectors = "".join(vector_entry(*case) for case in vector_cases(rng))
    systems = "".join(tridiagonal_entry(*case) for case in tridiagonal_cases(rng))
    return f"""// SPDX-License-Identifier: Apache-2.0
{VERSION_PREFIX}{np.__version__}, Python {platform.python_version()}
// by tests/references/numpy_reference.py (seed {SEED}); do not edit. The
// inputs and the NumPy results of the BLAS level 1 and tridiagonal tests,
// each NumPy result checked there against exact arithmetic to 1e-15
// relative.
// clang-format off
#ifndef IMCE_FOUNDATION_LINALG_TESTS_NUMPY_REFERENCE_H_
#define IMCE_FOUNDATION_LINALG_TESTS_NUMPY_REFERENCE_H_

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

// A vector case: inputs x, y and alpha and the NumPy results.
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

// A tridiagonal system and its NumPy solution.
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

#endif  // IMCE_FOUNDATION_LINALG_TESTS_NUMPY_REFERENCE_H_
// clang-format on
"""


def without_versions(text):
    return [line for line in text.splitlines() if not line.startswith(VERSION_PREFIX)]


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true")
    arguments = parser.parse_args()
    text = generate()
    if arguments.check:
        if without_versions(HEADER.read_text()) != without_versions(text):
            print(f"{HEADER} differs from a regeneration", file=sys.stderr)
            return 1
        print(f"{HEADER} matches")
        return 0
    HEADER.write_text(text)
    print(f"wrote {HEADER}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
