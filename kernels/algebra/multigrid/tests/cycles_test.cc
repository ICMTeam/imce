// SPDX-License-Identifier: Apache-2.0
// The cycles of multigrid (CTX-K-MULTIGRID): the visits of each level by
// V, W and F cycles and by full multigrid, a two-level cycle against its
// definition evaluated here, the symmetry and positive definiteness of the
// cycle as a preconditioner, the exact coarsest solve, the report of
// SolveMultigrid() and the accuracy of full multigrid.
//
// Expected values come from the definitions (multigrid.h), evaluated here:
// - visits per cycle on L levels: V one per level; W 2^l on level
//   l <= L - 2 and 2^(L-2) on the coarsest; F l + 1 on level l <= L - 2 and
//   L - 1 on the coarsest; full multigrid with c cycles per level
//   c (k + 1) on level k <= L - 2 and 1 + c (L - 1) on the coarsest;
// - the cycle matrix (its columns through Apply()) symmetric within 2^-40
//   (double) or 2^-12 (float) times its largest magnitude;
// - a two-level cycle (pre-smoothing, residual, restriction, coarse solve,
//   interpolation, post-smoothing), formed in long double from the
//   hierarchy's matrices, within 2^-40 (double) or 2^-16 (float) times
//   its largest magnitude;
// - full multigrid on -Laplace u = d pi^2 u, u = prod sin(pi x_k): the
//   grid function of u is an eigenvector of the discrete Laplacian with
//   eigenvalue lambda = sum_k (4 / h^2) sin^2(pi h / 2), so the exact
//   discrete solution is x_h = (d pi^2 / lambda) u (closed form).
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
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

using multigrid_test::AllFinite;
using multigrid_test::Csr;
using multigrid_test::Dense;
using multigrid_test::DenseOf;
using multigrid_test::HostVector;
using multigrid_test::MaxAbs;
using multigrid_test::ModelProblem;
using multigrid_test::Order;
using multigrid_test::Values;

template <class T>
class CyclesTest : public ::testing::Test {};
using Scalars = ::testing::Types<float, double>;
TYPED_TEST_SUITE(CyclesTest, Scalars);

template <class T>
constexpr long double Tolerance() {
  return sizeof(T) == 8 ? 0x1p-40L : 0x1p-16L;
}

// The symmetry of a cycle matrix, and multilevel cycles against the
// reference: every entry of a float cycle passes through some hundred
// rounded operations.
template <class T>
constexpr long double SymmetryTolerance() {
  return sizeof(T) == 8 ? 0x1p-40L : 0x1p-12L;
}

template <class T>
Multigrid<T> Geometric(const CsrMatrix<T>& a, int d, index_t side,
                       const MultigridOptions& o) {
  Result<Multigrid<T>> m = MakeGeometricMultigrid<T>(
      a, MultigridGrid{d, {side, side, side}}, o, nullptr);
  EXPECT_TRUE(m.ok()) << m.status().message();
  return std::move(m).value();
}

std::vector<std::int64_t> ExpectedVisits(MultigridCycle c, std::int64_t l) {
  std::vector<std::int64_t> v(static_cast<std::size_t>(l), 0);
  for (std::int64_t k = 0; k < l; ++k) {
    const std::int64_t level = std::min(k, l - 2);
    if (c == MultigridCycle::kV) {
      v[static_cast<std::size_t>(k)] = 1;
    } else if (c == MultigridCycle::kW) {
      v[static_cast<std::size_t>(k)] = std::int64_t{1} << level;
    } else {
      v[static_cast<std::size_t>(k)] = level + 1;
    }
  }
  return v;
}

