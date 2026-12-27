// SPDX-License-Identifier: Apache-2.0
// A solver family defined in this test, without any change of
// engine.select, engine.run or engine.record, driven by RunFamily() through
// its four operations and one work-count type (acceptance A1), and the
// fallback to bounded a posteriori refinement when no candidate has a
// prediction, reported apart from infeasible (acceptance A2).
//
// The family integrates e^x over [0, 1] with the composite midpoint rule:
// candidate k (k = 0..11) has n = 4 2^k cells and the levels n and 2n; its
// estimate is |Q_2n - Q_n| / 3 (Richardson, order 2); its work counter
// `evaluations` counts n per solve (weight 1) and `estimates` one per
// estimate; Refine gives the next candidate. Expected estimates come from
// the closed form of the midpoint sum, Q_n = h e^(h/2) (e - 1) / (e^h - 1)
// with h = 1/n, and tolerances lie halfway (geometrically) between two
// consecutive estimates, so every decision below is far from a boundary.
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "adapter_test_util.h"
#include "gtest/gtest.h"
#include "imce/engine/assess/assess.h"
#include "imce/engine/run/adapter.h"
#include "imce/engine/run/run.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/metering/clock.h"
#include "imce/kernels/estimate/step_doubling.h"

namespace imce {
namespace {

using internal_engine_run_adapter_test::ExpectSameFamilyResult;
using internal_engine_run_adapter_test::KindsOf;
using internal_engine_run_adapter_test::kTick;
using internal_engine_run_adapter_test::OutOfRange;
using internal_engine_run_adapter_test::Recorder;
using internal_engine_run_adapter_test::TickingClock;

using K = RunEventKind;

constexpr std::size_t kCandidates = 12;

std::uint64_t CellsOf(std::size_t k) { return std::uint64_t{4} << k; }

// The midpoint sum of e^x on [0, 1] with n cells, in closed form.
double ClosedForm(std::uint64_t n) {
  const double h = 1.0 / static_cast<double>(n);
  return h * std::exp(h / 2.0) * std::expm1(1.0) / std::expm1(h);
}

// The estimate of candidate k, from the closed form.
double EstimateHere(std::size_t k) {
  return std::abs(ClosedForm(2 * CellsOf(k)) - ClosedForm(CellsOf(k))) / 3.0;
}

// A tolerance between the estimates of candidates k and k - 1: met by k,
// missed by k - 1.
double ToleranceMetBy(std::size_t k) {
  return std::sqrt(EstimateHere(k) * EstimateHere(k - 1));
}

constexpr std::string_view kCounters[] = {"evaluations", "estimates"};
constexpr double kWeights[] = {1.0, 0.0};

// The family, instrumented: it logs every call of an operation.
class Midpoint final : public SolverFamily {
 public:
  explicit Midpoint(double tolerance) : tolerances_{tolerance} {
    predicted_.fill(false);
    admissible_.fill(true);
    predictable_.fill(true);
  }
  Midpoint(const Midpoint&) = delete;
  Midpoint& operator=(const Midpoint&) = delete;
  Midpoint(Midpoint&&) = delete;
  Midpoint& operator=(Midpoint&&) = delete;
  ~Midpoint() override = default;

  // Configuration.
  std::array<bool, kCandidates> predicted_{};
  std::array<bool, kCandidates> admissible_{};
  std::array<bool, kCandidates> predictable_{};
  std::optional<std::size_t> chosen_;
  std::vector<double> tolerances_;
  std::span<const std::string_view> counters_ = kCounters;
  std::span<const double> weights_ = kWeights;
  // A solve that fails: (attempt, level).
  std::optional<std::array<std::size_t, 2>> fail_at_;
  // Contract breaches.
  bool estimate_ignores_require_ = false;
  bool estimate_wrong_count_ = false;
  bool estimate_bad_level_ = false;
  bool candidates_refuse_ = false;
  bool no_levels_ = false;
  bool equal_work_ = false;
  std::optional<std::size_t> empty_levels_at_;
  // Levels the estimate requires (by default both).
  std::size_t required_levels_ = 2;
  // Attempts whose estimate is unavailable.
  std::size_t unavailable_attempts_ = 0;
  std::optional<std::size_t> refine_to_;
  // A clock the solves advance by one microsecond per cell.
  ManualClock* clock_ = nullptr;

  // The log.
  std::vector<std::string> calls;

  [[nodiscard]] FamilyDescriptor Descriptor() const noexcept override {
    FamilyDescriptor descriptor;
    descriptor.name = "midpoint_exp";
    descriptor.counters = counters_;
    descriptor.weights = weights_;
    descriptor.tolerances = tolerances_;
    return descriptor;
  }

  Status Candidates(FamilySelection& selection) noexcept override {
    calls.emplace_back("candidates");
    if (candidates_refuse_) {
      return Status(ErrorCode::kInvalidArgument, "midpoint: refused");
    }
    selection.candidates.clear();
    for (std::size_t k = 0; k < kCandidates; ++k) {
      FamilyCandidate candidate;
      candidate.name = "midpoint";
      candidate.steps = CellsOf(k);
      if (empty_levels_at_ == k) {
        // No levels.
      } else if (equal_work_) {
        candidate.levels = {{CellsOf(k), 1.0}, {2 * CellsOf(k), 1.0}};
      } else if (!no_levels_) {
        candidate.levels = {
            {CellsOf(k), predictable_[k] ? std::optional<double>(
                                               static_cast<double>(CellsOf(k)))
                                         : std::nullopt},
            {2 * CellsOf(k), static_cast<double>(2 * CellsOf(k))}};
      }
      candidate.predicted = predicted_[k];
      candidate.admissible = admissible_[k];
      selection.candidates.push_back(candidate);
    }
    selection.chosen = chosen_;
    return Status::Ok();
  }

