// SPDX-License-Identifier: Apache-2.0
#include "imce/engine/select/select.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <new>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "imce/engine/catalog/catalog.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/metering/work.h"

namespace imce {
namespace internal_engine_select {
namespace {

#include "ode_rule.inc"  // NOLINT(bugprone-suspicious-include)

constexpr WorkWeights kWeights{IMCE_SELECT_ODE_WEIGHTS};
constexpr std::string_view kWeightsSource = IMCE_SELECT_ODE_WEIGHTS_SOURCE;
constexpr std::uint64_t kNewtonIterations = IMCE_SELECT_ODE_NEWTON_ITERATIONS;
constexpr StepLadder kLadder{IMCE_SELECT_ODE_LADDER};
constexpr std::array<double, 3> kDomain{IMCE_SELECT_ODE_DOMAIN};
constexpr OdeRuleEntry kConstants[] = {IMCE_SELECT_ODE_CONSTANTS};

constexpr std::string_view kStepDoubling = "step_doubling";
constexpr std::string_view kEstimators[] = {kStepDoubling};

// The regime bounds of benchmark A (cases.json regimes).
constexpr double kNonStiffBelow = 0.25;
constexpr double kStiffAbove = 4.0;

Status OutOfMemory() {
  return Status(ErrorCode::kAllocation, "engine.select: out of memory");
}

bool Usable(double value) { return std::isfinite(value) && value > 0.0; }

// a * b, or nothing on overflow.
std::optional<std::uint64_t> Times(std::uint64_t a, std::uint64_t b) {
  if (a != 0 && b > std::numeric_limits<std::uint64_t>::max() / a) {
    return std::nullopt;
  }
  return a * b;
}

Status Add(OdeWorkCounts& sum, const OdeWorkCounts& more) {
  for (const auto& [to, from] :
       {std::pair{&sum.steps, more.steps},
        std::pair{&sum.rhs_evaluations, more.rhs_evaluations},
        std::pair{&sum.jacobian_evaluations, more.jacobian_evaluations},
        std::pair{&sum.nonlinear_solves, more.nonlinear_solves},
        std::pair{&sum.newton_iterations, more.newton_iterations},
        std::pair{&sum.linear_solves, more.linear_solves}}) {
    if (Status status = AddCount(*to, from); !status.ok()) {
      return status;
    }
  }
  return Status::Ok();
}

// The entry of a card and QoI, or null.
const OdeRuleEntry* EntryOf(std::string_view card, SelectQoi qoi) {
  for (const OdeRuleEntry& entry : kConstants) {
    if (entry.card == card && entry.qoi == qoi) {
      return &entry;
    }
  }
  return nullptr;
}

// A(eps) of an entry: exact at a calibrated scale, log-log linear between
// two; nothing outside.
std::optional<double> Asymptotic(const OdeRuleEntry& entry, double epsilon) {
  for (std::size_t i = 0; i < entry.nodes; ++i) {
    if (entry.asymptotic.at(i)[0] == epsilon) {
      return entry.asymptotic.at(i)[1];
    }
  }
  for (std::size_t i = 0; i + 1 < entry.nodes; ++i) {
    const auto& [e0, a0] = entry.asymptotic.at(i);
    const auto& [e1, a1] = entry.asymptotic.at(i + 1);
    if (e0 < epsilon && epsilon < e1) {
      const double weight =
          (std::log(epsilon) - std::log(e0)) / (std::log(e1) - std::log(e0));
      return std::exp(std::log(a0) + (weight * (std::log(a1) - std::log(a0))));
    }
  }
  return std::nullopt;
}

// The predicted estimate of one target, or nothing outside the
// calibration.
std::optional<double> Predict(const MethodCard& card,
                              const CardEstimator& estimator,
                              const OdeSelectQuery& query, SelectQoi qoi,
                              std::uint64_t coarse_steps, std::size_t regime) {
  if (query.start != kDomain[0] || query.end != kDomain[1] ||
      query.initial_value != kDomain[2]) {
    return std::nullopt;
  }
  const OdeRuleEntry* entry = EntryOf(card.id, qoi);
  if (entry == nullptr || entry->order != card.order) {
    return std::nullopt;
  }
  const double factor = entry->regime_factor.at(regime);
  const std::optional<double> asymptotic = Asymptotic(*entry, query.epsilon);
  if (factor == kNoFactor || !asymptotic) {
    return std::nullopt;
  }
  const double fine_step =
      (query.end - query.start) / (2.0 * static_cast<double>(coarse_steps));
  double power = 1.0;
  for (std::uint64_t i = 0; i < card.order; ++i) {
    power *= fine_step;
  }
  return estimator.safety_factor * *asymptotic * factor * power;
}

// The first estimator of a card the selection relies on, of a class that
// can establish a target; null if none.
const CardEstimator* EstimatorOf(const MethodCard& card) {
  for (const CardEstimator& estimator : card.estimators) {
    if ((estimator.evidence_class == "Posterior estimate" ||
         estimator.evidence_class == "Certified bound") &&
        !SelectionEstimatorOf(estimator.id).empty()) {
      return &estimator;
    }
  }
  return nullptr;
}

Status CheckQuery(const OdeSelectQuery& query) {
  if (query.model.empty() || !Usable(query.epsilon) ||
      !std::isfinite(query.start) || !std::isfinite(query.end) ||
      !std::isfinite(query.initial_value) || !(query.end > query.start) ||
      !std::isfinite(query.end - query.start) || query.devices.empty() ||
      query.targets.empty()) {
    return Status(ErrorCode::kInvalidArgument,
                  "engine.select: the query needs a model, a finite positive "
                  "epsilon, a finite ordered interval, a finite initial "
                  "value, a device and a target");
  }
  bool seen[2] = {false, false};
  for (const SelectTarget& target : query.targets) {
    if (SelectQoiName(target.qoi).empty() || !Usable(target.tolerance)) {
      return Status(ErrorCode::kInvalidArgument,
                    "engine.select: a target needs a known QoI and a finite "
                    "positive tolerance");
    }
    bool& qoi_seen = seen[static_cast<std::size_t>(target.qoi)];
    if (qoi_seen) {
      return Status(ErrorCode::kInvalidArgument,
                    "engine.select: a QoI is targeted twice");
    }
    qoi_seen = true;
  }
  return Status::Ok();
}

// The candidates of one admitted card.
Status AddCandidates(const MethodCard& card, std::size_t card_index,
                     const CardEstimator& estimator,
                     const OdeSelectQuery& query, OdeSelection& selection) {
  const double length = query.end - query.start;
  for (std::uint64_t k = 0; k <= kLadder.k_max; ++k) {
    OdeCandidate candidate;
    candidate.card = card.id;
    candidate.card_index = card_index;
    candidate.estimator = SelectionEstimatorOf(estimator.id);
    candidate.coarse_steps = kLadder.base << k;
    candidate.step_over_scale =
        StepOverScale(length, query.epsilon, candidate.coarse_steps);
    candidate.regime = SelectRegime(candidate.step_over_scale);
    for (const std::uint64_t steps :
         {candidate.coarse_steps, 2 * candidate.coarse_steps}) {
      const Result<OdeWorkCounts> work = PredictOdeWork(card, steps);
      if (!work.ok()) {
        return work.status();
      }
      if (Status status = Add(candidate.predicted_work, *work); !status.ok()) {
        return status;
      }
    }
    candidate.weighted_work = WeightedWork(candidate.predicted_work, kWeights);
    bool applicable = true;
    for (const CardPredicate& condition : estimator.applicability) {
      applicable =
          applicable && PredicateHolds(condition, candidate.coarse_steps,
                                       candidate.step_over_scale);
    }
    std::vector<double> estimates;
    estimates.reserve(query.targets.size());
    bool miss = false;
    for (const SelectTarget& target : query.targets) {
      const std::optional<double> estimate =
          Predict(card, estimator, query, target.qoi, candidate.coarse_steps,
                  candidate.regime);
      if (!estimate) {
        estimates.clear();
        break;
      }
      estimates.push_back(*estimate);
      miss = miss || !(*estimate <= target.tolerance);
    }
    if (card.max_step_over_scale &&
        !(candidate.step_over_scale < *card.max_step_over_scale)) {
      candidate.exclusion = SelectExclusion::kUnstable;
    } else if (!applicable) {
      candidate.exclusion = SelectExclusion::kNotApplicable;
    } else if (estimates.empty()) {
      candidate.exclusion = SelectExclusion::kOutsideCalibration;
    } else if (miss) {
      candidate.exclusion = SelectExclusion::kPredictedMiss;
    }
    candidate.predicted_estimates = std::move(estimates);
    selection.candidates.push_back(std::move(candidate));
  }
  return Status::Ok();
}

}  // namespace
}  // namespace internal_engine_select

std::string_view SelectQoiName(SelectQoi qoi) noexcept {
  switch (qoi) {
    case SelectQoi::kEndpoint:
      return "endpoint";
    case SelectQoi::kSampledMax:
      return "sampled_max";
  }
  return {};
}

WorkWeights OdeWorkWeights() noexcept {
  return internal_engine_select::kWeights;
}

std::string_view OdeWorkWeightsSource() noexcept {
  return internal_engine_select::kWeightsSource;
}

double WeightedWork(const OdeWorkCounts& counts,
                    const WorkWeights& weights) noexcept {
  return (weights.rhs_evaluations *
          static_cast<double>(counts.rhs_evaluations)) +
         (weights.jacobian_evaluations *
          static_cast<double>(counts.jacobian_evaluations)) +
         (weights.linear_solves * static_cast<double>(counts.linear_solves));
}

std::uint64_t OdeRuleNewtonIterations() noexcept {
  return internal_engine_select::kNewtonIterations;
}

StepLadder OdeRuleLadder() noexcept { return internal_engine_select::kLadder; }

Result<OdeWorkCounts> PredictOdeWork(const MethodCard& card,
                                     std::uint64_t steps) noexcept {
  namespace internal = internal_engine_select;
  constexpr std::uint64_t kMax = std::numeric_limits<std::uint64_t>::max();
  const CardWork& per_step = card.work_per_step;
  const std::optional<std::uint64_t> iterations =
      internal::Times(per_step.nonlinear_solves, internal::kNewtonIterations);
  if (!iterations || per_step.rhs_evaluations > kMax - *iterations ||
      per_step.jacobian_evaluations > kMax - *iterations) {
    return Status(ErrorCode::kOverflow, "engine.select: work overflows");
  }
  const std::uint64_t per_step_counts[] = {
      1,
      per_step.rhs_evaluations + *iterations,
      per_step.jacobian_evaluations + *iterations,
      per_step.nonlinear_solves,
      *iterations,
      *iterations};
  std::uint64_t counts[std::size(per_step_counts)] = {};
  for (std::size_t i = 0; i < std::size(per_step_counts); ++i) {
    const std::optional<std::uint64_t> count =
        internal::Times(steps, per_step_counts[i]);
    if (!count) {
      return Status(ErrorCode::kOverflow, "engine.select: work overflows");
    }
    counts[i] = *count;
  }
  OdeWorkCounts work;
  work.steps = counts[0];
  work.rhs_evaluations = counts[1];
  work.jacobian_evaluations = counts[2];
  work.nonlinear_solves = counts[3];
  work.newton_iterations = counts[4];
  work.linear_solves = counts[5];
  return work;
}

std::span<const OdeRuleEntry> OdeRuleConstants() noexcept {
  return internal_engine_select::kConstants;
}

std::size_t SelectRegime(double step_over_scale) noexcept {
  if (step_over_scale < internal_engine_select::kNonStiffBelow) {
    return 0;
  }
  if (step_over_scale <= internal_engine_select::kStiffAbove) {
    return 1;
  }
  return 2;
}

std::span<const std::string_view> SelectionEstimators() noexcept {
  return internal_engine_select::kEstimators;
}

std::string_view SelectionEstimatorOf(
    std::string_view card_estimator) noexcept {
  if (card_estimator == "global_step_doubling") {
    return internal_engine_select::kStepDoubling;
  }
  return {};
}

std::string_view SelectExclusionName(SelectExclusion exclusion) noexcept {
  switch (exclusion) {
    case SelectExclusion::kNone:
      return {};
    case SelectExclusion::kNotApplicable:
      return "not_applicable";
    case SelectExclusion::kUnstable:
      return "unstable";
    case SelectExclusion::kOutsideCalibration:
      return "outside_calibration";
    case SelectExclusion::kPredictedMiss:
      return "predicted_miss";
  }
  return {};
}

Result<OdeSelection> SelectOde(std::span<const MethodCard> cards,
                               const OdeSelectQuery& query) noexcept {
  namespace internal = internal_engine_select;
  if (Status status = internal::CheckQuery(query); !status.ok()) {
    return status;
  }
  const CardQuery card_query{query.model, query.epsilon,
                             query.end - query.start, query.devices};
  Result<std::vector<CardDecision>> filter =
      FilterMethodCards(cards, card_query);
  if (!filter.ok()) {
    return filter.status();
  }
  try {
    OdeSelection selection;
    selection.filter = std::move(filter).value();
    selection.weights = internal::kWeights;
    selection.weights_source = std::string(internal::kWeightsSource);
    for (std::size_t i = 0; i < cards.size(); ++i) {
      if (selection.filter[i].reason != CardFilterReason::kAdmitted) {
        continue;
      }
      const CardEstimator* estimator = internal::EstimatorOf(cards[i]);
      if (estimator == nullptr) {
        continue;
      }
      if (Status status = internal::AddCandidates(cards[i], i, *estimator,
                                                  query, selection);
          !status.ok()) {
        return status;
      }
    }
    for (std::size_t i = 0; i < selection.candidates.size(); ++i) {
      const OdeCandidate& candidate = selection.candidates[i];
      if (candidate.exclusion == SelectExclusion::kNone &&
          (!selection.chosen ||
           candidate.weighted_work <
               selection.candidates[*selection.chosen].weighted_work)) {
        selection.chosen = i;
      }
    }
    return selection;
  } catch (const std::bad_alloc&) {
    return internal::OutOfMemory();
  }
}

}  // namespace imce
