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

struct NamedRule {
  std::string name;
  QuadratureRule rule;
};

std::vector<NamedRule> Rules() {
  std::vector<NamedRule> rules = {{"midpoint", MidpointRule()},
                                  {"trapezoidal", TrapezoidalRule()},
                                  {"Simpson", SimpsonRule()}};
  for (int n = 1; n <= 5; ++n) {
    Result<QuadratureRule> gauss = MakeGaussLegendreRule(n);
    EXPECT_TRUE(gauss.ok());
    rules.push_back({"Gauss-Legendre " + std::to_string(n), *gauss});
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
      for (int degree = 0; degree <= r.rule.degree(); ++degree) {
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
    const int next = r.rule.degree() + 1;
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

// The leading term of I - Q for the composite rule on cells of width h:
// c h^p (f^{(p-1)}(b) - f^{(p-1)}(a)), p the order, with c = -1/12
// (trapezoidal), -1/2880 (Simpson) and (n!)^4 / ((2n + 1) ((2n)!)^3) for
// Gauss-Legendre of n points (1/24 for the midpoint rule, n = 1).
double LeadingCoefficient(const NamedRule& r) {
  if (r.name == "trapezoidal") {
    return -1.0 / 12.0;
  }
  if (r.name == "Simpson") {
    return -1.0 / 2880.0;
  }
  const int n = r.rule.points();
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
    const int p = r.rule.order();
    const double c = LeadingCoefficient(r);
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
  // N points the rule is exact for K < N; for K = N the term cos(2 pi N x +
  // N) is sampled as cos N at every point, an error of cos N.
  for (extent_t points = 1; points <= 16; ++points) {
    for (const extent_t terms : {points - 1, points}) {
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
  const Case cases[] = {{nan, 1.0, 4, ErrorCode::kInvalidArgument},
                        {0.0, inf, 4, ErrorCode::kInvalidArgument},
                        {1.0, 1.0, 4, ErrorCode::kInvalidArgument},
                        {2.0, 1.0, 4, ErrorCode::kInvalidArgument},
                        {0.0, 1.0, 0, ErrorCode::kShape},
                        {0.0, 1.0, -3, ErrorCode::kShape},
                        {-1e308, 1e308, 4, ErrorCode::kInvalidArgument}};
  for (const Case& c : cases) {
    int calls = 0;
    const auto f = [&calls](double) {
      ++calls;
      return 1.0;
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

TEST(Integrate, ASumThatOverflowsIsAFailure) {
  // Finite values whose weighted sum overflows: 1e308 on [0, 4] in four
  // cells (each cell contributes 1e308), and at four periodic points over a
  // period of 4 (h = 1, sum 4e308).
  int calls = 0;
  const auto f = [&calls](double) {
    ++calls;
    return 1e308;
  };
  double integral = 42.0;
  QuadratureWork work;
  Status status =
      IntegrateInterval(f, 0.0, 4.0, 4, MidpointRule(), integral, work);
  EXPECT_EQ(status.code(), ErrorCode::kNumerical);
  EXPECT_EQ(status.message(), "the sum is not finite");
  EXPECT_EQ(calls, 4);
  EXPECT_EQ(integral, 42.0);
  status = IntegratePeriodic(f, 0.0, 4.0, 4, integral, work);
  EXPECT_EQ(status.code(), ErrorCode::kNumerical);
  EXPECT_EQ(status.message(), "the sum is not finite");
  EXPECT_EQ(calls, 8);
  EXPECT_EQ(integral, 42.0);
  EXPECT_EQ(work.integrand_evaluations, 8);
  EXPECT_EQ(work.integrals, 2);
  EXPECT_EQ(work.failed_integrals, 2);
}

}  // namespace
}  // namespace imce
