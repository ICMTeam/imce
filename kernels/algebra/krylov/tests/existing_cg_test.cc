// SPDX-License-Identifier: Apache-2.0
// Agreement of PCG with the existing conjugate gradients of
// kernels.time.semidiscrete (CTX-K-SEMIDISCRETE, imex.h) on that code's
// inputs (CTX-K-KRYLOV A1; docs/PLAN.md section 3.4: a comparison test on
// the existing code's inputs; the existing code is called, not changed).
//
// The existing CG solves the stage systems (I + c A) x = b of
// IntegrateImex(), A symmetric tridiagonal and weakly diagonally dominant
// with a nonnegative diagonal, c > 0, from the current state, to the
// absolute tolerance tau on the Euclidean norm of the recomputed residual.
// Its inputs here are those of its benchmark C tests (c_problem.h,
// c_algebra_test.cc): the operator D of AssembleDiffusionOperator() on a
// uniform mesh of N = 512 and 4096 cells of [0, 1] with a = 2 +
// sin(2 pi x / eps), eps in {1/4, 1/16}, and A = D + I/delta (the implicit
// splitting, delta in {1/10, 1/100}) or A = D (the split one); c = 1/256
// (IMEX Euler with 256 steps) and c = gamma / 64, gamma = 1 - 1/sqrt(2)
// (ARS(2,2,2) with 64 steps); b = x_0 = u(0, x_j) = 2 g(x_j) at the
// interior nodes; tau in {1e-6, 1e-10} for N = 512 and {1e-6, 1e-8} for
// N = 4096 (where 1e-10 is below the residual the existing CG attains: it
// reaches its iteration limit).
//
// For each, the existing CG (internal_kernels_time_imex::SolveIterative())
// and PCG of SolveKrylov() (no preconditioner, tau_a = tau, tau_r = 0) on
// the CallbackOperator that evaluates (I + cA) x with the existing code's
// own Multiply() (checked bit for bit against it on b) both succeed, and,
// with the residuals R_old and R_new of their solutions evaluated by the
// test in long double with the exact matrix I + cA:
// - each residual meets tau as the existing code's guarantee states, with
//   the rounding of its evaluation: R <= tau (1 + n 2^-52) + 5 u S
//   (CheckSolution's bound, S = || |I + cA| |x| + |b| ||_2, u = 2^-53);
// - the solutions agree: ||x_new - x_old||_2 <= (R_new + R_old)(1 + 2^-40),
//   since ||(I + cA)^{-1}||_2 <= 1 (I + cA is symmetric with every
//   eigenvalue at least 1, A being positive semidefinite by its weak
//   diagonal dominance).
#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <numbers>
#include <vector>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas_options.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/algebra/krylov.h"
#include "imce/kernels/algebra/matrix_operators.h"
#include "imce/kernels/mesh/uniform_mesh.h"
#include "imce/kernels/space/elliptic.h"
#include "imce/kernels/space/semidiscrete.h"
#include "imce/kernels/space/work.h"
#include "imce/kernels/time/imex.h"

