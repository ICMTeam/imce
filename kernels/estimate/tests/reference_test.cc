// SPDX-License-Identifier: Apache-2.0
// kernels.estimate against the frozen references of benchmark A
// (benchmarks/references/A, CTX-REF-A): every frozen step-doubling case is
// estimated by EstimateStepDoubling() on observations of kernels.time
// solutions (the observation operator, linear interpolation included, is
// written here), the true errors come from the exact solution, and the
// results are compared with the reference script's. Then the effectivity
// per regime on the test split with safety factors set on the calibration
// split (E3), and the false successes and false failures of the test
// requests (E4).
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "gtest/gtest.h"
#include "imce/foundation/array/array.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/io/file.h"
#include "imce/foundation/io/json.h"
#include "imce/foundation/io/sha256.h"
#include "imce/foundation/linalg/blas1.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/algebra/dense.h"
#include "imce/kernels/estimate/step_doubling.h"
#include "imce/kernels/estimate/work.h"
#include "imce/kernels/time/integrate.h"
#include "imce/kernels/time/method.h"
#include "imce/kernels/time/step.h"

namespace imce {
namespace {

// The largest file read (expected.json has about 0.2 MB).
constexpr std::size_t kMaxBytes = std::size_t{64} << 20U;

std::filesystem::path Repository(std::string_view relative) {
  return std::filesystem::path(IMCE_ESTIMATE_REPOSITORY) / relative;
}

Json ReadJson(std::string_view relative) {
  Result<Json> json = ReadJsonFile(Repository(relative), kMaxBytes);
  EXPECT_TRUE(json.ok()) << relative << ": " << json.status().message();
  return json.ok() ? std::move(json).value() : Json();
}

const Json& Member(const Json& object, std::string_view key) {
  const Result<const Json*> found = object.Find(key);
  EXPECT_TRUE(found.ok()) << key;
  static const Json null_json;
  return found.ok() ? **found : null_json;
}

std::string Text(const Json& object, std::string_view key) {
  const Result<std::string_view> text = Member(object, key).AsString();
  EXPECT_TRUE(text.ok()) << key;
  return text.ok() ? std::string(*text) : std::string();
}

double Number(const Json& object, std::string_view key) {
  const Result<double> number = Member(object, key).AsNumber();
  EXPECT_TRUE(number.ok()) << key;
  return number.ok() ? *number : std::nan("");
}

std::int64_t Integer(const Json& object, std::string_view key) {
  const Result<std::int64_t> number = Member(object, key).AsInt64();
  EXPECT_TRUE(number.ok()) << key;
  return number.ok() ? *number : -1;
}

bool Boolean(const Json& object, std::string_view key) {
  const Result<bool> value = Member(object, key).AsBool();
  EXPECT_TRUE(value.ok()) << key;
  return value.ok() && *value;
}

std::string FileSha256(std::string_view relative) {
  const Result<std::string> text =
      ReadTextFile(Repository(relative), kMaxBytes);
  EXPECT_TRUE(text.ok()) << relative;
  const Result<std::string> hex = ToHex(ComputeSha256(*text));
  EXPECT_TRUE(hex.ok());
  return *hex;
}

// The files read are the frozen ones estimate.json and ref-A.json name.
TEST(FrozenReferencesA, AreTheFilesEstimateJsonRecords) {
  const Json ref_a = ReadJson("research/interfaces/ref-A.json");
  const Json estimate = ReadJson("research/interfaces/estimate.json");
  EXPECT_EQ(Text(estimate, "reference_sha256"), Text(ref_a, "sha256"));
  EXPECT_EQ(Text(estimate, "reference_path"), "benchmarks/references/A");
  EXPECT_EQ(Text(ref_a, "path"), "benchmarks/references/A");
  const Json& files = Member(estimate, "reference_files");
  ASSERT_EQ(files.size(), 2U);
  for (const std::string_view name : {"cases.json", "expected.json"}) {
    const std::string digest =
        FileSha256(std::string("benchmarks/references/A/") += name);
    EXPECT_EQ(Text(files, name), digest) << name;
    EXPECT_EQ(Text(Member(ref_a, "files"), name), digest) << name;
  }
  const Json& estimators = Member(estimate, "estimators");
  ASSERT_EQ(estimators.size(), 1U);
  EXPECT_EQ(*(*estimators.At(0))->AsString(), "step_doubling");
}

// The enumerator of each frozen method id (written here).
OdeMethod MethodNamed(std::string_view id) {
  if (id == "forward_euler") {
    return OdeMethod::kForwardEuler;
  }
  if (id == "backward_euler") {
    return OdeMethod::kBackwardEuler;
  }
  if (id == "heun_euler_21") {
    return OdeMethod::kHeunEuler21;
  }
  ADD_FAILURE() << "unknown method " << id;
  return OdeMethod::kForwardEuler;
}

double Exact(double t, double eps) { return std::cos(t) + std::exp(-t / eps); }

// The frozen observation set of one eps: the times, and each time's exact
// rational p/q.
struct ObservationSet {
  std::vector<double> t;
  std::vector<std::pair<std::int64_t, std::int64_t>> exact;
};

ObservationSet ReadObservationSet(const Json& expected,
                                  const std::string& eps) {
  const Json& set = Member(Member(expected, "observation_sets"), eps);
  const Json& times = Member(set, "t");
  const Json& exact = Member(set, "t_exact");
  ObservationSet out;
  EXPECT_EQ(times.size(), exact.size());
  EXPECT_EQ(static_cast<std::int64_t>(times.size()), Integer(set, "count"));
  for (std::size_t i = 0; i < times.size(); ++i) {
    out.t.push_back(*(*times.At(i))->AsNumber());
    const std::string rational(*(*exact.At(i))->AsString());
    const std::size_t slash = rational.find('/');
    out.exact.emplace_back(std::stoll(rational.substr(0, slash)),
                           std::stoll(rational.substr(slash + 1)));
  }
  return out;
}

// The time levels u_0..u_N of N uniform steps of problem A on [0, 1].
std::vector<double> Solve(OdeMethod method, double eps, std::int64_t n) {
  const auto rhs = [eps](double t, const VectorView& u,
                         const VectorView& f) noexcept {
    f(0) = (-(u(0) - std::cos(t)) / eps) - std::sin(t);
    return Status::Ok();
  };
  const auto jacobian = [eps](double, const VectorView&,
                              const MatrixView& j) noexcept {
    j(0, 0) = -1.0 / eps;
    return Status::Ok();
  };
  OdeStepOptions options;
  options.relaxation_time = eps;
  Result<TimeWorkspace> workspace = CreateTimeWorkspace(1, 50);
  Result<Array<double, 1>> u =
      CreateArray<double>(MemorySpace::kHost, *MakeExtents(1));
  Result<Array<double, 2>> levels =
      CreateArray<double>(MemorySpace::kHost, *MakeExtents(n + 1, 1));
  EXPECT_TRUE(workspace.ok() && u.ok() && levels.ok());
  u->view()(0) = 2.0;
  const MatrixView view = levels->view();
  TimeWork work;
  const Status status =
      IntegrateUniform(method, rhs, jacobian, 0.0, 1.0, n, u->view(), options,
                       *workspace, &view, work);
  EXPECT_TRUE(status.ok()) << status.message();
  std::vector<double> out(static_cast<std::size_t>(n + 1));
  for (std::int64_t i = 0; i <= n; ++i) {
    out[static_cast<std::size_t>(i)] = view(i, 0);
  }
  return out;
}

// The observation operator of the test: the endpoint value, or the values
// at the observation times by linear interpolation between time levels.
std::vector<double> Observe(const std::vector<double>& levels, bool endpoint,
                            const ObservationSet& set) {
  const auto n = static_cast<std::int64_t>(levels.size()) - 1;
  if (endpoint) {
    return {levels.back()};
  }
  std::vector<double> out;
  for (const auto& [p, q] : set.exact) {
    // x = t N = p N / q: index floor(x), at most N - 1, and weight x - i.
    std::int64_t i = (p * n) / q;
    std::int64_t remainder = (p * n) % q;
    if (i == n) {
      i = n - 1;
      remainder = q;
    }
    const double w = static_cast<double>(remainder) / static_cast<double>(q);
    out.push_back((levels[static_cast<std::size_t>(i)] * (1.0 - w)) +
                  (levels[static_cast<std::size_t>(i + 1)] * w));
  }
  return out;
}

// An observation operator over observations computed beforehand: copies
// the one of `steps`, or fails (kInternal) for a resolution not computed.
struct Precomputed {
  const std::map<std::int64_t, std::vector<double>>* observations = nullptr;