TYPED_TEST(CyclesTest, VisitsOfEachCycle) {
  using T = TypeParam;
  MultigridOptions o;
  o.max_coarse_order = 1;
  for (const index_t side : {7, 15, 31}) {  // 3, 4 and 5 levels
    const CsrMatrix<T> a = Csr<T>(side, side, ModelProblem(1, side, false));
    const Multigrid<T> m = Geometric(a, 1, side, o);
    ASSERT_EQ(m.levels(), side == 7 ? 3 : side == 15 ? 4 : 5);
    for (const MultigridCycle c :
         {MultigridCycle::kV, MultigridCycle::kW, MultigridCycle::kF}) {
      Array<T, 1> b = HostVector<T>(std::vector<double>(side, 1.0));
      Array<T, 1> x = HostVector<T>(std::vector<double>(side, 0.0));
      MultigridSolveOptions so;
      so.cycle = c;
      so.relative_tolerance = 0.0;
      so.max_cycles = 2;
      MultigridSolveReport r;
      const Status s = SolveMultigrid<T>(m, b.view(), x.view(), so, r);
      ASSERT_EQ(s.code(), ErrorCode::kNumerical);
      ASSERT_EQ(r.outcome, MultigridOutcome::kMaxCycles);
      ASSERT_EQ(r.cycles, 2);
      const std::vector<std::int64_t> expected = ExpectedVisits(c, m.levels());
      for (std::int64_t k = 0; k < kMaxMultigridLevels; ++k) {
        const std::int64_t want =
            k < m.levels() ? 2 * expected[static_cast<std::size_t>(k)] : 0;
        EXPECT_EQ(r.visits[static_cast<std::size_t>(k)], want)
            << "levels " << m.levels() << " level " << k;
      }
    }
  }
}

TYPED_TEST(CyclesTest, VisitsOfFullMultigrid) {
  using T = TypeParam;
  MultigridOptions o;
  o.max_coarse_order = 1;
  const index_t side = 15;  // 4 levels
  const CsrMatrix<T> a = Csr<T>(side, side, ModelProblem(1, side, false));
  const Multigrid<T> m = Geometric(a, 1, side, o);
  ASSERT_EQ(m.levels(), 4);
  for (const std::int64_t c : {1, 2, 3}) {
    Array<T, 1> b = HostVector<T>(std::vector<double>(side, 1.0));
    Array<T, 1> x = HostVector<T>(std::vector<double>(side, 0.0));
    FullMultigridOptions fo;
    fo.cycles_per_level = c;
    MultigridSolveReport r;
    ASSERT_TRUE(SolveFullMultigrid<T>(m, b.view(), x.view(), fo, r).ok());
    EXPECT_EQ(r.outcome, MultigridOutcome::kCompleted);
    EXPECT_EQ(r.cycles, c);
    EXPECT_TRUE(std::isnan(r.threshold));
    ASSERT_EQ(r.residual_norms.size(), 1U);
    for (std::int64_t k = 0; k < 3; ++k) {
      EXPECT_EQ(r.visits[static_cast<std::size_t>(k)], c * (k + 1));
    }
    EXPECT_EQ(r.visits[3], 1 + (c * 3));
  }
  // W- and F-cycles: a cycle started on level k of L levels visits level
  // j as a cycle of its kind on L - k levels visits level j - k; level k
  // runs c of them; the first coarsest solve adds 1.
  for (const MultigridCycle kind : {MultigridCycle::kW, MultigridCycle::kF}) {
    const std::int64_t c = 2;
    Array<T, 1> b = HostVector<T>(std::vector<double>(side, 1.0));
    Array<T, 1> x = HostVector<T>(std::vector<double>(side, 0.0));
    FullMultigridOptions fo;
    fo.cycle = kind;
    fo.cycles_per_level = c;
    MultigridSolveReport r;
    ASSERT_TRUE(SolveFullMultigrid<T>(m, b.view(), x.view(), fo, r).ok());
    const std::int64_t levels = m.levels();
    std::vector<std::int64_t> want(static_cast<std::size_t>(levels), 0);
    want.back() = 1;
    for (std::int64_t k = 0; k + 1 < levels; ++k) {
      const std::vector<std::int64_t> one = ExpectedVisits(kind, levels - k);
      for (std::int64_t j = k; j < levels; ++j) {
        want[static_cast<std::size_t>(j)] +=
            c * one[static_cast<std::size_t>(j - k)];
      }
    }
    for (std::int64_t j = 0; j < levels; ++j) {
      EXPECT_EQ(r.visits[static_cast<std::size_t>(j)],
                want[static_cast<std::size_t>(j)])
          << "cycle " << static_cast<int>(kind) << " level " << j;
    }
  }
}

// The cycles of the definition (multigrid.h), formed here in long double
// from the hierarchy's matrices and the requested options: on the coarsest
// level an exact solve (Gaussian elimination); otherwise pre-smoothing,
// the residual, b_{l+1} = R_l r_l, x_{l+1} = 0, the coarse correction (one
// exact solve when level l + 1 is the coarsest; else one V-cycle, two
// W-cycles the second continuing from the first, or an F-cycle and then a
// V-cycle), x_l += P_l x_{l+1}, post-smoothing.
class Reference {
 public:
  template <class T>
  Reference(const Multigrid<T>& m, const MultigridOptions& o) : o_(o) {
    for (std::int64_t l = 0; l < m.levels(); ++l) {
      a_.push_back(Dense(m.matrix(l)));
      p_.push_back(Dense(m.prolongation(l)));
      r_.push_back(Dense(m.restriction(l)));
      n_.push_back(static_cast<std::size_t>(m.matrix(l).rows()));
    }
  }