namespace imce {
namespace {

namespace existing = internal_kernels_time_imex;

ArrayView<double, 1> ViewOf(std::vector<double>& memory) {
  const auto size = static_cast<index_t>(memory.size());
  Result<ArrayView<double, 1>> view =
      MakeArrayView(View<double>(memory.data(), size, MemorySpace::kHost),
                    *MakeLayout(*MakeExtents(size), LayoutLeft{}));
  EXPECT_TRUE(view.ok());
  return *view;
}

// The stage matrix of the existing code.
struct Stage {
  std::vector<double> diagonal;
  std::vector<double> off;
};

Stage MakeStage(double eps, double delta, bool implicit, extent_t cells) {
  const auto n = static_cast<std::size_t>(cells - 1);
  Stage s{std::vector<double>(n), std::vector<double>(n - 1)};
  const Result<UniformMesh> mesh = MakeUniformMesh(0.0, 1.0, cells);
  EXPECT_TRUE(mesh.ok());
  SpaceWork work;
  const EllipticOptions options;
  EXPECT_TRUE(AssembleDiffusionOperator(
                  *mesh,
                  [eps](double& x) {
                    return 2.0 + std::sin(2.0 * std::numbers::pi * x / eps);
                  },
                  options, ViewOf(s.diagonal), ViewOf(s.off), work)
                  .ok());
  if (implicit) {
    for (double& d : s.diagonal) {
      d += 1.0 / delta;
    }
  }
  return s;
}

std::vector<double> InitialState(double eps, extent_t cells) {
  const Result<UniformMesh> mesh = MakeUniformMesh(0.0, 1.0, cells);
  EXPECT_TRUE(mesh.ok());
  std::vector<double> u(static_cast<std::size_t>(cells - 1));
  for (std::size_t j = 0; j < u.size(); ++j) {
    const double x = mesh->Node(static_cast<index_t>(j) + 1);
    u[j] = 2.0 * (std::sin(std::numbers::pi * x) +
                  (eps * std::sin(2.0 * std::numbers::pi * x / eps)));
  }
  return u;
}

// (I + cA) x by the existing code's Multiply().
struct StageApply {
  SymmetricTridiagonalView op;
  double c;
  std::vector<double>* scratch;
  Status operator()(Transpose /*trans*/, const ReadOnlyArrayView<double, 1>& x,
                    const ArrayView<double, 1>& y) const noexcept {
    // Multiply() takes a writable view of its input: copy x.
    for (index_t i = 0; i < x.extent(0); ++i) {
      (*scratch)[static_cast<std::size_t>(i)] = x(i);
    }
    existing::Multiply(op, c, ViewOf(*scratch), y);
    return Status::Ok();
  }
};

struct Residuals {
  long double r = 0.0L;
  long double s = 0.0L;
};

Residuals ResidualOf(const Stage& st, double c, const std::vector<double>& b,
                     const std::vector<double>& x) {
  const std::size_t n = x.size();
  long double rr = 0.0L;
  long double ss = 0.0L;
  const auto lc = static_cast<long double>(c);
  for (std::size_t j = 0; j < n; ++j) {
    long double ax = (1.0L + (lc * st.diagonal[j])) * x[j];
    long double abs = std::fabs(ax) + std::fabs(static_cast<long double>(b[j]));
    if (j > 0) {
      const long double t = lc * st.off[j - 1] * x[j - 1];
      ax += t;
      abs += std::fabs(t);
    }
    if (j + 1 < n) {
      const long double t = lc * st.off[j] * x[j + 1];
      ax += t;
      abs += std::fabs(t);
    }
    const long double r = static_cast<long double>(b[j]) - ax;
    rr += r * r;
    ss += abs * abs;
  }
  return Residuals{std::sqrt(rr), std::sqrt(ss)};
}

TEST(KrylovExistingCg, AgreesOnTheStageSystemsOfBenchmarkC) {
  const double gamma = 1.0 - (1.0 / std::numbers::sqrt2);
  int compared = 0;
  for (extent_t cells : {extent_t{512}, extent_t{4096}}) {
    for (double eps : {0.25, 0.0625}) {
      for (double delta : {0.1, 0.01}) {
        for (bool implicit : {true, false}) {
          if (!implicit && delta != 0.1) {
            continue;  // the split matrix does not depend on delta
          }
          Stage st = MakeStage(eps, delta, implicit, cells);
          const SymmetricTridiagonalView op{ViewOf(st.diagonal),
                                            ViewOf(st.off)};
          ASSERT_TRUE(existing::CheckMatrix(op).ok());
          const std::vector<double> b = InitialState(eps, cells);
          const std::size_t n = b.size();
          for (double c : {1.0 / 256.0, gamma / 64.0}) {
            for (double tau : {1e-6, cells == 512 ? 1e-10 : 1e-8}) {
              SCOPED_TRACE(::testing::Message()
                           << "N " << cells << " eps " << eps << " delta "
                           << delta << (implicit ? " implicit" : " split")
                           << " c " << c << " tau " << tau);
              // The existing CG.
              std::vector<double> b_old = b;
              std::vector<double> x_old = b;
              std::vector<double> residual(n);
              std::vector<double> direction(n);
              std::vector<double> product(n);
              existing::Vectors v{};
              v.residual = ViewOf(residual);
              v.direction = ViewOf(direction);
              v.product = ViewOf(product);
              StageSolveOptions solve;
              solve.solver = StageSolver::kConjugateGradient;
              solve.residual_tolerance = tau;
              ImexWork work;
              const Status old_status = existing::SolveIterative(
                  op, c, ViewOf(b_old), ViewOf(x_old), v, solve, work);
              ASSERT_TRUE(old_status.ok()) << old_status.message();
              // PCG on the same operator, evaluated by the same code.
              std::vector<double> scratch(n);
              Result<CallbackOperator<double, StageApply, NoDiagonal>> a =
                  MakeCallbackOperator<double>(
                      static_cast<index_t>(n), static_cast<index_t>(n),
                      MemorySpace::kHost, StageApply{op, c, &scratch});
              ASSERT_TRUE(a.ok());
              {
                std::vector<double> bb = b;
                std::vector<double> y1(n);
                std::vector<double> y2(n);
                existing::Multiply(op, c, ViewOf(bb), ViewOf(y1));
                ASSERT_TRUE(
                    a->Apply(Transpose::kNo, 1.0, ViewOf(bb), 0.0, ViewOf(y2))
                        .ok());
                ASSERT_EQ(y1, y2);
              }
              std::vector<double> b_new = b;
              std::vector<double> x_new = b;
              KrylovOptions<double> options;
              options.method = KrylovMethod::kPcg;
              options.relative_tolerance = 0.0;
              options.absolute_tolerance = tau;
              options.max_iterations = 100000;
              KrylovReport report;
              ASSERT_TRUE(SolveKrylov<double>(*a, ViewOf(b_new), ViewOf(x_new),
                                              options, report)
                              .ok());
              EXPECT_EQ(report.outcome, KrylovOutcome::kConverged);
              const Residuals r_old = ResidualOf(st, c, b, x_old);
              const Residuals r_new = ResidualOf(st, c, b, x_new);
              const long double slack =
                  1.0L + (static_cast<long double>(n) * 0x1p-52L);
              EXPECT_LE(r_old.r, (tau * slack) + (5.0L * 0x1p-53L * r_old.s));
              EXPECT_LE(r_new.r, (tau * slack) + (5.0L * 0x1p-53L * r_new.s));
              long double dd = 0.0L;
              for (std::size_t j = 0; j < n; ++j) {
                const long double d = static_cast<long double>(x_new[j]) -
                                      static_cast<long double>(x_old[j]);
                dd += d * d;
              }
              EXPECT_LE(std::sqrt(dd), (r_new.r + r_old.r) * (1.0L + 0x1p-40L));
              ++compared;
            }
          }
        }
      }
    }
  }
  EXPECT_EQ(compared, 2 * 2 * 3 * 2 * 2);
}

}  // namespace
}  // namespace imce
