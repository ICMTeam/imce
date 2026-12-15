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
#include <cstring>
#include <limits>
#include <numeric>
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
#include "imce/kernels/algebra/work.h"
#include "imce/kernels/time/integrate.h"
#include "imce/kernels/time/step.h"
#include "time_test_support.h"

namespace imce {
namespace {

using time_test::MakeVector;
using time_test::NoWork;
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
  // The start and end time of each accepted step.
  std::vector<std::pair<double, double>> accepted_spans;
  std::vector<Call> calls;
};

// The doubles in order, through their bit patterns (written here): the
// doubles of one sign are ordered as their magnitudes' patterns, which a
// long double of 64 digits holds exactly.
static_assert(std::numeric_limits<long double>::digits >= 64);

std::uint64_t Bits(double x) {
  std::uint64_t bits = 0;
  std::memcpy(&bits, &x, sizeof(bits));
  return bits;
}

double FromBits(std::uint64_t bits) {
  double x = 0.0;
  std::memcpy(&x, &bits, sizeof(x));
  return x;
}

// A position on the line of doubles: negative ones below zero, in order.
long double Position(double x) {
  const std::uint64_t magnitude = Bits(x) & ~(std::uint64_t{1} << 63U);
  return x < 0.0 ? -static_cast<long double>(magnitude)
                 : static_cast<long double>(magnitude);
}

double AtPosition(long double position) {
  const std::uint64_t magnitude =
      static_cast<std::uint64_t>(position < 0 ? -position : position);
  const double x = FromBits(magnitude);
  return position < 0 ? -x : x;
}

// The largest double e below `ceiling` with e - t (computed) at most
// `target`: by bisection over positions, e - t being non-decreasing in e.
double LargestEnd(double t, double ceiling, double target) {
  long double low = Position(t);
  long double high = Position(ceiling);
  // high itself is excluded (the end is below the ceiling).
  while (high - low > 1) {
    const long double middle = std::floor((low + high) / 2);
    if (AtPosition(middle) - t <= target) {
      low = middle;
    } else {
      high = middle;
    }
  }
  return AtPosition(low);
}

// The largest step below 2 eps, written here: the stability limit.
double StableLimit(double eps) {
  const double limit = 2.0 * eps;
  return std::isinf(limit) ? limit : std::nextafter(limit, 0.0);
}

// Local control of Heun-Euler 2(1) on a scalar u' = f(t, u), from its
// documented definition, with safety 0.9, the largest factor 5 and the
// least `min_factor`.
template <typename F>
Replay ReplayControl(const F& f, double t0, double t1, double u0,
                     double tolerance, double initial_step, double eps,
                     double min_factor = 0.2, int max_attempts = 100000) {
  Replay replay;
  const double largest = StableLimit(eps);
  double t = t0;
  double u = u0;
  double step = std::min(initial_step, largest);
  double ceiling = t1;
  bool may_end = true;
  double cap = largest;
  for (int attempt = 0; attempt < max_attempts; ++attempt) {
    // The last attempt ends at t1; any other at the largest double below
    // the ceiling (t1, or the end of the attempt just rejected) whose step
    // (its end minus t) is at most dt and the cap (the stability limit,
    // and after a rejection below the rejected step).
    const bool last = may_end && !(step < t1 - t) && !(t1 - t > cap);
    double t_next = t1;
    if (last) {
      step = t1 - t;
    } else {
      t_next = LargestEnd(t, ceiling, std::fmin(step, cap));
      step = t_next - t;
      if (!(t_next > t) || !(step > 0.0)) {
        return replay;
      }
    }
    const double k1 = f(t, u);
    replay.calls.push_back({t, u});
    const double predictor = u + (step * k1);
    const double k2 = f(t_next, predictor);
    replay.calls.push_back({t_next, predictor});
    const double heun = u + (step * std::midpoint(k1, k2));
    const double indicator = std::fabs(heun - predictor);
    if (indicator <= tolerance) {
      ++replay.accepted;
      replay.largest_accepted_indicator =
          std::fmax(replay.largest_accepted_indicator, indicator);
      replay.last_step = step;
      replay.accepted_steps.push_back(step);
      replay.accepted_spans.emplace_back(t, t_next);
      u = heun;
      if (last) {
        replay.reached = true;
        replay.u = u;
        return replay;
      }
      t = t_next;
      ceiling = t1;
      may_end = true;
      cap = largest;
    } else {
      ++replay.rejected;
      ceiling = t_next;
      may_end = false;
      cap = std::fmin(largest, std::nextafter(step, 0.0));
    }
    double factor = min_factor;
    if (indicator == 0.0) {
      factor = 5.0;
    } else if (indicator > 0.0) {
      factor =
          std::clamp(0.9 * std::sqrt(tolerance / indicator), min_factor, 5.0);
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
  time_test::Record<Call> calls(std::size_t{1} << 18U);
  const auto rhs = [&](double t, const VectorView& v,
                       const VectorView& out) noexcept {
    calls.Add({t, v(0)});
    out(0) = f(t, v(0));
    return Status::Ok();
  };
  run.status =
      IntegrateHeunEulerLocal(rhs, t0, t1, u.view(), control, Options(eps),
                              *workspace, run.report, run.work);
  run.u = u.view()(0);
  run.calls = calls.Items();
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
  // Heun-Euler has no implicit stage: no algebra work at all.
  const AlgebraWork& a = run.work.algebra;
  EXPECT_EQ(a.residual_evaluations, 0) << what;
  EXPECT_EQ(a.jacobian_evaluations, 0) << what;
  EXPECT_EQ(a.linear_solves, 0) << what;
  EXPECT_EQ(a.linear_unknowns, 0) << what;
  EXPECT_EQ(a.newton_iterations, 0) << what;
  EXPECT_EQ(a.nonlinear_solves, 0) << what;
  EXPECT_EQ(a.failed_nonlinear_solves, 0) << what;
}

// Problem A's right-hand side on a scalar, as time_test_support.h writes it.
auto ScalarA(double eps) {
  return [eps](double t, double u) noexcept {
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
  const auto relaxation = [eps](double, double u) noexcept { return -u / eps; };
  const ControlRun run =
      RunControl(relaxation, t0, t1, 1.0, Control(1.0e300, 10.0), eps);
  const Replay replay =
      ReplayControl(relaxation, t0, t1, 1.0, 1.0e300, 10.0, eps);
  ExpectSame(run, replay, "relaxation");
  // The largest double below 2 eps = 0.002.
  const double largest = std::nextafter(0.002, 0.0);
  ASSERT_FALSE(replay.accepted_spans.empty());
  // Each step but the last is the longest stable one: its end is the
  // largest double whose step (end - start) is within the limit, as the
  // next double would exceed it or reach t1.
  for (std::size_t i = 0; i + 1 < replay.accepted_spans.size(); ++i) {
    const auto [start, end] = replay.accepted_spans[i];
    EXPECT_LE(end - start, largest) << i;
    const double next = std::nextafter(end, kInf);
    EXPECT_TRUE(!(next < t1) || next - start > largest) << i;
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
  const auto zero = [](double, double) noexcept { return 0.0; };
  // 0.5 + nextafter(0.5, 0) rounds to 1 = t1 although the step is shorter
  // than what remains: the attempt ends at the largest double below 1, and
  // the next, the last, at 1.
  {
    const double step = std::nextafter(0.5, 0.0);
    ASSERT_EQ(0.5 + step, 1.0);
    const ControlRun run =
        RunControl(zero, 0.5, 1.0, 1.0, Control(1.0, step), kInf);
    ASSERT_TRUE(run.status.ok()) << run.status.message();
    EXPECT_EQ(run.report.accepted_steps, 2);
    ASSERT_EQ(run.calls.size(), 4U);
    EXPECT_EQ(run.calls[1].t, std::nextafter(1.0, 0.0));
    EXPECT_EQ(run.calls[3].t, 1.0);
    ExpectSame(run, ReplayControl(zero, 0.5, 1.0, 1.0, 1.0, step, kInf),
               "rounds to t1");
  }
  // A rejected attempt whose shorter retry still rounds to t1 (2^52 +
  // 1.559 rounds to 2^52 + 2): the retry ends at 2^52 + 1 instead of being
  // restored to the full step, so the integration progresses and arrives.
  {
    const double t0 = std::ldexp(1.0, 52);
    const double t1 = t0 + 2.0;
    const auto growth = [](double, double u) noexcept { return u; };
    const ControlRun run =
        RunControl(growth, t0, t1, 1.0, Control(1.5, 2.0), kInf);
    const Replay replay = ReplayControl(growth, t0, t1, 1.0, 1.5, 2.0, kInf);
    ExpectSame(run, replay, "retry rounds to t1");
    EXPECT_GE(run.report.rejected_steps, 1);
    EXPECT_EQ(run.calls.back().t, t1);
    bool interior = false;
    for (const Call& call : run.calls) {
      interior = interior || call.t == t0 + 1.0;
    }
    EXPECT_TRUE(interior);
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
    ExpectSame(run, ReplayControl(zero, 1.0, t1, 1.0, 1.0, 1.0e300, kInf),
               "t + (t1 - t) below t1");
  }
}

TEST(IntegrateHeunEulerLocal, TimeAndStateAdvanceTogether) {
  // u' = 1 from 2^52, where the doubles are 1 apart: a proposed step of 1.5
  // ends at 2^52 + 1, the largest end whose step is at most 1.5, and the
  // step taken is that 1; u ends at exactly t1 - t0 = 2.
  const double t0 = std::ldexp(1.0, 52);
  const double t1 = t0 + 2.0;
  const auto one = [](double, double) noexcept { return 1.0; };
  const ControlRun run = RunControl(one, t0, t1, 0.0, Control(1.0, 1.5), kInf);
  ExpectSame(run, ReplayControl(one, t0, t1, 0.0, 1.0, 1.5, kInf),
             "constant f");
  EXPECT_EQ(run.u, 2.0);
  ASSERT_EQ(run.calls.size(), 4U);
  EXPECT_EQ(run.calls[1].t, t0 + 1.0);
  EXPECT_EQ(run.calls[3].t, t1);
  // A proposed step of 0.75 is below the spacing of the doubles at t: no
  // end advances t with a step at most 0.75, so the integration fails
  // (kNumerical) with u unchanged, rather than advancing time by 1 and the
  // state by 0.75.
  const ControlRun small =
      RunControl(one, t0, t1, 0.0, Control(1.0, 0.75), kInf);
  EXPECT_EQ(small.status.code(), ErrorCode::kNumerical);
  EXPECT_EQ(small.u, 0.0);
  EXPECT_TRUE(small.calls.empty());
}

TEST(IntegrateHeunEulerLocal, ASubnormalStepOfAConstantSlope) {
  // f = 2^1021 from -2^-1021 to 2 denorm_min: the first attempt ends at
  // denorm_min, the second takes the step denorm_min. Heun's update must
  // not halve that step (to zero): with a constant slope it equals the
  // Euler predictor, the indicator is zero and nothing is rejected.
  const double d = std::numeric_limits<double>::denorm_min();
  const double t0 = -std::ldexp(1.0, -1021);
  const double t1 = 2.0 * d;
  const auto constant = [](double, double) noexcept {
    return std::ldexp(1.0, 1021);
  };
  const ControlRun run =
      RunControl(constant, t0, t1, -1.0,
                 Control(std::ldexp(1.0, -54), std::ldexp(1.0, -1021)), kInf);
  ExpectSame(run,
             ReplayControl(constant, t0, t1, -1.0, std::ldexp(1.0, -54),
                           std::ldexp(1.0, -1021), kInf),
             "subnormal step");
  EXPECT_EQ(run.report.rejected_steps, 0);
  EXPECT_EQ(run.calls.back().t, t1);
}

TEST(IntegrateHeunEulerLocal, ARetryTakesAStrictlyShorterStep) {
  // From t = -1 to 0, where the doubles crowd near 0: an end below 0 can
  // still give a computed step of 1. With a least factor of 1 the
  // proposal after the rejection is the rejected step 1 again; the retry
  // takes the largest step below it, is accepted, and the integration
  // arrives.
  const auto f = [](double t, double) noexcept { return t + 1.0; };
  LocalStepControl control = Control(std::nextafter(0.5, 0.0), 1.0);
  control.min_factor = 1.0;
  const ControlRun run = RunControl(f, -1.0, 0.0, 0.0, control, kInf);
  ExpectSame(
      run, ReplayControl(f, -1.0, 0.0, 0.0, control.tolerance, 1.0, kInf, 1.0),
      "crowded doubles");
  EXPECT_EQ(run.report.rejected_steps, 1);
  ASSERT_GE(run.calls.size(), 4U);
  EXPECT_LT(run.calls[3].t - run.calls[2].t, 1.0);
}

TEST(IntegrateHeunEulerLocal, ARetryEndsStrictlyBeforeTheRejectedAttempt) {
  const double t0 = std::ldexp(1.0, 52);
  const double t1 = t0 + 2.0;
  const auto growth = [](double, double u) noexcept { return u; };
  // A least factor of 1: the proposal after a rejection is the rejected
  // step itself; the retry still ends before the rejected end (2^52 + 1
  // instead of t1) and the integration arrives.
  LocalStepControl control = Control(1.5, 2.0);
  control.min_factor = 1.0;
  const ControlRun run = RunControl(growth, t0, t1, 1.0, control, kInf);
  ExpectSame(run, ReplayControl(growth, t0, t1, 1.0, 1.5, 2.0, kInf, 1.0),
             "least factor 1");
  EXPECT_EQ(run.report.rejected_steps, 1);
  ASSERT_EQ(run.calls.size(), 6U);
  EXPECT_EQ(run.calls[1].t, t1);
  EXPECT_EQ(run.calls[3].t, t0 + 1.0);
  EXPECT_EQ(run.calls[5].t, t1);
  // A problem no step satisfies on [2, 3]: f jumps after t = 2, so the
  // indicator is half the step times the jump, and even the smallest
  // advance (2^-51) moves u = 1 by a representable 2^-52, far above the
  // tolerance: with factors that
  // never shrink the proposal, every retry still ends one double earlier, so
  // the attempts run out (kNumerical) with u unchanged rather than repeating
  // forever.
  const auto jump = [](double t, double) noexcept {
    return t > 2.0 ? 1.0 : 0.0;
  };
  LocalStepControl stubborn = Control(1.0e-300, 2.0);
  stubborn.min_factor = 1.0;
  stubborn.safety = 1.0;
  stubborn.max_attempts = 50;
  const ControlRun failed = RunControl(jump, 2.0, 3.0, 1.0, stubborn, kInf);
  EXPECT_EQ(failed.status.code(), ErrorCode::kNumerical);
  EXPECT_EQ(failed.u, 1.0);
  EXPECT_EQ(failed.report.rejected_steps, 50);
  // Every attempt ended strictly before, with a strictly shorter step
  // than, the one before it.
  for (std::size_t i = 3; i < failed.calls.size(); i += 2) {
    EXPECT_LT(failed.calls[i].t, failed.calls[i - 2].t) << i;
    EXPECT_LT(failed.calls[i].t - failed.calls[i - 1].t,
              failed.calls[i - 2].t - failed.calls[i - 3].t)
        << i;
  }
}

TEST(IntegrateHeunEulerLocal, TheIndicatorIsNotTheGlobalError) {
  // The indicator compares the embedded first-order solution with the
  // delivered one, step by step; it bounds no error of the delivered
  // solution. On u' = u over [0, 5] every accepted step has an indicator
  // at most the tolerance (checked on the replay, which makes the same
  // steps), yet the global error, propagated and grown by the problem,
  // ends far above it.
  const auto growth = [](double, double u) noexcept { return u; };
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

// A report with every field set, and whether a report still holds it.
LocalStepReport MarkedReport() {
  LocalStepReport report;
  report.accepted_steps = 17;
  report.rejected_steps = 23;
  report.last_step = 0.125;
  return report;
}

bool IsMarked(const LocalStepReport& report) {
  return report.accepted_steps == 17 && report.rejected_steps == 23 &&
         report.last_step == 0.125;
}

TEST(IntegrateHeunEulerLocal, RefusesAndFailsAtomically) {
  TimeWorkspace workspace = Workspace(1);
  const Relaxation relaxation{1.0};
  int counted = 0;
  const auto counting = [&](double, const VectorView& v,
                            const VectorView& f) noexcept {
    ++counted;
    f(0) = -v(0);
    return Status::Ok();
  };
  const LocalStepControl good = Control(1.0e-6, 0.1);
  std::vector<LocalStepControl> bad(14, good);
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
  bad[10].tolerance = -1.0;
  bad[11].initial_step = kNan;
  bad[12].safety = 0.0;
  bad[13].max_factor = kInf;
  for (std::size_t i = 0; i < bad.size(); ++i) {
    time_test::HostVector u = MakeVector({3.0});
    LocalStepReport report = MarkedReport();
    TimeWork work;
    EXPECT_EQ(IntegrateHeunEulerLocal(counting, 0.0, 1.0, u.view(), bad[i],
                                      Options(1.0), workspace, report, work)
                  .code(),
              ErrorCode::kInvalidArgument)
        << i;
    EXPECT_EQ(u.view()(0), 3.0) << i;
    EXPECT_TRUE(IsMarked(report)) << i;
    EXPECT_TRUE(NoWork(work)) << i;
    EXPECT_EQ(counted, 0) << i;
  }
  time_test::HostVector u = MakeVector({3.0});
  LocalStepReport report = MarkedReport();
  TimeWork work;
  EXPECT_EQ(IntegrateHeunEulerLocal(counting, 1.0, 1.0, u.view(), good,
                                    Options(1.0), workspace, report, work)
                .code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(IntegrateHeunEulerLocal(counting, 0.0, 1.0, u.view(), good,
                                    Options(kNan), workspace, report, work)
                .code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(u.view()(0), 3.0);
  EXPECT_TRUE(IsMarked(report));
  EXPECT_TRUE(NoWork(work));
  EXPECT_EQ(counted, 0);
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
  const auto failing = [&](double, const VectorView& v,
                           const VectorView& f) noexcept {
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
  calls = 0;
  for (int which = 0; which < 2; ++which) {
    report = MarkedReport();
    work = TimeWork();
    const VectorView inside = which == 0 ? over(&report) : over(&work);
    EXPECT_EQ(IntegrateHeunEulerLocal(failing, 0.0, 1.0, inside, good,
                                      Options(1.0), workspace, report, work)
                  .code(),
              ErrorCode::kInvalidArgument);
    EXPECT_TRUE(IsMarked(report)) << which;
    EXPECT_TRUE(NoWork(work)) << which;
    EXPECT_EQ(calls, 0) << which;
  }
}

}  // namespace
}  // namespace imce