  // One cycle of `kind` on level l from x with right-hand side b.
  void Cycle(std::size_t l, MultigridCycle kind,
             const std::vector<long double>& b,
             std::vector<long double>& x) const {
    if (l + 1 == n_.size()) {
      x = Solve(l, b);
      return;
    }
    Smooth(l, o_.pre_smoothing, true, b, x);
    const std::vector<long double> res = Residual(l, b, x);
    const std::size_t n = n_[l];
    const std::size_t nc = n_[l + 1];
    std::vector<long double> bc(nc, 0.0L);
    for (std::size_t i = 0; i < nc; ++i) {
      for (std::size_t j = 0; j < n; ++j) {
        bc[i] += r_[l][(i * n) + j] * res[j];
      }
    }
    std::vector<long double> xc(nc, 0.0L);
    if (l + 2 == n_.size() || kind == MultigridCycle::kV) {
      Cycle(l + 1, MultigridCycle::kV, bc, xc);
    } else if (kind == MultigridCycle::kW) {
      Cycle(l + 1, MultigridCycle::kW, bc, xc);
      Cycle(l + 1, MultigridCycle::kW, bc, xc);
    } else {
      Cycle(l + 1, MultigridCycle::kF, bc, xc);
      Cycle(l + 1, MultigridCycle::kV, bc, xc);
    }
    for (std::size_t i = 0; i < n; ++i) {
      for (std::size_t j = 0; j < nc; ++j) {
        x[i] += p_[l][(i * nc) + j] * xc[j];
      }
    }
    Smooth(l, o_.post_smoothing, false, b, x);
  }

 private:
  [[nodiscard]] std::vector<long double> Residual(
      std::size_t l, const std::vector<long double>& b,
      const std::vector<long double>& x) const {
    const std::size_t n = n_[l];
    std::vector<long double> res(n);
    for (std::size_t i = 0; i < n; ++i) {
      long double s = b[i];
      for (std::size_t j = 0; j < n; ++j) {
        s -= a_[l][(i * n) + j] * x[j];
      }
      res[i] = s;
    }
    return res;
  }

  void Smooth(std::size_t l, std::int64_t steps, bool forward,
              const std::vector<long double>& b,
              std::vector<long double>& x) const {
    const std::size_t n = n_[l];
    const std::vector<long double>& a = a_[l];
    for (std::int64_t s = 0; s < steps; ++s) {
      if (o_.smoother == MultigridSmoother::kJacobi) {
        const std::vector<long double> res = Residual(l, b, x);
        for (std::size_t i = 0; i < n; ++i) {
          x[i] += static_cast<long double>(o_.jacobi_weight) * res[i] /
                  a[(i * n) + i];
        }
        continue;
      }
      for (std::size_t step = 0; step < n; ++step) {
        const std::size_t i = forward ? step : n - 1 - step;
        long double v = b[i];
        for (std::size_t j = 0; j < n; ++j) {
          v -= j == i ? 0.0L : a[(i * n) + j] * x[j];
        }
        x[i] = v / a[(i * n) + i];
      }
    }
  }

  [[nodiscard]] std::vector<long double> Solve(
      std::size_t l, std::vector<long double> b) const {
    const std::size_t n = n_[l];
    std::vector<long double> g = a_[l];
    for (std::size_t k = 0; k < n; ++k) {
      for (std::size_t i = k + 1; i < n; ++i) {
        const long double f = g[(i * n) + k] / g[(k * n) + k];
        for (std::size_t j = k; j < n; ++j) {
          g[(i * n) + j] -= f * g[(k * n) + j];
        }
        b[i] -= f * b[k];
      }
    }
    std::vector<long double> x(n, 0.0L);
    for (std::size_t step = 0; step < n; ++step) {
      const std::size_t i = n - 1 - step;
      long double v = b[i];
      for (std::size_t j = i + 1; j < n; ++j) {
        v -= g[(i * n) + j] * x[j];
      }
      x[i] = v / g[(i * n) + i];
    }
    return x;
  }

