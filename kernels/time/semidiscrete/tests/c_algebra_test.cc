// SPDX-License-Identifier: Apache-2.0
// The effect of the algebraic residuals on the target, controlled and
// recorded, on benchmark C (CTX-K-SEMIDISCRETE A2).
//
// The target is the largest error |u_h - u| over the interior observation
// points x = j / 128 at t = 1, against the frozen references of
// benchmarks/references/C/expected.json (CTX-REF-C), on N = 512 cells
// with M = 256 steps (IMEX Euler) or M = 64 (ARS(2,2,2)), for every case
// (eps, delta) of {1/4, 1/16} x {1/10, 1/100}.
//
// For the fully implicit splitting (no explicit term) imex.h states that
// two integrations differ at the end, in the Euclidean norm, by at most
// the sum of their recorded residual sums, apart from the rounding of the
// rest of the steps. The test:
// - integrates with direct stage solves (the reference integration) and
//   takes the algebraic budget B = kBudgetFraction times its target error;
// - controls the residuals: conjugate gradients with the stage tolerance
//   tau = B / (number of stage solves), so the recorded residual sum is at
//   most B (checked: every recorded residual is at most tau, their sum at
//   most B, and the stage solves and iterations are counted);
// - checks the effect: the Euclidean norm of the difference of the end
//   states is at most the sum of both recorded residual sums plus
//   kRounding, and so the target moves by at most B plus the direct
//   residual sum plus kRounding;
// - repeats with the looser tolerance 1000 tau, where the same bound
//   holds with its larger recorded residual sum.
// For the splitting with the reaction explicit the residuals are recorded
// (every one at most tau) and the effect is printed; no bound is claimed.
#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <vector>

#include "c_problem.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/io/json.h"
#include "imce/kernels/time/imex.h"

namespace imce {
namespace {

using c_test::FindReference;
using c_test::Integrate;
using c_test::Integration;
using c_test::MakeProblem;
using c_test::ObservedError;
using c_test::Problem;
using c_test::ReadJson;
using c_test::Reference;
using c_test::Split;

constexpr extent_t kCells = 512;
// The algebraic budget as a fraction of the target error of the direct
// integration.
constexpr double kBudgetFraction = 1e-2;
// The looser stage tolerance, as a multiple of tau.
constexpr double kLoose = 1e3;
// Rounding of everything but the stage solves in two integrations of up to
// 256 steps of 511 unknowns of size about 2: per step a few roundings of
// each element, about 1e-15 in the Euclidean norm; 1e-11 with a margin.
constexpr double kRounding = 1e-11;

double Euclidean(const std::vector<double>& a, const std::vector<double>& b) {
  double sum = 0.0;
  for (std::size_t j = 0; j < a.size(); ++j) {
    sum += (a[j] - b[j]) * (a[j] - b[j]);
  }
  return std::sqrt(sum);
}

StageSolveOptions Iterative(double tolerance) {
  StageSolveOptions solve;
  solve.solver = StageSolver::kConjugateGradient;
  solve.residual_tolerance = tolerance;
  return solve;
}

TEST(AlgebraicResidualC, ControlledAndRecorded) {
  const Json expected = ReadJson("benchmarks/references/C/expected.json");
  for (const char* eps : {"1/4", "1/16"}) {
    for (const char* delta : {"1/10", "1/100"}) {
      const Reference ref = FindReference(expected, eps, delta, "1");
      const Problem p = MakeProblem(ref.epsilon, ref.delta, kCells);
      for (const ImexMethod method :
           {ImexMethod::kImexEuler, ImexMethod::kImexArs222}) {
        const std::int64_t steps = method == ImexMethod::kImexEuler ? 256 : 64;
        const std::int64_t solves =
            steps * DescribeImexMethod(method).implicit_stages;
        const Integration direct =
            Integrate(p, method, Split::kImplicit, 1.0, steps);
        const double target = ObservedError(direct.u, kCells, ref);
        const double budget = kBudgetFraction * target;
        const double tau = budget / static_cast<double>(solves);
        EXPECT_EQ(direct.work.stage_solves, solves);
        EXPECT_EQ(direct.work.solver_iterations, 0);
        for (const double tolerance : {tau, kLoose * tau}) {
          const Integration cg = Integrate(p, method, Split::kImplicit, 1.0,
                                           steps, Iterative(tolerance));
          ASSERT_TRUE(cg.status.ok());
          EXPECT_EQ(cg.work.stage_solves, solves);
          EXPECT_EQ(cg.work.stage_unknowns, solves * (kCells - 1));
          EXPECT_GT(cg.work.solver_iterations, 0);
          EXPECT_LE(cg.work.residual_max, tolerance);
          EXPECT_LE(cg.work.residual_sum,
                    static_cast<double>(solves) * tolerance);
          const double bound =
              cg.work.residual_sum + direct.work.residual_sum + kRounding;
          const double effect = Euclidean(cg.u, direct.u);
          EXPECT_LE(effect, bound) << eps << " " << delta;
          const double moved =
              std::abs(ObservedError(cg.u, kCells, ref) - target);
          EXPECT_LE(moved, effect + kRounding);
          if (tolerance == tau) {
            EXPECT_LE(cg.work.residual_sum, budget * (1.0 + 1e-12));
            EXPECT_LE(moved, budget + direct.work.residual_sum + kRounding);
          }
          std::printf(
              "implicit eps=%s delta=%s method=%d tau=%.3e "
              "target=%.6e budget=%.3e residual_sum=%.3e "
              "effect=%.3e target_moved=%.3e iterations=%lld\n",
              eps, delta, static_cast<int>(method), tolerance, target, budget,
              cg.work.residual_sum, effect, moved,
              static_cast<long long>(cg.work.solver_iterations));
        }
        // The explicit reaction: recorded, not bounded.
        const Integration split_direct =
            Integrate(p, method, Split::kExplicitReaction, 1.0, steps);
        const Integration split_cg = Integrate(
            p, method, Split::kExplicitReaction, 1.0, steps, Iterative(tau));
        ASSERT_TRUE(split_cg.status.ok());
        EXPECT_EQ(split_cg.work.stage_solves, solves);
        EXPECT_LE(split_cg.work.residual_max, tau);
        std::printf(
            "split eps=%s delta=%s method=%d tau=%.3e "
            "residual_sum=%.3e effect=%.3e\n",
            eps, delta, static_cast<int>(method), tau,
            split_cg.work.residual_sum, Euclidean(split_cg.u, split_direct.u));
      }
    }
  }
}

}  // namespace
}  // namespace imce
