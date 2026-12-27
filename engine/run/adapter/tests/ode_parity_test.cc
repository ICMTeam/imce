// SPDX-License-Identifier: Apache-2.0
// The relaxation ODE registered through the adapter gives the results of
// RunOde() (acceptance A1, "with unchanged results").
//
// Each test runs the same request with RunOde() of engine.run and with
// RunOdeFamily() (RunFamily() of an OdeFamily), each on its own clock of the
// same kind, and compares the two results in every field but the measured
// peak memory: the selection (every card decision and candidate field),
// each attempt (candidate, card, N, works of both solves, every
// kernels.time, kernels.observe and kernels.estimate counter, the
// estimates and their differences as bits, the solve status with its
// code, message, provider and native code, the delivered endpoint and
// samples as bits, its time), the retry decision, its predicted time and
// the first verdict, every event field by field, the state, evidence,
// verdicts and every charge. It also checks that the events each sink
// received equal its result's.
//
// Requests: at the four scales of benchmark A, for an endpoint, a
// sampled_max and a joint target, one request per candidate of the
// selection that is stable, applicable and has a prediction, with each
// tolerance the candidate's predicted estimate times (1 + 1e-9), so that
// some requests retry (counted); requests no candidate is predicted to
// meet; a retrying request under 13 time budgets on a clock proportional to
// the work and a memory budget of one byte; a cancellation before the call
// and at each event of a retrying run; and the refusals.
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "adapter_test_util.h"
#include "gtest/gtest.h"
#include "imce/engine/assess/assess.h"
#include "imce/engine/catalog/catalog.h"
#include "imce/engine/run/adapter.h"
#include "imce/engine/run/run.h"
#include "imce/engine/select/select.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/metering/clock.h"

namespace imce {
namespace {

using internal_engine_run_adapter_test::ExpectSameEvents;
using internal_engine_run_adapter_test::ExpectSameFamilyResult;
using internal_engine_run_adapter_test::ExpectSameOdeValues;
using internal_engine_run_adapter_test::ExpectSameResult;
using internal_engine_run_adapter_test::kPerStep;
using internal_engine_run_adapter_test::kTick;
using internal_engine_run_adapter_test::ObservationSet;
using internal_engine_run_adapter_test::OdeCards;
using internal_engine_run_adapter_test::Recorder;
using internal_engine_run_adapter_test::TickingClock;
using internal_engine_run_adapter_test::WorkClock;

using K = RunEventKind;

// A request and the storage its spans refer to.
struct Case {
  double eps = 1.0;
  std::vector<double> times;
  std::vector<SelectTarget> targets;
  std::vector<std::string_view> devices{"cpu"};
  double budget_seconds = 1000.0;
  std::uint64_t memory_bytes = std::uint64_t{1} << 40;