  MultigridOptions o_;
  std::vector<std::vector<long double>> a_;
  std::vector<std::vector<long double>> p_;
  std::vector<std::vector<long double>> r_;
  std::vector<std::size_t> n_;
};

// The vector `got` within `tolerance` times the largest magnitude of
// `expected`, every entry finite.
void ExpectClose(const std::vector<double>& got,
                 const std::vector<long double>& expected,
                 long double tolerance) {
  ASSERT_EQ(got.size(), expected.size());
  ASSERT_TRUE(AllFinite(expected));
  const long double bound = tolerance * MaxAbs(expected);
  for (std::size_t i = 0; i < got.size(); ++i) {
    ASSERT_TRUE(std::isfinite(got[i]));
    EXPECT_LE(std::fabs(static_cast<long double>(got[i]) - expected[i]), bound)
        << "point " << i;
  }
}

// b as stored in T, in long double.
template <class T>
std::vector<long double> Stored(const std::vector<double>& b) {
  std::vector<long double> out(b.size());
  for (std::size_t i = 0; i < b.size(); ++i) {
    out[i] = static_cast<long double>(static_cast<T>(b[i]));
  }
  return out;
}

TYPED_TEST(CyclesTest, TwoLevelCycleFollowsItsDefinition) {
  using T = TypeParam;
  const index_t n = Order(2, 7);
  const CsrMatrix<T> a = Csr<T>(n, n, ModelProblem(2, 7, true));
  const std::vector<double> b = multigrid_test::PseudoRandom(n, 7);
  const std::vector<double> x0 = multigrid_test::PseudoRandom(n, 11);
  struct Case {
    MultigridSmoother smoother;
    double weight;
    std::int64_t pre;
    std::int64_t post;
  };
  for (const Case& k : {Case{MultigridSmoother::kGaussSeidel, 0.5, 1, 1},
                        Case{MultigridSmoother::kGaussSeidel, 0.5, 2, 0},
                        Case{MultigridSmoother::kGaussSeidel, 0.5, 0, 3},
                        Case{MultigridSmoother::kJacobi, 0.5, 2, 1},
                        Case{MultigridSmoother::kJacobi, 0.8, 1, 2}}) {
    MultigridOptions o;
    o.smoother = k.smoother;
    o.jacobi_weight = k.weight;
    o.pre_smoothing = k.pre;
    o.post_smoothing = k.post;
    o.max_levels = 2;
    o.max_coarse_order = 1;
    const Multigrid<T> m = Geometric(a, 2, 7, o);
    ASSERT_EQ(m.levels(), 2);
    Array<T, 1> bv = HostVector<T>(b);
    Array<T, 1> xv = HostVector<T>(x0);
    MultigridSolveOptions so;
    so.relative_tolerance = 0.0;
    so.max_cycles = 1;
    MultigridSolveReport r;
    ASSERT_EQ(SolveMultigrid<T>(m, bv.view(), xv.view(), so, r).code(),
              ErrorCode::kNumerical);
    // The reference starts from x0 and b as stored in T, with the options
    // requested here.
    std::vector<long double> expected = Stored<T>(x0);
    Reference(m, o).Cycle(0, MultigridCycle::kV, Stored<T>(b), expected);
    ExpectClose(Values(xv), expected, Tolerance<T>());
  }
}

