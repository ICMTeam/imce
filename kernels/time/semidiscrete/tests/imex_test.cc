// SPDX-License-Identifier: Apache-2.0
// IntegrateImex() of kernels.time.semidiscrete against closed forms
// written here from the tableaux of imex.h (not taken from the code under
// test): the amplification factors 1/(1 + z) and
// (1 - (1 - 2 gamma) z)/(1 + gamma z)^2 on u' = -lambda u; one step with an
// explicit term and a constant source; the stage times of the source,
// bit for bit; one step of a 3x3 system against Cramer's rule; the orders
// 1 and 2 on the relaxation problem u' = -lambda (u - cos t) - sin t with
// the exact solution cos t + (u0 - 1) exp(-lambda t), fully implicit and
// split; the recorded residuals and the bound of imex.h on a random
// diagonally dominant system; the work charged; and every refusal and
// failure, with the state restored.
#include "imce/kernels/time/imex.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numbers>
#include <random>
#include <utility>
#include <vector>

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

constexpr double kGamma = 1.0 - (1.0 / std::numbers::sqrt2);
constexpr double kDelta = -1.0 / std::numbers::sqrt2;
// Relative bound of a one-step closed form: a few roundings.
constexpr double kStepTolerance = 1e-14;
// Observed orders must be within this of the design order.
constexpr double kOrderTolerance = 0.1;
// Rounding of everything but the stage solves in two integrations of 20
// steps of 50 unknowns of size below 10, in the Euclidean norm.
constexpr double kRounding = 1e-12;

ArrayView<double, 1> ViewOf(double* data, extent_t size,
                            MemorySpace space = MemorySpace::kHost) {
  const View<double> elements(data, size, space);
  Result<ArrayView<double, 1>> view =
      MakeArrayView(elements, *MakeLayout(*MakeExtents(size), LayoutLeft{}));
  EXPECT_TRUE(view.ok());
  return *view;
}

ArrayView<double, 1> ViewOf(std::vector<double>& memory,
                            MemorySpace space = MemorySpace::kHost) {
  return ViewOf(memory.data(), static_cast<extent_t>(memory.size()), space);
}

bool AllZero(const ImexWork& w) {
  return w.steps == 0 && w.failed_steps == 0 && w.source_evaluations == 0 &&
         w.explicit_evaluations == 0 && w.operator_applications == 0 &&
         w.stage_solves == 0 && w.stage_unknowns == 0 &&
         w.solver_iterations == 0 && w.residual_sum == 0.0 &&
         w.residual_max == 0.0;
}

// A system u' = -A u + g(t) + E(t, u) owned by the test.
struct System {
  std::vector<double> diagonal;
  std::vector<double> off;
  std::vector<double> u;
  std::vector<double> scratch;
  ImexWork work;

  System(std::vector<double> d, std::vector<double> o, std::vector<double> u0)
      : diagonal(std::move(d)),
        off(std::move(o)),
        u(std::move(u0)),
        scratch(static_cast<std::size_t>(kImexScratchVectors) * u.size()) {}

  SymmetricTridiagonalView Op() { return {ViewOf(diagonal), ViewOf(off)}; }

  template <class G, class E>
  Status Run(ImexMethod method, G&& g, E&& e, double t0, double t1,
             std::int64_t steps, const StageSolveOptions& solve = {}) {
    return IntegrateImex(method, Op(), g, e, t0, t1, steps, solve, ViewOf(u),
                         ViewOf(scratch), work);
  }
};

Status ZeroSource(double /*t*/, const ArrayView<double, 1>& g) noexcept {
  for (index_t j = 0; j < g.size(); ++j) {
    g(j) = 0.0;
  }
  return Status::Ok();
}

// Values of ImexMethod and StageSolver that name none, as a caller could
// pass.
ImexMethod NoMethod() {
  // Out of range on purpose: the refusal of such a value is under test.
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  return static_cast<ImexMethod>(7);
}

StageSolver NoSolver() {
  // Out of range on purpose: the refusal of such a value is under test.
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  return static_cast<StageSolver>(5);
}

StageSolveOptions Iterative(double tolerance) {
  StageSolveOptions solve;
  solve.solver = StageSolver::kConjugateGradient;
  solve.residual_tolerance = tolerance;
  return solve;
}

TEST(ImexMethods, Describe) {
  EXPECT_EQ(DescribeImexMethod(ImexMethod::kImexEuler).id, "imex_euler");
  EXPECT_EQ(DescribeImexMethod(ImexMethod::kImexEuler).implicit_stages, 1);
  EXPECT_EQ(DescribeImexMethod(ImexMethod::kImexArs222).id, "imex_ars222");
  EXPECT_EQ(DescribeImexMethod(ImexMethod::kImexArs222).order, 2);
  EXPECT_EQ(DescribeImexMethod(ImexMethod::kImexArs222).implicit_stages, 2);
  EXPECT_FALSE(IsImexMethod(NoMethod()));
}

