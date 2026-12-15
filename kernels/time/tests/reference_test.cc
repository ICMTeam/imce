// SPDX-License-Identifier: Apache-2.0
// The steppers against the frozen references of family A (CTX-K-TIME-ODE
// A1, A2 and A4). The expected values are those of
// benchmarks/references/A/expected.json, written by reference_a.py from
// the exact solution (CTX-REF-A), and the exact solution itself; none comes
// from IMCE. The test first checks that it reads the frozen files: their
// SHA-256 equals research/interfaces/ref-A.json, whose directory digest
// research/interfaces/time-ode.json records (A4), and the methods of
// time-ode.json are those of cases.json and of DescribeOdeMethod().
// For every frozen (method, eps, N) of the step ladder it integrates
// u' = -(u - cos t)/eps - sin t, u(0) = 2, on [0, 1] with N uniform steps:
// an explicit method with r = 1/(N eps) >= 2 must be refused (A2);
// otherwise the endpoint error and the sampled maximum error (linear
// interpolation between the levels at the frozen observation set, the
// index and weight taken from its exact rationals) are computed against
// u(t) = cos t + exp(-t/eps) and must agree with the frozen errors, and
// the observed orders log2(e_N / e_2N) of the pairs whose coarse step is
// non-stiff (r < 1/4) and whose errors stand clear of rounding must be
// within 0.1 of the design order: FE 1, BE 1, Heun 2 (A1).
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "gtest/gtest.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/file.h"
#include "imce/foundation/io/json.h"
#include "imce/foundation/io/sha256.h"
#include "imce/kernels/algebra/dense.h"
#include "imce/kernels/time/integrate.h"
#include "imce/kernels/time/method.h"
#include "imce/kernels/time/step.h"
#include "time_test_support.h"

