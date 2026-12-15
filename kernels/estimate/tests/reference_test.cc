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

// The relative part of the agreement with the reference script: its
// numbers are printed with 17 significant digits and computed in another
// order of operations; 1e-9 is far above that and far below every
// difference tested.
constexpr double kRelativeAgreement = 1.0e-9;
// The rounding filter's margin over the rounding budget (see
// ClearOfRounding()).
constexpr double kClearMargin = 100.0;
// The agreement of a statistic computed here with the same statistic of
// the frozen numbers (see ExpectClose()).
constexpr double kStatisticAgreement = 1.0e-6;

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
  // The reference script's stability flag (explicit_stable).
  bool frozen_stable = false;
  int order = 0;
  // From EstimateStepDoubling with s = 1.
  double estimate = 0.0;
  // The difference and the true error of the fine solution, computed here
  // from the observations and the exact solution.
  double difference = 0.0;
  double true_error = 0.0;
  // The reference script's numbers.
  double frozen_difference = 0.0;
  double frozen_estimate = 0.0;
  double frozen_true_error = 0.0;
};

// The rounding filter: a case counts in the effectivity statistics only
// if its difference and its true error each exceed 100 times the rounding
// budget of the fine solution, so that no effectivity is a ratio of
// rounding noise. Applied to the numbers computed here and, separately, to
// the frozen ones.
bool ClearOfRounding(double difference, double true_error, std::int64_t n) {
  return std::fmin(difference, true_error) >
         kClearMargin * RoundingBudget(2 * n);
}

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

// The values computed here against the same computation on the frozen
// numbers: those differ by the rounding of the two codes (the agreement
// checks below bound it by N 2^-52 per solution), far below 1e-6 relative
// for the cases clear of rounding.
void ExpectClose(double imce, double frozen, const std::string& what) {
  EXPECT_LE(std::fabs(imce - frozen), kStatisticAgreement * std::fabs(frozen))
      << what;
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

Frozen& FrozenData() {
  static Frozen frozen;
  return frozen;
}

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
  e.frozen_stable = Boolean(entry, "explicit_stable");
  EXPECT_EQ(Integer(entry, "order"), e.order) << e.id;
  EXPECT_EQ(Integer(entry, "N_fine"), 2 * e.n) << e.id;
  return e;
}

// The observations of a case's stable resolutions (the observation
// operator of the test), keyed by steps.
std::map<std::int64_t, std::vector<double>> Observations(const Estimated& e,
                                                         Frozen& frozen) {
  const ObservationSet& set = frozen.Set(e.eps);
  const double eps = std::stod(e.eps);
  const OdeMethod method = MethodNamed(e.method);
  std::map<std::int64_t, std::vector<double>> observed;
  for (const std::int64_t n : {e.n, 2 * e.n}) {
    if (IsStableStep(method, 1.0 / static_cast<double>(n), eps)) {
      observed[n] = Observe(frozen.Levels(e.method, e.eps, n), e.endpoint, set);
    }
  }
  return observed;
}

// EstimateStepDoubling() on a case with safety factor s, its stability
// from the method's predicate.
struct Run {
  Status status;
  ErrorAssessment assessment;
  EstimateWork work;
  extent_t values = 0;
};

Run EstimateWith(const Estimated& e, double safety,
                 const std::map<std::int64_t, std::vector<double>>& observed) {
  const double eps = std::stod(e.eps);
  const OdeMethod method = MethodNamed(e.method);
  StepDoublingRequest request;
  request.order = e.order;
  request.coarse_steps = e.n;
  request.coarse_stable =
      IsStableStep(method, 1.0 / static_cast<double>(e.n), eps);
  request.fine_stable =
      IsStableStep(method, 1.0 / static_cast<double>(2 * e.n), eps);
  request.safety = safety;
  Precomputed observe{&observed};
  const extent_t values =
      e.endpoint ? 1 : static_cast<extent_t>(FrozenData().Set(e.eps).t.size());
  Result<EstimateWorkspace> workspace = CreateEstimateWorkspace(values);
  EXPECT_TRUE(workspace.ok());
  Run run;
  run.values = values;
  run.status = EstimateStepDoubling(request, observe, *workspace,
                                    run.assessment, run.work);
  return run;
}

