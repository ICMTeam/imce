// SPDX-License-Identifier: Apache-2.0
// Helpers of the solvers.elliptic tests: host vectors, the coefficient and
// source of benchmark B, and the frozen references of
// benchmarks/references/B.
#ifndef IMCE_SOLVERS_ELLIPTIC_TESTS_ELLIPTIC_TEST_SUPPORT_H_
#define IMCE_SOLVERS_ELLIPTIC_TESTS_ELLIPTIC_TEST_SUPPORT_H_

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <filesystem>
#include <limits>
#include <numbers>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/io/file.h"
#include "imce/foundation/io/json.h"
#include "imce/foundation/io/sha256.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/solvers/elliptic/periodic_diffusion.h"

namespace imce::elliptic_test {

constexpr double kPi = std::numbers::pi;
// The largest file read (expected.json has about 0.2 MB).
constexpr std::size_t kMaxBytes = std::size_t{64} << 20U;

// A rank-1 view of `memory` (a vector the test owns), labelled `space`.
inline ArrayView<double, 1> ViewOf(std::vector<double>& memory,
                                   MemorySpace space = MemorySpace::kHost) {
  const auto size = static_cast<extent_t>(memory.size());
  const View<double> elements(memory.data(), size, space);
  Result<ArrayView<double, 1>> view =
      MakeArrayView(elements, *MakeLayout(*MakeExtents(size), LayoutLeft{}));
  EXPECT_TRUE(view.ok());
  return *view;
}

// The value of an optional the test expects to be present (NaN, and a
// failure, when it is not).
template <class T>
double Value(const std::optional<T>& value) {
  EXPECT_TRUE(value.has_value());
  return value.has_value() ? static_cast<double>(*value) : std::nan("");
}

// a(x) = 2 + sin(2 pi x / eps) with eps at `data`; f = 1.
inline double CoefficientB(const void* data, double x) noexcept {
  const double eps = *static_cast<const double*>(data);
  return 2.0 + std::sin(2.0 * kPi * x / eps);
}
inline double SourceOne(const void* /*data*/, double /*x*/) noexcept {
  return 1.0;
}

// The model of benchmark B at period `*eps` with its hypotheses
// (benchmarks.md, section B): [0, 1], zero end values, 1 <= a <= 3, a
// whole number of periods, |f| <= 1.
inline PeriodicDiffusionModel ModelB(const double* eps) {
  PeriodicDiffusionModel model;
  model.lower = 0.0;
  model.upper = 1.0;
  model.coefficient = &CoefficientB;
  model.coefficient_data = eps;
  model.source = &SourceOne;
  model.coefficient_min = 1.0;
  model.coefficient_max = 3.0;
  model.period = *eps;
  model.whole_periods = true;
  model.source_max = 1.0;
  return model;
}

inline std::filesystem::path Repository(std::string_view relative) {
  return std::filesystem::path(IMCE_ELLIPTIC_REPOSITORY) / relative;
}

inline Json ReadJson(std::string_view relative) {
  Result<Json> json = ReadJsonFile(Repository(relative), kMaxBytes);
  EXPECT_TRUE(json.ok()) << relative << ": " << json.status().message();
  return json.ok() ? std::move(json).value() : Json();
}

inline const Json& Member(const Json& object, std::string_view key) {
  const Result<const Json*> found = object.Find(key);
  EXPECT_TRUE(found.ok()) << key;
  static const Json null_json;
  return found.ok() ? **found : null_json;
}

inline std::string Text(const Json& value) {
  const Result<std::string_view> text = value.AsString();
  EXPECT_TRUE(text.ok());
  return text.ok() ? std::string(*text) : std::string();
}

inline double Number(const Json& value) {
  const Result<double> number = value.AsNumber();
  EXPECT_TRUE(number.ok());
  return number.ok() ? *number : std::nan("");
}

inline std::vector<double> Numbers(const Json& array) {
  std::vector<double> out;
  for (std::size_t i = 0; i < array.size(); ++i) {
    const Result<const Json*> element = array.At(i);
    EXPECT_TRUE(element.ok());
    out.push_back(element.ok() ? Number(**element) : std::nan(""));
  }
  return out;
}

// The frozen observation points, written as rationals "p/q" (or "p"):
// p / q, rounded once.
inline std::vector<double> Rationals(const Json& array) {
  std::vector<double> out;
  for (std::size_t i = 0; i < array.size(); ++i) {
    const Result<const Json*> element = array.At(i);
    EXPECT_TRUE(element.ok());
    const std::string text = element.ok() ? Text(**element) : "nan";
    const std::size_t slash = text.find('/');
    out.push_back(slash == std::string::npos
                      ? std::stod(text)
                      : std::stod(text.substr(0, slash)) /
                            std::stod(text.substr(slash + 1)));
  }
  return out;
}

inline std::string FileSha256(std::string_view relative) {
  const Result<std::string> text =
      ReadTextFile(Repository(relative), kMaxBytes);
  EXPECT_TRUE(text.ok()) << relative;
  const Result<std::string> hex = ToHex(ComputeSha256(*text));
  EXPECT_TRUE(hex.ok());
  return *hex;
}

// One period of the frozen references: the finite-scale (eps) and
// effective (0) values at the observation points, the means and the
// model errors (benchmarks/references/B/expected.json).
struct FrozenPeriod {
  std::string name;
  double eps = 0.0;
  std::vector<double> x;
  // Per quantity in ModelQuantity order; the mean as a one-value vector.
  std::vector<double> fine[4];
  std::vector<double> coarse[4];
  // pointwise, mean, gradient, flux, in ModelQuantity order.
  double model_error[4] = {0.0, 0.0, 0.0, 0.0};
};

inline std::vector<FrozenPeriod> FrozenB() {
  const Json expected = ReadJson("benchmarks/references/B/expected.json");
  const Json& periods = Member(expected, "periods");
  std::vector<FrozenPeriod> out;
  const char* model_keys[] = {"pointwise", "mean", "gradient", "flux"};
  for (std::size_t i = 0; i < periods.size(); ++i) {
    const Json& period = **periods.At(i);
    FrozenPeriod p;
    p.name = Text(Member(period, "epsilon"));
    p.eps = 1.0 / std::stod(p.name.substr(p.name.find('/') + 1));
    const Json& observation = Member(period, "observation");
    p.x = Rationals(Member(observation, "x"));
    p.fine[0] = Numbers(Member(observation, "u_eps"));
    p.fine[1] = {Number(Member(Member(period, "mean"), "u_eps"))};
    p.fine[2] = Numbers(Member(observation, "du_eps"));
    p.fine[3] = Numbers(Member(observation, "q_eps"));
    p.coarse[0] = Numbers(Member(observation, "u_0"));
    p.coarse[1] = {Number(Member(Member(period, "mean"), "u_0"))};
    p.coarse[2] = Numbers(Member(observation, "du_0"));
    p.coarse[3] = Numbers(Member(observation, "q_0"));
    for (std::size_t k = 0; k < 4; ++k) {
      p.model_error[k] =
          Number(Member(Member(period, "model_error"), model_keys[k]));
    }
    out.push_back(std::move(p));
  }
  EXPECT_EQ(out.size(), 3U);
  return out;
}

// The results of one Solve() with their own memory.
struct SolveRun {
  std::vector<double> points;
  std::vector<double> solution;
  std::vector<double> gradient;
  std::vector<double> flux;
  EllipticSolution result;
  Status status = Status::Ok();

