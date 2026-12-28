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
// "Agree" means, for each system, with the residuals R_old and R_new of the
// two solutions evaluated by the test in long double with the exact matrix
// I + cA:
// - both succeed, and each residual meets tau as the existing code's
//   guarantee states, with the rounding of its evaluation:
//   R <= tau (1 + n 2^-52) + 5 u S (S = || |I + cA| |x| + |b| ||_2,
//   u = 2^-53);
// - the solutions agree: ||x_new - x_old||_2 <= (R_new + R_old)(1 + 2^-40),
//   since ||(I + cA)^{-1}||_2 <= 1 (I + cA is symmetric with every
//   eigenvalue at least 1, A being positive semidefinite by its weak
//   diagonal dominance).
// - the existing stage's own residual evaluation accepts the PCG solution
//   (KrylovResidualNorm::kScaled evaluates the criterion as that stage
//   does, so PCG accepts exactly where the stage would).
// PCG runs with no preconditioner, tau_a = tau, tau_r = 0 and
// KrylovResidualNorm::kScaled, from the start the existing CG had, on the
// CallbackOperator that evaluates (I + cA) x with the existing code's own
// Multiply(); the two return the same solution on the rounding-boundary
// input of AgreesWhereTheRoundedNormDecides, and solutions within the
// bound above elsewhere (they round differently: PCG accumulates each
// cycle's correction before adding it to x).
//
// The systems:
// - AgreesOnEveryStageSolveOfItsBenchmarkCTest: the existing code's own
//   inputs, every stage solve of the integrations of its benchmark C test
//   (see that test), 4608 systems;
// - AgreesWhereTheRoundedNormDecides: the input of its test
//   IteratesWhenTheRoundedNormDisagrees;
// - AgreesOnTheStageSystemsOfBenchmarkC: further systems with the stage
//   matrices of benchmark C but not its right-hand sides: the operator D of
//   AssembleDiffusionOperator() on uniform meshes of N = 512 and 4096 cells
//   of [0, 1] with a = 2 + sin(2 pi x / eps), eps in {1/4, 1/16}, and
//   A = D + I/delta (delta in {1/10, 1/100}) or A = D; c = 1/256 and
//   c = gamma / 64, gamma = 1 - 1/sqrt(2); b = x_0 = u(0, x_j) = 2 g(x_j)
//   at the interior nodes (the initial state, not a stage right-hand side);
//   tau in {1e-6, 1e-10} for N = 512 and {1e-6, 1e-8} for N = 4096; 48
//   systems, with Multiply() checked bit for bit against the operator.
#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numbers>
#include <vector>

#include "c_problem.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/io/json.h"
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

// One comparison on (I + cA) x = b: PCG of SolveKrylov() from x0 (no
// preconditioner, tau_a = tau, tau_r = 0, KrylovResidualNorm::kScaled) on
// the CallbackOperator of the existing Multiply(), against x_old of the
// existing CG from the same x0. Checks that PCG converges, that the
// existing stage's own residual evaluation (Residual() of imex.h, which
// SolveStage() compares with tau) accepts x_new, that both residuals meet
// tau to the rounding of their evaluation in long double, and that
// ||x_new - x_old||_2 <= (R_new + R_old)(1 + 2^-40). Returns x_new.
std::vector<double> CompareSolve(const SymmetricTridiagonalView& op,
                                 const Stage& st, double c,
                                 const std::vector<double>& b,
                                 const std::vector<double>& x0,
                                 const std::vector<double>& x_old, double tau,
                                 KrylovReport& report) {
  const std::size_t n = b.size();
  std::vector<double> scratch(n);
  Result<CallbackOperator<double, StageApply, NoDiagonal>> a =
      MakeCallbackOperator<double>(static_cast<index_t>(n),
                                   static_cast<index_t>(n), MemorySpace::kHost,
                                   StageApply{op, c, &scratch});
  EXPECT_TRUE(a.ok());
  std::vector<double> b_new = b;
  std::vector<double> x_new = x0;
  KrylovOptions<double> options;
  options.method = KrylovMethod::kPcg;
  options.relative_tolerance = 0.0;
  options.absolute_tolerance = tau;
  options.max_iterations = 100000;
  options.residual_norm = KrylovResidualNorm::kScaled;
  const Status status =
      SolveKrylov<double>(*a, ViewOf(b_new), ViewOf(x_new), options, report);
  EXPECT_TRUE(status.ok()) << status.message();
  EXPECT_EQ(report.outcome, KrylovOutcome::kConverged);
  {
    // The existing stage accepts it: its residual, as it evaluates it.
    std::vector<double> bb = b;
    std::vector<double> xx = x_new;
    std::vector<double> rr(n);
    const double accepted =
        existing::Residual(op, c, ViewOf(bb), ViewOf(xx), ViewOf(rr));
    EXPECT_LE(accepted, tau);
    EXPECT_EQ(accepted, report.residual_norm);  // the same evaluation
  }
  const Residuals r_old = ResidualOf(st, c, b, x_old);
  const Residuals r_new = ResidualOf(st, c, b, x_new);
  const long double slack = 1.0L + (static_cast<long double>(n) * 0x1p-52L);
  EXPECT_LE(r_old.r, (tau * slack) + (5.0L * 0x1p-53L * r_old.s));
  EXPECT_LE(r_new.r, (tau * slack) + (5.0L * 0x1p-53L * r_new.s));
  long double dd = 0.0L;
  for (std::size_t j = 0; j < n; ++j) {
    const long double d =
        static_cast<long double>(x_new[j]) - static_cast<long double>(x_old[j]);
    dd += d * d;
  }
  EXPECT_LE(std::sqrt(dd), (r_new.r + r_old.r) * (1.0L + 0x1p-40L));
  return x_new;
}

