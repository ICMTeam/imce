// SPDX-License-Identifier: Apache-2.0
// SolveFixedPoint: relaxation on maps whose iterates are exact (2 - x,
// x/2 + 1), the fixed point of cos (the Dottie number, a published
// constant), Anderson acceleration on cos and on a linear map with an
// exact fixed point (at most n + 1 iterations for depth m >= n), every
// outcome by name with what x holds, the criteria in both norms, the work
// counted, and results at the scales 2^-400 and 2^400 equal to those
// scales times the result at scale 1, bit for bit.
#include "imce/kernels/algebra/fixed_point.h"

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas1.h"
#include "imce/kernels/algebra/nonlinear.h"
#include "imce/kernels/algebra/work.h"
#include "nonlinear_test_support.h"

namespace imce {
namespace {

using nonlinear_test::MakeVector;
using nonlinear_test::SameBits;
using nonlinear_test::Values;

// The fixed point of cos (OEIS A003957), to more digits than a double.
constexpr double kDottie = 0.73908513321516064165531208767387340401341175890;

FixedPointOptions Options(double relaxation = 1.0, std::int64_t depth = 0) {
  FixedPointOptions options;
  options.relaxation = relaxation;
  options.anderson_depth = depth;
  options.criteria.max_iterations = 200;
  return options;
}

// G(x) = 2 - x has the fixed point 1 and G' = -1: the plain iteration
// alternates 5, -3, 5, ...; with omega = 1/2 the first step is
// 5 + (2 - 5 - 5) / 2 = 1 exactly, where f = 0.
TEST(SolveFixedPoint, RelaxationFixesAnOscillatingMapInOneStep) {
  const auto map = [](const VectorView& x, const VectorView& g) {
    g(0) = 2.0 - x(0);
    return Status::Ok();
  };
  {
    nonlinear_test::HostVector x = MakeVector({5.0});
    NonlinearReport report;
    AlgebraWork work;
    ASSERT_TRUE(
        SolveFixedPoint(map, x.view(), Options(0.5), report, work).ok());
    EXPECT_EQ(report.outcome, NonlinearOutcome::kConvergedResidual);
    EXPECT_EQ(report.iterations, 1);
    EXPECT_EQ(x.view()(0), 1.0);
    EXPECT_EQ(report.residual_norm, 0.0);
    EXPECT_EQ(report.residual_evaluations, 2);
  }
  {
    // Without relaxation: the iteration limit, x holding x_10 = 5 (and
    // x_9 = -3 before it).
    nonlinear_test::HostVector x = MakeVector({5.0});
    NonlinearReport report;
    AlgebraWork work;
    FixedPointOptions options = Options();
    options.criteria.max_iterations = 10;
    EXPECT_EQ(SolveFixedPoint(map, x.view(), options, report, work).code(),
              ErrorCode::kNumerical);
    EXPECT_EQ(report.outcome, NonlinearOutcome::kIterationLimit);
    EXPECT_EQ(report.iterations, 10);
    EXPECT_EQ(x.view()(0), 5.0);
    EXPECT_EQ(report.residual_norm, 8.0);
    EXPECT_EQ(report.step_norm, 8.0);
    EXPECT_EQ(work.failed_nonlinear_solves, 1);
  }
}

Status Cosine(const VectorView& x, const VectorView& g) {
  g(0) = std::cos(x(0));
  return Status::Ok();
}

// |cos x - x| <= tau gives |x - D| <= tau / min |1 + sin| <= tau, plus
// the rounding of cos x - x (below 2e-16).
TEST(SolveFixedPoint, ConvergesToTheFixedPointOfCosine) {
  std::int64_t iterations[2] = {0, 0};
  for (const std::int64_t depth : {0, 2}) {
    nonlinear_test::HostVector x = MakeVector({1.0});
    NonlinearReport report;
    AlgebraWork work;
    FixedPointOptions options = Options(1.0, depth);
    options.criteria.absolute_tolerance = 1e-14;
    ASSERT_TRUE(SolveFixedPoint(Cosine, x.view(), options, report, work).ok());
    EXPECT_EQ(report.outcome, NonlinearOutcome::kConvergedResidual);
    EXPECT_LE(std::fabs(x.view()(0) - kDottie), 1.02e-14);
    iterations[depth == 0 ? 0 : 1] = report.iterations;
    EXPECT_EQ(report.residual_evaluations, report.iterations + 1);
    EXPECT_EQ(work.residual_evaluations, report.residual_evaluations);
    EXPECT_EQ(work.newton_iterations, 0);
    EXPECT_EQ(work.nonlinear_solves, 1);
  }
  // The plain iteration contracts by |sin D| = 0.67 per step; Anderson
  // acceleration takes fewer than half as many steps.
  EXPECT_LT(2 * iterations[1], iterations[0]);
}

// G(x) = M x + c, n = 5, M upper bidiagonal with diagonal (7/8, 3/4, -5/8,
// 1/2, 15/16) and superdiagonal 1/4 (spectral radius 15/16), c = x* - M x*
// for x* = (1, 2, 3, 4, 5): all exact in double, so x* is the fixed point.
// Anderson with m >= n, omega = 1 and its full history is GMRES on
// (I - M) x = c in exact arithmetic while GMRES does not stagnate (Walker
// and Ni, 2011), so x_{n+1} = x* there; the solver's rank test may drop
// history, so the test shows the bound for this map only.
TEST(SolveFixedPoint, AndersonSolvesALinearMapInAtMostNPlusOneSteps) {
  const double diagonal[5] = {0.875, 0.75, -0.625, 0.5, 0.9375};
  const double exact[5] = {1.0, 2.0, 3.0, 4.0, 5.0};
  double c[5];
  for (int i = 0; i < 5; ++i) {
    c[i] = exact[i] - (diagonal[i] * exact[i]) -
           (i < 4 ? 0.25 * exact[i + 1] : 0.0);
  }
  const auto map = [&](const VectorView& x, const VectorView& g) {
    for (index_t i = 0; i < 5; ++i) {
      g(i) = (diagonal[i] * x(i)) + (i < 4 ? 0.25 * x(i + 1) : 0.0) + c[i];
    }
    return Status::Ok();
  };
  std::int64_t iterations[2] = {0, 0};
  for (const std::int64_t depth : {0, 5}) {
    nonlinear_test::HostVector x = MakeVector({0.0, 0.0, 0.0, 0.0, 0.0});
    NonlinearReport report;
    AlgebraWork work;
    FixedPointOptions options = Options(1.0, depth);
    options.criteria.absolute_tolerance = 1e-12;
    options.criteria.max_iterations = 2000;
    ASSERT_TRUE(SolveFixedPoint(map, x.view(), options, report, work).ok());
    // |f|_inf <= 1e-12 and |(I - M)^-1|_inf = 264/13 < 21 (the largest
    // row sum of the inverse of the bidiagonal I - M, back substitution in
    // rational arithmetic, first row), so |x - x*|_inf <= 2.1e-11.
    for (index_t i = 0; i < 5; ++i) {
      EXPECT_NEAR(x.view()(i), exact[i], 2.1e-11) << i;
    }
    iterations[depth == 0 ? 0 : 1] = report.iterations;
  }
  EXPECT_LE(iterations[1], 6);
  EXPECT_GT(iterations[0], 100);
}

// G(x) = x / 2 + 1 from 0: x_k = 2 - 2^(1-k), f_k = 2^-k, steps 2^(1-k).
Status Halving(const VectorView& x, const VectorView& g) {
  for (index_t i = 0; i < x.size(); ++i) {
    g(i) = (x(i) / 2.0) + 1.0;
  }
  return Status::Ok();
}

TEST(SolveFixedPoint, TheCriteriaStopAtTheFirstIterateThatMeetsThem) {
  {
    // Relative: f_k = 2^-k <= 1e-3 f_0 first at k = 10.
    nonlinear_test::HostVector x = MakeVector({0.0});
    NonlinearReport report;
    AlgebraWork work;
    FixedPointOptions options = Options();
    options.criteria.absolute_tolerance = 0.0;
    options.criteria.relative_tolerance = 1e-3;
    ASSERT_TRUE(SolveFixedPoint(Halving, x.view(), options, report, work).ok());
    EXPECT_EQ(report.outcome, NonlinearOutcome::kConvergedResidual);
    EXPECT_EQ(report.iterations, 10);
    EXPECT_EQ(x.view()(0), 2.0 - 0x1p-9);
    EXPECT_EQ(report.residual_norm, 0x1p-10);
  }
  {
    // Step: |x_k - x_{k-1}| = 2^(1-k) <= 1/4 first at k = 3 (x = 1.75),
    // with f = 1/8 above tau_a = 0.
    nonlinear_test::HostVector x = MakeVector({0.0});
    NonlinearReport report;
    AlgebraWork work;
    FixedPointOptions options = Options();
    options.criteria.absolute_tolerance = 0.0;
    options.criteria.step_absolute_tolerance = 0.25;
    ASSERT_TRUE(SolveFixedPoint(Halving, x.view(), options, report, work).ok());
    EXPECT_EQ(report.outcome, NonlinearOutcome::kConvergedStep);
    EXPECT_EQ(report.iterations, 3);
    EXPECT_EQ(x.view()(0), 1.75);
    EXPECT_EQ(report.step_norm, 0.25);
    EXPECT_EQ(report.residual_norm, 0.125);
  }
  for (const NonlinearNorm norm :
       {NonlinearNorm::kMax, NonlinearNorm::kEuclidean}) {
    // Two components: f_k = 2^-k (1, 1), of maximum norm 2^-k and
    // Euclidean norm 2^-k sqrt 2; tau_a = 1.2 * 2^-10 stops the maximum
    // norm at k = 10 and the Euclidean one at k = 11.
    nonlinear_test::HostVector x = MakeVector({0.0, 0.0});
    NonlinearReport report;
    AlgebraWork work;
    FixedPointOptions options = Options();
    options.criteria.absolute_tolerance = 1.2 * 0x1p-10;
    options.criteria.norm = norm;
    ASSERT_TRUE(SolveFixedPoint(Halving, x.view(), options, report, work).ok());
    EXPECT_EQ(report.iterations, norm == NonlinearNorm::kMax ? 10 : 11);
  }
}

// G(x, y) = (x - y, y - x) from (0, 1) with m = 2: f_0 = (-1, 0),
// x_1 = (-1, 1), f_1 = (-1, 1); with Delta x_0 = (-1, 0), Delta f_0 =
// (0, 1) the least-squares coefficient is gamma = 1 and x_2 = x_1 + f_1 -
// (Delta x_0 + Delta f_0) = (-1, 1) = x_1, all exact: GMRES stagnates on
// I - M = [[0, 1], [1, 0]], and so does Anderson acceleration although the
// fixed point (0, 0) is unique.
TEST(SolveFixedPoint, AndersonStagnatesWhereGmresDoes) {
  nonlinear_test::HostVector x = MakeVector({0.0, 1.0});
  NonlinearReport report;
  AlgebraWork work;
  FixedPointOptions options = Options(1.0, 2);
  options.criteria.absolute_tolerance = 0.0;
  EXPECT_EQ(SolveFixedPoint(
                [](const VectorView& v, const VectorView& g) {
                  g(0) = v(0) - v(1);
                  g(1) = v(1) - v(0);
                  return Status::Ok();
                },
                x.view(), options, report, work)
                .code(),
            ErrorCode::kNumerical);
  EXPECT_EQ(report.outcome, NonlinearOutcome::kStagnation);
  EXPECT_EQ(report.iterations, 1);
  EXPECT_TRUE(SameBits(Values(x.view()), {-1.0, 1.0}));
  EXPECT_EQ(report.residual_norm, 1.0);
}

TEST(SolveFixedPoint, EveryFailureByName) {
  {
    // Stagnation: G = 1 + 2^-52 at x = 1, omega = 1/4: x + 2^-54 = 1
    // (tau_a = 0, so f = 2^-52 meets no criterion).
    nonlinear_test::HostVector x = MakeVector({1.0});
    NonlinearReport report;
    AlgebraWork work;
    FixedPointOptions options = Options(0.25);
    options.criteria.absolute_tolerance = 0.0;
    EXPECT_EQ(SolveFixedPoint(
                  [](const VectorView&, const VectorView& g) {
                    g(0) = 1.0 + 0x1p-52;
                    return Status::Ok();
                  },
                  x.view(), options, report, work)
                  .code(),
              ErrorCode::kNumerical);
    EXPECT_EQ(report.outcome, NonlinearOutcome::kStagnation);
    EXPECT_EQ(x.view()(0), 1.0);
    EXPECT_EQ(report.residual_evaluations, 1);
  }
  {
    // A residual that is not finite at x_1: x stays x_0.
    nonlinear_test::HostVector x = MakeVector({0.0});
    NonlinearReport report;
    AlgebraWork work;
    EXPECT_EQ(SolveFixedPoint(
                  [](const VectorView& v, const VectorView& g) {
                    g(0) = v(0) == 0.0
                               ? 1.0
                               : std::numeric_limits<double>::quiet_NaN();
                    return Status::Ok();
                  },
                  x.view(), Options(), report, work)
                  .code(),
              ErrorCode::kNumerical);
    EXPECT_EQ(report.outcome, NonlinearOutcome::kNotFinite);
    EXPECT_EQ(x.view()(0), 0.0);
    EXPECT_EQ(report.residual_evaluations, 2);
    EXPECT_EQ(report.residual_norm, 1.0);
  }
  {
    // An iterate that is not finite: 1e308 + 2 (1.7e308 - 1e308)
    // overflows; G is not evaluated there.
    int calls = 0;
    nonlinear_test::HostVector x = MakeVector({1e308});
    NonlinearReport report;
    AlgebraWork work;
    EXPECT_EQ(SolveFixedPoint(
                  [&](const VectorView&, const VectorView& g) {
                    ++calls;
                    g(0) = 1.7e308;
                    return Status::Ok();
                  },
                  x.view(), Options(2.0), report, work)
                  .code(),
              ErrorCode::kNumerical);
    EXPECT_EQ(report.outcome, NonlinearOutcome::kNotFinite);
    EXPECT_EQ(calls, 1);
    EXPECT_EQ(x.view()(0), 1e308);
  }
  {
    // An initial guess that is not finite: G is not called.
    int calls = 0;
    nonlinear_test::HostVector x =
        MakeVector({1.0, std::numeric_limits<double>::quiet_NaN()});
    NonlinearReport report;
    AlgebraWork work;
    EXPECT_EQ(SolveFixedPoint(
                  [&](const VectorView&, const VectorView&) {
                    ++calls;
                    return Status::Ok();
                  },
                  x.view(), Options(), report, work)
                  .code(),
              ErrorCode::kNumerical);
    EXPECT_EQ(report.outcome, NonlinearOutcome::kNotFinite);
    EXPECT_EQ(calls, 0);
  }
  {
    // A failing map at its third call: its Status, x = x_1 = 1.
    int calls = 0;
    nonlinear_test::HostVector x = MakeVector({0.0});
    NonlinearReport report;
    AlgebraWork work;
    const Status status = SolveFixedPoint(
        [&](const VectorView& v, const VectorView& g) {
          if (++calls == 3) {
            return Status(ErrorCode::kProvider, "map failed");
          }
          return Halving(v, g);
        },
        x.view(), Options(1.0, 3), report, work);
    EXPECT_EQ(status.code(), ErrorCode::kProvider);
    EXPECT_EQ(status.message(), "map failed");
    EXPECT_EQ(report.outcome, NonlinearOutcome::kCallbackFailure);
    EXPECT_EQ(report.iterations, 1);
    EXPECT_EQ(x.view()(0), 1.0);
    EXPECT_EQ(work.failed_nonlinear_solves, 1);
  }
}

// G_s(x) = s cos(x / s): every operation scales by the power of two s
// exactly (both norms are scale-exact: the Euclidean one divides by the
// largest magnitude), so the iterates at s = 2^-400 and 2^400 are s times
// those at s = 1, bit for bit, with the same counts.
TEST(SolveFixedPoint, ResultsScaleExactlyWithTheUnknown) {
  for (const std::int64_t depth : {0, 2}) {
    for (const NonlinearNorm norm :
         {NonlinearNorm::kMax, NonlinearNorm::kEuclidean}) {
      std::vector<double> unit;
      NonlinearReport unit_report;
      for (const double s : {1.0, 0x1p-400, 0x1p400}) {
        nonlinear_test::HostVector x = MakeVector({s, 0.5 * s});
        NonlinearReport report;
        AlgebraWork work;
        FixedPointOptions options = Options(0.75, depth);
        options.criteria.absolute_tolerance = 0.0;
        options.criteria.relative_tolerance = 1e-13;
        options.criteria.norm = norm;
        ASSERT_TRUE(SolveFixedPoint(
                        [s](const VectorView& v, const VectorView& g) {
                          g(0) = s * std::cos(v(0) / s);
                          g(1) = s * std::cos(v(1) / s);
                          return Status::Ok();
                        },
                        x.view(), options, report, work)
                        .ok());
        std::vector<double> scaled = Values(x.view());
        for (double& e : scaled) {
          e /= s;
        }
        if (s == 1.0) {
          unit = scaled;
          unit_report = report;
          EXPECT_NEAR(unit[0], kDottie, 1e-12);
          EXPECT_NEAR(unit[1], kDottie, 1e-12);
        } else {
          EXPECT_TRUE(SameBits(scaled, unit));
          EXPECT_EQ(report.outcome, unit_report.outcome);
          EXPECT_EQ(report.iterations, unit_report.iterations);
          EXPECT_EQ(report.residual_evaluations,
                    unit_report.residual_evaluations);
          EXPECT_TRUE(
              SameBits(report.residual_norm / s, unit_report.residual_norm));
        }
      }
    }
  }
}

}  // namespace
}  // namespace imce
