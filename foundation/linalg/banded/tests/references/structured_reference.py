# SPDX-License-Identifier: Apache-2.0
"""Exact references for the tests of foundation/linalg/banded (CTX-F-BANDED A1).

Writes tests/structured_reference.h: fixed systems (drawn once from Python's
seeded random generator) and their exact solutions rounded to the nearest
double, every double as the 64-bit pattern of its IEEE 754 binary64 value,
so that the C++ tests read exact values and need no Python.

Each system is assembled as a dense matrix of fractions.Fraction (the inputs
are doubles, so the matrix is exact) and solved by Gaussian elimination in
exact rational arithmetic; the result does not depend on the order of the
operations, so it is independent of the code under test. The script also
computes the infinity-norm condition number of each matrix exactly (the
inverse in rational arithmetic) and requires it to be at most 100, so the
1e-13 relative tolerance of the tests is meaningful for a backward-stable
solve, and requires the cases that are said to need row interchanges to
have a zero on the diagonal.

Only the Python standard library is used:

    python3 structured_reference.py           writes the header next to
                                              this directory's parent
    python3 structured_reference.py --check   regenerates it and fails
                                              unless it equals the header
"""

import argparse
import math
import pathlib
import random
import struct
import sys
from fractions import Fraction

SEED = 20261223
HEADER = pathlib.Path(__file__).resolve().parent.parent / "structured_reference.h"
LARGEST_CONDITION = 100.0


def bits(value):
    value = float(value)
    if math.isnan(value) or math.isinf(value):
        raise ValueError("references are finite")
    return f"0x{struct.unpack('<Q', struct.pack('<d', value))[0]:016x}"


def vector_literal(values):
    return "Values({" + ", ".join(bits(v) for v in values) + "})"


def solve_exact(matrix, rhs):
    """Solves matrix x = rhs in exact rational arithmetic (any nonzero pivot)."""
    n = len(rhs)
    a = [[Fraction(v) for v in row] + [Fraction(rhs[i])] for i, row in enumerate(matrix)]
    for j in range(n):
        p = next((i for i in range(j, n) if a[i][j] != 0), None)
        if p is None:
            raise SystemExit("singular reference matrix")
        a[j], a[p] = a[p], a[j]
        for i in range(j + 1, n):
            f = a[i][j] / a[j][j]
            if f:
                for k in range(j, n + 1):
                    a[i][k] -= f * a[j][k]
    x = [Fraction(0)] * n
    for i in range(n - 1, -1, -1):
        s = a[i][n] - sum((a[i][k] * x[k] for k in range(i + 1, n)), Fraction(0))
        x[i] = s / a[i][i]
    return x


def condition(matrix):
    """The infinity-norm condition number, the inverse taken exactly."""
    n = len(matrix)
    norm = max(sum(abs(Fraction(v)) for v in row) for row in matrix)
    columns = [solve_exact(matrix, [1 if i == j else 0 for i in range(n)]) for j in range(n)]
    inverse_norm = max(sum(abs(columns[j][i]) for j in range(n)) for i in range(n))
    return float(norm * inverse_norm)


def checked_solution(name, matrix, rhs):
    if len(rhs) == 0:
        return []
    kappa = condition(matrix)
    if kappa > LARGEST_CONDITION:
        raise SystemExit(f"{name}: condition number {kappa:.3g} exceeds {LARGEST_CONDITION}")
    return [float(v) for v in solve_exact(matrix, rhs)]


def zeros(n):
    return [[0.0] * n for _ in range(n)]