std::vector<double> Copy(const ArrayView<double, 1>& v) {
  std::vector<double> out(static_cast<std::size_t>(v.size()));
  for (index_t j = 0; j < v.size(); ++j) {
    out[static_cast<std::size_t>(j)] = v(j);
  }
  return out;
}

// The formulas of the existing StepEuler(), with its stage solve replaced
// by `stage`.
template <class G, class E, class S>
void ReplayEuler(const SymmetricTridiagonalView& /*op*/, G& g, E& e, double t,
                 double next, const ArrayView<double, 1>& u,
                 const existing::Vectors& v, ImexWork& work, const S& stage) {
  const double dt = next - t;
  EXPECT_TRUE(existing::Explicit(e, t, u, v.explicit_first, work).ok());
  EXPECT_TRUE(existing::Source(g, next, v.source, work).ok());
  for (index_t j = 0; j < u.size(); ++j) {
    v.rhs(j) = u(j) + (dt * (v.source(j) + v.explicit_first(j)));
  }
  stage(dt, v.rhs, u);
}

// The formulas of the existing StepArs222(), with its stage solves
// replaced by `stage`.
template <class G, class E, class S>
void ReplayArs222(const SymmetricTridiagonalView& op, G& g, E& e, double t,
                  double next, const ArrayView<double, 1>& u,
                  const existing::Vectors& v, ImexWork& work, const S& stage) {
  constexpr double kGamma = 1.0 - (1.0 / std::numbers::sqrt2);
  constexpr double kDelta = -1.0 / std::numbers::sqrt2;
  const extent_t n = u.size();
  const double dt = next - t;
  const double stage_time = t + (kGamma * dt);
  EXPECT_TRUE(existing::Explicit(e, t, u, v.explicit_first, work).ok());
  EXPECT_TRUE(existing::Source(g, stage_time, v.source, work).ok());
  for (index_t j = 0; j < n; ++j) {
    v.rhs(j) = u(j) + (kGamma * dt * (v.source(j) + v.explicit_first(j)));
    v.stage(j) = u(j);
  }
  stage(kGamma * dt, v.rhs, v.stage);
  ++work.operator_applications;
  existing::Multiply(op, std::numeric_limits<double>::quiet_NaN(), v.stage,
                     v.implicit_first);
  for (index_t j = 0; j < n; ++j) {
    v.implicit_first(j) = v.source(j) - v.implicit_first(j);
  }
  EXPECT_TRUE(
      existing::Explicit(e, stage_time, v.stage, v.explicit_second, work).ok());
  EXPECT_TRUE(existing::Source(g, next, v.source, work).ok());
  for (index_t j = 0; j < n; ++j) {
    v.rhs(j) =
        u(j) + (dt * (((1.0 - kGamma) * v.implicit_first(j)) +
                      (kGamma * v.source(j)) + (kDelta * v.explicit_first(j)) +
                      ((1.0 - kDelta) * v.explicit_second(j))));
    u(j) = v.stage(j);
  }
  stage(kGamma * dt, v.rhs, u);
}