// A1: the counterexample is estimated pointwise, not as the zero
// difference of the peaks.
void CheckCounterexample(const Estimated& e, const std::vector<double>& coarse,
                         const std::vector<double>& fine) {
  const double peak_coarse = *std::max_element(coarse.begin(), coarse.end());
  const double peak_fine = *std::max_element(fine.begin(), fine.end());
  EXPECT_EQ(peak_coarse, 2.0);
  EXPECT_EQ(peak_fine, 2.0);
  EXPECT_EQ(std::round(e.difference * 1.0e6), 484094.0);
  EXPECT_EQ(std::round(e.true_error * 1.0e6), 903174.0);
  EXPECT_EQ(e.estimate, e.difference);  // p = 1, s = 1
  EXPECT_GT(e.estimate, 0.48);
  std::printf(
      "counterexample: peaks %.17g and %.17g, estimate %.9f, true error "
      "%.9f\n",
      peak_coarse, peak_fine, e.estimate, e.true_error);
}

// An available case: the difference and the true error computed here, the
// estimate against them, and the agreement with the reference script.
void CheckAvailable(
    Estimated& e, const Json& entry, const Run& run,
    const std::map<std::int64_t, std::vector<double>>& observed) {
  const ObservationSet& set = FrozenData().Set(e.eps);
  const double eps = std::stod(e.eps);
  const std::vector<double>& coarse = observed.at(e.n);
  const std::vector<double>& fine = observed.at(2 * e.n);
  for (std::size_t i = 0; i < fine.size(); ++i) {
    const double t = e.endpoint ? 1.0 : set.t[i];
    e.difference = std::fmax(e.difference, std::fabs(coarse[i] - fine[i]));
    e.true_error = std::fmax(e.true_error, std::fabs(fine[i] - Exact(t, eps)));
  }
  EXPECT_EQ(run.assessment.difference(), std::optional<double>(e.difference))
      << e.id;
  // s = 1: d / (2^p - 1), one rounding (the difference is far from the
  // subnormal range).
  EXPECT_EQ(e.estimate, e.difference / (std::ldexp(1.0, e.order) - 1.0))
      << e.id;
  e.frozen_difference = Number(entry, "difference");
  e.frozen_estimate = Number(entry, "estimate");
  e.frozen_true_error = Number(entry, "true_error_fine");
  // The C++ and Python solutions round differently (as in kernels.time's
  // reference test): each observed value is within one rounding unit of a
  // value of size about 1 per step, N 2^-52, plus 1e-9 relative; a
  // difference of two observations within twice that.
  const double budget = RoundingBudget(2 * e.n);
  EXPECT_LE(std::fabs(e.difference - e.frozen_difference),
            (2.0 * budget) + (kRelativeAgreement * e.difference))
      << e.id;
  EXPECT_LE(std::fabs(e.true_error - e.frozen_true_error),
            budget + (kRelativeAgreement * e.true_error))
      << e.id;
  if (e.id == "A-EST-backward_euler-0p001-10-sampled_max") {
    CheckCounterexample(e, coarse, fine);
  }
}

// One frozen case estimated with s = 1 on observations of kernels.time
// solutions.
Estimated EstimateCase(const Json& entry,
                       const std::map<std::string, int>& orders) {
  Estimated e = ReadCase(entry, orders);
  const auto observed = Observations(e, FrozenData());
  const Run run = EstimateWith(e, 1.0, observed);
  EXPECT_TRUE(run.status.ok()) << e.id << ": " << run.status.message();
  e.available = run.assessment.available();
  // A3: exactly the frozen unstable cases are unavailable, with no number
  // and no observation.
  EXPECT_EQ(e.available, e.frozen_stable) << e.id;
  if (!e.available) {
    EXPECT_EQ(run.assessment.reason(), UnavailableReason::kCoarseUnstable)
        << e.id;
    EXPECT_EQ(run.assessment.estimate(), std::nullopt) << e.id;
    EXPECT_EQ(run.assessment.difference(), std::nullopt) << e.id;
    EXPECT_EQ(run.work.observations, 0U) << e.id;
    EXPECT_EQ(run.work.unavailable, 1U) << e.id;
    return e;
  }
  EXPECT_EQ(run.work.observations, 2U) << e.id;
  EXPECT_EQ(run.work.observed_values,
            2U * static_cast<std::uint64_t>(run.values))
      << e.id;
  EXPECT_EQ(run.work.assessments, 1U) << e.id;
  const std::optional<double> estimate = run.assessment.estimate();
  if (!estimate.has_value()) {
    ADD_FAILURE() << e.id << ": available without a number";
    return e;
  }
  e.estimate = *estimate;
  CheckAvailable(e, entry, run, observed);
  return e;
}

