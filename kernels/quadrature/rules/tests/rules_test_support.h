// SPDX-License-Identifier: Apache-2.0
// Helpers shared by the tests of kernels.quadrature.rules: comparison of a
// rule with a reference rule of tests/reference_rules.h, and exact moments.
// The expected values come from the reference script and from closed forms,
// never from the code under test.
#ifndef IMCE_KERNELS_QUADRATURE_RULES_TESTS_RULES_TEST_SUPPORT_H_
#define IMCE_KERNELS_QUADRATURE_RULES_TESTS_RULES_TEST_SUPPORT_H_

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <numbers>
#include <string>

#include "imce/foundation/core/result.h"
#include "imce/kernels/quadrature/cubature_rule.h"
#include "reference_rules.h"

namespace imce::rules_test {

// Nodes against the 70-digit reference: the reference is the double nearest
// to the true node; the rules are built in double precision with a few
// operations per node after Newton polishing (or a closed formula), so a few
// units in the last place of max(1, |x|) (2^-52 = 2.2e-16) bound them;
// 1e-14 allows 45 such units, enough for the Lobatto, Radau and Kronrod nodes
// that come from a rule of other parameters or a polynomial solve.
inline constexpr double kNodeTolerance = 1e-14;

// Weights against the reference, relative to the weight: the Christoffel
// sums and closed formulas lose a few units per term; 1e-13 relative allows
// a growth of about 450 units, the largest seen being about 30 (Hermite of
// 20 points, whose outer weights are 2e-13).
inline constexpr double kWeightTolerance = 1e-13;

// Unwraps a factory result, failing the test on an error.
inline CubatureRule Get(const Result<CubatureRule>& rule,
                        const std::string& what) {
  EXPECT_TRUE(rule.ok()) << what << ": " << rule.status().message();
  return *rule;
}

// Compares a one-dimensional rule with a reference rule, point by point.
inline void ExpectEqualsReference(const CubatureRule& rule,
                                  const reference_rules::Rule& expected,
                                  const std::string& what,
                                  double node_tolerance = kNodeTolerance,
                                  double weight_tolerance = kWeightTolerance) {
  ASSERT_EQ(rule.dimension(), 1) << what;
  ASSERT_EQ(rule.points(), static_cast<index_t>(expected.nodes.size())) << what;
  for (std::size_t j = 0; j < expected.nodes.size(); ++j) {
    const auto i = static_cast<index_t>(j);
    const double x = expected.nodes[j];
    const double w = expected.weights[j];
    EXPECT_NEAR(rule.node(i, 0), x,
                node_tolerance * std::fmax(1.0, std::fabs(x)))
        << what << " node " << j;
    EXPECT_NEAR(rule.weight(i), w, weight_tolerance * std::fabs(w))
        << what << " weight " << j;
  }
}

// The quadrature sum of g over a rule, with the sum of |w g| as its scale.
struct Sum {
  double value = 0.0;
  double scale = 0.0;
};

template <class G>
Sum RuleSum(const CubatureRule& rule, G g) {
  Sum sum;
  for (index_t j = 0; j < rule.points(); ++j) {
    const double term = rule.weight(j) * g(rule.point(j));
    sum.value += term;
    sum.scale += std::fabs(term);
  }
  return sum;
}

// log Gamma(x) for x > 0 without std::lgamma, which writes the global
// signgam (not thread-safe): the argument is shifted to at least 20 by
// Gamma(x + 1) = x Gamma(x), then Stirling's series with terms to x^-9
// (truncation below 1e-17 there). The absolute error is a few units of
// 2^-52 times the result's magnitude (at most about 1500 here), so exp of
// it is relatively accurate to about 1e-13 at worst.
inline double LogGamma(double x) {
  double shift = 0.0;
  while (x < 20.0) {
    shift += std::log(x);
    x += 1.0;
  }
  const double inv = 1.0 / x;
  const double inv2 = inv * inv;
  const double series =
      inv * ((1.0 / 12.0) -
             (inv2 * ((1.0 / 360.0) -
                      (inv2 * ((1.0 / 1260.0) -
                               (inv2 * ((1.0 / 1680.0) - (inv2 / 1188.0))))))));
  return ((x - 0.5) * std::log(x)) - x +
         (0.5 * std::log(2.0 * std::numbers::pi)) + series - shift;
}

// x^k for an integer k >= 0 by repeated multiplication (0^0 = 1).
inline double Power(double x, int k) {
  double value = 1.0;
  for (int i = 0; i < k; ++i) {
    value *= x;
  }
  return value;
}

}  // namespace imce::rules_test

#endif  // IMCE_KERNELS_QUADRATURE_RULES_TESTS_RULES_TEST_SUPPORT_H_