// V-, W- and F-cycles on four levels (2D, 15 x 15, heterogeneous) and five
// levels (1D, N = 31) against the reference, within 2^-40 (double) or
// 2^-12 (float) times its largest magnitude: one cycle of SolveMultigrid()
// from x0, and the preconditioner's Apply() (one cycle from zero).
TYPED_TEST(CyclesTest, MultilevelCyclesFollowTheirDefinition) {
  using T = TypeParam;
  struct Grid {
    int d;
    index_t side;
    std::int64_t levels;
  };
  struct Smoothing {
    MultigridSmoother smoother;
    double weight;
    std::int64_t pre;
    std::int64_t post;
  };
  for (const Grid& g : {Grid{2, 15, 4}, Grid{1, 31, 5}}) {
    const index_t n = Order(g.d, g.side);
    const CsrMatrix<T> a = Csr<T>(n, n, ModelProblem(g.d, g.side, true));
    const std::vector<double> b = multigrid_test::PseudoRandom(n, 13);
    const std::vector<double> x0 = multigrid_test::PseudoRandom(n, 17);
    for (const Smoothing& k :
         {Smoothing{MultigridSmoother::kGaussSeidel, 0.5, 1, 1},
          Smoothing{MultigridSmoother::kGaussSeidel, 0.5, 2, 1},
          Smoothing{MultigridSmoother::kJacobi, 0.6, 1, 2}}) {
      MultigridOptions o;
      o.smoother = k.smoother;
      o.jacobi_weight = k.weight;
      o.pre_smoothing = k.pre;
      o.post_smoothing = k.post;
      o.max_coarse_order = 1;
      const Multigrid<T> m = Geometric(a, g.d, g.side, o);
      ASSERT_EQ(m.levels(), g.levels);
      const Reference reference(m, o);
      for (const MultigridCycle c :
           {MultigridCycle::kV, MultigridCycle::kW, MultigridCycle::kF}) {
        Array<T, 1> bv = HostVector<T>(b);
        Array<T, 1> xv = HostVector<T>(x0);
        MultigridSolveOptions so;
        so.cycle = c;
        so.relative_tolerance = 0.0;
        so.max_cycles = 1;
        MultigridSolveReport r;
        ASSERT_EQ(SolveMultigrid<T>(m, bv.view(), xv.view(), so, r).code(),
                  ErrorCode::kNumerical);
        std::vector<long double> expected = Stored<T>(x0);
        reference.Cycle(0, c, Stored<T>(b), expected);
        ExpectClose(Values(xv), expected, SymmetryTolerance<T>());
        Result<MultigridPreconditioner<T>> pc =
            MakeMultigridPreconditioner<T>(m, c);
        ASSERT_TRUE(pc.ok());
        Array<T, 1> z = HostVector<T>(std::vector<double>(b.size(), 0.0));
        ASSERT_TRUE(
            pc->Apply(Transpose::kNo, T{1}, bv.view(), T{0}, z.view()).ok());
        std::vector<long double> from_zero(b.size(), 0.0L);
        reference.Cycle(0, c, Stored<T>(b), from_zero);
        ExpectClose(Values(z), from_zero, SymmetryTolerance<T>());
      }
    }
  }
}

// The V- and W-cycle matrices of every setup with equal pre- and
// post-smoothing are symmetric and positive definite.
TYPED_TEST(CyclesTest, PreconditionerIsSymmetricPositiveDefinite) {
  using T = TypeParam;
  const index_t n = Order(2, 15);
  const CsrMatrix<T> a = Csr<T>(n, n, ModelProblem(2, 15, true));
  struct Case {
    MultigridSmoother smoother;
    std::int64_t steps;
  };
  for (const Case& k : {Case{MultigridSmoother::kGaussSeidel, 1},
                        Case{MultigridSmoother::kGaussSeidel, 2},
                        Case{MultigridSmoother::kJacobi, 1}}) {
    MultigridOptions o;
    o.smoother = k.smoother;
    o.pre_smoothing = k.steps;
    o.post_smoothing = k.steps;
    o.max_coarse_order = 1;
    std::vector<Multigrid<T>> hierarchies;
    hierarchies.push_back(Geometric(a, 2, 15, o));
    for (const AlgebraicCoarsening c :
         {AlgebraicCoarsening::kSmoothedAggregation,
          AlgebraicCoarsening::kClassical}) {
      AlgebraicMultigridOptions ao;
      ao.coarsening = c;
      Result<Multigrid<T>> m = MakeAlgebraicMultigrid<T>(a, ao, o, nullptr);
      ASSERT_TRUE(m.ok()) << m.status().message();
      hierarchies.push_back(std::move(m).value());
    }
    for (const Multigrid<T>& m : hierarchies) {
      ASSERT_GE(m.levels(), 4);
      for (const MultigridCycle c : {MultigridCycle::kV, MultigridCycle::kW}) {
        Result<MultigridPreconditioner<T>> pc =
            MakeMultigridPreconditioner<T>(m, c);
        ASSERT_TRUE(pc.ok());
        const std::vector<long double> d = DenseOf<T>(*pc);
        ASSERT_TRUE(AllFinite(d));
        const auto size = static_cast<std::size_t>(n);
        const long double bound = SymmetryTolerance<T>() * MaxAbs(d);
        for (std::size_t i = 0; i < size; ++i) {
          for (std::size_t j = 0; j < i; ++j) {
            EXPECT_LE(std::fabs(d[(i * size) + j] - d[(j * size) + i]), bound)
                << "cycle " << static_cast<int>(c) << " smoother "
                << static_cast<int>(k.smoother) << " steps " << k.steps;
          }
        }
        // Cholesky of the symmetric part: every pivot positive.
        std::vector<long double> s(size * size);
        for (std::size_t i = 0; i < size; ++i) {
          for (std::size_t j = 0; j < size; ++j) {
            s[(i * size) + j] = (d[(i * size) + j] + d[(j * size) + i]) / 2;
          }
        }
        for (std::size_t q = 0; q < size; ++q) {
          long double pivot = s[(q * size) + q];
          for (std::size_t j = 0; j < q; ++j) {
            pivot -= s[(q * size) + j] * s[(q * size) + j];
          }
          ASSERT_GT(pivot, 0.0L) << "pivot " << q;
          s[(q * size) + q] = std::sqrt(pivot);
          for (std::size_t i = q + 1; i < size; ++i) {
            long double v = s[(i * size) + q];
            for (std::size_t j = 0; j < q; ++j) {
              v -= s[(i * size) + j] * s[(q * size) + j];
            }
            s[(i * size) + q] = v / s[(q * size) + q];
          }
        }
      }
    }
  }
}