# Banded systems: n rows, kl, ku, band storage (column by column, kl + ku + 1
# per column, a_ij at (ku + i - j) + j (kl + ku + 1); positions outside the
# matrix hold 0, which the solve does not read).
def banded_case(rng, name, n, kl, ku, dominant=True, zero_diagonal=()):
    matrix = zeros(n)
    for i in range(n):
        for j in range(max(0, i - kl), min(n, i + ku + 1)):
            matrix[i][j] = rng.uniform(-1, 1)
        if dominant:
            matrix[i][i] = (kl + ku + 1) + rng.uniform(0, 1)
    for i in zero_diagonal:
        matrix[i][i] = 0.0
    rows = kl + ku + 1
    band = [0.0] * (rows * n)
    for j in range(n):
        for i in range(max(0, j - ku), min(n, j + kl + 1)):
            band[(ku + i - j) + j * rows] = matrix[i][j]
    rhs = [rng.uniform(-1, 1) for _ in range(n)]
    return name, n, kl, ku, band, rhs, checked_solution(name, matrix, rhs)


def banded_cases(rng):
    cases = [
        banded_case(rng, "empty", 0, 0, 0),
        banded_case(rng, "n1", 1, 0, 0),
        banded_case(rng, "n5_kl1_ku2", 5, 1, 2),
        banded_case(rng, "n8_kl2_ku1", 8, 2, 1),
        banded_case(rng, "n10_kl3_ku3", 10, 3, 3),
        banded_case(rng, "n12_kl0_ku2", 12, 0, 2),
        banded_case(rng, "n12_kl2_ku0", 12, 2, 0),
        banded_case(rng, "n40_kl4_ku2", 40, 4, 2),
        banded_case(rng, "n4_full", 4, 3, 3),
    ]
    # Not diagonally dominant, with zeros on the diagonal: the elimination
    # must interchange rows. Drawn until the condition number is at most
    # LARGEST_CONDITION (the draws are fixed by the seed).
    for name, n, kl, ku, zero in (
        ("n9_kl2_ku1_pivoting", 9, 2, 1, (0, 4)),
        ("n16_kl3_ku2_pivoting", 16, 3, 2, (0, 7, 15)),
    ):
        while True:
            try:
                cases.append(banded_case(rng, name, n, kl, ku, False, zero))
                break
            except SystemExit:
                continue
    return cases


def banded_entry(case):
    name, n, kl, ku, band, rhs, solution = case
    return (
        f'      {{"{name}", {n}, {kl}, {ku},\n'
        f"       {vector_literal(band)},\n"
        f"       {vector_literal(rhs)},\n"
        f"       {vector_literal(solution)}}},\n"
    )


# Block-tridiagonal systems: block size m, N block rows, each block row by
# row.
def block_case(rng, name, m, blocks, pivoting=False):
    def block(scale_diagonal):
        b = [[rng.uniform(-1, 1) for _ in range(m)] for _ in range(m)]
        if scale_diagonal:
            for r in range(m):
                b[r][r] = 3 * m + rng.uniform(0, 1)
        return b

    lower = [block(False) for _ in range(blocks - 1)]
    diagonal = [block(True) for _ in range(blocks)]
    upper = [block(False) for _ in range(blocks - 1)]
    if pivoting:
        # The first diagonal entry of each diagonal block is 0 and its
        # first two rows are interchanged, so each Schur complement needs a
        # row interchange.
        for b in diagonal:
            b[0], b[1] = b[1], b[0]
            b[0][0] = 0.0
    n = m * blocks
    matrix = zeros(n)
    for i in range(blocks):
        for r in range(m):
            for c in range(m):
                matrix[i * m + r][i * m + c] = diagonal[i][r][c]
                if i > 0:
                    matrix[i * m + r][(i - 1) * m + c] = lower[i - 1][r][c]
                if i < blocks - 1:
                    matrix[i * m + r][(i + 1) * m + c] = upper[i][r][c]
    rhs = [rng.uniform(-1, 1) for _ in range(n)]

    def flat(blocks_list):
        return [v for b in blocks_list for row in b for v in row]

    return (
        name,
        m,
        flat(lower),
        flat(diagonal),
        flat(upper),
        rhs,
        checked_solution(name, matrix, rhs),
    )


