// SPDX-License-Identifier: Apache-2.0
// SolveNonlinearNewton: the line search and the trust region converge where
// full Newton steps diverge (atan from 2 and 10); the forward-difference
// Jacobian against the analytic one (entries, and the root reached); the
// backtracking factors and dogleg steps derived by hand; every outcome by
// name with what x holds; the residual and step criteria, absolute and
// relative, in both norms; the work counted; and results at the scales
// 2^-400 and 2^400 equal to 2^-400 and 2^400 times the result at scale 1,
// bit for bit.
#include "imce/kernels/algebra/nonlinear_newton.h"

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <vector>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas1.h"
#include "imce/kernels/algebra/dense.h"
#include "imce/kernels/algebra/nonlinear.h"
#include "imce/kernels/algebra/work.h"
#include "nonlinear_test_support.h"

namespace imce {
namespace {

using nonlinear_test::MakeVector;
using nonlinear_test::RelativeError;
using nonlinear_test::SameBits;
using nonlinear_test::Values;

Status Atan(const VectorView& x, const VectorView& f) {
  f(0) = std::atan(x(0));
  return Status::Ok();
}
Status AtanJacobian(const VectorView& x, const MatrixView& j) {
  j(0, 0) = 1.0 / (1.0 + (x(0) * x(0)));
  return Status::Ok();
}

NonlinearNewtonOptions With(NewtonGlobalization globalization) {
  NonlinearNewtonOptions options;
  options.globalization = globalization;
  options.criteria.max_iterations = 100;
  return options;
}

// atan(x) from x0 = 2: full Newton steps alternate in sign and grow (the
// existing test ADivergingIterationIsAFailure); the first full step goes to
// 2 - 5 atan(2) = -3.5357 with |atan| = 1.2952 > |atan(2)| = 1.1071, so a
// globalised step is rejected at least once. The root is 0, and
// |atan x| <= 1e-12 means |x| <= 1e-12 (1 + 1e-24).
TEST(SolveNonlinearNewton, FullStepsDivergeOnAtanFromTwo) {
  nonlinear_test::HostVector x = MakeVector({2.0});
  NonlinearReport report;
  AlgebraWork work;
  const Status status =
      SolveNonlinearNewton(Atan, AtanJacobian, x.view(),
                           With(NewtonGlobalization::kNone), report, work);
  EXPECT_EQ(status.code(), ErrorCode::kNumerical);
  EXPECT_EQ(report.outcome, NonlinearOutcome::kLinearSolveFailure);
  EXPECT_GT(std::fabs(x.view()(0)), 1e100);
}

TEST(SolveNonlinearNewton, ALineSearchConvergesWhereFullStepsDiverge) {
  for (const double x0 : {2.0, 10.0, -10.0}) {
    nonlinear_test::HostVector x = MakeVector({x0});
    NonlinearReport report;
    AlgebraWork work;
    ASSERT_TRUE(SolveNonlinearNewton(Atan, AtanJacobian, x.view(),
                                     With(NewtonGlobalization::kLineSearch),
                                     report, work)
                    .ok());
    EXPECT_EQ(report.outcome, NonlinearOutcome::kConvergedResidual);
    EXPECT_LE(std::fabs(x.view()(0)), 1e-12 * (1.0 + 1e-15));
    EXPECT_GE(report.rejected_steps, 1);
    EXPECT_LE(report.residual_norm, 1e-12);
  }
}

TEST(SolveNonlinearNewton, ATrustRegionConvergesWhereFullStepsDiverge) {
  for (const double x0 : {2.0, 10.0, -10.0}) {
    nonlinear_test::HostVector x = MakeVector({x0});
    NonlinearReport report;
    AlgebraWork work;
    ASSERT_TRUE(SolveNonlinearNewton(Atan, AtanJacobian, x.view(),
                                     With(NewtonGlobalization::kTrustRegion),
                                     report, work)
                    .ok());
    EXPECT_EQ(report.outcome, NonlinearOutcome::kConvergedResidual);
    EXPECT_LE(std::fabs(x.view()(0)), 1e-12 * (1.0 + 1e-15));
    EXPECT_GE(report.rejected_steps, 1);
  }
}

// A Newton step of length exactly Delta lies on the boundary, so a good
// ratio doubles the radius. F(x) = -1 + x - 3 x^2 / 8 for x <= 1 and
// (x - 2.5) / 4 above (continuously differentiable: F(1) = -3/8,
// F'(1) = 1/4 on both sides), from x_0 = 0 with Delta_0 = 1: the Newton
// step is 1 = Delta, F(1) = -3/8, rho = (1 - 9/64) / 1 = 55/64 > 3/4, so
// Delta = 2; at x_1 = 1 the Newton step (3/8) / (1/4) = 1.5 fits and
// reaches the root 2.5 exactly. Keeping Delta = 1 would stop at x_2 = 2.
TEST(SolveNonlinearNewton, ANewtonStepOnTheBoundaryWidensTheRegion) {
  nonlinear_test::HostVector x = MakeVector({0.0});
  NonlinearReport report;
  AlgebraWork work;
  NonlinearNewtonOptions options = With(NewtonGlobalization::kTrustRegion);
  options.initial_radius = 1.0;
  options.criteria.absolute_tolerance = 0.0;
  options.criteria.max_iterations = 2;
  ASSERT_TRUE(SolveNonlinearNewton(
                  [](const VectorView& v, const VectorView& f) {
                    const double y = v(0);
                    f(0) =
                        y <= 1.0 ? -1.0 + y - (0.375 * y * y) : (y - 2.5) / 4.0;
                    return Status::Ok();
                  },
                  [](const VectorView& v, const MatrixView& j) {
                    const double y = v(0);
                    j(0, 0) = y <= 1.0 ? 1.0 - (0.75 * y) : 0.25;
                    return Status::Ok();
                  },
                  x.view(), options, report, work)
                  .ok());
  EXPECT_EQ(report.outcome, NonlinearOutcome::kConvergedResidual);
  EXPECT_EQ(report.iterations, 2);
  EXPECT_EQ(report.rejected_steps, 0);
  EXPECT_EQ(x.view()(0), 2.5);
  EXPECT_EQ(report.residual_norm, 0.0);
}

// A 2 x 2 system whose full Newton step from (-20, 3) overflows the
// exponential: F = (exp(x0) - 1, x1 - x0), root (0, 0) (Jacobian
// [[exp(x0), 0], [-1, 1]], nonsingular everywhere). From x0 = -20 the
// full step takes x0 to (1 - exp(-20)) exp(20) - 20, about 4.9e8, where
// exp overflows: the full iteration fails and both globalisations
// converge.
TEST(SolveNonlinearNewton, GlobalisationHandlesAnOverflowingFullStep) {
  const auto residual = [](const VectorView& v, const VectorView& f) {
    f(0) = std::exp(v(0)) - 1.0;
    f(1) = v(1) - v(0);
    return Status::Ok();
  };
  const auto jacobian = [](const VectorView& v, const MatrixView& j) {
    j(0, 0) = std::exp(v(0));
    j(0, 1) = 0.0;
    j(1, 0) = -1.0;
    j(1, 1) = 1.0;
    return Status::Ok();
  };
  {
    nonlinear_test::HostVector x = MakeVector({-20.0, 3.0});
    NonlinearReport report;
    AlgebraWork work;
    EXPECT_EQ(
        SolveNonlinearNewton(residual, jacobian, x.view(),
                             With(NewtonGlobalization::kNone), report, work)
            .code(),
        ErrorCode::kNumerical);
    EXPECT_EQ(report.outcome, NonlinearOutcome::kNotFinite);
    EXPECT_TRUE(SameBits(Values(x.view()), {-20.0, 3.0}));
  }
  for (const NewtonGlobalization g :
       {NewtonGlobalization::kLineSearch, NewtonGlobalization::kTrustRegion}) {
    nonlinear_test::HostVector x = MakeVector({-20.0, 3.0});
    NonlinearReport report;
    AlgebraWork work;
    ASSERT_TRUE(SolveNonlinearNewton(residual, jacobian, x.view(), With(g),
                                     report, work)
                    .ok());
    EXPECT_EQ(report.outcome, NonlinearOutcome::kConvergedResidual);
    // |exp(x0) - 1| <= 1e-12 gives |x0| <= 1.0000000000005e-12, and
    // |x1 - x0| <= 1e-12.
    EXPECT_LE(std::fabs(x.view()(0)), 1.0000000001e-12);
    EXPECT_LE(std::fabs(x.view()(1)), 2.0000000001e-12);
  }
}

// F(x, y) = (x^2 + y^2 - 4, x y - 1), root ((sqrt 6 + sqrt 2) / 2,
// (sqrt 6 - sqrt 2) / 2) near (2, 0.5).
Status Circle(const VectorView& v, const VectorView& f) {
  f(0) = (v(0) * v(0)) + (v(1) * v(1)) - 4.0;
  f(1) = (v(0) * v(1)) - 1.0;
  return Status::Ok();
}
Status CircleJacobian(const VectorView& v, const MatrixView& j) {
  j(0, 0) = 2.0 * v(0);
  j(0, 1) = 2.0 * v(1);
  j(1, 0) = v(1);
  j(1, 1) = v(0);
  return Status::Ok();
}
std::vector<double> CircleRoot() {
  return {(std::sqrt(6.0) + std::numbers::sqrt2) / 2.0,
          (std::sqrt(6.0) - std::numbers::sqrt2) / 2.0};
}

TEST(SolveNonlinearNewton, TheDifferenceJacobianMatchesTheAnalyticOne) {
  // At (2, 0.5): h_0 = 2^-26 * 2 = 2^-25 and h_1 = 2^-26 * 0.5 = 2^-27.
  // In real arithmetic the quotients of this quadratic F are exactly
  // [[2 x + h_0, 2 y + h_1], [y, x]], within h_0 < 3e-8 of the analytic
  // [[4, 1], [0.5, 2]]; rounding of F (|F| <= 4.25, error at most a few
  // u |F|, u |F| / h <= 6.3e-8 for h >= 2^-27) adds less than 5e-7: each
  // entry lies within 1e-6 of the analytic one.
  nonlinear_test::HostVector x = MakeVector({2.0, 0.5});
  nonlinear_test::HostVector f = MakeVector({0.0, 0.0});
  nonlinear_test::HostVector trial = MakeVector({0.0, 0.0});
  nonlinear_test::HostVector f_trial = MakeVector({0.0, 0.0});
  Result<Array<double, 2>> j = internal_nonlinear::HostMatrix(2, 2);
  ASSERT_TRUE(j.ok());
  NonlinearReport report;
  AlgebraWork work;
  auto residual = Circle;
  ASSERT_TRUE(Circle(x.view(), f.view()).ok());
  ASSERT_TRUE(internal_nonlinear::DifferenceJacobian(
                  residual, x.view(), f.view(), 0.0, trial.view(),
                  f_trial.view(), j->view(), report, work)
                  .ok());
  const double expected[2][2] = {{4.0, 1.0}, {0.5, 2.0}};
  for (index_t r = 0; r < 2; ++r) {
    for (index_t c = 0; c < 2; ++c) {
      EXPECT_NEAR(j->view()(r, c), expected[r][c], 1e-6) << r << c;
    }
  }
  EXPECT_EQ(report.residual_evaluations, 2);
  EXPECT_EQ(work.residual_evaluations, 2);
  // x is restored after each column.
  EXPECT_TRUE(SameBits(Values(trial.view()), {2.0, 0.5}));
}

TEST(SolveNonlinearNewton, TheDifferenceJacobianReachesTheAnalyticRoot) {
  for (const NewtonGlobalization g :
       {NewtonGlobalization::kNone, NewtonGlobalization::kLineSearch,
        NewtonGlobalization::kTrustRegion}) {
    for (const bool analytic : {true, false}) {
      nonlinear_test::HostVector x = MakeVector({2.0, 0.5});
      NonlinearReport report;
      AlgebraWork work;
      NonlinearNewtonOptions options = With(g);
      options.criteria.absolute_tolerance = 1e-14;
      const Status status =
          analytic ? SolveNonlinearNewton(Circle, CircleJacobian, x.view(),
                                          options, report, work)
                   : SolveNonlinearNewton(Circle, FiniteDifferenceJacobian{},
                                          x.view(), options, report, work);
      ASSERT_TRUE(status.ok()) << status.message();
      EXPECT_LE(RelativeError(Values(x.view()), CircleRoot()), 1e-15);
      // Each finite-difference Jacobian costs two residual evaluations.
      const std::int64_t per_jacobian = analytic ? 0 : 2;
      EXPECT_EQ(report.residual_evaluations,
                1 + report.iterations + report.rejected_steps +
                    (per_jacobian * report.jacobian_evaluations));
      EXPECT_EQ(work.residual_evaluations, report.residual_evaluations);
      EXPECT_EQ(work.jacobian_evaluations, report.jacobian_evaluations);
      EXPECT_EQ(work.linear_solves, report.jacobian_evaluations);
      EXPECT_EQ(work.linear_unknowns, 2 * report.jacobian_evaluations);
      EXPECT_EQ(work.newton_iterations, report.iterations);
      EXPECT_EQ(work.nonlinear_solves, 1);
      EXPECT_EQ(work.failed_nonlinear_solves, 0);
    }
  }
}

TEST(NonlinearNewtonInternals, BacktrackingFactorsDerivedByHand) {
  // lambda_{j+1} = lambda^2 / (rho^2 - 1 + 2 lambda), clipped to
  // [lambda / 10, lambda / 2].
  EXPECT_DOUBLE_EQ(internal_nonlinear::Backtrack(1.0, 2.0), 0.2);  // 1 / 5
  EXPECT_DOUBLE_EQ(internal_nonlinear::Backtrack(1.0, 0.999), 0.5);
  EXPECT_DOUBLE_EQ(internal_nonlinear::Backtrack(1.0, 10.0), 0.1);
  EXPECT_DOUBLE_EQ(internal_nonlinear::Backtrack(
                       1.0, std::numeric_limits<double>::infinity()),
                   0.1);
  EXPECT_DOUBLE_EQ(internal_nonlinear::Backtrack(
                       0.5, std::numeric_limits<double>::quiet_NaN()),
                   0.05);
  // lambda = 0.2, rho = 1.2: 0.04 / 0.84 = 1 / 21, inside [0.02, 0.1].
  EXPECT_DOUBLE_EQ(internal_nonlinear::Backtrack(0.2, 1.2), 1.0 / 21.0);
}

TEST(NonlinearNewtonInternals, DoglegStepsDerivedByHand) {
  // J = diag(1, 2), F = (2, 2): g = J^T F = (2, 4), J g = (2, 8),
  // alpha = 20 / 68 = 5 / 17, s_C = -(10, 20) / 17 with |s_C| = 1.3153,
  // d = -J^-1 F = -(2, 1) with |d| = sqrt 5.
  nonlinear_test::HostVector d = MakeVector({-2.0, -1.0});
  nonlinear_test::HostVector g = MakeVector({2.0, 4.0});
  nonlinear_test::HostVector jg = MakeVector({2.0, 8.0});
  nonlinear_test::HostVector s = MakeVector({0.0, 0.0});
  // Inside: the Newton step.
  EXPECT_TRUE(
      internal_nonlinear::Dogleg(d.view(), g.view(), jg.view(), 3.0, s.view()));
  EXPECT_TRUE(SameBits(Values(s.view()), {-2.0, -1.0}));
  // Delta = 1 < |s_C|: the steepest-descent direction cut at the boundary,
  // -g / |g| = -(1, 2) / sqrt 5.
  EXPECT_FALSE(
      internal_nonlinear::Dogleg(d.view(), g.view(), jg.view(), 1.0, s.view()));
  EXPECT_LE(RelativeError(Values(s.view()),
                          {-1.0 / std::sqrt(5.0), -2.0 / std::sqrt(5.0)}),
            1e-15);
  // Delta = 2: s = s_C + tau (d - s_C) with |s| = 2, d - s_C = (-24, 3) / 17:
  // (10 + 24 tau)^2 + (20 - 3 tau)^2 = 4 * 289, that is
  // 585 tau^2 + 360 tau - 656 = 0, tau = (-360 + sqrt 1664640) / 1170.
  EXPECT_FALSE(
      internal_nonlinear::Dogleg(d.view(), g.view(), jg.view(), 2.0, s.view()));
  const double tau = (-360.0 + std::sqrt(1664640.0)) / 1170.0;
  const std::vector<double> expected = {(-10.0 - (24.0 * tau)) / 17.0,
                                        (-20.0 + (3.0 * tau)) / 17.0};
  EXPECT_LE(RelativeError(Values(s.view()), expected), 1e-14);
  EXPECT_NEAR(std::hypot(s.view()(0), s.view()(1)), 2.0, 1e-14);
}

// F(x) = x^2 from 1 with J = 2x: each full step halves x exactly,
// x_k = 2^-k, F(x_k) = 2^-2k, |x_k - x_{k-1}| = 2^-k.
Status Square(const VectorView& x, const VectorView& f) {
  for (index_t i = 0; i < x.size(); ++i) {
    f(i) = x(i) * x(i);
  }
  return Status::Ok();
}
Status SquareJacobian(const VectorView& x, const MatrixView& j) {
  for (index_t r = 0; r < x.size(); ++r) {
    for (index_t c = 0; c < x.size(); ++c) {
      j(r, c) = r == c ? 2.0 * x(c) : 0.0;
    }
  }
  return Status::Ok();
}

TEST(SolveNonlinearNewton, TheResidualCriteriaStopAtTheFirstIterateBelow) {
  // Absolute: 2^-2k <= 2^-20 first at k = 10; relative to F(x_0) = 1 the
  // same.
  for (const bool relative : {false, true}) {
    nonlinear_test::HostVector x = MakeVector({1.0});
    NonlinearReport report;
    AlgebraWork work;
    NonlinearNewtonOptions options;
    options.criteria.absolute_tolerance = relative ? 0.0 : 0x1p-20;
    options.criteria.relative_tolerance = relative ? 0x1p-20 : 0.0;
    ASSERT_TRUE(SolveNonlinearNewton(Square, SquareJacobian, x.view(), options,
                                     report, work)
                    .ok());
    EXPECT_EQ(report.outcome, NonlinearOutcome::kConvergedResidual);
    EXPECT_EQ(report.iterations, 10);
    EXPECT_EQ(x.view()(0), 0x1p-10);
    EXPECT_EQ(report.threshold, 0x1p-20);
    EXPECT_EQ(report.initial_residual_norm, 1.0);
    EXPECT_EQ(report.residual_norm, 0x1p-20);
    EXPECT_EQ(report.step_norm, 0x1p-10);
  }
}

TEST(SolveNonlinearNewton, TheNormDecidesTheCriterion) {
  // F = (x0^2, x1^2) from (1, 1): F_k = 2^-2k (1, 1), of maximum norm
  // 2^-2k and Euclidean norm 2^-2k sqrt 2. With tau_a = 1.2 * 2^-20 the
  // maximum norm stops at k = 10, the Euclidean one at k = 11.
  for (const NonlinearNorm norm :
       {NonlinearNorm::kMax, NonlinearNorm::kEuclidean}) {
    nonlinear_test::HostVector x = MakeVector({1.0, 1.0});
    NonlinearReport report;
    AlgebraWork work;
    NonlinearNewtonOptions options;
    options.criteria.absolute_tolerance = 1.2 * 0x1p-20;
    options.criteria.norm = norm;
    ASSERT_TRUE(SolveNonlinearNewton(Square, SquareJacobian, x.view(), options,
                                     report, work)
                    .ok());
    const int k = norm == NonlinearNorm::kMax ? 10 : 11;
    EXPECT_EQ(report.iterations, k);
    EXPECT_EQ(x.view()(0), std::ldexp(1.0, -k));
    EXPECT_EQ(report.initial_residual_norm,
              norm == NonlinearNorm::kMax ? 1.0 : std::numbers::sqrt2);
  }
}

TEST(SolveNonlinearNewton, TheStepCriteriaStopAtTheFirstSmallStep) {
  {
    // Absolute: 2^-k <= 2^-10 first at k = 10.
    nonlinear_test::HostVector x = MakeVector({1.0});
    NonlinearReport report;
    AlgebraWork work;
    NonlinearNewtonOptions options;
    options.criteria.absolute_tolerance = 0.0;
    options.criteria.step_absolute_tolerance = 0x1p-10;
    ASSERT_TRUE(SolveNonlinearNewton(Square, SquareJacobian, x.view(), options,
                                     report, work)
                    .ok());
    EXPECT_EQ(report.outcome, NonlinearOutcome::kConvergedStep);
    EXPECT_EQ(report.iterations, 10);
    EXPECT_EQ(x.view()(0), 0x1p-10);
    EXPECT_EQ(report.residual_norm, 0x1p-20);
  }
  {
    // Relative: |x_k - x_{k-1}| = x_k, so sigma_r = 1 stops at k = 1 and
    // sigma_r = 0.99 never stops (the limit, 30, is reached).
    for (const double sigma : {1.0, 0.99}) {
      nonlinear_test::HostVector x = MakeVector({1.0});
      NonlinearReport report;
      AlgebraWork work;
      NonlinearNewtonOptions options;
      options.criteria.absolute_tolerance = 0.0;
      options.criteria.step_relative_tolerance = sigma;
      options.criteria.max_iterations = 30;
      const Status status = SolveNonlinearNewton(
          Square, SquareJacobian, x.view(), options, report, work);
      if (sigma == 1.0) {
        ASSERT_TRUE(status.ok());
        EXPECT_EQ(report.outcome, NonlinearOutcome::kConvergedStep);
        EXPECT_EQ(report.iterations, 1);
        EXPECT_EQ(x.view()(0), 0.5);
      } else {
        EXPECT_EQ(status.code(), ErrorCode::kNumerical);
        EXPECT_EQ(report.outcome, NonlinearOutcome::kIterationLimit);
        EXPECT_EQ(report.iterations, 30);
        EXPECT_EQ(x.view()(0), 0x1p-30);
      }
    }
  }
}

// A wrong Jacobian for F(x) = x - 1 from 3: J = -1 points away from the
// root, so every trial point is rejected. Line search (max_rejections 2):
// lambda = 1 (x = 5, rho = 2), 0.2 (x = 3.4, rho = 1.2), 1/21 (x = 3.095,
// rho = 1.048), the third rejection ends it. Trust region: rho < 0 at
// every trial.
TEST(SolveNonlinearNewton, AWrongDirectionFailsTheLineSearchAndTheRegion) {
  const auto residual = [](const VectorView& v, const VectorView& f) {
    f(0) = v(0) - 1.0;
    return Status::Ok();
  };
  const auto jacobian = [](const VectorView&, const MatrixView& j) {
    j(0, 0) = -1.0;
    return Status::Ok();
  };
  for (const NewtonGlobalization g :
       {NewtonGlobalization::kLineSearch, NewtonGlobalization::kTrustRegion}) {
    nonlinear_test::HostVector x = MakeVector({3.0});
    NonlinearReport report;
    AlgebraWork work;
    NonlinearNewtonOptions options = With(g);
    options.max_rejections = 2;
    EXPECT_EQ(SolveNonlinearNewton(residual, jacobian, x.view(), options,
                                   report, work)
                  .code(),
              ErrorCode::kNumerical);
    EXPECT_EQ(report.outcome, g == NewtonGlobalization::kLineSearch
                                  ? NonlinearOutcome::kLineSearchFailure
                                  : NonlinearOutcome::kTrustRegionFailure);
    EXPECT_EQ(report.rejected_steps, 3);
    EXPECT_EQ(report.residual_evaluations, 4);
    EXPECT_EQ(report.iterations, 0);
    EXPECT_EQ(x.view()(0), 3.0);
    EXPECT_EQ(report.residual_norm, 2.0);
    EXPECT_EQ(work.failed_nonlinear_solves, 1);
  }
}

// A trial point that is not finite is rejected without evaluating the
// residual: F = -1 (constant), J = 1e-308, from 1e308, so the full step
// 1e308 overflows; then lambda = 0.1 and 0.05 give rho = 1 (rejected).
TEST(SolveNonlinearNewton, ATrialPointThatIsNotFiniteIsRejected) {
  std::vector<double> points;
  const auto residual = [&](const VectorView& v, const VectorView& f) {
    points.push_back(v(0));
    f(0) = -1.0;
    return Status::Ok();
  };
  const auto jacobian = [](const VectorView&, const MatrixView& j) {
    j(0, 0) = 1e-308;
    return Status::Ok();
  };
  nonlinear_test::HostVector x = MakeVector({1e308});
  NonlinearReport report;
  AlgebraWork work;
  NonlinearNewtonOptions options = With(NewtonGlobalization::kLineSearch);
  options.max_rejections = 2;
  EXPECT_EQ(
      SolveNonlinearNewton(residual, jacobian, x.view(), options, report, work)
          .code(),
      ErrorCode::kNumerical);
  EXPECT_EQ(report.outcome, NonlinearOutcome::kLineSearchFailure);
  EXPECT_EQ(report.rejected_steps, 3);
  ASSERT_EQ(points.size(), 3U);
  for (const double p : points) {
    EXPECT_TRUE(std::isfinite(p));
  }
  EXPECT_EQ(points[1], 1e308 + (0.1 * 1e308));
  EXPECT_EQ(points[2], 1e308 + (0.05 * 1e308));
  EXPECT_EQ(x.view()(0), 1e308);
}

// F(x) = 1 with the wrong Jacobian 2^100: the step -2^-100 leaves x = 1
// unchanged in every globalisation.
TEST(SolveNonlinearNewton, AStepThatChangesNothingIsStagnation) {
  for (const NewtonGlobalization g :
       {NewtonGlobalization::kNone, NewtonGlobalization::kLineSearch,
        NewtonGlobalization::kTrustRegion}) {
    nonlinear_test::HostVector x = MakeVector({1.0});
    NonlinearReport report;
    AlgebraWork work;
    EXPECT_EQ(SolveNonlinearNewton(
                  [](const VectorView&, const VectorView& f) {
                    f(0) = 1.0;
                    return Status::Ok();
                  },
                  [](const VectorView&, const MatrixView& j) {
                    j(0, 0) = 0x1p100;
                    return Status::Ok();
                  },
                  x.view(), With(g), report, work)
                  .code(),
              ErrorCode::kNumerical);
    EXPECT_EQ(report.outcome, NonlinearOutcome::kStagnation);
    EXPECT_EQ(x.view()(0), 1.0);
    EXPECT_EQ(report.residual_evaluations, 1);
  }
}

TEST(SolveNonlinearNewton, ASingularJacobianIsALinearSolveFailure) {
  // x^2 - 2 at 0: J = 0.
  for (const NewtonGlobalization g :
       {NewtonGlobalization::kNone, NewtonGlobalization::kLineSearch,
        NewtonGlobalization::kTrustRegion}) {
    nonlinear_test::HostVector x = MakeVector({0.0});
    NonlinearReport report;
    AlgebraWork work;
    const Status status = SolveNonlinearNewton(
        [](const VectorView& v, const VectorView& f) {
          f(0) = (v(0) * v(0)) - 2.0;
          return Status::Ok();
        },
        [](const VectorView& v, const MatrixView& j) {
          j(0, 0) = 2.0 * v(0);
          return Status::Ok();
        },
        x.view(), With(g), report, work);
    EXPECT_EQ(status.code(), ErrorCode::kNumerical);
    EXPECT_NE(status.message().find("zero pivot"), std::string_view::npos);
    EXPECT_EQ(report.outcome, NonlinearOutcome::kLinearSolveFailure);
    EXPECT_EQ(x.view()(0), 0.0);
    EXPECT_EQ(work.linear_solves, 1);
  }
}

TEST(SolveNonlinearNewton, AResidualThatIsNotFiniteIsReportedOrRejected) {
  // F = x - 1 for x < 10 and NaN from 10 on, J = 1/11 (wrong): from 0 the
  // full step goes to 11.
  const auto residual = [](const VectorView& v, const VectorView& f) {
    f(0) = v(0) < 10.0 ? v(0) - 1.0 : std::numeric_limits<double>::quiet_NaN();
    return Status::Ok();
  };
  const auto jacobian = [](const VectorView&, const MatrixView& j) {
    j(0, 0) = 1.0 / 11.0;
    return Status::Ok();
  };
  {
    nonlinear_test::HostVector x = MakeVector({0.0});
    NonlinearReport report;
    AlgebraWork work;
    EXPECT_EQ(
        SolveNonlinearNewton(residual, jacobian, x.view(),
                             With(NewtonGlobalization::kNone), report, work)
            .code(),
        ErrorCode::kNumerical);
    EXPECT_EQ(report.outcome, NonlinearOutcome::kNotFinite);
    EXPECT_EQ(x.view()(0), 0.0);
    EXPECT_EQ(report.iterations, 1);
    EXPECT_EQ(report.residual_norm, 1.0);
  }
  for (const NewtonGlobalization g :
       {NewtonGlobalization::kLineSearch, NewtonGlobalization::kTrustRegion}) {
    nonlinear_test::HostVector x = MakeVector({0.0});
    NonlinearReport report;
    AlgebraWork work;
    ASSERT_TRUE(SolveNonlinearNewton(residual, jacobian, x.view(), With(g),
                                     report, work)
                    .ok());
    EXPECT_EQ(report.outcome, NonlinearOutcome::kConvergedResidual);
    EXPECT_NEAR(x.view()(0), 1.0, 1e-12);
    EXPECT_GE(report.rejected_steps, 1);
  }
  {
    // An initial guess that is not finite: nothing is evaluated.
    int calls = 0;
    nonlinear_test::HostVector x =
        MakeVector({std::numeric_limits<double>::infinity()});
    NonlinearReport report;
    AlgebraWork work;
    EXPECT_EQ(SolveNonlinearNewton(
                  [&](const VectorView&, const VectorView&) {
                    ++calls;
                    return Status::Ok();
                  },
                  FiniteDifferenceJacobian{}, x.view(),
                  With(NewtonGlobalization::kLineSearch), report, work)
                  .code(),
              ErrorCode::kNumerical);
    EXPECT_EQ(report.outcome, NonlinearOutcome::kNotFinite);
    EXPECT_EQ(calls, 0);
    EXPECT_TRUE(std::isnan(report.residual_norm));
  }
}

TEST(SolveNonlinearNewton, FailedCallbacksAreReturnedWithTheLastIterate) {
  for (const NewtonGlobalization g :
       {NewtonGlobalization::kNone, NewtonGlobalization::kLineSearch,
        NewtonGlobalization::kTrustRegion}) {
    // x^2 from 1: the residual fails at its third call, after the step to
    // 1/2 was accepted (each of these globalisations takes the full step:
    // rho = 1/4).
    int calls = 0;
    nonlinear_test::HostVector x = MakeVector({1.0});
    NonlinearReport report;
    AlgebraWork work;
    const Status status = SolveNonlinearNewton(
        [&](const VectorView& v, const VectorView& f) {
          if (++calls == 3) {
            return Status(ErrorCode::kProvider, "residual failed");
          }
          return Square(v, f);
        },
        SquareJacobian, x.view(), With(g), report, work);
    EXPECT_EQ(status.code(), ErrorCode::kProvider);
    EXPECT_EQ(status.message(), "residual failed");
    EXPECT_EQ(report.outcome, NonlinearOutcome::kCallbackFailure);
    EXPECT_EQ(x.view()(0), 0.5);
    EXPECT_EQ(report.residual_norm, 0.25);
    // A failing Jacobian.
    nonlinear_test::HostVector y = MakeVector({1.0});
    EXPECT_EQ(SolveNonlinearNewton(
                  Square,
                  [](const VectorView&, const MatrixView&) {
                    return Status(ErrorCode::kConfiguration, "no Jacobian");
                  },
                  y.view(), With(g), report, work)
                  .code(),
              ErrorCode::kConfiguration);
    EXPECT_EQ(report.outcome, NonlinearOutcome::kCallbackFailure);
    EXPECT_EQ(y.view()(0), 1.0);
  }
  // A failing residual inside the difference Jacobian.
  int calls = 0;
  nonlinear_test::HostVector x = MakeVector({1.0});
  NonlinearReport report;
  AlgebraWork work;
  EXPECT_EQ(SolveNonlinearNewton(
                [&](const VectorView& v, const VectorView& f) {
                  if (++calls == 2) {
                    return Status(ErrorCode::kProvider, "difference failed");
                  }
                  return Square(v, f);
                },
                FiniteDifferenceJacobian{}, x.view(),
                With(NewtonGlobalization::kNone), report, work)
                .code(),
            ErrorCode::kProvider);
  EXPECT_EQ(report.outcome, NonlinearOutcome::kCallbackFailure);
  EXPECT_EQ(x.view()(0), 1.0);
}

TEST(SolveNonlinearNewton, ChargesEveryEvaluationSolveAndIteration) {
  // x^2 from 1 to 2^-10 (tau_a = 2^-20), full steps: 11 residuals, 10
  // Jacobians, 10 solves of 1 unknown, 10 iterations.
  nonlinear_test::HostVector x = MakeVector({1.0});
  NonlinearReport report;
  AlgebraWork work;
  NonlinearNewtonOptions options;
  options.criteria.absolute_tolerance = 0x1p-20;
  ASSERT_TRUE(SolveNonlinearNewton(Square, SquareJacobian, x.view(), options,
                                   report, work)
                  .ok());
  AlgebraWork expected;
  expected.residual_evaluations = 11;
  expected.jacobian_evaluations = 10;
  expected.linear_solves = 10;
  expected.linear_unknowns = 10;
  expected.newton_iterations = 10;
  expected.nonlinear_solves = 1;
  EXPECT_TRUE(nonlinear_test::SameWork(work, expected));
  EXPECT_EQ(report.residual_evaluations, 11);
  EXPECT_EQ(report.jacobian_evaluations, 10);
  // The same with the difference Jacobian: 10 more residual evaluations.
  nonlinear_test::HostVector y = MakeVector({1.0});
  AlgebraWork fd_work;
  ASSERT_TRUE(SolveNonlinearNewton(Square, FiniteDifferenceJacobian{}, y.view(),
                                   options, report, fd_work)
                  .ok());
  EXPECT_EQ(fd_work.residual_evaluations,
            1 + (2 * fd_work.jacobian_evaluations));
}

// Scaled circle: F(x) = ((x0/s)^2 + (x1/s)^2 - 4, (x0/s)(x1/s) - 1), root
// s times that of the circle. With the difference Jacobian (h_j scales
// with |x_j|) and the relative criterion every operation of the solver
// scales by the power of two s exactly, so the result at s = 2^-400 and
// 2^400 is s times the result at s = 1, bit for bit, with the same counts.
TEST(SolveNonlinearNewton, ResultsScaleExactlyWithTheUnknown) {
  for (const NewtonGlobalization g :
       {NewtonGlobalization::kNone, NewtonGlobalization::kLineSearch,
        NewtonGlobalization::kTrustRegion}) {
    std::vector<double> unit;
    NonlinearReport unit_report;
    for (const double s : {1.0, 0x1p-400, 0x1p400}) {
      const auto residual = [s](const VectorView& v, const VectorView& f) {
        const double a = v(0) / s;
        const double b = v(1) / s;
        f(0) = (a * a) + (b * b) - 4.0;
        f(1) = (a * b) - 1.0;
        return Status::Ok();
      };
      nonlinear_test::HostVector x = MakeVector({3.0 * s, 0.25 * s});
      NonlinearReport report;
      AlgebraWork work;
      NonlinearNewtonOptions options = With(g);
      options.criteria.absolute_tolerance = 0.0;
      options.criteria.relative_tolerance = 1e-14;
      options.criteria.step_relative_tolerance = 0x1p-50;
      ASSERT_TRUE(SolveNonlinearNewton(residual, FiniteDifferenceJacobian{},
                                       x.view(), options, report, work)
                      .ok());
      std::vector<double> scaled = Values(x.view());
      for (double& e : scaled) {
        e /= s;
      }
      if (s == 1.0) {
        unit = scaled;
        unit_report = report;
        EXPECT_LE(RelativeError(unit, CircleRoot()), 1e-14);
      } else {
        EXPECT_TRUE(SameBits(scaled, unit));
        EXPECT_EQ(report.iterations, unit_report.iterations);
        EXPECT_EQ(report.residual_evaluations,
                  unit_report.residual_evaluations);
        EXPECT_EQ(report.rejected_steps, unit_report.rejected_steps);
        EXPECT_EQ(report.outcome, unit_report.outcome);
        EXPECT_TRUE(SameBits(report.residual_norm, unit_report.residual_norm));
      }
    }
  }
}

}  // namespace
}  // namespace imce
