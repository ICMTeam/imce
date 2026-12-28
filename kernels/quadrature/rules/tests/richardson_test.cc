// SPDX-License-Identifier: Apache-2.0
// Tests of Richardson extrapolation and Romberg integration of
// kernels.quadrature.rules (richardson.h). Expected values are independent of
// the code under test: sequences A(h) = A + sum_k c_k h^(p + (k - 1) q)
// written from the definition, the exact integrals of x^k over [a, b]
// ((b^(k+1) - a^(k+1)) / (k + 1)), e - 1 for exp over [0, 1] and 2 for sin
// over [0, pi].
#include "imce/kernels/quadrature/richardson.h"

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <vector>

#include "imce/foundation/core/status.h"
#include "imce/kernels/quadrature/integrate.h"

namespace imce {
namespace {

// Values of size at most about 10 combined in a tableau of at most 6
// columns with factors r^p - 1 >= 1: rounding is a few units of 2^-52 times
// the values and the tableau's amplification (at most about 3 here), so
// 1e-13 absolute covers it.
constexpr double kTableauTolerance = 1e-13;

TEST(Richardson, RemovesTheErrorTermsOfAKnownExpansion) {
  // A(h) = 1 + 3 h^p + 5 h^(p+q) + 7 h^(p+2q) + ..., L terms, h_l = r^-l.
  for (const double r : {2.0, 3.0, 1.5}) {
    for (const double p : {1.0, 2.0, 0.5}) {
      for (const double q : {1.0, 2.0}) {
        for (int terms = 1; terms <= 5; ++terms) {
          std::vector<double> values;
          for (int l = 0; l <= terms; ++l) {
            const double h = std::pow(r, -l);
            double a = 1.0;
            for (int k = 1; k <= terms; ++k) {
              a += (2.0 * k + 1.0) * std::pow(h, p + ((k - 1) * q));
            }
            values.push_back(a);
          }
          ExtrapolationResult result;
          ASSERT_TRUE(RichardsonExtrapolate(values, r, p, q, result).ok());
          EXPECT_NEAR(result.value, 1.0, kTableauTolerance)
              << r << " " << p << " " << q << " " << terms;
        }
      }
    }
  }
}

TEST(Richardson, EstimatesTheErrorByTheLastTwoDiagonals) {
  // Two values: T_11 = A_1 + (A_1 - A_0) / (r^p - 1), estimate |T_11 - A_0|.
  const std::vector<double> values = {1.0, 0.25};
  ExtrapolationResult result;
  ASSERT_TRUE(RichardsonExtrapolate(values, 2.0, 2.0, 2.0, result).ok());
  EXPECT_DOUBLE_EQ(result.value, 0.0);
  EXPECT_DOUBLE_EQ(result.error_estimate, 1.0);
}

TEST(Richardson, RombergIsExactToDegree2LPlus1) {
  for (int levels = 1; levels <= 6; ++levels) {
    for (int k = 0; k <= (2 * levels) + 2; ++k) {
      const double a = -0.5;
      const double b = 1.25;
      ExtrapolationResult result;
      QuadratureWork work;
      ASSERT_TRUE(IntegrateRomberg([k](double x) { return std::pow(x, k); }, a,
                                   b, levels, result, work)
                      .ok());
      const double exact =
          (std::pow(b, k + 1) - std::pow(a, k + 1)) / (k + 1.0);
      if (k <= (2 * levels) + 1) {
        EXPECT_NEAR(result.value, exact, kTableauTolerance)
            << levels << " " << k;
      } else {
        EXPECT_GT(std::fabs(result.value - exact), 1e-9) << levels << " " << k;
      }
      EXPECT_EQ(work.integrand_evaluations, (std::int64_t{1} << levels) + 1);
      EXPECT_EQ(work.integrals, 1);
    }
  }
}

TEST(Richardson, RombergConvergesAndItsEstimateCoversTheError) {
  struct Case {
    double (*f)(double);
    double a;
    double b;
    double exact;
  };
  const std::vector<Case> cases = {
      {[](double x) { return std::exp(x); }, 0.0, 1.0, std::numbers::e - 1.0},
      {[](double x) { return std::sin(x); }, 0.0, std::numbers::pi, 2.0},
      {[](double x) { return 1.0 / (1.0 + (x * x)); }, 0.0, 1.0,
       std::numbers::pi / 4.0}};
  for (const Case& c : cases) {
    double previous_error = std::numeric_limits<double>::infinity();
    for (int levels = 1; levels <= 5; ++levels) {
      ExtrapolationResult result;
      QuadratureWork work;
      ASSERT_TRUE(IntegrateRomberg(c.f, c.a, c.b, levels, result, work).ok());
      const double error = std::fabs(result.value - c.exact);
      EXPECT_LE(error, result.error_estimate) << c.exact << " " << levels;
      EXPECT_LT(error, previous_error) << c.exact << " " << levels;
      previous_error = error;
    }
    EXPECT_LT(previous_error, 1e-8) << c.exact;
  }
}

TEST(Richardson, RefusesAndReportsBadArguments) {
  constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
  ExtrapolationResult result{3.0, 4.0};
  const std::vector<double> one = {1.0};
  const std::vector<double> two = {1.0, 2.0};
  const std::vector<double> many(32, 1.0);
  const std::vector<double> bad = {1.0, kNan};
  EXPECT_EQ(RichardsonExtrapolate(one, 2.0, 2.0, 2.0, result).code(),
            ErrorCode::kShape);
  EXPECT_EQ(RichardsonExtrapolate(many, 2.0, 2.0, 2.0, result).code(),
            ErrorCode::kShape);
  EXPECT_EQ(RichardsonExtrapolate(two, 1.0, 2.0, 2.0, result).code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(RichardsonExtrapolate(two, 2049.0, 2.0, 2.0, result).code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(RichardsonExtrapolate(two, 2.0, 0.0, 2.0, result).code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(RichardsonExtrapolate(two, 2.0, 2.0, 65.0, result).code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(RichardsonExtrapolate(two, kNan, 2.0, 2.0, result).code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(RichardsonExtrapolate(bad, 2.0, 2.0, 2.0, result).code(),
            ErrorCode::kNumerical);
  EXPECT_EQ(result.value, 3.0);
  EXPECT_EQ(result.error_estimate, 4.0);

  QuadratureWork work;
  const auto f = [](double x) { return x; };
  EXPECT_EQ(IntegrateRomberg(f, 0.0, 1.0, 0, result, work).code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(IntegrateRomberg(f, 0.0, 1.0, 31, result, work).code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(IntegrateRomberg(f, 1.0, 1.0, 2, result, work).code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(IntegrateRomberg(f, kNan, 1.0, 2, result, work).code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(IntegrateRomberg(f, 0.0, 0x1p501, 2, result, work).code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(IntegrateRomberg(f, 0x1p-501, 1.0, 2, result, work).code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(work.integrals + work.integrand_evaluations, 0);
  EXPECT_EQ(result.value, 3.0);

  int calls = 0;
  EXPECT_EQ(IntegrateRomberg(
                [&calls](double) {
                  ++calls;
                  return calls == 4 ? std::numeric_limits<double>::infinity()
                                    : 1.0;
                },
                0.0, 1.0, 3, result, work)
                .code(),
            ErrorCode::kNumerical);
  EXPECT_EQ(calls, 4);
  EXPECT_EQ(work.integrand_evaluations, 4);
  EXPECT_EQ(work.failed_integrals, 1);
  EXPECT_EQ(result.value, 3.0);
}

}  // namespace
}  // namespace imce