  [[nodiscard]] OdeRunRequest Request() const {
    OdeRunRequest request;
    request.model.epsilon = eps;
    request.devices = devices;
    request.targets = targets;
    request.sample_times = times;
    request.budget.wall_time_seconds = budget_seconds;
    request.budget.memory_bytes = memory_bytes;
    return request;
  }
};

// How both runs are clocked and cancelled.
enum class Clocking : std::uint8_t { kTicking, kWork };

struct Outcomes {
  Result<OdeRunResult> old_run = Status(ErrorCode::kInternal, "not run");
  Result<OdeRunResult> new_run = Status(ErrorCode::kInternal, "not run");
  std::optional<FamilyBasis> basis;
  std::vector<RunEvent> old_sink;
  std::vector<RunEvent> new_sink;
};

// RunFamily() of an OdeFamily on the same request, clocked and cancelled
// alike: it succeeds exactly when RunOdeFamily() did, with the same events
// in its result and its sink, or fails with the same code and sink events.
// Returns its basis when it ran.
std::optional<FamilyBasis> BasisOf(const std::vector<MethodCard>& cards,
                                   const OdeRunRequest& request,
                                   Clocking clocking, std::int64_t cancel_at,
                                   const Result<OdeRunResult>& new_run,
                                   const std::vector<RunEvent>& new_sink) {
  std::optional<FamilyBasis> basis;
  {
    // The basis, from RunFamily() of an OdeFamily on the same request.
    TickingClock ticking(kTick);
    WorkClock work(kPerStep);
    RunCancellation cancellation;
    Recorder recorder;
    recorder.cancellation = &cancellation;
    if (cancel_at >= 0) {
      recorder.cancel_at = static_cast<std::uint64_t>(cancel_at);
    } else if (cancel_at == -2) {
      cancellation.Request();
    }
    FamilyControl control;
    control.clock = clocking == Clocking::kTicking
                        ? static_cast<const Clock*>(&ticking)
                        : static_cast<const Clock*>(&work.clock);
    control.start = control.clock->Now();
    control.cancellation = &cancellation;
    control.sink = recorder.sink();
    OdeFamilyOptions options;
    if (clocking == Clocking::kWork) {
      options.step_observer = work.observer();
    }
    Result<std::unique_ptr<OdeFamily>> family =
        OdeFamily::Create(cards, request, options);
    FamilyRequest run;
    run.mode = request.mode;
    run.budget = request.budget;
    if (!family.ok()) {
      EXPECT_FALSE(new_run.ok());
      EXPECT_EQ(family.status().code(), new_run.status().code());
      return basis;
    }
    const Result<FamilyRunResult> result = RunFamily(**family, run, control);
    EXPECT_EQ(result.ok(), new_run.ok());
    if (!result.ok() || !new_run.ok()) {
      EXPECT_EQ(result.status().code(), new_run.status().code());
      ExpectSameEvents(recorder.events, new_sink);
      return basis;
    }
    basis = result->basis;
    ExpectSameEvents(result->events, new_run->events);
    ExpectSameEvents(recorder.events, new_sink);
  }
  return basis;
}

// Runs a case both ways. `cancel_at` cancels at the event of that sequence
// number (none when negative; before the call when -2).
Outcomes RunBoth(const std::vector<MethodCard>& cards, const Case& c,
                 Clocking clocking, std::int64_t cancel_at = -1) {
  Outcomes out;
  const OdeRunRequest request = c.Request();
  {
    TickingClock ticking(kTick);
    WorkClock work(kPerStep);
    RunCancellation cancellation;
    Recorder recorder;
    recorder.cancellation = &cancellation;
    if (cancel_at >= 0) {
      recorder.cancel_at = static_cast<std::uint64_t>(cancel_at);
    } else if (cancel_at == -2) {
      cancellation.Request();
    }
    RunControl control;
    control.clock = clocking == Clocking::kTicking
                        ? static_cast<const Clock*>(&ticking)
                        : static_cast<const Clock*>(&work.clock);
    if (clocking == Clocking::kWork) {
      control.step_observer = work.observer();
    }
    control.cancellation = &cancellation;
    control.sink = recorder.sink();
    out.old_run = RunOde(cards, request, control);
    out.old_sink = recorder.events;
  }
  {
    TickingClock ticking(kTick);
    WorkClock work(kPerStep);
    RunCancellation cancellation;
    Recorder recorder;
    recorder.cancellation = &cancellation;
    if (cancel_at >= 0) {
      recorder.cancel_at = static_cast<std::uint64_t>(cancel_at);
    } else if (cancel_at == -2) {
      cancellation.Request();
    }
    RunControl control;
    control.clock = clocking == Clocking::kTicking
                        ? static_cast<const Clock*>(&ticking)
                        : static_cast<const Clock*>(&work.clock);
    if (clocking == Clocking::kWork) {
      control.step_observer = work.observer();
    }
    control.cancellation = &cancellation;
    control.sink = recorder.sink();
    out.new_run = RunOdeFamily(cards, request, control);
    out.new_sink = recorder.events;
  }
  out.basis =
      BasisOf(cards, request, clocking, cancel_at, out.new_run, out.new_sink);
  return out;
}

// Both ran and agree in every field.
void ExpectParity(const Outcomes& out) {
  ASSERT_TRUE(out.old_run.ok()) << out.old_run.status().message();
  ASSERT_TRUE(out.new_run.ok()) << out.new_run.status().message();
  ExpectSameResult(*out.old_run, *out.new_run);
  ExpectSameEvents(out.old_sink, out.old_run->events);
  ExpectSameEvents(out.new_sink, out.new_run->events);
  ASSERT_TRUE(out.basis.has_value()) << "RunFamily() did not run";
  if (out.old_run->selection.has_value()) {
    const bool chosen = out.old_run->selection->chosen.has_value();
    EXPECT_EQ(out.basis,
              chosen ? FamilyBasis::kPrediction : FamilyBasis::kInfeasible);
  } else {
    EXPECT_EQ(out.basis, FamilyBasis::kNone);
  }
}

// Every candidate that is stable, applicable and has a prediction.
std::vector<OdeCandidate> Predicted(const std::vector<MethodCard>& cards,
                                    double eps,
                                    const std::vector<SelectTarget>& probe) {
  const std::string_view devices[] = {"cpu"};
  OdeSelectQuery query;
  query.model = "relaxation";
  query.epsilon = eps;
  query.devices = devices;
  query.targets = probe;
  const Result<OdeSelection> selection = SelectOde(cards, query);
  EXPECT_TRUE(selection.ok());
  std::vector<OdeCandidate> out;
  if (!selection.ok()) {
    return out;
  }
  for (const OdeCandidate& candidate : selection->candidates) {
    if (!candidate.predicted_estimates.empty() &&
        candidate.exclusion != SelectExclusion::kUnstable &&
        candidate.exclusion != SelectExclusion::kNotApplicable) {
      out.push_back(candidate);
    }
  }
  return out;
}

TEST(OdeParity, EveryPredictedCandidate) {
  const std::vector<MethodCard> cards = OdeCards();
  int runs = 0;
  int retried = 0;
  int met = 0;
  int missed = 0;
  for (const char* eps_text : {"1", "0.1", "0.01", "0.001"}) {
    const double eps = std::stod(eps_text);
    const std::vector<double> times = ObservationSet(eps_text);
    const std::vector<std::vector<SelectQoi>> sets = {
        {SelectQoi::kEndpoint},
        {SelectQoi::kSampledMax},
        {SelectQoi::kEndpoint, SelectQoi::kSampledMax}};
    for (const std::vector<SelectQoi>& qois : sets) {
      std::vector<SelectTarget> probe;
      probe.reserve(qois.size());
      for (const SelectQoi qoi : qois) {
        probe.push_back({qoi, 1.0});
      }
      for (const OdeCandidate& candidate : Predicted(cards, eps, probe)) {
        Case c;
        c.eps = eps;
        c.times = times;
        for (std::size_t t = 0; t < qois.size(); ++t) {
          c.targets.push_back(
              {qois[t], candidate.predicted_estimates.at(t) * (1.0 + 1e-9)});
        }
        SCOPED_TRACE(std::string(eps_text) + " targets " +
                     std::to_string(qois.size()) + " " + candidate.card +
                     " N " + std::to_string(candidate.coarse_steps));
        const Outcomes out = RunBoth(cards, c, Clocking::kTicking);
        ExpectParity(out);
        ASSERT_TRUE(out.old_run.ok());
        ++runs;
        retried += out.old_run->attempts.size() == 2 ? 1 : 0;
        met += out.old_run->verdict.outcome == Outcome::kTargetMet ? 1 : 0;
        missed +=
            out.old_run->verdict.outcome == Outcome::kTargetMissed ? 1 : 0;
      }
    }
  }
  // The searched set: every predicted candidate of the three target sets;
  // some requests retry and some targets are met.
  EXPECT_EQ(runs, 450);
  EXPECT_GE(retried, 10);
  EXPECT_GE(met, 1);
  std::printf("runs %d retried %d met %d missed %d\n", runs, retried, met,
              missed);
}

TEST(OdeParity, NoCandidatePredictedToMeet) {
  const std::vector<MethodCard> cards = OdeCards();
  for (const char* eps_text : {"1", "0.001"}) {
    Case c;
    c.eps = std::stod(eps_text);
    c.times = ObservationSet(eps_text);
    c.targets = {{SelectQoi::kEndpoint, 1e-30},
                 {SelectQoi::kSampledMax, 1e-30}};
    SCOPED_TRACE(eps_text);
    const Outcomes out = RunBoth(cards, c, Clocking::kTicking);
    ExpectParity(out);
    ASSERT_TRUE(out.old_run.ok());
    EXPECT_EQ(out.old_run->state, RunState::kInfeasible);
    EXPECT_TRUE(out.old_run->attempts.empty());
  }
}

// The retrying request of engine.run's fixtures: eps = 1, an endpoint
// target at the predicted estimate of forward Euler with N = 10 times
// (1 + 1e-9).
Case RetryCase(const std::vector<MethodCard>& cards) {
  Case c;
  c.times = ObservationSet("1");
  const std::vector<SelectTarget> probe = {{SelectQoi::kEndpoint, 1.0}};
  for (const OdeCandidate& candidate : Predicted(cards, 1.0, probe)) {
    if (candidate.card == "ode.forward_euler" && candidate.coarse_steps == 10) {
      c.targets = {{SelectQoi::kEndpoint,
                    candidate.predicted_estimates.at(0) * (1.0 + 1e-9)}};
    }
  }
  EXPECT_EQ(c.targets.size(), 1U);
  return c;
}

TEST(OdeParity, Budgets) {
  const std::vector<MethodCard> cards = OdeCards();
  Case c = RetryCase(cards);
  {
    const Outcomes out = RunBoth(cards, c, Clocking::kWork);
    ExpectParity(out);
    ASSERT_TRUE(out.old_run.ok());
    ASSERT_EQ(out.old_run->attempts.size(), 2U) << "the case retries";
  }
  int stopped = 0;
  for (const double us : {1.0, 5.0, 9.0, 10.0, 11.0, 29.0, 30.0, 31.0, 89.0,
                          90.0, 91.0, 150.0, 200.0}) {
    c.budget_seconds = us * 1e-6;
    SCOPED_TRACE("budget us " + std::to_string(us));
    const Outcomes out = RunBoth(cards, c, Clocking::kWork);
    ExpectParity(out);
    ASSERT_TRUE(out.old_run.ok());
    stopped += out.old_run->state == RunState::kStoppedByBudget ? 1 : 0;
  }
  EXPECT_GE(stopped, 3);
  c.budget_seconds = 1000.0;
  c.memory_bytes = 1;
  const Outcomes out = RunBoth(cards, c, Clocking::kTicking);
  ExpectParity(out);
  ASSERT_TRUE(out.old_run.ok());
  EXPECT_EQ(out.old_run->verdict.outcome, Outcome::kBudgetExceeded);
}

TEST(OdeParity, CancellationAtEveryEvent) {
  const std::vector<MethodCard> cards = OdeCards();
  const Case c = RetryCase(cards);
  const Outcomes full = RunBoth(cards, c, Clocking::kTicking);
  ExpectParity(full);
  ASSERT_TRUE(full.old_run.ok());
  const std::size_t events = full.old_run->events.size();
  ASSERT_EQ(events, 12U);
  int cancelled = 0;
  for (std::int64_t at = -2; at < static_cast<std::int64_t>(events); ++at) {
    if (at == -1) {
      continue;
    }
    SCOPED_TRACE("cancel at " + std::to_string(at));
    const Outcomes out = RunBoth(cards, c, Clocking::kTicking, at);
    ExpectParity(out);
    ASSERT_TRUE(out.old_run.ok());
    cancelled += out.old_run->state == RunState::kCancelled ? 1 : 0;
  }
  EXPECT_GE(cancelled, 9);
}

TEST(OdeParity, Refusals) {
  const std::vector<MethodCard> cards = OdeCards();
  const Case base = RetryCase(cards);
  struct Refusal {
    std::string name;
    Case c;
  };
  std::vector<Refusal> refusals;
  {
    Case c = base;
    c.budget_seconds = 0.0;
    refusals.push_back({"zero wall time", c});
  }
  {
    Case c = base;
    c.budget_seconds = std::nan("");
    refusals.push_back({"wall time NaN", c});
  }
  {
    Case c = base;
    c.memory_bytes = 0;
    refusals.push_back({"zero memory", c});
  }
  {
    Case c = base;
    c.targets = {{SelectQoi::kSampledMax, 1e-3}};
    c.times.clear();
    refusals.push_back({"sampled_max without times", c});
  }
  {
    Case c = base;
    c.eps = -1.0;
    refusals.push_back({"selection refuses epsilon", c});
  }
  {
    Case c = base;
    c.devices.clear();
    refusals.push_back({"selection refuses no device", c});
  }
  {
    Case c = base;
    c.targets.clear();
    refusals.push_back({"selection refuses no target", c});
  }
  {
    Case c = base;
    c.targets = {{SelectQoi::kEndpoint, 0.0}};
    refusals.push_back({"selection refuses a zero tolerance", c});
  }
  {
    Case c = base;
    c.targets = {{SelectQoi::kEndpoint, std::nan("")}};
    refusals.push_back({"selection refuses a NaN tolerance", c});
  }
  {
    Case c = base;
    c.targets = {{SelectQoi::kEndpoint, 1e-3}, {SelectQoi::kEndpoint, 1e-3}};
    refusals.push_back({"selection refuses a repeated QoI", c});
  }
  for (const Refusal& refusal : refusals) {
    SCOPED_TRACE(refusal.name);
    const Outcomes out = RunBoth(cards, refusal.c, Clocking::kTicking);
    ASSERT_FALSE(out.old_run.ok());
    ASSERT_FALSE(out.new_run.ok());
    EXPECT_EQ(out.old_run.status().code(), out.new_run.status().code());
    ExpectSameEvents(out.old_sink, out.new_sink);
  }
}

// A sink that records the events and changes the caller's request at every
// event: the family's copies are read, so the result is that of the
// undisturbed RunOde() (R11).
struct Meddler {
  std::vector<SelectTarget>* targets = nullptr;
  std::vector<double>* times = nullptr;
  std::vector<std::string_view>* devices = nullptr;
  std::vector<RunEvent> events;

