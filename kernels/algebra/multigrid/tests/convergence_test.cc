// SPDX-License-Identifier: Apache-2.0
// Mesh-independent convergence of multigrid (CTX-K-MULTIGRID) on the model
// problems of multigrid_test_support.h: Poisson and the heterogeneous
// diffusion with a coefficient jump of 100, in 1D (N = 127, 511, 2047),
// 2D (N = 31, 63, 127) and 3D (N = 7, 15, 31), in double.
//
// For each problem and grid, from x = 0 with the pseudo-random b of
// PseudoRandom(n, 1):
// - SolveMultigrid() to tau_r = 1e-6 converges, and its average
//   contraction factor (r_k / r_0)^(1/k) is at most the bound of its
//   hierarchy and cycle (kFactors), the same bound on every grid;
// - PCG (SolveKrylov) with one cycle as left preconditioner converges to
//   tau_r = 1e-6 within the iteration bound of kIterations on every grid;
// - the setup report's grid complexity, operator complexity and stored
//   entries per entry of A_0 ((entries + transfer_entries) / nnz(A_0)) are
//   at most the bounds of kComplexity.
// The threshold tau_r ||b||_2 stays at least 100 times the attainable
// residual u || |A| |x| + |b| ||_2 (u = 2^-53) at the result, which the
// test checks, so no solve ends at its rounding floor.
// The bounds are set above the factors, counts and complexities this test
// measured when it was written (it prints them); they are a recorded
// measurement, not an independent reference. Mesh independence is what is
// shown: one bound holds on three grids of each dimension.
#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <vector>

#include "imce/foundation/array/array.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "imce/kernels/algebra/algebraic_multigrid.h"
#include "imce/kernels/algebra/krylov.h"
#include "imce/kernels/algebra/matrix_operators.h"
#include "imce/kernels/algebra/multigrid.h"
#include "multigrid_test_support.h"