std::vector<Estimated> EstimateEveryFrozenCase() {
  const std::map<std::string, int> orders = FrozenData().Orders();
  const Json& cases = Member(FrozenData().expected, "estimator_cases");
  std::vector<Estimated> out;
  out.reserve(cases.size());
  for (std::size_t row = 0; row < cases.size(); ++row) {
    out.push_back(EstimateCase(**cases.At(row), orders));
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
    if (!e.available) {
      continue;
    }
    // The rounding filter selects the same cases on either side.
    const bool mine = ClearOfRounding(e.difference, e.true_error, e.n);
    EXPECT_EQ(mine,
              ClearOfRounding(e.frozen_difference, e.frozen_true_error, e.n))
        << e.id;
    clear += static_cast<int>(mine);
  }
  std::printf(
      "frozen estimator cases: %zu, %d available, %d unavailable, %d clear "
      "of rounding\n",
      estimated.size(), available,
      static_cast<int>(estimated.size()) - available, clear);
  EXPECT_EQ(available, 300);
  EXPECT_EQ(clear, 277);
}

const std::vector<std::string>& Regimes() {
  static const std::vector<std::string> regimes = {"non_stiff", "near_one",
                                                   "stiff"};
  return regimes;
}

// E3: s_regime = max(1, 1 / min effectivity) over the calibration cases of
// the regime clear of rounding, from the numbers computed here (first) and
// from the frozen ones (second).
std::pair<std::map<std::string, double>, std::map<std::string, double>>
Calibrate(const std::vector<Estimated>& estimated) {
  // The values the claim states, worked from the frozen numbers.
  const std::map<std::string, std::pair<int, double>> stated = {
      {"non_stiff", {107, 1.0309}},
      {"near_one", {26, 1.1071}},
      {"stiff", {6, 2.1979}}};
  std::map<std::string, double> safety;
  std::map<std::string, double> frozen_safety;
  for (const std::string& regime : Regimes()) {
    std::vector<double> mine;
    std::vector<double> theirs;
    for (const Estimated& e : estimated) {
      if (e.split != "calibration" || e.regime != regime || !e.available) {
        continue;
      }
      if (ClearOfRounding(e.difference, e.true_error, e.n)) {
        mine.push_back(e.estimate / e.true_error);
      }
      if (ClearOfRounding(e.frozen_difference, e.frozen_true_error, e.n)) {
        theirs.push_back(e.frozen_estimate / e.frozen_true_error);
      }
    }
    EXPECT_EQ(static_cast<int>(mine.size()), stated.at(regime).first) << regime;
    EXPECT_EQ(theirs.size(), mine.size()) << regime;
    if (mine.empty() || theirs.empty()) {
      ADD_FAILURE() << regime << ": no calibration case";
      continue;
    }
    safety[regime] =
        std::fmax(1.0, 1.0 / *std::min_element(mine.begin(), mine.end()));
    frozen_safety[regime] =
        std::fmax(1.0, 1.0 / *std::min_element(theirs.begin(), theirs.end()));
    ExpectClose(safety[regime], frozen_safety[regime], regime);
    EXPECT_EQ(std::round(frozen_safety[regime] * 1.0e4),
              std::round(stated.at(regime).second * 1.0e4))
        << regime;
    std::printf("calibration %s: %zu cases, safety %.6f\n", regime.c_str(),
                mine.size(), safety[regime]);
  }
  return {safety, frozen_safety};
}

// The calibrated estimate of every available test case, from
// EstimateStepDoubling() with its regime's safety factor.
std::map<std::string, double> EstimateCalibrated(
    const std::vector<Estimated>& estimated,
    const std::map<std::string, double>& safety) {
  std::map<std::string, double> calibrated;
  for (const Estimated& e : estimated) {
    if (e.split != "test" || !e.available) {
      continue;
    }
    const Run run =
        EstimateWith(e, safety.at(e.regime), Observations(e, FrozenData()));
    EXPECT_TRUE(run.status.ok()) << e.id;
    const std::optional<double> estimate = run.assessment.estimate();
    EXPECT_TRUE(estimate.has_value()) << e.id;
    calibrated[e.id] = estimate.value_or(std::nan(""));
  }
  return calibrated;
}

