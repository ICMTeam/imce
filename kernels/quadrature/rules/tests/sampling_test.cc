// SPDX-License-Identifier: Apache-2.0
// Tests of the Monte Carlo and randomised quasi-Monte Carlo integrals of
// kernels.quadrature.rules (sampling.h). Exact values are closed forms of the
// integrands (not from the code under test): int_{[0,1]^d} exp(sum x_i) =
// (e - 1)^d, its variance (e^2 - 1)^d / 2^d - (e - 1)^(2d), and
// int_{-1}^{2} int_{1/2}^{1} (x^2 + y) dy dx = 21/8. The statistical checks
// run at fixed seeds, so they are deterministic; their margins are six
// standard errors, which a correct estimator exceeds with probability about
// 2e-9 per check.
#include "imce/kernels/quadrature/sampling.h"

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numbers>
#include <span>
#include <string>
#include <vector>

#include "imce/foundation/core/status.h"
#include "imce/kernels/quadrature/integrate.h"

namespace imce {
namespace {

constexpr double kStandardErrors = 6.0;

// The sample standard deviation of N = 10^5 values estimates sigma with a
// relative standard deviation of about sqrt((kurtosis - 1) / (4 N)) < 0.01
// for exp(sum x_i) with d <= 3; 6 % is six of those.
constexpr double kSigmaTolerance = 0.06;

double ExpSum(std::span<const double> x) {
  double s = 0.0;
  for (const double v : x) {
    s += v;
  }
  return std::exp(s);
}

double ExpSumIntegral(int d) { return std::pow(std::numbers::e - 1.0, d); }

double ExpSumSigma(int d) {
  const double e = std::numbers::e;
  return std::sqrt(std::pow(((e * e) - 1.0) / 2.0, d) -
                   std::pow(e - 1.0, 2.0 * d));
}

TEST(Sampling, MonteCarloEstimatesAndItsStandardError) {
  for (const int d : {1, 3, 8}) {
    const std::vector<double> lower(static_cast<std::size_t>(d), 0.0);
    const std::vector<double> upper(static_cast<std::size_t>(d), 1.0);
    constexpr std::int64_t kSamples = 100000;
    SamplingResult result;
    QuadratureWork work;
    ASSERT_TRUE(
        IntegrateMonteCarlo(ExpSum, lower, upper, kSamples, 2026, result, work)
            .ok());
    const std::string what = "d=" + std::to_string(d);
    EXPECT_EQ(result.samples, kSamples) << what;
    EXPECT_EQ(work.integrand_evaluations, kSamples) << what;
    EXPECT_EQ(work.integrals, 1) << what;
    EXPECT_NEAR(result.estimate, ExpSumIntegral(d),
                kStandardErrors * result.standard_error)
        << what;
    if (d <= 3) {
      EXPECT_NEAR(result.standard_error * std::sqrt(double{kSamples}),
                  ExpSumSigma(d), kSigmaTolerance * ExpSumSigma(d))
          << what;
    }
  }
}

TEST(Sampling, MonteCarloScalesByTheVolumeOfTheBox) {
  const std::vector<double> lower = {-1.0, 0.5};
  const std::vector<double> upper = {2.0, 1.0};
  SamplingResult result;
  QuadratureWork work;
  int outside = 0;
  ASSERT_TRUE(IntegrateMonteCarlo(
                  [&](std::span<const double> x) {
                    if (x[0] < -1.0 || x[0] > 2.0 || x[1] < 0.5 || x[1] > 1.0) {
                      ++outside;
                    }
                    return (x[0] * x[0]) + x[1];
                  },
                  lower, upper, 200000, 7, result, work)
                  .ok());
  EXPECT_EQ(outside, 0);
  EXPECT_NEAR(result.estimate, 21.0 / 8.0,
              kStandardErrors * result.standard_error);
}

TEST(Sampling, MonteCarloIsReproducibleForASeed) {
  const std::vector<double> lower = {0.0, 0.0};
  const std::vector<double> upper = {1.0, 1.0};
  SamplingResult a;
  SamplingResult b;
  SamplingResult c;
  QuadratureWork work;
  ASSERT_TRUE(
      IntegrateMonteCarlo(ExpSum, lower, upper, 1000, 11, a, work).ok());
  ASSERT_TRUE(
      IntegrateMonteCarlo(ExpSum, lower, upper, 1000, 11, b, work).ok());
  ASSERT_TRUE(
      IntegrateMonteCarlo(ExpSum, lower, upper, 1000, 12, c, work).ok());
  EXPECT_EQ(a.estimate, b.estimate);
  EXPECT_EQ(a.standard_error, b.standard_error);
  EXPECT_NE(a.estimate, c.estimate);
}

TEST(Sampling, QuasiMonteCarloEstimatesBetterThanMonteCarlo) {
  for (const LowDiscrepancySequence sequence :
       {LowDiscrepancySequence::kSobol, LowDiscrepancySequence::kHalton}) {
    for (const int d : {1, 3, 8}) {
      const std::vector<double> lower(static_cast<std::size_t>(d), 0.0);
      const std::vector<double> upper(static_cast<std::size_t>(d), 1.0);
      constexpr std::int64_t kPoints = 4096;
      constexpr int kReplicates = 16;
      SamplingResult result;
      QuadratureWork work;
      ASSERT_TRUE(IntegrateQuasiMonteCarlo(ExpSum, lower, upper, kPoints,
                                           kReplicates, sequence, 99, result,
                                           work)
                      .ok());
      const std::string what =
          std::string(sequence == LowDiscrepancySequence::kSobol ? "Sobol"
                                                                 : "Halton") +
          " d=" + std::to_string(d);
      EXPECT_EQ(result.samples, kPoints * kReplicates) << what;
      EXPECT_EQ(work.integrand_evaluations, kPoints * kReplicates) << what;
      EXPECT_NEAR(result.estimate, ExpSumIntegral(d),
                  kStandardErrors * result.standard_error)
          << what;
      // Monte Carlo with the same number of calls has standard deviation
      // sigma / sqrt(N R); the quasi-Monte Carlo error is far smaller: below
      // a tenth of it for d <= 3 and below half of it for d = 8 (where
      // 4096 points give less gain; seen: a tenth for Sobol, a quarter for
      // Halton).
      const double mc =
          ExpSumSigma(d) / std::sqrt(double{kPoints * kReplicates});
      EXPECT_LT(result.standard_error, (d <= 3 ? 0.1 : 0.5) * mc) << what;
      EXPECT_GT(result.standard_error, 0.0) << what;
    }
  }
}

TEST(Sampling, QuasiMonteCarloErrorDecaysFasterThanMonteCarlo) {
  // d = 1, Sobol: from N = 2^8 to 2^14 the standard error of the shifted
  // rule falls by far more than the Monte Carlo factor sqrt(64) = 8.
  const std::vector<double> lower = {0.0};
  const std::vector<double> upper = {1.0};
  SamplingResult coarse;
  SamplingResult fine;
  QuadratureWork work;
  ASSERT_TRUE(IntegrateQuasiMonteCarlo(ExpSum, lower, upper, 256, 32,
                                       LowDiscrepancySequence::kSobol, 5,
                                       coarse, work)
                  .ok());
  ASSERT_TRUE(IntegrateQuasiMonteCarlo(ExpSum, lower, upper, 16384, 32,
                                       LowDiscrepancySequence::kSobol, 5, fine,
                                       work)
                  .ok());
  EXPECT_LT(fine.standard_error, coarse.standard_error / 32.0);
}

TEST(Sampling, StopsAtAValueThatIsNotFinite) {
  const std::vector<double> lower = {0.0};
  const std::vector<double> upper = {1.0};
  for (const bool quasi : {false, true}) {
    SamplingResult result{1.0, 2.0, 3};
    QuadratureWork work;
    int calls = 0;
    const auto f = [&calls](std::span<const double>) {
      ++calls;
      return calls == 5 ? std::numeric_limits<double>::quiet_NaN() : 1.0;
    };
    const Status status =
        quasi ? IntegrateQuasiMonteCarlo(f, lower, upper, 8, 2,
                                         LowDiscrepancySequence::kHalton, 1,
                                         result, work)
              : IntegrateMonteCarlo(f, lower, upper, 8, 1, result, work);
    EXPECT_EQ(status.code(), ErrorCode::kNumerical) << quasi;
    EXPECT_EQ(calls, 5) << quasi;
    EXPECT_EQ(work.integrand_evaluations, 5) << quasi;
    EXPECT_EQ(work.failed_integrals, 1) << quasi;
    EXPECT_EQ(result.estimate, 1.0) << quasi;
    EXPECT_EQ(result.standard_error, 2.0) << quasi;
    EXPECT_EQ(result.samples, 3) << quasi;
  }
}

TEST(Sampling, RefusesArgumentsOutsideTheirRanges) {
  constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
  // Each refusal: no integrand call (counted by the integrand itself), every
  // work counter zero and every result field as before.
  const auto unchanged = [](const SamplingResult& result,
                            const QuadratureWork& work, int calls) {
    EXPECT_EQ(calls, 0);
    EXPECT_EQ(work.integrand_evaluations, 0);
    EXPECT_EQ(work.integrals, 0);
    EXPECT_EQ(work.failed_integrals, 0);
    EXPECT_EQ(result.estimate, 1.0);
    EXPECT_EQ(result.standard_error, 2.0);
    EXPECT_EQ(result.samples, 3);
  };
  const auto mc = [&unchanged](std::vector<double> lower,
                               std::vector<double> upper,
                               std::int64_t samples) {
    SamplingResult result{1.0, 2.0, 3};
    QuadratureWork work;
    int calls = 0;
    const Status status = IntegrateMonteCarlo(
        [&calls](std::span<const double>) {
          ++calls;
          return 1.0;
        },
        lower, upper, samples, 1, result, work);
    unchanged(result, work, calls);
    return status.code();
  };
  // Quasi-Monte Carlo with each sequence, every status asserted against the
  // expected code.
  const auto qmc = [&unchanged](std::vector<double> lower,
                                std::vector<double> upper, std::int64_t points,
                                int replicates, ErrorCode expected) {
    for (const LowDiscrepancySequence sequence :
         {LowDiscrepancySequence::kSobol, LowDiscrepancySequence::kHalton}) {
      SamplingResult result{1.0, 2.0, 3};
      QuadratureWork work;
      int calls = 0;
      const Status status = IntegrateQuasiMonteCarlo(
          [&calls](std::span<const double>) {
            ++calls;
            return 1.0;
          },
          lower, upper, points, replicates, sequence, 1, result, work);
      EXPECT_EQ(status.code(), expected)
          << (sequence == LowDiscrepancySequence::kSobol ? "Sobol" : "Halton");
      unchanged(result, work, calls);
    }
  };
  // The box checks, through both entry points, against the expected code.
  const auto both = [&mc, &qmc](const std::vector<double>& lower,
                                const std::vector<double>& upper,
                                ErrorCode expected) {
    EXPECT_EQ(mc(lower, upper, 10), expected);
    qmc(lower, upper, 8, 2, expected);
  };
  constexpr ErrorCode kArg = ErrorCode::kInvalidArgument;
  both({0.0}, {1.0, 1.0}, ErrorCode::kShape);
  both({}, {}, kArg);
  both(std::vector<double>(65, 0.0), std::vector<double>(65, 1.0), kArg);
  both({kNan}, {1.0}, kArg);
  both({0.0}, {std::numeric_limits<double>::infinity()}, kArg);
  both({0.0}, {0x1p501}, kArg);
  both({0x1p-501}, {1.0}, kArg);
  both({1.0}, {1.0}, kArg);
  both({2.0}, {1.0}, kArg);
  // A volume that overflows: (2^500)^3.
  both({0.0, 0.0, 0.0}, {0x1p500, 0x1p500, 0x1p500}, kArg);
  // A volume that underflows to zero: (2^-500)^3.
  both({0.0, 0.0, 0.0}, {0x1p-500, 0x1p-500, 0x1p-500}, kArg);
  EXPECT_EQ(mc({0.0}, {1.0}, 1), kArg);
  EXPECT_EQ(mc({0.0}, {1.0}, kMaxSamples + 1), kArg);
  qmc({0.0}, {1.0}, 0, 2, kArg);
  qmc({0.0}, {1.0}, (std::int64_t{1} << 32) + 1, 2, kArg);
  qmc({0.0}, {1.0}, 8, 1, kArg);
  qmc({0.0}, {1.0}, 8, kMaxReplicates + 1, kArg);
  qmc({0.0}, {1.0}, std::int64_t{1} << 32, 512, kArg);  // 2^41 samples.
}

}  // namespace
}  // namespace imce
