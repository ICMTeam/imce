// SPDX-License-Identifier: Apache-2.0
// The relaxation ODE outside the calibration of engine.select's rule: no
// candidate has a prediction, RunOde() reports infeasible, and RunFamily()
// of an OdeFamily falls back to bounded a posteriori refinement and reports
// "no prediction" (acceptance A2).
//
// For each request the test first checks, with SelectOde() itself, that no
// candidate has a prediction and none is chosen, and that RunOde() ends
// infeasible without a solve. It then decides here every step RunFamily()
// must take: the start (the admissible candidate, neither unstable nor
// inapplicable, of least predicted weighted work over its solves with N and
// 2N steps, the work predicted with PredictOdeWork() and weighted here with
// the frozen weights read from ode_rule.json; the first on ties); for each
// attempt the estimate of each target, computed here from solves made with
// Solve() of solvers.ode as s max|O_N - O_2N| / (2^p - 1); whether every
// target is within its tolerance; and otherwise N' (the smallest ladder
// value above N whose estimate scaled by (N/N')^p is within every
// tolerance, the ladder read from ode_rule.json), or the end for want of a
// candidate or of refinements. It compares these with the record: the
// candidates, the estimates, the refinement decisions, the events and the
// verdict. The error of the delivered endpoint against the exact solution
// cos t + (u0 - cos t0) e^(-(t - t0)/eps) is printed.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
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
#include "imce/foundation/metering/clock.h"
#include "imce/solvers/ode/relaxation.h"

namespace imce {
namespace {

using internal_engine_run_adapter_test::CardOf;
using internal_engine_run_adapter_test::Direct;
using internal_engine_run_adapter_test::FrozenWeights;
using internal_engine_run_adapter_test::KindsOf;
using internal_engine_run_adapter_test::kTick;
using internal_engine_run_adapter_test::Ladder;
using internal_engine_run_adapter_test::ObservationSet;
using internal_engine_run_adapter_test::OdeCards;
using internal_engine_run_adapter_test::RetryStepsHere;
using internal_engine_run_adapter_test::SafetyOf;
using internal_engine_run_adapter_test::SolveHere;
using internal_engine_run_adapter_test::TickingClock;
using internal_engine_run_adapter_test::Weighted;

using K = RunEventKind;

// The relative difference allowed between the record's estimate and the
// one computed here (kernels.estimate rounds once, the formula here up to
// three times).
constexpr double kEstimateAgreement = 1e-12;

struct Case {
  RelaxationModel model;
  std::vector<double> times;
  std::vector<SelectTarget> targets;
  std::vector<std::string_view> devices{"cpu"};