// E3: the effectivity per regime on the test split, with s = 1 and
// calibrated, against the same from the frozen numbers and the values the
// claim states (min, median, max; to four decimals).
void CheckEffectivity(const std::vector<Estimated>& estimated,
                      const std::map<std::string, double>& calibrated,
                      const std::map<std::string, double>& frozen_safety) {
  const std::map<std::string, std::pair<std::size_t, std::vector<double>>>
      stated = {
          {"non_stiff", {98, {0.9748, 1.0002, 1.1717, 1.0050, 1.0311, 1.2079}}},
          {"near_one", {32, {0.7190, 1.0188, 3.3963, 0.7960, 1.1279, 3.7600}}},
          {"stiff", {8, {0.4857, 0.8961, 1.0492, 1.0675, 1.9696, 2.3060}}}};
  for (const std::string& regime : Regimes()) {
    std::vector<double> raw;
    std::vector<double> scaled;
    std::vector<double> frozen_raw;
    std::vector<double> frozen_scaled;
    for (const Estimated& e : estimated) {
      if (e.split != "test" || e.regime != regime || !e.available) {
        continue;
      }
      if (ClearOfRounding(e.difference, e.true_error, e.n)) {
        raw.push_back(e.estimate / e.true_error);
        scaled.push_back(calibrated.at(e.id) / e.true_error);
      }
      if (ClearOfRounding(e.frozen_difference, e.frozen_true_error, e.n)) {
        frozen_raw.push_back(e.frozen_estimate / e.frozen_true_error);
        frozen_scaled.push_back(frozen_safety.at(regime) * e.frozen_estimate /
                                e.frozen_true_error);
      }
    }
    const Summary r = Summarize(raw);
    const Summary s = Summarize(scaled);
    const Summary fr = Summarize(frozen_raw);
    const Summary fs = Summarize(frozen_scaled);
    EXPECT_EQ(r.count, stated.at(regime).first) << regime;
    EXPECT_EQ(fr.count, r.count) << regime;
    const double mine[] = {r.min, r.median, r.max, s.min, s.median, s.max};
    const double theirs[] = {fr.min, fr.median, fr.max,
                             fs.min, fs.median, fs.max};
    for (std::size_t k = 0; k < 6; ++k) {
      ExpectClose(mine[k], theirs[k],
                  regime + " statistic " + std::to_string(k));
      EXPECT_EQ(std::round(theirs[k] * 1.0e4),
                std::round(stated.at(regime).second[k] * 1.0e4))
          << regime << " statistic " << k;
    }
    std::printf(
        "test %s: %zu cases; effectivity min/median/max %.4f/%.4f/%.4f "
        "(s = 1), %.4f/%.4f/%.4f (calibrated)\n",
        regime.c_str(), r.count, r.min, r.median, r.max, s.min, s.median,
        s.max);
  }
}

// The decision counts of one test request.
struct Decisions {
  int decided = 0;
  int unavailable = 0;
  int false_success = 0;
  int false_failure = 0;
};

// E4: one test request decided over every test pair (method, N) at its
// eps, by calibrated estimates against true errors: from the numbers
// computed here (first) and from the frozen ones (second).
std::pair<Decisions, Decisions> Decide(
    const Json& request, const std::vector<Estimated>& estimated,
    const std::map<std::string, const Estimated*>& by_id,
    const std::map<std::string, double>& calibrated,
    const std::map<std::string, double>& frozen_safety) {
  const std::string eps = Text(request, "epsilon");
  const std::string target = Text(request, "target");
  const Json& tolerances = Member(request, "tolerances");
  const bool wants_endpoint = target != "sampled_max";
  const bool wants_sampled = target != "endpoint";
  const double endpoint_tol =
      wants_endpoint ? Number(tolerances, "endpoint_abs") : 0.0;
  const double sampled_tol =
      wants_sampled ? Number(tolerances, "sampled_max_abs") : 0.0;
  const auto meets = [&](double endpoint, double sampled) {
    return (!wants_endpoint || endpoint <= endpoint_tol) &&
           (!wants_sampled || sampled <= sampled_tol);
  };
  Decisions mine;
  Decisions theirs;
  for (const Estimated& e : estimated) {
    if (e.split != "test" || e.eps != eps || !e.endpoint) {
      continue;
    }
    std::string sampled_id = e.id;
    sampled_id.replace(sampled_id.rfind("endpoint"), 8, "sampled_max");
    const Estimated& s = *by_id.at(sampled_id);
    EXPECT_EQ(s.available, e.available) << e.id;
    EXPECT_EQ(s.frozen_stable, e.frozen_stable) << e.id;
    // Computed here: decided where the estimator gave numbers.
    if (e.available && s.available) {
      ++mine.decided;
      const bool claimed = meets(calibrated.at(e.id), calibrated.at(s.id));
      const bool met = meets(e.true_error, s.true_error);
      mine.false_success += static_cast<int>(claimed && !met);
      mine.false_failure += static_cast<int>(!claimed && met);
    } else {
      ++mine.unavailable;
    }
    // From the frozen numbers: decided where the reference script marks
    // the pair stable.
    if (e.frozen_stable && s.frozen_stable) {
      ++theirs.decided;
      const double f = frozen_safety.at(e.regime);
      const bool claimed = meets(f * e.frozen_estimate, f * s.frozen_estimate);
      const bool met = meets(e.frozen_true_error, s.frozen_true_error);
      theirs.false_success += static_cast<int>(claimed && !met);
      theirs.false_failure += static_cast<int>(!claimed && met);
    } else {
      ++theirs.unavailable;
    }
  }
  return {mine, theirs};
}