namespace imce {
namespace {

using time_test::MakeMatrix;
using time_test::MakeVector;
using time_test::ProblemA;

// The largest file read (expected.json has about 4 MB).
constexpr std::size_t kMaxBytes = std::size_t{64} << 20U;

std::filesystem::path Repository(std::string_view relative) {
  return std::filesystem::path(IMCE_TIME_REPOSITORY) / relative;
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

std::string FileSha256(std::string_view relative) {
  const Result<std::string> text =
      ReadTextFile(Repository(relative), kMaxBytes);
  EXPECT_TRUE(text.ok()) << relative;
  const Result<std::string> hex = ToHex(ComputeSha256(*text));
  EXPECT_TRUE(hex.ok());
  return *hex;
}

// The enumerator of each frozen method id (written here, not taken from
// DescribeOdeMethod(), which the A4 test checks against cases.json).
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

// A method as cases.json freezes it: its order and whether it is explicit.
struct FrozenMethod {
  std::int64_t order = 0;
  bool is_explicit = false;
};

std::map<std::string, FrozenMethod> ReadFrozenMethods() {
  const Json cases = ReadJson("benchmarks/references/A/cases.json");
  const Json& methods = Member(cases, "methods");
  std::map<std::string, FrozenMethod> out;
  for (std::size_t i = 0; i < methods.size(); ++i) {
    const Json& method = **methods.At(i);
    const Result<bool> is_explicit = Member(method, "explicit").AsBool();
    EXPECT_TRUE(is_explicit.ok());
    out[Text(method, "id")] = {Integer(method, "order"),
                               is_explicit.ok() && *is_explicit};
  }
  EXPECT_EQ(out.size(), 3U);
  return out;
}

// A4: the files read are the frozen ones time-ode.json names.
TEST(FrozenReferencesA, AreTheFilesTimeOdeJsonRecords) {
  const Json ref_a = ReadJson("research/interfaces/ref-A.json");
  const Json time_ode = ReadJson("research/interfaces/time-ode.json");
  EXPECT_EQ(Text(time_ode, "reference_sha256"), Text(ref_a, "sha256"));
  EXPECT_EQ(Text(time_ode, "reference_path"), "benchmarks/references/A");
  EXPECT_EQ(Text(ref_a, "path"), "benchmarks/references/A");
  const Json& files = Member(time_ode, "reference_files");
  ASSERT_EQ(files.size(), 2U);
  for (const std::string_view name : {"cases.json", "expected.json"}) {
    const std::string digest =
        FileSha256(std::string("benchmarks/references/A/") += name);
    EXPECT_EQ(Text(files, name), digest) << name;
    EXPECT_EQ(Text(Member(ref_a, "files"), name), digest) << name;
  }
  // The methods: as frozen in cases.json and as DescribeOdeMethod() says.
  const Json cases = ReadJson("benchmarks/references/A/cases.json");
  const Json& frozen = Member(cases, "methods");
  const Json& stated = Member(time_ode, "methods");
  ASSERT_EQ(frozen.size(), 3U);
  EXPECT_TRUE(frozen.Equals(stated));
  for (std::size_t i = 0; i < frozen.size(); ++i) {
    const Json& method = **frozen.At(i);
    const OdeMethodTraits traits =
        DescribeOdeMethod(MethodNamed(Text(method, "id")));
    EXPECT_EQ(Integer(method, "order"), traits.order);
    EXPECT_EQ(*Member(method, "explicit").AsBool(), traits.is_explicit);
    const Result<const Json*> embedded = method.Find("embedded_order");
    EXPECT_EQ(embedded.ok() ? *(*embedded)->AsInt64() : 0,
              traits.embedded_order);
  }
}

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

// Endpoint and sampled maximum error of N uniform steps of `method`, or
// the refusal.
struct Measured {
  Status status;
  double endpoint = 0.0;
  double sampled_max = 0.0;
};

Measured Measure(OdeMethod method, double eps, std::int64_t n,
                 const ObservationSet& observation) {
  const ProblemA problem{eps};
  OdeStepOptions options;
  options.relaxation_time = eps;
  Result<TimeWorkspace> workspace = CreateTimeWorkspace(1, 50);
  EXPECT_TRUE(workspace.ok());
  const time_test::HostVector u = MakeVector({2.0});
  const time_test::HostMatrix levels = MakeMatrix(n + 1, 1);
  const MatrixView view = levels.view();
  TimeWork work;
  Measured measured;
  measured.status =
      IntegrateUniform(method, problem.Rhs(), problem.Jacobian(), 0.0, 1.0, n,
                       u.view(), options, *workspace, &view, work);
  if (!measured.status.ok()) {
    return measured;
  }
  EXPECT_EQ(work.steps, n);
  EXPECT_EQ(u.view()(0), view(n, 0));
  measured.endpoint = std::fabs(u.view()(0) - ProblemA::Exact(1.0, eps));
  for (std::size_t k = 0; k < observation.t.size(); ++k) {
    // x = t N = p N / q: index floor(x), at most N - 1, and weight x - i.
    const auto [p, q] = observation.exact[k];
    std::int64_t i = (p * n) / q;
    std::int64_t remainder = (p * n) % q;
    if (i == n) {
      i = n - 1;
      remainder = q;
    }
    const double w = static_cast<double>(remainder) / static_cast<double>(q);
    const double value = (view(i, 0) * (1.0 - w)) + (view(i + 1, 0) * w);
    measured.sampled_max =
        std::fmax(measured.sampled_max,
                  std::fabs(value - ProblemA::Exact(observation.t[k], eps)));
  }
  return measured;
}

// The rounding budget of N steps: one rounding unit of a state of size
// about 1 per step.
double RoundingBudget(std::int64_t n) {
  return static_cast<double>(n) * std::ldexp(1.0, -52);
}

// A1 and A2 on every frozen error of the step ladder.
TEST(FrozenReferencesA, ErrorsAndObservedOrders) {
  const Json expected = ReadJson("benchmarks/references/A/expected.json");
  const Json& errors = Member(expected, "errors");
  ASSERT_EQ(errors.size(), 3U * 4U * 15U);
  // Stability and orders as frozen (cases.json), not as the code says.
  const std::map<std::string, FrozenMethod> frozen = ReadFrozenMethods();
  std::map<std::string, ObservationSet> sets;
  // (method, eps) -> N -> (r, endpoint error, sampled maximum error).
  std::map<std::pair<std::string, std::string>,
           std::map<std::int64_t, std::tuple<double, double, double>>>
      measured_errors;
  int refused = 0;
  int compared = 0;
  double largest_endpoint_difference = 0.0;
  double largest_sampled_difference = 0.0;
  for (std::size_t row = 0; row < errors.size(); ++row) {
    const Json& entry = **errors.At(row);
    const std::string method_id = Text(entry, "method");
    const std::string eps_text = Text(entry, "epsilon");
    const std::int64_t n = Integer(entry, "N");
    const double eps = std::stod(eps_text);
    const OdeMethod method = MethodNamed(method_id);
    if (!sets.contains(eps_text)) {
      sets.emplace(eps_text, ReadObservationSet(expected, eps_text));
    }
    const Measured measured = Measure(method, eps, n, sets.at(eps_text));
    const double r = 1.0 / (static_cast<double>(n) * eps);
    EXPECT_DOUBLE_EQ(Number(entry, "r"), r);
    if (frozen.at(method_id).is_explicit && !(r < 2.0)) {
      EXPECT_EQ(measured.status.code(), ErrorCode::kInvalidArgument)
          << method_id << " eps=" << eps_text << " N=" << n;
      ++refused;
      continue;
    }
    ASSERT_TRUE(measured.status.ok())
        << method_id << " eps=" << eps_text << " N=" << n << ": "
        << measured.status.message();
    ++compared;
    const double endpoint = Number(entry, "endpoint_error");
    const double sampled = Number(entry, "sampled_max_error");
    // The C++ and Python steps round differently (t + dt against (i+1)/N,
    // Newton against the closed form of backward Euler): the budget is one
    // rounding unit of a state of size about 1 per step, N 2^-52, plus
    // 1e-9 relative.
    const double budget = RoundingBudget(n);
    const double endpoint_difference = std::fabs(measured.endpoint - endpoint);
    const double sampled_difference = std::fabs(measured.sampled_max - sampled);
    largest_endpoint_difference =
        std::fmax(largest_endpoint_difference, endpoint_difference);
    largest_sampled_difference =
        std::fmax(largest_sampled_difference, sampled_difference);
    EXPECT_LE(endpoint_difference, budget + (1.0e-9 * endpoint))
        << method_id << " eps=" << eps_text << " N=" << n;
    EXPECT_LE(sampled_difference, budget + (1.0e-9 * sampled))
        << method_id << " eps=" << eps_text << " N=" << n;
    measured_errors[{method_id, eps_text}][n] = {r, measured.endpoint,
                                                 measured.sampled_max};
  }
  std::printf(
      "frozen errors: %d compared, %d refused as unstable; largest "
      "differences %.3g (endpoint), %.3g (sampled maximum)\n",
      compared, refused, largest_endpoint_difference,
      largest_sampled_difference);
  EXPECT_EQ(compared + refused, 180);
  // Observed orders in the non-stiff regime.
  int pairs = 0;
  for (const auto& [key, ladder] : measured_errors) {
    int key_pairs = 0;
    const auto order = static_cast<double>(frozen.at(key.first).order);
    for (const auto& [n, coarse] : ladder) {
      const auto fine = ladder.find(2 * n);
      // Non-stiff pairs whose errors stand clear of rounding (each above
      // 10 times its rounding budget), so that no order is read from
      // rounding noise.
      if (fine == ladder.end() || !(std::get<0>(coarse) < 0.25) ||
          std::fmin(std::get<1>(fine->second), std::get<2>(fine->second)) <=
              10.0 * RoundingBudget(2 * n)) {
        continue;
      }
      const double endpoint_order =
          std::log2(std::get<1>(coarse) / std::get<1>(fine->second));
      const double sampled_order =
          std::log2(std::get<2>(coarse) / std::get<2>(fine->second));
      EXPECT_NEAR(endpoint_order, order, 0.1)
          << key.first << " eps=" << key.second << " N=" << n;
      EXPECT_NEAR(sampled_order, order, 0.1)
          << key.first << " eps=" << key.second << " N=" << n;
      ++key_pairs;
    }
    // Every method shows its order at every eps.
    EXPECT_GE(key_pairs, 2) << key.first << " eps=" << key.second;
    pairs += key_pairs;
  }
  std::printf("observed orders: %d non-stiff pairs\n", pairs);
  EXPECT_EQ(measured_errors.size(), 12U);
}

}  // namespace
}  // namespace imce