  Status Solve(std::size_t attempt, std::size_t candidate, std::size_t level,
               FamilySolveOutcome& outcome) noexcept override {
    calls.push_back("solve " + std::to_string(attempt) + " " +
                    std::to_string(candidate) + " " + std::to_string(level));
    const std::uint64_t n = CellsOf(candidate) << level;
    outcome.work.counts[0] = static_cast<std::int64_t>(n);
    if (clock_ != nullptr) {
      static_cast<void>(
          clock_->Advance(Nanoseconds(1000 * static_cast<std::int64_t>(n))));
    }
    if (fail_at_.has_value() && (*fail_at_)[0] == attempt &&
        (*fail_at_)[1] == level) {
      outcome.status = Status(ErrorCode::kInvalidArgument, "midpoint: failed");
      return Status::Ok();
    }
    const double h = 1.0 / static_cast<double>(n);
    double sum = 0.0;
    for (std::uint64_t i = 0; i < n; ++i) {
      sum += std::exp((static_cast<double>(i) + 0.5) * h);
    }
    values_[level] = h * sum;
    return Status::Ok();
  }

  Status Estimate(std::size_t attempt, std::size_t candidate,
                  FamilySolves& solves, std::vector<ErrorAssessment>& estimates,
                  FamilyWork& work) noexcept override {
    calls.push_back("estimate " + std::to_string(attempt) + " " +
                    std::to_string(candidate));
    work.counts[1] = 1;
    if (estimate_bad_level_) {
      return solves.Require(2);
    }
    for (std::size_t level = 0; level < required_levels_; ++level) {
      if (Status status = solves.Require(level);
          !status.ok() && !estimate_ignores_require_) {
        return status;
      }
    }
    const double difference = std::abs(values_[1] - values_[0]);
    const ErrorAssessment made =
        attempt < unavailable_attempts_
            ? ErrorAssessment::Unavailable(UnavailableReason::kNoOrder)
            : ErrorAssessment::Available(difference, difference / 3.0);
    estimates.assign(estimate_wrong_count_ ? 2 : 1, made);
    return Status::Ok();
  }

  Result<std::optional<std::size_t>> Refine(
      std::size_t candidate,
      std::span<const ErrorAssessment> estimates) noexcept override {
    calls.push_back("refine " + std::to_string(candidate) + " " +
                    std::to_string(estimates.size()));
    if (refine_to_.has_value()) {
      return refine_to_;
    }
    if (candidate + 1 < kCandidates) {
      return std::optional<std::size_t>(candidate + 1);
    }
    return std::optional<std::size_t>();
  }

