// SPDX-License-Identifier: Apache-2.0
// Local step control of Heun-Euler 2(1) (CTX-K-TIME-ODE A3). The control
// is replayed here from its documented definition alone, written in this
// file without calling kernels.time (Heun's stages, the embedded
// difference, accept when it is at most the tolerance, the next step
// dt min(5, max(0.2, 0.9 (tol/eta)^(1/2))) under the stability limit
// below 2 eps, the last step ending at t1): every evaluation of f that
// IntegrateHeunEulerLocal() makes, its time and state, and every accept
// and reject agree bit for bit, so the decisions follow from the embedded
// difference alone. The steps stay inside the stability predicate and the
// last one ends exactly at t1, also where t + dt only rounds to t1. The report
// carries no error of the solution (E5), and the indicator bounds none: with
// every accepted indicator at most the tolerance, the global error of a growing
// problem ends far above it.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <type_traits>
#include <utility>
#include <vector>

#include "gtest/gtest.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas1.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/time/integrate.h"
#include "imce/kernels/time/step.h"
#include "time_test_support.h"

namespace imce {
namespace {

using time_test::MakeVector;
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

// One evaluation of f: its time and its (scalar) state.
struct Call {
  double t = 0.0;
  double u = 0.0;
};

// What the replay of local control does.
struct Replay {
  bool reached = false;
  std::int64_t accepted = 0;
  std::int64_t rejected = 0;
  double last_step = kNan;
  double u = kNan;
  double largest_accepted_indicator = 0.0;
  std::vector<double> accepted_steps;
  std::vector<Call> calls;
};

// The largest step below 2 eps, written here: the stability limit.
double StableLimit(double eps) {
  const double limit = 2.0 * eps;
  return std::isinf(limit) ? limit : std::nextafter(limit, 0.0);
}

// Local control of Heun-Euler 2(1) on a scalar u' = f(t, u), from its
// documented definition, with the default safety 0.9 and factors 0.2, 5.
template <typename F>
Replay ReplayControl(const F& f, double t0, double t1, double u0,
                     double tolerance, double initial_step, double eps) {
  Replay replay;
  const double largest = StableLimit(eps);
  double t = t0;
  double u = u0;
  double step = std::min(initial_step, largest);
  for (int attempt = 0; attempt < 100000; ++attempt) {
    const bool last = !(t + step < t1);
    if (last) {
      step = std::min(t1 - t, largest);
    } else if (!(t + step > t)) {
      return replay;
    }
    const double t_next = last ? t1 : t + step;
    const double k1 = f(t, u);
    replay.calls.push_back({t, u});
    const double predictor = u + (step * k1);
    const double k2 = f(t_next, predictor);
    replay.calls.push_back({t_next, predictor});
    const double heun = u + ((0.5 * step) * (k1 + k2));
    const double indicator = std::fabs(heun - predictor);
    if (indicator <= tolerance) {
      ++replay.accepted;
      replay.largest_accepted_indicator =
          std::fmax(replay.largest_accepted_indicator, indicator);
      replay.last_step = step;
      replay.accepted_steps.push_back(step);
      u = heun;
      t = t_next;
      if (last) {
        replay.reached = true;
        replay.u = u;
        return replay;
      }
    } else {
      ++replay.rejected;
    }
    double factor = 0.2;
    if (indicator == 0.0) {
      factor = 5.0;
    } else if (indicator > 0.0) {
      factor = std::clamp(0.9 * std::sqrt(tolerance / indicator), 0.2, 5.0);
    }
    step = std::min(step * factor, largest);
  }
  return replay;
}

// IntegrateHeunEulerLocal() on a scalar f, with every evaluation recorded.
struct ControlRun {
  Status status;
  LocalStepReport report;
  TimeWork work;
  double u = kNan;
  std::vector<Call> calls;
};

template <typename F>
ControlRun RunControl(const F& f, double t0, double t1, double u0,
                      const LocalStepControl& control, double eps) {
  Result<TimeWorkspace> workspace = CreateTimeWorkspace(1, 50);
  EXPECT_TRUE(workspace.ok());
  const time_test::HostVector u = MakeVector({u0});
  ControlRun run;
  const auto rhs = [&](double t, const VectorView& v, const VectorView& out) {
    run.calls.push_back({t, v(0)});
    out(0) = f(t, v(0));
    return Status::Ok();
  };
  run.status =
      IntegrateHeunEulerLocal(rhs, t0, t1, u.view(), control, Options(eps),
                              *workspace, run.report, run.work);
  run.u = u.view()(0);
  return run;
}

// The run and the replay agree bit for bit.
void ExpectSame(const ControlRun& run, const Replay& replay, const char* what) {
  ASSERT_TRUE(run.status.ok()) << what << ": " << run.status.message();
  ASSERT_TRUE(replay.reached) << what;
  ASSERT_EQ(run.calls.size(), replay.calls.size()) << what;
  for (std::size_t i = 0; i < run.calls.size(); ++i) {
    EXPECT_EQ(run.calls[i].t, replay.calls[i].t) << what << " call " << i;
    EXPECT_EQ(run.calls[i].u, replay.calls[i].u) << what << " call " << i;
  }
  EXPECT_EQ(run.report.accepted_steps, replay.accepted) << what;
  EXPECT_EQ(run.report.rejected_steps, replay.rejected) << what;
  EXPECT_EQ(run.report.last_step, replay.last_step) << what;
  EXPECT_EQ(run.u, replay.u) << what;
  EXPECT_EQ(run.work.steps, replay.accepted) << what;
  EXPECT_EQ(run.work.rejected_steps, replay.rejected) << what;
  EXPECT_EQ(run.work.failed_steps, 0) << what;
  EXPECT_EQ(run.work.rhs_evaluations, 2 * (replay.accepted + replay.rejected))
      << what;
  EXPECT_EQ(run.work.jacobian_evaluations, 0) << what;
}

// Problem A's right-hand side on a scalar, as time_test_support.h writes it.
auto ScalarA(double eps) {
  return [eps](double t, double u) {
    return (-(u - std::cos(t)) / eps) - std::sin(t);
  };
}

TEST(IntegrateHeunEulerLocal, DecisionsFollowTheIndicator) {
  int checked = 0;
  for (const double eps : {1.0, 0.1, 0.01}) {
    for (const double tolerance : {1.0e-3, 1.0e-6, 1.0e-9}) {
      // A large first step: control must reject before it accepts.
      const ControlRun run =
          RunControl(ScalarA(eps), 0.0, 1.0, 2.0, Control(tolerance, 1.0), eps);
      const Replay replay =
          ReplayControl(ScalarA(eps), 0.0, 1.0, 2.0, tolerance, 1.0, eps);
      ExpectSame(run, replay, "problem A");
      EXPECT_GE(replay.rejected, 1) << eps << " " << tolerance;
      EXPECT_LE(replay.largest_accepted_indicator, tolerance);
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
  const auto relaxation = [eps](double, double u) { return -u / eps; };
  const ControlRun run =
      RunControl(relaxation, t0, t1, 1.0, Control(1.0e300, 10.0), eps);
  const Replay replay =
      ReplayControl(relaxation, t0, t1, 1.0, 1.0e300, 10.0, eps);
  ExpectSame(run, replay, "relaxation");
  // The largest double below 2 eps = 0.002.
  const double largest = std::nextafter(0.002, 0.0);
  ASSERT_FALSE(replay.accepted_steps.empty());
  for (std::size_t i = 0; i + 1 < replay.accepted_steps.size(); ++i) {
    EXPECT_EQ(replay.accepted_steps[i], largest) << i;
  }
  EXPECT_LE(replay.accepted_steps.back(), largest);
  EXPECT_EQ(replay.rejected, 0);
  double covered = 0.0;
  for (const double step : replay.accepted_steps) {
    covered += step;
  }
  // 375 steps of about 0.002 summed: a few hundred roundings of 1e-19.
  EXPECT_NEAR(covered, t1 - t0, 1.0e-12);
  // The last stage is evaluated at t1 exactly.
  EXPECT_EQ(run.calls.back().t, t1);
  // r just below 2: the Heun factor is just below 1 in magnitude.
  EXPECT_LE(std::fabs(run.u), 1.0);
}

TEST(IntegrateHeunEulerLocal, ArrivesAtT1WhenTheStepOnlyRoundsToIt) {
  const auto zero = [](double, double) { return 0.0; };
  // 0.5 + nextafter(0.5, 0) rounds to 1 = t1: that attempt is the last.
  {
    const double step = std::nextafter(0.5, 0.0);
    ASSERT_EQ(0.5 + step, 1.0);
    const ControlRun run =
        RunControl(zero, 0.5, 1.0, 1.0, Control(1.0, step), kInf);
    ASSERT_TRUE(run.status.ok()) << run.status.message();
    EXPECT_EQ(run.report.accepted_steps, 1);
    ASSERT_EQ(run.calls.size(), 2U);
    EXPECT_EQ(run.calls[1].t, 1.0);
    ExpectSame(run, ReplayControl(zero, 0.5, 1.0, 1.0, 1.0, step, kInf),
               "rounds to t1");
  }
  // t + (t1 - t) rounds below t1 (1 + fl(2^53 + 1) = 2^53): the last stage
  // is still at t1.
  {
    const double t1 = std::ldexp(1.0, 53) + 2.0;
    ASSERT_NE(1.0 + (t1 - 1.0), t1);
    const ControlRun run =
        RunControl(zero, 1.0, t1, 1.0, Control(1.0, 1.0e300), kInf);
    ASSERT_TRUE(run.status.ok()) << run.status.message();
    EXPECT_EQ(run.report.accepted_steps, 1);
    ASSERT_EQ(run.calls.size(), 2U);
    EXPECT_EQ(run.calls[0].t, 1.0);
    EXPECT_EQ(run.calls[1].t, t1);
  }
}

TEST(IntegrateHeunEulerLocal, TheIndicatorIsNotTheGlobalError) {
  // The indicator compares the embedded first-order solution with the
  // delivered one, step by step; it bounds no error of the delivered
  // solution. On u' = u over [0, 5] every accepted step has an indicator
  // at most the tolerance (checked on the replay, which makes the same
  // steps), yet the global error, propagated and grown by the problem,
  // ends far above it.
  const auto growth = [](double, double u) { return u; };
  for (const double tolerance : {1.0e-4, 1.0e-6}) {
    const ControlRun run =
        RunControl(growth, 0.0, 5.0, 1.0, Control(tolerance, 0.01), kInf);
    const Replay replay =
        ReplayControl(growth, 0.0, 5.0, 1.0, tolerance, 0.01, kInf);
    ExpectSame(run, replay, "growth");
    EXPECT_LE(replay.largest_accepted_indicator, tolerance);
    const double global = std::fabs(run.u - std::exp(5.0));
    std::printf(
        "u' = u, tolerance %.1e: %lld accepted, %lld rejected, largest "
        "accepted indicator %.3e, global error %.3e\n",
        tolerance, static_cast<long long>(run.report.accepted_steps),
        static_cast<long long>(run.report.rejected_steps),
        replay.largest_accepted_indicator, global);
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
  // u over the report's or the work's bytes (never dereferenced: refused
  // first).
  const auto over = [&](void* object) {
    // Only the address is used (the refusal comes before any access).
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
    const View<double> memory(reinterpret_cast<double*>(object), 1,
                              MemorySpace::kHost);
    const Result<VectorView> view = MakeArrayView(memory, u.view().layout());
    EXPECT_TRUE(view.ok());
    return *view;
  };
  report = LocalStepReport();
  report.accepted_steps = 17;
  work = TimeWork();
  calls = 0;
  for (const VectorView& inside : {over(&report), over(&work)}) {
    EXPECT_EQ(IntegrateHeunEulerLocal(failing, 0.0, 1.0, inside, good,
                                      Options(1.0), workspace, report, work)
                  .code(),
              ErrorCode::kInvalidArgument);
    EXPECT_EQ(report.accepted_steps, 17);
    EXPECT_EQ(work.rhs_evaluations, 0);
    EXPECT_EQ(work.failed_steps, 0);
    EXPECT_EQ(calls, 0);
  }
}

}  // namespace
}  // namespace imce