  static void Notify(void* data, const RunEvent& event) noexcept {
    auto* self = static_cast<Meddler*>(data);
    self->events.push_back(event);
    for (SelectTarget& target : *self->targets) {
      target.tolerance *= 1e-6;
    }
    for (double& time : *self->times) {
      time *= 0.5;
    }
    for (std::string_view& device : *self->devices) {
      device = "none";
    }
  }
};

TEST(OdeParity, CallerChangesNothing) {
  const std::vector<MethodCard> cards = OdeCards();
  Case c = RetryCase(cards);
  c.targets.push_back({SelectQoi::kSampledMax, 1e-2});
  TickingClock clock(kTick);
  Recorder recorder;
  RunControl old_control;
  old_control.clock = &clock;
  old_control.sink = recorder.sink();
  const Result<OdeRunResult> expected = RunOde(cards, c.Request(), old_control);
  ASSERT_TRUE(expected.ok());

  Case caller = c;
  const OdeRunRequest request = caller.Request();
  Meddler meddler;
  meddler.targets = &caller.targets;
  meddler.times = &caller.times;
  meddler.devices = &caller.devices;
  TickingClock new_clock(kTick);
  RunControl control;
  control.clock = &new_clock;
  control.sink = {&Meddler::Notify, &meddler};
  const Result<OdeRunResult> result = RunOdeFamily(cards, request, control);
  ASSERT_TRUE(result.ok());
  ExpectSameResult(*expected, *result);
  ExpectSameEvents(recorder.events, expected->events);
  ExpectSameEvents(meddler.events, result->events);
  EXPECT_NE(caller.devices.front(), "cpu") << "the sink did change the caller";
}

TEST(OdeParity, NoPredictionHasNoResultOfRunOde) {
  const std::vector<MethodCard> cards = OdeCards();
  Case c;
  c.targets = {{SelectQoi::kEndpoint, 1e-3}};
  OdeRunRequest request = c.Request();
  request.model.initial_value = 1.0;  // outside the rule's calibration
  TickingClock clock(kTick);
  RunControl control;
  control.clock = &clock;
  const Result<OdeRunResult> old_run = RunOde(cards, request, control);
  ASSERT_TRUE(old_run.ok());
  EXPECT_EQ(old_run->state, RunState::kInfeasible);
  TickingClock new_clock(kTick);
  control.clock = &new_clock;
  EXPECT_EQ(RunOdeFamily(cards, request, control).status().code(),
            ErrorCode::kUnsupported);
}

TEST(OdeParity, FamilyIsReusable) {
  // Two runs of one OdeFamily give the same result; the second keeps
  // nothing of the first.
  const std::vector<MethodCard> cards = OdeCards();
  Case c = RetryCase(cards);
  c.targets.push_back({SelectQoi::kSampledMax, 1e-2});
  const OdeRunRequest request = c.Request();
  Result<std::unique_ptr<OdeFamily>> family =
      OdeFamily::Create(cards, request, OdeFamilyOptions{});
  ASSERT_TRUE(family.ok());
  FamilyRequest run;
  run.budget = request.budget;
  std::vector<FamilyRunResult> results;
  std::vector<std::vector<OdeFamilyAttempt>> values;
  for (int i = 0; i < 2; ++i) {
    TickingClock clock(kTick);
    FamilyControl control;
    control.clock = &clock;
    Result<FamilyRunResult> result = RunFamily(**family, run, control);
    ASSERT_TRUE(result.ok()) << result.status().message();
    values.emplace_back((*family)->attempts().begin(),
                        (*family)->attempts().end());
    results.push_back(std::move(result).value());
  }
  ASSERT_FALSE(values[0].empty());
  for (const OdeFamilyAttempt& attempt : values[0]) {
    EXPECT_EQ(attempt.samples.size(), c.times.size());
    EXPECT_FALSE(attempt.samples.empty());
  }
  ExpectSameOdeValues(values[0], values[1]);
  ExpectSameFamilyResult(results[0], results[1]);
}

}  // namespace
}  // namespace imce
