// SPDX-License-Identifier: Apache-2.0
// The algebraic hierarchies (CTX-K-MULTIGRID): smoothed aggregation and
// classical coarsening on matrices whose coarsening is derived by hand,
// the Galerkin products, and the determinism of every setup.
//
// Hand derivations (the comments at each case give the steps):
// - classical coarsening of tridiag(-1, 2, -1) of order 7 selects the
//   C-points 1, 3, 5 (the ties of lambda go to the smaller index) and its
//   direct interpolation is linear interpolation (weights 1/2), with the
//   Galerkin matrix tridiag(-1/2, 1, -1/2): all exact;
// - classical coarsening of a 4 x 4 matrix with a weak negative and a
//   positive off-diagonal entry: C-points 1 and 3, weights 1/2 and
//   17/32 (exact binary fractions);
// - classical coarsening of a permuted path, where the rise of lambda at
//   the neighbours of new F-points decides the C-points {0, 2, 5};
// - smoothed aggregation: the aggregates {0, 1}, {2, 3, 4}, {5, 6} of
//   tridiag(-1, 2, -1) and {0, 1, 3, 6}, {2, 4, 5, 7, 8} of the 3 x 3
//   five-point Laplacian, with and without a weak coupling and with an
//   isolated point; P is compared with (I - (omega / rho) D^-1 A) T formed
//   here in long double from those aggregates (T_ia = 1 / sqrt(|a|), rho
//   the Gershgorin bound computed here), within 2^-40 (double) or 2^-16
//   (float) times its largest entry.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "imce/foundation/array/array.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas_options.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "imce/kernels/algebra/algebraic_multigrid.h"
#include "imce/kernels/algebra/multigrid.h"
#include "multigrid_test_support.h"