namespace imce {
namespace {

using multigrid_test::AverageFactor;
using multigrid_test::Csr;
using multigrid_test::HostVector;
using multigrid_test::ModelProblem;
using multigrid_test::Order;
using multigrid_test::Values;

enum class Setup : std::uint8_t {
  kGeometric,
  kGeometricJacobi,
  kClassical,
  kAggregation,
};

const char* Name(Setup s) {
  switch (s) {
    case Setup::kGeometric:
      return "geometric";
    case Setup::kGeometricJacobi:
      return "geometric-jacobi";
    case Setup::kClassical:
      return "classical";
    case Setup::kAggregation:
      return "aggregation";
  }
  return "?";
}

// One stand-alone solve: hierarchy, cycle and its factor bound for
// Poisson and for the heterogeneous problem.
struct FactorCase {
  Setup setup;
  MultigridCycle cycle;
  double poisson;
  double heterogeneous;
};

constexpr FactorCase kFactors[] = {
    {Setup::kGeometric, MultigridCycle::kV, 0.35, 0.55},
    {Setup::kGeometric, MultigridCycle::kW, 0.35, 0.55},
    {Setup::kGeometric, MultigridCycle::kF, 0.35, 0.55},
    {Setup::kGeometricJacobi, MultigridCycle::kV, 0.35, 0.6},
    {Setup::kClassical, MultigridCycle::kV, 0.35, 0.55},
    {Setup::kAggregation, MultigridCycle::kW, 0.4, -1.0},  // Poisson only
};

// PCG with one cycle: hierarchy, cycle and the iteration bound for both
// problems.
struct IterationCase {
  Setup setup;
  MultigridCycle cycle;
  std::int64_t bound;
};

constexpr IterationCase kIterations[] = {
    {Setup::kGeometric, MultigridCycle::kV, 9},
    {Setup::kClassical, MultigridCycle::kV, 9},
    {Setup::kAggregation, MultigridCycle::kW, 12},
};

// Complexity bounds: grid, operator, stored entries per entry of A_0.
struct ComplexityBound {
  Setup setup;
  double grid;
  double op;
  double memory;
};

constexpr ComplexityBound kComplexity[] = {
    {Setup::kGeometric, 2.0, 2.0, 5.0},
    {Setup::kClassical, 2.0, 3.0, 6.0},
    {Setup::kAggregation, 1.6, 2.0, 5.0},
};

struct Grid {
  int d;
  index_t side;
};

constexpr Grid kGrids[] = {{1, 127}, {1, 511}, {1, 2047}, {2, 31}, {2, 63},
                           {2, 127}, {3, 7},   {3, 15},   {3, 31}};

Result<Multigrid<double>> Make(Setup s, const CsrMatrix<double>& a,
                               const Grid& g, MultigridReport* report) {
  MultigridOptions o;
  if (s == Setup::kGeometric || s == Setup::kGeometricJacobi) {
    if (s == Setup::kGeometricJacobi) {
      o.smoother = MultigridSmoother::kJacobi;
      o.jacobi_weight = 2.0 / 3.0;
      o.pre_smoothing = 2;
      o.post_smoothing = 2;
    }
    return MakeGeometricMultigrid<double>(
        a, MultigridGrid{g.d, {g.side, g.side, g.side}}, o, report);
  }
  AlgebraicMultigridOptions ao;
  ao.coarsening = s == Setup::kClassical
                      ? AlgebraicCoarsening::kClassical
                      : AlgebraicCoarsening::kSmoothedAggregation;
  return MakeAlgebraicMultigrid<double>(a, ao, o, report);
}

// u || |A| |x| + |b| ||_2.
double Floor(const CsrMatrix<double>& a, const std::vector<double>& b,
             const Array<double, 1>& x) {
  const std::vector<double> xs = Values(x);
  const index_t* o = a.row_offsets().data();
  const index_t* c = a.col_indices().data();
  const double* v = a.values().data();
  long double sum = 0.0L;
  for (index_t i = 0; i < a.rows(); ++i) {
    long double s =
        std::fabs(static_cast<long double>(b[static_cast<std::size_t>(i)]));
    for (index_t k = o[i]; k < o[i + 1]; ++k) {
      s += std::fabs(static_cast<long double>(v[k])) *
           std::fabs(
               static_cast<long double>(xs[static_cast<std::size_t>(c[k])]));
    }
    sum += s * s;
  }
  return 0x1p-53 * static_cast<double>(std::sqrt(sum));
}

double Norm(const std::vector<double>& b) {
  double s = 0.0;
  for (const double v : b) {
    s += v * v;
  }
  return std::sqrt(s);
}

void Problems(bool heterogeneous) {
  for (const Grid& g : kGrids) {
    const index_t n = Order(g.d, g.side);
    const CsrMatrix<double> a =
        Csr<double>(n, n, ModelProblem(g.d, g.side, heterogeneous));
    const std::vector<double> b = multigrid_test::PseudoRandom(n, 1);
    const double threshold = 1e-6 * Norm(b);
    Array<double, 1> bv = HostVector<double>(b);
    for (const FactorCase& f : kFactors) {
      const double bound = heterogeneous ? f.heterogeneous : f.poisson;
      if (bound < 0.0) {
        continue;
      }
      Result<Multigrid<double>> m = Make(f.setup, a, g, nullptr);
      ASSERT_TRUE(m.ok()) << m.status().message();
      Array<double, 1> x = HostVector<double>(std::vector<double>(b.size()));
      MultigridSolveOptions so;
      so.cycle = f.cycle;
      so.relative_tolerance = 1e-6;
      MultigridSolveReport r;
      const Status s = SolveMultigrid<double>(*m, bv.view(), x.view(), so, r);
      ASSERT_TRUE(s.ok()) << Name(f.setup) << " " << s.message();
      ASSERT_GE(r.cycles, 1);
      const double factor = AverageFactor(r.residual_norms);
      std::printf(
          "factor %s cycle %d %s d=%d N=%ld levels=%ld cycles=%ld "
          "factor=%.3f\n",
          heterogeneous ? "heterogeneous" : "poisson",
          static_cast<int>(f.cycle), Name(f.setup), g.d,
          static_cast<long>(g.side), static_cast<long>(m->levels()),
          static_cast<long>(r.cycles), factor);
      EXPECT_LE(factor, bound)
          << Name(f.setup) << " d " << g.d << " N " << g.side;
      EXPECT_GE(threshold, 100.0 * Floor(a, b, x));
    }
    Result<SparseOperator<double>> op = MakeSparseOperator<double>(a);
    ASSERT_TRUE(op.ok());
    for (const IterationCase& it : kIterations) {
      MultigridReport report;
      Result<Multigrid<double>> m = Make(it.setup, a, g, &report);
      ASSERT_TRUE(m.ok());
      Result<MultigridPreconditioner<double>> pc =
          MakeMultigridPreconditioner<double>(*m, it.cycle);
      ASSERT_TRUE(pc.ok());
      Array<double, 1> x = HostVector<double>(std::vector<double>(b.size()));
      KrylovOptions<double> ko;
      ko.method = KrylovMethod::kPcg;
      ko.left = &*pc;
      ko.relative_tolerance = 1e-6;
      KrylovReport kr;
      const Status s = SolveKrylov<double>(*op, bv.view(), x.view(), ko, kr);
      ASSERT_TRUE(s.ok()) << Name(it.setup) << " " << s.message();
      ASSERT_EQ(kr.outcome, KrylovOutcome::kConverged);
      const double memory =
          static_cast<double>(report.entries + report.transfer_entries) /
          static_cast<double>(a.entries());
      std::printf(
          "pcg %s %s d=%d N=%ld iterations=%ld grid=%.3f op=%.3f "
          "memory=%.3f\n",
          heterogeneous ? "heterogeneous" : "poisson", Name(it.setup), g.d,
          static_cast<long>(g.side), static_cast<long>(kr.iterations),
          report.grid_complexity, report.operator_complexity, memory);
      EXPECT_LE(kr.iterations, it.bound)
          << Name(it.setup) << " d " << g.d << " N " << g.side;
      EXPECT_GE(threshold, 100.0 * Floor(a, b, x));
      for (const ComplexityBound& c : kComplexity) {
        if (c.setup == it.setup) {
          EXPECT_LE(report.grid_complexity, c.grid);
          EXPECT_LE(report.operator_complexity, c.op);
          EXPECT_LE(memory, c.memory);
        }
      }
    }
  }
}

TEST(ConvergenceTest, Poisson) { Problems(false); }

TEST(ConvergenceTest, HeterogeneousDiffusion) { Problems(true); }

// The geometric V-cycle in float on the 2D Poisson problem to tau_r = 1e-3
// (the threshold at least 100 times the float floor, u = 2^-24): the same
// factor bound as in double on three grids.
TEST(ConvergenceTest, FloatGeometricPoisson) {
  for (const index_t side : {31, 63, 127}) {
    const index_t n = Order(2, side);
    const CsrMatrix<float> a = Csr<float>(n, n, ModelProblem(2, side, false));
    Result<Multigrid<float>> m = MakeGeometricMultigrid<float>(
        a, MultigridGrid{2, {side, side, 1}}, MultigridOptions{}, nullptr);
    ASSERT_TRUE(m.ok());
    const std::vector<double> b = multigrid_test::PseudoRandom(n, 1);
    Array<float, 1> bv = HostVector<float>(b);
    Array<float, 1> x = HostVector<float>(std::vector<double>(b.size()));
    MultigridSolveOptions so;
    so.relative_tolerance = 1e-3;
    MultigridSolveReport r;
    ASSERT_TRUE(SolveMultigrid<float>(*m, bv.view(), x.view(), so, r).ok());
    const double factor = AverageFactor(r.residual_norms);
    std::printf("float poisson d=2 N=%ld cycles=%ld factor=%.3f\n",
                static_cast<long>(side), static_cast<long>(r.cycles), factor);
    EXPECT_LE(factor, 0.35);
    // The float floor: u = 2^-24 times || |A| |x| + |b| ||_2.
    const Array<double, 1> xd = HostVector<double>(multigrid_test::Values(x));
    const CsrMatrix<double> ad =
        Csr<double>(n, n, ModelProblem(2, side, false));
    EXPECT_GE(r.threshold, 100.0 * 0x1p29 * Floor(ad, b, xd));
  }
}

}  // namespace
}  // namespace imce