def block_cases(rng):
    return [
        block_case(rng, "m1_n5", 1, 5),
        block_case(rng, "m2_n1", 2, 1),
        block_case(rng, "m2_n4", 2, 4),
        block_case(rng, "m3_n5", 3, 5),
        block_case(rng, "m4_n3", 4, 3),
        block_case(rng, "m3_n3_pivoting", 3, 3, pivoting=True),
    ]


def block_entry(case):
    name, m, lower, diagonal, upper, rhs, solution = case
    return (
        f'      {{"{name}", {m}, {vector_literal(lower)},\n'
        f"       {vector_literal(diagonal)},\n"
        f"       {vector_literal(upper)},\n"
        f"       {vector_literal(rhs)},\n"
        f"       {vector_literal(solution)}}},\n"
    )


# Cyclic tridiagonal systems: row i reads l_i x_{i-1} + b_i x_i + u_i x_{i+1}
# with indices modulo n; coefficients of the same unknown add.
def cyclic_matrix(lower, diagonal, upper):
    n = len(diagonal)
    matrix = [[Fraction(0)] * n for _ in range(n)]
    for i in range(n):
        matrix[i][(i - 1) % n] += Fraction(lower[i])
        matrix[i][i] += Fraction(diagonal[i])
        matrix[i][(i + 1) % n] += Fraction(upper[i])
    return matrix


def cyclic_case(rng, name, n):
    lower = [rng.uniform(-1, 1) for _ in range(n)]
    upper = [rng.uniform(-1, 1) for _ in range(n)]
    diagonal = [4 + rng.uniform(0, 1) for _ in range(n)]
    rhs = [rng.uniform(-1, 1) for _ in range(n)]
    matrix = cyclic_matrix(lower, diagonal, upper)
    return name, lower, diagonal, upper, rhs, checked_solution(name, matrix, rhs)


def cyclic_cases(rng):
    cases = [
        cyclic_case(rng, f"dominant_n{n}", n) for n in (1, 2, 3, 5, 10, 50)
    ]
    # Not diagonally dominant: row 1 has |l| + |u| = 2.5 > |b| = 2.
    lower = [0.5, -1.5, 1.0, 0.25]
    diagonal = [3.0, 2.0, 4.0, 3.0]
    upper = [1.0, 1.0, -0.5, 1.0]
    rhs = [1.0, -2.0, 0.5, 3.0]
    matrix = cyclic_matrix(lower, diagonal, upper)
    cases.append(
        ("not_dominant_n4", lower, diagonal, upper, rhs, checked_solution("not_dominant_n4", matrix, rhs))
    )
    return cases


def cyclic_entry(case):
    name, lower, diagonal, upper, rhs, solution = case
    return (
        f'      {{"{name}", {vector_literal(lower)},\n'
        f"       {vector_literal(diagonal)},\n"
        f"       {vector_literal(upper)},\n"
        f"       {vector_literal(rhs)},\n"
        f"       {vector_literal(solution)}}},\n"
    )


# Batches of tridiagonal systems of n rows, stored one after the other.
def batched_case(rng, name, systems, n):
    lower, diagonal, upper, rhs, solution = [], [], [], [], []
    for _ in range(systems):
        ell = [rng.uniform(-1, 1) for _ in range(n - 1)]
        u = [rng.uniform(-1, 1) for _ in range(n - 1)]
        b = [4 + rng.uniform(0, 1) for _ in range(n)]
        d = [rng.uniform(-1, 1) for _ in range(n)]
        matrix = zeros(n)
        for i in range(n):
            matrix[i][i] = b[i]
            if i > 0:
                matrix[i][i - 1] = ell[i - 1]
            if i < n - 1:
                matrix[i][i + 1] = u[i]
        lower += ell
        diagonal += b
        upper += u
        rhs += d
        solution += checked_solution(name, matrix, d)
    return name, systems, lower, diagonal, upper, rhs, solution