namespace imce {
namespace {

using multigrid_test::BitsOf;
using multigrid_test::Csr;
using multigrid_test::Dense;
using multigrid_test::EntriesOf;
using multigrid_test::Entry;
using multigrid_test::HostVector;
using multigrid_test::MaxAbs;
using multigrid_test::ModelProblem;
using multigrid_test::Product;
using multigrid_test::SameBits;

template <class T>
class AmgTest : public ::testing::Test {};
using Scalars = ::testing::Types<float, double>;
TYPED_TEST_SUITE(AmgTest, Scalars);

template <class T>
constexpr long double Tolerance() {
  return sizeof(T) == 8 ? 0x1p-40L : 0x1p-16L;
}

MultigridOptions TwoLevels() {
  MultigridOptions o;
  o.max_levels = 2;
  o.max_coarse_order = 1;
  return o;
}

AlgebraicMultigridOptions Method(AlgebraicCoarsening c) {
  AlgebraicMultigridOptions o;
  o.coarsening = c;
  return o;
}

std::vector<double> Tridiagonal(std::size_t n) {
  std::vector<double> a(n * n, 0.0);
  for (std::size_t i = 0; i < n; ++i) {
    a[(i * n) + i] = 2.0;
    if (i + 1 < n) {
      a[(i * n) + i + 1] = -1.0;
      a[((i + 1) * n) + i] = -1.0;
    }
  }
  return a;
}

// (I - (omega / rho) D^-1 A) T for aggregates `agg` (-1: none), rho the
// Gershgorin bound max_i sum_j |a_ij| / a_ii.
std::vector<long double> SmoothedAggregation(const std::vector<double>& a,
                                             std::size_t n,
                                             const std::vector<int>& agg,
                                             std::size_t count,
                                             long double omega) {
  std::vector<long double> t(n * count, 0.0L);
  std::vector<int> sizes(count, 0);
  for (const int g : agg) {
    if (g >= 0) {
      ++sizes[static_cast<std::size_t>(g)];
    }
  }
  for (std::size_t i = 0; i < n; ++i) {
    if (agg[i] >= 0) {
      const auto g = static_cast<std::size_t>(agg[i]);
      t[(i * count) + g] = 1.0L / std::sqrt(static_cast<long double>(sizes[g]));
    }
  }
  long double rho = 0.0L;
  for (std::size_t i = 0; i < n; ++i) {
    long double s = 0.0L;
    for (std::size_t j = 0; j < n; ++j) {
      s += std::fabs(static_cast<long double>(a[(i * n) + j]));
    }
    rho = std::max(rho, s / static_cast<long double>(a[(i * n) + i]));
  }
  std::vector<long double> s(n * n, 0.0L);
  for (std::size_t i = 0; i < n; ++i) {
    for (std::size_t j = 0; j < n; ++j) {
      s[(i * n) + j] =
          (i == j ? 1.0L : 0.0L) -
          ((omega / rho) * static_cast<long double>(a[(i * n) + j]) /
           static_cast<long double>(a[(i * n) + i]));
    }
  }
  return Product(s, t, n, n, count);
}

template <class T>
void ExpectNear(const std::vector<long double>& got,
                const std::vector<long double>& expected) {
  ASSERT_EQ(got.size(), expected.size());
  const long double bound = Tolerance<T>() * MaxAbs(expected);
  for (std::size_t i = 0; i < got.size(); ++i) {
    ASSERT_TRUE(std::isfinite(got[i]));
    EXPECT_LE(std::fabs(got[i] - expected[i]), bound) << "entry " << i;
  }
}

TYPED_TEST(AmgTest, ClassicalOnTheLaplacianIsLinearInterpolation) {
  using T = TypeParam;
  // lambda = |S_i^T| = 1, 2, 2, 2, 2, 2, 1. Point 1 (largest, smallest
  // index) becomes C, 0 and 2 F, lambda_3 rises to 3; then 3 is C, 4 F,
  // lambda_5 = 3; then 5 is C and 6 F. An F-point i with C-neighbours j:
  // alpha_i = (sum of its negative entries) / (sum over j) = 1,
  // w_ij = -a_ij / a_ii = 1/2.
  const CsrMatrix<T> a = Csr<T>(7, 7, EntriesOf(7, 7, Tridiagonal(7)));
  Result<Multigrid<T>> m = MakeAlgebraicMultigrid<T>(
      a, Method(AlgebraicCoarsening::kClassical), TwoLevels(), nullptr);
  ASSERT_TRUE(m.ok()) << m.status().message();
  ASSERT_EQ(m->levels(), 2);
  std::vector<long double> p(21, 0.0L);
  for (std::size_t c = 0; c < 3; ++c) {
    p[(((2 * c) + 1) * 3) + c] = 1.0L;
    p[((2 * c) * 3) + c] = 0.5L;
    p[(((2 * c) + 2) * 3) + c] = 0.5L;
  }
  EXPECT_EQ(Dense(m->prolongation(0)), p);
  std::vector<long double> r(21, 0.0L);
  for (std::size_t i = 0; i < 7; ++i) {
    for (std::size_t c = 0; c < 3; ++c) {
      r[(c * 7) + i] = p[(i * 3) + c];
    }
  }
  EXPECT_EQ(Dense(m->restriction(0)), r);
  const std::vector<long double> coarse = {1.0L,  -0.5L, 0.0L,  -0.5L, 1.0L,
                                           -0.5L, 0.0L,  -0.5L, 1.0L};
  EXPECT_EQ(Dense(m->matrix(1)), coarse);
}

TYPED_TEST(AmgTest, ClassicalWeakAndPositiveEntries) {
  using T = TypeParam;
  // theta = 1/4: in rows 0 and 2 the entry -1/4 is below 1/4 of the
  // largest negative magnitude 2, so S_0 = {1}, S_1 = {0, 2},
  // S_2 = {1, 3}, S_3 = {2}; lambda = 1, 2, 2, 1. Point 1 becomes C, 0 and
  // 2 F (lambda_3 rises to 2), then 3 is C. Row 0: a~ = 4 + 1/2,
  // alpha = (-2 - 1/4) / (-2) = 9/8, w = -(9/8)(-2) / (9/2) = 1/2.
  // Row 2: a~ = 4, alpha = (-1/4 - 2 - 2) / (-4) = 17/16,
  // w = -(17/16)(-2) / 4 = 17/32 for both C-points.
  const std::vector<double> dense = {4.0,  -2.0, -0.25, 0.5,  -2.0, 4.0,
                                     -2.0, 0.0,  -0.25, -2.0, 4.0,  -2.0,
                                     0.5,  0.0,  -2.0,  4.0};
  const CsrMatrix<T> a = Csr<T>(4, 4, EntriesOf(4, 4, dense));
  Result<Multigrid<T>> m = MakeAlgebraicMultigrid<T>(
      a, Method(AlgebraicCoarsening::kClassical), TwoLevels(), nullptr);
  ASSERT_TRUE(m.ok()) << m.status().message();
  const std::vector<long double> p = {0.5L,          0.0L,          1.0L, 0.0L,
                                      17.0L / 32.0L, 17.0L / 32.0L, 0.0L, 1.0L};
  EXPECT_EQ(Dense(m->prolongation(0)), p);
}

TYPED_TEST(AmgTest, ClassicalRaisesLambdaOfNeighboursOfNewFPoints) {
  using T = TypeParam;
  // The path 4 - 0 - 1 - 5 - 3 - 2 (a_ii = 2, a_ij = -1 on its edges):
  // lambda = 2, 2, 1, 2, 1, 2 for points 0..5. Point 0 becomes C, its
  // neighbours 1 and 4 F; F-point 1 depends on the undecided point 5, whose
  // lambda rises to 3, so 5 becomes C (without that rise 3 would be taken,
  // the smaller index of lambda 2), then 3 is F and lambda_2 = 2, so 2 is
  // C: C = {0, 2, 5} with coarse indices 0, 1, 2. Rows 1 and 3 interpolate
  // 1/2 from both C-neighbours, row 4 alpha = 1, w = 1/2 from point 0.
  const std::vector<Entry> e = {
      {0, 0, 2.0},  {0, 1, -1.0}, {0, 4, -1.0}, {1, 0, -1.0},
      {1, 1, 2.0},  {1, 5, -1.0}, {2, 2, 2.0},  {2, 3, -1.0},
      {3, 2, -1.0}, {3, 3, 2.0},  {3, 5, -1.0}, {4, 0, -1.0},
      {4, 4, 2.0},  {5, 1, -1.0}, {5, 3, -1.0}, {5, 5, 2.0}};
  const CsrMatrix<T> a = Csr<T>(6, 6, e);
  Result<Multigrid<T>> m = MakeAlgebraicMultigrid<T>(
      a, Method(AlgebraicCoarsening::kClassical), TwoLevels(), nullptr);
  ASSERT_TRUE(m.ok()) << m.status().message();
  const std::vector<long double> p = {1.0L, 0.0L, 0.0L, 0.5L, 0.0L, 0.5L,
                                      0.0L, 1.0L, 0.0L, 0.0L, 0.5L, 0.5L,
                                      0.5L, 0.0L, 0.0L, 0.0L, 0.0L, 1.0L};
  EXPECT_EQ(Dense(m->prolongation(0)), p);
}

TYPED_TEST(AmgTest, ClassicalIsolatedPointHasNoInterpolation) {
  using T = TypeParam;
  // tridiag(-1, 2, -1) of order 3 and a point without off-diagonal
  // entries: C = {1}; the isolated point 3 is an F-point with an empty row.
  const std::vector<Entry> e = {{0, 0, 2.0}, {0, 1, -1.0}, {1, 0, -1.0},
                                {1, 1, 2.0}, {1, 2, -1.0}, {2, 1, -1.0},
                                {2, 2, 2.0}, {3, 3, 5.0}};
  const CsrMatrix<T> a = Csr<T>(4, 4, e);
  Result<Multigrid<T>> m = MakeAlgebraicMultigrid<T>(
      a, Method(AlgebraicCoarsening::kClassical), TwoLevels(), nullptr);
  ASSERT_TRUE(m.ok()) << m.status().message();
  const std::vector<long double> p = {0.5L, 1.0L, 0.5L, 0.0L};
  EXPECT_EQ(Dense(m->prolongation(0)), p);
  EXPECT_EQ(m->prolongation(0).entries(), 3);
}

TYPED_TEST(AmgTest, AggregationOfTheOneDimensionalLaplacian) {
  using T = TypeParam;
  // Pass 1: 0 is a root with {1}; 2 has the aggregated neighbour 1; 3 is a
  // root with {2, 4}; 5 has 4; 6 is a root with {5}. Nothing is left for
  // pass 2. rho = 2.
  const std::vector<double> dense = Tridiagonal(7);
  const CsrMatrix<T> a = Csr<T>(7, 7, EntriesOf(7, 7, dense));
  Result<Multigrid<T>> m = MakeAlgebraicMultigrid<T>(
      a, Method(AlgebraicCoarsening::kSmoothedAggregation), TwoLevels(),
      nullptr);
  ASSERT_TRUE(m.ok()) << m.status().message();
  ASSERT_EQ(m->matrix(1).rows(), 3);
  ExpectNear<T>(
      Dense(m->prolongation(0)),
      SmoothedAggregation(dense, 7, {0, 0, 1, 1, 1, 2, 2}, 3, 4.0L / 3.0L));
}

TYPED_TEST(AmgTest, AggregationOfTheTwoDimensionalLaplacian) {
  using T = TypeParam;
  // The 3 x 3 five-point Laplacian (4, -1), points x + 3 y. Pass 1: 0 is a
  // root with {1, 3}; 2 (neighbour 1) and 4 (neighbours 1, 3) are not
  // roots; 5 is a root with {2, 4, 8}; 6 (3) and 7 (4) are not. Pass 2: 6
  // joins the aggregate of 3 (its first neighbour), 7 that of 4.
  std::vector<double> dense(81, 0.0);
  for (int i = 0; i < 9; ++i) {
    const auto u = static_cast<std::size_t>(i);
    dense[(u * 9) + u] = 4.0;
    const int x = i % 3;
    const int y = i / 3;
    for (const int j : {x > 0 ? i - 1 : -1, x < 2 ? i + 1 : -1,
                        y > 0 ? i - 3 : -1, y < 2 ? i + 3 : -1}) {
      if (j >= 0) {
        dense[(u * 9) + static_cast<std::size_t>(j)] = -1.0;
      }
    }
  }
  const CsrMatrix<T> a = Csr<T>(9, 9, EntriesOf(9, 9, dense));
  Result<Multigrid<T>> m = MakeAlgebraicMultigrid<T>(
      a, Method(AlgebraicCoarsening::kSmoothedAggregation), TwoLevels(),
      nullptr);
  ASSERT_TRUE(m.ok()) << m.status().message();
  ASSERT_EQ(m->matrix(1).rows(), 2);
  ExpectNear<T>(Dense(m->prolongation(0)),
                SmoothedAggregation(dense, 9, {0, 0, 1, 0, 1, 1, 0, 1, 1}, 2,
                                    4.0L / 3.0L));
}

TYPED_TEST(AmgTest, AggregationStrengthAndIsolatedPoints) {
  using T = TypeParam;
  // |a_12| = 1/100 < theta sqrt(a_11 a_22) = 0.08 * 2 for theta = 0.08:
  // point 2 is isolated (no aggregate); with theta = 0 it is a strong
  // neighbour of 1 and pass 2 adds 2 to the aggregate {0, 1}.
  const std::vector<double> dense = {2.0,   -1.0, 0.0,   -1.0, 2.0,
                                     -0.01, 0.0,  -0.01, 2.0};
  const CsrMatrix<T> a = Csr<T>(3, 3, EntriesOf(3, 3, dense));
  AlgebraicMultigridOptions weak =
      Method(AlgebraicCoarsening::kSmoothedAggregation);
  weak.aggregation_strength = 0.08;
  Result<Multigrid<T>> isolated =
      MakeAlgebraicMultigrid<T>(a, weak, TwoLevels(), nullptr);
  ASSERT_TRUE(isolated.ok()) << isolated.status().message();
  ExpectNear<T>(Dense(isolated->prolongation(0)),
                SmoothedAggregation(dense, 3, {0, 0, -1}, 1, 4.0L / 3.0L));
  Result<Multigrid<T>> joined = MakeAlgebraicMultigrid<T>(
      a, Method(AlgebraicCoarsening::kSmoothedAggregation), TwoLevels(),
      nullptr);
  ASSERT_TRUE(joined.ok()) << joined.status().message();
  ExpectNear<T>(Dense(joined->prolongation(0)),
                SmoothedAggregation(dense, 3, {0, 0, 0}, 1, 4.0L / 3.0L));
  // A point without off-diagonal entries has an empty row of P.
  const std::vector<Entry> e = {
      {0, 0, 2.0}, {0, 1, -1.0}, {1, 0, -1.0}, {1, 1, 2.0}, {2, 2, 3.0}};
  Result<Multigrid<T>> alone = MakeAlgebraicMultigrid<T>(
      Csr<T>(3, 3, e), Method(AlgebraicCoarsening::kSmoothedAggregation),
      TwoLevels(), nullptr);
  ASSERT_TRUE(alone.ok()) << alone.status().message();
  EXPECT_EQ(alone->prolongation(0).rows(), 3);
  EXPECT_EQ(alone->prolongation(0).row_offsets().data()[2],
            alone->prolongation(0).row_offsets().data()[3]);
}

TYPED_TEST(AmgTest, ClassicalStrengthAtItsThreshold) {
  using T = TypeParam;
  // The path with a_01 = a_23 = -2, a_12 = -1, a_ii = 4. With theta = 1/2,
  // -a_12 = 1 equals 1/2 of the largest negative magnitude 2 of rows 1 and
  // 2 and is strong: S = {1}, {0, 2}, {1, 3}, {2}, lambda = 1, 2, 2, 1;
  // 1 becomes C, 0 and 2 F (lambda_3 rises to 2), then 3 is C. Row 0:
  // alpha = 1, w = 2/4; row 2: alpha = (-1 - 2) / (-1 - 2) = 1, weights
  // 1/4 and 2/4. Above 1/2 (and at 1) it is weak: S = {1}, {0}, {3}, {2},
  // every lambda 1; 0 becomes C and 1 F, then 2 is C and 3 F. Row 1:
  // alpha = (-2 - 1) / (-2) = 3/2, w = (3/2)(2)/4 = 3/4; row 3: w = 2/4.
  const std::vector<Entry> e = {
      {0, 0, 4.0},  {0, 1, -2.0}, {1, 0, -2.0}, {1, 1, 4.0},  {1, 2, -1.0},
      {2, 1, -1.0}, {2, 2, 4.0},  {2, 3, -2.0}, {3, 2, -2.0}, {3, 3, 4.0}};
  const CsrMatrix<T> a = Csr<T>(4, 4, e);
  AlgebraicMultigridOptions o = Method(AlgebraicCoarsening::kClassical);
  o.classical_strength = 0.5;
  Result<Multigrid<T>> at =
      MakeAlgebraicMultigrid<T>(a, o, TwoLevels(), nullptr);
  ASSERT_TRUE(at.ok()) << at.status().message();
  const std::vector<long double> strong = {0.5L,  0.0L, 1.0L, 0.0L,
                                           0.25L, 0.5L, 0.0L, 1.0L};
  EXPECT_EQ(Dense(at->prolongation(0)), strong);
  const std::vector<long double> weak = {1.0L, 0.0L, 0.75L, 0.0L,
                                         0.0L, 1.0L, 0.0L,  0.5L};
  for (const double theta : {std::nextafter(0.5, 1.0), 1.0}) {
    o.classical_strength = theta;
    Result<Multigrid<T>> above =
        MakeAlgebraicMultigrid<T>(a, o, TwoLevels(), nullptr);
    ASSERT_TRUE(above.ok()) << above.status().message();
    EXPECT_EQ(Dense(above->prolongation(0)), weak) << theta;
  }
}

TYPED_TEST(AmgTest, AggregationStrengthAtItsThreshold) {
  using T = TypeParam;
  // Unequal diagonals 1 and 4: |a_01| = 1 equals theta sqrt(a_00 a_11) =
  // 1/2 * 2 at theta = 1/2, so 0 and 1 form one aggregate; above 1/2 (and
  // at 1) both points are isolated and no coarse unknown is left.
  const std::vector<double> dense = {1.0, -1.0, -1.0, 4.0};
  const CsrMatrix<T> a = Csr<T>(2, 2, EntriesOf(2, 2, dense));
  AlgebraicMultigridOptions o =
      Method(AlgebraicCoarsening::kSmoothedAggregation);
  o.aggregation_strength = 0.5;
  Result<Multigrid<T>> at =
      MakeAlgebraicMultigrid<T>(a, o, TwoLevels(), nullptr);
  ASSERT_TRUE(at.ok()) << at.status().message();
  ExpectNear<T>(Dense(at->prolongation(0)),
                SmoothedAggregation(dense, 2, {0, 0}, 1, 4.0L / 3.0L));
  for (const double theta : {std::nextafter(0.5, 1.0), 1.0}) {
    o.aggregation_strength = theta;
    MultigridReport r;
    EXPECT_EQ(MakeAlgebraicMultigrid<T>(a, o, TwoLevels(), &r).status().code(),
              ErrorCode::kNumerical);
    EXPECT_EQ(r.failure, MultigridFailure::kEmptyCoarseLevel) << theta;
  }
}

TYPED_TEST(AmgTest, StoredZerosAreNotStrong) {
  using T = TypeParam;
  // 2 I with stored zero off-diagonal entries: at strength 0 a zero is
  // neither a strong neighbour (aggregation) nor a strong dependence
  // (classical), so every point is isolated and no coarse unknown is left.
  const std::vector<Entry> e = {{0, 0, 2.0}, {0, 1, 0.0}, {1, 0, 0.0},
                                {1, 1, 2.0}, {1, 2, 0.0}, {2, 1, 0.0},
                                {2, 2, 2.0}};
  const CsrMatrix<T> a = Csr<T>(3, 3, e);
  ASSERT_EQ(a.entries(), 7);
  for (const AlgebraicCoarsening c : {AlgebraicCoarsening::kSmoothedAggregation,
                                      AlgebraicCoarsening::kClassical}) {
    AlgebraicMultigridOptions o = Method(c);
    o.aggregation_strength = 0.0;
    o.classical_strength = 0.0;
    MultigridReport r;
    EXPECT_EQ(MakeAlgebraicMultigrid<T>(a, o, TwoLevels(), &r).status().code(),
              ErrorCode::kNumerical);
    EXPECT_EQ(r.failure, MultigridFailure::kEmptyCoarseLevel);
  }
}

TYPED_TEST(AmgTest, ProlongationWeightIsUsed) {
  using T = TypeParam;
  const std::vector<double> dense = Tridiagonal(7);
  const CsrMatrix<T> a = Csr<T>(7, 7, EntriesOf(7, 7, dense));
  AlgebraicMultigridOptions o =
      Method(AlgebraicCoarsening::kSmoothedAggregation);
  o.prolongation_weight = 0.5;
  Result<Multigrid<T>> m =
      MakeAlgebraicMultigrid<T>(a, o, TwoLevels(), nullptr);
  ASSERT_TRUE(m.ok());
  ExpectNear<T>(Dense(m->prolongation(0)),
                SmoothedAggregation(dense, 7, {0, 0, 1, 1, 1, 2, 2}, 3, 0.5L));
}

TYPED_TEST(AmgTest, GalerkinMatchesDenseProduct) {
  using T = TypeParam;
  const index_t n = multigrid_test::Order(2, 15);
  const CsrMatrix<T> a = Csr<T>(n, n, ModelProblem(2, 15, true));
  for (const AlgebraicCoarsening c : {AlgebraicCoarsening::kSmoothedAggregation,
                                      AlgebraicCoarsening::kClassical}) {
    Result<Multigrid<T>> m =
        MakeAlgebraicMultigrid<T>(a, Method(c), TwoLevels(), nullptr);
    ASSERT_TRUE(m.ok());
    const auto fine = static_cast<std::size_t>(n);
    const auto coarse = static_cast<std::size_t>(m->matrix(1).rows());
    const std::vector<long double> p = Dense(m->prolongation(0));
    const std::vector<long double> r = Dense(m->restriction(0));
    for (std::size_t i = 0; i < fine; ++i) {
      for (std::size_t j = 0; j < coarse; ++j) {
        EXPECT_EQ(r[(j * fine) + i], p[(i * coarse) + j]);
      }
    }
    const std::vector<long double> rap =
        Product(r, Product(Dense(m->matrix(0)), p, fine, fine, coarse), coarse,
                fine, coarse);
    ExpectNear<T>(Dense(m->matrix(1)), rap);
  }
}

// Two solve reports equal field by field, the doubles bit for bit (the
// NaN threshold of full multigrid included).
void ExpectSameReport(const MultigridSolveReport& x,
                      const MultigridSolveReport& y) {
  EXPECT_EQ(x.outcome, y.outcome);
  EXPECT_EQ(x.cycles, y.cycles);
  EXPECT_EQ(BitsOf(x.threshold), BitsOf(y.threshold));
  ASSERT_EQ(x.residual_norms.size(), y.residual_norms.size());
  for (std::size_t k = 0; k < x.residual_norms.size(); ++k) {
    EXPECT_EQ(BitsOf(x.residual_norms[k]), BitsOf(y.residual_norms[k]));
  }
  EXPECT_EQ(x.visits, y.visits);
}

TYPED_TEST(AmgTest, SetupsAreDeterministic) {
  using T = TypeParam;
  const index_t n = multigrid_test::Order(2, 31);
  const CsrMatrix<T> a = Csr<T>(n, n, ModelProblem(2, 31, true));
  const MultigridOptions o;
  const auto check = [](const Multigrid<T>& x, const Multigrid<T>& y) {
    ASSERT_EQ(x.levels(), y.levels());
    for (std::int64_t l = 0; l < x.levels(); ++l) {
      EXPECT_TRUE(SameBits(x.matrix(l), y.matrix(l))) << "level " << l;
      EXPECT_TRUE(SameBits(x.prolongation(l), y.prolongation(l)));
      EXPECT_TRUE(SameBits(x.restriction(l), y.restriction(l)));
    }
    // The same solves on both hierarchies: the same bits.
    const index_t order = x.matrix(0).rows();
    const Array<T, 1> b =
        HostVector<T>(multigrid_test::PseudoRandom(order, 11));
    const std::vector<double> start = multigrid_test::PseudoRandom(order, 12);
    for (const MultigridCycle c :
         {MultigridCycle::kV, MultigridCycle::kW, MultigridCycle::kF}) {
      Array<T, 1> u = HostVector<T>(start);
      Array<T, 1> v = HostVector<T>(start);
      MultigridSolveOptions so;
      so.cycle = c;
      so.relative_tolerance = sizeof(T) == 8 ? 1e-8 : 1e-4;
      MultigridSolveReport ru;
      MultigridSolveReport rv;
      ASSERT_TRUE(SolveMultigrid<T>(x, b.view(), u.view(), so, ru).ok());
      ASSERT_TRUE(SolveMultigrid<T>(y, b.view(), v.view(), so, rv).ok());
      EXPECT_EQ(BitsOf(u), BitsOf(v));
      ExpectSameReport(ru, rv);
      FullMultigridOptions fo;
      fo.cycle = c;
      ASSERT_TRUE(SolveFullMultigrid<T>(x, b.view(), u.view(), fo, ru).ok());
      ASSERT_TRUE(SolveFullMultigrid<T>(y, b.view(), v.view(), fo, rv).ok());
      EXPECT_EQ(BitsOf(u), BitsOf(v));
      ASSERT_EQ(ru.residual_norms.size(), 1U);
      ExpectSameReport(ru, rv);
      Result<MultigridPreconditioner<T>> px =
          MakeMultigridPreconditioner<T>(x, c);
      Result<MultigridPreconditioner<T>> py =
          MakeMultigridPreconditioner<T>(y, c);
      ASSERT_TRUE(px.ok() && py.ok());
      ASSERT_TRUE(
          px->Apply(Transpose::kNo, T{1}, b.view(), T{0}, u.view()).ok());
      ASSERT_TRUE(
          py->Apply(Transpose::kNo, T{1}, b.view(), T{0}, v.view()).ok());
      EXPECT_EQ(BitsOf(u), BitsOf(v));
    }
  };
  for (const AlgebraicCoarsening c : {AlgebraicCoarsening::kSmoothedAggregation,
                                      AlgebraicCoarsening::kClassical}) {
    Result<Multigrid<T>> x =
        MakeAlgebraicMultigrid<T>(a, Method(c), o, nullptr);
    Result<Multigrid<T>> y =
        MakeAlgebraicMultigrid<T>(a, Method(c), o, nullptr);
    ASSERT_TRUE(x.ok() && y.ok());
    EXPECT_GT(x->levels(), 2);
    check(*x, *y);
  }
  Result<Multigrid<T>> x =
      MakeGeometricMultigrid<T>(a, MultigridGrid{2, {31, 31, 1}}, o, nullptr);
  Result<Multigrid<T>> y =
      MakeGeometricMultigrid<T>(a, MultigridGrid{2, {31, 31, 1}}, o, nullptr);
  ASSERT_TRUE(x.ok() && y.ok());
  check(*x, *y);
}

}  // namespace
}  // namespace imce