TEST(ImexStep, AmplificationFactors) {
  for (const double z : {0.1, 1.0, 10.0, 1000.0}) {
    for (const StageSolveOptions& solve :
         {StageSolveOptions{}, Iterative(1e-15)}) {
      System euler({z}, {}, {1.0});
      ASSERT_TRUE(euler
                      .Run(ImexMethod::kImexEuler, ZeroSource, NoExplicitTerm{},
                           0.0, 1.0, 1, solve)
                      .ok());
      const double r_euler = 1.0 / (1.0 + z);
      EXPECT_NEAR(euler.u[0], r_euler, kStepTolerance * r_euler) << z;
      System ars({z}, {}, {1.0});
      ASSERT_TRUE(ars.Run(ImexMethod::kImexArs222, ZeroSource, NoExplicitTerm{},
                          0.0, 1.0, 1, solve)
                      .ok());
      const double r_ars = (1.0 - ((1.0 - (2.0 * kGamma)) * z)) /
                           ((1.0 + (kGamma * z)) * (1.0 + (kGamma * z)));
      EXPECT_NEAR(ars.u[0], r_ars, kStepTolerance * std::abs(r_ars)) << z;
    }
  }
}

TEST(ImexStep, ExplicitTermAndSource) {
  constexpr double kLambda = 3.0;
  constexpr double kMu = -0.7;
  constexpr double kC = 1.25;
  constexpr double kDt = 0.2;
  constexpr double kU0 = 0.9;
  const auto source = [](double, const ArrayView<double, 1>& g) noexcept {
    g(0) = kC;
    return Status::Ok();
  };
  const auto term = [](double, const ArrayView<double, 1>& u,
                       const ArrayView<double, 1>& e) noexcept {
    e(0) = kMu * u(0);
    return Status::Ok();
  };
  System euler({kLambda}, {}, {kU0});
  ASSERT_TRUE(
      euler.Run(ImexMethod::kImexEuler, source, term, 1.0, 1.0 + kDt, 1).ok());
  const double dt = (1.0 + kDt) - 1.0;
  const double u_euler =
      (kU0 + (dt * kC) + (dt * kMu * kU0)) / (1.0 + (dt * kLambda));
  EXPECT_NEAR(euler.u[0], u_euler, kStepTolerance * u_euler);
  System ars({kLambda}, {}, {kU0});
  ASSERT_TRUE(
      ars.Run(ImexMethod::kImexArs222, source, term, 1.0, 1.0 + kDt, 1).ok());
  const double m = 1.0 + (kGamma * dt * kLambda);
  const double stage = (kU0 + (kGamma * dt * (kC + (kMu * kU0)))) / m;
  const double u_ars =
      (kU0 +
       (dt * (((1.0 - kGamma) * (kC - (kLambda * stage))) + (kGamma * kC) +
              (kDelta * kMu * kU0) + ((1.0 - kDelta) * kMu * stage)))) /
      m;
  EXPECT_NEAR(ars.u[0], u_ars, kStepTolerance * u_ars);
}

TEST(ImexStep, StageTimesOfTheSource) {
  constexpr double kT0 = 0.3;
  constexpr double kT1 = 1.7;
  constexpr std::int64_t kSteps = 7;
  for (const ImexMethod method :
       {ImexMethod::kImexEuler, ImexMethod::kImexArs222}) {
    std::vector<double> times;
    const auto source = [&times](double t,
                                 const ArrayView<double, 1>& g) noexcept {
      times.push_back(t);
      g(0) = std::cos(t);
      return Status::Ok();
    };
    System s({0.0}, {}, {2.0});
    ASSERT_TRUE(s.Run(method, source, NoExplicitTerm{}, kT0, kT1, kSteps).ok());
    std::vector<double> expected;
    double u = 2.0;
    double t = kT0;
    for (std::int64_t k = 1; k <= kSteps; ++k) {
      const double next =
          k == kSteps ? kT1
                      : kT0 + ((static_cast<double>(k) / kSteps) * (kT1 - kT0));
      const double dt = next - t;
      if (method == ImexMethod::kImexEuler) {
        expected.push_back(next);
        u += dt * std::cos(next);
      } else {
        expected.push_back(t + (kGamma * dt));
        expected.push_back(next);
        u += dt * (((1.0 - kGamma) * std::cos(t + (kGamma * dt))) +
                   (kGamma * std::cos(next)));
      }
      t = next;
    }
    EXPECT_EQ(times, expected);
    EXPECT_EQ(times.back(), kT1);
    EXPECT_NEAR(s.u[0], u, kStepTolerance * std::abs(u));
  }
}

// The last evaluation of the source is at t1 itself, also where t + dt
// would round elsewhere: from -1 to 2^-54 in one step, -1 + (2^-54 + 1)
// rounds to 0.
TEST(ImexStep, LastStageAtT1) {
  constexpr double kT1 = 5.551115123125783e-17;  // 2^-54
  for (const ImexMethod method :
       {ImexMethod::kImexEuler, ImexMethod::kImexArs222}) {
    std::vector<double> times;
    const auto source = [&times](double t,
                                 const ArrayView<double, 1>& g) noexcept {
      times.push_back(t);
      g(0) = 0.0;
      return Status::Ok();
    };
    System s({1.0}, {}, {1.0});
    ASSERT_TRUE(s.Run(method, source, NoExplicitTerm{}, -1.0, kT1, 1).ok());
    ASSERT_FALSE(times.empty());
    EXPECT_EQ(times.back(), kT1);
  }
}