// The largest asymmetry |M_ij - M_ji| of a cycle matrix, relative to its
// largest magnitude.
template <class T>
long double Asymmetry(const Multigrid<T>& m, MultigridCycle c) {
  Result<MultigridPreconditioner<T>> pc = MakeMultigridPreconditioner<T>(m, c);
  EXPECT_TRUE(pc.ok());
  const std::vector<long double> d = DenseOf<T>(*pc);
  const auto size = static_cast<std::size_t>(m.matrix(0).rows());
  long double largest = 0.0L;
  for (std::size_t i = 0; i < size; ++i) {
    for (std::size_t j = 0; j < i; ++j) {
      largest =
          std::max(largest, std::fabs(d[(i * size) + j] - d[(j * size) + i]));
    }
  }
  return largest / MaxAbs(d);
}

// Unequal Gauss-Seidel smoothing gives a cycle matrix that is not
// symmetric (the directions of the sweeps matter), and so does the
// F-cycle on four or more levels (on level 0 an F-cycle and then a V-cycle
// on level 1, two different symmetric iterations; with fewer levels both
// are the same).
TYPED_TEST(CyclesTest, UnequalSmoothingAndTheFCycleAreNotSymmetric) {
  using T = TypeParam;
  const index_t n = Order(2, 15);
  const CsrMatrix<T> a = Csr<T>(n, n, ModelProblem(2, 15, false));
  MultigridOptions o;
  o.pre_smoothing = 1;
  o.post_smoothing = 0;
  o.max_coarse_order = 1;
  EXPECT_GT(Asymmetry(Geometric(a, 2, 15, o), MultigridCycle::kV), 1e-3L);
  o.post_smoothing = 1;
  const Multigrid<T> m = Geometric(a, 2, 15, o);
  ASSERT_EQ(m.levels(), 4);
  // About 2e-4 here: shown in double, where it exceeds the rounding by far.
  if constexpr (sizeof(T) == 8) {
    EXPECT_GT(Asymmetry(m, MultigridCycle::kF), 1e-6L);
  }
}

// One level: the cycle is the coarsest solve. With b = A x*, x* of small
// integers, one cycle gives x* within 2^-40 (double) or 2^-16 (float) of
// max |x*|, and SolveMultigrid stops after it.
TYPED_TEST(CyclesTest, CoarsestSolveIsExact) {
  using T = TypeParam;
  const index_t n = Order(2, 7);
  const CsrMatrix<T> a = Csr<T>(n, n, ModelProblem(2, 7, false));
  MultigridOptions o;
  o.max_coarse_order = 64;
  const Multigrid<T> m = Geometric(a, 2, 7, o);
  ASSERT_EQ(m.levels(), 1);
  std::vector<double> xs(static_cast<std::size_t>(n));
  for (std::size_t i = 0; i < xs.size(); ++i) {
    xs[i] = 1.0 + static_cast<double>(i % 3);
  }
  const std::vector<long double> ad = Dense(a);
  std::vector<double> b(xs.size(), 0.0);
  for (std::size_t i = 0; i < xs.size(); ++i) {
    long double s = 0.0L;
    for (std::size_t j = 0; j < xs.size(); ++j) {
      s += ad[(i * xs.size()) + j] * xs[j];
    }
    b[i] = static_cast<double>(s);  // integers times 64: exact
  }
  Array<T, 1> bv = HostVector<T>(b);
  Array<T, 1> xv = HostVector<T>(std::vector<double>(xs.size(), 0.0));
  MultigridSolveOptions so;
  so.relative_tolerance = 1e-5;
  MultigridSolveReport r;
  ASSERT_TRUE(SolveMultigrid<T>(m, bv.view(), xv.view(), so, r).ok());
  EXPECT_EQ(r.cycles, 1);
  EXPECT_EQ(r.visits[0], 1);
  const std::vector<double> x = Values(xv);
  for (std::size_t i = 0; i < x.size(); ++i) {
    EXPECT_LE(std::fabs(x[i] - xs[i]),
              3.0 * static_cast<double>(Tolerance<T>()));
  }
}

