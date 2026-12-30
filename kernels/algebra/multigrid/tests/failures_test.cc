// SPDX-License-Identifier: Apache-2.0
// The named failures of multigrid (CTX-K-MULTIGRID): each MultigridFailure
// with its level and row on small matrices whose failure is derived by
// hand, and the outcomes of the solves that end without convergence.
// Each setup failure returns ErrorCode::kNumerical and writes a report with
// the failure, the level and the row and zero counts; the same call
// without a report returns the same status (code and message).
#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "imce/foundation/array/array.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "imce/kernels/algebra/algebraic_multigrid.h"
#include "imce/kernels/algebra/multigrid.h"
#include "multigrid_test_support.h"

namespace imce {
namespace {

using multigrid_test::Csr;
using multigrid_test::EntriesOf;
using multigrid_test::Entry;
using multigrid_test::HostVector;
using multigrid_test::Values;

template <class T>
class FailuresTest : public ::testing::Test {};
using Scalars = ::testing::Types<float, double>;
TYPED_TEST_SUITE(FailuresTest, Scalars);

MultigridOptions Deep() {
  MultigridOptions o;
  o.max_coarse_order = 1;
  return o;
}

AlgebraicMultigridOptions Method(AlgebraicCoarsening c) {
  AlgebraicMultigridOptions o;
  o.coarsening = c;
  return o;
}

// Checks the failure, its report, and the same status without a report.
template <class T, class Make>
void ExpectFailure(Make make, MultigridFailure failure, std::int64_t level,
                   index_t row) {
  MultigridReport report;
  report.levels = 9;
  report.unknowns = 9;
  report.entries = 9;
  report.transfer_entries = 9;
  report.grid_complexity = 9.0;
  report.operator_complexity = 9.0;
  const Result<Multigrid<T>> m = make(&report);
  ASSERT_FALSE(m.ok());
  EXPECT_EQ(m.status().code(), ErrorCode::kNumerical);
  EXPECT_EQ(report.failure, failure);
  EXPECT_EQ(report.level, level);
  EXPECT_EQ(report.row, row);
  EXPECT_EQ(report.levels, 0);
  EXPECT_EQ(report.unknowns, 0);
  EXPECT_EQ(report.entries, 0);
  EXPECT_EQ(report.transfer_entries, 0);
  EXPECT_EQ(report.grid_complexity, 0.0);
  EXPECT_EQ(report.operator_complexity, 0.0);
  const Result<Multigrid<T>> again = make(nullptr);
  ASSERT_FALSE(again.ok());
  EXPECT_EQ(again.status().code(), m.status().code());
  EXPECT_EQ(std::string(again.status().message()),
            std::string(m.status().message()));
}

// Every setup on a matrix: the geometric one on a 1D grid of its order.
template <class T>
void ExpectEverySetup(const CsrMatrix<T>& a, const MultigridOptions& o,
                      MultigridFailure failure, std::int64_t level,
                      index_t row) {
  ExpectFailure<T>(
      [&](MultigridReport* r) {
        return MakeGeometricMultigrid<T>(a, MultigridGrid{1, {a.rows(), 1, 1}},
                                         o, r);
      },
      failure, level, row);
  for (const AlgebraicCoarsening c : {AlgebraicCoarsening::kSmoothedAggregation,
                                      AlgebraicCoarsening::kClassical}) {
    ExpectFailure<T>(
        [&](MultigridReport* r) {
          return MakeAlgebraicMultigrid<T>(a, Method(c), o, r);
        },
        failure, level, row);
  }
}

TYPED_TEST(FailuresTest, DiagonalNotPositiveOnTheFinestLevel) {
  using T = TypeParam;
  // Row 1: a zero stored diagonal; row 2: negative; row 3: not stored.
  const std::vector<Entry> zero = {{0, 0, 2.0}, {0, 1, -1.0}, {1, 0, -1.0},
                                   {1, 1, 0.0}, {2, 2, -1.0}, {3, 2, 1.0}};
  ExpectEverySetup(Csr<T>(4, 4, zero), Deep(),
                   MultigridFailure::kNonPositiveDiagonal, 0, 1);
  const std::vector<Entry> negative = {
      {0, 0, 2.0}, {1, 1, 2.0}, {2, 2, -1.0}, {3, 2, 1.0}};
  ExpectEverySetup(Csr<T>(4, 4, negative), Deep(),
                   MultigridFailure::kNonPositiveDiagonal, 0, 2);
  const std::vector<Entry> missing = {
      {0, 0, 2.0}, {1, 1, 2.0}, {2, 2, 3.0}, {3, 2, 1.0}};
  ExpectEverySetup(Csr<T>(4, 4, missing), Deep(),
                   MultigridFailure::kNonPositiveDiagonal, 0, 3);
}

TYPED_TEST(FailuresTest, DiagonalNotPositiveOnACoarseLevel) {
  using T = TypeParam;
  // Grid of 3 points: P = (1/2, 1, 1/2)^T, R = P^T / 2; for
  // A = [[1, -3, 0], [-3, 1, -3], [0, -3, 1]], P^T A P = 1/4 + 1 + 1/4
  // - 2 (3/2) - 2 (3/2) = -9/2, so A_1 = -9/4.
  const std::vector<double> a = {1.0,  -3.0, 0.0,  -3.0, 1.0,
                                 -3.0, 0.0,  -3.0, 1.0};
  const CsrMatrix<T> m = Csr<T>(3, 3, EntriesOf(3, 3, a));
  ExpectFailure<T>(
      [&](MultigridReport* r) {
        return MakeGeometricMultigrid<T>(m, MultigridGrid{1, {3, 1, 1}}, Deep(),
                                         r);
      },
      MultigridFailure::kNonPositiveDiagonal, 1, 0);
}

TYPED_TEST(FailuresTest, CoarsestNotPositiveDefinite) {
  using T = TypeParam;
  const MultigridOptions one;  // order 2 <= 64: a single level
  // Singular: the 1D Neumann Laplacian, pivot 1 - 1 = 0 at k = 1.
  const std::vector<double> neumann = {1.0, -1.0, -1.0, 1.0};
  ExpectEverySetup(Csr<T>(2, 2, EntriesOf(2, 2, neumann)), one,
                   MultigridFailure::kSingularCoarse, 0, 1);
  // Indefinite: pivot 1 - 4 = -3 at k = 1.
  const std::vector<double> indefinite = {1.0, 2.0, 2.0, 1.0};
  ExpectEverySetup(Csr<T>(2, 2, EntriesOf(2, 2, indefinite)), one,
                   MultigridFailure::kSingularCoarse, 0, 1);
  // Nearly singular: pivot 2^-e at k = 1 below 4 n u a_11 = 8 u (1 + 2^-e)
  // (e = 51 double, 22 float); accepted with e = 45 or 18.
  const bool dbl = sizeof(T) == 8;
  const double near = 1.0 + std::ldexp(1.0, dbl ? -51 : -22);
  const std::vector<double> nearly = {1.0, -1.0, -1.0, near};
  ExpectEverySetup(Csr<T>(2, 2, EntriesOf(2, 2, nearly)), one,
                   MultigridFailure::kSingularCoarse, 0, 1);
  const double fine = 1.0 + std::ldexp(1.0, dbl ? -45 : -18);
  const std::vector<double> regular = {1.0, -1.0, -1.0, fine};
  const CsrMatrix<T> accepted = Csr<T>(2, 2, EntriesOf(2, 2, regular));
  EXPECT_TRUE(MakeGeometricMultigrid<T>(accepted, MultigridGrid{1, {2, 1, 1}},
                                        one, nullptr)
                  .ok());
  EXPECT_TRUE(MakeAlgebraicMultigrid<T>(accepted, AlgebraicMultigridOptions{},
                                        one, nullptr)
                  .ok());
}

template <class T>
CsrMatrix<T> TwiceIdentity(index_t n) {
  std::vector<Entry> e;
  e.reserve(static_cast<std::size_t>(n));
  for (index_t i = 0; i < n; ++i) {
    e.push_back({i, i, 2.0});
  }
  return Csr<T>(n, n, e);
}

TYPED_TEST(FailuresTest, CoarsestTooLarge) {
  using T = TypeParam;
  EXPECT_EQ(kMaxMultigridCoarseOrder, 4096);
  // 4098 points (even): the grid is not coarsened.
  const CsrMatrix<T> even = TwiceIdentity<T>(4098);
  ExpectFailure<T>(
      [&](MultigridReport* r) {
        return MakeGeometricMultigrid<T>(even, MultigridGrid{1, {4098, 1, 1}},
                                         Deep(), r);
      },
      MultigridFailure::kCoarseTooLarge, 0, -1);
  // 8195 points and two levels: the coarsest has 4097.
  const CsrMatrix<T> odd = TwiceIdentity<T>(8195);
  MultigridOptions two = Deep();
  two.max_levels = 2;
  ExpectFailure<T>(
      [&](MultigridReport* r) {
        return MakeGeometricMultigrid<T>(odd, MultigridGrid{1, {8195, 1, 1}},
                                         two, r);
      },
      MultigridFailure::kCoarseTooLarge, 1, -1);
  // One level of order 4097.
  MultigridOptions single = Deep();
  single.max_levels = 1;
  ExpectEverySetup(TwiceIdentity<T>(4097), single,
                   MultigridFailure::kCoarseTooLarge, 0, -1);
}

TYPED_TEST(FailuresTest, EmptyCoarseLevel) {
  using T = TypeParam;
  // A diagonal matrix has no strong connection: every point is isolated
  // (aggregation) or an F-point (classical).
  for (const AlgebraicCoarsening c : {AlgebraicCoarsening::kSmoothedAggregation,
                                      AlgebraicCoarsening::kClassical}) {
    ExpectFailure<T>(
        [&](MultigridReport* r) {
          return MakeAlgebraicMultigrid<T>(TwiceIdentity<T>(5), Method(c),
                                           Deep(), r);
        },
        MultigridFailure::kEmptyCoarseLevel, 0, -1);
  }
}

TYPED_TEST(FailuresTest, CoarseningStalled) {
  using T = TypeParam;
  // tridiag(-1, 2, -1) of order 7 keeps 3 unknowns with either method
  // (amg_test.cc): 3 > 0.4 * 7 stalls, 3 <= 0.43 * 7 does not.
  std::vector<Entry> e;
  for (index_t i = 0; i < 7; ++i) {
    if (i > 0) {
      e.push_back({i, i - 1, -1.0});
    }
    e.push_back({i, i, 2.0});
    if (i < 6) {
      e.push_back({i, i + 1, -1.0});
    }
  }
  const CsrMatrix<T> a = Csr<T>(7, 7, e);
  MultigridOptions two = Deep();
  two.max_levels = 2;
  for (const AlgebraicCoarsening c : {AlgebraicCoarsening::kSmoothedAggregation,
                                      AlgebraicCoarsening::kClassical}) {
    AlgebraicMultigridOptions o = Method(c);
    o.stall_ratio = 0.4;
    ExpectFailure<T>(
        [&](MultigridReport* r) {
          return MakeAlgebraicMultigrid<T>(a, o, two, r);
        },
        MultigridFailure::kCoarseningStalled, 0, -1);
    o.stall_ratio = 0.43;
    Result<Multigrid<T>> m = MakeAlgebraicMultigrid<T>(a, o, two, nullptr);
    ASSERT_TRUE(m.ok());
    EXPECT_EQ(m->matrix(1).rows(), 3);
  }
}

TYPED_TEST(FailuresTest, SolveOutcomes) {
  using T = TypeParam;
  const index_t n = multigrid_test::Order(1, 15);
  const CsrMatrix<T> a =
      Csr<T>(n, n, multigrid_test::ModelProblem(1, 15, false));
  Result<Multigrid<T>> m = MakeGeometricMultigrid<T>(
      a, MultigridGrid{1, {15, 1, 1}}, Deep(), nullptr);
  ASSERT_TRUE(m.ok());
  const std::vector<double> b = multigrid_test::PseudoRandom(n, 2);
  const std::vector<double> x0 = multigrid_test::PseudoRandom(n, 4);
  // No cycle allowed: kMaxCycles with x unchanged.
  {
    Array<T, 1> bv = HostVector<T>(b);
    Array<T, 1> xv = HostVector<T>(x0);
    MultigridSolveOptions so;
    so.max_cycles = 0;
    MultigridSolveReport r;
    const Status s = SolveMultigrid<T>(*m, bv.view(), xv.view(), so, r);
    EXPECT_EQ(s.code(), ErrorCode::kNumerical);
    EXPECT_EQ(r.outcome, MultigridOutcome::kMaxCycles);
    EXPECT_EQ(r.cycles, 0);
    EXPECT_EQ(r.residual_norms.size(), 1U);
    EXPECT_EQ(Values(xv), Values(HostVector<T>(x0)));
  }
  // A right-hand side with an infinite element: kNotFinite before a cycle.
  {
    std::vector<double> bad = b;
    bad[3] = std::numeric_limits<double>::infinity();
    Array<T, 1> bv = HostVector<T>(bad);
    Array<T, 1> xv = HostVector<T>(x0);
    MultigridSolveReport r;
    const Status s =
        SolveMultigrid<T>(*m, bv.view(), xv.view(), MultigridSolveOptions{}, r);
    EXPECT_EQ(s.code(), ErrorCode::kNumerical);
    EXPECT_EQ(r.outcome, MultigridOutcome::kNotFinite);
    EXPECT_EQ(r.cycles, 0);
    Array<T, 1> fx = HostVector<T>(x0);
    MultigridSolveReport fr;
    const Status fs = SolveFullMultigrid<T>(*m, bv.view(), fx.view(),
                                            FullMultigridOptions{}, fr);
    EXPECT_EQ(fs.code(), ErrorCode::kNumerical);
    EXPECT_EQ(fr.outcome, MultigridOutcome::kNotFinite);
  }
}

}  // namespace
}  // namespace imce
