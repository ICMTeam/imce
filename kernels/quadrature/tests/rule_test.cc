// SPDX-License-Identifier: Apache-2.0
// Tests of the rules of kernels.quadrature on [-1, 1]. The expected values
// are independent of the code under test: closed forms of the nodes and
// weights (midpoint, trapezoidal, Simpson, Gauss-Legendre of 1 to 5 points),
// the exact moments int_{-1}^{1} t^k dt = 2 / (k + 1) for even k and 0 for
// odd k, the exact integrals of the Chebyshev polynomials
// T_k(t) = cos(k arccos t) (2 / (1 - k^2) for even k, 0 for odd k), and the
// exact error of the n-point Gauss-Legendre rule on t^{2n},
// E_n = 2^{2n+1} (n!)^4 / ((2n + 1) ((2n)!)^2). The Chebyshev polynomials are
// evaluated through cos and arccos, not through the Legendre recurrence the
// rules are built with. A rule with positive weights whose moments agree with
// the exact ones to the tolerance agrees, to within rounding, with the
// Gauss-Legendre rule (the unique n-point rule exact to degree 2n - 1); the
// tests show that agreement, not an identity.
#include "imce/kernels/quadrature/rule.h"

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <numbers>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"

namespace imce {
namespace {

// Gauss-Legendre nodes and weights against their closed forms: the forms are
// evaluated with a few roundings of numbers at most 2 in magnitude, and the
// nodes are the converged Newton iterates; a few units in the last place
// near 1 (2^-52 = 2.2e-16) allow both.
constexpr double kClosedFormTolerance = 1e-15;

// Moments sum_j w_j t_j^k: at most 64 terms with |w_j t_j^k| <= w_j and
// sum w_j = 2, so rounding contributes at most about 64 * 2 * 2^-53, plus
// the effect of node errors of a few 1e-16 on t^k, at most k times that
// (k <= 128). 1e-13 covers both with a margin. The same bound serves the
// Chebyshev moments, where arccos near +-1 amplifies node errors by up to
// about n and the factor k follows (largest error seen: 9e-15, in an
// independent double-precision computation of the same sums).
constexpr double kMomentTolerance = 1e-13;

// The largest number of Gauss-Legendre points the specification supports
// (rule.h), stated here so that the tests cover it whatever the constant.
constexpr int kSpecifiedMaxPoints = 64;
static_assert(kMaxQuadraturePoints == kSpecifiedMaxPoints);

double Moment(int k) { return k % 2 == 0 ? 2.0 / (k + 1.0) : 0.0; }

double RuleMoment(const QuadratureRule& rule, int k) {
  double sum = 0.0;
  for (int j = 0; j < rule.points(); ++j) {
    double power = 1.0;
    for (int m = 0; m < k; ++m) {
      power *= rule.node(j);
    }
    sum += rule.weight(j) * power;
  }
  return sum;
}

QuadratureRule Gauss(int points) {
  Result<QuadratureRule> rule = MakeGaussLegendreRule(points);
  EXPECT_TRUE(rule.ok()) << points << ": " << rule.status().message();
  return *rule;
}

void ExpectRule(const QuadratureRule& rule, const std::vector<double>& nodes,
                const std::vector<double>& weights, double tolerance) {
  ASSERT_EQ(rule.points(), static_cast<int>(nodes.size()));
  for (int j = 0; j < rule.points(); ++j) {
    const auto i = static_cast<std::size_t>(j);
    EXPECT_NEAR(rule.node(j), nodes[i], tolerance) << j;
    EXPECT_NEAR(rule.weight(j), weights[i], tolerance) << j;
  }
}

TEST(QuadratureRule, TheNewtonCotesRulesAreTheirDefinitions) {
  const QuadratureRule midpoint = MidpointRule();
  EXPECT_EQ(midpoint.degree(), 1);
  EXPECT_EQ(midpoint.order(), 2);
  ExpectRule(midpoint, {0.0}, {2.0}, 0.0);
  const QuadratureRule trapezoidal = TrapezoidalRule();
  EXPECT_EQ(trapezoidal.degree(), 1);
  EXPECT_EQ(trapezoidal.order(), 2);
  ExpectRule(trapezoidal, {-1.0, 1.0}, {1.0, 1.0}, 0.0);
  const QuadratureRule simpson = SimpsonRule();
  EXPECT_EQ(simpson.degree(), 3);
  EXPECT_EQ(simpson.order(), 4);
  ExpectRule(simpson, {-1.0, 0.0, 1.0}, {1.0 / 3.0, 4.0 / 3.0, 1.0 / 3.0}, 0.0);
}

TEST(QuadratureRule, TheNewtonCotesRulesHaveExactlyTheirDegree) {
  // Exact on every monomial up to the degree; the next monomial has the
  // stated error: midpoint 2/3 - 0, trapezoidal 2/3 - 2, Simpson
  // 2/5 - 2/3 (t^4).
  struct Case {
    QuadratureRule rule;
    double next_rule_moment;
  };
  const Case cases[] = {{MidpointRule(), 0.0},
                        {TrapezoidalRule(), 2.0},
                        {SimpsonRule(), 2.0 / 3.0}};
  for (const Case& c : cases) {
    for (int k = 0; k <= c.rule.degree(); ++k) {
      EXPECT_NEAR(RuleMoment(c.rule, k), Moment(k), kMomentTolerance)
          << c.rule.points() << " points, t^" << k;
    }
    EXPECT_NEAR(RuleMoment(c.rule, c.rule.degree() + 1), c.next_rule_moment,
                kMomentTolerance);
    EXPECT_GT(std::fabs(c.next_rule_moment - Moment(c.rule.degree() + 1)), 0.2);
  }
}

TEST(GaussLegendre, MatchesTheClosedFormsOfOneToFivePoints) {
  ExpectRule(Gauss(1), {0.0}, {2.0}, kClosedFormTolerance);
  const double a = std::numbers::inv_sqrt3;
  ExpectRule(Gauss(2), {-a, a}, {1.0, 1.0}, kClosedFormTolerance);
  const double b = std::sqrt(3.0 / 5.0);
  ExpectRule(Gauss(3), {-b, 0.0, b}, {5.0 / 9.0, 8.0 / 9.0, 5.0 / 9.0},
             kClosedFormTolerance);
  const double r = 2.0 * std::sqrt(6.0 / 5.0) / 7.0;
  const double inner = std::sqrt((3.0 / 7.0) - r);
  const double outer = std::sqrt((3.0 / 7.0) + r);
  const double w_inner = (18.0 + std::sqrt(30.0)) / 36.0;
  const double w_outer = (18.0 - std::sqrt(30.0)) / 36.0;
  ExpectRule(Gauss(4), {-outer, -inner, inner, outer},
             {w_outer, w_inner, w_inner, w_outer}, kClosedFormTolerance);
  const double s = 2.0 * std::sqrt(10.0 / 7.0);
  const double near = std::sqrt(5.0 - s) / 3.0;
  const double far = std::sqrt(5.0 + s) / 3.0;
  const double w_near = (322.0 + (13.0 * std::sqrt(70.0))) / 900.0;
  const double w_far = (322.0 - (13.0 * std::sqrt(70.0))) / 900.0;
  ExpectRule(Gauss(5), {-far, -near, 0.0, near, far},
             {w_far, w_near, 128.0 / 225.0, w_near, w_far},
             kClosedFormTolerance);
}

TEST(GaussLegendre, EveryRuleIntegratesMonomialsUpToItsDegree) {
  for (int n = 1; n <= kSpecifiedMaxPoints; ++n) {
    const QuadratureRule rule = Gauss(n);
    ASSERT_EQ(rule.points(), n);
    EXPECT_EQ(rule.degree(), (2 * n) - 1);
    EXPECT_EQ(rule.order(), 2 * n);
    for (int j = 0; j < n; ++j) {
      // Inside (-1, 1), increasing, symmetric, positive symmetric weights.
      EXPECT_GT(rule.node(j), -1.0) << n;
      EXPECT_LT(rule.node(j), 1.0) << n;
      if (j > 0) {
        EXPECT_LT(rule.node(j - 1), rule.node(j)) << n << " " << j;
      }
      EXPECT_EQ(rule.node(j), -rule.node(n - 1 - j)) << n << " " << j;
      EXPECT_GT(rule.weight(j), 0.0) << n << " " << j;
      EXPECT_EQ(rule.weight(j), rule.weight(n - 1 - j)) << n << " " << j;
    }
    for (int k = 0; k <= rule.degree(); ++k) {
      EXPECT_NEAR(RuleMoment(rule, k), Moment(k), kMomentTolerance)
          << n << " points, t^" << k;
    }
  }
}

TEST(GaussLegendre, TheNextMonomialHasTheExactError) {
  // On t^{2n} the rule falls short by
  // E_n = 2^{2n+1} (n!)^4 / ((2n + 1) ((2n)!)^2), so its degree is exactly
  // 2n - 1. Checked while E_n is at least 1e-11, far above the moment
  // tolerance (n <= 18; E_18 = 4.5e-11, E_19 = 1.1e-11).
  for (int n = 1; n <= 18; ++n) {
    double factorial = 1.0;
    for (int m = 2; m <= n; ++m) {
      factorial *= m;
    }
    double factorial_2n = factorial;
    for (int m = n + 1; m <= 2 * n; ++m) {
      factorial_2n *= m;
    }
    const double error = std::ldexp(1.0, (2 * n) + 1) * std::pow(factorial, 4) /
                         (((2.0 * n) + 1.0) * factorial_2n * factorial_2n);
    ASSERT_GE(error, 1e-11) << n;
    EXPECT_NEAR(RuleMoment(Gauss(n), 2 * n), Moment(2 * n) - error,
                kMomentTolerance)
        << n;
  }
}

TEST(GaussLegendre,
     EveryRuleHasTheExactErrorOnTheFirstChebyshevPolynomialItMisses) {
  // For every n from 1 to 64 the rule integrates T_k exactly for k <= 2n - 1
  // and misses T_{2n} = 2^{2n-1} t^{2n} + (lower degree) by exactly
  // 2^{2n-1} E_n = a_n / (2n + 1), a_n = prod_{m=1}^{n} (2m / (2m - 1))^2,
  // between 1.3 and 1.6 for these n. So the degree is exactly 2n - 1 for
  // every supported size, and the composite rule's error has the nonzero
  // leading coefficient c_n = E_n / (2^{2n+1} (2n)!) of h^{2n}: design order
  // 2n, measured directly for n <= 5 in integrate_test.cc, where rounding
  // allows it.
  for (int n = 1; n <= kSpecifiedMaxPoints; ++n) {
    const QuadratureRule rule = Gauss(n);
    const auto chebyshev = [&rule](int k) {
      double sum = 0.0;
      for (int j = 0; j < rule.points(); ++j) {
        sum += rule.weight(j) * std::cos(k * std::acos(rule.node(j)));
      }
      return sum;
    };
    for (int k = 0; k < 2 * n; ++k) {
      const double exact = k % 2 == 0 ? 2.0 / (1.0 - (k * k)) : 0.0;
      EXPECT_NEAR(chebyshev(k), exact, kMomentTolerance)
          << n << " points, T_" << k;
    }
    double a = 1.0;
    for (int m = 1; m <= n; ++m) {
      const double ratio = (2.0 * m) / ((2.0 * m) - 1.0);
      a *= ratio * ratio;
    }
    const double missed = a / ((2.0 * n) + 1.0);
    ASSERT_GT(missed, 1.0) << n;
    const double exact = 2.0 / (1.0 - (4.0 * n * n));
    EXPECT_NEAR(chebyshev(2 * n), exact - missed, kMomentTolerance) << n;
  }
}

TEST(GaussLegendre, RefusesAnUnsupportedNumberOfPoints) {
  for (const int points : {0, -1, kSpecifiedMaxPoints + 1, 1000}) {
    EXPECT_EQ(MakeGaussLegendreRule(points).status().code(),
              ErrorCode::kInvalidArgument)
        << points;
  }
}

}  // namespace
}  // namespace imce