  Status operator()(std::int64_t steps,
                    const ObservationView& out) const noexcept {
    const auto found = observations->find(steps);
    if (found == observations->end() ||
        static_cast<extent_t>(found->second.size()) != out.size()) {
      return Status(ErrorCode::kInternal, "no observation of these steps");
    }
    for (extent_t i = 0; i < out.size(); ++i) {
      out(i) = found->second[static_cast<std::size_t>(i)];
    }
    return Status::Ok();
  }
};

// The rounding budget of N steps: one rounding unit of a state of size
// about 1 per step.
double RoundingBudget(std::int64_t n) {
  return static_cast<double>(n) * std::ldexp(1.0, -52);
}

// One frozen estimator case, as estimated here and as frozen.
struct Estimated {
  std::string id;
  std::string split;
  std::string regime;
  std::string method;
  std::string eps;
  std::int64_t n = 0;
  bool endpoint = false;
  bool available = false;
  // Clear of rounding: difference and true error each above 100 times the
  // rounding budget of the fine solution.
  bool clear = false;
  int order = 0;
  double estimate = 0.0;  // s = 1
  double true_error = 0.0;
  double frozen_estimate = 0.0;
  double frozen_true_error = 0.0;
};

double Median(std::vector<double> values) {
  std::sort(values.begin(), values.end());
  const std::size_t n = values.size();
  return (n % 2 == 1) ? values[n / 2]
                      : 0.5 * (values[(n / 2) - 1] + values[n / 2]);
}

struct Summary {
  std::size_t count = 0;
  double min = 0.0;
  double median = 0.0;
  double max = 0.0;
};

Summary Summarize(const std::vector<double>& values) {
  if (values.empty()) {
    return {};
  }
  return {values.size(), *std::min_element(values.begin(), values.end()),
          Median(values), *std::max_element(values.begin(), values.end())};
}

void ExpectClose(double imce, double frozen, const std::string& what) {
  EXPECT_LE(std::fabs(imce - frozen), 1.0e-6 * std::fabs(frozen)) << what;
}

// The frozen files and the solutions computed so far, each (method, eps,
// N) solved once.
struct Frozen {
  Json cases = ReadJson("benchmarks/references/A/cases.json");
  Json expected = ReadJson("benchmarks/references/A/expected.json");
  std::map<std::string, ObservationSet> sets;
  std::map<std::tuple<std::string, std::string, std::int64_t>,
           std::vector<double>>
      solutions;

