// SPDX-License-Identifier: Apache-2.0
// Stability predicates and perturbation factors (CTX-K-TIME-ODE A2). On
// u' = -u/eps one step multiplies a perturbation by 1 - r (forward Euler),
// 1/(1 + r) (backward Euler) or 1 - r + r^2/2 (Heun), r = dt/eps
// (docs/mathematics/benchmarks.md, section A); the expected factors are
// these formulas, evaluated here, and the steps are run on states that
// differ by a perturbation. Forward Euler and Heun are refused outside
// r < 2, by a single step and by a uniform integration, before anything
// is evaluated or charged, with the state unchanged.
#include <cmath>
#include <cstdint>
#include <limits>

#include "gtest/gtest.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/linalg/blas1.h"
#include "imce/kernels/time/integrate.h"
#include "imce/kernels/time/method.h"
#include "imce/kernels/time/step.h"
#include "time_test_support.h"

namespace imce {
namespace {

using time_test::ExpectedFactor;
using time_test::ExpectedStable;
using time_test::MakeVector;
using time_test::NoJacobian;
using time_test::ProblemA;
using time_test::Relaxation;

TEST(OdeMethod, Traits) {
  EXPECT_EQ(DescribeOdeMethod(OdeMethod::kForwardEuler).id, "forward_euler");
  EXPECT_EQ(DescribeOdeMethod(OdeMethod::kForwardEuler).order, 1);
  EXPECT_TRUE(DescribeOdeMethod(OdeMethod::kForwardEuler).is_explicit);
  EXPECT_EQ(DescribeOdeMethod(OdeMethod::kForwardEuler).embedded_order, 0);
  EXPECT_EQ(DescribeOdeMethod(OdeMethod::kBackwardEuler).id, "backward_euler");
  EXPECT_EQ(DescribeOdeMethod(OdeMethod::kBackwardEuler).order, 1);
  EXPECT_FALSE(DescribeOdeMethod(OdeMethod::kBackwardEuler).is_explicit);
  EXPECT_EQ(DescribeOdeMethod(OdeMethod::kHeunEuler21).id, "heun_euler_21");
  EXPECT_EQ(DescribeOdeMethod(OdeMethod::kHeunEuler21).order, 2);
  EXPECT_TRUE(DescribeOdeMethod(OdeMethod::kHeunEuler21).is_explicit);
  EXPECT_EQ(DescribeOdeMethod(OdeMethod::kHeunEuler21).embedded_order, 1);
}

TEST(OdeMethod, StabilityPredicate) {
  for (const double eps : {1.0, 0.1, 0.01, 0.001, 3.0e-7}) {
    const double limit = 2.0 * eps;
    const double below = std::nextafter(limit, 0.0);
    for (const OdeMethod method :
         {OdeMethod::kForwardEuler, OdeMethod::kHeunEuler21}) {
      EXPECT_TRUE(IsStableStep(method, below, eps)) << eps;
      EXPECT_TRUE(IsStableStep(method, eps, eps)) << eps;
      EXPECT_FALSE(IsStableStep(method, limit, eps)) << eps;
      EXPECT_FALSE(IsStableStep(method, 100.0 * eps, eps)) << eps;
    }
    EXPECT_TRUE(IsStableStep(OdeMethod::kBackwardEuler, limit, eps));
    EXPECT_TRUE(IsStableStep(OdeMethod::kBackwardEuler, 1.0e6 * eps, eps));
    EXPECT_EQ(LargestStableExplicitStep(eps), below);
  }
  const double inf = std::numeric_limits<double>::infinity();
  const double nan = std::numeric_limits<double>::quiet_NaN();
  // No decaying mode: every finite step is stable; also for an eps whose
  // double overflows.
  EXPECT_TRUE(IsStableStep(OdeMethod::kForwardEuler, 1.0e300, inf));
  EXPECT_TRUE(IsStableStep(OdeMethod::kForwardEuler, 1.0e300, 1.0e308));
  EXPECT_EQ(LargestStableExplicitStep(inf), inf);
  // Outside the domain.
  for (const OdeMethod method :
       {OdeMethod::kForwardEuler, OdeMethod::kBackwardEuler,
        OdeMethod::kHeunEuler21}) {
    EXPECT_FALSE(IsStableStep(method, 0.0, 1.0));
    EXPECT_FALSE(IsStableStep(method, -0.1, 1.0));
    EXPECT_FALSE(IsStableStep(method, inf, 1.0));
    EXPECT_FALSE(IsStableStep(method, nan, 1.0));
    EXPECT_FALSE(IsStableStep(method, 0.1, 0.0));
    EXPECT_FALSE(IsStableStep(method, 0.1, -1.0));
    EXPECT_FALSE(IsStableStep(method, 0.1, nan));
  }
}

TEST(OdeMethod, ValuesThatNameNoMethod) {
  const OdeMethod unknown = time_test::NoMethod();
  EXPECT_TRUE(IsOdeMethod(OdeMethod::kForwardEuler));
  EXPECT_TRUE(IsOdeMethod(OdeMethod::kBackwardEuler));
  EXPECT_TRUE(IsOdeMethod(OdeMethod::kHeunEuler21));
  EXPECT_FALSE(IsOdeMethod(unknown));
  EXPECT_FALSE(IsStableStep(unknown, 0.1, 1.0));
  EXPECT_TRUE(std::isnan(AmplificationFactor(unknown, 0.5)));
  EXPECT_EQ(DescribeOdeMethod(unknown).order, 0);
}

TEST(OdeMethod, AmplificationFactors) {
  for (const double r : {0.0, 0.25, 1.0, 1.5, 2.0, 3.0, 100.0}) {
    EXPECT_EQ(AmplificationFactor(OdeMethod::kForwardEuler, r), 1.0 - r);
    EXPECT_EQ(AmplificationFactor(OdeMethod::kBackwardEuler, r),
              1.0 / (1.0 + r));
    EXPECT_EQ(AmplificationFactor(OdeMethod::kHeunEuler21, r),
              1.0 - r + (0.5 * r * r));
  }
  EXPECT_TRUE(std::isnan(AmplificationFactor(OdeMethod::kForwardEuler, -1.0)));
  EXPECT_TRUE(std::isnan(AmplificationFactor(
      OdeMethod::kBackwardEuler, std::numeric_limits<double>::quiet_NaN())));
  // |R| < 1 exactly on 0 < r < 2 for the explicit methods.
  for (const double r : {0.5, 1.0, 1.99}) {
    EXPECT_LT(std::fabs(AmplificationFactor(OdeMethod::kForwardEuler, r)), 1.0);
    EXPECT_LT(std::fabs(AmplificationFactor(OdeMethod::kHeunEuler21, r)), 1.0);
  }
  for (const double r : {2.0, 2.5}) {
    EXPECT_GE(std::fabs(AmplificationFactor(OdeMethod::kForwardEuler, r)), 1.0);
    EXPECT_GE(std::fabs(AmplificationFactor(OdeMethod::kHeunEuler21, r)), 1.0);
  }
}

// One step from u and from u + delta on u' = -u/eps: the perturbation
// is multiplied by the factor. The step is linear in u, so the ratio is
// the factor up to rounding of the states (relative 1e-12 of the factor's
// scale, with |u| <= 2 and |delta| = 1e-3).
TEST(OdeMethod, PerturbationFactorsAreReproduced) {
  for (const double eps : {1.0, 0.1, 0.001}) {
    for (const double r : {0.1, 0.5, 1.0, 1.9, 2.5, 10.0, 1000.0}) {
      for (const OdeMethod method :
           {OdeMethod::kForwardEuler, OdeMethod::kBackwardEuler,
            OdeMethod::kHeunEuler21}) {
        const double step = r * eps;
        OdeStepOptions options;
        options.relaxation_time = eps;
        Result<TimeWorkspace> workspace = CreateTimeWorkspace(2, 50);
        ASSERT_TRUE(workspace.ok());
        const double delta = 1.0e-3;
        const time_test::HostVector u = MakeVector({1.25, 1.25 + delta});
        TimeWork work;
        const Relaxation relaxation{eps};
        const Status status =
            StepOde(method, relaxation.Rhs(), relaxation.Jacobian(), 0.0, step,
                    u.view(), options, *workspace, nullptr, work);
        if (!ExpectedStable(method, step, eps)) {
          EXPECT_EQ(status.code(), ErrorCode::kInvalidArgument);
          continue;
        }
        ASSERT_TRUE(status.ok()) << status.message();
        const double factor = ExpectedFactor(method, r);
        const double scale = std::fmax(1.0, std::fabs(factor));
        EXPECT_NEAR((u.view()(1) - u.view()(0)) / delta, factor,
                    1.0e-11 * scale)
            << DescribeOdeMethod(method).id << " r=" << r << " eps=" << eps;
        EXPECT_NEAR(u.view()(0), 1.25 * factor, 1.0e-14 * 1.25 * scale);
      }
    }
  }
}

// Outside r < 2 forward Euler and Heun are refused by a step and by a
// uniform integration (the coarse steps of A that the frozen references
// list as unstable), with nothing evaluated or charged and the state
// unchanged; backward Euler takes the same steps.
TEST(OdeMethod, ExplicitStepsAreRefusedOutsideThePredicate) {
  for (const double eps : {0.1, 0.01, 0.001}) {
    const ProblemA problem{eps};
    OdeStepOptions options;
    options.relaxation_time = eps;
    Result<TimeWorkspace> workspace = CreateTimeWorkspace(1, 50);
    ASSERT_TRUE(workspace.ok());
    for (const std::int64_t n : {std::int64_t{1}, std::int64_t{10},
                                 std::int64_t{20}, std::int64_t{40}}) {
      const double step = 1.0 / static_cast<double>(n);
      for (const OdeMethod method :
           {OdeMethod::kForwardEuler, OdeMethod::kHeunEuler21}) {
        const time_test::HostVector u = MakeVector({2.0});
        TimeWork work;
        int calls = 0;
        const auto counted = [&](double t, const VectorView& v,
                                 const VectorView& f) noexcept {
          ++calls;
          return problem.Rhs()(t, v, f);
        };
        const Status stepped =
            StepOde(method, counted, NoJacobian(), 0.0, step, u.view(), options,
                    *workspace, nullptr, work);
        const Status integrated =
            IntegrateUniform(method, counted, NoJacobian(), 0.0, 1.0, n,
                             u.view(), options, *workspace, nullptr, work);
        if (step < 2.0 * eps) {
          EXPECT_TRUE(stepped.ok());
          continue;
        }
        EXPECT_EQ(stepped.code(), ErrorCode::kInvalidArgument);
        EXPECT_EQ(integrated.code(), ErrorCode::kInvalidArgument);
        EXPECT_EQ(calls, 0);
        EXPECT_EQ(u.view()(0), 2.0);
        EXPECT_EQ(work.rhs_evaluations, 0);
        EXPECT_EQ(work.steps, 0);
        EXPECT_EQ(work.failed_steps, 0);
      }
      const time_test::HostVector u = MakeVector({2.0});
      TimeWork work;
      EXPECT_TRUE(IntegrateUniform(OdeMethod::kBackwardEuler, problem.Rhs(),
                                   problem.Jacobian(), 0.0, 1.0, n, u.view(),
                                   options, *workspace, nullptr, work)
                      .ok());
      EXPECT_EQ(work.steps, n);
    }
    // r = 2 exactly is refused; the largest step below it is taken.
    const time_test::HostVector u = MakeVector({2.0});
    TimeWork work;
    EXPECT_EQ(
        StepOde(OdeMethod::kForwardEuler, problem.Rhs(), NoJacobian(), 0.0,
                2.0 * eps, u.view(), options, *workspace, nullptr, work)
            .code(),
        ErrorCode::kInvalidArgument);
    EXPECT_TRUE(StepOde(OdeMethod::kForwardEuler, problem.Rhs(), NoJacobian(),
                        0.0, LargestStableExplicitStep(eps), u.view(), options,
                        *workspace, nullptr, work)
                    .ok());
  }
}

}  // namespace
}  // namespace imce