TYPED_TEST(CyclesTest, SolveReportsTrueResiduals) {
  using T = TypeParam;
  const index_t n = Order(2, 15);
  const CsrMatrix<T> a = Csr<T>(n, n, ModelProblem(2, 15, true));
  const Multigrid<T> m = Geometric(a, 2, 15, MultigridOptions{});
  const std::vector<double> b = multigrid_test::PseudoRandom(n, 3);
  const std::vector<double> x0 = multigrid_test::PseudoRandom(n, 5);
  Array<T, 1> bv = HostVector<T>(b);
  Array<T, 1> xv = HostVector<T>(x0);
  MultigridSolveOptions so;
  so.relative_tolerance = sizeof(T) == 8 ? 1e-6 : 1e-3;
  so.absolute_tolerance = 1e-3;
  MultigridSolveReport r;
  ASSERT_TRUE(SolveMultigrid<T>(m, bv.view(), xv.view(), so, r).ok());
  ASSERT_EQ(r.outcome, MultigridOutcome::kConverged);
  const std::vector<long double> ad = Dense(a);
  const auto norm = [&](const std::vector<double>& x) {
    long double sum = 0.0L;
    for (std::size_t i = 0; i < b.size(); ++i) {
      long double s = static_cast<long double>(static_cast<T>(b[i]));
      for (std::size_t j = 0; j < b.size(); ++j) {
        s -= ad[(i * b.size()) + j] * x[j];
      }
      sum += s * s;
    }
    return std::sqrt(sum);
  };
  // ||b||_2 as the threshold states it: squares summed in order in double.
  double bnorm = 0.0;
  for (const double v : b) {
    const auto bt = static_cast<double>(static_cast<T>(v));
    bnorm += bt * bt;
  }
  bnorm = std::sqrt(bnorm);
  std::vector<double> x0t(x0.size());
  for (std::size_t i = 0; i < x0.size(); ++i) {
    x0t[i] = static_cast<double>(static_cast<T>(x0[i]));
  }
  const long double r0 = norm(x0t);
  const long double rk = norm(Values(xv));
  EXPECT_EQ(r.threshold,
            std::max(so.absolute_tolerance, so.relative_tolerance * bnorm));
  ASSERT_EQ(r.residual_norms.size(), static_cast<std::size_t>(r.cycles) + 1);
  EXPECT_LE(std::fabs(r.residual_norms.front() - r0), 1e-12L * r0);
  EXPECT_LE(std::fabs(r.residual_norms.back() - rk), 1e-12L * r0);
  EXPECT_LE(r.residual_norms.back(), r.threshold);
  for (std::size_t k = 0; k + 1 < r.residual_norms.size(); ++k) {
    EXPECT_GT(r.residual_norms[k], r.threshold);
  }
  // Every entry: the iterate x_k again, by a solve from x0 stopped after k
  // cycles (tolerance 0). Its history is the first k + 1 entries, bit for
  // bit, and its last entry is the true residual of x_k recomputed here in
  // long double, within the rounding of its evaluation in double: (q + 2)
  // 2^-53 || |b| + |A| |x_k| ||_2 + n 2^-52 r_k, q = 5 the most entries of
  // a row.
  const std::size_t size = b.size();
  for (std::int64_t k = 0; k <= r.cycles; ++k) {
    Array<T, 1> xk = HostVector<T>(x0);
    MultigridSolveOptions sk = so;
    sk.relative_tolerance = 0.0;
    sk.absolute_tolerance = 0.0;
    sk.max_cycles = k;
    MultigridSolveReport rk_report;
    ASSERT_EQ(SolveMultigrid<T>(m, bv.view(), xk.view(), sk, rk_report).code(),
              ErrorCode::kNumerical);
    ASSERT_EQ(rk_report.residual_norms.size(), static_cast<std::size_t>(k) + 1);
    for (std::size_t q = 0; q <= static_cast<std::size_t>(k); ++q) {
      EXPECT_EQ(multigrid_test::BitsOf(rk_report.residual_norms[q]),
                multigrid_test::BitsOf(r.residual_norms[q]));
    }
    const std::vector<double> xs = Values(xk);
    const long double truth = norm(xs);
    long double scale = 0.0L;
    for (std::size_t i = 0; i < size; ++i) {
      long double s = std::fabs(static_cast<long double>(static_cast<T>(b[i])));
      for (std::size_t j = 0; j < size; ++j) {
        s += std::fabs(ad[(i * size) + j] * xs[j]);
      }
      scale += s * s;
    }
    const long double bound =
        (7.0L * 0x1p-53L * std::sqrt(scale)) +
        (static_cast<long double>(size) * 0x1p-52L * truth);
    EXPECT_LE(std::fabs(r.residual_norms[static_cast<std::size_t>(k)] - truth),
              bound)
        << "cycle " << k;
    if (k == r.cycles) {
      EXPECT_EQ(multigrid_test::BitsOf(xk), multigrid_test::BitsOf(xv));
    }
  }
  // Started at the result, it stops before any cycle.
  MultigridSolveReport again;
  ASSERT_TRUE(SolveMultigrid<T>(m, bv.view(), xv.view(), so, again).ok());
  EXPECT_EQ(again.cycles, 0);
  EXPECT_EQ(again.visits[0], 0);
  EXPECT_EQ(again.outcome, MultigridOutcome::kConverged);
}

