// SPDX-License-Identifier: Apache-2.0
// sparse_direct.h: the minimum-degree ordering and the fill of the factors
// against values worked out by hand (the arrow matrix) or by a closed
// formula (the natural ordering of the grid matrix fills its band); sparse
// Cholesky and sparse LU solving systems whose exact solution is known
// (integer right-hand sides); the choice and its fallback; the pivoting
// rule; reuse; singular reports; and the refusals.
#include "imce/kernels/algebra/sparse_direct.h"

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <limits>
#include <numeric>
#include <utility>
#include <vector>

#include "direct_test_support.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "imce/kernels/algebra/direct_solve.h"

namespace imce {
namespace {

using direct_test::Alternating;
using direct_test::ArrowMatrix;
using direct_test::BackwardError;
using direct_test::BackwardErrorBound;
using direct_test::Csr;
using direct_test::GridMatrix;
using direct_test::GrowthMatrix;
using direct_test::Product;
using direct_test::RelativeError;
using direct_test::Rows;
using direct_test::SameBits;
using direct_test::VectorOf;

// Every matrix these tests solve has an infinity-norm condition number
// kappa with kappa n <= 1.7e4 (n its order; at most 1519 for n = 10 and
// 457 for n = 36, tests/references/condition_numbers.py, exact; for least
// squares and least norm the Gram matrices, at most 10.6), so a backward
// stable solve is within about kappa n u <= 1.9e-12 of the exact solution
// in the max norm, relative; 1e-11 leaves a factor of about 5 for the
// constants of the backward error bounds.
constexpr double kTolerance = 1e-11;

// Factors `rows` with `options`, checks the method and solves for `x`.
SparseFactorization ExpectSolves(const Rows& rows, const std::vector<double>& x,
                                 DirectMethod expected,
                                 const SparseDirectOptions& options = {}) {
  const CsrMatrix<double> a = Csr(rows);
  Result<SparseFactorization> f = FactorSparse(a, options);
  EXPECT_TRUE(f.ok()) << f.status().message();
  if (!f.ok()) {
    return {};
  }
  EXPECT_EQ(f->method(), expected);
  std::vector<double> b = Product(rows, x);
  std::vector<double> got(x.size(), 0.0);
  EXPECT_TRUE(f->Solve(VectorOf(b), VectorOf(got)).ok());
  EXPECT_LE(RelativeError(got, x), kTolerance);
  EXPECT_LE(BackwardError(rows, got, b), BackwardErrorBound(x.size()));
  return std::move(f).value();
}

std::vector<index_t> Identity(index_t n) {
  std::vector<index_t> p(static_cast<std::size_t>(n), 0);
  std::iota(p.begin(), p.end(), index_t{0});
  return p;
}

TEST(SparseOrdering, NaturalIsTheIdentity) {
  const CsrMatrix<double> a = Csr(GridMatrix(3, 4, -1));
  Result<std::vector<index_t>> p =
      FillReducingOrdering(a, FillOrdering::kNatural);
  ASSERT_TRUE(p.ok());
  EXPECT_EQ(*p, Identity(9));
}

TEST(SparseOrdering, MinimumDegreeOnTheArrow) {
  // Vertex 0 has degree 9, the others 1. Eliminating 1, ..., 8 (each the
  // smallest of least degree) leaves 0 and 9 of degree 1: 0 comes first.
  for (const double below : {1.0, 2.0}) {
    const CsrMatrix<double> a = Csr(ArrowMatrix(10, below));
    Result<std::vector<index_t>> p =
        FillReducingOrdering(a, FillOrdering::kMinimumDegree);
    ASSERT_TRUE(p.ok());
    EXPECT_EQ(*p, (std::vector<index_t>{1, 2, 3, 4, 5, 6, 7, 8, 0, 9}));
  }
}

TEST(SparseOrdering, MinimumDegreeOnAPath) {
  // The path 0 - 1 - 2 - 3 - 4 (tridiagonal): 0 has degree 1 and goes
  // first; then 1 has degree 1, and so on: the natural order, no fill.
  const Rows path = {{2, -1, 0, 0, 0},
                     {-1, 2, -1, 0, 0},
                     {0, -1, 2, -1, 0},
                     {0, 0, -1, 2, -1},
                     {0, 0, 0, -1, 2}};
  Result<std::vector<index_t>> p =
      FillReducingOrdering(Csr(path), FillOrdering::kMinimumDegree);
  ASSERT_TRUE(p.ok());
  EXPECT_EQ(*p, Identity(5));
  // A star with the centre last in the numbering: centre 4 has degree 4.
  const Rows star = {{3, 0, 0, 0, 1},
                     {0, 3, 0, 0, 1},
                     {0, 0, 3, 0, 1},
                     {0, 0, 0, 3, 1},
                     {1, 1, 1, 1, 9}};
  p = FillReducingOrdering(Csr(star), FillOrdering::kMinimumDegree);
  ASSERT_TRUE(p.ok());
  // 0, 1, 2 (degree 1 each); then 3 and 4 both have degree 1: 3 first.
  EXPECT_EQ(*p, Identity(5));
}

TEST(SparseOrdering, ExplicitZerosAndNonsymmetricPatterns) {
  // An explicit zero is not in the pattern; a one-sided entry is (the
  // graph is the union of the patterns of A and A^T). Entries: a_01
  // stored as 0, a_31 = 5 only. Ignoring the zero: degrees 0, 1, 0, 1,
  // order 0, 2, 1, 3. Counting it would give degrees 1, 2, 0, 1 and the
  // order 2, 0, 1, 3.
  const Rows rows = {{4, 0, 0, 0}, {0, 4, 0, 0}, {0, 0, 4, 0}, {0, 5, 0, 4}};
  const CsrMatrix<double> a = Csr(rows, {{0, 1}});
  ASSERT_EQ(a.entries(), 6);
  Result<std::vector<index_t>> p =
      FillReducingOrdering(a, FillOrdering::kMinimumDegree);
  ASSERT_TRUE(p.ok());
  EXPECT_EQ(*p, (std::vector<index_t>{0, 2, 1, 3}));
  // a_01 + a_10 = 1 - 1 = 0, but both are in the pattern: the edge {0, 1}
  // is kept (degrees 1, 1, 0), so 2 goes first, then 0 and 1.
  Result<std::vector<index_t>> q = FillReducingOrdering(
      Csr({{2, 1, 0}, {-1, 2, 0}, {0, 0, 2}}), FillOrdering::kMinimumDegree);
  ASSERT_TRUE(q.ok());
  EXPECT_EQ(*q, (std::vector<index_t>{2, 0, 1}));
}

TEST(SparseFill, ArrowCholeskyAndLu) {
  // Natural: the first column fills everything (Cholesky n (n + 1) / 2;
  // LU n (n - 1) / 2 below the diagonal and n (n + 1) / 2 in U, n^2 in
  // all). Minimum degree: no fill (Cholesky 2n - 1; LU n - 1 and 2n - 1).
  const index_t n = 10;
  SparseDirectOptions natural;
  natural.ordering = FillOrdering::kNatural;
  SparseFactorization c = ExpectSolves(ArrowMatrix(n, 1.0), Alternating(n),
                                       DirectMethod::kSparseCholesky, natural);
  EXPECT_EQ(c.factor_entries(), n * (n + 1) / 2);
  c = ExpectSolves(ArrowMatrix(n, 1.0), Alternating(n),
                   DirectMethod::kSparseCholesky);
  EXPECT_EQ(c.factor_entries(), (2 * n) - 1);
  EXPECT_EQ(c.permutation(),
            (std::vector<index_t>{1, 2, 3, 4, 5, 6, 7, 8, 0, 9}));
  SparseFactorization lu = ExpectSolves(ArrowMatrix(n, 2.0), Alternating(n),
                                        DirectMethod::kSparseLu, natural);
  EXPECT_EQ(lu.factor_entries(), n * n);
  lu = ExpectSolves(ArrowMatrix(n, 2.0), Alternating(n),
                    DirectMethod::kSparseLu);
  EXPECT_EQ(lu.factor_entries(), (3 * n) - 2);
  // The diagonal is pivotal at every step (it dominates its column).
  EXPECT_EQ(lu.pivot_rows(), Identity(n));
}

TEST(SparseFill, GridNaturalFillsTheEnvelope) {
  // With the natural ordering the fill of Cholesky stays in the envelope
  // (row i of L from the first nonzero f_i of row i of A to the diagonal)
  // and, for the grid numbered by rows, fills it (George and Liu 1981,
  // section 4): sum over i of i - f_i + 1. For the 6 x 6 grid: the first
  // grid row gives 1 + 2 * 5 = 11 (f_i = i - 1), every other row k + 1 = 7
  // (f_i = i - k), 11 + 30 * 7 = 221.
  const index_t k = 6;
  const index_t n = k * k;
  const Rows grid = GridMatrix(k, 4, -1);
  index_t band = 0;
  for (index_t i = 0; i < n; ++i) {
    index_t first = 0;
    while (grid[static_cast<std::size_t>(i)][static_cast<std::size_t>(first)] ==
           0.0) {
      ++first;
    }
    band += i - first + 1;
  }
  ASSERT_EQ(band, 221);
  SparseDirectOptions natural;
  natural.ordering = FillOrdering::kNatural;
  SparseFactorization c = ExpectSolves(GridMatrix(k, 4, -1), Alternating(n),
                                       DirectMethod::kSparseCholesky, natural);
  EXPECT_EQ(c.factor_entries(), band);
  SparseFactorization m = ExpectSolves(GridMatrix(k, 4, -1), Alternating(n),
                                       DirectMethod::kSparseCholesky);
  EXPECT_LT(m.factor_entries(), band);
  // Nonsymmetric values on the same pattern: LU with both orderings.
  SparseFactorization lu = ExpectSolves(GridMatrix(k, 5, -2), Alternating(n),
                                        DirectMethod::kSparseLu, natural);
  SparseFactorization lm = ExpectSolves(GridMatrix(k, 5, -2), Alternating(n),
                                        DirectMethod::kSparseLu);
  EXPECT_LT(lm.factor_entries(), lu.factor_entries());
}

TEST(SparseChoose, TriangularCholeskyLuAndFallback) {
  ExpectSolves({{2, 0, 0}, {0, -4, 0}, {0, 0, 8}}, {1, -2, 3},
               DirectMethod::kDiagonal);
  ExpectSolves({{2, 0, 0}, {1, 3, 0}, {-1, 0, 4}}, Alternating(3),
               DirectMethod::kLowerTriangular);
  ExpectSolves({{2, 1, 0}, {0, 3, -1}, {0, 0, 4}}, Alternating(3),
               DirectMethod::kUpperTriangular);
  ExpectSolves(GridMatrix(3, 4, -1), Alternating(9),
               DirectMethod::kSparseCholesky);
  ExpectSolves(GridMatrix(3, 5, -2), Alternating(9), DirectMethod::kSparseLu);
  // Symmetric, positive diagonal, indefinite (eigenvalues 3, -1, 4, 2):
  // Cholesky reports it and sparse LU factors it.
  const Rows indefinite = {
      {1, 2, 0, 0}, {2, 1, 0, 0}, {0, 0, 3, 1}, {0, 0, 1, 3}};
  ExpectSolves(indefinite, Alternating(4), DirectMethod::kSparseLu);
  // Symmetric with a non-positive diagonal: sparse LU directly.
  ExpectSolves({{0, 1, 0}, {1, 0, 2}, {0, 2, 3}}, Alternating(3),
               DirectMethod::kSparseLu);
  // Explicit choices: LU for an SPD matrix, Cholesky for a triangular-free
  // SPD one, and no triangular shortcut when a method is chosen.
  SparseDirectOptions lu;
  lu.choice = SparseChoice::kLu;
  ExpectSolves(GridMatrix(3, 4, -1), Alternating(9), DirectMethod::kSparseLu,
               lu);
  ExpectSolves({{2, 0}, {1, 3}}, Alternating(2), DirectMethod::kSparseLu, lu);
  SparseDirectOptions cholesky;
  cholesky.choice = SparseChoice::kCholesky;
  ExpectSolves({{2, 0}, {0, 3}}, Alternating(2), DirectMethod::kSparseCholesky,
               cholesky);
  // The empty matrix.
  SparseFactorization empty = ExpectSolves(Rows{}, {}, DirectMethod::kDiagonal);
  EXPECT_EQ(empty.factor_entries(), 0);
}

TEST(SparseLuPivoting, ThresholdPrefersTheDiagonal) {
  // Column 0 holds 1 (row 0, the diagonal) and 2 (row 1). With t = 0.1
  // the diagonal is kept (1 >= 0.2); with t = 1 row 1 is pivotal.
  const Rows rows = {{1, 1}, {2, 1}};
  SparseDirectOptions options;
  options.ordering = FillOrdering::kNatural;
  SparseFactorization kept =
      ExpectSolves(rows, {3, -5}, DirectMethod::kSparseLu, options);
  EXPECT_EQ(kept.pivot_rows(), (std::vector<index_t>{0, 1}));
  options.pivot_threshold = 1.0;
  SparseFactorization partial =
      ExpectSolves(rows, {3, -5}, DirectMethod::kSparseLu, options);
  EXPECT_EQ(partial.pivot_rows(), (std::vector<index_t>{1, 0}));
  // The smallest accepted threshold, 2^-500: the diagonal 1 is kept
  // although the column holds 1000.
  options.pivot_threshold = 0x1p-500;
  const Rows tiny = {{1, 1, 0}, {1000, 1, 1}, {0, 1, 1000}};
  SparseFactorization smallest =
      ExpectSolves(tiny, Alternating(3), DirectMethod::kSparseLu, options);
  EXPECT_EQ(smallest.pivot_rows(), Identity(3));
  // The diagonal must also exceed n u s: with s = 1 and n = 2 that is
  // 2^-52. At t = 2^-500 a diagonal equal to 2^-52 is not pivotal (row 1
  // is), the next double above it is.
  for (const auto& [diagonal, first] :
       {std::pair<double, index_t>{0x1p-52, 1},
        std::pair<double, index_t>{0x1p-52 + 0x1p-104, 0}}) {
    Result<SparseFactorization> edge =
        FactorSparse(Csr({{diagonal, 1}, {1, 1}}), options);
    ASSERT_TRUE(edge.ok());
    EXPECT_EQ(edge->pivot_rows().front(), first) << diagonal;
  }
  // A zero diagonal is never pivotal: row 1 is.
  options.pivot_threshold = 0.1;
  SparseFactorization zero =
      ExpectSolves({{0, 1}, {1, 1}}, {2, 7}, DirectMethod::kSparseLu, options);
  EXPECT_EQ(zero.pivot_rows(), (std::vector<index_t>{1, 0}));
}

TEST(SparseReuse, ManySolvesOneFactorisation) {
  const Rows rows = GridMatrix(4, 5, -2);
  const CsrMatrix<double> a = Csr(rows);
  Result<SparseFactorization> f = FactorSparse(a);
  ASSERT_TRUE(f.ok());
  const std::vector<std::vector<double>> xs = {
      Alternating(16),
      std::vector<double>(16, 1.0),
      {3, 0, -1, 2, 5, -2, 0, 0, 1, 1, -4, 6, 2, -3, 0, 9}};
  std::vector<double> first;
  for (const std::vector<double>& x : xs) {
    std::vector<double> b = Product(rows, x);
    std::vector<double> got(16, 0.0);
    ASSERT_TRUE(f->Solve(VectorOf(b), VectorOf(got)).ok());
    EXPECT_LE(RelativeError(got, x), kTolerance);
    EXPECT_LE(BackwardError(rows, got, b), BackwardErrorBound(16));
    if (first.empty()) {
      first = got;
    }
  }
  // Changed values of the matrix do not reach the factors; the same
  // right-hand side gives the same bits again.
  for (index_t p = 0; p < a.entries(); ++p) {
    a.values()(p) = 0.0;
  }
  std::vector<double> b = Product(rows, xs[0]);
  std::vector<double> again(16, 0.0);
  ASSERT_TRUE(f->Solve(VectorOf(b), VectorOf(again)).ok());
  EXPECT_TRUE(SameBits(again, first));
  SparseFactorization moved = std::move(*f);
  EXPECT_EQ(f->rows(), 0);
  EXPECT_EQ(moved.rows(), 16);
  std::vector<double> third(16, 0.0);
  ASSERT_TRUE(moved.Solve(VectorOf(b), VectorOf(third)).ok());
  EXPECT_TRUE(SameBits(third, first));
}

void ExpectSingular(const Rows& rows, const SparseDirectOptions& options = {}) {
  Result<SparseFactorization> f = FactorSparse(Csr(rows), options);
  ASSERT_FALSE(f.ok());
  EXPECT_EQ(f.status().code(), ErrorCode::kNumerical);
}

TEST(SparseSingular, Reports) {
  ExpectSingular({{2, 0}, {0, 0}});                   // diagonal
  ExpectSingular({{2, 0, 0}, {1, 0, 0}, {1, 1, 1}});  // lower
  ExpectSingular({{0, 1}, {0, 1}});                   // upper, zero diagonal
  // LU: the third row is the sum of the first two.
  ExpectSingular({{1, 2, 0}, {0, 1, 3}, {1, 3, 3}});
  // Symmetric semidefinite: Cholesky reports, LU reports too.
  ExpectSingular({{1, 1, 0}, {1, 1, 0}, {0, 0, 2}});
  SparseDirectOptions cholesky;
  cholesky.choice = SparseChoice::kCholesky;
  ExpectSingular({{1, 2, 0, 0}, {2, 1, 0, 0}, {0, 0, 3, 1}, {0, 0, 1, 3}},
                 cholesky);
  // A solution that overflows: 2^-40 on the diagonal, -1 below, n = 14,
  // b = 2^500 e_0 (in the domain), x_13 = 2^1060.
  Rows rows(14, std::vector<double>(14, 0.0));
  for (std::size_t i = 0; i < 14; ++i) {
    rows[i][i] = 0x1p-40;
    if (i > 0) {
      rows[i][i - 1] = -1.0;
    }
  }
  Result<SparseFactorization> f = FactorSparse(Csr(rows));
  ASSERT_TRUE(f.ok());
  EXPECT_EQ(f->method(), DirectMethod::kLowerTriangular);
  std::vector<double> b(14, 0.0);
  b[0] = 0x1p500;
  std::vector<double> x(14, 0.0);
  EXPECT_EQ(f->Solve(VectorOf(b), VectorOf(x)).code(), ErrorCode::kNumerical);
  EXPECT_EQ(x[12], 0x1p1020);
  EXPECT_TRUE(std::isinf(x[13]));
}

TEST(SparseRefusals, FactorAndOrdering) {
  const CsrMatrix<double> square = Csr(GridMatrix(2, 4, -1));
  const CsrMatrix<double> wide = Csr({{1, 2, 3}, {0, 1, 0}});
  EXPECT_EQ(FactorSparse(wide).status().code(), ErrorCode::kShape);
  EXPECT_EQ(FillReducingOrdering(wide, FillOrdering::kNatural).status().code(),
            ErrorCode::kShape);
  // Values outside the enumerations are what these cases are about.
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  const auto bad_order = static_cast<FillOrdering>(2);
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  const auto bad_method = static_cast<SparseChoice>(3);
  EXPECT_EQ(FillReducingOrdering(square, bad_order).status().code(),
            ErrorCode::kInvalidArgument);
  SparseDirectOptions bad_ordering;
  bad_ordering.ordering = bad_order;
  EXPECT_EQ(FactorSparse(square, bad_ordering).status().code(),
            ErrorCode::kInvalidArgument);
  SparseDirectOptions bad_choice;
  bad_choice.choice = bad_method;
  EXPECT_EQ(FactorSparse(square, bad_choice).status().code(),
            ErrorCode::kInvalidArgument);
  for (const double t : {0.0, -0.5, 0x1p-501, 1.0 + 0x1p-52, 2.0,
                         std::numeric_limits<double>::quiet_NaN(),
                         std::numeric_limits<double>::infinity()}) {
    SparseDirectOptions o;
    o.pivot_threshold = t;
    EXPECT_EQ(FactorSparse(square, o).status().code(),
              ErrorCode::kInvalidArgument)
        << t;
  }
  SparseDirectOptions cholesky;
  cholesky.choice = SparseChoice::kCholesky;
  EXPECT_EQ(FactorSparse(Csr({{2, 1}, {0, 2}}), cholesky).status().code(),
            ErrorCode::kInvalidArgument);
  for (const double bad : {std::numeric_limits<double>::quiet_NaN(),
                           std::numeric_limits<double>::infinity()}) {
    EXPECT_EQ(FactorSparse(Csr({{2, 1}, {1, bad}})).status().code(),
              ErrorCode::kInvalidArgument);
  }
}

TEST(SparseRefusals, SolveLeavesTheOutputUnchanged) {
  Result<SparseFactorization> f = FactorSparse(Csr(GridMatrix(2, 4, -1)));
  ASSERT_TRUE(f.ok());
  std::vector<double> b(4, 1.0);
  std::vector<double> x(4, 7.5);
  const std::vector<double> before = x;
  std::vector<double> short_b(3, 1.0);
  std::vector<double> long_x(5, 7.5);
  EXPECT_EQ(f->Solve(VectorOf(short_b), VectorOf(x)).code(), ErrorCode::kShape);
  EXPECT_EQ(x, before);
  EXPECT_EQ(f->Solve(VectorOf(b), VectorOf(long_x)).code(), ErrorCode::kShape);
  EXPECT_EQ(long_x, std::vector<double>(5, 7.5));
  EXPECT_EQ(f->Solve(VectorOf(b, MemorySpace::kDevice), VectorOf(x)).code(),
            ErrorCode::kMemoryAccess);
  EXPECT_EQ(x, before);
  EXPECT_EQ(f->Solve(VectorOf(b), VectorOf(x, MemorySpace::kDevice)).code(),
            ErrorCode::kMemoryAccess);
  EXPECT_EQ(x, before);
  EXPECT_EQ(f->Solve(VectorOf(x), VectorOf(x)).code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(x, before);
}

TEST(SparseBackwardError, GrowthIsRefined) {
  // The review's case: the growth matrix of order 55 by default (minimum
  // degree gives the natural order, the diagonal is pivotal at every
  // step, the last column of U grows to 2^54) and b = 54 ones and a zero.
  // The solve returns only a refined solution within the bound, checked
  // in long double; and every order from 2 to 60 likewise.
  for (index_t n = 2; n <= 60; ++n) {
    const Rows rows = GrowthMatrix(n);
    std::vector<double> b(static_cast<std::size_t>(n), 1.0);
    b.back() = 0.0;
    Result<SparseFactorization> f = FactorSparse(Csr(rows));
    ASSERT_TRUE(f.ok()) << n;
    EXPECT_EQ(f->method(), DirectMethod::kSparseLu);
    std::vector<double> x(static_cast<std::size_t>(n), 0.0);
    const Status s = f->Solve(VectorOf(b), VectorOf(x));
    if (n == 55) {
      EXPECT_EQ(f->permutation(), Identity(55));
      EXPECT_EQ(f->pivot_rows(), Identity(55));
      ASSERT_TRUE(s.ok());
    }
    if (s.ok()) {
      EXPECT_LE(BackwardError(rows, x, b),
                BackwardErrorBound(static_cast<std::size_t>(n)))
          << n;
    } else {
      EXPECT_EQ(s.code(), ErrorCode::kNumerical) << n;
    }
  }
}

}  // namespace
}  // namespace imce
