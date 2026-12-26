// SPDX-License-Identifier: Apache-2.0
// The fine and homogenised strategies of Solve() on benchmark B
// (CTX-S-ELLIPTIC A1): fine results compared with u_eps, coarse results
// with u_0, and u_0 with u_eps, in each quantity of interest (QoI).
//
// The true values come from outside IMCE: the frozen references of
// benchmarks/references/B/expected.json (period-split quadrature of
// reference_b.py), whose SHA-256 the test first checks against
// research/interfaces/estimate-space.json (CTX-K-ESTIMATE-SPACE); the
// exact effective coefficient sqrt(3) (benchmarks.md, section B); and, for
// the calibration of the safety factor, the exact manufactured solution
// u = sin(pi x), a = 2 + sin(2 pi x / lambda), f = -(a u')'. The QoIs are
// those of Solve(): the solution, the recovered gradient and the recovered
// flux at the frozen points x = j eps / 16 (j = 0 to 16 / eps), and the
// mean.
//
// Fine (coarse N = (16 / eps) k, k = 1, 2, 4; delivered 4N cells): the
// safety factor of each QoI is set on calibration cases disjoint from B
// (manufactured, lambda = 0.3 and 0.17, N = 40, 80, 160) as
// max(1, 1 / least effectivity) (E3); on B the solution and the mean have
// an available estimate in all 9 cases, between 1 and 10 times the true
// error against u_eps; the gradient and the flux agree with u_eps to
// rounding and their estimate is unavailable (below the floor); the
// effectivities (minimum, median, maximum) and the decisions per QoI at
// three tolerances (met, false successes, false failures) are reported and
// checked. Homogenised (coarse N = 8, delivered 32 cells): a* is sqrt(3) to
// rounding; the solution and the mean have an estimate between 0.99 and
// 1.5 times their error against u_0, the gradient and the flux agree with
// u_0 to rounding and have none; the model-error bound of every QoI is at
// least the frozen model error |u_0 - u_eps| and at least the difference
// of the frozen u_0 and u_eps at the points; the total evidence of the
// solution and the mean is at least the true error against u_eps; and of
// the decisions at four tolerances none is a false success.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include "elliptic_test_support.h"
#include "imce/foundation/io/json.h"
#include "imce/kernels/estimate/mesh_doubling.h"
#include "imce/kernels/estimate/model_error.h"
#include "imce/solvers/elliptic/periodic_diffusion.h"

