// SPDX-License-Identifier: Apache-2.0
// Tests of the interpolatory rules of kernels.quadrature.rules
// (interval_rules.h). Expected values are independent of the code under
// test: the reference rules of tests/reference_rules.h (exact fractions for
// Newton-Cotes, 70-digit moment solutions for Clenshaw-Curtis, the exact
// Stieltjes polynomial and 70-digit moment solutions for Gauss-Kronrod), the
// exact integrals of t^k (2 / (k + 1) for even k, 0 for odd k) and of the
// Chebyshev polynomials T_k(t) = cos(k arccos t) (2 / (1 - k^2) for even k,
// 0 for odd k), evaluated through cos and arccos, not through the Legendre
// recurrence the rules are built with.
#include "imce/kernels/quadrature/interval_rules.h"

#include <gtest/gtest.h>

#include <cmath>
#include <numbers>
#include <string>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/kernels/quadrature/cubature_rule.h"
#include "reference_rules.h"
#include "rules_test_support.h"

namespace imce {
namespace {

using rules_test::ExpectEqualsReference;
using rules_test::Get;
using rules_test::RuleSum;

// Moments of T_k: |T_k| <= 1 and the weights sum to 2 (absolute sum at most
// about 3 for the Newton-Cotes rule of 9 points, which has negative
// weights), so rounding contributes a few units of 2^-52 times the number of
// points; arccos near +-1 amplifies a node error by up to k / sqrt(1 - t^2),
// about k n for the outer nodes. 1e-12 absolute covers n = 41 Kronrod points
// with k = 62 and the Clenshaw-Curtis rules up to 1025 points (largest seen
// 3e-14).
constexpr double kChebyshevTolerance = 1e-12;

// A miss beyond the degree is significant above this absolute size.
constexpr double kMissThreshold = 1e-9;

double ChebyshevIntegral(int k) {
  return k % 2 == 1 ? 0.0 : 2.0 / (1.0 - (static_cast<double>(k) * k));
}

double ChebyshevSum(const CubatureRule& rule, int k) {
  return RuleSum(rule,
                 [k](auto x) {
                   return std::cos(
                       k * std::acos(std::fmin(1.0, std::fmax(-1.0, x[0]))));
                 })
      .value;
}

void ExpectShape(const CubatureRule& rule, const std::string& what,
                 bool positive) {
  for (index_t j = 0; j < rule.points(); ++j) {
    EXPECT_GE(rule.node(j, 0), -1.0) << what;
    EXPECT_LE(rule.node(j, 0), 1.0) << what;
    EXPECT_EQ(rule.node(j, 0), -rule.node(rule.points() - 1 - j, 0)) << what;
    EXPECT_EQ(rule.weight(j), rule.weight(rule.points() - 1 - j)) << what;
    if (positive) {
      EXPECT_GT(rule.weight(j), 0.0) << what;
    }
    if (j > 0) {
      EXPECT_LT(rule.node(j - 1, 0), rule.node(j, 0)) << what;
    }
  }
}

// Exact for T_0 .. T_degree, and (when `miss`) not for T_(degree + 1).
void ExpectDegree(const CubatureRule& rule, int degree, bool miss,
                  const std::string& what) {
  EXPECT_EQ(rule.degree(), degree) << what;
  for (int k = 0; k <= degree; ++k) {
    EXPECT_NEAR(ChebyshevSum(rule, k), ChebyshevIntegral(k),
                kChebyshevTolerance)
        << what << " k=" << k;
  }
  if (miss) {
    EXPECT_GT(std::fabs(ChebyshevSum(rule, degree + 1) -
                        ChebyshevIntegral(degree + 1)),
              kMissThreshold)
        << what;
  }
}

TEST(IntervalRules, NewtonCotesRulesEqualTheExactReference) {
  for (const reference_rules::Rule& expected : reference_rules::kNewtonCotes) {
    const std::string what = "Newton-Cotes " + std::to_string(expected.points);
    ExpectEqualsReference(Get(MakeNewtonCotesRule(expected.points), what),
                          expected, what);
  }
}

TEST(IntervalRules, NewtonCotesRulesHaveTheirDegrees) {
  for (int n = 2; n <= kMaxNewtonCotesPoints; ++n) {
    const std::string what = "Newton-Cotes " + std::to_string(n);
    const CubatureRule rule = Get(MakeNewtonCotesRule(n), what);
    ASSERT_EQ(rule.points(), n);
    ExpectShape(rule, what, n <= 8);
    for (int j = 0; j < n; ++j) {
      // Equally spaced, ends included.
      EXPECT_NEAR(rule.node(j, 0), -1.0 + (2.0 * j / (n - 1)), 0x1p-52) << what;
    }
    const int degree = n % 2 == 0 ? n - 1 : n;
    ExpectDegree(rule, degree, true, what);
  }
  // From 9 points on, a weight is negative (exact values: -928/14175 at 9
  // points, scaled to [-1, 1]).
  EXPECT_LT(Get(MakeNewtonCotesRule(9), "NC9").weight(2), 0.0);
}

TEST(IntervalRules, ClenshawCurtisRulesEqualTheReference) {
  for (const reference_rules::Rule& expected :
       reference_rules::kClenshawCurtis) {
    const std::string what =
        "Clenshaw-Curtis " + std::to_string(expected.points);
    ExpectEqualsReference(Get(MakeClenshawCurtisRule(expected.points), what),
                          expected, what);
  }
}

TEST(IntervalRules, ClenshawCurtisRulesHaveTheirDegrees) {
  std::vector<int> sizes;
  for (int n = 1; n <= 65; ++n) {
    sizes.push_back(n);
  }
  for (const int n : {128, 129, 257, 512, 513, 1024, 1025}) {
    sizes.push_back(n);
  }
  for (const int n : sizes) {
    const std::string what = "Clenshaw-Curtis " + std::to_string(n);
    const CubatureRule rule = Get(MakeClenshawCurtisRule(n), what);
    ASSERT_EQ(rule.points(), n);
    ExpectShape(rule, what, true);
    if (n > 1) {
      // The nodes are -cos(j pi / (n - 1)).
      for (int j = 0; j < n; ++j) {
        EXPECT_NEAR(rule.node(j, 0), -std::cos(j * std::numbers::pi / (n - 1)),
                    rules_test::kNodeTolerance)
            << what;
      }
    }
    const int degree = n % 2 == 0 ? n - 1 : n;
    ExpectDegree(rule, degree, n <= 65, what);
  }
}

TEST(IntervalRules, GaussKronrodPairsEqualTheReference) {
  for (const reference_rules::Rule& expected : reference_rules::kKronrod) {
    const std::string what = "Kronrod " + std::to_string(expected.points);
    Result<GaussKronrodPair> pair = MakeGaussKronrodPair(expected.points);
    ASSERT_TRUE(pair.ok()) << what;
    ExpectEqualsReference(pair->kronrod, expected, what);
  }
  // The embedded Gauss rule of each pair against its own reference.
  for (const reference_rules::Rule& expected : reference_rules::kKronrodGauss) {
    const std::string what = "Kronrod Gauss " + std::to_string(expected.points);
    Result<GaussKronrodPair> pair = MakeGaussKronrodPair(expected.points);
    ASSERT_TRUE(pair.ok()) << what;
    ExpectEqualsReference(pair->gauss, expected, what);
  }
}

TEST(IntervalRules, GaussKronrodPairsHaveTheirDegrees) {
  for (int n = 1; n <= kMaxKronrodGaussPoints; ++n) {
    const std::string what = "Kronrod " + std::to_string(n);
    Result<GaussKronrodPair> pair = MakeGaussKronrodPair(n);
    ASSERT_TRUE(pair.ok()) << what;
    ASSERT_EQ(pair->kronrod.points(), (2 * n) + 1) << what;
    ASSERT_EQ(pair->gauss.points(), n) << what;
    ExpectShape(pair->kronrod, what, true);
    ExpectShape(pair->gauss, what + " gauss", true);
    for (int j = 0; j < n; ++j) {
      EXPECT_EQ(pair->gauss.node(j, 0), pair->kronrod.node((2 * j) + 1, 0))
          << what;
    }
    ExpectDegree(pair->kronrod, n % 2 == 0 ? (3 * n) + 1 : (3 * n) + 2, true,
                 what);
    ExpectDegree(pair->gauss, (2 * n) - 1, true, what + " gauss");
  }
}

TEST(IntervalRules, RefusesPointsOutsideTheirRanges) {
  const auto refused = [](const Status& status) {
    return status.code() == ErrorCode::kInvalidArgument;
  };
  EXPECT_TRUE(refused(MakeNewtonCotesRule(1).status()));
  EXPECT_TRUE(refused(MakeNewtonCotesRule(11).status()));
  EXPECT_TRUE(refused(MakeClenshawCurtisRule(0).status()));
  EXPECT_TRUE(refused(MakeClenshawCurtisRule(1026).status()));
  EXPECT_TRUE(refused(MakeGaussKronrodPair(0).status()));
  EXPECT_TRUE(refused(MakeGaussKronrodPair(21).status()));
}

}  // namespace
}  // namespace imce