// The integration of c_test::Integrate() (kernels/time/semidiscrete
// tests/c_problem.h) with the existing CG at `tolerance`, replayed step by
// step with the formulas of the existing StepEuler() and StepArs222()
// (imex.h), so that every stage solve can be compared: before each
// existing SolveStage() the stage's b and start are copied, and its
// solution is compared with PCG from the same start (CompareSolve).
// Returns the final state; `work` gains the existing code's work.
template <class E>
std::vector<double> Replay(const c_test::Problem& p, ImexMethod method,
                           c_test::Split split, E e, std::int64_t steps,
                           double tolerance, ImexWork& work, int& compared) {
  const auto n = static_cast<extent_t>(p.initial.size());
  std::vector<double> diagonal =
      split == c_test::Split::kImplicit ? p.reaction : p.diffusion;
  std::vector<double> off = p.off;
  const Stage st{diagonal, off};
  const SymmetricTridiagonalView op{ViewOf(diagonal), ViewOf(off)};
  std::vector<double> state = p.initial;
  std::vector<double> scratch(
      static_cast<std::size_t>(kImexScratchVectors * n));
  const existing::Vectors v = existing::Split(ViewOf(scratch), n);
  const ArrayView<double, 1> u = ViewOf(state);
  const double delta = p.delta;
  // The source of c_test::Integrate().
  auto g = [&p, delta](double t, const ArrayView<double, 1>& out) noexcept {
    const double b = 1.0 + std::exp(-t / delta);
    for (index_t j = 0; j < out.size(); ++j) {
      const auto k = static_cast<std::size_t>(j);
      out(j) = (p.g0[k] / delta) - (b * p.g1[k]);
    }
    return Status::Ok();
  };
  StageSolveOptions solve;
  solve.solver = StageSolver::kConjugateGradient;
  solve.residual_tolerance = tolerance;
  const auto stage = [&](double c, const ArrayView<double, 1>& b,
                         const ArrayView<double, 1>& x) {
    const std::vector<double> bc = Copy(b);
    const std::vector<double> x0 = Copy(x);
    const Status s = existing::SolveStage(op, c, b, x, v, solve, work);
    EXPECT_TRUE(s.ok()) << s.message();
    KrylovReport report;
    CompareSolve(op, st, c, bc, x0, Copy(x), tolerance, report);
    ++compared;
  };
  const auto count = static_cast<double>(steps);
  double t = 0.0;
  for (std::int64_t k = 1; k <= steps; ++k) {
    const double next = existing::StepEnd(0.0, 1.0, k, steps, count);
    if (method == ImexMethod::kImexEuler) {
      ReplayEuler(op, g, e, t, next, u, v, work, stage);
    } else {
      ReplayArs222(op, g, e, t, next, u, v, work, stage);
    }
    ++work.steps;
    t = next;
  }
  return state;
}