// Recorded residuals computed by hand: conjugate gradients with a
// tolerance no initial residual reaches take no iteration, so every stage
// keeps the state u0 and its residual is known: dt ||g - A u0|| for IMEX
// Euler; gamma dt ||g - A u0|| and dt ||g - A u0|| for the two stages of
// ARS(2,2,2). Also residuals of 0.25e-200, whose squares underflow, are
// recorded as themselves.
TEST(ImexResiduals, ComputedByHand) {
  // A u0 = (1, 9, -7), so g - A u0 = (-0.5, -10, 9).
  const std::vector<double> u0{1.0, 2.0, -1.0};
  const double norm = std::sqrt(0.25 + 100.0 + 81.0);
  constexpr double kDt = 0.25;
  const auto source = [](double, const ArrayView<double, 1>& g) noexcept {
    g(0) = 0.5;
    g(1) = -1.0;
    g(2) = 2.0;
    return Status::Ok();
  };
  for (const ImexMethod method :
       {ImexMethod::kImexEuler, ImexMethod::kImexArs222}) {
    System s({3.0, 4.0, 3.0}, {-1.0, -2.0}, u0);
    ASSERT_TRUE(
        s.Run(method, source, NoExplicitTerm{}, 0.0, 1.0, 4, Iterative(1e300))
            .ok());
    EXPECT_EQ(s.u, u0);
    EXPECT_EQ(s.work.solver_iterations, 0);
    const bool euler = method == ImexMethod::kImexEuler;
    const double sum = 4.0 * (euler ? 1.0 : 1.0 + kGamma) * kDt * norm;
    EXPECT_NEAR(s.work.residual_sum, sum, kStepTolerance * sum);
    EXPECT_NEAR(s.work.residual_max, kDt * norm, kStepTolerance * kDt * norm);
    EXPECT_EQ(s.work.stage_solves, euler ? 4 : 8);
  }
  const auto tiny = [](double, const ArrayView<double, 1>& g) noexcept {
    g(0) = 1e-200;
    return Status::Ok();
  };
  System s({0.0}, {}, {0.0});
  ASSERT_TRUE(s.Run(ImexMethod::kImexEuler, tiny, NoExplicitTerm{}, 0.0, 1.0, 4,
                    Iterative(1e300))
                  .ok());
  EXPECT_EQ(s.work.residual_sum, 1e-200);  // 4 x 0.25e-200, exact
  EXPECT_EQ(s.work.residual_max, 0.25 * 1e-200);
}

// Recorded residuals of a time-dependent source, computed by hand: A = 0
// on 5 unknowns, g_j(t) = (j + 1)(2 - t), conjugate gradients with the
// tolerance 1e300 (no iteration, u stays 0): the stage residuals are
// dt ||g(t_{k+1})|| (IMEX Euler), gamma dt ||g(t_k + gamma dt)|| and
// dt ||(1 - gamma) g(t_k + gamma dt) + gamma g(t_{k+1})|| (ARS(2,2,2)),
// so the largest is in the first step, not the last.
TEST(ImexResiduals, EarlierMaximumByHand) {
  constexpr std::int64_t kSteps = 4;
  constexpr double kDt = 0.25;
  const double weight = std::sqrt(1.0 + 4.0 + 9.0 + 16.0 + 25.0);
  const auto source = [](double t, const ArrayView<double, 1>& g) noexcept {
    for (index_t j = 0; j < g.size(); ++j) {
      g(j) = static_cast<double>(j + 1) * (2.0 - t);
    }
    return Status::Ok();
  };
  for (const ImexMethod method :
       {ImexMethod::kImexEuler, ImexMethod::kImexArs222}) {
    System s(std::vector<double>(5, 0.0), std::vector<double>(4, 0.0),
             std::vector<double>(5, 0.0));
    ASSERT_TRUE(s.Run(method, source, NoExplicitTerm{}, 0.0, 1.0, kSteps,
                      Iterative(1e300))
                    .ok());
    EXPECT_EQ(s.u, std::vector<double>(5, 0.0));
    double sum = 0.0;
    double largest = 0.0;
    for (std::int64_t k = 0; k < kSteps; ++k) {
      const double t = static_cast<double>(k) * kDt;
      std::vector<double> residuals;
      if (method == ImexMethod::kImexEuler) {
        residuals.push_back(kDt * (2.0 - (t + kDt)) * weight);
      } else {
        const double stage = 2.0 - (t + (kGamma * kDt));
        residuals.push_back(kGamma * kDt * stage * weight);
        residuals.push_back(
            kDt * (((1.0 - kGamma) * stage) + (kGamma * (2.0 - (t + kDt)))) *
            weight);
      }
      for (const double r : residuals) {
        sum += r;
        largest = std::max(largest, r);
      }
    }
    EXPECT_NEAR(s.work.residual_sum, sum, kStepTolerance * sum);
    EXPECT_NEAR(s.work.residual_max, largest, kStepTolerance * largest);
    // The largest residual is that of the first step.
    const double first = method == ImexMethod::kImexEuler
                             ? kDt * 1.75 * weight
                             : kDt *
                                   (((1.0 - kGamma) * (2.0 - (kGamma * kDt))) +
                                    (kGamma * 1.75)) *
                                   weight;
    EXPECT_NEAR(largest, first, kStepTolerance * first);
  }
}

