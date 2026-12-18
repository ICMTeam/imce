// SPDX-License-Identifier: Apache-2.0
// The choice against the tested options (acceptance A2). For each of the 12
// frozen test requests of benchmark A (cases.json, split "test"), every
// option of the ladder, a method card of catalog/methods/ode and N coarse
// steps (N = 10 2^k, k = 0..13), is tried: Solve() of solvers.ode with N and
// with 2N steps on the frozen observation set. An option is feasible when the
// solve with N steps is accepted (a stable step), the estimator applies (its
// predicate on the card), and for every target the step-doubling estimate
// s max_i |O_N - O_2N| / (2^p - 1) of the finer solution and its true error
// against the exact solution cos t + exp(-t/eps) are both within the
// tolerance. Its work is the realised work of both solves weighted by the
// frozen weights of ode_rule.json. The test checks, for every request, that
// SelectOde() chooses a feasible option whose work is at most twice the
// least work of a feasible option, and prints the comparison; it does not
// require any method or any switch between methods. It also checks that
// Solve() refuses exactly the solves the stability rule refuses (explicit,
// r >= 2), that those charge nothing, that PredictOdeWork() equals the
// realised raw work of every accepted solve, and that for every candidate
// whose two solves are accepted, its predicted raw work and weighted work
// equal the realised work of the two, weighted here from the frozen weights
// of ode_rule.json.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "gtest/gtest.h"
#include "imce/engine/catalog/catalog.h"
#include "imce/engine/select/select.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/io/json.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/time/method.h"
#include "imce/kernels/time/step.h"
#include "imce/solvers/ode/relaxation.h"
#include "select_test_util.h"

