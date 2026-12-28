// SPDX-License-Identifier: Apache-2.0
// Tests of the Gauss rules of kernels.quadrature.rules (gauss_rules.h).
// Expected values are independent of the code under test: the reference
// rules of tests/reference_rules.h (70-digit computation by another route,
// see tests/reference/make_reference.py), closed forms (Gauss-Chebyshev,
// small Lobatto, Radau, Hermite and Laguerre rules), exact moments (Beta
// and Gamma functions through rules_test::LogGamma, Stirling's series), and
// the exact shortfall of an n-point Gauss rule on a polynomial of degree 2n
// with leading coefficient 1, which is the squared norm of the monic
// orthogonal polynomial (closed forms of Szego, Orthogonal Polynomials,
// 4.3.4, 5.5 and 5.1).
#include "imce/kernels/quadrature/gauss_rules.h"

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/kernels/quadrature/cubature_rule.h"
#include "imce/kernels/quadrature/rule.h"
#include "reference_rules.h"
#include "rules_test_support.h"

namespace imce {
namespace {

using rules_test::ExpectEqualsReference;
using rules_test::Get;
using rules_test::Power;
using rules_test::RuleSum;

// Moments: every term of the sums below is non-negative (or the sums are
// compared with the sum of absolute terms), so rounding in the sum is a
// few units of the scale, and a node error of a few units of max(1, |t|)
// changes (1 + t)^k or (t / s)^k by at most k = 199 times that relative.
// The weights dominate: a weight near an end of the interval, where
// (1 + t)^k concentrates, is computed at the rounded node and moves with it
// by a relative amount up to about n^2 u (u = 2^-52; the largest seen in
// these tests is 0.4 n^2 u). 1e-11 relative bounds 4.5 n^2 u at n = 100.
constexpr double kMomentTolerance = 1e-11;

// Gauss-Chebyshev weights against pi / n: the same sensitivity, n^2 u at
// most 2.2e-12 for n = 100 (largest seen 0.21 n^2 u); 5e-12 relative.
constexpr double kChebyshevWeightTolerance = 5e-12;

// The shortfall at degree 2n is checked while the monic norm exceeds 1e-9
// of the integral (the moment tolerance then resolves it to 1e-2 or
// better); at least the first kLeastShortfalls sizes always qualify.
constexpr int kLeastShortfalls = 4;

// A miss beyond the degree is significant when it exceeds this relative
// size (far above the moment tolerance).
constexpr double kMissThreshold = 1e-9;

std::string Name(const char* family, int n, double a = 0.0, double b = 0.0) {
  return std::string(family) + " n=" + std::to_string(n) +
         " a=" + std::to_string(a) + " b=" + std::to_string(b);
}

// int_{-1}^{1} (1 - t)^a (1 + t)^(b + k) dt = 2^(a+b+k+1) B(a + 1, b + k + 1).
double JacobiShiftedMoment(double a, double b, int k) {
  return std::exp(((a + b + k + 1.0) * std::numbers::ln2) +
                  rules_test::LogGamma(a + 1.0) +
                  rules_test::LogGamma(b + k + 1.0) -
                  rules_test::LogGamma(a + b + k + 2.0));
}

// Squared norm of the monic Jacobi polynomial of degree n (Szego 4.3.4 with
// the leading coefficient of P_n^{(a,b)}).
double JacobiMonicNorm(double a, double b, int n) {
  const double ab = a + b;
  return std::exp(
      ((2.0 * n + ab + 1.0) * std::numbers::ln2) +
      rules_test::LogGamma(n + 1.0) + rules_test::LogGamma(n + a + 1.0) +
      rules_test::LogGamma(n + b + 1.0) + rules_test::LogGamma(n + ab + 1.0) -
      rules_test::LogGamma((2.0 * n) + ab + 1.0) -
      rules_test::LogGamma((2.0 * n) + ab + 2.0));
}

const std::vector<std::pair<double, double>>& JacobiParameters() {
  static const std::vector<std::pair<double, double>> parameters = {
      {0.0, 0.0},   {-0.5, -0.5},   {0.5, 0.5},  {-0.75, 0.3},
      {2.0, 1.0},   {1.0, 1.0},     {0.0, 1.0},  {10.0, 3.5},
      {50.0, 50.0}, {-0.999, 50.0}, {-0.5, 0.5}, {0.25, -0.9}};
  return parameters;
}

TEST(GaussRules, JacobiRulesEqualTheReference) {
  for (const reference_rules::Rule& expected : reference_rules::kJacobi) {
    const std::string what =
        Name("Jacobi", expected.points, expected.alpha, expected.beta);
    ExpectEqualsReference(
        Get(MakeGaussJacobiRule(expected.points, expected.alpha, expected.beta),
            what),
        expected, what);
  }
}

TEST(GaussRules, HermiteAndLaguerreRulesEqualTheReference) {
  for (const reference_rules::Rule& expected : reference_rules::kHermite) {
    const std::string what = Name("Hermite", expected.points);
    ExpectEqualsReference(Get(MakeGaussHermiteRule(expected.points), what),
                          expected, what);
  }
  for (const reference_rules::Rule& expected : reference_rules::kLaguerre) {
    const std::string what = Name("Laguerre", expected.points, expected.alpha);
    ExpectEqualsReference(
        Get(MakeGaussLaguerreRule(expected.points, expected.alpha), what),
        expected, what);
  }
}

TEST(GaussRules, LobattoAndRadauRulesEqualTheReference) {
  for (const reference_rules::Rule& expected : reference_rules::kLobatto) {
    const std::string what = Name("Lobatto", expected.points);
    ExpectEqualsReference(Get(MakeGaussLobattoRule(expected.points), what),
                          expected, what);
  }
  for (const reference_rules::Rule& expected : reference_rules::kRadau) {
    const std::string what = Name("Radau", expected.points);
    ExpectEqualsReference(
        Get(MakeGaussRadauRule(expected.points, RadauEnd::kLeft), what),
        expected, what);
    // The right rule is the mirror image of the left one.
    const CubatureRule right =
        Get(MakeGaussRadauRule(expected.points, RadauEnd::kRight), what);
    const auto n = static_cast<index_t>(expected.nodes.size());
    ASSERT_EQ(right.points(), n);
    for (index_t j = 0; j < n; ++j) {
      const auto mirror = static_cast<std::size_t>(n - 1 - j);
      EXPECT_NEAR(right.node(j, 0), -expected.nodes[mirror],
                  rules_test::kNodeTolerance)
          << what << " right node " << j;
      EXPECT_NEAR(right.weight(j), expected.weights[mirror],
                  rules_test::kWeightTolerance * expected.weights[mirror])
          << what << " right weight " << j;
    }
  }
}

TEST(GaussRules, ChebyshevRulesHaveTheirClosedForm) {
  // alpha = beta = -1/2: t_j = -cos((2j + 1) pi / (2n)), w_j = pi / n.
  for (int n = 1; n <= kMaxGaussPoints; ++n) {
    const CubatureRule rule =
        Get(MakeGaussJacobiRule(n, -0.5, -0.5), Name("Chebyshev", n));
    ASSERT_EQ(rule.points(), n);
    for (int j = 0; j < n; ++j) {
      EXPECT_NEAR(rule.node(j, 0),
                  -std::cos(((2.0 * j) + 1.0) * std::numbers::pi / (2.0 * n)),
                  rules_test::kNodeTolerance)
          << n << " " << j;
      EXPECT_NEAR(rule.weight(j), std::numbers::pi / n,
                  kChebyshevWeightTolerance * std::numbers::pi / n)
          << n << " " << j;
    }
  }
}

TEST(GaussRules, SmallRulesHaveTheirClosedForms) {
  const double r5 = 1.0 / std::sqrt(5.0);
  const std::vector<std::pair<CubatureRule, std::vector<double>>> cases = {
      // Lobatto 3 and 4: nodes, then weights.
      {Get(MakeGaussLobattoRule(3), "L3"),
       {-1.0, 0.0, 1.0, 1.0 / 3.0, 4.0 / 3.0, 1.0 / 3.0}},
      {Get(MakeGaussLobattoRule(4), "L4"),
       {-1.0, -r5, r5, 1.0, 1.0 / 6.0, 5.0 / 6.0, 5.0 / 6.0, 1.0 / 6.0}},
      // Radau 2 (left): -1, 1/3 with 1/2, 3/2.
      {Get(MakeGaussRadauRule(2, RadauEnd::kLeft), "R2"),
       {-1.0, 1.0 / 3.0, 0.5, 1.5}},
      // Hermite 2: -+1/sqrt 2 with sqrt(pi) / 2.
      {Get(MakeGaussHermiteRule(2), "H2"),
       {-std::numbers::sqrt2 / 2.0, std::numbers::sqrt2 / 2.0,
        std::sqrt(std::numbers::pi) / 2.0, std::sqrt(std::numbers::pi) / 2.0}},
      // Laguerre 1 with alpha = 2.5: node 3.5, weight Gamma(3.5).
      {Get(MakeGaussLaguerreRule(1, 2.5), "La1"),
       {3.5, 15.0 * std::sqrt(std::numbers::pi) / 8.0}},
      // Laguerre 2, alpha = 0: 2 -+ sqrt 2 with (2 +- sqrt 2) / 4.
      {Get(MakeGaussLaguerreRule(2, 0.0), "La2"),
       {2.0 - std::numbers::sqrt2, 2.0 + std::numbers::sqrt2,
        (2.0 + std::numbers::sqrt2) / 4.0, (2.0 - std::numbers::sqrt2) / 4.0}},
  };
  for (const auto& [rule, values] : cases) {
    const index_t n = rule.points();
    ASSERT_EQ(static_cast<std::size_t>(2 * n), values.size());
    for (index_t j = 0; j < n; ++j) {
      const double x = values[static_cast<std::size_t>(j)];
      const double w = values[static_cast<std::size_t>(n + j)];
      EXPECT_NEAR(rule.node(j, 0), x,
                  rules_test::kNodeTolerance * std::fmax(1.0, std::fabs(x)))
          << n << " " << j;
      EXPECT_NEAR(rule.weight(j), w, rules_test::kWeightTolerance * w)
          << n << " " << j;
    }
  }
}

TEST(GaussRules, JacobiRulesAreExactToDegree2nMinus1) {
  for (const auto& [a, b] : JacobiParameters()) {
    for (int n = 1; n <= kMaxGaussPoints; ++n) {
      const std::string what = Name("Jacobi", n, a, b);
      const CubatureRule rule = Get(MakeGaussJacobiRule(n, a, b), what);
      ASSERT_EQ(rule.points(), n) << what;
      EXPECT_EQ(rule.degree(), (2 * n) - 1) << what;
      for (int j = 0; j < n; ++j) {
        EXPECT_GT(rule.weight(j), 0.0) << what;
        EXPECT_GT(rule.node(j, 0), -1.0) << what;
        EXPECT_LT(rule.node(j, 0), 1.0) << what;
        if (j > 0) {
          EXPECT_LT(rule.node(j - 1, 0), rule.node(j, 0)) << what;
        }
      }
      for (int k = 0; k <= (2 * n) - 1; ++k) {
        const double exact = JacobiShiftedMoment(a, b, k);
        const double sum =
            RuleSum(rule, [k](auto x) { return Power(1.0 + x[0], k); }).value;
        EXPECT_NEAR(sum, exact, kMomentTolerance * exact) << what << " k=" << k;
      }
    }
  }
}

TEST(GaussRules, JacobiRulesNearMinusOneKeepTheirMoments) {
  // alpha = -1 + a1, beta = -1 + b1 with a1, b1 exact (alpha + beta + 2
  // would cancel). With x = (1 + t) / 2 the moments are
  // int (1 - t)^alpha (1 + t)^beta x^k dt = 2^(c - 1) B(a1, b1 + k),
  // c = a1 + b1, so sum_j w_j x_j^k / sum_j w_j = prod_{i<k} (b1 + i) /
  // (c + i), exactly representable ratios of the inputs; for a1, b1 <=
  // 2^-20, B(a1, b1) = (c / (a1 b1)) Gamma(1 + a1) Gamma(1 + b1) /
  // Gamma(1 + c) = (c / (a1 b1)) (1 - (pi^2 / 6) a1 b1) to O(2^-60).
  // A node within the spacing of doubles of an end is the nearest double
  // inside (the zero lies at a distance of order a1 or b1); the nodes are
  // checked in (-1, 1), and a moment ratio to 1e-11 relative plus 4u
  // absolute (x_j is then off by up to u where nearly all the weight sits).
  constexpr double kU = 0x1p-53;
  struct Case {
    int n;
    double a1;
    double b1;
    bool small;  // a1, b1 <= 2^-20: the zeroth moment is checked too.
  };
  for (const Case& c :
       {Case{2, 2 * kU, 3 * kU, true}, Case{5, 2 * kU, 2 * kU, true},
        Case{3, 0x1p-30, 0x1p-20, true}, Case{8, 3 * kU, 0.75, false},
        Case{10, 0.5, 5 * kU, false}, Case{2, kU, 1.125, false},
        Case{2, 1.125, kU, false}}) {
    const double alpha = -1.0 + c.a1;
    const double beta = -1.0 + c.b1;
    ASSERT_EQ(alpha + 1.0, c.a1);  // The inputs are exact.
    ASSERT_EQ(beta + 1.0, c.b1);
    const std::string what = Name("Jacobi", c.n, c.a1, c.b1);
    const CubatureRule rule = Get(MakeGaussJacobiRule(c.n, alpha, beta), what);
    ASSERT_EQ(rule.points(), c.n) << what;
    double total = 0.0;
    for (int j = 0; j < c.n; ++j) {
      EXPECT_GT(rule.weight(j), 0.0) << what;
      EXPECT_GT(rule.node(j, 0), -1.0) << what;
      EXPECT_LT(rule.node(j, 0), 1.0) << what;
      if (j > 0) {
        EXPECT_LT(rule.node(j - 1, 0), rule.node(j, 0)) << what;
      }
      total += rule.weight(j);
    }
    const double sum = c.a1 + c.b1;
    if (c.small) {
      const double exact =
          std::exp2(sum - 1.0) * (sum / (c.a1 * c.b1)) *
          (1.0 - (std::numbers::pi * std::numbers::pi / 6.0 * c.a1 * c.b1));
      EXPECT_NEAR(total, exact, kMomentTolerance * exact) << what;
    }
    double ratio = 1.0;
    for (int k = 0; k <= (2 * c.n) - 1; ++k) {
      const double moment = RuleSum(rule, [k](auto x) {
                              return Power(0.5 * (1.0 + x[0]), k);
                            }).value;
      EXPECT_NEAR(moment / total, ratio, (kMomentTolerance * ratio) + (4 * kU))
          << what << " k=" << k;
      ratio *= (c.b1 + k) / (sum + k);
    }
  }
}

TEST(GaussRules, JacobiRulesOverAParameterGrid) {
  // A grid of (alpha, beta) with pairs near -1, near each other and widely
  // separated, every rule size listed: nodes strictly inside (-1, 1) and
  // increasing, positive weights, and the weighted means of x^k,
  // x = (1 + t) / 2, k <= 2n - 1, equal to prod_{i<k} (b1 + i) / (c + i),
  // b1 = 1 + beta, c = 2 + alpha + beta (see the near -1 test), to 1e-11
  // relative plus 4u (a node within u of an end).
  constexpr double kU = 0x1p-53;
  const double grid[] = {-1.0 + kU, -1.0 + 0x1p-30, -0.999, -0.5,          0.0,
                         0x1p-60,   0.125,          0.5,    0.5 + 0x1p-40, 3.5,
                         50.0};
  for (const double alpha : grid) {
    for (const double beta : grid) {
      for (const int n : {1, 2, 3, 5, 10, 40, 100}) {
        const std::string what = Name("Jacobi", n, alpha, beta) + " (grid)";
        const CubatureRule rule =
            Get(MakeGaussJacobiRule(n, alpha, beta), what);
        ASSERT_EQ(rule.points(), n) << what;
        double total = 0.0;
        for (int j = 0; j < n; ++j) {
          EXPECT_GT(rule.weight(j), 0.0) << what;
          EXPECT_GT(rule.node(j, 0), -1.0) << what;
          EXPECT_LT(rule.node(j, 0), 1.0) << what;
          if (j > 0) {
            EXPECT_LT(rule.node(j - 1, 0), rule.node(j, 0)) << what;
          }
          total += rule.weight(j);
        }
        const double b1 = 1.0 + beta;
        const double c = (1.0 + alpha) + b1;
        double ratio = 1.0;
        for (int k = 0; k <= (2 * n) - 1; ++k) {
          const double moment = RuleSum(rule, [k](auto x) {
                                  return Power(0.5 * (1.0 + x[0]), k);
                                }).value;
          EXPECT_NEAR(moment / total, ratio,
                      (kMomentTolerance * ratio) + (4 * kU))
              << what << " k=" << k;
          ratio *= (b1 + k) / (c + k);
        }
      }
    }
  }
  // Small parameter differences: the one-point node is the mean
  // (beta - alpha) / (alpha + beta + 2) of the weight, here +-2^-61 to
  // relative 2^-61.
  EXPECT_NEAR(Get(MakeGaussJacobiRule(1, 0.0, 0x1p-60), "J1").node(0, 0),
              0x1p-61, 1e-15 * 0x1p-61);
  EXPECT_NEAR(Get(MakeGaussJacobiRule(1, 0x1p-60, 0.0), "J1").node(0, 0),
              -0x1p-61, 1e-15 * 0x1p-61);
  // (1/2 + 2^-40 - 1/2) / (3 + 2^-40) = 2^-40 / 3 to relative 2^-40 / 3.
  constexpr double kExpected = 0x1p-40 / 3.0;
  EXPECT_NEAR(Get(MakeGaussJacobiRule(1, 0.5, 0.5 + 0x1p-40), "J1").node(0, 0),
              kExpected, 1e-12 * kExpected);
}

TEST(GaussRules, JacobiRulesFallShortAtDegree2nByTheMonicNorm) {
  // (1 +- t)^(2n) = t^(2n) + lower terms: the Gauss error is the squared
  // norm of the monic orthogonal polynomial, positive.
  for (const auto& [a, b] : JacobiParameters()) {
    int checked = 0;
    for (int n = 1; n <= 10; ++n) {
      const std::string what = Name("Jacobi", n, a, b);
      // (1 - t)^(2n) when the weight leans to t = 1 (b > a), where it is
      // smaller and the shortfall larger relative to the integral; by
      // t -> -t its integral is that of (1 + t)^(2n) with a and b exchanged.
      const bool left = b > a;
      const double exact = left ? JacobiShiftedMoment(b, a, 2 * n)
                                : JacobiShiftedMoment(a, b, 2 * n);
      const double norm = JacobiMonicNorm(a, b, n);
      if (norm <= kMissThreshold * exact) {
        break;
      }
      const CubatureRule rule = Get(MakeGaussJacobiRule(n, a, b), what);
      const double sum = RuleSum(rule, [n, left](auto x) {
                           return Power(left ? 1.0 - x[0] : 1.0 + x[0], 2 * n);
                         }).value;
      EXPECT_NEAR(exact - sum, norm, kMomentTolerance * exact) << what;
      ++checked;
    }
    EXPECT_GE(checked, kLeastShortfalls) << a << " " << b;
  }
}

TEST(GaussRules, HermiteRulesAreExactToDegree2nMinus1AndNoFurther) {
  int shortfalls = 0;
  for (int n = 1; n <= kMaxGaussPoints; ++n) {
    const std::string what = Name("Hermite", n);
    const CubatureRule rule = Get(MakeGaussHermiteRule(n), what);
    ASSERT_EQ(rule.points(), n);
    EXPECT_EQ(rule.degree(), (2 * n) - 1);
    for (int j = 0; j < n; ++j) {
      EXPECT_GT(rule.weight(j), 0.0) << what;
      EXPECT_EQ(rule.node(j, 0), -rule.node(n - 1 - j, 0)) << what;
      EXPECT_EQ(rule.weight(j), rule.weight(n - 1 - j)) << what;
    }
    // Scaled monomials (t / s)^k: int = Gamma((k + 1) / 2) / s^k, k even.
    const double s = std::sqrt(2.0 * n) + 1.0;
    for (int k = 0; k <= 2 * n; ++k) {
      const rules_test::Sum sum =
          RuleSum(rule, [k, s](auto x) { return Power(x[0] / s, k); });
      const double exact =
          k % 2 == 1 ? 0.0
                     : std::exp(rules_test::LogGamma((k + 1.0) / 2.0) -
                                (k * std::log(s)));
      if (k < 2 * n) {
        EXPECT_NEAR(sum.value, exact, kMomentTolerance * sum.scale)
            << what << " k=" << k;
      } else {
        // Shortfall: sqrt(pi) n! / 2^n (monic Hermite norm), scaled.
        const double norm = std::exp(
            (0.5 * std::log(std::numbers::pi)) + rules_test::LogGamma(n + 1.0) -
            (n * std::numbers::ln2) - (k * std::log(s)));
        if (norm > kMissThreshold * exact) {
          EXPECT_NEAR(exact - sum.value, norm, kMomentTolerance * exact)
              << what;
          ++shortfalls;
        }
      }
    }
  }
  EXPECT_GE(shortfalls, kLeastShortfalls);
}

TEST(GaussRules, LaguerreRulesAreExactToDegree2nMinus1AndNoFurther) {
  for (const double a : {0.0, -0.5, 0.5, 3.0, -0.9, 50.0}) {
    int shortfalls = 0;
    for (int n = 1; n <= kMaxGaussPoints; ++n) {
      const std::string what = Name("Laguerre", n, a);
      const CubatureRule rule = Get(MakeGaussLaguerreRule(n, a), what);
      ASSERT_EQ(rule.points(), n);
      EXPECT_EQ(rule.degree(), (2 * n) - 1);
      for (int j = 0; j < n; ++j) {
        EXPECT_GT(rule.weight(j), 0.0) << what;
        EXPECT_GT(rule.node(j, 0), 0.0) << what;
      }
      // (t / s)^k: int = Gamma(k + a + 1) / s^k.
      const double s = (4.0 * n) + (2.0 * a) + 2.0;
      for (int k = 0; k <= 2 * n; ++k) {
        const double exact =
            std::exp(rules_test::LogGamma(k + a + 1.0) - (k * std::log(s)));
        const double sum =
            RuleSum(rule, [k, s](auto x) { return Power(x[0] / s, k); }).value;
        if (k < 2 * n) {
          EXPECT_NEAR(sum, exact, kMomentTolerance * exact)
              << what << " k=" << k;
        } else {
          // Shortfall: n! Gamma(n + a + 1) (monic Laguerre norm), scaled.
          const double norm =
              std::exp(rules_test::LogGamma(n + 1.0) +
                       rules_test::LogGamma(n + a + 1.0) - (k * std::log(s)));
          if (norm > kMissThreshold * exact) {
            EXPECT_NEAR(exact - sum, norm, kMomentTolerance * exact) << what;
            ++shortfalls;
          }
        }
      }
    }
    EXPECT_GE(shortfalls, kLeastShortfalls) << a;
  }
}

TEST(GaussRules, LobattoAndRadauRulesHaveTheirDegrees) {
  for (int n = 1; n <= kMaxGaussPoints; ++n) {
    std::vector<std::pair<CubatureRule, std::string>> rules;
    if (n >= 2) {
      rules.emplace_back(Get(MakeGaussLobattoRule(n), "Lobatto"),
                         Name("Lobatto", n));
    }
    rules.emplace_back(Get(MakeGaussRadauRule(n, RadauEnd::kLeft), "Radau"),
                       Name("Radau left", n));
    rules.emplace_back(Get(MakeGaussRadauRule(n, RadauEnd::kRight), "Radau"),
                       Name("Radau right", n));
    for (const auto& [rule, what] : rules) {
      const bool lobatto = what.starts_with("Lobatto");
      const int degree = lobatto ? (2 * n) - 3 : (2 * n) - 2;
      ASSERT_EQ(rule.points(), n) << what;
      EXPECT_EQ(rule.degree(), degree) << what;
      for (int j = 0; j < n; ++j) {
        EXPECT_GT(rule.weight(j), 0.0) << what;
        if (j > 0) {
          EXPECT_LT(rule.node(j - 1, 0), rule.node(j, 0)) << what;
        }
      }
      if (lobatto) {
        EXPECT_EQ(rule.node(0, 0), -1.0) << what;
        EXPECT_EQ(rule.node(n - 1, 0), 1.0) << what;
      } else if (what.starts_with("Radau left")) {
        EXPECT_EQ(rule.node(0, 0), -1.0) << what;
      } else {
        EXPECT_EQ(rule.node(n - 1, 0), 1.0) << what;
      }
      for (int k = 0; k <= degree + 1; ++k) {
        // int_{-1}^{1} (1 + t)^k dt = 2^(k+1) / (k + 1); for the right rule
        // (1 - t)^k, the same.
        const bool right = what.starts_with("Radau right");
        const double exact = std::ldexp(1.0, k + 1) / (k + 1.0);
        const double sum = RuleSum(rule, [k, right](auto x) {
                             return Power(right ? 1.0 - x[0] : 1.0 + x[0], k);
                           }).value;
        if (k <= degree) {
          EXPECT_NEAR(sum, exact, kMomentTolerance * exact)
              << what << " k=" << k;
        } else if (n <= 8) {
          EXPECT_GT(std::fabs(sum - exact), kMissThreshold * exact)
              << what << " k=" << k;
        }
      }
    }
  }
}

TEST(GaussRules, RefusesPointsAndParametersOutsideTheirRanges) {
  constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
  constexpr double kInf = std::numeric_limits<double>::infinity();
  const auto refused = [](const Result<CubatureRule>& rule) {
    return !rule.ok() && rule.status().code() == ErrorCode::kInvalidArgument;
  };
  EXPECT_TRUE(refused(MakeGaussJacobiRule(0, 0.0, 0.0)));
  EXPECT_TRUE(refused(MakeGaussJacobiRule(101, 0.0, 0.0)));
  EXPECT_TRUE(refused(MakeGaussJacobiRule(4, -1.0, 0.0)));
  EXPECT_TRUE(refused(MakeGaussJacobiRule(4, 0.0, -1.0)));
  EXPECT_TRUE(refused(MakeGaussJacobiRule(4, 50.5, 0.0)));
  EXPECT_TRUE(refused(MakeGaussJacobiRule(4, 0.0, 50.5)));
  EXPECT_TRUE(refused(MakeGaussJacobiRule(4, kNan, 0.0)));
  EXPECT_TRUE(refused(MakeGaussJacobiRule(4, 0.0, kNan)));
  EXPECT_TRUE(refused(MakeGaussJacobiRule(4, kInf, 0.0)));
  EXPECT_TRUE(refused(MakeGaussJacobiRule(4, 0.0, -kInf)));
  // Nonzero parameters below the numeric domain (magnitude < 2^-500).
  EXPECT_TRUE(refused(MakeGaussJacobiRule(4, 0x1p-501, 0.0)));
  EXPECT_TRUE(refused(MakeGaussJacobiRule(4, 0.0, -0x1p-600)));
  EXPECT_TRUE(refused(MakeGaussHermiteRule(0)));
  EXPECT_TRUE(refused(MakeGaussHermiteRule(101)));
  EXPECT_TRUE(refused(MakeGaussLaguerreRule(0, 0.0)));
  EXPECT_TRUE(refused(MakeGaussLaguerreRule(101, 0.0)));
  EXPECT_TRUE(refused(MakeGaussLaguerreRule(4, -1.0)));
  EXPECT_TRUE(refused(MakeGaussLaguerreRule(4, 50.5)));
  EXPECT_TRUE(refused(MakeGaussLaguerreRule(4, kNan)));
  EXPECT_TRUE(refused(MakeGaussLaguerreRule(4, kInf)));
  EXPECT_TRUE(refused(MakeGaussLaguerreRule(4, 0x1p-501)));
  EXPECT_TRUE(refused(MakeGaussLobattoRule(1)));
  EXPECT_TRUE(refused(MakeGaussLobattoRule(101)));
  EXPECT_TRUE(refused(MakeGaussRadauRule(0, RadauEnd::kLeft)));
  EXPECT_TRUE(refused(MakeGaussRadauRule(101, RadauEnd::kRight)));
  // The limits themselves are accepted.
  EXPECT_TRUE(MakeGaussJacobiRule(100, 50.0, 50.0).ok());
  EXPECT_TRUE(MakeGaussLaguerreRule(100, 50.0).ok());
  EXPECT_TRUE(MakeGaussJacobiRule(4, 0x1p-500, -0x1p-500).ok());
  EXPECT_TRUE(MakeGaussLaguerreRule(4, -0x1p-500).ok());
}

TEST(GaussRules, ConvertsAQuadratureRule) {
  // ToCubatureRule keeps the nodes, weights and degree of Simpson's rule.
  const CubatureRule rule = ToCubatureRule(SimpsonRule());
  ASSERT_EQ(rule.points(), 3);
  EXPECT_EQ(rule.dimension(), 1);
  EXPECT_EQ(rule.degree(), 3);
  EXPECT_EQ(rule.node(0, 0), -1.0);
  EXPECT_EQ(rule.node(1, 0), 0.0);
  EXPECT_EQ(rule.node(2, 0), 1.0);
  EXPECT_EQ(rule.weight(0), 1.0 / 3.0);
  EXPECT_EQ(rule.weight(1), 4.0 / 3.0);
  EXPECT_EQ(rule.weight(2), 1.0 / 3.0);
}

}  // namespace
}  // namespace imce