// A recomputed residual norm above the tolerance while sqrt(r . r) rounds
// to it: conjugate gradients still iterate (A = 0, g = (3, 3), tolerance
// sqrt(18)) and solve.
TEST(ImexResiduals, IteratesWhenTheRoundedNormDisagrees) {
  const auto source = [](double, const ArrayView<double, 1>& g) noexcept {
    g(0) = 3.0;
    g(1) = 3.0;
    return Status::Ok();
  };
  System s({0.0, 0.0}, {0.0}, {0.0, 0.0});
  ASSERT_TRUE(s.Run(ImexMethod::kImexEuler, source, NoExplicitTerm{}, 0.0, 1.0,
                    1, Iterative(std::sqrt(18.0)))
                  .ok());
  EXPECT_EQ(s.u, (std::vector<double>{3.0, 3.0}));
  EXPECT_EQ(s.work.solver_iterations, 1);
  EXPECT_EQ(s.work.residual_max, 0.0);
}

TEST(ImexStep, ThreeByThreeAgainstCramer) {
  const std::array<double, 3> d{2.0, 3.0, 2.5};
  const std::array<double, 2> o{-1.0, -0.5};
  const std::array<double, 3> u0{1.0, -2.0, 0.5};
  const std::array<double, 3> g{0.25, 1.0, -0.75};
  constexpr double kDt = 0.4;
  const auto source = [&g](double, const ArrayView<double, 1>& out) noexcept {
    for (index_t j = 0; j < 3; ++j) {
      out(j) = g[static_cast<std::size_t>(j)];
    }
    return Status::Ok();
  };
  // (I + dt A) x = u0 + dt g by Cramer's rule.
  const double m[3][3] = {{1.0 + (kDt * d[0]), kDt * o[0], 0.0},
                          {kDt * o[0], 1.0 + (kDt * d[1]), kDt * o[1]},
                          {0.0, kDt * o[1], 1.0 + (kDt * d[2])}};
  const double b[3] = {u0[0] + (kDt * g[0]), u0[1] + (kDt * g[1]),
                       u0[2] + (kDt * g[2])};
  const auto det = [](const double a[3][3]) {
    return (a[0][0] * ((a[1][1] * a[2][2]) - (a[1][2] * a[2][1]))) -
           (a[0][1] * ((a[1][0] * a[2][2]) - (a[1][2] * a[2][0]))) +
           (a[0][2] * ((a[1][0] * a[2][1]) - (a[1][1] * a[2][0])));
  };
  const double whole = det(m);
  for (const StageSolveOptions& solve :
       {StageSolveOptions{}, Iterative(1e-14)}) {
    System s({d[0], d[1], d[2]}, {o[0], o[1]}, {u0[0], u0[1], u0[2]});
    ASSERT_TRUE(s.Run(ImexMethod::kImexEuler, source, NoExplicitTerm{}, 0.0,
                      kDt, 1, solve)
                    .ok());
    for (int c = 0; c < 3; ++c) {
      double replaced[3][3];
      for (int r = 0; r < 3; ++r) {
        for (int k = 0; k < 3; ++k) {
          replaced[r][k] = k == c ? b[r] : m[r][k];
        }
      }
      const double x = det(replaced) / whole;
      EXPECT_NEAR(s.u[static_cast<std::size_t>(c)], x, kStepTolerance) << c;
    }
    EXPECT_EQ(s.work.stage_solves, 1);
    EXPECT_EQ(s.work.stage_unknowns, 3);
    EXPECT_LE(s.work.residual_max, 1e-14);
    EXPECT_EQ(s.work.residual_sum, s.work.residual_max);
  }
}

// u' = -lambda (u - cos t) - sin t, u(0) = 2: u = cos t + exp(-lambda t).
TEST(ImexOrders, Relaxation) {
  constexpr double kLambda = 10.0;
  const auto exact = [](double t) {
    return std::cos(t) + std::exp(-kLambda * t);
  };
  for (const bool split : {false, true}) {
    // Implicit: A = lambda; split: A = lambda / 2, E = -(lambda / 2) u.
    const double a = split ? kLambda / 2.0 : kLambda;
    const auto source = [](double t, const ArrayView<double, 1>& g) noexcept {
      g(0) = (kLambda * std::cos(t)) - std::sin(t);
      return Status::Ok();
    };
    const auto term = [](double, const ArrayView<double, 1>& u,
                         const ArrayView<double, 1>& e) noexcept {
      e(0) = -(kLambda / 2.0) * u(0);
      return Status::Ok();
    };
    for (const ImexMethod method :
         {ImexMethod::kImexEuler, ImexMethod::kImexArs222}) {
      std::vector<double> errors;
      for (std::int64_t steps = 10; steps <= 640; steps *= 2) {
        System s({a}, {}, {2.0});
        const Status status =
            split ? s.Run(method, source, term, 0.0, 1.0, steps)
                  : s.Run(method, source, NoExplicitTerm{}, 0.0, 1.0, steps);
        ASSERT_TRUE(status.ok());
        errors.push_back(std::abs(s.u[0] - exact(1.0)));
      }
      const double design = method == ImexMethod::kImexEuler ? 1.0 : 2.0;
      for (std::size_t k = 1; k + 1 < errors.size(); ++k) {
        EXPECT_NEAR(std::log2(errors[k] / errors[k + 1]), design,
                    kOrderTolerance)
            << split << " " << static_cast<int>(method) << " " << k;
        EXPECT_GT(errors[k + 1], 1e-11);
      }
    }
  }
}