namespace imce {
namespace {

using internal_engine_select_test::Element;
using internal_engine_select_test::Integer;
using internal_engine_select_test::Member;
using internal_engine_select_test::Number;
using internal_engine_select_test::OdeCards;
using internal_engine_select_test::ReadJson;
using internal_engine_select_test::Text;

ArrayView<double, 1> ViewOf(std::vector<double>& values) {
  const Result<Extents<1>> extents =
      MakeExtents(static_cast<extent_t>(values.size()));
  const Result<Layout<1>> layout = MakeLayout(*extents, LayoutLeft{});
  Result<ArrayView<double, 1>> view = MakeArrayView(
      View<double>(values.data(), static_cast<index_t>(values.size()),
                   MemorySpace::kHost),
      *layout);
  EXPECT_TRUE(view.ok());
  return *view;
}

// The kernels.time method of a card id (written here).
OdeMethod MethodOf(std::string_view card) {
  if (card == "ode.forward_euler") {
    return OdeMethod::kForwardEuler;
  }
  if (card == "ode.backward_euler") {
    return OdeMethod::kBackwardEuler;
  }
  EXPECT_EQ(card, "ode.heun_euler_21");
  return OdeMethod::kHeunEuler21;
}

double Exact(double t, double eps) { return std::cos(t) + std::exp(-t / eps); }

struct Run {
  bool ok = false;
  double endpoint = 0.0;
  std::vector<double> samples;
  OdeWorkCounts work;
};

Run SolveWith(const MethodCard& card, double eps, std::uint64_t steps,
              std::vector<double>& times) {
  RelaxationModel model;
  model.epsilon = eps;
  OdeStrategy strategy;
  strategy.method = MethodOf(card.id);
  strategy.steps = static_cast<std::int64_t>(steps);
  OdeContext context;
  context.sample_times = ViewOf(times);
  Run run;
  run.samples.assign(times.size(), 0.0);
  OdeSolution solution;
  solution.samples = ViewOf(run.samples);
  const Status status = Solve(model, strategy, context, solution);
  run.ok = status.ok();
  run.endpoint = solution.endpoint;
  const TimeWork& time = solution.time_work;
  run.work.steps = static_cast<std::uint64_t>(time.steps);
  run.work.rhs_evaluations = static_cast<std::uint64_t>(time.rhs_evaluations);
  run.work.jacobian_evaluations =
      static_cast<std::uint64_t>(time.jacobian_evaluations);
  run.work.nonlinear_solves =
      static_cast<std::uint64_t>(time.algebra.nonlinear_solves);
  run.work.newton_iterations =
      static_cast<std::uint64_t>(time.algebra.newton_iterations);
  run.work.linear_solves =
      static_cast<std::uint64_t>(time.algebra.linear_solves);
  return run;
}

void ExpectSameWork(const OdeWorkCounts& predicted,
                    const OdeWorkCounts& realised) {
  EXPECT_EQ(predicted.steps, realised.steps);
  EXPECT_EQ(predicted.rhs_evaluations, realised.rhs_evaluations);
  EXPECT_EQ(predicted.jacobian_evaluations, realised.jacobian_evaluations);
  EXPECT_EQ(predicted.nonlinear_solves, realised.nonlinear_solves);
  EXPECT_EQ(predicted.newton_iterations, realised.newton_iterations);
  EXPECT_EQ(predicted.linear_solves, realised.linear_solves);
}

// One tried option.
struct Option {
  std::string card;
  std::size_t card_index = 0;
  std::uint64_t steps = 0;
  bool admissible = false;     // stable, estimator applicable
  bool both_accepted = false;  // both solves accepted
  // Per QoI (endpoint, sampled_max): the estimate and the true error.
  double estimate[2] = {0.0, 0.0};
  double error[2] = {0.0, 0.0};
  double work = 0.0;
  OdeWorkCounts both;  // realised, both solves summed (when both accepted)
};

// The solves tried, accepted and refused (all four scales).
struct Calls {
  int accepted = 0;
  int refused = 0;
};

// The weighted work computed here from the frozen weights, independently
// of WeightedWork().
double Weighted(const OdeWorkCounts& counts, const WorkWeights& weights) {
  return (weights.rhs_evaluations *
          static_cast<double>(counts.rhs_evaluations)) +
         (weights.jacobian_evaluations *
          static_cast<double>(counts.jacobian_evaluations)) +
         (weights.linear_solves * static_cast<double>(counts.linear_solves));
}

// Whether Solve() must refuse n steps of a card at eps: an explicit method
// with r = (1/n)/eps not below 2 (CLM-ODE-SOLVE, written here).
bool MustRefuse(const MethodCard& card, std::uint64_t n, double eps) {
  return !card.implicit && !((1.0 / static_cast<double>(n)) / eps < 2.0);
}

// The frozen weights, read from ode_rule.json (not from the code).
WorkWeights FrozenWeights() {
  const Json rule = ReadJson("engine/select/calibration/ode_rule.json");
  const Json& weights = Member(rule, "weights");
  return {Number(Member(weights, "rhs_evaluations")),
          Number(Member(weights, "jacobian_evaluations")),
          Number(Member(weights, "linear_solves"))};
}

// Every option of the ladder for one eps.
std::vector<Option> TryAll(const std::vector<MethodCard>& cards, double eps,
                           std::vector<double>& times,
                           const WorkWeights& weights, Calls& calls) {
  std::vector<Option> options;
  for (std::size_t c = 0; c < cards.size(); ++c) {
    const MethodCard& card = cards[c];
    const CardEstimator& estimator = card.estimators.front();
    const double denominator =
        std::pow(2.0, static_cast<double>(card.order)) - 1.0;
    for (std::uint64_t k = 0; k <= 13; ++k) {
      Option option;
      option.card = card.id;
      option.card_index = c;
      option.steps = std::uint64_t{10} << k;
      const Run coarse = SolveWith(card, eps, option.steps, times);
      const Run fine = SolveWith(card, eps, 2 * option.steps, times);
      const double r = (1.0 / static_cast<double>(option.steps)) / eps;
      bool applies = true;
      for (const CardPredicate& condition : estimator.applicability) {
        applies = applies && PredicateHolds(condition, option.steps, r);
      }
      option.admissible = coarse.ok && fine.ok && applies;
      option.both_accepted = coarse.ok && fine.ok;
      if (option.both_accepted) {
        OdeWorkCounts& both = option.both;
        both.steps = coarse.work.steps + fine.work.steps;
        both.rhs_evaluations =
            coarse.work.rhs_evaluations + fine.work.rhs_evaluations;
        both.jacobian_evaluations =
            coarse.work.jacobian_evaluations + fine.work.jacobian_evaluations;
        both.nonlinear_solves =
            coarse.work.nonlinear_solves + fine.work.nonlinear_solves;
        both.newton_iterations =
            coarse.work.newton_iterations + fine.work.newton_iterations;
        both.linear_solves =
            coarse.work.linear_solves + fine.work.linear_solves;
        option.work = Weighted(both, weights);
      }
      // An accepted solve charges exactly the predicted work; a refused one
      // (only those the stability rule refuses) charges nothing.
      for (const auto& [run, n] : {std::pair{&coarse, option.steps},
                                   std::pair{&fine, 2 * option.steps}}) {
        EXPECT_EQ(run->ok, !MustRefuse(card, n, eps)) << card.id << " " << n;
        if (run->ok) {
          ++calls.accepted;
          const Result<OdeWorkCounts> predicted = PredictOdeWork(card, n);
          EXPECT_TRUE(predicted.ok());
          ExpectSameWork(predicted.ok() ? *predicted : OdeWorkCounts(),
                         run->work);
        } else {
          ++calls.refused;
          ExpectSameWork(OdeWorkCounts(), run->work);
        }
      }
      if (option.admissible) {
        double d_max = 0.0;
        double e_max = 0.0;
        for (std::size_t i = 0; i < times.size(); ++i) {
          d_max =
              std::max(d_max, std::abs(coarse.samples[i] - fine.samples[i]));
          e_max =
              std::max(e_max, std::abs(fine.samples[i] - Exact(times[i], eps)));
        }
        option.estimate[0] = estimator.safety_factor *
                             std::abs(coarse.endpoint - fine.endpoint) /
                             denominator;
        option.error[0] = std::abs(fine.endpoint - Exact(1.0, eps));
        option.estimate[1] = estimator.safety_factor * d_max / denominator;
        option.error[1] = e_max;
      }
      options.push_back(std::move(option));
    }
  }
  return options;
}

bool Feasible(const Option& option, std::span<const SelectTarget> targets) {
  if (!option.admissible) {
    return false;
  }
  return std::ranges::all_of(targets, [&](const SelectTarget& target) {
    const auto q = static_cast<std::size_t>(target.qoi);
    return option.estimate[q] <= target.tolerance &&
           option.error[q] <= target.tolerance;
  });
}

TEST(SelectTrials, ChoiceAgainstTheLowestWorkFeasibleTestedOption) {
  const Json cases = ReadJson("benchmarks/references/A/cases.json");
  const Json expected = ReadJson("benchmarks/references/A/expected.json");
  const std::vector<MethodCard> cards = OdeCards();
  ASSERT_EQ(cards.size(), 3U);
  const WorkWeights weights = FrozenWeights();
  const std::string_view devices[] = {"cpu"};
  std::map<std::string, std::vector<Option>> tried;
  Calls calls;
  int compared = 0;
  const Json& requests = Member(cases, "requests");
  int tested = 0;
  int optimal = 0;
  double worst_ratio = 0.0;
  std::printf(
      "request | eps | targets | choice | work | optimum | work | ratio\n");
  for (std::size_t i = 0; i < requests.size(); ++i) {
    const Json& request = Element(requests, i);
    if (Text(Member(request, "split")) != "test") {
      continue;
    }
    ++tested;
    const std::string id = Text(Member(request, "id"));
    SCOPED_TRACE(id);
    const std::string eps_text = Text(Member(request, "epsilon"));
    const double eps = std::stod(eps_text);
    std::vector<SelectTarget> targets;
    const Json& tolerances = Member(request, "tolerances");
    if (tolerances.Find("endpoint_abs").ok()) {
      targets.push_back(
          {SelectQoi::kEndpoint, Number(Member(tolerances, "endpoint_abs"))});
    }
    if (tolerances.Find("sampled_max_abs").ok()) {
      targets.push_back({SelectQoi::kSampledMax,
                         Number(Member(tolerances, "sampled_max_abs"))});
    }
    ASSERT_FALSE(targets.empty());
    if (!tried.contains(eps_text)) {
      const Json& set = Member(Member(expected, "observation_sets"), eps_text);
      const Json& t = Member(set, "t");
      std::vector<double> times;
      times.reserve(t.size());
      for (std::size_t j = 0; j < t.size(); ++j) {
        times.push_back(Number(Element(t, j)));
      }
      EXPECT_EQ(static_cast<std::int64_t>(times.size()),
                Integer(Member(set, "count")));
      tried[eps_text] = TryAll(cards, eps, times, weights, calls);
    }
    const std::vector<Option>& options = tried[eps_text];
    const Option* best = nullptr;
    for (const Option& option : options) {
      if (Feasible(option, targets) &&
          (best == nullptr || option.work < best->work)) {
        best = &option;
      }
    }
    ASSERT_NE(best, nullptr) << "no tested option is feasible";

    OdeSelectQuery query;
    query.model = "relaxation";
    query.epsilon = eps;
    query.devices = devices;
    query.targets = targets;
    const Result<OdeSelection> selection = SelectOde(cards, query);
    ASSERT_TRUE(selection.ok()) << selection.status().message();
    ASSERT_TRUE(selection->chosen.has_value()) << "no choice";
    // Every candidate whose solves were both accepted: its predicted raw
    // work is the realised work of both solves, counter by counter, and its
    // weighted work the weighted sum computed here.
    ASSERT_EQ(selection->candidates.size(), options.size());
    for (std::size_t c = 0; c < options.size(); ++c) {
      const OdeCandidate& candidate = selection->candidates[c];
      const Option& option = options[c];
      ASSERT_EQ(candidate.card, option.card);
      ASSERT_EQ(candidate.coarse_steps, option.steps);
      if (option.both_accepted) {
        ++compared;
        ExpectSameWork(candidate.predicted_work, option.both);
        EXPECT_EQ(candidate.weighted_work, option.work);
      }
    }
    const OdeCandidate& choice =
        selection->candidates.at(selection->chosen.value_or(0));
    const Option* chosen = nullptr;
    for (const Option& option : options) {
      if (option.card == choice.card && option.steps == choice.coarse_steps) {
        chosen = &option;
      }
    }
    ASSERT_NE(chosen, nullptr);
    EXPECT_TRUE(Feasible(*chosen, targets))
        << choice.card << " N " << choice.coarse_steps;
    // The predicted work of the choice is its realised work.
    EXPECT_EQ(choice.weighted_work, chosen->work);
    const double ratio = chosen->work / best->work;
    EXPECT_LE(ratio, 2.0);
    worst_ratio = std::max(worst_ratio, ratio);
    if (chosen->card == best->card && chosen->steps == best->steps) {
      ++optimal;
    }
    std::string names;
    for (const SelectTarget& target : targets) {
      names += std::string(names.empty() ? "" : "+") +
               std::string(SelectQoiName(target.qoi));
    }
    std::printf(
        "%s | %s | %s | %s N=%llu | %.17g | %s N=%llu | %.17g | %.17g\n",
        id.c_str(), eps_text.c_str(), names.c_str(), chosen->card.c_str(),
        static_cast<unsigned long long>(chosen->steps), chosen->work,
        best->card.c_str(), static_cast<unsigned long long>(best->steps),
        best->work, ratio);
  }
  EXPECT_EQ(tested, 12);
  // 4 scales, 3 cards, 14 N, 2 solves: 336 calls. Refused (r >= 2, explicit
  // only): at eps = 0.01, n = 10, 20, 40 (coarse) and 20, 40 (fine) for each
  // of the two explicit methods (10); at eps = 0.001, n = 10, .., 320
  // (coarse, 6) and 20, .., 320 (fine, 5), times two (22).
  EXPECT_EQ(calls.accepted, 304);
  // Candidates with both solves accepted, per request: 42 at eps = 1 and
  // 0.1, 42 - 6 at 0.01 and 42 - 12 at 0.001 (the refused coarse solves
  // above), three requests per scale: 3 (42 + 42 + 36 + 30) = 450.
  EXPECT_EQ(compared, 450);
  EXPECT_EQ(calls.refused, 32);
  std::printf(
      "test requests %d, choice = lowest-work feasible option in %d, "
      "largest work ratio %.17g; solves accepted %d, refused %d\n",
      tested, optimal, worst_ratio, calls.accepted, calls.refused);
}

}  // namespace
}  // namespace imce
