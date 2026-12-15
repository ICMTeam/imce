// SPDX-License-Identifier: Apache-2.0
// Local step control of Heun-Euler 2(1) (CTX-K-TIME-ODE A3). The decisions
// of IntegrateHeunEulerLocal() are replayed here from single steps
// (StepOde()) and the formulas of AcceptLocalStep() and
// ProposeLocalStep(): every accept, reject and next step follows from the
// embedded difference alone. The steps stay inside the stability
// predicate and the last one ends exactly at t1. The report carries no
// error of the solution (E5), and the indicator bounds none: with every
// accepted indicator at most the tolerance, the global error of a
// growing problem ends far above it.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <type_traits>
#include <utility>
#include <vector>

#include "gtest/gtest.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas1.h"
#include "imce/kernels/time/integrate.h"
#include "imce/kernels/time/method.h"
#include "imce/kernels/time/step.h"
#include "time_test_support.h"

namespace imce {
namespace {

using time_test::MakeVector;
using time_test::NoJacobian;
using time_test::ProblemA;
using time_test::Relaxation;

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kNan = std::numeric_limits<double>::quiet_NaN();

TimeWorkspace Workspace(extent_t n) {
  Result<TimeWorkspace> made = CreateTimeWorkspace(n, 50);
  EXPECT_TRUE(made.ok());
  return std::move(made).value();
}

OdeStepOptions Options(double eps) {
  OdeStepOptions options;
  options.relaxation_time = eps;
  return options;
}

LocalStepControl Control(double tolerance, double initial_step) {
  LocalStepControl control;
  control.tolerance = tolerance;
  control.initial_step = initial_step;
  return control;
}

// The report is what local control did, and nothing else: three fields.
static_assert(std::is_aggregate_v<LocalStepReport>);
static_assert(sizeof(LocalStepReport) ==
              (2 * sizeof(std::int64_t)) + sizeof(double));

TEST(LocalStepControl, AcceptsAtMostTheTolerance) {
  const LocalStepControl control = Control(1.0e-6, 0.1);
  EXPECT_TRUE(AcceptLocalStep(0.0, control));
  EXPECT_TRUE(AcceptLocalStep(1.0e-6, control));
  EXPECT_FALSE(AcceptLocalStep(std::nextafter(1.0e-6, 1.0), control));
  EXPECT_FALSE(AcceptLocalStep(kNan, control));
  EXPECT_FALSE(AcceptLocalStep(kInf, control));
}

TEST(LocalStepControl, ProposesTheStatedStep) {
  const LocalStepControl control = Control(1.0e-6, 0.1);
  // Inside the clamp: 0.9 sqrt(tol/eta).
  EXPECT_DOUBLE_EQ(ProposeLocalStep(0.1, 4.0e-6, control),
                   0.1 * 0.9 * std::sqrt(0.25));
  EXPECT_DOUBLE_EQ(ProposeLocalStep(0.1, 1.0e-6, control), 0.1 * 0.9);
  EXPECT_DOUBLE_EQ(ProposeLocalStep(0.1, 1.0e-7, control),
                   0.1 * 0.9 * std::sqrt(10.0));
  // Clamped.
  EXPECT_DOUBLE_EQ(ProposeLocalStep(0.1, 1.0e-12, control), 0.1 * 5.0);
  EXPECT_DOUBLE_EQ(ProposeLocalStep(0.1, 1.0, control), 0.1 * 0.2);
  EXPECT_DOUBLE_EQ(ProposeLocalStep(0.1, kInf, control), 0.1 * 0.2);
  // No difference grows by the largest factor; NaN shrinks by the least.
  EXPECT_DOUBLE_EQ(ProposeLocalStep(0.1, 0.0, control), 0.1 * 5.0);
  EXPECT_DOUBLE_EQ(ProposeLocalStep(0.1, kNan, control), 0.1 * 0.2);
}

// IntegrateHeunEulerLocal() replayed from StepOde() and the two formulas.
struct Replay {
  std::int64_t accepted = 0;
  std::int64_t rejected = 0;
  double last_step = kNan;
  double u = kNan;
  std::vector<double> accepted_steps;
};

template <typename Rhs>
Replay ReplayControl(const Rhs& rhs, double t0, double t1, double u0,
                     const LocalStepControl& control, double eps) {
  TimeWorkspace workspace = Workspace(1);
  Replay replay;
  double t = t0;
  double u = u0;
  double step = std::min(control.initial_step, LargestStableExplicitStep(eps));
  for (std::int64_t attempt = 0; attempt < control.max_attempts; ++attempt) {
    const bool last = !(step < t1 - t);
    if (last) {
      step = t1 - t;
    }
    time_test::HostVector trial = MakeVector({u});
    TimeWork work;
    double indicator = kNan;
    EXPECT_TRUE(StepOde(OdeMethod::kHeunEuler21, rhs, NoJacobian(), t, step,
                        trial.view(), Options(eps), workspace, &indicator, work)
                    .ok());
    if (AcceptLocalStep(indicator, control)) {
      u = trial.view()(0);
      ++replay.accepted;
      replay.last_step = step;
      replay.accepted_steps.push_back(step);
      if (last) {
        replay.u = u;
        return replay;
      }
      t += step;
    } else {
      ++replay.rejected;
    }
    step = std::min(ProposeLocalStep(step, indicator, control),
                    LargestStableExplicitStep(eps));
  }
  ADD_FAILURE() << "the replay did not reach t1";
  return replay;
}

TEST(IntegrateHeunEulerLocal, DecisionsFollowTheIndicator) {
  TimeWorkspace workspace = Workspace(1);
  int checked = 0;
  for (const double eps : {1.0, 0.1, 0.01}) {
    for (const double tolerance : {1.0e-3, 1.0e-6, 1.0e-9}) {
      // A large first step: control must reject before it accepts.
      const LocalStepControl control = Control(tolerance, 1.0);
      const ProblemA a{eps};
      time_test::HostVector u = MakeVector({2.0});
      LocalStepReport report;
      TimeWork work;
      ASSERT_TRUE(IntegrateHeunEulerLocal(a.Rhs(), 0.0, 1.0, u.view(), control,
                                          Options(eps), workspace, report, work)
                      .ok())
          << eps << " " << tolerance;
      const Replay replay = ReplayControl(a.Rhs(), 0.0, 1.0, 2.0, control, eps);
      EXPECT_EQ(report.accepted_steps, replay.accepted);
      EXPECT_EQ(report.rejected_steps, replay.rejected);
      EXPECT_EQ(report.last_step, replay.last_step);
      EXPECT_EQ(u.view()(0), replay.u);
      EXPECT_EQ(work.steps, report.accepted_steps);
      EXPECT_EQ(work.rejected_steps, report.rejected_steps);
      EXPECT_EQ(work.failed_steps, 0);
      EXPECT_EQ(work.rhs_evaluations,
                2 * (report.accepted_steps + report.rejected_steps));
      EXPECT_EQ(work.jacobian_evaluations, 0);
      EXPECT_GE(report.rejected_steps, 1) << eps << " " << tolerance;
      ++checked;
    }
  }
  EXPECT_EQ(checked, 9);
}

TEST(IntegrateHeunEulerLocal, StepsStayStableAndEndAtT1) {
  // A tolerance no indicator reaches: only the stability limit and the
  // interval bound the steps.
  const double eps = 1.0e-3;
  const double t0 = 0.25;
  const double t1 = 1.0;
  const LocalStepControl control = Control(1.0e300, 10.0);
  const Relaxation relaxation{eps};
  const Replay replay =
      ReplayControl(relaxation.Rhs(), t0, t1, 1.0, control, eps);
  const double largest = LargestStableExplicitStep(eps);
  ASSERT_FALSE(replay.accepted_steps.empty());
  for (std::size_t i = 0; i + 1 < replay.accepted_steps.size(); ++i) {
    EXPECT_EQ(replay.accepted_steps[i], largest) << i;
  }
  EXPECT_LE(replay.accepted_steps.back(), largest);
  EXPECT_EQ(replay.rejected, 0);

  TimeWorkspace workspace = Workspace(1);
  time_test::HostVector u = MakeVector({1.0});
  LocalStepReport report;
  TimeWork work;
  double last_time = kNan;
  const auto rhs = [&](double t, const VectorView& v, const VectorView& f) {
    last_time = t;
    f(0) = -v(0) / eps;
    return Status::Ok();
  };
  ASSERT_TRUE(IntegrateHeunEulerLocal(rhs, t0, t1, u.view(), control,
                                      Options(eps), workspace, report, work)
                  .ok());
  // The last stage is evaluated at t + dt = t1 exactly.
  EXPECT_EQ(last_time, t1);
  EXPECT_EQ(report.accepted_steps, replay.accepted);
  EXPECT_EQ(report.last_step, replay.last_step);
  EXPECT_EQ(u.view()(0), replay.u);
  double covered = 0.0;
  for (const double step : replay.accepted_steps) {
    covered += step;
  }
  EXPECT_NEAR(covered, t1 - t0, 1.0e-12);
  // r just below 2: the Heun factor is just below 1 in magnitude.
  EXPECT_LE(std::fabs(u.view()(0)), 1.0);
}

TEST(IntegrateHeunEulerLocal, TheIndicatorIsNotTheGlobalError) {
  // The indicator compares the embedded first-order solution with the
  // delivered one, step by step; it bounds no error of the delivered
  // solution. On u' = u over [0, 5] every accepted step has an indicator
  // at most the tolerance, yet the global error, propagated and grown by
  // the problem, ends far above it.
  TimeWorkspace workspace = Workspace(1);
  const auto growth = [](double, const VectorView& v, const VectorView& f) {
    f(0) = v(0);
    return Status::Ok();
  };
  for (const double tolerance : {1.0e-4, 1.0e-6}) {
    const LocalStepControl control = Control(tolerance, 0.01);
    time_test::HostVector u = MakeVector({1.0});
    LocalStepReport report;
    TimeWork work;
    ASSERT_TRUE(IntegrateHeunEulerLocal(growth, 0.0, 5.0, u.view(), control,
                                        Options(kInf), workspace, report, work)
                    .ok());
    const double global = std::fabs(u.view()(0) - std::exp(5.0));
    std::printf(
        "u' = u, tolerance %.1e: %lld accepted, %lld rejected, "
        "global error %.3e\n",
        tolerance, static_cast<long long>(report.accepted_steps),
        static_cast<long long>(report.rejected_steps), global);
    EXPECT_GT(global, 10.0 * tolerance) << tolerance;
  }
}

TEST(IntegrateHeunEulerLocal, RefusesAndFailsAtomically) {
  TimeWorkspace workspace = Workspace(1);
  const Relaxation relaxation{1.0};
  const LocalStepControl good = Control(1.0e-6, 0.1);
  std::vector<LocalStepControl> bad(10, good);
  bad[0].tolerance = 0.0;
  bad[1].tolerance = kNan;
  bad[2].tolerance = kInf;
  bad[3].initial_step = 0.0;
  bad[4].initial_step = kInf;
  bad[5].safety = 1.5;
  bad[6].min_factor = 0.0;
  bad[7].min_factor = 1.5;
  bad[8].max_factor = 0.5;
  bad[9].max_attempts = 0;
  for (std::size_t i = 0; i < bad.size(); ++i) {
    time_test::HostVector u = MakeVector({3.0});
    LocalStepReport report;
    report.accepted_steps = 17;
    TimeWork work;
    EXPECT_EQ(
        IntegrateHeunEulerLocal(relaxation.Rhs(), 0.0, 1.0, u.view(), bad[i],
                                Options(1.0), workspace, report, work)
            .code(),
        ErrorCode::kInvalidArgument)
        << i;
    EXPECT_EQ(u.view()(0), 3.0) << i;
    EXPECT_EQ(report.accepted_steps, 17) << i;
    EXPECT_EQ(work.rhs_evaluations, 0) << i;
  }
  time_test::HostVector u = MakeVector({3.0});
  LocalStepReport report;
  TimeWork work;
  EXPECT_EQ(IntegrateHeunEulerLocal(relaxation.Rhs(), 1.0, 1.0, u.view(), good,
                                    Options(1.0), workspace, report, work)
                .code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(IntegrateHeunEulerLocal(relaxation.Rhs(), 0.0, 1.0, u.view(), good,
                                    Options(kNan), workspace, report, work)
                .code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(work.rhs_evaluations, 0);
  // Attempts run out before t1: kNumerical, u unchanged.
  LocalStepControl few = good;
  few.max_attempts = 3;
  work = TimeWork();
  EXPECT_EQ(IntegrateHeunEulerLocal(relaxation.Rhs(), 0.0, 1.0, u.view(), few,
                                    Options(1.0), workspace, report, work)
                .code(),
            ErrorCode::kNumerical);
  EXPECT_EQ(u.view()(0), 3.0);
  EXPECT_EQ(work.rhs_evaluations, 6);
  // A refused evaluation: its status, u unchanged, the step counted failed.
  int calls = 0;
  const auto failing = [&](double, const VectorView& v, const VectorView& f) {
    if (++calls == 5) {
      return Status(ErrorCode::kNumerical, "scripted failure");
    }
    f(0) = -v(0);
    return Status::Ok();
  };
  work = TimeWork();
  EXPECT_EQ(IntegrateHeunEulerLocal(failing, 0.0, 1.0, u.view(), good,
                                    Options(1.0), workspace, report, work)
                .code(),
            ErrorCode::kNumerical);
  EXPECT_EQ(u.view()(0), 3.0);
  EXPECT_EQ(work.failed_steps, 1);
  EXPECT_EQ(work.steps + work.rejected_steps, 2);
}

}  // namespace
}  // namespace imce