  // Orders as frozen in cases.json.
  [[nodiscard]] std::map<std::string, int> Orders() const {
    std::map<std::string, int> orders;
    const Json& methods = Member(cases, "methods");
    for (std::size_t i = 0; i < methods.size(); ++i) {
      orders[Text(**methods.At(i), "id")] =
          static_cast<int>(Integer(**methods.At(i), "order"));
    }
    return orders;
  }

  const ObservationSet& Set(const std::string& eps) {
    if (!sets.contains(eps)) {
      sets.emplace(eps, ReadObservationSet(expected, eps));
    }
    return sets.at(eps);
  }

  const std::vector<double>& Levels(const std::string& method,
                                    const std::string& eps, std::int64_t n) {
    const auto key = std::make_tuple(method, eps, n);
    if (!solutions.contains(key)) {
      solutions.emplace(key, Solve(MethodNamed(method), std::stod(eps), n));
    }
    return solutions.at(key);
  }
};

// The identity of a frozen case.
Estimated ReadCase(const Json& entry,
                   const std::map<std::string, int>& orders) {
  Estimated e;
  e.id = Text(entry, "id");
  e.split = Text(entry, "split");
  e.regime = Text(entry, "regime");
  e.method = Text(entry, "method");
  e.eps = Text(entry, "epsilon");
  e.n = Integer(entry, "N_coarse");
  e.endpoint = Text(entry, "observation") == "endpoint";
  e.order = orders.at(e.method);
  EXPECT_EQ(Integer(entry, "order"), e.order) << e.id;
  EXPECT_EQ(Integer(entry, "N_fine"), 2 * e.n) << e.id;
  return e;
}

// A1: the counterexample is estimated pointwise, not as the zero
// difference of the peaks.
void CheckCounterexample(const Estimated& e, const std::vector<double>& coarse,
                         const std::vector<double>& fine, double difference) {
  const double peak_coarse = *std::max_element(coarse.begin(), coarse.end());
  const double peak_fine = *std::max_element(fine.begin(), fine.end());
  EXPECT_EQ(peak_coarse, 2.0);
  EXPECT_EQ(peak_fine, 2.0);
  EXPECT_EQ(std::round(difference * 1.0e6), 484094.0);
  EXPECT_EQ(std::round(e.true_error * 1.0e6), 903174.0);
  EXPECT_GT(e.estimate, 0.48);
  std::printf(
      "counterexample: peaks %.17g and %.17g, estimate %.9f, true error "
      "%.9f\n",
      peak_coarse, peak_fine, e.estimate, e.true_error);
}

// An available case: the true error from the exact solution, and the
// comparison with the reference script's numbers.
void CheckAvailable(Estimated& e, const Json& entry, double difference,
                    const std::map<std::int64_t, std::vector<double>>& observed,
                    const ObservationSet& set) {
  const double eps = std::stod(e.eps);
  const std::vector<double>& fine = observed.at(2 * e.n);
  for (std::size_t i = 0; i < fine.size(); ++i) {
    const double t = e.endpoint ? 1.0 : set.t[i];
    e.true_error = std::fmax(e.true_error, std::fabs(fine[i] - Exact(t, eps)));
  }
  e.frozen_estimate = Number(entry, "estimate");
  e.frozen_true_error = Number(entry, "true_error_fine");
  // The C++ and Python solutions round differently: each observation is
  // within one rounding unit per step (N 2^-52) plus 1e-9 relative.
  const double budget = RoundingBudget(2 * e.n);
  EXPECT_LE(std::fabs(difference - Number(entry, "difference")),
            (2.0 * budget) + (1.0e-9 * difference))
      << e.id;
  EXPECT_EQ(e.estimate, difference / (std::ldexp(1.0, e.order) - 1.0)) << e.id;
  EXPECT_LE(std::fabs(e.true_error - e.frozen_true_error),
            budget + (1.0e-9 * e.true_error))
      << e.id;
  e.clear = std::fmin(difference, e.true_error) > 100.0 * budget;
  if (e.id == "A-EST-backward_euler-0p001-10-sampled_max") {
    CheckCounterexample(e, observed.at(e.n), fine, difference);
  }
}

// One frozen case estimated with s = 1 on observations of kernels.time
// solutions.
Estimated EstimateCase(const Json& entry,
                       const std::map<std::string, int>& orders,
                       Frozen& frozen) {
  Estimated e = ReadCase(entry, orders);
  const ObservationSet& set = frozen.Set(e.eps);
  const double eps = std::stod(e.eps);
  const OdeMethod method = MethodNamed(e.method);
  StepDoublingRequest request;
  request.order = e.order;
  request.coarse_steps = e.n;
  request.coarse_stable =
      IsStableStep(method, 1.0 / static_cast<double>(e.n), eps);
  request.fine_stable =
      IsStableStep(method, 1.0 / static_cast<double>(2 * e.n), eps);
  // The observations of the stable resolutions only.
  std::map<std::int64_t, std::vector<double>> observed;
  for (const std::int64_t n : {e.n, 2 * e.n}) {
    if (IsStableStep(method, 1.0 / static_cast<double>(n), eps)) {
      observed[n] = Observe(frozen.Levels(e.method, e.eps, n), e.endpoint, set);
    }
  }
  Precomputed observe{&observed};
  Result<EstimateWorkspace> workspace = CreateEstimateWorkspace(
      e.endpoint ? 1 : static_cast<extent_t>(set.t.size()));
  EXPECT_TRUE(workspace.ok());
  ErrorAssessment assessment;
  EstimateWork work;
  const Status status =
      EstimateStepDoubling(request, observe, *workspace, assessment, work);
  EXPECT_TRUE(status.ok()) << e.id << ": " << status.message();
  e.available = assessment.available();
  // A3: exactly the frozen unstable cases are unavailable, with no number
  // and no observation.
  EXPECT_EQ(e.available, Boolean(entry, "explicit_stable")) << e.id;
  if (!e.available) {
    EXPECT_EQ(assessment.reason(), UnavailableReason::kCoarseUnstable) << e.id;
    EXPECT_EQ(assessment.estimate(), std::nullopt) << e.id;
    EXPECT_EQ(work.observations, 0U) << e.id;
    EXPECT_EQ(work.unavailable, 1U) << e.id;
    return e;
  }
  EXPECT_EQ(work.observations, 2U) << e.id;
  EXPECT_EQ(work.observed_values,
            2U * static_cast<std::uint64_t>(workspace->values()))
      << e.id;
  EXPECT_EQ(work.assessments, 1U) << e.id;
  const std::optional<double> estimate = assessment.estimate();
  const std::optional<double> difference = assessment.difference();
  if (!estimate.has_value() || !difference.has_value()) {
    ADD_FAILURE() << e.id << ": available without a number";
    return e;
  }
  e.estimate = *estimate;
  CheckAvailable(e, entry, *difference, observed, set);
  return e;
}

std::vector<Estimated> EstimateEveryFrozenCase() {
  Frozen frozen;
  const std::map<std::string, int> orders = frozen.Orders();
  const Json& cases = Member(frozen.expected, "estimator_cases");
  std::vector<Estimated> out;
  out.reserve(cases.size());
  for (std::size_t row = 0; row < cases.size(); ++row) {
    out.push_back(EstimateCase(**cases.At(row), orders, frozen));
  }
  return out;
}

// Every frozen case, estimated once for the tests below.
const std::vector<Estimated>& AllEstimated() {
  static const std::vector<Estimated> estimated = EstimateEveryFrozenCase();
  return estimated;
}

TEST(FrozenReferencesA, StepDoublingOnEveryFrozenCase) {
  const std::vector<Estimated>& estimated = AllEstimated();
  ASSERT_EQ(estimated.size(), 336U);
  int available = 0;
  int clear = 0;
  for (const Estimated& e : estimated) {
    available += static_cast<int>(e.available);
    clear += static_cast<int>(e.clear);
  }
  std::printf(
      "frozen estimator cases: %zu, %d available, %d unavailable, "
      "%d clear of rounding\n",
      estimated.size(), available,
      static_cast<int>(estimated.size()) - available, clear);
  EXPECT_EQ(available, 300);
}

// E3 and E4: safety factors per regime set on the calibration split; the
// effectivity per regime and the decisions on the test split.
TEST(FrozenReferencesA, EffectivityAndDecisionsOnTheTestSplit) {
  const std::vector<Estimated>& estimated = AllEstimated();
  const std::vector<std::string> regimes = {"non_stiff", "near_one", "stiff"};
  // s_regime = max(1, 1 / min effectivity) over the calibration cases of the
  // regime clear of rounding; the same from the frozen numbers.
  std::map<std::string, double> safety;
  std::map<std::string, double> frozen_safety;
  for (const std::string& regime : regimes) {
    double least = 0.0;
    double frozen_least = 0.0;
    int count = 0;
    for (const Estimated& e : estimated) {
      if (e.split != "calibration" || e.regime != regime || !e.clear) {
        continue;
      }
      const double effectivity = e.estimate / e.true_error;
      const double frozen = e.frozen_estimate / e.frozen_true_error;
      least = (count == 0) ? effectivity : std::fmin(least, effectivity);
      frozen_least = (count == 0) ? frozen : std::fmin(frozen_least, frozen);
      ++count;
    }
    ASSERT_GT(count, 0) << regime;
    safety[regime] = std::fmax(1.0, 1.0 / least);
    frozen_safety[regime] = std::fmax(1.0, 1.0 / frozen_least);
    ExpectClose(safety[regime], frozen_safety[regime], regime);
    std::printf("calibration %s: %d cases, safety %.6f\n", regime.c_str(),
                count, safety[regime]);
  }
  // The test split, calibrated: each applicable case estimated again with
  // its regime's safety factor.
  std::map<std::string, double> calibrated;  // id -> s eta
  for (const Estimated& e : estimated) {
    if (e.split != "test" || !e.available) {
      continue;
    }
    calibrated[e.id] = safety.at(e.regime) * e.estimate;
  }
  for (const std::string& regime : regimes) {
    std::vector<double> raw;
    std::vector<double> scaled;
    std::vector<double> frozen_raw;
    std::vector<double> frozen_scaled;
    for (const Estimated& e : estimated) {
      if (e.split != "test" || e.regime != regime || !e.clear) {
        continue;
      }
      raw.push_back(e.estimate / e.true_error);
      scaled.push_back(calibrated.at(e.id) / e.true_error);
      frozen_raw.push_back(e.frozen_estimate / e.frozen_true_error);
      frozen_scaled.push_back(frozen_safety.at(regime) * e.frozen_estimate /
                              e.frozen_true_error);
    }
    const Summary r = Summarize(raw);
    const Summary s = Summarize(scaled);
    const Summary fr = Summarize(frozen_raw);
    const Summary fs = Summarize(frozen_scaled);
    ASSERT_GT(r.count, 0U) << regime;
    for (const auto& [mine, theirs, what] :
         {std::make_tuple(r.min, fr.min, "raw min"),
          std::make_tuple(r.median, fr.median, "raw median"),
          std::make_tuple(r.max, fr.max, "raw max"),
          std::make_tuple(s.min, fs.min, "calibrated min"),
          std::make_tuple(s.median, fs.median, "calibrated median"),
          std::make_tuple(s.max, fs.max, "calibrated max")}) {
      ExpectClose(mine, theirs, regime + " " + what);
    }
    std::printf(
        "test %s: %zu cases; effectivity min/median/max %.4f/%.4f/%.4f "
        "(s = 1), %.4f/%.4f/%.4f (calibrated)\n",
        regime.c_str(), r.count, r.min, r.median, r.max, s.min, s.median,
        s.max);
  }
  // E4: the decisions of the test requests over every test pair (method,
  // N) at the request's eps, by calibrated estimates against the true
  // errors; the same from the frozen numbers.
  const Json cases = ReadJson("benchmarks/references/A/cases.json");
  const Json& requests = Member(cases, "requests");
  std::map<std::string, const Estimated*> by_id;
  for (const Estimated& e : estimated) {
    by_id[e.id] = &e;
  }
  int decided = 0;
  int unavailable = 0;
  int false_success = 0;
  int false_failure = 0;
  int frozen_false_success = 0;
  int frozen_false_failure = 0;
  for (std::size_t i = 0; i < requests.size(); ++i) {
    const Json& request = **requests.At(i);
    if (Text(request, "split") != "test") {
      continue;
    }
    const std::string eps = Text(request, "epsilon");
    const std::string target = Text(request, "target");
    const Json& tolerances = Member(request, "tolerances");
    const bool wants_endpoint = target != "sampled_max";
    const bool wants_sampled = target != "endpoint";
    const double endpoint_tol =
        wants_endpoint ? Number(tolerances, "endpoint_abs") : 0.0;
    const double sampled_tol =
        wants_sampled ? Number(tolerances, "sampled_max_abs") : 0.0;
    int request_fs = 0;
    int request_ff = 0;
    for (const Estimated& e : estimated) {
      if (e.split != "test" || e.eps != eps || !e.endpoint) {
        continue;
      }
      // The pair's sampled-maximum case.
      std::string sampled_id = e.id;
      sampled_id.replace(sampled_id.rfind("endpoint"), 8, "sampled_max");
      const Estimated& s = *by_id.at(sampled_id);
      if (!e.available) {
        EXPECT_FALSE(s.available);
        ++unavailable;
        continue;
      }
      ++decided;
      const double safety_e = safety.at(e.regime);
      const double frozen_safety_e = frozen_safety.at(e.regime);
      const bool claimed =
          (!wants_endpoint || calibrated.at(e.id) <= endpoint_tol) &&
          (!wants_sampled || calibrated.at(s.id) <= sampled_tol);
      const bool met = (!wants_endpoint || e.true_error <= endpoint_tol) &&
                       (!wants_sampled || s.true_error <= sampled_tol);
      const bool frozen_claimed =
          (!wants_endpoint ||
           frozen_safety_e * e.frozen_estimate <= endpoint_tol) &&
          (!wants_sampled ||
           frozen_safety_e * s.frozen_estimate <= sampled_tol);
      const bool frozen_met =
          (!wants_endpoint || e.frozen_true_error <= endpoint_tol) &&
          (!wants_sampled || s.frozen_true_error <= sampled_tol);
      EXPECT_EQ(safety_e * e.estimate, calibrated.at(e.id));
      request_fs += static_cast<int>(claimed && !met);
      request_ff += static_cast<int>(!claimed && met);
      frozen_false_success += static_cast<int>(frozen_claimed && !frozen_met);
      frozen_false_failure += static_cast<int>(!frozen_claimed && frozen_met);
    }
    false_success += request_fs;
    false_failure += request_ff;
    std::printf("%s (eps %s, %s): %d false successes, %d false failures\n",
                Text(request, "id").c_str(), eps.c_str(), target.c_str(),
                request_fs, request_ff);
  }
  std::printf(
      "test requests: %d decisions, %d pairs unavailable, %d false "
      "successes, %d false failures\n",
      decided, unavailable, false_success, false_failure);
  EXPECT_EQ(false_success, frozen_false_success);
  EXPECT_EQ(false_failure, frozen_false_failure);
  EXPECT_GT(decided, 0);
}

}  // namespace
}  // namespace imce