// Full multigrid with two V(1,1)-cycles per level reaches an algebraic
// error ||x - x_h||_inf of at most 1/4 of the discretisation error
// ||u - x_h||_inf on three grids in each dimension (double).
TEST(FullMultigridTest, AlgebraicErrorBelowDiscretisationError) {
  struct Case {
    int d;
    index_t side;
  };
  for (const Case& k :
       {Case{1, 127}, Case{1, 511}, Case{1, 2047}, Case{2, 31}, Case{2, 63},
        Case{2, 127}, Case{3, 7}, Case{3, 15}, Case{3, 31}}) {
    const index_t n = Order(k.d, k.side);
    const CsrMatrix<double> a =
        Csr<double>(n, n, ModelProblem(k.d, k.side, false));
    const Multigrid<double> m = Geometric(a, k.d, k.side, MultigridOptions{});
    const long double h = 1.0L / static_cast<long double>(k.side + 1);
    const long double pi = std::numbers::pi_v<long double>;
    const long double lambda =
        k.d * 4.0L / (h * h) * std::sin(pi * h / 2) * std::sin(pi * h / 2);
    std::vector<long double> u(static_cast<std::size_t>(n));
    std::vector<double> b(u.size());
    for (index_t i = 0; i < n; ++i) {
      index_t rest = i;
      long double v = 1.0L;
      for (int q = 0; q < k.d; ++q) {
        v *= std::sin(pi * static_cast<long double>((rest % k.side) + 1) * h);
        rest /= k.side;
      }
      u[static_cast<std::size_t>(i)] = v;
      b[static_cast<std::size_t>(i)] = static_cast<double>(k.d * pi * pi * v);
    }
    Array<double, 1> bv = HostVector<double>(b);
    Array<double, 1> xv = HostVector<double>(std::vector<double>(u.size(), 0));
    FullMultigridOptions fo;
    fo.cycles_per_level = 2;
    MultigridSolveReport r;
    ASSERT_TRUE(
        SolveFullMultigrid<double>(m, bv.view(), xv.view(), fo, r).ok());
    long double discretisation = 0.0L;
    long double algebraic = 0.0L;
    const std::vector<double> x = Values(xv);
    for (std::size_t i = 0; i < u.size(); ++i) {
      // x_h from the stored right-hand side b_i = d pi^2 u_i (rounded).
      const long double xh = static_cast<long double>(b[i]) / lambda;
      ASSERT_TRUE(std::isfinite(x[i])) << "point " << i;
      discretisation = std::max(discretisation, std::fabs(u[i] - xh));
      algebraic =
          std::max(algebraic, std::fabs(static_cast<long double>(x[i]) - xh));
    }
    EXPECT_LE(algebraic, 0.25L * discretisation)
        << "d " << k.d << " N " << k.side;
    EXPECT_GT(m.levels(), 1);
  }
}

}  // namespace
}  // namespace imce