 private:
  std::array<double, 2> values_{};
};

FamilyRequest RequestOf(std::uint32_t limit = 4, double budget = 1000.0) {
  FamilyRequest request;
  request.budget.wall_time_seconds = budget;
  request.budget.memory_bytes = std::uint64_t{1} << 40;
  request.refinement_limit = limit;
  return request;
}

Result<FamilyRunResult> RunMidpoint(
    Midpoint& family, const FamilyRequest& request, const Clock& clock,
    Recorder* recorder = nullptr,
    const RunCancellation* cancellation = nullptr) {
  FamilyControl control;
  control.clock = &clock;
  control.cancellation = cancellation;
  if (recorder != nullptr) {
    control.sink = recorder->sink();
  }
  return RunFamily(family, request, control);
}

// The events of one attempt at candidate k, with `scheduled` the
// retry_scheduled before it.
void AppendAttempt(std::vector<K>& kinds, bool scheduled) {
  if (scheduled) {
    kinds.push_back(K::kRetryScheduled);
  }
  for (const K kind :
       {K::kAttemptStarted, K::kSolved, K::kSolved, K::kEstimated}) {
    kinds.push_back(kind);
  }
}

void ExpectEstimate(const FamilyAttempt& attempt, std::size_t k) {
  ASSERT_EQ(attempt.estimates.size(), 1U);
  const double here = EstimateHere(k);
  EXPECT_NEAR(attempt.estimates[0].estimate().value_or(-1.0), here,
              (1e-9 * here) + 1e-15);
}

TEST(Family, FourOperationsOnThePredictedPath) {
  Midpoint family(ToleranceMetBy(2));
  family.predicted_.fill(true);
  family.chosen_ = 2;
  TickingClock clock(kTick);
  Recorder recorder;
  const Result<FamilyRunResult> result =
      RunMidpoint(family, RequestOf(), clock, &recorder);
  ASSERT_TRUE(result.ok()) << result.status().message();
  const std::vector<std::string> calls = {"candidates", "estimate 0 2",
                                          "solve 0 2 0", "solve 0 2 1"};
  EXPECT_EQ(family.calls, calls);
  EXPECT_EQ(result->basis, FamilyBasis::kPrediction);
  EXPECT_EQ(result->state, RunState::kCompleted);
  EXPECT_EQ(result->verdict.outcome, Outcome::kTargetMet);
  const std::vector<K> kinds = {
      K::kRequestStarted, K::kSelected,  K::kAttemptStarted, K::kSolved,
      K::kSolved,         K::kEstimated, K::kAssessed};
  EXPECT_EQ(KindsOf(result->events), kinds);
  ASSERT_EQ(result->events.size(), kinds.size());
  const std::uint64_t steps[] = {0, 0, 16, 16, 32, 0, 0};
  for (std::size_t i = 0; i < kinds.size(); ++i) {
    const RunEvent& event = result->events[i];
    EXPECT_EQ(event.sequence, i);
    EXPECT_EQ(event.steps, steps[i]) << i;
    EXPECT_EQ(event.attempt, 0U);
    EXPECT_EQ(event.elapsed, static_cast<std::int64_t>(i) * kTick);
  }
  EXPECT_EQ(recorder.events.size(), kinds.size());
  // Phases: selection 1, estimation 2 (solved 16, estimated), solve 1,
  // control 1 (attempt_started), assessment 1 tick; the wall time 6.
  const FamilyCharges& charges = result->charges;
  EXPECT_EQ(charges.phase_time[static_cast<std::size_t>(RunPhase::kSelection)],
            kTick);
  EXPECT_EQ(charges.phase_time[static_cast<std::size_t>(RunPhase::kEstimation)],
            2 * kTick);
  EXPECT_EQ(charges.phase_time[static_cast<std::size_t>(RunPhase::kSolve)],
            kTick);
  EXPECT_EQ(charges.phase_time[static_cast<std::size_t>(RunPhase::kControl)],
            kTick);
  EXPECT_EQ(charges.phase_time[static_cast<std::size_t>(RunPhase::kAssessment)],
            kTick);
  EXPECT_EQ(charges.wall_time, 6 * kTick);
  EXPECT_EQ(charges.solve_work.counts[0], 48);
  EXPECT_EQ(charges.estimate_work.counts[1], 1);
  EXPECT_EQ(charges.weighted_work, 48.0);
  ASSERT_EQ(result->attempts.size(), 1U);
  EXPECT_EQ(result->attempts[0].candidate, 2U);
  EXPECT_EQ(result->attempts[0].solve_work.counts[0], 48);
  EXPECT_EQ(result->attempts[0].time, 3 * kTick);
  EXPECT_EQ(result->attempts[0].refinement, FamilyRefinement::kNotNeeded);
  ExpectEstimate(result->attempts[0], 2);
  ASSERT_EQ(result->evidence.size(), 1U);
  EXPECT_EQ(result->evidence[0].evidence_class,
            EvidenceClass::kPosteriorEstimate);
}

TEST(Family, PredictedPathRefinesAtMostOnce) {
  {
    // Missed at 2, met at 3 after one refinement.
    Midpoint family(ToleranceMetBy(3));
    family.predicted_.fill(true);
    family.chosen_ = 2;
    TickingClock clock(kTick);
    const Result<FamilyRunResult> result =
        RunMidpoint(family, RequestOf(), clock);
    ASSERT_TRUE(result.ok());
    ASSERT_EQ(result->attempts.size(), 2U);
    EXPECT_EQ(result->attempts[0].refinement, FamilyRefinement::kScheduled);
    ASSERT_TRUE(result->attempts[0].verdict.has_value());
    EXPECT_EQ(result->attempts[0].verdict.value_or(Verdict{}).outcome,
              Outcome::kTargetMissed);
    // The rate: 2 ticks over 16 + 32; the refinement's levels 32 and 64.
    const auto scaled = [](double weight) {
      return Nanoseconds(static_cast<std::int64_t>(
          std::ceil(static_cast<double>((2 * kTick).count()) * weight / 48.0)));
    };
    EXPECT_EQ(result->attempts[0].refinement_predicted_time,
              scaled(32.0) + scaled(64.0));
    EXPECT_EQ(result->attempts[1].candidate, 3U);
    ExpectEstimate(result->attempts[1], 3);
    EXPECT_EQ(result->verdict.outcome, Outcome::kTargetMet);
    std::vector<K> kinds = {K::kRequestStarted, K::kSelected};
    AppendAttempt(kinds, false);
    AppendAttempt(kinds, true);
    kinds.push_back(K::kAssessed);
    EXPECT_EQ(KindsOf(result->events), kinds);
    EXPECT_EQ(result->events[6].steps, 32U);  // retry_scheduled
    EXPECT_EQ(result->events[6].attempt, 1U);
  }
  {
    // Missed at 2 and at 3: the predicted path stops after one refinement
    // whatever the refinement limit.
    Midpoint family(ToleranceMetBy(5));
    family.predicted_.fill(true);
    family.chosen_ = 2;
    TickingClock clock(kTick);
    const Result<FamilyRunResult> result =
        RunMidpoint(family, RequestOf(64), clock);
    ASSERT_TRUE(result.ok());
    ASSERT_EQ(result->attempts.size(), 2U);
    EXPECT_EQ(result->attempts[1].refinement, FamilyRefinement::kLimit);
    EXPECT_FALSE(result->attempts[1].verdict.has_value());
    EXPECT_EQ(result->verdict.outcome, Outcome::kTargetMissed);
    EXPECT_EQ(result->state, RunState::kCompleted);
  }
}

TEST(Family, NoPredictionFallsBackToBoundedRefinement) {
  Midpoint family(ToleranceMetBy(4));
  TickingClock clock(kTick);
  const Result<FamilyRunResult> result =
      RunMidpoint(family, RequestOf(4), clock);
  ASSERT_TRUE(result.ok()) << result.status().message();
  EXPECT_EQ(result->basis, FamilyBasis::kNoPrediction);
  EXPECT_EQ(FamilyBasisName(result->basis), "no_prediction");
  EXPECT_EQ(result->state, RunState::kCompleted);
  EXPECT_EQ(result->verdict.outcome, Outcome::kTargetMet);
  ASSERT_EQ(result->attempts.size(), 5U);
  std::vector<K> kinds = {K::kRequestStarted, K::kSelected};
  for (std::size_t k = 0; k < 5; ++k) {
    SCOPED_TRACE(k);
    const FamilyAttempt& attempt = result->attempts[k];
    EXPECT_EQ(attempt.candidate, k);
    ExpectEstimate(attempt, k);
    EXPECT_EQ(attempt.solve_work.counts[0],
              static_cast<std::int64_t>(3 * CellsOf(k)));
    if (k < 4) {
      EXPECT_EQ(attempt.refinement, FamilyRefinement::kScheduled);
      EXPECT_EQ(attempt.verdict.value_or(Verdict{}).outcome,
                Outcome::kTargetMissed);
    } else {
      EXPECT_EQ(attempt.refinement, FamilyRefinement::kNotNeeded);
      EXPECT_FALSE(attempt.verdict.has_value());
    }
    AppendAttempt(kinds, k > 0);
  }
  kinds.push_back(K::kAssessed);
  EXPECT_EQ(KindsOf(result->events), kinds);
  for (const RunEvent& event : result->events) {
    if (event.kind == K::kAttemptStarted) {
      EXPECT_EQ(event.steps, CellsOf(event.attempt));
    }
  }
  std::int64_t cells = 0;
  for (std::size_t k = 0; k < 5; ++k) {
    cells += static_cast<std::int64_t>(3 * CellsOf(k));
  }
  EXPECT_EQ(result->charges.solve_work.counts[0], cells);
  EXPECT_EQ(result->charges.estimate_work.counts[1], 5);
  // Refine was called after each missed attempt with one estimate.
  int refines = 0;
  for (const std::string& call : family.calls) {
    refines += call.starts_with("refine ") ? 1 : 0;
  }
  EXPECT_EQ(refines, 4);
}

TEST(Family, FallbackStartsAtTheCheapestAdmissibleCandidate) {
  Midpoint family(ToleranceMetBy(4));
  family.admissible_[0] = false;
  family.predictable_[1] = false;  // its work is unbounded
  TickingClock clock(kTick);
  const Result<FamilyRunResult> result =
      RunMidpoint(family, RequestOf(), clock);
  ASSERT_TRUE(result.ok());
  ASSERT_FALSE(result->attempts.empty());
  EXPECT_EQ(result->attempts.front().candidate, 2U);
  EXPECT_EQ(result->basis, FamilyBasis::kNoPrediction);
  // Ties: the first admissible candidate of least work.
  Midpoint tied(ToleranceMetBy(4));
  tied.equal_work_ = true;
  tied.admissible_[0] = false;
  TickingClock tied_clock(kTick);
  const Result<FamilyRunResult> first =
      RunMidpoint(tied, RequestOf(), tied_clock);
  ASSERT_TRUE(first.ok());
  ASSERT_FALSE(first->attempts.empty());
  EXPECT_EQ(first->attempts.front().candidate, 1U);
}

TEST(Family, RefinementIsBounded) {
  {
    // An unreachable tolerance: 1 + limit attempts, then kLimit.
    Midpoint family(1e-30);
    TickingClock clock(kTick);
    const Result<FamilyRunResult> result =
        RunMidpoint(family, RequestOf(3), clock);
    ASSERT_TRUE(result.ok());
    ASSERT_EQ(result->attempts.size(), 4U);
    EXPECT_EQ(result->attempts.back().refinement, FamilyRefinement::kLimit);
    EXPECT_EQ(result->verdict.outcome, Outcome::kTargetMissed);
    EXPECT_EQ(result->state, RunState::kCompleted);
  }
  {
    // The largest limit: the family runs out of candidates first.
    Midpoint family(1e-30);
    TickingClock clock(kTick);
    const Result<FamilyRunResult> result =
        RunMidpoint(family, RequestOf(kFamilyRefinementLimit), clock);
    ASSERT_TRUE(result.ok());
    ASSERT_EQ(result->attempts.size(), kCandidates);
    EXPECT_EQ(result->attempts.back().refinement,
              FamilyRefinement::kNoCandidate);
    EXPECT_EQ(result->verdict.outcome, Outcome::kTargetMissed);
  }
  {
    // The budget: 1 us per cell, events take no time. Attempt 0 ends at
    // 12 us; refining to 1 (24 us) ends at 36, to 2 (48 us) at 84; refining
    // to 3 (96 us) would end at 180, above 100.
    Midpoint family(ToleranceMetBy(4));
    ManualClock clock;
    family.clock_ = &clock;
    const Result<FamilyRunResult> result =
        RunMidpoint(family, RequestOf(8, 100e-6), clock);
    ASSERT_TRUE(result.ok());
    ASSERT_EQ(result->attempts.size(), 3U);
    EXPECT_EQ(result->attempts.back().refinement,
              FamilyRefinement::kOverBudget);
    EXPECT_EQ(result->attempts.back().refinement_predicted_time,
              Nanoseconds(96000));
    EXPECT_EQ(result->charges.wall_time, Nanoseconds(84000));
    EXPECT_EQ(result->verdict.outcome, Outcome::kTargetMissed);
    EXPECT_EQ(result->state, RunState::kCompleted);
  }
}

TEST(Family, NoPredictionIsReportedApartFromInfeasible) {
  const std::vector<K> infeasible_kinds = {K::kRequestStarted, K::kSelected,
                                           K::kAssessed};
  {
    // A candidate has a prediction, none is chosen: infeasible.
    Midpoint family(ToleranceMetBy(4));
    family.predicted_[5] = true;
    TickingClock clock(kTick);
    const Result<FamilyRunResult> result =
        RunMidpoint(family, RequestOf(), clock);
    ASSERT_TRUE(result.ok());
    EXPECT_EQ(result->basis, FamilyBasis::kInfeasible);
    EXPECT_EQ(FamilyBasisName(result->basis), "infeasible");
    EXPECT_EQ(result->state, RunState::kInfeasible);
    EXPECT_EQ(result->verdict.outcome, Outcome::kInfeasible);
    EXPECT_TRUE(result->attempts.empty());
    EXPECT_EQ(KindsOf(result->events), infeasible_kinds);
    EXPECT_EQ(family.calls, std::vector<std::string>{"candidates"});
  }
  {
    // No prediction and nothing admissible: infeasible.
    Midpoint family(ToleranceMetBy(4));
    family.admissible_.fill(false);
    TickingClock clock(kTick);
    const Result<FamilyRunResult> result =
        RunMidpoint(family, RequestOf(), clock);
    ASSERT_TRUE(result.ok());
    EXPECT_EQ(result->basis, FamilyBasis::kInfeasible);
    EXPECT_EQ(result->state, RunState::kInfeasible);
    EXPECT_EQ(result->verdict.outcome, Outcome::kInfeasible);
    EXPECT_TRUE(result->attempts.empty());
    EXPECT_EQ(KindsOf(result->events), infeasible_kinds);
    EXPECT_EQ(family.calls, std::vector<std::string>{"candidates"});
  }
  {
    // No prediction, something admissible: no_prediction, run and judged.
    Midpoint family(ToleranceMetBy(4));
    family.admissible_.fill(false);
    family.admissible_[3] = true;
    family.admissible_[4] = true;  // the candidate Refine gives after 3
    TickingClock clock(kTick);
    const Result<FamilyRunResult> result =
        RunMidpoint(family, RequestOf(), clock);
    ASSERT_TRUE(result.ok());
    EXPECT_EQ(result->basis, FamilyBasis::kNoPrediction);
    EXPECT_EQ(result->state, RunState::kCompleted);
    ASSERT_FALSE(result->attempts.empty());
    EXPECT_EQ(result->attempts.front().candidate, 3U);
  }
  {
    // A cancellation at selected keeps the basis and wins.
    Midpoint family(ToleranceMetBy(4));
    TickingClock clock(kTick);
    RunCancellation cancellation;
    Recorder recorder;
    recorder.cancellation = &cancellation;
    recorder.cancel_at = 1;
    const Result<FamilyRunResult> result =
        RunMidpoint(family, RequestOf(), clock, &recorder, &cancellation);
    ASSERT_TRUE(result.ok());
    EXPECT_EQ(result->basis, FamilyBasis::kNoPrediction);
    EXPECT_EQ(result->state, RunState::kCancelled);
    EXPECT_TRUE(result->attempts.empty());
  }
  EXPECT_EQ(FamilyBasisName(FamilyBasis::kNone), "none");
  EXPECT_EQ(FamilyBasisName(FamilyBasis::kPrediction), "prediction");
  EXPECT_EQ(FamilyBasisName(OutOfRange<FamilyBasis>(9)), "");
}

TEST(Family, SolverFailureAndSafePoints) {
  {
    Midpoint family(ToleranceMetBy(4));
    family.fail_at_ = std::array<std::size_t, 2>{0, 1};
    TickingClock clock(kTick);
    const Result<FamilyRunResult> result =
        RunMidpoint(family, RequestOf(), clock);
    ASSERT_TRUE(result.ok());
    EXPECT_EQ(result->state, RunState::kSolverFailure);
    EXPECT_EQ(result->verdict.reason, FailureReason::kSolverFailure);
    ASSERT_EQ(result->attempts.size(), 1U);
    EXPECT_EQ(result->attempts[0].solve_status.code(),
              ErrorCode::kInvalidArgument);
    EXPECT_TRUE(result->attempts[0].estimates.empty());
    // The failed solve's work counts (4 + 8 cells).
    EXPECT_EQ(result->charges.solve_work.counts[0], 12);
    const std::vector<K> kinds = {K::kRequestStarted, K::kSelected,
                                  K::kAttemptStarted, K::kSolved, K::kAssessed};
    EXPECT_EQ(KindsOf(result->events), kinds);
  }
  {
    // Cancelled at the safe point after the first level: the second solve
    // does not run.
    Midpoint family(ToleranceMetBy(4));
    TickingClock clock(kTick);
    RunCancellation cancellation;
    Recorder recorder;
    recorder.cancellation = &cancellation;
    recorder.cancel_at = 3;
    const Result<FamilyRunResult> result =
        RunMidpoint(family, RequestOf(), clock, &recorder, &cancellation);
    ASSERT_TRUE(result.ok());
    EXPECT_EQ(result->state, RunState::kCancelled);
    const std::vector<std::string> calls = {"candidates", "estimate 0 0",
                                            "solve 0 0 0"};
    EXPECT_EQ(family.calls, calls);
    const std::vector<K> kinds = {K::kRequestStarted, K::kSelected,
                                  K::kAttemptStarted, K::kSolved,
                                  K::kStopped,        K::kAssessed};
    EXPECT_EQ(KindsOf(result->events), kinds);
  }
}

TEST(Family, ContractBreachesAreInternal) {
  struct Breach {
    std::string name;
    void (*set)(Midpoint&);
  };
  const Breach breaches[] = {
      {"chosen out of range",
       [](Midpoint& f) {
         f.predicted_.fill(true);
         f.chosen_ = kCandidates;
       }},
      {"chosen inadmissible",
       [](Midpoint& f) {
         f.predicted_.fill(true);
         f.chosen_ = 1;
         f.admissible_[1] = false;
       }},
      {"chosen without levels",
       [](Midpoint& f) {
         f.predicted_.fill(true);
         f.chosen_ = 1;
         f.no_levels_ = true;
       }},
      {"refined out of range", [](Midpoint& f) { f.refine_to_ = 99; }},
      {"refined inadmissible",
       [](Midpoint& f) {
         f.refine_to_ = 5;
         f.admissible_[5] = false;
       }},
      {"estimates not one per target",
       [](Midpoint& f) { f.estimate_wrong_count_ = true; }},
      {"level out of range", [](Midpoint& f) { f.estimate_bad_level_ = true; }},
      {"estimate without any solve",
       [](Midpoint& f) { f.required_levels_ = 0; }},
      {"estimate without the delivered solve",
       [](Midpoint& f) { f.required_levels_ = 1; }},
      {"refined without levels",
       [](Midpoint& f) {
         f.refine_to_ = 5;
         f.empty_levels_at_ = 5;
       }},
      {"Ok after a failed solve",
       [](Midpoint& f) {
         f.fail_at_ = std::array<std::size_t, 2>{0, 0};
         f.estimate_ignores_require_ = true;
       }},
  };
  for (const Breach& breach : breaches) {
    SCOPED_TRACE(breach.name);
    Midpoint family(ToleranceMetBy(4));
    breach.set(family);
    TickingClock clock(kTick);
    const Result<FamilyRunResult> result =
        RunMidpoint(family, RequestOf(), clock);
    ASSERT_FALSE(result.ok());
    EXPECT_EQ(result.status().code(), ErrorCode::kInternal);
  }
}

TEST(Family, Refusals) {
  struct Refusal {
    std::string name;
    FamilyRequest request;
    void (*set)(Midpoint&);
  };
  const auto none = [](Midpoint& f) { static_cast<void>(f); };
  FamilyRequest zero_limit = RequestOf(0);
  FamilyRequest big_limit = RequestOf(kFamilyRefinementLimit + 1);
  FamilyRequest no_time = RequestOf(4, 0.0);
  FamilyRequest inf_time =
      RequestOf(4, std::numeric_limits<double>::infinity());
  FamilyRequest no_memory = RequestOf();
  no_memory.budget.memory_bytes = 0;
  static constexpr std::string_view kMany[kFamilyWorkCounters + 1] = {};
  static constexpr double kManyWeights[kFamilyWorkCounters + 1] = {};
  static constexpr double kNegative[] = {1.0, -1.0};
  static constexpr double kNan[] = {1.0,
                                    std::numeric_limits<double>::quiet_NaN()};
  static constexpr double kOne[] = {1.0};
  const Refusal refusals[] = {
      {"refinement limit 0", zero_limit, none},
      {"refinement limit 65", big_limit, none},
      {"zero wall time", no_time, none},
      {"infinite wall time", inf_time, none},
      {"zero memory", no_memory, none},
      {"25 counters", RequestOf(),
       [](Midpoint& f) {
         f.counters_ = kMany;
         f.weights_ = kManyWeights;
       }},
      {"weights not one per counter", RequestOf(),
       [](Midpoint& f) { f.weights_ = kOne; }},
      {"negative weight", RequestOf(),
       [](Midpoint& f) { f.weights_ = kNegative; }},
      {"NaN weight", RequestOf(), [](Midpoint& f) { f.weights_ = kNan; }},
  };
  for (const Refusal& refusal : refusals) {
    SCOPED_TRACE(refusal.name);
    Midpoint family(ToleranceMetBy(4));
    refusal.set(family);
    TickingClock clock(kTick);
    Recorder recorder;
    const Result<FamilyRunResult> result =
        RunMidpoint(family, refusal.request, clock, &recorder);
    ASSERT_FALSE(result.ok());
    EXPECT_EQ(result.status().code(), ErrorCode::kInvalidArgument);
    EXPECT_TRUE(recorder.events.empty());
    EXPECT_TRUE(family.calls.empty());
  }
  // A missing or invalid tolerance is refused where RunOde()'s selection
  // checks its targets: after request_started, before Candidates.
  const Refusal late[] = {
      {"no target", RequestOf(), [](Midpoint& f) { f.tolerances_.clear(); }},
      {"zero tolerance", RequestOf(),
       [](Midpoint& f) { f.tolerances_ = {0.0}; }},
      {"infinite tolerance", RequestOf(),
       [](Midpoint& f) {
         f.tolerances_ = {std::numeric_limits<double>::infinity()};
       }},
  };
  for (const Refusal& refusal : late) {
    SCOPED_TRACE(refusal.name);
    Midpoint family(ToleranceMetBy(4));
    refusal.set(family);
    TickingClock clock(kTick);
    Recorder recorder;
    const Result<FamilyRunResult> result =
        RunMidpoint(family, refusal.request, clock, &recorder);
    ASSERT_FALSE(result.ok());
    EXPECT_EQ(result.status().code(), ErrorCode::kInvalidArgument);
    EXPECT_EQ(KindsOf(recorder.events), std::vector<K>{K::kRequestStarted});
    EXPECT_TRUE(family.calls.empty());
  }
  // The family's own refusal ends the request after request_started.
  Midpoint family(ToleranceMetBy(4));
  family.candidates_refuse_ = true;
  TickingClock clock(kTick);
  Recorder recorder;
  const Result<FamilyRunResult> result =
      RunMidpoint(family, RequestOf(), clock, &recorder);
  ASSERT_FALSE(result.ok());
  EXPECT_EQ(result.status().code(), ErrorCode::kInvalidArgument);
  EXPECT_EQ(KindsOf(recorder.events), std::vector<K>{K::kRequestStarted});
}

TEST(Family, WorkType) {
  constexpr auto kMax = std::numeric_limits<std::int64_t>::max();
  FamilyWork sum;
  sum.counts[0] = kMax - 1;
  sum.counts[3] = 7;
  FamilyWork one;
  one.counts[0] = 1;
  one.counts[3] = 2;
  ASSERT_TRUE(AddFamilyWork(sum, one).ok());
  EXPECT_EQ(sum.counts[0], kMax);
  EXPECT_EQ(sum.counts[3], 9);
  const FamilyWork before = sum;
  EXPECT_EQ(AddFamilyWork(sum, one).code(), ErrorCode::kOverflow);
  EXPECT_EQ(sum.counts, before.counts);
  // A negative count is refused with nothing added, an earlier positive
  // count included.
  FamilyWork negative;
  negative.counts[0] = 3;
  negative.counts[5] = -1;
  FamilyWork kept;
  kept.counts[0] = 4;
  const FamilyWork saved = kept;
  EXPECT_EQ(AddFamilyWork(kept, negative).code(), ErrorCode::kOverflow);
  EXPECT_EQ(kept.counts, saved.counts);
  // The sum runs in counter order from 0.0: (1e16 + 1) + 1 rounds to 1e16
  // at each step, where 1 + 1 + 1e16 would give 1e16 + 2.
  FamilyWork three;
  three.counts[0] = 1;
  three.counts[1] = 1;
  three.counts[2] = 1;
  const double weights[] = {1e16, 1.0, 1.0};
  EXPECT_EQ(WeighFamilyWork(three, weights), 1e16);
  // Counters beyond the weights are not weighted.
  EXPECT_EQ(WeighFamilyWork(three, std::span<const double>(weights, 1)), 1e16);
}

TEST(Family, UnavailableEstimatesAreRefined) {
  {
    // No prediction: attempt 0 has no number, so it is refined; attempt 1
    // meets the tolerance.
    Midpoint family(ToleranceMetBy(1));
    family.unavailable_attempts_ = 1;
    TickingClock clock(kTick);
    const Result<FamilyRunResult> result =
        RunMidpoint(family, RequestOf(4), clock);
    ASSERT_TRUE(result.ok());
    ASSERT_EQ(result->attempts.size(), 2U);
    EXPECT_EQ(result->attempts[0].verdict.value_or(Verdict{}).outcome,
              Outcome::kAssessmentUnavailable);
    EXPECT_EQ(result->attempts[0].refinement, FamilyRefinement::kScheduled);
    EXPECT_EQ(result->verdict.outcome, Outcome::kTargetMet);
  }
  {
    // On the predicted path one refinement follows, and a second
    // unavailable attempt ends the run at the limit.
    Midpoint family(ToleranceMetBy(3));
    family.predicted_.fill(true);
    family.chosen_ = 2;
    family.unavailable_attempts_ = 2;
    TickingClock clock(kTick);
    const Result<FamilyRunResult> result =
        RunMidpoint(family, RequestOf(64), clock);
    ASSERT_TRUE(result.ok());
    ASSERT_EQ(result->attempts.size(), 2U);
    EXPECT_EQ(result->attempts[0].verdict.value_or(Verdict{}).outcome,
              Outcome::kAssessmentUnavailable);
    EXPECT_EQ(result->attempts[1].refinement, FamilyRefinement::kLimit);
    EXPECT_EQ(result->verdict.outcome, Outcome::kAssessmentUnavailable);
  }
}

TEST(Family, UnboundedPredictionNeverFits) {
  // A clock that stands still: the measured rate is zero, so a bounded
  // level is predicted to take no time, while the refinement's first level
  // has no predicted work. A budget of 1e10 s does not admit it.
  Midpoint family(ToleranceMetBy(4));
  family.predictable_[1] = false;
  family.admissible_[0] = true;
  ManualClock clock;
  const Result<FamilyRunResult> result =
      RunMidpoint(family, RequestOf(4, 1e10), clock);
  ASSERT_TRUE(result.ok());
  ASSERT_EQ(result->attempts.size(), 1U);
  EXPECT_EQ(result->attempts[0].refinement, FamilyRefinement::kOverBudget);
  EXPECT_EQ(result->attempts[0].refinement_predicted_time,
            Nanoseconds(std::numeric_limits<std::int64_t>::max()));
}

// A sink that changes the caller's request and the family's tolerances at
// every event: RunFamily() reads its copies (R11).
struct RequestMeddler {
  FamilyRequest* request = nullptr;
  Midpoint* family = nullptr;