// A random weakly diagonally dominant system of 50 unknowns.
System RandomSystem(std::mt19937& random) {
  std::uniform_real_distribution<double> unit(-1.0, 1.0);
  constexpr std::size_t kN = 50;
  std::vector<double> o(kN - 1);
  for (double& value : o) {
    value = 5.0 * unit(random);
  }
  std::vector<double> d(kN);
  std::vector<double> u(kN);
  for (std::size_t j = 0; j < kN; ++j) {
    const double left = j > 0 ? std::abs(o[j - 1]) : 0.0;
    const double right = j + 1 < kN ? std::abs(o[j]) : 0.0;
    // (left + right)(1 + 2^-50) is above the exact sum by several units in
    // the last place, so every row is dominant in exact arithmetic; every
    // third row has no further margin.
    d[j] = ((left + right) * (1.0 + 0x1p-50)) +
           (j % 3 == 0 ? 0.0 : 2.0 * (unit(random) + 1.0));
    u[j] = 3.0 * unit(random);
  }
  return {d, o, u};
}

TEST(ImexResiduals, RecordedAndBoundingTheEffect) {
  std::mt19937 random(20261221U);
  constexpr std::int64_t kSteps = 20;
  for (int trial = 0; trial < 3; ++trial) {
    const System base = RandomSystem(random);
    std::vector<double> g(base.u.size());
    std::uniform_real_distribution<double> unit(-1.0, 1.0);
    for (double& value : g) {
      value = unit(random);
    }
    const auto source = [&g](double t,
                             const ArrayView<double, 1>& out) noexcept {
      for (index_t j = 0; j < out.size(); ++j) {
        out(j) = g[static_cast<std::size_t>(j)] * std::cos(t);
      }
      return Status::Ok();
    };
    for (const ImexMethod method :
         {ImexMethod::kImexEuler, ImexMethod::kImexArs222}) {
      const std::int64_t solves =
          kSteps * (method == ImexMethod::kImexEuler ? 1 : 2);
      System direct = base;
      ASSERT_TRUE(
          direct.Run(method, source, NoExplicitTerm{}, 0.0, 2.0, kSteps).ok());
      EXPECT_EQ(direct.work.stage_solves, solves);
      EXPECT_LE(direct.work.residual_max, 1e-13);
      for (const double tau : {1e-3, 1e-6, 1e-10}) {
        System cg = base;
        ASSERT_TRUE(cg.Run(method, source, NoExplicitTerm{}, 0.0, 2.0, kSteps,
                           Iterative(tau))
                        .ok());
        EXPECT_EQ(cg.work.stage_solves, solves);
        EXPECT_EQ(cg.work.stage_unknowns, solves * 50);
        EXPECT_LE(cg.work.residual_max, tau);
        EXPECT_LE(cg.work.residual_sum, static_cast<double>(solves) * tau);
        double sum = 0.0;
        for (std::size_t j = 0; j < cg.u.size(); ++j) {
          sum += (cg.u[j] - direct.u[j]) * (cg.u[j] - direct.u[j]);
        }
        EXPECT_LE(std::sqrt(sum),
                  cg.work.residual_sum + direct.work.residual_sum + kRounding)
            << trial << " " << tau;
      }
    }
  }
}

TEST(ImexWorkCounts, PerMethod) {
  constexpr std::int64_t kSteps = 5;
  const auto term = [](double, const ArrayView<double, 1>& u,
                       const ArrayView<double, 1>& e) noexcept {
    e(0) = -u(0);
    e(1) = -u(1);
    return Status::Ok();
  };
  System euler({2.0, 2.0}, {-1.0}, {1.0, 1.0});
  ASSERT_TRUE(
      euler.Run(ImexMethod::kImexEuler, ZeroSource, term, 0.0, 1.0, kSteps)
          .ok());
  EXPECT_EQ(euler.work.steps, kSteps);
  EXPECT_EQ(euler.work.failed_steps, 0);
  EXPECT_EQ(euler.work.source_evaluations, kSteps);
  EXPECT_EQ(euler.work.explicit_evaluations, kSteps);
  EXPECT_EQ(euler.work.operator_applications, 0);
  EXPECT_EQ(euler.work.stage_solves, kSteps);
  EXPECT_EQ(euler.work.stage_unknowns, 2 * kSteps);
  EXPECT_EQ(euler.work.solver_iterations, 0);
  System ars({2.0, 2.0}, {-1.0}, {1.0, 1.0});
  ASSERT_TRUE(
      ars.Run(ImexMethod::kImexArs222, ZeroSource, term, 0.0, 1.0, kSteps)
          .ok());
  EXPECT_EQ(ars.work.steps, kSteps);
  EXPECT_EQ(ars.work.source_evaluations, 2 * kSteps);
  EXPECT_EQ(ars.work.explicit_evaluations, 2 * kSteps);
  EXPECT_EQ(ars.work.operator_applications, kSteps);
  EXPECT_EQ(ars.work.stage_solves, 2 * kSteps);
  EXPECT_EQ(ars.work.stage_unknowns, 4 * kSteps);
  EXPECT_EQ(ars.work.solver_iterations, 0);
  System none({2.0, 2.0}, {-1.0}, {1.0, 1.0});
  ASSERT_TRUE(none.Run(ImexMethod::kImexArs222, ZeroSource, NoExplicitTerm{},
                       0.0, 1.0, kSteps, Iterative(1e-12))
                  .ok());
  EXPECT_EQ(none.work.explicit_evaluations, 0);
  EXPECT_GT(none.work.solver_iterations, 0);
}