def batched_cases(rng):
    return [
        batched_case(rng, "s1_n1", 1, 1),
        batched_case(rng, "s5_n1", 5, 1),
        batched_case(rng, "s3_n2", 3, 2),
        batched_case(rng, "s7_n33", 7, 33),
        batched_case(rng, "s64_n8", 64, 8),
    ]


def batched_entry(case):
    name, systems, lower, diagonal, upper, rhs, solution = case
    return (
        f'      {{"{name}", {systems}, {vector_literal(lower)},\n'
        f"       {vector_literal(diagonal)},\n"
        f"       {vector_literal(upper)},\n"
        f"       {vector_literal(rhs)},\n"
        f"       {vector_literal(solution)}}},\n"
    )


def generate():
    rng = random.Random(SEED)
    banded = "".join(banded_entry(c) for c in banded_cases(rng))
    block = "".join(block_entry(c) for c in block_cases(rng))
    cyclic = "".join(cyclic_entry(c) for c in cyclic_cases(rng))
    batched = "".join(batched_entry(c) for c in batched_cases(rng))
    return f"""// SPDX-License-Identifier: Apache-2.0
// Generated by tests/references/structured_reference.py (seed {SEED});
// do not edit. The systems of the structured-solve tests and their exact
// solutions (Gaussian elimination in rational arithmetic) rounded to the
// nearest double; every matrix has an infinity-norm condition number of at
// most {LARGEST_CONDITION:g}.
// clang-format off
#ifndef IMCE_FOUNDATION_LINALG_BANDED_TESTS_STRUCTURED_REFERENCE_H_
#define IMCE_FOUNDATION_LINALG_BANDED_TESTS_STRUCTURED_REFERENCE_H_

#include <bit>
#include <cstdint>
#include <initializer_list>
#include <vector>

#include "imce/foundation/core/types.h"

namespace imce::internal_structured_test {{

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

// A banded system in band storage and its exact solution.
struct BandedCase {{
  const char* name;
  extent_t n;
  extent_t kl;
  extent_t ku;
  std::vector<double> band;
  std::vector<double> rhs;
  std::vector<double> solution;
}};

// A block-tridiagonal system, blocks row by row, and its exact solution.
struct BlockCase {{
  const char* name;
  extent_t m;
  std::vector<double> lower;
  std::vector<double> diagonal;
  std::vector<double> upper;
  std::vector<double> rhs;
  std::vector<double> solution;
}};

// A cyclic tridiagonal system and its exact solution.
struct CyclicCase {{
  const char* name;
  std::vector<double> lower;
  std::vector<double> diagonal;
  std::vector<double> upper;
  std::vector<double> rhs;
  std::vector<double> solution;
}};

// A batch of tridiagonal systems and their exact solutions.
struct BatchedCase {{
  const char* name;
  extent_t systems;
  std::vector<double> lower;
  std::vector<double> diagonal;
  std::vector<double> upper;
  std::vector<double> rhs;
  std::vector<double> solution;
}};

inline std::vector<BandedCase> BandedCases() {{
  return {{
{banded}  }};
}}

inline std::vector<BlockCase> BlockCases() {{
  return {{
{block}  }};
}}

inline std::vector<CyclicCase> CyclicCases() {{
  return {{
{cyclic}  }};
}}

inline std::vector<BatchedCase> BatchedCases() {{
  return {{
{batched}  }};
}}

}}  // namespace imce::internal_structured_test

#endif  // IMCE_FOUNDATION_LINALG_BANDED_TESTS_STRUCTURED_REFERENCE_H_
// clang-format on
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true")
    arguments = parser.parse_args()
    text = generate()
    if arguments.check:
        if HEADER.read_text() != text:
            print(f"{HEADER} differs from a regeneration", file=sys.stderr)
            return 1
        print(f"{HEADER} matches")
        return 0
    HEADER.write_text(text)
    print(f"wrote {HEADER}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