// The existing CG's own inputs: every stage solve of the integrations of
// its benchmark C test (c_algebra_test.cc, AlgebraicResidualC): N = 512,
// eps in {1/4, 1/16}, delta in {1/10, 1/100}, IMEX Euler with 256 steps and
// ARS(2,2,2) with 64 steps (two stage solves each) on [0, 1], the implicit
// splitting at the tolerances tau and 1000 tau, and the explicit reaction
// at tau, where tau is that test's budget (1e-2 times the observed error of
// the direct integration, divided by the number of stage solves). The
// replay is checked to be that integration: its final state equals
// c_test::Integrate()'s bit for bit, with the same CG iterations and stage
// solves; 4 x 3 x (256 + 128) = 4608 stage solves are compared.
TEST(KrylovExistingCg, AgreesOnEveryStageSolveOfItsBenchmarkCTest) {
  constexpr extent_t kCells = 512;
  const Json expected =
      c_test::ReadJson("benchmarks/references/C/expected.json");
  int compared = 0;
  for (const char* eps : {"1/4", "1/16"}) {
    for (const char* delta : {"1/10", "1/100"}) {
      const c_test::Reference ref =
          c_test::FindReference(expected, eps, delta, "1");
      const c_test::Problem p =
          c_test::MakeProblem(ref.epsilon, ref.delta, kCells);
      for (const ImexMethod method :
           {ImexMethod::kImexEuler, ImexMethod::kImexArs222}) {
        const std::int64_t steps = method == ImexMethod::kImexEuler ? 256 : 64;
        const std::int64_t solves =
            steps * (method == ImexMethod::kImexEuler ? 1 : 2);
        const c_test::Integration direct =
            c_test::Integrate(p, method, c_test::Split::kImplicit, 1.0, steps);
        const double tau = 1e-2 * c_test::ObservedError(direct.u, kCells, ref) /
                           static_cast<double>(solves);
        struct Run {
          c_test::Split split;
          double tolerance;
        };
        for (const Run run : {Run{c_test::Split::kImplicit, tau},
                              Run{c_test::Split::kImplicit, 1e3 * tau},
                              Run{c_test::Split::kExplicitReaction, tau}}) {
          SCOPED_TRACE(::testing::Message()
                       << "eps " << eps << " delta " << delta << " method "
                       << static_cast<int>(method) << " split "
                       << static_cast<int>(run.split) << " tolerance "
                       << run.tolerance);
          StageSolveOptions solve;
          solve.solver = StageSolver::kConjugateGradient;
          solve.residual_tolerance = run.tolerance;
          const c_test::Integration cg =
              c_test::Integrate(p, method, run.split, 1.0, steps, solve);
          ImexWork work;
          const double d = p.delta;
          const auto reaction = [d](double, const ArrayView<double, 1>& x,
                                    const ArrayView<double, 1>& out) noexcept {
            for (index_t j = 0; j < x.size(); ++j) {
              out(j) = -x(j) / d;
            }
            return Status::Ok();
          };
          const std::vector<double> replayed =
              run.split == c_test::Split::kImplicit
                  ? Replay(p, method, run.split, NoExplicitTerm{}, steps,
                           run.tolerance, work, compared)
                  : Replay(p, method, run.split, reaction, steps, run.tolerance,
                           work, compared);
          EXPECT_EQ(replayed, cg.u);
          EXPECT_EQ(work.solver_iterations, cg.work.solver_iterations);
          EXPECT_EQ(work.stage_solves, cg.work.stage_solves);
          EXPECT_EQ(work.stage_solves, solves);
        }
      }
    }
  }
  EXPECT_EQ(compared, 4608);
}

// The existing CG's test IteratesWhenTheRoundedNormDisagrees (imex_test.cc):
// A = 0, c = 1, b = (3, 3), start 0, tolerance sqrt(18). The existing stage
// evaluates ||b|| as 3 sqrt(2), which rounds above sqrt(18): the start is
// not accepted, the CG iterates and returns (3, 3). PCG with the scaled
// norm evaluates the same 3 sqrt(2), takes one iteration (alpha = 18 / 18
// = 1) and returns the same (3, 3), with residual 0. (With the Euclidean
// norm sqrt(9 + 9) = sqrt(18) <= tau it would accept the start, which the
// existing stage rejects: hence the option.)
TEST(KrylovExistingCg, AgreesWhereTheRoundedNormDecides) {
  std::vector<double> diagonal{0.0, 0.0};
  std::vector<double> off{0.0};
  const Stage st{diagonal, off};
  const SymmetricTridiagonalView op{ViewOf(diagonal), ViewOf(off)};
  const double tau = std::sqrt(18.0);
  const std::vector<double> b{3.0, 3.0};
  std::vector<double> b_old = b;
  std::vector<double> x_old{0.0, 0.0};
  std::vector<double> residual(2);
  std::vector<double> direction(2);
  std::vector<double> product(2);
  existing::Vectors v{};
  v.residual = ViewOf(residual);
  v.direction = ViewOf(direction);
  v.product = ViewOf(product);
  StageSolveOptions solve;
  solve.solver = StageSolver::kConjugateGradient;
  solve.residual_tolerance = tau;
  ImexWork work;
  ASSERT_TRUE(existing::SolveIterative(op, 1.0, ViewOf(b_old), ViewOf(x_old), v,
                                       solve, work)
                  .ok());
  EXPECT_EQ(x_old, (std::vector<double>{3.0, 3.0}));
  KrylovReport report;
  const std::vector<double> x_new =
      CompareSolve(op, st, 1.0, b, {0.0, 0.0}, x_old, tau, report);
  EXPECT_EQ(x_new, x_old);
  EXPECT_EQ(x_new, (std::vector<double>{3.0, 3.0}));
  EXPECT_EQ(report.iterations, 1);
  EXPECT_GT(report.initial_residual_norm, tau);  // 3 sqrt(2) rounded up
  EXPECT_EQ(report.residual_norm, 0.0);
}

}  // namespace
}  // namespace imce
