// SPDX-License-Identifier: Apache-2.0
// Tests of the adaptive Gauss-Kronrod integration of kernels.quadrature.rules
// (adaptive.h). The exact integrals are closed forms written from the
// integrands (not from the code under test): e - 1, 2/3, -1, (2/5) atan 5,
// sin(100) / 100, 2/3 for the step at 1/3, and
// 2^500 for the constant over [0, 2^500].
#include "imce/kernels/quadrature/adaptive.h"

#include <gtest/gtest.h>

#include <cmath>
#include <functional>
#include <limits>
#include <numbers>
#include <string>
#include <vector>

#include "imce/foundation/core/status.h"
#include "imce/kernels/quadrature/integrate.h"

namespace imce {
namespace {

struct Case {
  std::string name;
  std::function<double(double)> f;
  double lower;
  double upper;
  double exact;
  double absolute_tolerance;
  double relative_tolerance;
};

std::vector<Case> Cases() {
  return {
      {"exp", [](double x) { return std::exp(x); }, 0.0, 1.0,
       std::numbers::e - 1.0, 0.0, 1e-12},
      {"sqrt", [](double x) { return std::sqrt(x); }, 0.0, 1.0, 2.0 / 3.0, 0.0,
       1e-10},
      {"log", [](double x) { return std::log(x); }, 0.0, 1.0, -1.0, 1e-10, 0.0},
      {"runge", [](double x) { return 1.0 / (1.0 + (25.0 * x * x)); }, -1.0,
       1.0, 0.4 * std::atan(5.0), 0.0, 1e-12},
      {"oscillatory", [](double x) { return std::cos(100.0 * x); }, 0.0, 1.0,
       std::sin(100.0) / 100.0, 1e-12, 0.0},
      {"step", [](double x) { return x > 1.0 / 3.0 ? 1.0 : 0.0; }, 0.0, 1.0,
       2.0 / 3.0, 1e-9, 0.0},
  };
}

TEST(Adaptive, MeetsTheToleranceAndItsEstimateCoversTheError) {
  for (const Case& c : Cases()) {
    for (const int n : {7, 10, 15}) {
      AdaptiveOptions options;
      options.absolute_tolerance = c.absolute_tolerance;
      options.relative_tolerance = c.relative_tolerance;
      options.gauss_points = n;
      options.max_intervals = 2000;
      AdaptiveResult result;
      QuadratureWork work;
      const Status status =
          IntegrateAdaptive(c.f, c.lower, c.upper, options, result, work);
      const std::string what = c.name + " n=" + std::to_string(n);
      ASSERT_TRUE(status.ok()) << what << ": " << status.message();
      const double tolerance = std::fmax(
          c.absolute_tolerance, c.relative_tolerance * std::fabs(result.value));
      EXPECT_LE(result.error_estimate, tolerance) << what;
      EXPECT_LE(std::fabs(result.value - c.exact), result.error_estimate)
          << what;
      EXPECT_GE(result.intervals, 1) << what;
      // One interval, then two per bisection, each 2n + 1 evaluations.
      EXPECT_EQ(work.integrand_evaluations,
                ((2 * n) + 1) * ((2 * result.intervals) - 1))
          << what;
      EXPECT_EQ(work.integrals, 1) << what;
      EXPECT_EQ(work.failed_integrals, 0) << what;
    }
  }
}

TEST(Adaptive, ASmoothIntegrandNeedsOneInterval) {
  AdaptiveResult result;
  QuadratureWork work;
  ASSERT_TRUE(IntegrateAdaptive([](double x) { return std::exp(x); }, 0.0, 1.0,
                                AdaptiveOptions{}, result, work)
                  .ok());
  EXPECT_EQ(result.intervals, 1);
  EXPECT_EQ(work.integrand_evaluations, 15);
  // Also at relative tolerance 1e-12 with 7, 10 and 15 Gauss points.
  for (const int n : {7, 10, 15}) {
    AdaptiveOptions options;
    options.relative_tolerance = 1e-12;
    options.gauss_points = n;
    AdaptiveResult r;
    QuadratureWork w;
    ASSERT_TRUE(IntegrateAdaptive([](double x) { return std::exp(x); }, 0.0,
                                  1.0, options, r, w)
                    .ok())
        << n;
    EXPECT_EQ(r.intervals, 1) << n;
    EXPECT_EQ(w.integrand_evaluations, (2 * n) + 1) << n;
  }
}

TEST(Adaptive, DecidesByFreshSumsAfterCancellation) {
  // One Gauss point (Kronrod nodes 1/2 and 1/2 +- sqrt(3/5) / 2 on [0, 1]);
  // f is 2^54 at 1/4, 2 at 1/2 and 3/4, zero elsewhere. The first split
  // makes the left interval's estimate about 5e15 (spacing 1); bisecting it
  // removes that estimate and adds two zero ones, so a running sum keeps a
  // rounding error of about 1 while the estimates formed afresh total about
  // 5/9 (that of the right interval [1/2, 1], where only f(3/4) = 2 is
  // seen, plus rounding terms), below the absolute tolerance 0.75. Three
  // intervals are allowed, so the integration must stop with success there.
  AdaptiveOptions options;
  options.absolute_tolerance = 0.75;
  options.relative_tolerance = 0.0;
  options.gauss_points = 1;
  options.max_intervals = 3;
  AdaptiveResult result;
  QuadratureWork work;
  const Status status = IntegrateAdaptive(
      [](double x) {
        if (x == 0.25) {
          return 0x1p54;
        }
        return x == 0.5 || x == 0.75 ? 2.0 : 0.0;
      },
      0.0, 1.0, options, result, work);
  ASSERT_TRUE(status.ok()) << status.message();
  EXPECT_LE(result.intervals, 3);
  EXPECT_LE(result.error_estimate, 0.75);
  EXPECT_EQ(work.failed_integrals, 0);
  // The right interval [1/2, 1] sees only f(3/4) = 2 at its middle node:
  // K = (1/4)(8/9)(2) = 4/9 and G = (1/4)(2)(2) = 1, so the estimate is
  // 5/9 plus rounding terms and the value 4/9 (the left pieces are zero).
  EXPECT_EQ(result.intervals, 3);
  EXPECT_EQ(work.integrand_evaluations, 15);
  EXPECT_NEAR(result.error_estimate, 5.0 / 9.0, 1e-13);
  EXPECT_NEAR(result.value, 4.0 / 9.0, 1e-15);
}

TEST(Adaptive, AcceptsTheEndsOfTheDomain) {
  AdaptiveResult result;
  QuadratureWork work;
  AdaptiveOptions options;
  options.relative_tolerance = 0x1p-500;
  options.absolute_tolerance = 0x1p500;
  ASSERT_TRUE(IntegrateAdaptive([](double) { return 1.0; }, 0.0, 0x1p500,
                                options, result, work)
                  .ok());
  EXPECT_NEAR(result.value, 0x1p500, 1e-15 * 0x1p500);
  ASSERT_TRUE(IntegrateAdaptive([](double) { return 1.0; }, -0x1p-500, 0x1p-500,
                                AdaptiveOptions{}, result, work)
                  .ok());
  EXPECT_NEAR(result.value, 0x1p-499, 1e-15 * 0x1p-499);
}

TEST(Adaptive, DecidesTheStatusFromTheTotalsItReturns) {
  // [1, 1 + 4h], h = 2^-52, with one Gauss point: every rule point is one
  // of the five doubles 1 + i h, where f takes the values below; pieces of
  // one spacing cannot be bisected, and the values cancel. For every
  // relative tolerance of a sweep, and for tolerances at the returned ratio
  // estimate / |value| and one step either side, the status is OK exactly
  // when the returned estimate meets the tolerance, and kNumerical
  // otherwise, with one failed integral.
  const double h = 0x1p-52;
  const auto f = [h](double x) {
    const double values[] = {1.0, 0.0, -0x1p-55, -0.5 + 0x1p-12,
                             -1.0 + 0x1p-11};
    const double i = std::round((x - 1.0) / h);
    return i >= 0.0 && i <= 4.0 ? values[static_cast<int>(i)] : 0.0;
  };
  const auto check = [&f, h](double relative, int max_intervals) {
    AdaptiveOptions options;
    options.absolute_tolerance = 0.0;
    options.relative_tolerance = relative;
    options.gauss_points = 1;
    options.max_intervals = max_intervals;
    AdaptiveResult result;
    QuadratureWork work;
    const Status status =
        IntegrateAdaptive(f, 1.0, 1.0 + (4.0 * h), options, result, work);
    const bool met =
        result.error_estimate <= relative * std::fabs(result.value);
    EXPECT_EQ(status.ok(), met) << relative << " " << max_intervals;
    if (!met) {
      EXPECT_EQ(status.code(), ErrorCode::kNumerical) << relative;
    }
    EXPECT_EQ(work.failed_integrals, met ? 0 : 1) << relative;
    EXPECT_GE(result.intervals, 1);
    EXPECT_LE(result.intervals, max_intervals);
    return result;
  };
  for (const int max_intervals : {2, 3, 4, 8}) {
    for (int k = 0; k <= 60; ++k) {
      const AdaptiveResult r = check(std::ldexp(1.0, -k), max_intervals);
      if (r.value != 0.0) {
        const double ratio = r.error_estimate / std::fabs(r.value);
        if (ratio >= 0x1p-500 && ratio <= 0x1p500) {
          for (const double t : {std::nextafter(ratio, 0.0), ratio,
                                 std::nextafter(ratio, 1e300)}) {
            check(t, max_intervals);
          }
        }
      }
    }
  }
}

TEST(Adaptive, ReportsAToleranceNotReached) {
  AdaptiveOptions options;
  options.relative_tolerance = 1e-14;
  options.max_intervals = 3;
  AdaptiveResult result;
  QuadratureWork work;
  const Status status = IntegrateAdaptive([](double x) { return std::sqrt(x); },
                                          0.0, 1.0, options, result, work);
  EXPECT_EQ(status.code(), ErrorCode::kNumerical);
  EXPECT_EQ(result.intervals, 3);
  EXPECT_GT(result.error_estimate, 1e-14 * std::fabs(result.value));
  EXPECT_NEAR(result.value, 2.0 / 3.0, result.error_estimate);
  EXPECT_EQ(work.integrand_evaluations, 15 * 5);
  EXPECT_EQ(work.integrals, 1);
  EXPECT_EQ(work.failed_integrals, 1);
}

TEST(Adaptive, ReportsAnIntervalThatCannotBeBisected) {
  // [1, 1 + 2^-52] has no double strictly inside it; the rounding term of
  // the estimate (50 u h sum |w f| = 50 2^-106 sum |w| for f = 1) exceeds
  // the absolute tolerance 1e-150.
  AdaptiveOptions options;
  options.absolute_tolerance = 1e-150;
  options.relative_tolerance = 0.0;
  AdaptiveResult result;
  QuadratureWork work;
  const Status status = IntegrateAdaptive([](double) { return 1.0; }, 1.0,
                                          1.0 + 0x1p-52, options, result, work);
  EXPECT_EQ(status.code(), ErrorCode::kNumerical);
  EXPECT_EQ(result.intervals, 1);
  EXPECT_EQ(work.failed_integrals, 1);
  // The estimate at the stop is reported: finite and above the tolerance,
  // with the value 2^-52 (the integral of 1 over the interval).
  EXPECT_TRUE(std::isfinite(result.error_estimate));
  EXPECT_GT(result.error_estimate, 1e-150);
  EXPECT_NEAR(result.value, 0x1p-52, 1e-15 * 0x1p-52);
}

TEST(Adaptive, StopsAtAValueThatIsNotFinite) {
  AdaptiveResult result{7.0, 8.0, 9};
  QuadratureWork work;
  int calls = 0;
  const Status status = IntegrateAdaptive(
      [&calls](double) {
        ++calls;
        return calls == 3 ? std::numeric_limits<double>::infinity() : 1.0;
      },
      0.0, 1.0, AdaptiveOptions{}, result, work);
  EXPECT_EQ(status.code(), ErrorCode::kNumerical);
  EXPECT_EQ(calls, 3);
  EXPECT_EQ(work.integrand_evaluations, 3);
  EXPECT_EQ(work.integrals, 1);
  EXPECT_EQ(work.failed_integrals, 1);
  EXPECT_EQ(result.value, 7.0);
  EXPECT_EQ(result.error_estimate, 8.0);
  EXPECT_EQ(result.intervals, 9);
}

TEST(Adaptive, RefusesArgumentsOutsideTheirRanges) {
  constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
  constexpr double kInf = std::numeric_limits<double>::infinity();
  const auto refused = [](double lower, double upper,
                          const AdaptiveOptions& options) {
    AdaptiveResult result{7.0, 8.0, 9};
    QuadratureWork work;
    int calls = 0;
    const Status status = IntegrateAdaptive(
        [&calls](double) {
          ++calls;
          return 1.0;
        },
        lower, upper, options, result, work);
    return status.code() == ErrorCode::kInvalidArgument && calls == 0 &&
           work.integrand_evaluations == 0 && work.integrals == 0 &&
           work.failed_integrals == 0 && result.value == 7.0 &&
           result.error_estimate == 8.0 && result.intervals == 9;
  };
  const AdaptiveOptions plain;
  EXPECT_TRUE(refused(kNan, 1.0, plain));
  EXPECT_TRUE(refused(0.0, kInf, plain));
  EXPECT_TRUE(refused(1.0, 1.0, plain));
  EXPECT_TRUE(refused(2.0, 1.0, plain));
  EXPECT_TRUE(refused(0.0, 0x1p501, plain));
  EXPECT_TRUE(refused(-0x1p501, 0.0, plain));
  EXPECT_TRUE(refused(0x1p-501, 1.0, plain));
  AdaptiveOptions options;
  options.absolute_tolerance = -1e-3;
  EXPECT_TRUE(refused(0.0, 1.0, options));
  options = plain;
  options.relative_tolerance = kNan;
  EXPECT_TRUE(refused(0.0, 1.0, options));
  options = plain;
  options.relative_tolerance = 0.0;
  EXPECT_TRUE(refused(0.0, 1.0, options));
  options = plain;
  options.absolute_tolerance = 0x1p501;
  EXPECT_TRUE(refused(0.0, 1.0, options));
  options = plain;
  options.relative_tolerance = 0x1p-501;
  EXPECT_TRUE(refused(0.0, 1.0, options));
  options = plain;
  options.gauss_points = 0;
  EXPECT_TRUE(refused(0.0, 1.0, options));
  options.gauss_points = 21;
  EXPECT_TRUE(refused(0.0, 1.0, options));
  options = plain;
  options.max_intervals = 0;
  EXPECT_TRUE(refused(0.0, 1.0, options));
  options.max_intervals = kMaxAdaptiveIntervals + 1;
  EXPECT_TRUE(refused(0.0, 1.0, options));
}

}  // namespace
}  // namespace imce
