// SPDX-License-Identifier: Apache-2.0
// The coupled space-time estimate on benchmark C (c_spacetime.h): its
// effectivity (estimate / true error of the finest observation) per method
// and regime, with the safety factor set per method on calibration cases
// disjoint from the test cases (E3), and the false successes and false
// failures of its control (E4). True errors come from the exact solution
// u = (1 + exp(-t/delta)) g(x), checked first against the frozen values of
// benchmarks/references/C/expected.json (digest from
// research/interfaces/ref-C.json).
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "c_spacetime.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/io/file.h"
#include "imce/foundation/io/json.h"
#include "imce/foundation/io/sha256.h"
#include "imce/kernels/estimate/mesh_doubling.h"
#include "imce/kernels/estimate/spacetime.h"
#include "imce/kernels/time/imex.h"

namespace imce::spacetime_test {
namespace {

constexpr std::size_t kMaxBytes = std::size_t{64} << 20U;

std::filesystem::path Repository(std::string_view relative) {
  return std::filesystem::path(IMCE_SPACETIME_REPOSITORY) / relative;
}

Json ReadJson(std::string_view relative) {
  Result<Json> json = ReadJsonFile(Repository(relative), kMaxBytes);
  EXPECT_TRUE(json.ok()) << relative;
  return json.ok() ? std::move(json).value() : Json();
}

const Json& Member(const Json& object, std::string_view key) {
  static const Json null_json;
  const Result<const Json*> found = object.Find(key);
  EXPECT_TRUE(found.ok()) << key;
  return found.ok() ? **found : null_json;
}

const Json& Element(const Json& array, std::size_t i) {
  static const Json null_json;
  const Result<const Json*> found = array.At(i);
  EXPECT_TRUE(found.ok()) << i;
  return found.ok() ? **found : null_json;
}

std::string Text(const Json& value) {
  const Result<std::string_view> text = value.AsString();
  EXPECT_TRUE(text.ok());
  return text.ok() ? std::string(*text) : std::string();
}

double Number(const Json& value) {
  const Result<double> number = value.AsNumber();
  EXPECT_TRUE(number.ok());
  return number.ok() ? *number : std::nan("");
}

std::string FileSha256(std::string_view relative) {
  const Result<std::string> text =
      ReadTextFile(Repository(relative), kMaxBytes);
  EXPECT_TRUE(text.ok()) << relative;
  const Result<std::string> hex = ToHex(ComputeSha256(*text));
  EXPECT_TRUE(hex.ok());
  return *hex;
}

double Rational(const std::string& text) {
  const std::size_t slash = text.find('/');
  if (slash == std::string::npos) {
    return static_cast<double>(std::stoll(text));
  }
  return static_cast<double>(std::stoll(text.substr(0, slash))) /
         static_cast<double>(std::stoll(text.substr(slash + 1)));
}

// The value of an optional the test expects to be present (NaN, and a
// failure, when it is not).
double Value(const std::optional<double>& value) {
  EXPECT_TRUE(value.has_value());
  return value.value_or(std::nan(""));
}

int TimeOrder(ImexMethod method) {
  return method == ImexMethod::kImexEuler ? 1 : 2;
}

const char* Name(ImexMethod method) {
  return method == ImexMethod::kImexEuler ? "IMEX Euler" : "ARS(2,2,2)";
}

// The cases of benchmark C.
constexpr double kEpsilons[] = {0.25, 0.0625};
constexpr double kDeltas[] = {0.1, 0.01};
constexpr ImexMethod kMethods[] = {ImexMethod::kImexEuler,
                                   ImexMethod::kImexArs222};

// The request of a case on (N, M).
SpaceTimeRequest RequestFor(ImexMethod method, std::int64_t cells,
                            std::int64_t steps, double safety) {
  SpaceTimeRequest r;
  r.space_order = 2;
  r.time_order = TimeOrder(method);
  r.coarse_cells = cells;
  r.coarse_steps = steps;
  r.resolved_cells = 128;  // the observation points are nodes
  r.resolved_steps = 1;
  r.order_tolerance = 0.25;
  // The solution is of order 1 to 3: differences at or below 1e-13 are at
  // the level of the rounding of the solves.
  r.space_floor = 1e-13;
  r.time_floor = 1e-13;
  r.safety = safety;
  return r;
}

struct Estimated {
  SpaceTimeAssessment assessment;
  double true_error = 0.0;  // of the finest observation
};

Estimated Estimate(const Case& c, const SpaceTimeRequest& r) {
  Observer observe(c);
  Result<SpaceTimeWorkspace> ws = CreateSpaceTimeWorkspace(kObservedValues);
  EXPECT_TRUE(ws.ok());
  Estimated out;
  SpaceTimeWork work;
  EXPECT_TRUE(EstimateSpaceTime(r, observe, *ws, out.assessment, work).ok());
  EXPECT_EQ(work.solves, 5U);
  out.true_error = observe.TrueError(ws->space().level(2));
  return out;
}

struct Stats {
  std::vector<double> values;
  void Add(double v) { values.push_back(v); }
  [[nodiscard]] double Min() const {
    return *std::min_element(values.begin(), values.end());
  }
  [[nodiscard]] double Max() const {
    return *std::max_element(values.begin(), values.end());
  }
  [[nodiscard]] double Median() const {
    std::vector<double> v = values;
    std::sort(v.begin(), v.end());
    const std::size_t n = v.size();
    return (n % 2 == 1) ? v[n / 2] : 0.5 * (v[(n / 2) - 1] + v[n / 2]);
  }
};

TEST(SpaceTimeReference, ExactSolutionMatchesTheFrozenReferences) {
  const Json interface = ReadJson("research/interfaces/ref-C.json");
  const Json& files = Member(interface, "files");
  EXPECT_EQ(FileSha256("benchmarks/references/C/expected.json"),
            Text(Member(files, "expected.json")));
  const Json expected = ReadJson("benchmarks/references/C/expected.json");
  const double allowance =
      Number(Member(Member(expected, "reference_error_allowance"), "u"));
  const Json& cases = Member(expected, "cases");
  int compared = 0;
  for (std::size_t k = 0; k < cases.size(); ++k) {
    const Json& one = Element(cases, k);
    const double eps = Rational(Text(Member(one, "epsilon")));
    const double delta = Rational(Text(Member(one, "delta")));
    const Json& times = Member(one, "t");
    for (std::size_t i = 0; i < times.size(); ++i) {
      const double t = Rational(Text(Element(times, i)));
      const Json& row = Element(Member(one, "u"), i);
      ASSERT_EQ(row.size(),
                static_cast<std::size_t>(kObservationIntervals + 1));
      for (std::size_t j = 0; j < row.size(); ++j) {
        const double x =
            static_cast<double>(j) / static_cast<double>(kObservationIntervals);
        EXPECT_NEAR(Exact(eps, delta, t, x), Number(Element(row, j)),
                    allowance + 1e-14)
            << eps << " " << delta << " " << t << " " << x;
        ++compared;
      }
    }
  }
  // 4 cases, 10 times, 129 points.
  EXPECT_EQ(compared, 4 * 10 * 129);
}

// The safety factor of each method: max(1, 1 / least effectivity) over the
// available estimates of the calibration cases (T = delta / 2; N = 128,
// 256; M = 2, 8, 32), disjoint from the test cases by their time.
std::map<ImexMethod, double> Calibrate() {
  // Calibrated: IMEX Euler's pre-asymptotic temporal order (0.84 to 0.99 on
  // two to 32 steps) gives a least effectivity of 0.92 with s = 1, so
  // s = 1.086; every ARS(2,2,2) effectivity is at least 1, so s = 1.
  std::map<ImexMethod, double> safety;
  for (const ImexMethod method : kMethods) {
    double least = std::numeric_limits<double>::infinity();
    int available = 0;
    for (const double eps : kEpsilons) {
      for (const double delta : kDeltas) {
        for (const std::int64_t n : {128, 256}) {
          for (const std::int64_t m : {2, 8, 32}) {
            const Case c{eps, delta, method, 0.5 * delta, {}};
            const Estimated e = Estimate(c, RequestFor(method, n, m, 1.0));
            if (e.assessment.available()) {
              least = std::min(least,
                               Value(e.assessment.estimate()) / e.true_error);
              ++available;
            }
          }
        }
      }
    }
    EXPECT_EQ(available, 24) << Name(method);
    safety[method] = std::max(1.0, 1.0 / least);
    if (method == ImexMethod::kImexEuler) {
      EXPECT_GT(safety[method], 1.08) << Name(method);
      EXPECT_LT(safety[method], 1.09) << Name(method);
    } else {
      EXPECT_EQ(safety[method], 1.0) << Name(method);
    }
    std::printf(
        "calibration %s: %d available, least effectivity %.4f, "
        "safety %.4f\n",
        Name(method), available, least, safety[method]);
  }
  return safety;
}

// The regime of an available estimate from its parts.
const char* Regime(const SpaceTimeAssessment& a) {
  const double ratio = Value(a.space_part()) / Value(a.time_part());
  if (ratio > 4.0) {
    return "space-dominated";
  }
  if (ratio < 0.25) {
    return "time-dominated";
  }
  return "balanced";
}

TEST(SpaceTimeReference, EffectivityPerMethodAndRegime) {
  const std::map<ImexMethod, double> safety = Calibrate();
  // Test cases: T = delta and 4 delta, N = 128, 256, 512 and
  // M = 2, 4, 8, 16, 32, 64, every epsilon, delta and method: 288.
  std::map<std::string, Stats> by_regime;
  std::map<std::string, int> unavailable;
  int below_one = 0;
  int total = 0;
  for (const ImexMethod method : kMethods) {
    for (const double eps : kEpsilons) {
      for (const double delta : kDeltas) {
        for (const double t : {delta, 4.0 * delta}) {
          for (const std::int64_t n : {128, 256, 512}) {
            for (const std::int64_t m : {2, 4, 8, 16, 32, 64}) {
              ++total;
              const Case c{eps, delta, method, t, {}};
              const Estimated e =
                  Estimate(c, RequestFor(method, n, m, safety.at(method)));
              const SpaceTimeAssessment& a = e.assessment;
              const std::string key = std::string(Name(method)) + " ";
              // Exactly these cases are unavailable, each with an available
              // spatial sequence and a temporal one not asymptotic: T = 4
              // delta at delta = 1/10 on 2, 4 and 8 coarse steps (IMEX
              // Euler) or 2 (ARS(2,2,2)).
              const bool expect_unavailable =
                  delta == 0.1 && t == 4.0 * delta &&
                  (method == ImexMethod::kImexEuler ? m <= 8 : m == 2);
              EXPECT_EQ(a.available(), !expect_unavailable)
                  << Name(method) << " eps " << eps << " delta " << delta
                  << " T " << t << " N " << n << " M " << m;
              if (expect_unavailable) {
                EXPECT_TRUE(a.space().available());
                EXPECT_EQ(a.time().reason(),
                          SpatialUnavailableReason::kNotAsymptotic);
                EXPECT_FALSE(a.estimate().has_value());
              }
              if (!a.available()) {
                const std::string why =
                    key + (a.space().available() ? "time " : "space ") +
                    std::to_string(static_cast<int>(a.space().available()
                                                        ? a.time().reason()
                                                        : a.space().reason()));
                ++unavailable[why];
                std::printf(
                    "unavailable %s eps %g delta %g T %g N %ld M "
                    "%ld\n",
                    why.c_str(), eps, delta, t, static_cast<long>(n),
                    static_cast<long>(m));
                continue;
              }
              const double effectivity = Value(a.estimate()) / e.true_error;
              by_regime[key + Regime(a)].Add(effectivity);
              if (effectivity < 1.0) {
                ++below_one;
              }
            }
          }
        }
      }
    }
  }
  EXPECT_EQ(total, 288);
  int available = 0;
  for (const auto& [regime, stats] : by_regime) {
    available += static_cast<int>(stats.values.size());
    std::printf(
        "effectivity %-28s %3zu cases: min %.4f median %.4f max "
        "%.4f\n",
        regime.c_str(), stats.values.size(), stats.Min(), stats.Median(),
        stats.Max());
  }
  for (const auto& [why, count] : unavailable) {
    std::printf("unavailable %-28s %d\n", why.c_str(), count);
  }
  std::printf("available %d of %d, effectivity below 1: %d\n", available, total,
              below_one);
  // The outcome of every test case. The regimes are separated by the ratio
  // of the parts at 4 and 1/4; no case is within 3% of either threshold.
  EXPECT_EQ(available, 264);
  const std::map<std::string, std::size_t> regimes{
      {"ARS(2,2,2) balanced", 44},
      {"ARS(2,2,2) space-dominated", 63},
      {"ARS(2,2,2) time-dominated", 31},
      {"IMEX Euler balanced", 13},
      {"IMEX Euler time-dominated", 113}};
  ASSERT_EQ(by_regime.size(), regimes.size());
  for (const auto& [regime, cases] : regimes) {
    ASSERT_EQ(by_regime.count(regime), 1U) << regime;
    const Stats& stats = by_regime.at(regime);
    EXPECT_EQ(stats.values.size(), cases) << regime;
    // Every available estimate is within [0.98, 3.05] of the true error.
    EXPECT_GE(stats.Min(), 0.98) << regime;
    EXPECT_LE(stats.Max(), 3.05) << regime;
  }
  // Six IMEX Euler estimates are below the true error (at least 0.98 of
  // it), every one time-dominated.
  EXPECT_EQ(below_one, 6);
  EXPECT_LT(by_regime.at("IMEX Euler time-dominated").Min(), 1.0);
  for (const auto& [regime, stats] : by_regime) {
    if (regime != "IMEX Euler time-dominated") {
      EXPECT_GE(stats.Min(), 1.0) << regime;
    }
  }
  // The 24 unavailable cases are the temporal sequence not asymptotic
  // (kNotAsymptotic) at T = 4 delta, delta = 1/10: IMEX Euler on 2, 4 and
  // 8 coarse steps (18), ARS(2,2,2) on 2 (6).
  const std::map<std::string, int> reasons{{"IMEX Euler time 6", 18},
                                           {"ARS(2,2,2) time 6", 6}};
  EXPECT_EQ(unavailable, reasons);
  EXPECT_EQ(static_cast<int>(SpatialUnavailableReason::kNotAsymptotic), 6);
}

TEST(SpaceTimeReference, AlgebraicErrorEntersTheEstimate) {
  // Conjugate-gradient stage solves to the residual tolerance tau: the
  // observation's algebraic bound is the recorded residual sum.
  for (const ImexMethod method : kMethods) {
    const SpaceTimeRequest r = RequestFor(method, 128, 8, 1.0);
    const Case direct{0.25, 0.1, method, 0.1, {}};
    Case iterative = direct;
    iterative.solve.solver = StageSolver::kConjugateGradient;
    iterative.solve.residual_tolerance = 1e-6;
    const Estimated d = Estimate(direct, r);
    const Estimated i = Estimate(iterative, r);
    ASSERT_TRUE(d.assessment.available()) << Name(method);
    ASSERT_TRUE(i.assessment.available()) << Name(method);
    // The algebraic part is the residual sum recorded by the finest
    // integration (4N = 512 cells, 4M = 32 steps), solved again here; with
    // elimination it is at most 1e-9, with conjugate gradients positive
    // and at most tau per stage solve (32 steps of one or two stages).
    std::vector<double> finest(static_cast<std::size_t>(kObservedValues));
    double alpha = -1.0;
    Observer again(iterative);
    ASSERT_TRUE(again(512, 32, ViewOf(finest), alpha).ok());
    // Within 1e-12 relative: the two integrations are the same code inlined
    // at two call sites, whose rounding may differ where the compiler fuses
    // multiplications and additions.
    const double part = Value(i.assessment.algebraic());
    EXPECT_NEAR(part, alpha, 1e-12 * alpha);
    EXPECT_GT(part, 0.0);
    EXPECT_LE(part, 1e-6 * 32.0 * TimeOrder(method));
    EXPECT_LE(Value(d.assessment.algebraic()), 1e-9);
    // The estimate is at least the true error and contains the part.
    EXPECT_GE(Value(i.assessment.estimate()), i.true_error);
    EXPECT_GE(Value(i.assessment.estimate()),
              Value(i.assessment.space_part()) +
                  Value(i.assessment.time_part()) + part);
    std::printf(
        "%s: algebraic part %.3e (direct %.3e), estimate %.6e "
        "(direct %.6e), true error %.6e\n",
        Name(method), Value(i.assessment.algebraic()),
        Value(d.assessment.algebraic()), Value(i.assessment.estimate()),
        Value(d.assessment.estimate()), i.true_error);
  }
}

TEST(SpaceTimeReference, ControlFalseSuccessesAndFailures) {
  const std::map<ImexMethod, double> safety = Calibrate();
  // Every case at T = delta and 4 delta, from (N, M) = (128, 2), with
  // tolerances 1e-2 to 1e-5 and budgets of 2048 cells and 4096 steps: 64
  // controls. A false success is met with the true error of the assessed
  // (finest) observation above the tolerance; a false failure is not met or
  // unavailable with it at most the tolerance.
  std::map<std::string, int> count;
  int controls = 0;
  for (const ImexMethod method : kMethods) {
    for (const double eps : kEpsilons) {
      for (const double delta : kDeltas) {
        for (const double t : {delta, 4.0 * delta}) {
          for (const double tolerance : {1e-2, 1e-3, 1e-4, 1e-5}) {
            ++controls;
            const Case c{eps, delta, method, t, {}};
            Observer observe(c);
            Result<SpaceTimeWorkspace> ws =
                CreateSpaceTimeWorkspace(kObservedValues);
            ASSERT_TRUE(ws.ok());
            SpaceTimeControlRequest request;
            request.estimate = RequestFor(method, 128, 2, safety.at(method));
            request.tolerance = tolerance;
            request.max_cells = 2048;
            request.max_steps = 4096;
            SpaceTimeControlResult result;
            SpaceTimeWork work;
            ASSERT_TRUE(
                ControlSpaceTime(request, observe, *ws, result, work).ok());
            // The true error of the assessed observation (4N, 4M), solved
            // again.
            std::vector<double> finest(
                static_cast<std::size_t>(kObservedValues));
            double alpha = 0.0;
            Observer again(c);
            ASSERT_TRUE(again(result.assessment.cells(),
                              result.assessment.steps(), ViewOf(finest), alpha)
                            .ok());
            const double error = again.TrueError(ViewOf(finest));
            const std::string key = std::string(Name(method)) + " ";
            const bool within = error <= tolerance;
            switch (result.outcome) {
              case SpaceTimeOutcome::kMet:
                ++count[key + "met"];
                if (!within) {
                  ++count[key + "false success"];
                }
                break;
              case SpaceTimeOutcome::kNotMet:
                ++count[key + "not met"];
                EXPECT_EQ(tolerance, 1e-5);
                EXPECT_GT(Value(result.assessment.estimate()), tolerance);
                break;
              case SpaceTimeOutcome::kUnavailable:
                ++count[key + "unavailable"];
                break;
            }
            if (result.outcome != SpaceTimeOutcome::kMet && within) {
              ++count[key + "false failure"];
            }
            std::printf(
                "control %s eps %g delta %g T %g tol %g: outcome %d "
                "levels %lu final (%ld, %ld) estimate %.3e true %.3e\n",
                Name(method), eps, delta, t, tolerance,
                static_cast<int>(result.outcome),
                static_cast<unsigned long>(result.levels),
                static_cast<long>(result.assessment.cells()),
                static_cast<long>(result.assessment.steps()),
                result.assessment.estimate().value_or(-1.0), error);
          }
        }
      }
    }
  }
  EXPECT_EQ(controls, 64);
  for (const auto& [what, n] : count) {
    std::printf("control %-28s %d\n", what.c_str(), n);
  }
  // No false success and no false failure (neither is counted); every not
  // met control has the tolerance 1e-5 and an estimate above it.
  const std::map<std::string, int> expected{{"ARS(2,2,2) met", 28},
                                            {"ARS(2,2,2) not met", 4},
                                            {"IMEX Euler met", 25},
                                            {"IMEX Euler not met", 7}};
  EXPECT_EQ(count, expected);
}

}  // namespace
}  // namespace imce::spacetime_test