// Every refusal leaves u and the work unchanged and calls nothing.
TEST(ImexRefusals, ChecksBeforeWork) {
  int calls = 0;
  const auto source = [&calls](double, const ArrayView<double, 1>&) noexcept {
    ++calls;
    return Status::Ok();
  };
  const auto term = [&calls](double, const ArrayView<double, 1>&,
                             const ArrayView<double, 1>&) noexcept {
    ++calls;
    return Status::Ok();
  };
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const double inf = std::numeric_limits<double>::infinity();
  struct Case {
    const char* name;
    ImexMethod method = ImexMethod::kImexArs222;
    std::vector<double> d{2.0, 2.0, 2.0};
    std::vector<double> o{-1.0, -1.0};
    std::size_t u_size = 3;
    std::size_t scratch_size = 30;
    MemorySpace u_space = MemorySpace::kHost;
    MemorySpace d_space = MemorySpace::kHost;
    MemorySpace o_space = MemorySpace::kHost;
    MemorySpace scratch_space = MemorySpace::kHost;
    double t0 = 0.0;
    double t1 = 1.0;
    std::int64_t steps = 4;
    StageSolveOptions solve{};
    ErrorCode code = ErrorCode::kInvalidArgument;
  };
  std::vector<Case> cases(27);
  cases[0].name = "method";
  cases[0].method = NoMethod();
  cases[1].name = "empty state";
  cases[1].u_size = 0;
  cases[1].d = {};
  cases[1].o = {};
  cases[1].scratch_size = 0;
  cases[2].name = "diagonal size";
  cases[2].d = {2.0, 2.0};
  cases[2].code = ErrorCode::kShape;
  cases[3].name = "off-diagonal size";
  cases[3].o = {-1.0};
  cases[3].code = ErrorCode::kShape;
  cases[4].name = "scratch size";
  cases[4].scratch_size = 29;
  cases[4].code = ErrorCode::kShape;
  cases[5].name = "state device";
  cases[5].u_space = MemorySpace::kDevice;
  cases[5].code = ErrorCode::kMemoryAccess;
  cases[6].name = "diagonal device";
  cases[6].d_space = MemorySpace::kDevice;
  cases[6].code = ErrorCode::kMemoryAccess;
  cases[7].name = "off-diagonal device";
  cases[7].o_space = MemorySpace::kDevice;
  cases[7].code = ErrorCode::kMemoryAccess;
  cases[8].name = "scratch device";
  cases[8].scratch_space = MemorySpace::kDevice;
  cases[8].code = ErrorCode::kMemoryAccess;
  cases[9].name = "not dominant";
  cases[9].d = {2.0, 1.9, 2.0};
  cases[10].name = "negative diagonal";
  cases[10].d = {-1.0, 2.0, 2.0};
  cases[10].o = {0.0, -1.0};
  cases[11].name = "NaN diagonal";
  cases[11].d = {nan, 2.0, 2.0};
  cases[12].name = "infinite off-diagonal";
  cases[12].o = {-inf, -1.0};
  cases[12].d = {inf, inf, 2.0};
  cases[13].name = "t0 NaN";
  cases[13].t0 = nan;
  cases[14].name = "t1 infinite";
  cases[14].t1 = inf;
  cases[15].name = "empty interval";
  cases[15].t1 = 0.0;
  cases[16].name = "no steps";
  cases[16].steps = 0;
  cases[17].name = "too many steps";
  cases[17].steps = (std::int64_t{1} << 53) + 1;
  cases[18].name = "steps of zero length near 1";
  cases[18].t0 = 1.0;
  cases[18].t1 = 1.0 + std::numeric_limits<double>::epsilon();
  cases[18].steps = 4;
  cases[19].name = "solver value";
  cases[19].solve.solver = NoSolver();
  cases[20].name = "negative tolerance";
  cases[20].solve.residual_tolerance = -1e-3;
  cases[21].name = "NaN tolerance";
  cases[21].solve.residual_tolerance = nan;
  cases[22].name = "infinite tolerance";
  cases[22].solve.residual_tolerance = inf;
  cases[23].name = "iterative without tolerance";
  cases[23].solve.solver = StageSolver::kConjugateGradient;
  cases[24].name = "no iterations";
  cases[24].solve.max_iterations = 0;
  cases[25].name = "steps of zero length near 2^52";
  cases[25].t0 = 4503599627370496.0;  // 2^52
  cases[25].t1 = 4503599627370498.0;  // 2^52 + 2
  cases[25].steps = 3;
  // Dominant only after rounding: the all-ones vector gives x^T A x = -1.
  cases[26].name = "indefinite, dominant only after rounding";
  cases[26].d = {18014398509481984.0, 18014398509481984.0, 1.0};  // 2^54
  cases[26].o = {-18014398509481984.0, -1.0};
  for (Case& c : cases) {
    std::vector<double> u(c.u_size, 1.5);
    std::vector<double> scratch(c.scratch_size, 4.0);
    const SymmetricTridiagonalView op{ViewOf(c.d, c.d_space),
                                      ViewOf(c.o, c.o_space)};
    for (const bool with_term : {false, true}) {
      ImexWork work;
      const Status status =
          with_term
              ? IntegrateImex(c.method, op, source, term, c.t0, c.t1, c.steps,
                              c.solve, ViewOf(u, c.u_space),
                              ViewOf(scratch, c.scratch_space), work)
              : IntegrateImex(c.method, op, source, NoExplicitTerm{}, c.t0,
                              c.t1, c.steps, c.solve, ViewOf(u, c.u_space),
                              ViewOf(scratch, c.scratch_space), work);
      EXPECT_EQ(status.code(), c.code) << c.name;
      EXPECT_EQ(u, std::vector<double>(c.u_size, 1.5)) << c.name;
      EXPECT_TRUE(AllZero(work)) << c.name;
      EXPECT_EQ(calls, 0) << c.name;
    }
  }
}

