// SPDX-License-Identifier: Apache-2.0
// direct_solve.h: the structure analysis, admissibility, the cost model
// and the choice against values worked out by hand from the table of the
// header; every method solving systems whose exact solution is known (the
// right-hand side is an exact integer product); reuse of a factorisation;
// the Cholesky to LDLT fallback; singular reports; and the refusals, each
// leaving the output unchanged.
#include "imce/kernels/algebra/direct_solve.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <utility>
#include <vector>

#include "direct_common.h"
#include "direct_test_support.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"

namespace imce {
namespace {

using direct_test::Alternating;
using direct_test::BackwardError;
using direct_test::BackwardErrorBound;
using direct_test::Dense;
using direct_test::GrowthMatrix;
using direct_test::Product;
using direct_test::RelativeError;
using direct_test::Rows;
using direct_test::SameBits;
using direct_test::TransposeProduct;

// Every matrix these tests solve has an infinity-norm condition number
// kappa with kappa n <= 1.7e4 (n its order; at most 1519 for n = 10 and
// 457 for n = 36, tests/references/condition_numbers.py, exact; for least
// squares and least norm the Gram matrices, at most 10.6), so a backward
// stable solve is within about kappa n u <= 1.9e-12 of the exact solution
// in the max norm, relative; 1e-11 leaves a factor of about 5 for the
// constants of the backward error bounds.
constexpr double kTolerance = 1e-11;

Rows Diagonal() {
  return {{2, 0, 0, 0}, {0, -4, 0, 0}, {0, 0, 8, 0}, {0, 0, 0, 16}};
}
Rows Lower() {
  return {{2, 0, 0, 0}, {1, 3, 0, 0}, {-1, 2, 4, 0}, {3, -2, 1, 5}};
}

Rows Banded(index_t n, const std::array<double, 5>& d) {
  // d holds the diagonals -2, -1, 0, +1, +2.
  Rows a(static_cast<std::size_t>(n),
         std::vector<double>(static_cast<std::size_t>(n), 0.0));
  for (index_t i = 0; i < n; ++i) {
    for (index_t o = -2; o <= 2; ++o) {
      if (i + o >= 0 && i + o < n) {
        a[static_cast<std::size_t>(i)][static_cast<std::size_t>(i + o)] =
            d[static_cast<std::size_t>(o + 2)];
      }
    }
  }
  return a;
}

Rows UpperBidiagonal() { return Banded(6, {0, 0, 2, -1, 0}); }
Rows Tridiagonal() { return Banded(8, {0, -1, 4, 2, 0}); }
Rows Band21() { return Banded(10, {-5, 3, 1, 2, 0}); }
Rows TridiagonalNeedingPivots() {
  return {{0, 1, 0, 0, 0, 0}, {2, 1, 1, 0, 0, 0},  {0, -1, 0, 1, 0, 0},
          {0, 0, 2, 2, 1, 0}, {0, 0, 0, -1, 0, 1}, {0, 0, 0, 0, 2, 3}};
}
Rows SpdMin() {
  Rows a(5, std::vector<double>(5, 0.0));
  for (std::size_t i = 0; i < 5; ++i) {
    for (std::size_t j = 0; j < 5; ++j) {
      a[i][j] = static_cast<double>(std::min(i, j) + 1);
    }
  }
  return a;
}
Rows Indefinite() {
  return {{1, 2, 2, 2}, {2, 1, 2, 2}, {2, 2, 1, 2}, {2, 2, 2, 1}};
}
Rows ZeroDiagonal() {
  return {{0, 1, 2, 3}, {1, 0, 4, 5}, {2, 4, 0, 6}, {3, 5, 6, 0}};
}
Rows Nonsymmetric() {
  return {{1, 2, 0, 3}, {2, -1, 4, 0}, {0, 5, -2, 1}, {3, 0, 1, -4}};
}
Rows Tall() {
  return {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1, 1, 0}, {0, 1, 1}, {1, 0, 1}};
}
Rows Wide() {
  return {{1, 2, 0, 1, 0, 3}, {0, 1, 1, 0, 2, 1}, {1, 0, 2, 1, 1, 0}};
}

// Factors `rows` with `choice` and solves for the exact solution `x`
// (b = A x), comparing the method used and the solution.
void ExpectSolves(const Rows& rows, const std::vector<double>& x,
                  DirectMethod expected,
                  DirectChoice choice = DirectChoice::kAutomatic) {
  Dense a(rows);
  Result<DirectFactorization> f = FactorDirect(a.View(), choice);
  ASSERT_TRUE(f.ok()) << f.status().message();
  EXPECT_EQ(f->method(), expected);
  std::vector<double> b = Product(rows, x);
  Dense bm(static_cast<index_t>(b.size()), 1);
  bm.data = b;
  Dense xm(static_cast<index_t>(x.size()), 1);
  ASSERT_TRUE(f->Solve(bm.View(), xm.View()).ok());
  EXPECT_LE(RelativeError(xm.data, x), kTolerance);
  if (a.m == a.n) {
    EXPECT_LE(BackwardError(rows, xm.data, b), BackwardErrorBound(x.size()));
  }
}

TEST(DirectStructure, BandwidthsSymmetryAndDiagonal) {
  struct Case {
    Rows rows;
    index_t kl, ku;
    bool symmetric, positive;
  };
  const std::vector<Case> cases = {
      {Diagonal(), 0, 0, true, false},
      {Lower(), 3, 0, false, true},
      {UpperBidiagonal(), 0, 1, false, true},
      {Tridiagonal(), 1, 1, false, true},
      {Band21(), 2, 1, false, true},
      {SpdMin(), 4, 4, true, true},
      {Indefinite(), 3, 3, true, true},
      {ZeroDiagonal(), 3, 3, true, false},
      {Nonsymmetric(), 3, 3, false, false},
      {Tall(), 5, 0, false, false},
      {Wide(), 2, 5, false, false},
  };
  for (const Case& c : cases) {
    Dense a(c.rows);
    Result<MatrixStructure> s = AnalyzeStructure(a.View());
    ASSERT_TRUE(s.ok());
    EXPECT_EQ(s->rows, a.m);
    EXPECT_EQ(s->cols, a.n);
    EXPECT_EQ(s->lower_bandwidth, c.kl);
    EXPECT_EQ(s->upper_bandwidth, c.ku);
    EXPECT_EQ(s->symmetric, c.symmetric);
    EXPECT_EQ(s->positive_diagonal, c.positive);
  }
}

TEST(DirectStructure, ZeroAndNegativeZeroCountAsAbsent) {
  Dense a({{1, -0.0, 0}, {0, 2, 0}, {-0.0, 0, 3}});
  Result<MatrixStructure> s = AnalyzeStructure(a.View());
  ASSERT_TRUE(s.ok());
  EXPECT_EQ(s->lower_bandwidth, 0);
  EXPECT_EQ(s->upper_bandwidth, 0);
  // -0.0 == 0.0, so the matrix is symmetric.
  EXPECT_TRUE(s->symmetric);
}

TEST(DirectCost, TableOfTheHeader) {
  // n = 8, kl = ku = 1: the values of the table evaluated by hand.
  const MatrixStructure s{8, 8, 1, 1, true, true};
  EXPECT_EQ(DirectMethodCost(DirectMethod::kDiagonal, s), 8.0);
  EXPECT_EQ(DirectMethodCost(DirectMethod::kLowerTriangular, s), 24.0);
  EXPECT_EQ(DirectMethodCost(DirectMethod::kUpperTriangular, s), 24.0);
  EXPECT_EQ(DirectMethodCost(DirectMethod::kBanded, s), 104.0);
  EXPECT_DOUBLE_EQ(DirectMethodCost(DirectMethod::kCholesky, s),
                   (512.0 / 3.0) + 128.0);
  EXPECT_DOUBLE_EQ(DirectMethodCost(DirectMethod::kLdlt, s),
                   (512.0 / 3.0) + 128.0);
  EXPECT_DOUBLE_EQ(DirectMethodCost(DirectMethod::kLu, s),
                   (1024.0 / 3.0) + 128.0);
  EXPECT_DOUBLE_EQ(DirectMethodCost(DirectMethod::kQr, s),
                   1024.0 - (1024.0 / 3.0) + 256.0);
  EXPECT_EQ(DirectMethodCost(DirectMethod::kSparseCholesky, s), 0.0);
  EXPECT_EQ(DirectMethodCost(DirectMethod::kSparseLu, s), 0.0);
  // 6 x 3: p = 6, q = 3.
  const MatrixStructure tall{6, 3, 5, 1, false, false};
  EXPECT_DOUBLE_EQ(DirectMethodCost(DirectMethod::kQr, tall),
                   108.0 - 18.0 + 72.0);
}

TEST(DirectCost, Admissibility) {
  const MatrixStructure diagonal{3, 3, 0, 0, true, true};
  const MatrixStructure lower{3, 3, 2, 0, false, true};
  const MatrixStructure symmetric_indefinite{3, 3, 2, 2, true, false};
  const MatrixStructure tall{4, 3, 3, 2, false, false};
  for (const DirectMethod m :
       {DirectMethod::kDiagonal, DirectMethod::kLowerTriangular,
        DirectMethod::kUpperTriangular, DirectMethod::kBanded,
        DirectMethod::kCholesky, DirectMethod::kLdlt, DirectMethod::kLu,
        DirectMethod::kQr}) {
    EXPECT_TRUE(DirectMethodAdmissible(m, diagonal));
    EXPECT_EQ(DirectMethodAdmissible(m, tall), m == DirectMethod::kQr);
  }
  EXPECT_FALSE(DirectMethodAdmissible(DirectMethod::kDiagonal, lower));
  EXPECT_TRUE(DirectMethodAdmissible(DirectMethod::kLowerTriangular, lower));
  EXPECT_FALSE(DirectMethodAdmissible(DirectMethod::kUpperTriangular, lower));
  EXPECT_FALSE(DirectMethodAdmissible(DirectMethod::kCholesky, lower));
  EXPECT_FALSE(DirectMethodAdmissible(DirectMethod::kLdlt, lower));
  EXPECT_FALSE(
      DirectMethodAdmissible(DirectMethod::kCholesky, symmetric_indefinite));
  EXPECT_TRUE(
      DirectMethodAdmissible(DirectMethod::kLdlt, symmetric_indefinite));
  EXPECT_FALSE(DirectMethodAdmissible(DirectMethod::kSparseCholesky, diagonal));
  EXPECT_FALSE(DirectMethodAdmissible(DirectMethod::kSparseLu, diagonal));
}

TEST(DirectChoose, CheapestAdmissible) {
  // Costs by hand (see each comment); the expected method is the least.
  const std::vector<std::pair<Rows, DirectMethod>> cases = {
      {Diagonal(), DirectMethod::kDiagonal},                // 4 for every one
      {Lower(), DirectMethod::kLowerTriangular},            // 28 < 74.7 (LU)
      {UpperBidiagonal(), DirectMethod::kUpperTriangular},  // 18 = 18 (band)
      {Tridiagonal(), DirectMethod::kBanded},               // 104 < 469.3
      {Band21(), DirectMethod::kBanded},                    // 270 < 866.7
      {SpdMin(), DirectMethod::kCholesky},                  // 91.7 < 133.3
      {Indefinite(), DirectMethod::kCholesky},              // 53.3 < 74.7
      {ZeroDiagonal(), DirectMethod::kLdlt},                // 53.3 < 74.7
      {Nonsymmetric(), DirectMethod::kLu},                  // 74.7 < 244
      {Tall(), DirectMethod::kQr},                          // only QR
      {Wide(), DirectMethod::kQr},                          // only QR
  };
  for (const auto& [rows, expected] : cases) {
    Dense a(rows);
    Result<MatrixStructure> s = AnalyzeStructure(a.View());
    ASSERT_TRUE(s.ok());
    EXPECT_EQ(ChooseDirectMethod(*s), expected);
  }
  EXPECT_EQ(ChooseDirectMethod(MatrixStructure{}), DirectMethod::kDiagonal);
}

TEST(DirectSolve, EveryMethodOnExactSystems) {
  ExpectSolves(Diagonal(), {1, -2, 3, -4}, DirectMethod::kDiagonal);
  ExpectSolves(Lower(), Alternating(4), DirectMethod::kLowerTriangular);
  ExpectSolves(UpperBidiagonal(), Alternating(6),
               DirectMethod::kUpperTriangular);
  ExpectSolves(Tridiagonal(), Alternating(8), DirectMethod::kBanded);
  ExpectSolves(Band21(), Alternating(10), DirectMethod::kBanded);
  ExpectSolves(TridiagonalNeedingPivots(), Alternating(6),
               DirectMethod::kBanded);
  ExpectSolves(SpdMin(), Alternating(5), DirectMethod::kCholesky);
  ExpectSolves(ZeroDiagonal(), Alternating(4), DirectMethod::kLdlt);
  ExpectSolves(Nonsymmetric(), Alternating(4), DirectMethod::kLu);
  ExpectSolves(Rows{}, {}, DirectMethod::kDiagonal);
}

TEST(DirectSolve, EveryMethodByChoice) {
  // Each DirectChoice and the method it names, written out (not derived
  // from the order of the enumerators). A positive diagonal matrix is
  // admissible for every method; the SPD matrix for the factorisations
  // that need no zero pattern.
  const std::vector<std::pair<DirectChoice, DirectMethod>> named = {
      {DirectChoice::kDiagonal, DirectMethod::kDiagonal},
      {DirectChoice::kLowerTriangular, DirectMethod::kLowerTriangular},
      {DirectChoice::kUpperTriangular, DirectMethod::kUpperTriangular},
      {DirectChoice::kBanded, DirectMethod::kBanded},
      {DirectChoice::kCholesky, DirectMethod::kCholesky},
      {DirectChoice::kLdlt, DirectMethod::kLdlt},
      {DirectChoice::kLu, DirectMethod::kLu},
      {DirectChoice::kQr, DirectMethod::kQr},
  };
  const Rows positive = {
      {2, 0, 0, 0}, {0, 4, 0, 0}, {0, 0, 8, 0}, {0, 0, 0, 16}};
  for (const auto& [choice, method] : named) {
    ExpectSolves(positive, {1, -2, 3, -4}, method, choice);
    if (method == DirectMethod::kBanded || method >= DirectMethod::kCholesky) {
      ExpectSolves(SpdMin(), Alternating(5), method, choice);
    }
  }
}

TEST(DirectSolve, CholeskyFallsBackToLdlt) {
  // Symmetric with a positive diagonal but indefinite (eigenvalues 7 and
  // -1): Cholesky is chosen, reports it, and LDLT factors it.
  ExpectSolves(Indefinite(), Alternating(4), DirectMethod::kLdlt);
  Dense a(Indefinite());
  Result<DirectFactorization> forced =
      FactorDirect(a.View(), DirectChoice::kCholesky);
  ASSERT_FALSE(forced.ok());
  EXPECT_EQ(forced.status().code(), ErrorCode::kNumerical);
}

TEST(DirectSolve, LeastSquaresAndLeastNorm) {
  // Tall: b = A x* + r with A^T r = 0, so x* is the least-squares solution.
  const std::vector<double> x_star = {1, -2, 3};
  const std::vector<double> r = {0, -3, -1, 1, 2, -1};
  EXPECT_EQ(TransposeProduct(Tall(), r), (std::vector<double>{0, 0, 0}));
  std::vector<double> b = Product(Tall(), x_star);
  for (std::size_t i = 0; i < b.size(); ++i) {
    b[i] += r[i];
  }
  Dense a(Tall());
  Result<DirectFactorization> f = FactorDirect(a.View());
  ASSERT_TRUE(f.ok());
  Dense bm(6, 1);
  bm.data = b;
  Dense xm(3, 1);
  ASSERT_TRUE(f->Solve(bm.View(), xm.View()).ok());
  EXPECT_LE(RelativeError(xm.data, x_star), kTolerance);
  // Wide: x* = A^T y lies in the row space, so it is the solution of
  // least norm of A x = A x*.
  const std::vector<double> least = TransposeProduct(Wide(), {1, -1, 2});
  Dense w(Wide());
  Result<DirectFactorization> g = FactorDirect(w.View());
  ASSERT_TRUE(g.ok());
  Dense bw(3, 1);
  bw.data = Product(Wide(), least);
  Dense xw(6, 1);
  ASSERT_TRUE(g->Solve(bw.View(), xw.View()).ok());
  EXPECT_LE(RelativeError(xw.data, least), kTolerance);
}

TEST(DirectReuse, ManyRightHandSidesOneFactorisation) {
  Dense a(Nonsymmetric());
  Result<DirectFactorization> f = FactorDirect(a.View());
  ASSERT_TRUE(f.ok());
  const std::vector<std::vector<double>> xs = {
      {1, 2, 3, 4}, {-1, 0, 5, 2}, {7, -3, 0, 1}};
  // Three columns in one call.
  Dense b(4, 3);
  for (index_t c = 0; c < 3; ++c) {
    const std::vector<double> bc =
        Product(Nonsymmetric(), xs[static_cast<std::size_t>(c)]);
    for (index_t i = 0; i < 4; ++i) {
      b(i, c) = bc[static_cast<std::size_t>(i)];
    }
  }
  Dense x(4, 3);
  ASSERT_TRUE(f->Solve(b.View(), x.View()).ok());
  for (index_t c = 0; c < 3; ++c) {
    std::vector<double> got(x.data.begin() + (c * 4),
                            x.data.begin() + ((c + 1) * 4));
    EXPECT_LE(RelativeError(got, xs[static_cast<std::size_t>(c)]), kTolerance);
    EXPECT_LE(
        BackwardError(Nonsymmetric(), got,
                      Product(Nonsymmetric(), xs[static_cast<std::size_t>(c)])),
        BackwardErrorBound(4));
  }
  // The matrix changed after factoring does not reach the factors, and a
  // second solve gives the same bits (Solve does not change the factors).
  for (double& v : a.data) {
    v = 0.0;
  }
  Dense again(4, 3);
  ASSERT_TRUE(f->Solve(b.View(), again.View()).ok());
  EXPECT_TRUE(SameBits(again.data, x.data));
  // A moved factorisation solves as before; the moved-from one is empty.
  DirectFactorization moved = std::move(*f);
  EXPECT_EQ(moved.method(), DirectMethod::kLu);
  EXPECT_EQ(f->structure().rows, 0);
  Dense third(4, 3);
  ASSERT_TRUE(moved.Solve(b.View(), third.View()).ok());
  EXPECT_TRUE(SameBits(third.data, x.data));
}

TEST(DirectReuse, StridedOperands) {
  // B and X are 4 x 2 parts of larger arrays; the elements around X stay.
  Dense t(TridiagonalNeedingPivots());
  Result<DirectFactorization> f = FactorDirect(t.View());
  ASSERT_TRUE(f.ok());
  const std::vector<double> x0 = Alternating(6);
  const std::vector<double> x1 = {3, 0, -1, 2, 5, -2};
  Dense big_b(8, 3);
  Dense big_x(9, 4);
  for (double& v : big_x.data) {
    v = std::numeric_limits<double>::quiet_NaN();
  }
  const std::vector<double> b0 = Product(TridiagonalNeedingPivots(), x0);
  const std::vector<double> b1 = Product(TridiagonalNeedingPivots(), x1);
  for (index_t i = 0; i < 6; ++i) {
    big_b(i + 1, 0) = b0[static_cast<std::size_t>(i)];
    big_b(i + 1, 2) = b1[static_cast<std::size_t>(i)];
  }
  // Columns 0 and 2 of rows 1..6 of big_b: a 6 x 2 view of stride (1, 16).
  const Layout<2> lb =
      *MakeLayout(*MakeExtents(6, 2), LayoutStride<2>{{1, 16}});
  const ArrayView<double, 2> b = *MakeArrayView(
      View<double>(big_b.data.data() + 1, 23, MemorySpace::kHost), lb);
  const Layout<2> lx = *MakeLayout(*MakeExtents(6, 2), LayoutStride<2>{{1, 9}});
  const ArrayView<double, 2> x = *MakeArrayView(
      View<double>(big_x.data.data() + 2, 34, MemorySpace::kHost), lx);
  ASSERT_TRUE(f->Solve(b, x).ok());
  std::vector<double> got0;
  std::vector<double> got1;
  for (index_t i = 0; i < 6; ++i) {
    got0.push_back(x(i, 0));
    got1.push_back(x(i, 1));
  }
  EXPECT_LE(RelativeError(got0, x0), kTolerance);
  EXPECT_LE(RelativeError(got1, x1), kTolerance);
  EXPECT_LE(BackwardError(TridiagonalNeedingPivots(), got0, b0),
            BackwardErrorBound(6));
  EXPECT_LE(BackwardError(TridiagonalNeedingPivots(), got1, b1),
            BackwardErrorBound(6));
  std::size_t untouched = 0;
  for (const double v : big_x.data) {
    untouched += std::isnan(v) ? 1 : 0;
  }
  EXPECT_EQ(untouched, big_x.data.size() - 12);
}

// Factoring `rows` (with `choice`) is reported singular.
void ExpectSingular(const Rows& rows,
                    DirectChoice choice = DirectChoice::kAutomatic) {
  Dense a(rows);
  Result<DirectFactorization> f = FactorDirect(a.View(), choice);
  ASSERT_FALSE(f.ok());
  EXPECT_EQ(f.status().code(), ErrorCode::kNumerical);
}

TEST(DirectSingular, EveryMethodReports) {
  ExpectSingular({{2, 0, 0}, {0, 0, 0}, {0, 0, 3}});  // diagonal
  ExpectSingular({{2, 0, 0}, {1, 0, 0}, {4, 5, 3}});  // lower
  ExpectSingular({{2, 1, 4}, {0, 3, 5}, {0, 0, 0}});  // upper
  // Banded: rows 0 and 1 are equal and a_21 = 0, so the second pivot is 0.
  Rows banded = Banded(8, {0, -1, 4, -1, 0});
  banded[0] = {1, 2, 0, 0, 0, 0, 0, 0};
  banded[1] = {1, 2, 0, 0, 0, 0, 0, 0};
  banded[2][1] = 0.0;
  {
    Dense a(banded);
    Result<MatrixStructure> s = AnalyzeStructure(a.View());
    ASSERT_TRUE(s.ok());
    EXPECT_EQ(ChooseDirectMethod(*s), DirectMethod::kBanded);
  }
  ExpectSingular(banded);
  // Symmetric semidefinite: Cholesky chosen and reported, LDLT reports.
  ExpectSingular({{1, 2, 0}, {2, 4, 0}, {0, 0, 1}});
  ExpectSingular({{1, 2, 0}, {2, 4, 0}, {0, 0, 1}}, DirectChoice::kCholesky);
  // LU: the last row is the sum of the first two.
  ExpectSingular({{1, 2, 0, 3}, {2, -1, 4, 0}, {0, 5, -2, 1}, {3, 1, 4, 3}});
  // QR: a zero column.
  ExpectSingular(
      {{1, 0, 0}, {0, 1, 0}, {2, 0, 0}, {1, 1, 0}, {0, 1, 0}, {1, 0, 0}});
  ExpectSingular({{1, 0, 2, 1}, {0, 1, 0, 1}, {0, 0, 0, 0}});  // wide
  // A zero matrix: every pivot is at most n u s = 0.
  ExpectSingular({{0, 0}, {0, 0}});
}

TEST(DirectSingular, SolutionThatIsNotFiniteIsReported) {
  // Lower bidiagonal of order 14 with diagonal 2^-40 (above n u s =
  // 14 2^-53) and -1 below it, b = 2^500 e_0: x_k = 2^(540 + 40 k), so
  // x_13 = 2^1060 overflows. Every input is in the numeric domain.
  Rows rows = Banded(14, {0, -1, 0x1p-40, 0, 0});
  Dense a(rows);
  Result<DirectFactorization> f = FactorDirect(a.View());
  ASSERT_TRUE(f.ok());
  EXPECT_EQ(f->method(), DirectMethod::kLowerTriangular);
  Dense b(14, 1);
  b(0, 0) = 0x1p500;
  Dense x(14, 1);
  const Status s = f->Solve(b.View(), x.View());
  EXPECT_EQ(s.code(), ErrorCode::kNumerical);
  EXPECT_EQ(x.data[12], 0x1p1020);
  EXPECT_TRUE(std::isinf(x.data[13]));
}

TEST(DirectRefusals, AnalysisAndFactorisation) {
  Dense a(Nonsymmetric());
  EXPECT_EQ(AnalyzeStructure(a.View(MemorySpace::kDevice)).status().code(),
            ErrorCode::kMemoryAccess);
  EXPECT_EQ(FactorDirect(a.View(MemorySpace::kDevice)).status().code(),
            ErrorCode::kMemoryAccess);
  for (const double bad : {std::numeric_limits<double>::quiet_NaN(),
                           std::numeric_limits<double>::infinity(),
                           -std::numeric_limits<double>::infinity()}) {
    Dense b(Nonsymmetric());
    b(2, 1) = bad;
    EXPECT_EQ(AnalyzeStructure(b.View()).status().code(),
              ErrorCode::kInvalidArgument);
    EXPECT_EQ(FactorDirect(b.View()).status().code(),
              ErrorCode::kInvalidArgument);
  }
  // A value outside the enumeration is what this case is about.
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  const auto bad_choice = static_cast<DirectChoice>(9);
  EXPECT_EQ(FactorDirect(a.View(), bad_choice).status().code(),
            ErrorCode::kInvalidArgument);
  const std::vector<std::pair<Rows, DirectChoice>> inadmissible = {
      {Tridiagonal(), DirectChoice::kDiagonal},
      {UpperBidiagonal(), DirectChoice::kLowerTriangular},
      {Lower(), DirectChoice::kUpperTriangular},
      {Nonsymmetric(), DirectChoice::kCholesky},
      {ZeroDiagonal(), DirectChoice::kCholesky},
      {Nonsymmetric(), DirectChoice::kLdlt},
      {Tall(), DirectChoice::kLu},
      {Tall(), DirectChoice::kBanded},
      {Wide(), DirectChoice::kLdlt},
  };
  for (const auto& [rows, choice] : inadmissible) {
    Dense m(rows);
    EXPECT_EQ(FactorDirect(m.View(), choice).status().code(),
              ErrorCode::kInvalidArgument);
  }
}

TEST(DirectRefusals, SolveLeavesTheOutputUnchanged) {
  Dense a(Nonsymmetric());
  Result<DirectFactorization> f = FactorDirect(a.View());
  ASSERT_TRUE(f.ok());
  Dense b(4, 2);
  Dense x(4, 2);
  for (double& v : x.data) {
    v = 7.5;
  }
  const std::vector<double> before = x.data;
  const auto expect_refused = [&](const Status& s, ErrorCode code) {
    EXPECT_EQ(s.code(), code);
    EXPECT_EQ(x.data, before);
  };
  Dense b_rows(3, 2);
  Dense x_rows(5, 2);
  Dense x_cols(4, 3);
  expect_refused(f->Solve(b_rows.View(), x.View()), ErrorCode::kShape);
  EXPECT_EQ(f->Solve(b.View(), x_rows.View()).code(), ErrorCode::kShape);
  EXPECT_EQ(f->Solve(b.View(), x_cols.View()).code(), ErrorCode::kShape);
  expect_refused(f->Solve(b.View(MemorySpace::kDevice), x.View()),
                 ErrorCode::kMemoryAccess);
  EXPECT_EQ(f->Solve(b.View(), x.View(MemorySpace::kDevice)).code(),
            ErrorCode::kMemoryAccess);
  expect_refused(f->Solve(x.View(), x.View()), ErrorCode::kInvalidArgument);
  // Each refusal left x_rows, x_cols and x as they were.
  EXPECT_EQ(x_rows.data, std::vector<double>(10, 0.0));
  EXPECT_EQ(x_cols.data, std::vector<double>(12, 0.0));
}

// The growth matrix of order n padded with the identity to order `order`
// (block diagonal), and b = (1, ..., 1, 0, 1, ...): ones but at row n - 1.
void GrowthSystem(index_t n, index_t order, Rows& rows,
                  std::vector<double>& b) {
  rows = Rows(static_cast<std::size_t>(order),
              std::vector<double>(static_cast<std::size_t>(order), 0.0));
  const Rows w = GrowthMatrix(n);
  for (index_t i = 0; i < order; ++i) {
    for (index_t j = 0; j < order; ++j) {
      const auto si = static_cast<std::size_t>(i);
      const auto sj = static_cast<std::size_t>(j);
      if (i < n && j < n) {
        rows[si][sj] = w[si][sj];
      } else if (i == j) {
        rows[si][sj] = 1.0;
      }
    }
  }
  b.assign(static_cast<std::size_t>(order), 1.0);
  b[static_cast<std::size_t>(n - 1)] = 0.0;
}

// The outcome of the automatic factorisation and solve of a growth system:
// the status of the factorisation, and when it succeeded the method it
// used and the status of the solve.
struct Growth {
  Status factor;
  DirectMethod method = DirectMethod::kDiagonal;
  Status solve;
};

Growth SolveGrowth(index_t n, index_t order, Rows& rows, std::vector<double>& b,
                   std::vector<double>& x) {
  GrowthSystem(n, order, rows, b);
  Dense a(rows);
  Result<DirectFactorization> f = FactorDirect(a.View());
  Growth out{f.status(), DirectMethod::kDiagonal, Status::Ok()};
  if (!f.ok()) {
    return out;
  }
  out.method = f->method();
  Dense bm(order, 1);
  bm.data = b;
  Dense xm(order, 1);
  out.solve = f->Solve(bm.View(), xm.View());
  x = xm.data;
  return out;
}

// The method ChooseDirectMethod gives for `rows`.
DirectMethod Chosen(const Rows& rows) {
  Dense a(rows);
  const Result<MatrixStructure> s = AnalyzeStructure(a.View());
  EXPECT_TRUE(s.ok());
  return ChooseDirectMethod(*s);
}

TEST(DirectBackwardError, GrowthIsRefinedOrReported) {
  // The review's case: order 55 padded to 150, kl = ku = 54; the banded
  // cost 150 (2 54 109 + 4 54 + 2 54 + 1) = 1814550 is below the LU cost
  // 2 150^3 / 3 + 2 150^2 = 2295000, so band LU is chosen. Its last
  // column grows to 2^54 and the first solution has a backward error of
  // about 1/56; the solve returns only a refined solution within the
  // bound, checked here in long double.
  Rows rows;
  std::vector<double> b;
  std::vector<double> x;
  const Growth padded = SolveGrowth(55, 150, rows, b, x);
  EXPECT_EQ(Chosen(rows), DirectMethod::kBanded);
  ASSERT_TRUE(padded.factor.ok()) << padded.factor.message();
  EXPECT_EQ(padded.method, DirectMethod::kBanded);
  ASSERT_TRUE(padded.solve.ok()) << padded.solve.message();
  EXPECT_LE(BackwardError(rows, x, b), BackwardErrorBound(150));
  // Unpadded, dense LU is chosen (2 55^3 / 3 + 2 55^2 = 116966.7 against the
  // banded 55 (2 54 109 + 4 54 + 2 54 + 1) = 665335), and dense_factor.h
  // reports the factor: its reciprocal condition estimate, at most 1, is
  // below n u rho = 55 2^-53 2^54 = 110. The automatic factorisation fails
  // with kNumerical, and so does dense LU named.
  const Growth alone = SolveGrowth(55, 55, rows, b, x);
  EXPECT_EQ(Chosen(rows), DirectMethod::kLu);
  EXPECT_EQ(alone.factor.code(), ErrorCode::kNumerical);
  Dense a(rows);
  EXPECT_EQ(FactorDirect(a.View(), DirectChoice::kLu).status().code(),
            ErrorCode::kNumerical);
}

TEST(DirectBackwardError, OracleRejectsNotFinite) {
  // The independent oracle of direct_test_support.h: on the identity of
  // order 3 with b = (1, 2, 3), the exact solution gives 0, a solution with
  // a quiet NaN or an infinity gives +infinity, and x = b / 2 gives
  // 1.5 / (1.5 + 3) = 1 / 3.
  const Rows identity = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
  const std::vector<double> b = {1, 2, 3};
  const long double inf = std::numeric_limits<long double>::infinity();
  EXPECT_EQ(BackwardError(identity, b, b), 0.0L);
  EXPECT_EQ(BackwardError(identity,
                          {1, std::numeric_limits<double>::quiet_NaN(), 3}, b),
            inf);
  EXPECT_EQ(BackwardError(identity,
                          {std::numeric_limits<double>::infinity(), 2, 3}, b),
            inf);
  EXPECT_EQ(BackwardError(identity, {0.5, 1, 1.5}, b), 1.0L / 3.0L);
  EXPECT_GT(BackwardError(identity,
                          {1, std::numeric_limits<double>::quiet_NaN(), 3}, b),
            BackwardErrorBound(3));
}

TEST(DirectBackwardError, RefinementStepsAndRejection) {
  // SolveRefined (src/direct_common.h) with A = I of order 3 and a solver
  // that returns half of its right-hand side: x_0 = b / 2 and each step
  // adds half the residual, x_3 = (15 / 16) b after the three steps, whose
  // backward error (1 / 16) / (15 / 16 + 1) = 1 / 31 is reported. An exact
  // solver is accepted at once.
  const std::vector<double> b = {2, -4, 8};
  const auto identity = [](const std::vector<double>& v,
                           std::vector<double>& av) { av = v; };
  std::vector<double> x(3, 0.0);
  std::vector<double> work(3, 0.0);
  int calls = 0;
  const internal_direct::Refined half = internal_direct::SolveRefined(
      b, x, work, 1.0,
      [&](std::vector<double>& w) {
        ++calls;
        for (double& v : w) {
          v /= 2.0;
        }
        return Status::Ok();
      },
      identity);
  EXPECT_TRUE(half.status.ok());
  EXPECT_TRUE(half.finite);
  EXPECT_FALSE(half.accepted);
  EXPECT_EQ(calls, 4);
  EXPECT_EQ(internal_direct::kRefinementSteps, 3);
  EXPECT_EQ(x, (std::vector<double>{1.875, -3.75, 7.5}));
  calls = 0;
  const internal_direct::Refined exact = internal_direct::SolveRefined(
      b, x, work, 1.0,
      [&](std::vector<double>&) {
        ++calls;
        return Status::Ok();
      },
      identity);
  EXPECT_TRUE(exact.accepted);
  EXPECT_EQ(calls, 1);
  EXPECT_EQ(x, b);
  EXPECT_EQ(internal_direct::BackwardErrorTolerance(3),
            32.0 * std::numeric_limits<double>::epsilon() / 2.0);
}

TEST(DirectBackwardError, EveryAcceptedSolutionMeetsTheBound) {
  // For every order 2 to 60, padded and not: a solve that succeeds has a
  // backward error, evaluated independently in long double, within the
  // bound; at order 5 (growth 16) every solve succeeds.
  for (index_t n = 2; n <= 60; ++n) {
    for (const index_t order : {n, n + 100}) {
      Rows rows;
      std::vector<double> b;
      std::vector<double> x;
      const Growth g = SolveGrowth(n, order, rows, b, x);
      const Status status = g.factor.ok() ? g.solve : g.factor;
      if (status.ok()) {
        EXPECT_LE(BackwardError(rows, x, b),
                  BackwardErrorBound(static_cast<std::size_t>(order)))
            << n << " " << order;
      } else {
        EXPECT_EQ(status.code(), ErrorCode::kNumerical) << n << " " << order;
      }
      if (n == 5) {
        EXPECT_TRUE(status.ok()) << order;
      }
    }
  }
}

TEST(DirectEmpty, NoColumnAndNoRow) {
  // A max x 0 matrix: QR with no reflector; a solve of no column computes
  // nothing (no workspace of max elements is made).
  const index_t big = std::numeric_limits<index_t>::max();
  const Layout<2> tall = *MakeLayout(*MakeExtents(big, 0), LayoutLeft{});
  const ArrayView<double, 2> a =
      *MakeArrayView(View<double>(nullptr, 0, MemorySpace::kHost), tall);
  Result<DirectFactorization> f = FactorDirect(a);
  ASSERT_TRUE(f.ok()) << f.status().message();
  EXPECT_EQ(f->method(), DirectMethod::kQr);
  const Layout<2> none = *MakeLayout(*MakeExtents(0, 0), LayoutLeft{});
  const ArrayView<double, 2> x =
      *MakeArrayView(View<double>(nullptr, 0, MemorySpace::kHost), none);
  EXPECT_TRUE(f->Solve(a, x).ok());
  // A square factorisation and a right-hand side of no column.
  Dense m(Nonsymmetric());
  Result<DirectFactorization> g = FactorDirect(m.View());
  ASSERT_TRUE(g.ok());
  Dense b0(4, 0);
  Dense x0(4, 0);
  EXPECT_TRUE(g->Solve(b0.View(), x0.View()).ok());
}

}  // namespace
}  // namespace imce