  [[nodiscard]] OdeRunRequest Request() const {
    OdeRunRequest request;
    request.model = model;
    request.devices = devices;
    request.targets = targets;
    request.sample_times = times;
    request.budget.wall_time_seconds = 1000.0;
    request.budget.memory_bytes = std::uint64_t{1} << 40;
    return request;
  }
};

OdeSelection SelectionOf(const std::vector<MethodCard>& cards, const Case& c) {
  OdeSelectQuery query;
  query.model = "relaxation";
  query.epsilon = c.model.epsilon;
  query.start = c.model.start;
  query.end = c.model.end;
  query.initial_value = c.model.initial_value;
  query.devices = c.devices;
  query.targets = c.targets;
  Result<OdeSelection> selection = SelectOde(cards, query);
  EXPECT_TRUE(selection.ok());
  return selection.ok() ? std::move(selection).value() : OdeSelection{};
}

bool Admissible(const OdeCandidate& candidate) {
  return candidate.exclusion != SelectExclusion::kUnstable &&
         candidate.exclusion != SelectExclusion::kNotApplicable;
}

// The start, decided here; none if no candidate is admissible.
std::optional<std::size_t> StartHere(const std::vector<MethodCard>& cards,
                                     const OdeSelection& selection) {
  const WorkWeights weights = FrozenWeights();
  std::optional<std::size_t> best;
  double best_work = std::numeric_limits<double>::infinity();
  for (std::size_t i = 0; i < selection.candidates.size(); ++i) {
    const OdeCandidate& candidate = selection.candidates[i];
    if (!Admissible(candidate)) {
      continue;
    }
    const MethodCard& card = cards[candidate.card_index];
    const Result<OdeWorkCounts> coarse =
        PredictOdeWork(card, candidate.coarse_steps);
    const Result<OdeWorkCounts> fine =
        PredictOdeWork(card, 2 * candidate.coarse_steps);
    EXPECT_TRUE(coarse.ok() && fine.ok());
    if (!coarse.ok() || !fine.ok()) {
      continue;
    }
    const double work = Weighted(*coarse, weights) + Weighted(*fine, weights);
    if (!best.has_value() || work < best_work) {
      best = i;
      best_work = work;
    }
  }
  return best;
}

// The estimate of one target computed here.
double EstimateHere(const MethodCard& card, SelectQoi qoi, const Direct& coarse,
                    const Direct& fine) {
  double d = 0.0;
  if (qoi == SelectQoi::kEndpoint) {
    d = std::abs(coarse.endpoint - fine.endpoint);
  } else {
    for (std::size_t i = 0; i < coarse.samples.size(); ++i) {
      d = std::max(d, std::abs(coarse.samples[i] - fine.samples[i]));
    }
  }
  return SafetyOf(card) * d /
         (std::pow(2.0, static_cast<double>(card.order)) - 1.0);
}

double Exact(const RelaxationModel& model, double t) {
  return std::cos(t) + ((model.initial_value - std::cos(model.start)) *
                        std::exp(-(t - model.start) / model.epsilon));
}

Result<FamilyRunResult> RunNew(const std::vector<MethodCard>& cards,
                               const Case& c, std::uint32_t limit,
                               std::unique_ptr<OdeFamily>& family) {
  // The first reading precedes the family's preparation, which is charged.
  TickingClock clock(kTick);
  FamilyControl control;
  control.clock = &clock;
  control.start = clock.Now();
  Result<std::unique_ptr<OdeFamily>> made =
      OdeFamily::Create(cards, c.Request(), OdeFamilyOptions{});
  if (!made.ok()) {
    return made.status();
  }
  family = std::move(made).value();
  FamilyRequest run;
  run.budget = c.Request().budget;
  run.refinement_limit = limit;
  return RunFamily(*family, run, control);
}

// Checks that no candidate has a prediction or is chosen and that RunOde()
// ends infeasible; returns the selection.
OdeSelection ExpectNoPrediction(const std::vector<MethodCard>& cards,
                                const Case& c) {
  OdeSelection selection = SelectionOf(cards, c);
  EXPECT_FALSE(selection.chosen.has_value());
  for (const OdeCandidate& candidate : selection.candidates) {
    EXPECT_TRUE(candidate.predicted_estimates.empty());
  }
  {
    TickingClock clock(kTick);
    RunControl control;
    control.clock = &clock;
    const Result<OdeRunResult> old_run = RunOde(cards, c.Request(), control);
    EXPECT_TRUE(old_run.ok());
    if (old_run.ok()) {
      EXPECT_EQ(old_run->state, RunState::kInfeasible);
      EXPECT_TRUE(old_run->attempts.empty());
    }
  }
  return selection;
}

// N', decided here: the smallest ladder value above N for which every
// target's estimate scaled by (N/N')^p is within its tolerance; 0 if none.
std::uint64_t NextStepsHere(const std::vector<std::uint64_t>& ladder,
                            const MethodCard& card, std::uint64_t n_coarse,
                            const Case& c, const Direct& coarse,
                            const Direct& fine) {
  for (const std::uint64_t n : ladder) {
    bool all = n > n_coarse;
    for (std::size_t t = 0; t < c.targets.size() && all; ++t) {
      const double here = EstimateHere(card, c.targets[t].qoi, coarse, fine);
      all = RetryStepsHere({n}, n_coarse, card.order, here,
                           c.targets[t].tolerance) == n;
    }
    if (all) {
      return n;
    }
  }
  return 0;
}

// Checks each target's estimate against the one computed here, prints the
// attempt, and returns whether every target is within its tolerance.
bool ExpectEstimates(const FamilyAttempt& attempt,
                     const OdeCandidate& candidate, const MethodCard& card,
                     const Case& c, const Direct& coarse, const Direct& fine,
                     std::size_t index) {
  EXPECT_EQ(attempt.estimates.size(), c.targets.size());
  bool meets = attempt.estimates.size() == c.targets.size();
  double largest = 0.0;
  for (std::size_t t = 0; t < c.targets.size() && t < attempt.estimates.size();
       ++t) {
    const double here = EstimateHere(card, c.targets[t].qoi, coarse, fine);
    EXPECT_NEAR(attempt.estimates[t].estimate().value_or(-1.0), here,
                kEstimateAgreement * here);
    meets = meets && here <= c.targets[t].tolerance;
    largest = std::max(largest, here / c.targets[t].tolerance);
  }
  const double error = std::abs(fine.endpoint - Exact(c.model, c.model.end));
  std::printf(
      "attempt %zu: %s N=%llu estimate/tolerance %.3g endpoint "
      "error %.3g\n",
      index, candidate.card.c_str(),
      static_cast<unsigned long long>(candidate.coarse_steps), largest, error);
  return meets;
}

// The admissible candidate of a card and N.
std::optional<std::size_t> IndexOf(const OdeSelection& selection,
                                   const std::string& card, std::uint64_t n) {
  for (std::size_t j = 0; j < selection.candidates.size(); ++j) {
    const OdeCandidate& other = selection.candidates[j];
    if (other.card == card && other.coarse_steps == n && Admissible(other)) {
      return j;
    }
  }
  return std::nullopt;
}

// Checks one request outside the calibration against the steps decided
// here; returns the number of attempts.
std::size_t ExpectFallback(const std::vector<MethodCard>& cards, const Case& c,
                           std::uint32_t limit) {
  const OdeSelection selection = ExpectNoPrediction(cards, c);
  std::unique_ptr<OdeFamily> family;
  const Result<FamilyRunResult> result = RunNew(cards, c, limit, family);
  EXPECT_TRUE(result.ok()) << result.status().message();
  if (!result.ok()) {
    return 0;
  }
  EXPECT_EQ(result->basis, FamilyBasis::kNoPrediction);
  EXPECT_EQ(result->state, RunState::kCompleted);
  const std::optional<std::size_t> start = StartHere(cards, selection);
  EXPECT_TRUE(start.has_value());
  if (!start.has_value() || result->attempts.empty()) {
    ADD_FAILURE() << "no attempt";
    return 0;
  }
  const std::vector<std::uint64_t> ladder = Ladder();
  std::vector<K> kinds = {K::kRequestStarted, K::kSelected};
  std::size_t expected = *start;
  Outcome outcome = Outcome::kTargetMissed;
  std::size_t i = 0;
  for (; i < result->attempts.size(); ++i) {
    SCOPED_TRACE("attempt " + std::to_string(i));
    const FamilyAttempt& attempt = result->attempts[i];
    if (i > 0) {
      kinds.push_back(K::kRetryScheduled);
    }
    for (const K kind :
         {K::kAttemptStarted, K::kSolved, K::kSolved, K::kEstimated}) {
      kinds.push_back(kind);
    }
    EXPECT_EQ(attempt.candidate, expected);
    if (expected >= selection.candidates.size()) {
      ADD_FAILURE() << "no candidate to compare";
      break;
    }
    const OdeCandidate& candidate = selection.candidates[expected];
    const MethodCard& card = CardOf(cards, candidate.card);
    const Direct coarse =
        SolveHere(c.model, candidate.card, candidate.coarse_steps, c.times);
    const Direct fine =
        SolveHere(c.model, candidate.card, 2 * candidate.coarse_steps, c.times);
    EXPECT_TRUE(coarse.ok && fine.ok);
    const bool meets =
        ExpectEstimates(attempt, candidate, card, c, coarse, fine, i);
    if (meets) {
      outcome = Outcome::kTargetMet;
      EXPECT_EQ(attempt.refinement, FamilyRefinement::kNotNeeded);
      break;
    }
    if (i == limit) {
      EXPECT_EQ(attempt.refinement, FamilyRefinement::kLimit);
      break;
    }
    // N' for the target that needs the most refinement: every target must
    // be within its tolerance after scaling.
    const std::uint64_t next =
        NextStepsHere(ladder, card, candidate.coarse_steps, c, coarse, fine);
    if (next == 0) {
      EXPECT_EQ(attempt.refinement, FamilyRefinement::kNoCandidate);
      break;
    }
    EXPECT_EQ(attempt.refinement, FamilyRefinement::kScheduled);
    const std::optional<std::size_t> refined =
        IndexOf(selection, candidate.card, next);
    EXPECT_TRUE(refined.has_value());
    expected = refined.value_or(selection.candidates.size());
  }
  EXPECT_EQ(i + 1, result->attempts.size());
  kinds.push_back(K::kAssessed);
  EXPECT_EQ(KindsOf(result->events), kinds);
  EXPECT_EQ(result->verdict.outcome, outcome);
  return result->attempts.size();
}

TEST(OdeFallback, OutsideTheCalibration) {
  const std::vector<MethodCard> cards = OdeCards();
  std::size_t refined = 0;
  std::size_t runs = 0;
  // The initial value 1 and the interval [1, 3] are outside the rule's
  // calibration (benchmark A: [0, 1], u0 = 2).
  for (const double u0 : {1.0, -1.0}) {
    for (const double eps : {1.0, 0.1, 0.01}) {
      for (const double tolerance : {1e-3, 1e-5}) {
        Case c;
        c.model.epsilon = eps;
        c.model.initial_value = u0;
        if (u0 < 0.0) {
          c.model.start = 1.0;
          c.model.end = 3.0;
        }
        c.targets = {{SelectQoi::kEndpoint, tolerance}};
        SCOPED_TRACE("u0 " + std::to_string(u0) + " eps " +
                     std::to_string(eps) + " tolerance " +
                     std::to_string(tolerance));
        const std::size_t attempts = ExpectFallback(cards, c, 4);
        refined += attempts > 1 ? 1 : 0;
        ++runs;
      }
    }
  }
  EXPECT_EQ(runs, 12U);
  EXPECT_GE(refined, 6U) << "most requests refine at least once";
}

TEST(OdeFallback, JointTargetsAndTheLimit) {
  const std::vector<MethodCard> cards = OdeCards();
  Case c;
  c.model.epsilon = 0.1;
  c.model.initial_value = 1.0;
  c.times = ObservationSet("0.1");
  c.targets = {{SelectQoi::kEndpoint, 1e-4}, {SelectQoi::kSampledMax, 1e-4}};
  EXPECT_GE(ExpectFallback(cards, c, 4), 2U);
  // With one refinement allowed there are at most two attempts.
  EXPECT_LE(ExpectFallback(cards, c, 1), 2U);
}

TEST(OdeFallback, NothingAdmissibleIsInfeasible) {
  // Forward Euler alone at eps = 1e-9, outside the calibrated scales: no
  // prediction, and every coarse step of the ladder is unstable.
  const std::vector<MethodCard> all = OdeCards();
  const std::vector<MethodCard> cards = {CardOf(all, "ode.forward_euler")};
  Case c;
  c.model.epsilon = 1e-9;
  c.targets = {{SelectQoi::kEndpoint, 1e-3}};
  const OdeSelection selection = SelectionOf(cards, c);
  ASSERT_FALSE(selection.candidates.empty());
  for (const OdeCandidate& candidate : selection.candidates) {
    EXPECT_TRUE(candidate.predicted_estimates.empty());
    EXPECT_EQ(candidate.exclusion, SelectExclusion::kUnstable);
  }
  std::unique_ptr<OdeFamily> family;
  const Result<FamilyRunResult> result = RunNew(cards, c, 4, family);
  ASSERT_TRUE(result.ok());
  EXPECT_EQ(result->basis, FamilyBasis::kInfeasible);
  EXPECT_EQ(result->state, RunState::kInfeasible);
  EXPECT_TRUE(result->attempts.empty());
  const std::vector<K> kinds = {K::kRequestStarted, K::kSelected, K::kAssessed};
  EXPECT_EQ(KindsOf(result->events), kinds);
}

TEST(OdeFallback, UnsupportedMethodsAreNotAdmissible) {
  // A forward Euler card under another id comes first and ties with the
  // ordinary one; no method of solvers.ode has that id, so the fallback
  // starts at the ordinary card. With the unsupported card alone the
  // request is infeasible.
  const std::vector<MethodCard> all = OdeCards();
  MethodCard copy = CardOf(all, "ode.forward_euler");
  copy.id = "ode.forward_euler_copy";
  const std::vector<MethodCard> mixed = {copy,
                                         CardOf(all, "ode.forward_euler")};
  Case c;
  c.model.epsilon = 1.0;
  c.model.initial_value = 1.0;
  c.targets = {{SelectQoi::kEndpoint, 1e-3}};
  const OdeSelection selection = SelectionOf(mixed, c);
  ASSERT_FALSE(selection.candidates.empty());
  EXPECT_EQ(selection.candidates.front().card, "ode.forward_euler_copy");
  EXPECT_TRUE(Admissible(selection.candidates.front()));
  std::unique_ptr<OdeFamily> family;
  const Result<FamilyRunResult> result = RunNew(mixed, c, 4, family);
  ASSERT_TRUE(result.ok()) << result.status().message();
  EXPECT_EQ(result->basis, FamilyBasis::kNoPrediction);
  ASSERT_FALSE(result->attempts.empty());
  EXPECT_EQ(selection.candidates[result->attempts.front().candidate].card,
            "ode.forward_euler");
  EXPECT_EQ(result->state, RunState::kCompleted);

  const std::vector<MethodCard> unsupported = {copy};
  std::unique_ptr<OdeFamily> alone;
  const Result<FamilyRunResult> none = RunNew(unsupported, c, 4, alone);
  ASSERT_TRUE(none.ok()) << none.status().message();
  EXPECT_EQ(none->basis, FamilyBasis::kInfeasible);
  EXPECT_EQ(none->state, RunState::kInfeasible);
  EXPECT_TRUE(none->attempts.empty());
}

}  // namespace
}  // namespace imce