// E3 and E4 on the test split, with safety factors set on the calibration
// split only.
TEST(FrozenReferencesA, EffectivityAndDecisionsOnTheTestSplit) {
  const std::vector<Estimated>& estimated = AllEstimated();
  const auto [safety, frozen_safety] = Calibrate(estimated);
  ASSERT_EQ(safety.size(), 3U);
  const std::map<std::string, double> calibrated =
      EstimateCalibrated(estimated, safety);
  CheckEffectivity(estimated, calibrated, frozen_safety);
  std::map<std::string, const Estimated*> by_id;
  for (const Estimated& e : estimated) {
    by_id[e.id] = &e;
  }
  // The counts the claim states per request (false successes, false
  // failures), worked from the frozen numbers: only A-TEST-01 and
  // A-TEST-03 (eps 1, endpoint and joint) have a false failure.
  const Json& requests = Member(FrozenData().cases, "requests");
  Decisions total;
  int test_requests = 0;
  for (std::size_t i = 0; i < requests.size(); ++i) {
    const Json& request = **requests.At(i);
    if (Text(request, "split") != "test") {
      continue;
    }
    ++test_requests;
    const std::string id = Text(request, "id");
    const auto [mine, theirs] =
        Decide(request, estimated, by_id, calibrated, frozen_safety);
    EXPECT_EQ(mine.decided, theirs.decided) << id;
    EXPECT_EQ(mine.unavailable, theirs.unavailable) << id;
    // The pairs per request, worked from the frozen stability flags:
    // decided / unavailable by eps.
    const std::map<std::string, std::pair<int, int>> pairs = {
        {"1", {21, 0}},
        {"0.1", {21, 0}},
        {"0.01", {17, 4}},
        {"0.001", {15, 6}}};
    const std::pair<int, int>& stated = pairs.at(Text(request, "epsilon"));
    EXPECT_EQ(theirs.decided, stated.first) << id;
    EXPECT_EQ(theirs.unavailable, stated.second) << id;
    EXPECT_EQ(mine.false_success, theirs.false_success) << id;
    EXPECT_EQ(mine.false_failure, theirs.false_failure) << id;
    EXPECT_EQ(theirs.false_success, 0) << id;
    EXPECT_EQ(theirs.false_failure,
              (id == "A-TEST-01" || id == "A-TEST-03") ? 1 : 0)
        << id;
    total.decided += mine.decided;
    total.unavailable += mine.unavailable;
    total.false_success += mine.false_success;
    total.false_failure += mine.false_failure;
    std::printf(
        "%s (eps %s, %s): %d decisions, %d false successes, %d false "
        "failures\n",
        id.c_str(), Text(request, "epsilon").c_str(),
        Text(request, "target").c_str(), mine.decided, mine.false_success,
        mine.false_failure);
  }
  std::printf(
      "test requests: %d decisions, %d pairs unavailable, %d false "
      "successes, %d false failures\n",
      total.decided, total.unavailable, total.false_success,
      total.false_failure);
  EXPECT_EQ(test_requests, 12);
  EXPECT_EQ(total.decided, 222);
  EXPECT_EQ(total.unavailable, 30);
  EXPECT_EQ(total.false_success, 0);
  EXPECT_EQ(total.false_failure, 2);
}

}  // namespace
}  // namespace imce