  static void Notify(void* data, const RunEvent& event) noexcept {
    static_cast<void>(event);
    auto* self = static_cast<RequestMeddler*>(data);
    self->request->refinement_limit = 64;
    self->request->budget.memory_bytes = 1;
    self->request->budget.wall_time_seconds = 1e-9;
    for (double& tolerance : self->family->tolerances_) {
      tolerance = 1.0;
    }
  }
};

TEST(Family, CallerChangesNothing) {
  // Undisturbed: a limit of 1 with a tolerance met by candidate 4 gives two
  // attempts, target_missed.
  Midpoint plain(ToleranceMetBy(4));
  TickingClock plain_clock(kTick);
  const Result<FamilyRunResult> expected =
      RunMidpoint(plain, RequestOf(1), plain_clock);
  ASSERT_TRUE(expected.ok());
  ASSERT_EQ(expected->attempts.size(), 2U);
  ASSERT_EQ(expected->verdict.outcome, Outcome::kTargetMissed);

  Midpoint family(ToleranceMetBy(4));
  FamilyRequest request = RequestOf(1);
  RequestMeddler meddler{&request, &family};
  TickingClock clock(kTick);
  FamilyControl control;
  control.clock = &clock;
  control.sink = {&RequestMeddler::Notify, &meddler};
  const Result<FamilyRunResult> result = RunFamily(family, request, control);
  ASSERT_TRUE(result.ok());
  EXPECT_EQ(request.refinement_limit, 64U) << "the sink did change it";
  ExpectSameFamilyResult(*expected, *result);
  ASSERT_EQ(result->evidence.size(), 1U);
  EXPECT_EQ(result->evidence[0].tolerance, ToleranceMetBy(4));
}

TEST(Family, PreparationIsCharged) {
  // The caller reads the clock, prepares for 5 us, and passes the reading:
  // the 5 us are charged to selection and a budget of 3 us stops the
  // request at selected. Without the reading the request runs.
  const std::vector<K> stopped = {K::kRequestStarted, K::kSelected, K::kStopped,
                                  K::kAssessed};
  {
    Midpoint family(ToleranceMetBy(1));
    ManualClock clock;
    FamilyControl control;
    control.clock = &clock;
    control.start = clock.Now();
    ASSERT_TRUE(clock.Advance(Nanoseconds(5000)).ok());
    const Result<FamilyRunResult> result =
        RunFamily(family, RequestOf(4, 3e-6), control);
    ASSERT_TRUE(result.ok());
    EXPECT_EQ(result->state, RunState::kStoppedByBudget);
    EXPECT_EQ(KindsOf(result->events), stopped);
    EXPECT_EQ(result->charges
                  .phase_time[static_cast<std::size_t>(RunPhase::kSelection)],
              Nanoseconds(5000));
  }
  {
    Midpoint family(ToleranceMetBy(1));
    ManualClock clock;
    ASSERT_TRUE(clock.Advance(Nanoseconds(5000)).ok());
    FamilyControl control;
    control.clock = &clock;
    const Result<FamilyRunResult> result =
        RunFamily(family, RequestOf(4, 3e-6), control);
    ASSERT_TRUE(result.ok());
    EXPECT_EQ(result->state, RunState::kCompleted);
  }
}

// A clock that changes the caller's refinement limit at its first reading:
// RunFamily() reads the request after that reading, so it uses the new
// limit.
class MeddlingClock final : public Clock {
 public:
  explicit MeddlingClock(FamilyRequest& request) : request_(&request) {}
  MeddlingClock(const MeddlingClock&) = delete;
  MeddlingClock& operator=(const MeddlingClock&) = delete;
  MeddlingClock(MeddlingClock&&) = delete;
  MeddlingClock& operator=(MeddlingClock&&) = delete;
  ~MeddlingClock() override = default;

  Nanoseconds Now() const noexcept override {
    if (readings_++ == 0) {
      request_->refinement_limit = 4;
    }
    return Nanoseconds(0);
  }

 private:
  FamilyRequest* request_;
  mutable int readings_ = 0;
};

TEST(Family, RequestIsReadAfterTheFirstReading) {
  Midpoint family(ToleranceMetBy(4));
  FamilyRequest request = RequestOf(1);
  MeddlingClock clock(request);
  FamilyControl control;
  control.clock = &clock;
  const Result<FamilyRunResult> result = RunFamily(family, request, control);
  ASSERT_TRUE(result.ok());
  EXPECT_EQ(result->attempts.size(), 5U);
  EXPECT_EQ(result->verdict.outcome, Outcome::kTargetMet);
}

}  // namespace
}  // namespace imce