namespace imce {
namespace {

using elliptic_test::FileSha256;
using elliptic_test::FrozenB;
using elliptic_test::FrozenPeriod;
using elliptic_test::kPi;
using elliptic_test::MaxDifference;
using elliptic_test::Member;
using elliptic_test::ModelB;
using elliptic_test::ReadJson;
using elliptic_test::SolveAt;
using elliptic_test::SolveRun;
using elliptic_test::Text;
using elliptic_test::Value;

constexpr const char* kNames[] = {"solution", "mean", "gradient", "flux"};
constexpr std::size_t kSolution = 0;
constexpr std::size_t kMean = 1;
constexpr std::size_t kGradient = 2;
constexpr std::size_t kFlux = 3;
// Noise floor of the finer difference on 4N cells: this many times
// 4N 2^-52 (the data are of order 1), as in CLM-ESTIMATE-SPACE-CONTROL.
constexpr double kFloorFactor = 64.0;
// The accuracy delta* of 1/a* from 64 nodes of one period: the
// trapezoidal error of 1/(2 + sin) is below 3 (2 - sqrt 3)^64 / sqrt 3
// (< 1e-36, effective.h) and the rounding of 64 reciprocals and their sum
// below 65 2^-53 / sqrt 3 (< 5e-15).
constexpr double kInverseMeanError = 1e-14;
// a* = 64 / sum of 64 reciprocals: within 66 2^-53 of sqrt(3), relatively
// (effective.h: about (N + 1) u for the sum, one more for the quotient).
constexpr double kEffectiveTolerance = 66.0 * 0x1p-53;
// The fine gradient and flux of B agree with u_eps' and q_eps to rounding:
// the largest difference observed is 3.9e-11 on 16384 cells (the rounding
// of the solve grows with the cells); the frozen values are accurate to
// their allowance (below 1e-13, expected.json).
constexpr double kFineDerivativeAgreement = 1e-10;
// The homogenised gradient and flux are those of the quadratic u_0, which
// the scheme reproduces exactly up to rounding: observed below 5e-15.
constexpr double kCoarseDerivativeAgreement = 1e-13;
// The effectivity of the fine solution and mean estimates on B, with the
// calibrated safety: at least 1 (no underestimate) and at most this; the
// largest observed is 6.9 on 16384 cells, where the algebraic bound
// exceeds the true error.
constexpr double kFineEffectivityMax = 10.0;
// Of the 27 fine decisions per QoI (9 cases, tolerances 1e-6, 1e-8, 1e-9)
// these are met: for the solution 9 + 4 + 2, for the mean 9 + 5 + 2 (at
// 1e-8 eps = 1/16 with N = 1024, and N = 512 for the mean only, and every
// eps = 1/64 case; at 1e-9 eps = 1/64 with N = 2048 and 4096); the
// gradient and the flux are never met (no estimate). Every total evidence
// is at least 0.8 % away from each tolerance (the closest, 1.008e-8, is the
// solution of eps = 1/16 with N = 512), far beyond the rounding of the
// solves.
constexpr std::array<int, 4> kFineMet = {15, 16, 0, 0};
// The fine decisions not met although the true error is within the
// tolerance: the solution of eps = 1/16 with N = 512 at 1e-8 (error
// 9.94e-9, evidence 1.008e-8), and every gradient and flux decision (their
// error is below 1e-10 and they have no estimate).
constexpr std::array<int, 4> kFineFalseFailures = {1, 0, 27, 27};

// A number of the evidence, which must be finite: one that is not fails
// the test and is returned as NaN, so that every comparison of it (>=, <=)
// fails too.
double Finite(double value) {
  EXPECT_TRUE(std::isfinite(value)) << value;
  return std::isfinite(value) ? value : std::nan("");
}

// The least, median and largest of a set of values, each finite.
struct Spread {
  double min = 0.0;
  double median = 0.0;
  double max = 0.0;
};
Spread SpreadOf(std::vector<double> values) {
  if (values.empty()) {
    ADD_FAILURE() << "no value";
    return {};
  }
  for (const double value : values) {
    if (!std::isfinite(value)) {
      ADD_FAILURE() << "a value that is not finite: " << value;
      return {std::nan(""), std::nan(""), std::nan("")};
    }
  }
  std::sort(values.begin(), values.end());
  const std::size_t n = values.size();
  const double median = (n % 2 == 1)
                            ? values[n / 2]
                            : 0.5 * (values[(n / 2) - 1] + values[n / 2]);
  return {values.front(), median, values.back()};
}
// The coarse estimate of the solution and the mean against the error of
// the coarse solution with respect to u_0 (as in
// CLM-ESTIMATE-SPACE-MODEL): at least 0.99 times it and at most 1.5.
constexpr double kCoarseEffectivityMin = 0.99;
constexpr double kCoarseEffectivityMax = 1.5;

TEST(FrozenReferencesB, AreTheFilesEstimateSpaceRecords) {
  const Json mine = ReadJson("research/interfaces/estimate-space.json");
  EXPECT_EQ(Text(Member(mine, "reference_path")), "benchmarks/references/B");
  const Json& files = Member(mine, "reference_files");
  for (const char* name : {"cases.json", "expected.json"}) {
    EXPECT_EQ(Text(Member(files, name)),
              FileSha256(std::string("benchmarks/references/B/") + name))
        << name;
  }
}

// The manufactured problem of the calibration: a = 2 + sin(w x),
// u = sin(pi x), f = -(a u')' with w = 2 pi / lambda at `data`.
double CoefficientM(const void* data, double x) noexcept {
  return 2.0 + std::sin(*static_cast<const double*>(data) * x);
}
double SourceM(const void* data, double x) noexcept {
  const double w = *static_cast<const double*>(data);
  const double a = 2.0 + std::sin(w * x);
  const double da = w * std::cos(w * x);
  return -((da * kPi * std::cos(kPi * x)) -
           (a * kPi * kPi * std::sin(kPi * x)));
}

EllipticStrategy FineStrategy(std::int64_t coarse, std::int64_t resolved,
                              double safety) {
  EllipticStrategy strategy;
  strategy.kind = EllipticStrategyKind::kFine;
  strategy.coarse_cells = coarse;
  strategy.resolved_cells = resolved;
  strategy.difference_floor =
      kFloorFactor * 4.0 * static_cast<double>(coarse) * 0x1p-52;
  strategy.safety = safety;
  return strategy;
}

// The safety factor of each QoI from the calibration cases (E3).
std::array<double, 4> CalibratedSafety() {
  std::array<double, 4> least = {std::numeric_limits<double>::infinity(),
                                 std::numeric_limits<double>::infinity(),
                                 std::numeric_limits<double>::infinity(),
                                 std::numeric_limits<double>::infinity()};
  std::vector<double> x;
  x.reserve(40);
  for (int j = 0; j < 40; ++j) {
    x.push_back(((3.0 * j) + 1.0) / 120.0);
  }
  for (const double lambda : {0.3, 0.17}) {
    const double w = 2.0 * kPi / lambda;
    PeriodicDiffusionModel model;
    model.coefficient = &CoefficientM;
    model.coefficient_data = &w;
    model.source = &SourceM;
    model.source_data = &w;
    model.coefficient_min = 1.0;
    std::vector<double> exact[4];
    for (const double p : x) {
      exact[kSolution].push_back(std::sin(kPi * p));
      exact[kGradient].push_back(kPi * std::cos(kPi * p));
      exact[kFlux].push_back((2.0 + std::sin(w * p)) * kPi * std::cos(kPi * p));
    }
    exact[kMean] = {2.0 / kPi};
    for (const std::int64_t n : {40, 80, 160}) {
      const SolveRun run = SolveAt(model, FineStrategy(n, 40, 1.0), x);
      EXPECT_TRUE(run.status.ok()) << run.status.message();
      for (std::size_t k = 0; k < 4; ++k) {
        const std::optional<double> total = run.result.evidence[k].total;
        if (total.has_value()) {
          const double effectivity =
              Finite(*total) / MaxDifference(run.Values(k), exact[k]);
          EXPECT_TRUE(std::isfinite(effectivity) && effectivity > 0.0)
              << kNames[k] << " " << effectivity;
          least[k] = effectivity < least[k] ? effectivity : least[k];
        }
      }
    }
  }
  std::array<double, 4> safety{};
  for (std::size_t k = 0; k < 4; ++k) {
    EXPECT_TRUE(std::isfinite(least[k])) << kNames[k];
    safety[k] = std::fmax(1.0, 1.0 / least[k]);
    std::printf("calibrated safety %s: %.6f\n", kNames[k], safety[k]);
  }
  return safety;
}

TEST(FineStrategy, ComparedWithFiniteScaleReference) {
  const std::array<double, 4> safety = CalibratedSafety();
  const std::vector<FrozenPeriod> b = FrozenB();
  // Per QoI: the effectivities of the 9 cases, and the decisions at the
  // tolerances 1e-6, 1e-8 and 1e-9 with their met, false successes (met,
  // true error above the tolerance) and false failures (not met, true error
  // within it).
  std::array<std::vector<double>, 4> effectivities;
  std::array<int, 4> decisions = {0, 0, 0, 0};
  std::array<int, 4> met = {0, 0, 0, 0};
  std::array<int, 4> false_successes = {0, 0, 0, 0};
  std::array<int, 4> false_failures = {0, 0, 0, 0};
  for (const FrozenPeriod& p : b) {
    const PeriodicDiffusionModel model = ModelB(&p.eps);
    const std::int64_t resolved = std::lround(16.0 / p.eps);
    for (const std::int64_t k : {1, 2, 4}) {
      const std::int64_t coarse = resolved * k;
      for (const double tolerance : {1e-6, 1e-8, 1e-9}) {
        for (std::size_t q = 0; q < 4; ++q) {
          std::array<double, 4> tolerances = {std::nan(""), std::nan(""),
                                              std::nan(""), std::nan("")};
          tolerances[q] = tolerance;
          const SolveRun run =
              SolveAt(model, FineStrategy(coarse, resolved, safety[q]), p.x,
                      tolerances);
          ASSERT_TRUE(run.status.ok()) << run.status.message();
          EXPECT_EQ(run.result.cells, 4 * coarse);
          const EllipticEvidence& evidence = run.result.evidence[q];
          EXPECT_FALSE(evidence.model_bound.has_value());
          EXPECT_FALSE(run.result.model_error.available());
          EXPECT_TRUE(std::isnan(run.result.effective_coefficient));
          const double error = MaxDifference(run.Values(q), p.fine[q]);
          ASSERT_TRUE(evidence.decision.has_value()) << p.name << kNames[q];
          const TargetDecision decision =
              evidence.decision.value_or(TargetDecision::kUnavailable);
          ++decisions[q];
          if (decision == TargetDecision::kMet) {
            ++met[q];
            false_successes[q] += error > tolerance ? 1 : 0;
          } else {
            false_failures[q] += error <= tolerance ? 1 : 0;
          }
          if (q == kGradient || q == kFlux) {
            // At every tolerance: agreement to rounding, no estimate.
            EXPECT_LE(error, kFineDerivativeAgreement)
                << p.name << " " << kNames[q];
            EXPECT_FALSE(evidence.total.has_value());
            EXPECT_EQ(evidence.discretisation.reason(),
                      SpatialUnavailableReason::kBelowFloor);
            EXPECT_EQ(decision, TargetDecision::kUnavailable);
          } else {
            ASSERT_TRUE(evidence.total.has_value()) << p.name << kNames[q];
            const double effectivity =
                Finite(evidence.total.value_or(std::nan(""))) / error;
            EXPECT_GE(effectivity, 1.0) << p.name << " " << kNames[q];
            EXPECT_LE(effectivity, kFineEffectivityMax)
                << p.name << " " << kNames[q];
            if (tolerance == 1e-6) {  // once per case
              effectivities[q].push_back(effectivity);
            }
          }
          if (tolerance == 1e-6) {
            std::printf("fine eps=%s N=%lld %s: error %.3e evidence %s %.3e\n",
                        p.name.c_str(), static_cast<long long>(coarse),
                        kNames[q], error,
                        evidence.total.has_value() ? "total" : "unavailable",
                        evidence.total.value_or(0.0));
          }
        }
      }
    }
  }
  for (const std::size_t q : {kSolution, kMean}) {
    const Spread spread = SpreadOf(effectivities[q]);
    std::printf(
        "fine %s: %zu available, effectivity min %.4f median %.4f "
        "max %.4f\n",
        kNames[q], effectivities[q].size(), spread.min, spread.median,
        spread.max);
    EXPECT_EQ(effectivities[q].size(), 9U) << kNames[q];
    EXPECT_GE(spread.min, 1.0) << kNames[q];
    EXPECT_LE(spread.max, kFineEffectivityMax) << kNames[q];
  }
  for (std::size_t q = 0; q < 4; ++q) {
    std::printf(
        "fine %s decisions: %d, met %d, false successes %d, false "
        "failures %d\n",
        kNames[q], decisions[q], met[q], false_successes[q], false_failures[q]);
    EXPECT_EQ(decisions[q], 27) << kNames[q];
    EXPECT_EQ(met[q], kFineMet[q]) << kNames[q];
    EXPECT_EQ(false_successes[q], 0) << kNames[q];
    EXPECT_EQ(false_failures[q], kFineFalseFailures[q]) << kNames[q];
  }
}

EllipticStrategy CoarseStrategy(std::int64_t coarse) {
  EllipticStrategy strategy;
  strategy.kind = EllipticStrategyKind::kHomogenised;
  strategy.coarse_cells = coarse;
  strategy.resolved_cells = 1;
  strategy.difference_floor =
      kFloorFactor * 4.0 * static_cast<double>(coarse) * 0x1p-52;
  strategy.period_nodes = 64;
  strategy.inverse_mean_error = kInverseMeanError;
  return strategy;
}

TEST(HomogenisedStrategy, ComparedWithEffectiveAndFiniteScaleReferences) {
  const std::vector<FrozenPeriod> b = FrozenB();
  std::array<int, 4> met = {0, 0, 0, 0};
  std::array<int, 4> false_successes = {0, 0, 0, 0};
  std::array<int, 4> false_failures = {0, 0, 0, 0};
  std::array<std::vector<double>, 4> effectivities;
  for (const FrozenPeriod& p : b) {
    const PeriodicDiffusionModel model = ModelB(&p.eps);
    for (const double tolerance : {0.25, 0.05, 0.02, 0.005}) {
      const SolveRun run =
          SolveAt(model, CoarseStrategy(8), p.x,
                  {tolerance, tolerance, tolerance, tolerance});
      ASSERT_TRUE(run.status.ok()) << run.status.message();
      EXPECT_EQ(run.result.cells, 32);
      EXPECT_NEAR(run.result.effective_coefficient, std::sqrt(3.0),
                  kEffectiveTolerance * std::sqrt(3.0));
      EXPECT_TRUE(run.result.model_error.available());
      for (std::size_t q = 0; q < 4; ++q) {
        const EllipticEvidence& evidence = run.result.evidence[q];
        // Coarse results against u_0: the discretisation error.
        const double discretisation = MaxDifference(run.Values(q), p.coarse[q]);
        // u_0 against u_eps: the model error, frozen and at the points.
        const double bound = Finite(Value(evidence.model_bound));
        EXPECT_GE(bound, p.model_error[q]) << p.name << " " << kNames[q];
        EXPECT_GE(bound, MaxDifference(p.coarse[q], p.fine[q]))
            << p.name << " " << kNames[q];
        // Coarse results against u_eps: the total error.
        const double total = MaxDifference(run.Values(q), p.fine[q]);
        if (q == kSolution || q == kMean) {
          const double estimate =
              Finite(Value(evidence.discretisation.estimate()));
          EXPECT_GE(estimate, kCoarseEffectivityMin * discretisation)
              << p.name << " " << kNames[q];
          EXPECT_LE(estimate, kCoarseEffectivityMax * discretisation)
              << p.name << " " << kNames[q];
          EXPECT_GE(Finite(Value(evidence.total)), total)
              << p.name << " " << kNames[q];
          if (tolerance == 0.25) {  // once per period
            effectivities[q].push_back(estimate / discretisation);
          }
        } else {
          EXPECT_LE(discretisation, kCoarseDerivativeAgreement)
              << p.name << " " << kNames[q];
          EXPECT_FALSE(evidence.discretisation.available());
          EXPECT_FALSE(evidence.total.has_value());
        }
        if (tolerance == 0.25) {
          std::printf(
              "coarse eps=%s %s: vs u_0 %.3e, bound %.4e >= frozen model "
              "error %.4e, total error %.3e evidence %.4e\n",
              p.name.c_str(), kNames[q], discretisation, bound,
              p.model_error[q], total, evidence.total.value_or(0.0));
        }
        ASSERT_TRUE(evidence.decision.has_value()) << p.name << kNames[q];
        const TargetDecision decision = *evidence.decision;
        if (decision == TargetDecision::kMet) {
          ++met[q];
          false_successes[q] += total > tolerance ? 1 : 0;
        } else {
          false_failures[q] += total <= tolerance ? 1 : 0;
        }
      }
    }
  }
  // Solution and mean: met at 0.25 for every period and at 0.05 and 0.02
  // for eps = 1/64 (bounds 0.211, 0.053, 0.013 plus the estimate 1e-4);
  // gradient and flux: never (no estimate). The decisions that are not met
  // although the true total error is within the tolerance (false failures)
  // are those of CLM-ESTIMATE-SPACE-MODEL: 6, 7, 3 and 9 of 12.
  for (const std::size_t q : {kSolution, kMean}) {
    const Spread spread = SpreadOf(effectivities[q]);
    std::printf(
        "coarse %s: effectivity against u_0 min %.4f median %.4f max "
        "%.4f\n",
        kNames[q], spread.min, spread.median, spread.max);
    EXPECT_EQ(effectivities[q].size(), 3U) << kNames[q];
  }
  const std::array<int, 4> expected_met = {5, 5, 0, 0};
  const std::array<int, 4> expected_false_failures = {6, 7, 3, 9};
  for (std::size_t q = 0; q < 4; ++q) {
    std::printf("coarse %s: met %d, false successes %d, false failures %d\n",
                kNames[q], met[q], false_successes[q], false_failures[q]);
    EXPECT_EQ(false_successes[q], 0) << kNames[q];
    EXPECT_EQ(met[q], expected_met[q]) << kNames[q];
    EXPECT_EQ(false_failures[q], expected_false_failures[q]) << kNames[q];
  }
}

}  // namespace
}  // namespace imce