  // The observed values of one quantity (ModelQuantity order).
  [[nodiscard]] std::vector<double> Values(std::size_t k) const {
    switch (k) {
      case 0:
        return solution;
      case 1:
        return {result.mean};
      case 2:
        return gradient;
      default:
        return flux;
    }
  }
};

inline SolveRun SolveAt(const PeriodicDiffusionModel& model,
                        const EllipticStrategy& strategy,
                        const std::vector<double>& points,
                        const std::array<double, 4>& tolerances = {
                            std::nan(""), std::nan(""), std::nan(""),
                            std::nan("")}) {
  SolveRun run;
  run.points = points;
  run.solution.assign(points.size(), 0.0);
  run.gradient.assign(points.size(), 0.0);
  run.flux.assign(points.size(), 0.0);
  EllipticContext context;
  context.points = ViewOf(run.points);
  context.tolerances = tolerances;
  run.result.solution = ViewOf(run.solution);
  run.result.gradient = ViewOf(run.gradient);
  run.result.flux = ViewOf(run.flux);
  run.status = Solve(model, strategy, context, run.result);
  return run;
}

// The largest pointwise difference of two vectors of the same length; a
// value or difference that is not finite (or vectors of different
// lengths) fails the test and gives infinity, so no comparison of it
// passes.
inline double MaxDifference(const std::vector<double>& a,
                            const std::vector<double>& b) {
  constexpr double kInfinity = std::numeric_limits<double>::infinity();
  if (a.size() != b.size()) {
    ADD_FAILURE() << "vectors of lengths " << a.size() << " and " << b.size();
    return kInfinity;
  }
  double largest = 0.0;
  for (std::size_t i = 0; i < a.size(); ++i) {
    const double difference = std::fabs(a[i] - b[i]);
    if (!std::isfinite(a[i]) || !std::isfinite(b[i]) ||
        !std::isfinite(difference)) {
      ADD_FAILURE() << "a value that is not finite at " << i << ": " << a[i]
                    << ", " << b[i];
      return kInfinity;
    }
    largest = difference > largest ? difference : largest;
  }
  return largest;
}

}  // namespace imce::elliptic_test

#endif  // IMCE_SOLVERS_ELLIPTIC_TESTS_ELLIPTIC_TEST_SUPPORT_H_
