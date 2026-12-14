// SPDX-License-Identifier: Apache-2.0
// Tests of composite and periodic integration in kernels.quadrature. The
// expected values are closed forms independent of the code under test:
// antiderivatives of polynomials and of cos, the leading term of the error
// expansion of each composite rule, and for the periodic trapezoidal rule
// the exact integrals of trigonometric polynomials and the exact error on
// 1 / (a + b cos 2 pi x).
#include "imce/kernels/quadrature/integrate.h"

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>
#include <string>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/kernels/quadrature/rule.h"

namespace imce {
namespace {

// Polynomials of degree at most 9 on [0.5, 2] with coefficients 1: the terms
// are below 2^10 and positive, the integrals between 1.5 and about 2000, so
// the composite sums (at most 3 x 5 terms) round to a relative error of a
// few 1e-16; 1e-13 relative leaves a wide margin.
constexpr double kExactRelativeTolerance = 1e-13;

// The error at 4 cells, relative to the leading term of the expansion, is
// 1 + O(h^2) with h = 5/4 for cos on [0, 5]: the largest deviation over the
// rules tested is 6% (Gauss-Legendre of 5 points); at 8 cells it is below
// 1.5% where the error is above rounding.
constexpr double kLeadingTermTolerance4 = 0.1;
constexpr double kLeadingTermTolerance8 = 0.02;

// Errors at least this large are far above the rounding of the sums (about
// 1e-15 for integrals near 1).
constexpr double kAboveRounding = 1e-12;

// The periodic sums: at most 32 values below 1 times h; rounding of the sum
// and of each cos is a few 1e-16.
constexpr double kPeriodicTolerance = 1e-15;

// Trigonometric polynomials with up to 16 terms of magnitude 1 at 16
// points: rounding of each sum about 16 * 16 * 2^-53.
constexpr double kTrigonometricTolerance = 1e-13;

// A rule with its degree and the leading coefficient c of its composite
// error c h^{d+1} (f^{(d)}(b) - f^{(d)}(a)), both from the specification,
// not from the rule: c = 1/24 (midpoint), -1/12 (trapezoidal), -1/2880
// (Simpson), (n!)^4 / ((2n + 1) ((2n)!)^3) (Gauss-Legendre of n points,
// degree 2n - 1).
struct NamedRule {
  std::string name;
  QuadratureRule rule;
  int degree;
  double coefficient;
};

double GaussCoefficient(int n) {
  double factorial = 1.0;
  for (int m = 2; m <= n; ++m) {
    factorial *= m;
  }
  double factorial_2n = factorial;
  for (int m = n + 1; m <= 2 * n; ++m) {
    factorial_2n *= m;
  }
  return std::pow(factorial, 4) /
         (((2.0 * n) + 1.0) * std::pow(factorial_2n, 3));
}

std::vector<NamedRule> Rules() {
  std::vector<NamedRule> rules = {
      {"midpoint", MidpointRule(), 1, 1.0 / 24.0},
      {"trapezoidal", TrapezoidalRule(), 1, -1.0 / 12.0},
      {"Simpson", SimpsonRule(), 3, -1.0 / 2880.0}};
  for (int n = 1; n <= 5; ++n) {
    Result<QuadratureRule> gauss = MakeGaussLegendreRule(n);
    EXPECT_TRUE(gauss.ok());
    rules.push_back({"Gauss-Legendre " + std::to_string(n), *gauss, (2 * n) - 1,
                     GaussCoefficient(n)});
  }
  return rules;
}

double Integrate(const QuadratureRule& rule, double lower, double upper,
                 extent_t cells, double (*f)(double)) {
  double integral = std::numeric_limits<double>::quiet_NaN();
  QuadratureWork work;
  const Status status =
      IntegrateInterval(f, lower, upper, cells, rule, integral, work);
  EXPECT_TRUE(status.ok()) << status.message();
  return integral;
}

TEST(IntegrateInterval, IsExactForPolynomialsUpToTheDegree) {
  constexpr double kLower = 0.5;
  constexpr double kUpper = 2.0;
  for (const NamedRule& r : Rules()) {
    for (const extent_t cells : {extent_t{1}, extent_t{3}}) {
      for (int degree = 0; degree <= r.degree; ++degree) {
        // p(x) = 1 + x + ... + x^degree; int = sum (b^{k+1} - a^{k+1})/(k+1).
        const auto p = [degree](double x) {
          double sum = 0.0;
          double power = 1.0;
          for (int k = 0; k <= degree; ++k) {
            sum += power;
            power *= x;
          }
          return sum;
        };
        double exact = 0.0;
        for (int k = 0; k <= degree; ++k) {
          exact +=
              (std::pow(kUpper, k + 1) - std::pow(kLower, k + 1)) / (k + 1.0);
        }
        double integral = 0.0;
        QuadratureWork work;
        ASSERT_TRUE(
            IntegrateInterval(p, kLower, kUpper, cells, r.rule, integral, work)
                .ok());
        EXPECT_NEAR(integral, exact, kExactRelativeTolerance * exact)
            << r.name << ", " << cells << " cells, degree " << degree;
      }
    }
    // One degree more is not exact on one cell: the error of x^{d+1} is
    // c (b - a)^{d+2} (d+1)! / ... , relative above 1e-9 for these rules.
    const int next = r.degree + 1;
    const auto monomial = [next](double x) { return std::pow(x, next); };
    double integral = 0.0;
    QuadratureWork work;
    ASSERT_TRUE(
        IntegrateInterval(monomial, kLower, kUpper, 1, r.rule, integral, work)
            .ok());
    const double exact =
        (std::pow(kUpper, next + 1) - std::pow(kLower, next + 1)) /
        (next + 1.0);
    EXPECT_GT(std::fabs(integral - exact), 1e-9 * exact) << r.name;
  }
}

TEST(IntegrateInterval, ShowsTheDesignOrderOnASmoothPeriodicIntegrand) {
  // cos x on [0, 5], not a whole period (on whole periods the composite
  // rules converge faster than their design order). The m-th derivative of
  // cos is cos(x + m pi / 2).
  constexpr double kLower = 0.0;
  constexpr double kUpper = 5.0;
  const double exact = std::sin(kUpper) - std::sin(kLower);
  const auto derivative = [](int m, double x) {
    return std::cos(x + (m * std::numbers::pi / 2.0));
  };
  for (const NamedRule& r : Rules()) {
    EXPECT_EQ(r.rule.degree(), r.degree) << r.name;
    const int p = r.degree + 1;
    const double c = r.coefficient;
    int checked = 0;
    for (const extent_t cells : {extent_t{4}, extent_t{8}}) {
      const double h = (kUpper - kLower) / static_cast<double>(cells);
      const double leading =
          c * std::pow(h, p) *
          (derivative(p - 1, kUpper) - derivative(p - 1, kLower));
      const double error =
          exact - Integrate(r.rule, kLower, kUpper, cells,
                            [](double x) { return std::cos(x); });
      if (std::fabs(error) < kAboveRounding) {
        continue;
      }
      const double tolerance =
          cells == 4 ? kLeadingTermTolerance4 : kLeadingTermTolerance8;
      EXPECT_NEAR(error / leading, 1.0, tolerance)
          << r.name << ", " << cells << " cells: error " << error
          << ", leading term " << leading;
      ++checked;
    }
    EXPECT_GE(checked, 1) << r.name;
    if (p <= 8) {
      EXPECT_EQ(checked, 2) << r.name;
    }
  }
}

TEST(IntegrateInterval, EvaluatesTheMappedPointsInOrder) {
  // The trapezoidal rule on [0, 1] in two cells: 0, 1/2 | 1/2, 1.
  std::vector<double> points;
  const auto f = [&points](double x) {
    points.push_back(x);
    return x;
  };
  double integral = 0.0;
  QuadratureWork work;
  ASSERT_TRUE(
      IntegrateInterval(f, 0.0, 1.0, 2, TrapezoidalRule(), integral, work)
          .ok());
  EXPECT_EQ(points, (std::vector<double>{0.0, 0.5, 0.5, 1.0}));
  EXPECT_EQ(integral, 0.5);
}

TEST(IntegrateInterval, EvaluatesOnlyInsideTheIntervalWithSharedEnds) {
  // [1, 2^55]: the half width (2^55 - 1) / 2 rounds to 2^54 and the middle
  // 1 + 2^54 to 2^54, so middle - half would be 0, outside the interval. The
  // end nodes map to the cell ends exactly, the others are limited to the
  // cell, and neighbouring cells share their ends.
  constexpr double kLower = 1.0;
  constexpr double kUpper = 0x1p55;
  for (const NamedRule& r : Rules()) {
    for (const extent_t cells : {extent_t{1}, extent_t{3}}) {
      std::vector<double> points;
      const auto f = [&points](double x) {
        points.push_back(x);
        return 1.0;
      };
      double integral = 0.0;
      QuadratureWork work;
      ASSERT_TRUE(
          IntegrateInterval(f, kLower, kUpper, cells, r.rule, integral, work)
              .ok());
      ASSERT_EQ(points.size(),
                static_cast<std::size_t>(cells * r.rule.points()));
      for (std::size_t i = 0; i < points.size(); ++i) {
        EXPECT_GE(points[i], kLower) << r.name << " " << i;
        EXPECT_LE(points[i], kUpper) << r.name << " " << i;
        if (i > 0) {
          EXPECT_LE(points[i - 1], points[i]) << r.name << " " << i;
        }
      }
      if (r.rule.node(0) == -1.0) {
        EXPECT_EQ(points.front(), kLower) << r.name;
        EXPECT_EQ(points.back(), kUpper) << r.name;
        const auto per_cell = static_cast<std::size_t>(r.rule.points());
        for (std::size_t c = 1; c < static_cast<std::size_t>(cells); ++c) {
          EXPECT_EQ(points[(c * per_cell) - 1], points[c * per_cell])
              << r.name << " cell " << c;
        }
      }
    }
  }
}

TEST(Integrate, KeepsTheContributionOfASubnormalWidth) {
  // The constant 2^1022 over [0, d], d = 2^-1074 the smallest subnormal,
  // has the integral 2^-52; h / 2 underflows to 0, so the rules multiply
  // by the width, not by its half (with h / 2 the result would be 0). The
  // periodic rule of two points over [0, 2 d] gives the same.
  const double d = std::numeric_limits<double>::denorm_min();
  const auto f = [](double) { return 0x1p1022; };
  for (const NamedRule& r : Rules()) {
    double integral = 0.0;
    QuadratureWork work;
    ASSERT_TRUE(IntegrateInterval(f, 0.0, d, 1, r.rule, integral, work).ok())
        << r.name;
    // The rounded weights sum to 2 within a few units in the last place.
    EXPECT_NEAR(integral, 0x1p-52, kExactRelativeTolerance * 0x1p-52) << r.name;
  }
  // The reciprocal scales: the constant d over [0, 2^1022] also has the
  // integral 2^-52; the weighted values w_j d would round to 0 or d, so the
  // values are scaled before they are weighted. In three cells each
  // contributes a third.
  const auto tiny = [d](double) { return d; };
  for (const NamedRule& r : Rules()) {
    for (const extent_t cells : {extent_t{1}, extent_t{3}}) {
      double integral = 0.0;
      QuadratureWork work;
      ASSERT_TRUE(
          IntegrateInterval(tiny, 0.0, 0x1p1022, cells, r.rule, integral, work)
              .ok())
          << r.name;
      EXPECT_NEAR(integral, 0x1p-52, kExactRelativeTolerance * 0x1p-52)
          << r.name << ", " << cells << " cells";
    }
  }
  double integral = 0.0;
  QuadratureWork work;
  ASSERT_TRUE(IntegratePeriodic(f, 0.0, d, 1, integral, work).ok());
  EXPECT_EQ(integral, 0x1p-52);
  ASSERT_TRUE(IntegratePeriodic(f, 0.0, 2.0 * d, 2, integral, work).ok());
  EXPECT_EQ(integral, 0x1p-51);
}

TEST(IntegrateInterval, KeepsTheRemainderOfACancellingCell) {
  // Simpson on one cell [0, 2^960] with the values -2^51, 2^49 and
  // 3 * 2^-1022 at its points: the first two weighted values cancel
  // exactly, and the integral is (h / 6)(3 * 2^-1022) = 2^-63. The cell sum,
  // scaled by 2^-52, is then 2^-1074; it is renormalised before the width
  // and the scale are applied, so the remainder is not lost to underflow.
  const auto f = [](double x) {
    if (x == 0.0) {
      return -0x1p51;
    }
    if (x == 0x1p959) {
      return 0x1p49;
    }
    return 3.0 * 0x1p-1022;
  };
  double integral = 0.0;
  QuadratureWork work;
  ASSERT_TRUE(
      IntegrateInterval(f, 0.0, 0x1p960, 1, SimpsonRule(), integral, work)
          .ok());
  EXPECT_EQ(integral, 0x1p-63);
}

TEST(IntegrateInterval, ChargesEveryEvaluation) {
  for (const NamedRule& r : Rules()) {
    int calls = 0;
    const auto f = [&calls](double x) {
      ++calls;
      return x;
    };
    double integral = 0.0;
    QuadratureWork work;
    ASSERT_TRUE(IntegrateInterval(f, 0.0, 1.0, 7, r.rule, integral, work).ok());
    EXPECT_EQ(calls, 7 * r.rule.points()) << r.name;
    EXPECT_EQ(work.integrand_evaluations, calls) << r.name;
    EXPECT_EQ(work.integrals, 1);
    EXPECT_EQ(work.failed_integrals, 0);
  }
}

TEST(IntegratePeriodic, IsExactForTrigonometricPolynomialsBelowThePoints) {
  // f(x) = sum_{k=0}^{K} cos(2 pi k x + k) on [0, 1]: int = cos 0 = 1. With
  // N points the rule is exact for every K < N; for K = N the term
  // cos(2 pi N x + N) is sampled as cos N at every point, an error of cos N.
  for (extent_t points = 1; points <= 16; ++points) {
    for (extent_t terms = 0; terms <= points; ++terms) {
      const auto f = [terms](double x) {
        double sum = 0.0;
        for (extent_t k = 0; k <= terms; ++k) {
          const auto kd = static_cast<double>(k);
          sum += std::cos((2.0 * std::numbers::pi * kd * x) + kd);
        }
        return sum;
      };
      double integral = 0.0;
      QuadratureWork work;
      ASSERT_TRUE(IntegratePeriodic(f, 0.0, 1.0, points, integral, work).ok());
      const double expected =
          terms < points ? 1.0 : 1.0 + std::cos(static_cast<double>(points));
      EXPECT_NEAR(integral, expected, kTrigonometricTolerance)
          << points << " points, degree " << terms;
    }
  }
}

TEST(IntegratePeriodic, ConvergesGeometricallyOnAnAnalyticIntegrand) {
  // f(x) = 1 / (a + b cos 2 pi x), a = 2, b = 1, has the integral
  // I = 1 / sqrt(a^2 - b^2) over [0, 1] and the Fourier coefficients
  // I (-rho)^{|k|}, rho = (a - sqrt(a^2 - b^2)) / b = 2 - sqrt 3. The rule
  // of N points adds the coefficients of k = +-N, +-2N, ..., so its error is
  // exactly 2 I q / (1 - q) with q = (-rho)^N: geometric convergence with
  // ratio rho = 0.268 per point.
  constexpr double kA = 2.0;
  constexpr double kB = 1.0;
  const double exact = 1.0 / std::sqrt((kA * kA) - (kB * kB));
  const double rho = (kA - std::sqrt((kA * kA) - (kB * kB))) / kB;
  const auto f = [](double x) {
    return 1.0 / (kA + (kB * std::cos(2.0 * std::numbers::pi * x)));
  };
  for (extent_t points = 1; points <= 32; ++points) {
    const double q = std::pow(-rho, static_cast<double>(points));
    const double expected = exact + (2.0 * exact * q / (1.0 - q));
    double integral = 0.0;
    QuadratureWork work;
    ASSERT_TRUE(IntegratePeriodic(f, 0.0, 1.0, points, integral, work).ok());
    EXPECT_NEAR(integral, expected, kPeriodicTolerance) << points;
    EXPECT_EQ(work.integrand_evaluations, points);
  }
}

TEST(IntegratePeriodic, EvaluatesTheNodesInOrder) {
  std::vector<double> points;
  const auto f = [&points](double x) {
    points.push_back(x);
    return 1.0;
  };
  double integral = 0.0;
  QuadratureWork work;
  ASSERT_TRUE(IntegratePeriodic(f, -1.0, 1.0, 4, integral, work).ok());
  EXPECT_EQ(points, (std::vector<double>{-1.0, -0.5, 0.0, 0.5}));
  EXPECT_EQ(integral, 2.0);
  EXPECT_EQ(work.integrand_evaluations, 4);
  EXPECT_EQ(work.integrals, 1);
  EXPECT_EQ(work.failed_integrals, 0);
}

bool SameWork(const QuadratureWork& a, const QuadratureWork& b) {
  return a.integrand_evaluations == b.integrand_evaluations &&
         a.integrals == b.integrals && a.failed_integrals == b.failed_integrals;
}

TEST(Integrate, RefusesABadIntervalWithoutWork) {
  const double inf = std::numeric_limits<double>::infinity();
  const double nan = std::numeric_limits<double>::quiet_NaN();
  struct Case {
    double lower;
    double upper;
    extent_t parts;
    ErrorCode code;
  };
  const Case cases[] = {
      {nan, 1.0, 4, ErrorCode::kInvalidArgument},
      {0.0, inf, 4, ErrorCode::kInvalidArgument},
      {1.0, 1.0, 4, ErrorCode::kInvalidArgument},
      {2.0, 1.0, 4, ErrorCode::kInvalidArgument},
      {0.0, 1.0, 0, ErrorCode::kShape},
      {0.0, 1.0, -3, ErrorCode::kShape},
      {-1e308, 1e308, 4, ErrorCode::kInvalidArgument},
      // Two parts in one spacing of doubles (d at d).
      {0.0, std::numeric_limits<double>::denorm_min(), 2,
       ErrorCode::kInvalidArgument},
      {1.0, std::nextafter(1.0, 2.0), 2, ErrorCode::kInvalidArgument},
      // 2^53 + 1 parts in [0, 1], which holds 2^53 spacings of 2^-53:
      // refused, although the count converts to the double 2^53.
      {0.0, 1.0, (extent_t{1} << 53) + 1, ErrorCode::kInvalidArgument}};
  for (const Case& c : cases) {
    int calls = 0;
    // A refused call must not evaluate; if it did, NaN ends it at once.
    const auto f = [&calls](double) {
      ++calls;
      return std::numeric_limits<double>::quiet_NaN();
    };
    double integral = 42.0;
    QuadratureWork work;
    work.integrand_evaluations = 5;
    work.integrals = 2;
    work.failed_integrals = 1;
    const QuadratureWork before = work;
    EXPECT_EQ(IntegrateInterval(f, c.lower, c.upper, c.parts, SimpsonRule(),
                                integral, work)
                  .code(),
              c.code);
    EXPECT_EQ(
        IntegratePeriodic(f, c.lower, c.upper, c.parts, integral, work).code(),
        c.code);
    EXPECT_EQ(calls, 0);
    EXPECT_EQ(integral, 42.0);
    EXPECT_TRUE(SameWork(work, before));
  }
}

TEST(Integrate, AValueThatIsNotFiniteIsAFailure) {
  // The fifth call returns NaN, infinity or -infinity: the integration stops
  // there, charges the five calls and a failed integral, and leaves the
  // result unchanged.
  for (const double bad : {std::numeric_limits<double>::quiet_NaN(),
                           std::numeric_limits<double>::infinity(),
                           -std::numeric_limits<double>::infinity()}) {
    int calls = 0;
    const auto f = [&calls, bad](double) {
      ++calls;
      return calls == 5 ? bad : 1.0;
    };
    double integral = 42.0;
    QuadratureWork work;
    Status status =
        IntegrateInterval(f, 0.0, 1.0, 4, SimpsonRule(), integral, work);
    EXPECT_EQ(status.code(), ErrorCode::kNumerical);
    EXPECT_EQ(status.message(), "the integrand is not finite");
    EXPECT_EQ(calls, 5);
    EXPECT_EQ(integral, 42.0);
    EXPECT_EQ(work.integrand_evaluations, 5);
    EXPECT_EQ(work.integrals, 1);
    EXPECT_EQ(work.failed_integrals, 1);

    calls = 0;
    status = IntegratePeriodic(f, 0.0, 1.0, 8, integral, work);
    EXPECT_EQ(status.code(), ErrorCode::kNumerical);
    EXPECT_EQ(calls, 5);
    EXPECT_EQ(integral, 42.0);
    EXPECT_EQ(work.integrand_evaluations, 10);
    EXPECT_EQ(work.integrals, 2);
    EXPECT_EQ(work.failed_integrals, 2);
  }
}

struct Overflow {
  int calls = 0;
  double integral = 42.0;
  QuadratureWork work;
};

void ExpectSumFailure(const Status& status, const Overflow& o, int calls) {
  EXPECT_EQ(status.code(), ErrorCode::kNumerical);
  EXPECT_EQ(status.message(), "the sum is not finite");
  EXPECT_EQ(o.calls, calls);
  EXPECT_EQ(o.integral, 42.0);
  EXPECT_EQ(o.work.integrand_evaluations, calls);
  EXPECT_EQ(o.work.integrals, 1);
  EXPECT_EQ(o.work.failed_integrals, 1);
}

TEST(Integrate, ASumThatOverflowsIsAFailureAtOnce) {
  // Finite values whose sums overflow; each integration stops at the first
  // sum that is not finite.
  {
    // Midpoint, 1e308 on cells of width 1: each cell contributes 1e308 (the
    // weighted value 2e308 is not formed, the values being scaled), and the
    // second partial sum is infinite.
    Overflow o;
    const auto f = [&o](double) {
      ++o.calls;
      return 1e308;
    };
    ExpectSumFailure(
        IntegrateInterval(f, 0.0, 4.0, 4, MidpointRule(), o.integral, o.work),
        o, 2);
  }
  {
    // Midpoint, 1e307 on one cell of width 100: the cell sum 2e307 is
    // finite, its contribution 100 * 1e307 is not.
    Overflow o;
    const auto f = [&o](double) {
      ++o.calls;
      return 1e307;
    };
    ExpectSumFailure(
        IntegrateInterval(f, 0.0, 100.0, 1, MidpointRule(), o.integral, o.work),
        o, 1);
  }
  {
    // Periodic, 1e308 at four points: the second partial sum is infinite.
    Overflow o;
    const auto f = [&o](double) {
      ++o.calls;
      return 1e308;
    };
    ExpectSumFailure(IntegratePeriodic(f, 0.0, 4.0, 4, o.integral, o.work), o,
                     2);
  }
  {
    // Periodic, 1e308 at one point over a period of 4: the sum is finite,
    // L S and S L / N are not.
    Overflow o;
    const auto f = [&o](double) {
      ++o.calls;
      return 1e308;
    };
    ExpectSumFailure(IntegratePeriodic(f, 0.0, 4.0, 1, o.integral, o.work), o,
                     1);
  }
}

TEST(IntegratePeriodic, ScalesALargeSumWithoutOverflow) {
  // 1e307 at 16 points over a period of 16: the sum S = 1.6e308 is finite
  // but L S is not, so the rule returns (S / N) L, the exact integral
  // 1.6e308 to the rounding of the sums.
  int calls = 0;
  const auto f = [&calls](double) {
    ++calls;
    return 1e307;
  };
  double integral = 0.0;
  QuadratureWork work;
  ASSERT_TRUE(IntegratePeriodic(f, 0.0, 16.0, 16, integral, work).ok());
  EXPECT_NEAR(integral, 1.6e308, kExactRelativeTolerance * 1.6e308);
  EXPECT_EQ(calls, 16);
}

}  // namespace
}  // namespace imce
