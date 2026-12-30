// SPDX-License-Identifier: Apache-2.0
// The geometric hierarchy (CTX-K-MULTIGRID): the prolongation of a tensor
// grid, the restriction, the Galerkin coarse matrices, the levels a grid
// gives and the setup report.
//
// Expected values are computed here from the definitions, not by the code
// under test:
// - P: fine point i_k of direction k takes coarse point c with weight 1
//   when i_k = 2c + 1 and 1/2 when |i_k - (2c + 1)| = 1, and the weight of
//   a point is the product over the d directions (entries compared
//   exactly; every stored entry is nonzero);
// - R = 2^-d P^T exactly;
// - a d-linear function sampled at the coarse points is reproduced
//   exactly at every fine point whose interpolating coarse points all
//   exist (h = 1/4, 1/8 or 1/16, so every value is a dyadic rational);
// - A_1 = R A P against the dense product formed here in long double,
//   within 2^-40 (double) or 2^-16 (float) times its largest entry, and
//   exactly for the 1D Laplacian of h = 1/8, whose Galerkin matrix is the
//   Laplacian of H = 1/4, 16 tridiag(-1, 2, -1).
#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "imce/kernels/algebra/multigrid.h"
#include "multigrid_test_support.h"

namespace imce {
namespace {

using multigrid_test::Csr;
using multigrid_test::Dense;
using multigrid_test::Entry;
using multigrid_test::MaxAbs;
using multigrid_test::ModelProblem;
using multigrid_test::Product;

template <class T>
class TransferTest : public ::testing::Test {};
using Scalars = ::testing::Types<float, double>;
TYPED_TEST_SUITE(TransferTest, Scalars);

template <class T>
constexpr long double Tolerance() {
  return sizeof(T) == 8 ? 0x1p-40L : 0x1p-16L;
}

// 2 I of order n: a matrix on any grid, so the hierarchy is the grid's.
template <class T>
CsrMatrix<T> TwiceIdentity(index_t n) {
  std::vector<Entry> e;
  e.reserve(static_cast<std::size_t>(n));
  for (index_t i = 0; i < n; ++i) {
    e.push_back({i, i, 2.0});
  }
  return Csr<T>(n, n, e);
}

MultigridOptions Coarsening(std::int64_t max_levels) {
  MultigridOptions o;
  o.max_coarse_order = 1;
  o.max_levels = max_levels;
  return o;
}

// The weight of fine point i on coarse point c in one direction.
long double Weight1(std::int64_t i, std::int64_t c) {
  const std::int64_t centre = (2 * c) + 1;
  if (i == centre) {
    return 1.0L;
  }
  return std::llabs(i - centre) == 1 ? 0.5L : 0.0L;
}

// The dense P of a grid (rows: fine points, columns: coarse points).
std::vector<long double> ExpectedProlongation(const MultigridGrid& g) {
  std::int64_t f[3] = {1, 1, 1};
  std::int64_t c[3] = {1, 1, 1};
  for (std::int64_t k = 0; k < g.dimension; ++k) {
    f[k] = g.points[static_cast<std::size_t>(k)];
    c[k] = (f[k] - 1) / 2;
  }
  const std::int64_t rows = f[0] * f[1] * f[2];
  const std::int64_t cols = c[0] * c[1] * c[2];
  std::vector<long double> p(static_cast<std::size_t>(rows * cols), 0.0L);
  for (std::int64_t i = 0; i < rows; ++i) {
    const std::int64_t fi[3] = {i % f[0], (i / f[0]) % f[1], i / (f[0] * f[1])};
    for (std::int64_t j = 0; j < cols; ++j) {
      const std::int64_t cj[3] = {j % c[0], (j / c[0]) % c[1],
                                  j / (c[0] * c[1])};
      long double w = 1.0L;
      for (std::int64_t k = 0; k < g.dimension; ++k) {
        w *= Weight1(fi[k], cj[k]);
      }
      p[static_cast<std::size_t>((i * cols) + j)] = w;
    }
  }
  return p;
}

std::vector<MultigridGrid> Grids() {
  return {MultigridGrid{1, {7, 1, 1}}, MultigridGrid{2, {7, 3, 1}},
          MultigridGrid{3, {7, 3, 7}}, MultigridGrid{3, {3, 3, 3}}};
}

TYPED_TEST(TransferTest, ProlongationIsTensorLinearInterpolation) {
  using T = TypeParam;
  for (const MultigridGrid& g : Grids()) {
    const index_t n = g.points[0] * (g.dimension > 1 ? g.points[1] : 1) *
                      (g.dimension > 2 ? g.points[2] : 1);
    const CsrMatrix<T> a = TwiceIdentity<T>(n);
    MultigridReport report;
    Result<Multigrid<T>> m =
        MakeGeometricMultigrid<T>(a, g, Coarsening(2), &report);
    ASSERT_TRUE(m.ok()) << m.status().message();
    ASSERT_EQ(m->levels(), 2);
    const std::vector<long double> expected = ExpectedProlongation(g);
    const CsrMatrix<T>& p = m->prolongation(0);
    ASSERT_EQ(p.rows(), n);
    ASSERT_EQ(p.cols(), m->matrix(1).rows());
    EXPECT_EQ(Dense(p), expected) << "dimension " << g.dimension;
    std::int64_t nonzero = 0;
    for (const long double v : expected) {
      nonzero += v != 0.0L ? 1 : 0;
    }
    EXPECT_EQ(p.entries(), nonzero);
  }
}

TYPED_TEST(TransferTest, RestrictionIsScaledTranspose) {
  using T = TypeParam;
  for (const MultigridGrid& g : Grids()) {
    const index_t n = g.points[0] * (g.dimension > 1 ? g.points[1] : 1) *
                      (g.dimension > 2 ? g.points[2] : 1);
    const CsrMatrix<T> a = TwiceIdentity<T>(n);
    Result<Multigrid<T>> m =
        MakeGeometricMultigrid<T>(a, g, Coarsening(2), nullptr);
    ASSERT_TRUE(m.ok());
    const std::vector<long double> p = Dense(m->prolongation(0));
    const std::vector<long double> r = Dense(m->restriction(0));
    const auto rows = static_cast<std::size_t>(m->prolongation(0).rows());
    const auto cols = static_cast<std::size_t>(m->prolongation(0).cols());
    ASSERT_EQ(m->restriction(0).rows(), static_cast<index_t>(cols));
    ASSERT_EQ(m->restriction(0).cols(), static_cast<index_t>(rows));
    const long double scale = std::ldexp(1.0L, -static_cast<int>(g.dimension));
    for (std::size_t i = 0; i < rows; ++i) {
      for (std::size_t j = 0; j < cols; ++j) {
        EXPECT_EQ(r[(j * rows) + i], scale * p[(i * cols) + j]);
      }
    }
    EXPECT_EQ(m->restriction(0).entries(), m->prolongation(0).entries());
  }
}

TYPED_TEST(TransferTest, ReproducesMultilinearFunctions) {
  using T = TypeParam;
  const std::vector<MultigridGrid> grids = {MultigridGrid{1, {15, 1, 1}},
                                            MultigridGrid{2, {7, 15, 1}},
                                            MultigridGrid{3, {7, 3, 7}}};
  for (const MultigridGrid& g : grids) {
    std::int64_t f[3] = {1, 1, 1};
    for (std::int64_t k = 0; k < g.dimension; ++k) {
      f[k] = g.points[static_cast<std::size_t>(k)];
    }
    const auto position = [&](std::int64_t k, std::int64_t i) {
      return k < g.dimension ? static_cast<long double>(i + 1) /
                                   static_cast<long double>(f[k] + 1)
                             : 0.0L;
    };
    const auto fn = [](long double x, long double y, long double z) {
      return 1.0L + (2.0L * x) + (3.0L * y) + (5.0L * z) + (x * y) +
             (7.0L * y * z) + (11.0L * x * z) + (13.0L * x * y * z);
    };
    const index_t n = f[0] * f[1] * f[2];
    Result<Multigrid<T>> m = MakeGeometricMultigrid<T>(TwiceIdentity<T>(n), g,
                                                       Coarsening(2), nullptr);
    ASSERT_TRUE(m.ok());
    const std::int64_t c[3] = {g.dimension > 0 ? (f[0] - 1) / 2 : 1,
                               g.dimension > 1 ? (f[1] - 1) / 2 : 1,
                               g.dimension > 2 ? (f[2] - 1) / 2 : 1};
    std::vector<long double> coarse(
        static_cast<std::size_t>(c[0] * c[1] * c[2]));
    for (std::size_t j = 0; j < coarse.size(); ++j) {
      const auto s = static_cast<std::int64_t>(j);
      const std::int64_t q[3] = {s % c[0], (s / c[0]) % c[1],
                                 s / (c[0] * c[1])};
      coarse[j] = fn(position(0, (2 * q[0]) + 1), position(1, (2 * q[1]) + 1),
                     position(2, (2 * q[2]) + 1));
    }
    const std::vector<long double> p = Dense(m->prolongation(0));
    std::int64_t checked = 0;
    for (std::int64_t i = 0; i < n; ++i) {
      const std::int64_t fi[3] = {i % f[0], (i / f[0]) % f[1],
                                  i / (f[0] * f[1])};
      bool inside = true;
      for (std::int64_t k = 0; k < g.dimension; ++k) {
        inside = inside && fi[k] >= 1 && fi[k] <= f[k] - 2;
      }
      if (!inside) {
        continue;
      }
      long double value = 0.0L;
      for (std::size_t j = 0; j < coarse.size(); ++j) {
        value += p[(static_cast<std::size_t>(i) * coarse.size()) + j] *
                 static_cast<long double>(static_cast<T>(coarse[j]));
      }
      const long double exact =
          fn(position(0, fi[0]), position(1, fi[1]), position(2, fi[2]));
      // Products of dyadic values: exact in long double; the coarse values
      // are exact in T (at most 12 significant bits here).
      EXPECT_EQ(value, exact) << "point " << i;
      ++checked;
    }
    EXPECT_GT(checked, 0);
  }
}

TYPED_TEST(TransferTest, GalerkinMatchesDenseProduct) {
  using T = TypeParam;
  struct Case {
    int d;
    index_t side;
    bool heterogeneous;
  };
  for (const Case& k :
       {Case{2, 7, false}, Case{3, 7, true}, Case{2, 15, true}}) {
    const index_t n = multigrid_test::Order(k.d, k.side);
    const CsrMatrix<T> a =
        Csr<T>(n, n, ModelProblem(k.d, k.side, k.heterogeneous));
    Result<Multigrid<T>> m = MakeGeometricMultigrid<T>(
        a, MultigridGrid{k.d, {k.side, k.side, k.side}}, Coarsening(2),
        nullptr);
    ASSERT_TRUE(m.ok());
    const auto fine = static_cast<std::size_t>(n);
    const auto coarse = static_cast<std::size_t>(m->matrix(1).rows());
    const std::vector<long double> ap = Product(
        Dense(m->matrix(0)), Dense(m->prolongation(0)), fine, fine, coarse);
    const std::vector<long double> rap =
        Product(Dense(m->restriction(0)), ap, coarse, fine, coarse);
    const std::vector<long double> got = Dense(m->matrix(1));
    const long double bound = Tolerance<T>() * MaxAbs(rap);
    for (std::size_t i = 0; i < rap.size(); ++i) {
      ASSERT_TRUE(std::isfinite(got[i]));
      EXPECT_LE(std::fabs(got[i] - rap[i]), bound) << "entry " << i;
    }
  }
}

TYPED_TEST(TransferTest, GalerkinOfTheLaplacianIsTheCoarseLaplacian) {
  using T = TypeParam;
  const CsrMatrix<T> a = Csr<T>(7, 7, ModelProblem(1, 7, false));
  Result<Multigrid<T>> m = MakeGeometricMultigrid<T>(
      a, MultigridGrid{1, {7, 1, 1}}, Coarsening(2), nullptr);
  ASSERT_TRUE(m.ok());
  std::vector<long double> expected(9, 0.0L);
  for (std::size_t i = 0; i < 3; ++i) {
    expected[(i * 3) + i] = 32.0L;
    if (i + 1 < 3) {
      expected[(i * 3) + i + 1] = -16.0L;
      expected[((i + 1) * 3) + i] = -16.0L;
    }
  }
  EXPECT_EQ(Dense(m->matrix(1)), expected);
  EXPECT_EQ(m->matrix(1).entries(), 7);
}

TYPED_TEST(TransferTest, LevelsFollowTheGrid) {
  using T = TypeParam;
  struct Case {
    MultigridGrid grid;
    std::int64_t max_levels;
    index_t max_coarse;
    std::vector<index_t> orders;
  };
  const std::vector<Case> cases = {
      // 15 x 7 -> 7 x 3 -> 3 x 1, which has a direction below 3.
      {MultigridGrid{2, {15, 7, 1}}, 32, 1, {105, 21, 3}},
      // An even number of points: not coarsened.
      {MultigridGrid{1, {14, 1, 1}}, 32, 1, {14}},
      // Stops at the first order at most max_coarse_order.
      {MultigridGrid{1, {15, 1, 1}}, 32, 7, {15, 7}},
      {MultigridGrid{1, {15, 1, 1}}, 32, 8, {15, 7}},
      {MultigridGrid{1, {15, 1, 1}}, 32, 15, {15}},
      // Stops at max_levels.
      {MultigridGrid{1, {15, 1, 1}}, 2, 1, {15, 7}},
      {MultigridGrid{1, {15, 1, 1}}, 1, 1, {15}},
      {MultigridGrid{1, {15, 1, 1}}, 32, 1, {15, 7, 3, 1}},
      {MultigridGrid{3, {7, 7, 7}}, 32, 1, {343, 27, 1}},
  };
  for (const Case& k : cases) {
    const index_t n = k.orders.front();
    MultigridOptions o;
    o.max_levels = k.max_levels;
    o.max_coarse_order = k.max_coarse;
    Result<Multigrid<T>> m =
        MakeGeometricMultigrid<T>(TwiceIdentity<T>(n), k.grid, o, nullptr);
    ASSERT_TRUE(m.ok()) << m.status().message();
    ASSERT_EQ(m->levels(), static_cast<std::int64_t>(k.orders.size()));
    for (std::size_t l = 0; l < k.orders.size(); ++l) {
      EXPECT_EQ(m->matrix(static_cast<std::int64_t>(l)).rows(), k.orders[l]);
    }
    const std::int64_t last = m->levels() - 1;
    EXPECT_EQ(m->prolongation(last).rows(), 0);
    EXPECT_EQ(m->restriction(last).rows(), 0);
    EXPECT_EQ(m->matrix(m->levels()).rows(), 0);
    EXPECT_EQ(m->matrix(-1).rows(), 0);
  }
}

TYPED_TEST(TransferTest, ReportCountsTheHierarchy) {
  using T = TypeParam;
  const index_t n = multigrid_test::Order(2, 15);
  const CsrMatrix<T> a = Csr<T>(n, n, ModelProblem(2, 15, true));
  MultigridReport report;
  report.failure = MultigridFailure::kSingularCoarse;
  Result<Multigrid<T>> m = MakeGeometricMultigrid<T>(
      a, MultigridGrid{2, {15, 15, 1}}, Coarsening(32), &report);
  ASSERT_TRUE(m.ok());
  index_t unknowns = 0;
  index_t entries = 0;
  index_t transfer = 0;
  for (std::int64_t l = 0; l < m->levels(); ++l) {
    unknowns += m->matrix(l).rows();
    entries += m->matrix(l).entries();
    transfer += m->prolongation(l).entries() + m->restriction(l).entries();
  }
  EXPECT_EQ(m->levels(), 4);  // 225, 49, 9, 1
  EXPECT_EQ(report.failure, MultigridFailure::kNone);
  EXPECT_EQ(report.level, -1);
  EXPECT_EQ(report.row, -1);
  EXPECT_EQ(report.levels, 4);
  EXPECT_EQ(report.unknowns, 225 + 49 + 9 + 1);
  EXPECT_EQ(report.unknowns, unknowns);
  EXPECT_EQ(report.entries, entries);
  EXPECT_EQ(report.transfer_entries, transfer);
  EXPECT_EQ(report.grid_complexity,
            static_cast<double>(unknowns) / static_cast<double>(n));
  EXPECT_EQ(report.operator_complexity,
            static_cast<double>(entries) /
                static_cast<double>(m->matrix(0).entries()));
}

}  // namespace
}  // namespace imce