// Vectors sharing memory are refused, each with an otherwise valid
// matrix: the memory, the state and the work unchanged and no call.
TEST(ImexRefusals, SharedMemory) {
  int calls = 0;
  const auto source = [&calls](double, const ArrayView<double, 1>&) noexcept {
    ++calls;
    return Status::Ok();
  };
  const auto term = [&calls](double, const ArrayView<double, 1>&,
                             const ArrayView<double, 1>&) noexcept {
    ++calls;
    return Status::Ok();
  };
  // Runs with no explicit term and with a counting one; both must agree.
  const auto run = [&](std::vector<double>& memory,
                       const ArrayView<double, 1>& u,
                       const ArrayView<double, 1>& diagonal,
                       const ArrayView<double, 1>& off,
                       const ArrayView<double, 1>& scratch) {
    const SymmetricTridiagonalView op{diagonal, off};
    ErrorCode codes[2] = {ErrorCode::kOk, ErrorCode::kOk};
    for (int with_term = 0; with_term < 2; ++with_term) {
      const std::vector<double> before(memory.begin(), memory.end());
      ImexWork work;
      calls = 0;
      const Status status =
          with_term == 1
              ? IntegrateImex(ImexMethod::kImexArs222, op, source, term, 0.0,
                              1.0, 2, StageSolveOptions{}, u, scratch, work)
              : IntegrateImex(ImexMethod::kImexEuler, op, source,
                              NoExplicitTerm{}, 0.0, 1.0, 2,
                              StageSolveOptions{}, u, scratch, work);
      if (!status.ok()) {
        EXPECT_TRUE(AllZero(work));
        EXPECT_EQ(memory, before);
        EXPECT_EQ(calls, 0);
      }
      codes[with_term] = status.code();
    }
    EXPECT_EQ(codes[0], codes[1]);
    return codes[0];
  };
  // Memory whose every element is 2: a diagonal taken from it is valid with
  // the off-diagonal -1, -1, and an off-diagonal taken from it with the
  // diagonal 4, 4, 4.
  std::vector<double> memory(64, 2.0);
  double* m = memory.data();
  std::vector<double> d{2.0, 2.0, 2.0};
  std::vector<double> o{-1.0, -1.0};
  // u inside the scratch.
  EXPECT_EQ(run(memory, ViewOf(m + 5, 3), ViewOf(d), ViewOf(o), ViewOf(m, 30)),
            ErrorCode::kInvalidArgument);
  // u on the diagonal (the diagonal 2, 2, 2 in memory is valid).
  EXPECT_EQ(run(memory, ViewOf(m, 3), ViewOf(m + 2, 3), ViewOf(o),
                ViewOf(m + 30, 30)),
            ErrorCode::kInvalidArgument);
  // u on the off-diagonal (d = 4, 4, 4 dominates the off-diagonal 2, 2).
  std::vector<double> wide{4.0, 4.0, 4.0};
  EXPECT_EQ(run(memory, ViewOf(m, 3), ViewOf(wide), ViewOf(m + 1, 2),
                ViewOf(m + 30, 30)),
            ErrorCode::kInvalidArgument);
  // The scratch on the diagonal and on the off-diagonal.
  EXPECT_EQ(run(memory, ViewOf(m + 40, 3), ViewOf(m + 2, 3), ViewOf(o),
                ViewOf(m, 30)),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(run(memory, ViewOf(m + 40, 3), ViewOf(wide), ViewOf(m + 29, 2),
                ViewOf(m, 30)),
            ErrorCode::kInvalidArgument);
  // Adjacent, not shared: accepted.
  EXPECT_EQ(run(memory, ViewOf(m + 30, 3), ViewOf(wide), ViewOf(m + 33, 2),
                ViewOf(m, 30)),
            ErrorCode::kOk);
}

// Exact dominance: equality is accepted, and a diagonal equal to the
// rounded sum is accepted when the exact sum is below it.
TEST(ImexMatrix, ExactDominanceAccepted) {
  const auto run = [](std::vector<double> d, std::vector<double> o) {
    System s(std::move(d), std::move(o), {1.0, 1.0, 1.0});
    return s
        .Run(ImexMethod::kImexEuler, ZeroSource, NoExplicitTerm{}, 0.0, 1.0, 2)
        .code();
  };
  EXPECT_EQ(run({1.0, 2.0, 1.0}, {-1.0, -1.0}), ErrorCode::kOk);
  // 2^53 + 1.5 rounds to 2^53 + 2, above the exact sum.
  EXPECT_EQ(run({9007199254740992.0, 9007199254740994.0, 1.5},
                {-9007199254740992.0, -1.5}),
            ErrorCode::kOk);
  // 2^53 + 1 rounds to 2^53, below the exact sum.
  EXPECT_EQ(run({9007199254740992.0, 9007199254740992.0, 1.0},
                {-9007199254740992.0, -1.0}),
            ErrorCode::kInvalidArgument);
}

TEST(ImexFailures, StateRestored) {
  const std::vector<double> u0{1.0, -1.0, 0.5};
  // The iteration limit.
  {
    System s({2.0, 2.0, 2.0}, {-1.0, -1.0}, u0);
    StageSolveOptions solve = Iterative(1e-300);
    solve.max_iterations = 1;
    EXPECT_EQ(s.Run(ImexMethod::kImexEuler, ZeroSource, NoExplicitTerm{}, 0.0,
                    1.0, 3, solve)
                  .code(),
              ErrorCode::kNumerical);
    EXPECT_EQ(s.u, u0);
    EXPECT_EQ(s.work.failed_steps, 1);
    EXPECT_EQ(s.work.steps, 0);
    EXPECT_EQ(s.work.stage_solves, 1);
    EXPECT_EQ(s.work.solver_iterations, 1);
  }
  // A residual whose square underflows: conjugate gradients cannot
  // represent r . r and fail rather than record a false zero.
  {
    const auto tiny = [](double, const ArrayView<double, 1>& g) noexcept {
      g(0) = 1e-200;
      return Status::Ok();
    };
    System s({0.0}, {}, {0.0});
    EXPECT_EQ(s.Run(ImexMethod::kImexEuler, tiny, NoExplicitTerm{}, 0.0, 1.0, 1,
                    Iterative(1e-250))
                  .code(),
              ErrorCode::kNumerical);
    EXPECT_EQ(s.u, std::vector<double>{0.0});
    EXPECT_EQ(s.work.failed_steps, 1);
    EXPECT_EQ(s.work.residual_sum, 0.0);
  }
  // A direct solve whose residual exceeds a positive tolerance.
  {
    System s({2.0, 2.0, 2.0}, {-1.0, -1.0}, {1.0 / 3.0, -0.7, 0.1});
    StageSolveOptions solve;
    solve.residual_tolerance = 1e-300;
    EXPECT_EQ(s.Run(ImexMethod::kImexArs222, ZeroSource, NoExplicitTerm{}, 0.0,
                    0.3, 2, solve)
                  .code(),
              ErrorCode::kNumerical);
    EXPECT_EQ(s.u, (std::vector<double>{1.0 / 3.0, -0.7, 0.1}));
    EXPECT_EQ(s.work.failed_steps, 1);
  }
  // A source failing on its third call, an explicit term on its fourth, a
  // source that is not finite.
  for (int which = 0; which < 3; ++which) {
    int calls = 0;
    const auto source = [&calls, which](
                            double, const ArrayView<double, 1>& g) noexcept {
      ++calls;
      for (index_t j = 0; j < g.size(); ++j) {
        g(j) = which == 2 && calls == 2
                   ? std::numeric_limits<double>::quiet_NaN()
                   : 1.0;
      }
      return which == 0 && calls == 3
                 ? Status(ErrorCode::kUnavailable, "refused")
                 : Status::Ok();
    };
    int terms = 0;
    const auto term = [&terms, which](double, const ArrayView<double, 1>&,
                                      const ArrayView<double, 1>& e) noexcept {
      ++terms;
      for (index_t j = 0; j < e.size(); ++j) {
        e(j) = 0.0;
      }
      return which == 1 && terms == 4
                 ? Status(ErrorCode::kUnsupported, "refused")
                 : Status::Ok();
    };
    System s({2.0, 2.0, 2.0}, {-1.0, -1.0}, u0);
    const ErrorCode codes[] = {ErrorCode::kUnavailable, ErrorCode::kUnsupported,
                               ErrorCode::kNumerical};
    const ErrorCode expected = codes[which];
    EXPECT_EQ(s.Run(ImexMethod::kImexEuler, source, term, 0.0, 1.0, 5).code(),
              expected)
        << which;
    EXPECT_EQ(s.u, u0) << which;
    EXPECT_EQ(s.work.failed_steps, 1) << which;
    const std::int64_t completed[] = {2, 3, 1};
    EXPECT_EQ(s.work.steps, completed[which]) << which;
  }
}

}  // namespace
}  // namespace imce
