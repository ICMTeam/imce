// SPDX-License-Identifier: Apache-2.0
// Tests of the tensor, Smolyak, simplex and sphere rules of
// kernels.quadrature.rules (product_rules.h, simplex_rules.h,
// sphere_rules.h). Expected values are independent of the code under test:
// exact monomial moments (int_{-1}^{1} x^k dx = 2 / (k + 1) for even k;
// Gamma((k + 1) / 2) for e^{-x^2}; Gamma(k + 1) for e^{-x}; a! b! c! /
// (a + b + c + D)! on the reference simplex; 2 Gamma((a+1)/2) Gamma((b+1)/2)
// Gamma((c+1)/2) / Gamma((a+b+c+3)/2) on the unit sphere for even a, b, c),
// and the reference rules of tests/reference_rules.h (Gauss-Jacobi factors,
// Smolyak, simplex and sphere-product rules built there from 70-digit 1D
// rules found by bisection, and the Lebedev orbits and weights solved from
// the sphere's moment equations; see tests/reference/make_reference.py).
#include "imce/kernels/quadrature/product_rules.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <span>
#include <string>
#include <vector>

#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/kernels/quadrature/cubature_rule.h"
#include "imce/kernels/quadrature/gauss_rules.h"
#include "imce/kernels/quadrature/simplex_rules.h"
#include "imce/kernels/quadrature/sphere_rules.h"
#include "reference_rules.h"
#include "rules_test_support.h"

namespace imce {
namespace {

using rules_test::Get;
using rules_test::Power;

// Moments of the composite rules, relative to the scale
// sum_j |w_j| prod_i max(1, |x_ji|)^(a_i), which bounds every term of the
// sum and the effect of a coordinate error of a few units of max(1, |x|):
// rounding of a few products and sums per point (the sums here have at most
// 10^4 points) and the 1D rules' relative weight errors of at most about
// 1e-13 (gauss_rules_test). 1e-12 relative to the scale covers both.
constexpr double kMomentTolerance = 1e-12;

// A miss beyond the degree is significant above this size relative to the
// absolute sum.
constexpr double kMissThreshold = 1e-8;

// Exponent tuples of total degree `degree` in `d` variables.
std::vector<std::vector<int>> Monomials(int d, int degree) {
  std::vector<std::vector<int>> out;
  std::vector<int> e(static_cast<std::size_t>(d), 0);
  const auto recurse = [&](auto&& self, int axis, int left) -> void {
    if (axis == d - 1) {
      e[static_cast<std::size_t>(axis)] = left;
      out.push_back(e);
      return;
    }
    for (int k = 0; k <= left; ++k) {
      e[static_cast<std::size_t>(axis)] = k;
      self(self, axis + 1, left - k);
    }
  };
  recurse(recurse, 0, degree);
  return out;
}

double MonomialValue(std::span<const double> x, const std::vector<int>& e) {
  double v = 1.0;
  for (std::size_t i = 0; i < e.size(); ++i) {
    v *= Power(x[i], e[i]);
  }
  return v;
}

double CubeMoment(const std::vector<int>& e) {
  double v = 1.0;
  for (const int k : e) {
    v *= k % 2 == 1 ? 0.0 : 2.0 / (k + 1.0);
  }
  return v;
}

double SimplexMoment(const std::vector<int>& e) {
  // prod a_i! / (sum a_i + D)!
  double log_value = 0.0;
  int sum = 0;
  for (const int k : e) {
    log_value += rules_test::LogGamma(k + 1.0);
    sum += k;
  }
  return std::exp(log_value - rules_test::LogGamma(
                                  sum + static_cast<double>(e.size()) + 1.0));
}

double SphereMoment(const std::vector<int>& e) {
  for (const int k : e) {
    if (k % 2 == 1) {
      return 0.0;
    }
  }
  return 2.0 * std::exp(rules_test::LogGamma((e[0] + 1.0) / 2.0) +
                        rules_test::LogGamma((e[1] + 1.0) / 2.0) +
                        rules_test::LogGamma((e[2] + 1.0) / 2.0) -
                        rules_test::LogGamma((e[0] + e[1] + e[2] + 3.0) / 2.0));
}

// The quadrature sum of a monomial and its scale (see kMomentTolerance).
rules_test::Sum MonomialSum(const CubatureRule& rule,
                            const std::vector<int>& e) {
  rules_test::Sum sum;
  for (index_t j = 0; j < rule.points(); ++j) {
    const auto x = rule.point(j);
    sum.value += rule.weight(j) * MonomialValue(x, e);
    double bound = std::fabs(rule.weight(j));
    for (std::size_t i = 0; i < e.size(); ++i) {
      bound *= Power(std::fmax(1.0, std::fabs(x[i])), e[i]);
    }
    sum.scale += bound;
  }
  return sum;
}

// Exact for every monomial of total degree <= degree; when `miss`, some
// monomial of degree + 1 is missed by more than kMissThreshold.
template <class Moment>
void ExpectDegree(const CubatureRule& rule, int degree, bool miss,
                  Moment moment, const std::string& what) {
  EXPECT_EQ(rule.degree(), degree) << what;
  for (int p = 0; p <= degree; ++p) {
    for (const std::vector<int>& e : Monomials(rule.dimension(), p)) {
      const rules_test::Sum sum = MonomialSum(rule, e);
      EXPECT_NEAR(sum.value, moment(e), kMomentTolerance * sum.scale)
          << what << " degree " << p;
    }
  }
  if (miss) {
    double worst = 0.0;
    for (const std::vector<int>& e : Monomials(rule.dimension(), degree + 1)) {
      const rules_test::Sum sum = MonomialSum(rule, e);
      worst = std::max(worst, std::fabs(sum.value - moment(e)) / sum.scale);
    }
    EXPECT_GT(worst, kMissThreshold) << what;
  }
}

TEST(ProductRules, TensorRulesMultiplyTheirFactors) {
  const CubatureRule g3 = Get(MakeGaussJacobiRule(3, 0.0, 0.0), "g3");
  const CubatureRule g4 = Get(MakeGaussJacobiRule(4, 0.0, 0.0), "g4");
  const std::vector<CubatureRule> factors = {g3, g4};
  const CubatureRule rule = Get(MakeTensorRule(factors), "g3 x g4");
  ASSERT_EQ(rule.dimension(), 2);
  ASSERT_EQ(rule.points(), 12);
  for (index_t i = 0; i < 3; ++i) {
    for (index_t j = 0; j < 4; ++j) {
      const index_t p = (4 * i) + j;
      EXPECT_EQ(rule.node(p, 0), g3.node(i, 0));
      EXPECT_EQ(rule.node(p, 1), g4.node(j, 0));
      EXPECT_EQ(rule.weight(p), g3.weight(i) * g4.weight(j));
    }
  }
  // Degree 5 (the smaller); every x^a y^b with a <= 5 and b <= 7 is exact.
  ExpectDegree(rule, 5, true, CubeMoment, "g3 x g4");
  for (int a = 0; a <= 5; ++a) {
    for (int b = 0; b <= 7; ++b) {
      const std::vector<int> e = {a, b};
      const rules_test::Sum sum = MonomialSum(rule, e);
      EXPECT_NEAR(sum.value, CubeMoment(e), kMomentTolerance * sum.scale)
          << a << " " << b;
    }
  }
}

// A composite rule equals its reference: the same number of points, every
// coordinate within 1e-14 max(1, |x|) and every weight within
// `weight_tolerance` relative, point by point in the reference order.
void ExpectEqualsComposite(const CubatureRule& rule,
                           const reference_rules::Composite& expected,
                           double weight_tolerance, const std::string& what) {
  const auto d = static_cast<std::size_t>(expected.dimension);
  ASSERT_EQ(rule.dimension(), expected.dimension) << what;
  ASSERT_EQ(rule.points(), static_cast<index_t>(expected.weights.size()))
      << what;
  ASSERT_EQ(expected.coordinates.size(), d * expected.weights.size()) << what;
  for (std::size_t j = 0; j < expected.weights.size(); ++j) {
    const auto i = static_cast<index_t>(j);
    for (std::size_t a = 0; a < d; ++a) {
      const double x = expected.coordinates[(j * d) + a];
      EXPECT_NEAR(rule.node(i, static_cast<int>(a)), x,
                  rules_test::kNodeTolerance * std::fmax(1.0, std::fabs(x)))
          << what << " point " << j << " axis " << a;
    }
    const double w = expected.weights[j];
    EXPECT_NEAR(rule.weight(i), w, weight_tolerance * std::fabs(w))
        << what << " weight " << j;
  }
}

// The product of two reference factors' weights is known to 2e-13
// relative (each within 1e-13, see rules_test_support.h); 2.5e-13 adds
// the rounding of the product.
constexpr double kProductWeightTolerance = 2.5e-13;

TEST(ProductRules, CompositeRulesEqualTheReference) {
  // Tensor product of the Gauss-Jacobi rules of 5 points (0, 0) and 7
  // points (1/2, 3/2) against the products of their reference rules.
  const reference_rules::Rule& f1 = reference_rules::kJacobi[0];
  const reference_rules::Rule& f2 = reference_rules::kJacobi[2];
  ASSERT_EQ(f1.points, 5);
  ASSERT_EQ(f1.alpha, 0.0);
  ASSERT_EQ(f1.beta, 0.0);
  ASSERT_EQ(f2.points, 7);
  ASSERT_EQ(f2.alpha, 0.5);
  ASSERT_EQ(f2.beta, 1.5);
  const std::vector<CubatureRule> factors = {
      Get(MakeGaussJacobiRule(5, 0.0, 0.0), "J5"),
      Get(MakeGaussJacobiRule(7, 0.5, 1.5), "J7")};
  const CubatureRule tensor = Get(MakeTensorRule(factors), "J5 x J7");
  ASSERT_EQ(tensor.dimension(), 2);
  ASSERT_EQ(tensor.points(), 35);
  for (std::size_t i = 0; i < 5; ++i) {
    for (std::size_t j = 0; j < 7; ++j) {
      const auto p = static_cast<index_t>((7 * i) + j);
      const double x = f1.nodes[i];
      const double y = f2.nodes[j];
      const double w = f1.weights[i] * f2.weights[j];
      EXPECT_NEAR(tensor.node(p, 0), x,
                  rules_test::kNodeTolerance * std::fmax(1.0, std::fabs(x)));
      EXPECT_NEAR(tensor.node(p, 1), y,
                  rules_test::kNodeTolerance * std::fmax(1.0, std::fabs(y)));
      EXPECT_NEAR(tensor.weight(p), w, kProductWeightTolerance * w);
    }
  }
  // Smolyak (d = 2, level 3; d = 3, level 2), simplex (D = 2, 3 points per
  // axis; D = 3, 2) and sphere-product (3 polar points, 5 azimuths) rules.
  // Their weights are products of up to three 1D weights (sums of such
  // products for merged Smolyak points): 4e-13 relative.
  constexpr double kCompositeWeightTolerance = 4e-13;
  for (const reference_rules::Composite& c : reference_rules::kSmolyak) {
    ExpectEqualsComposite(Get(MakeSmolyakRule(c.first, c.second), "Smolyak"), c,
                          kCompositeWeightTolerance,
                          "Smolyak d=" + std::to_string(c.first) +
                              " level=" + std::to_string(c.second));
  }
  for (const reference_rules::Composite& c : reference_rules::kSimplex) {
    ExpectEqualsComposite(Get(MakeSimplexRule(c.first, c.second), "simplex"), c,
                          kCompositeWeightTolerance,
                          "simplex D=" + std::to_string(c.first) +
                              " n=" + std::to_string(c.second));
  }
  for (const reference_rules::Composite& c : reference_rules::kSphereProduct) {
    ExpectEqualsComposite(
        Get(MakeSphereProductRule(c.first, c.second), "sphere"), c,
        kCompositeWeightTolerance,
        "sphere n=" + std::to_string(c.first) +
            " M=" + std::to_string(c.second));
  }
}

TEST(ProductRules, TensorRulesOfMixedWeights) {
  // Hermite (e^{-x^2}) x Laguerre (e^{-y}) x the 2D tensor of Gauss rules:
  // dimension 4; moments are products.
  const CubatureRule h = Get(MakeGaussHermiteRule(4), "h");
  const CubatureRule l = Get(MakeGaussLaguerreRule(3, 0.0), "l");
  const CubatureRule g = Get(MakeGaussJacobiRule(2, 0.0, 0.0), "g");
  const std::vector<CubatureRule> square_factors = {g, g};
  const CubatureRule square = Get(MakeTensorRule(square_factors), "square");
  const std::vector<CubatureRule> factors = {h, l, square};
  const CubatureRule rule = Get(MakeTensorRule(factors), "mixed");
  ASSERT_EQ(rule.dimension(), 4);
  ASSERT_EQ(rule.points(), 4 * 3 * 4);
  const auto moment = [](const std::vector<int>& e) {
    const double hermite =
        e[0] % 2 == 1 ? 0.0 : std::tgamma((e[0] + 1.0) / 2.0);
    const double laguerre = std::tgamma(e[1] + 1.0);
    return hermite * laguerre * CubeMoment({e[2], e[3]});
  };
  ExpectDegree(rule, 3, true, moment, "mixed");
}

TEST(ProductRules, TensorRulesRefuseBadFactorLists) {
  const CubatureRule g = Get(MakeGaussJacobiRule(100, 0.0, 0.0), "g");
  EXPECT_EQ(MakeTensorRule(std::span<const CubatureRule>()).status().code(),
            ErrorCode::kInvalidArgument);
  const CubatureRule small = Get(MakeGaussJacobiRule(1, 0.0, 0.0), "g1");
  const std::vector<CubatureRule> nine(9, small);
  EXPECT_EQ(MakeTensorRule(nine).status().code(), ErrorCode::kInvalidArgument);
  const std::vector<CubatureRule> eight(8, small);
  EXPECT_TRUE(MakeTensorRule(eight).ok());
  // 100^4 = 10^8 points exceed 2^22.
  const std::vector<CubatureRule> big(4, g);
  EXPECT_EQ(MakeTensorRule(big).status().code(), ErrorCode::kInvalidArgument);
}

TEST(ProductRules, SmolyakRulesHaveDegree2LevelPlus1) {
  for (int d = 1; d <= 4; ++d) {
    for (int level = 0; level <= (d <= 2 ? 8 : 5); ++level) {
      const std::string what =
          "Smolyak d=" + std::to_string(d) + " level=" + std::to_string(level);
      const CubatureRule rule = Get(MakeSmolyakRule(d, level), what);
      ASSERT_EQ(rule.dimension(), d) << what;
      for (index_t j = 0; j < rule.points(); ++j) {
        for (int a = 0; a < d; ++a) {
          EXPECT_GT(rule.node(j, a), -1.0) << what;
          EXPECT_LT(rule.node(j, a), 1.0) << what;
        }
      }
      ExpectDegree(rule, (2 * level) + 1, true, CubeMoment, what);
      // x_1^(2 level + 2) is missed: the rule acts on it as the 1D Gauss rule
      // of level + 1 points.
      const std::vector<int> e = [&] {
        std::vector<int> v(static_cast<std::size_t>(d), 0);
        v[0] = (2 * level) + 2;
        return v;
      }();
      const rules_test::Sum sum = MonomialSum(rule, e);
      EXPECT_GT(std::fabs(sum.value - CubeMoment(e)),
                kMissThreshold * sum.scale)
          << what;
    }
  }
  // Level 0 is the midpoint rule of weight 2^d; dimension 8 at level 2 is
  // exact to degree 5.
  const CubatureRule midpoint = Get(MakeSmolyakRule(3, 0), "level 0");
  ASSERT_EQ(midpoint.points(), 1);
  EXPECT_EQ(midpoint.weight(0), 8.0);
  ExpectDegree(Get(MakeSmolyakRule(8, 2), "d=8"), 5, true, CubeMoment, "d=8");
  // For every dimension tested, level 0 is the one point 0 of weight 2^d.
  for (const int d : {1, 2, 3, 4, 8}) {
    const std::string what = "level 0 d=" + std::to_string(d);
    const CubatureRule rule = Get(MakeSmolyakRule(d, 0), what);
    ASSERT_EQ(rule.dimension(), d) << what;
    ASSERT_EQ(rule.points(), 1) << what;
    EXPECT_EQ(rule.weight(0), std::ldexp(1.0, d)) << what;
    for (int a = 0; a < d; ++a) {
      EXPECT_EQ(rule.node(0, a), 0.0) << what;
    }
  }
  // Dimension 8 at level 2: the dimension, nodes inside the cube, and the
  // miss of x_1^6.
  const CubatureRule d8 = Get(MakeSmolyakRule(8, 2), "d=8");
  ASSERT_EQ(d8.dimension(), 8);
  for (index_t j = 0; j < d8.points(); ++j) {
    for (int a = 0; a < 8; ++a) {
      EXPECT_GT(d8.node(j, a), -1.0);
      EXPECT_LT(d8.node(j, a), 1.0);
    }
  }
  const std::vector<int> x1_6 = {6, 0, 0, 0, 0, 0, 0, 0};
  const rules_test::Sum miss = MonomialSum(d8, x1_6);
  EXPECT_GT(std::fabs(miss.value - CubeMoment(x1_6)),
            kMissThreshold * miss.scale);
}

TEST(ProductRules, SmolyakRulesRefuseOutsideTheirRanges) {
  for (const auto& [d, level] : std::vector<std::array<int, 2>>{
           {0, 1}, {9, 1}, {2, -1}, {2, 41}, {8, 40}}) {
    EXPECT_EQ(MakeSmolyakRule(d, level).status().code(),
              ErrorCode::kInvalidArgument)
        << d << " " << level;
  }
  EXPECT_TRUE(MakeSmolyakRule(1, 40).ok());
}

TEST(ProductRules, SimplexRulesHaveDegree2nMinus1) {
  for (int d = 1; d <= 3; ++d) {
    std::vector<int> sizes = {1, 2, 3, 4, 5, 6, 7, 8};
    if (d <= 2) {
      sizes.push_back(20);
    }
    if (d == 1) {
      sizes.push_back(64);
    }
    for (const int n : sizes) {
      const std::string what =
          "simplex D=" + std::to_string(d) + " n=" + std::to_string(n);
      const CubatureRule rule = Get(MakeSimplexRule(d, n), what);
      ASSERT_EQ(rule.dimension(), d) << what;
      index_t expected_points = 1;
      for (int k = 0; k < d; ++k) {
        expected_points *= n;
      }
      ASSERT_EQ(rule.points(), expected_points) << what;
      for (index_t j = 0; j < rule.points(); ++j) {
        EXPECT_GT(rule.weight(j), 0.0) << what;
        double sum = 0.0;
        for (int a = 0; a < d; ++a) {
          EXPECT_GT(rule.node(j, a), 0.0) << what;
          sum += rule.node(j, a);
        }
        EXPECT_LT(sum, 1.0) << what;
      }
      // Beyond n = 5 the shortfall of x_1^(2n) falls below the threshold.
      ExpectDegree(rule, (2 * n) - 1, n <= 5, SimplexMoment, what);
    }
  }
  EXPECT_EQ(MakeSimplexRule(0, 2).status().code(), ErrorCode::kInvalidArgument);
  EXPECT_EQ(MakeSimplexRule(4, 2).status().code(), ErrorCode::kInvalidArgument);
  EXPECT_EQ(MakeSimplexRule(2, 0).status().code(), ErrorCode::kInvalidArgument);
  EXPECT_EQ(MakeSimplexRule(2, 65).status().code(),
            ErrorCode::kInvalidArgument);
}

TEST(ProductRules, SphereProductRulesHaveDegreeMinOf2nMinus1AndMMinus1) {
  for (const int n : {1, 2, 3, 5, 8}) {
    for (const int m : {1, 2, 3, 6, 9, 16}) {
      const std::string what =
          "sphere n=" + std::to_string(n) + " M=" + std::to_string(m);
      const CubatureRule rule = Get(MakeSphereProductRule(n, m), what);
      ASSERT_EQ(rule.dimension(), 3) << what;
      ASSERT_EQ(rule.points(), static_cast<index_t>(n) * m) << what;
      for (index_t j = 0; j < rule.points(); ++j) {
        const auto x = rule.point(j);
        EXPECT_NEAR((x[0] * x[0]) + (x[1] * x[1]) + (x[2] * x[2]), 1.0, 4e-16)
            << what;
        EXPECT_GT(rule.weight(j), 0.0) << what;
      }
      ExpectDegree(rule, std::min((2 * n) - 1, m - 1), true, SphereMoment,
                   what);
    }
  }
  EXPECT_EQ(MakeSphereProductRule(0, 4).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(MakeSphereProductRule(101, 4).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(MakeSphereProductRule(4, 0).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(MakeSphereProductRule(4, 4097).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_TRUE(MakeSphereProductRule(100, 4096).ok());
}

// Every permutation and sign change of a point, each point once, sorted.
std::vector<std::array<double, 3>> Orbit(double x, double y, double z) {
  std::vector<std::array<double, 3>> out;
  const std::array<double, 3> base = {x, y, z};
  const int perms[6][3] = {{0, 1, 2}, {0, 2, 1}, {1, 0, 2},
                           {1, 2, 0}, {2, 0, 1}, {2, 1, 0}};
  for (const auto& p : perms) {
    for (int s = 0; s < 8; ++s) {
      std::array<double, 3> v{};
      for (int c = 0; c < 3; ++c) {
        const double value = std::fabs(base[static_cast<std::size_t>(p[c])]);
        v[static_cast<std::size_t>(c)] = ((s >> c) & 1) != 0 ? -value : value;
        if (value == 0.0) {
          v[static_cast<std::size_t>(c)] = 0.0;
        }
      }
      out.push_back(v);
    }
  }
  std::sort(out.begin(), out.end());
  out.erase(std::unique(out.begin(), out.end()), out.end());
  return out;
}

TEST(ProductRules, LebedevRulesEqualTheReferenceAndHaveTheirDegrees) {
  struct Case {
    int degree;
    int points;
    std::span<const reference_rules::LebedevOrbit> orbits;
  };
  const std::vector<Case> cases = {{3, 6, reference_rules::kLebedev3},
                                   {5, 14, reference_rules::kLebedev5},
                                   {7, 26, reference_rules::kLebedev7},
                                   {9, 38, reference_rules::kLebedev9},
                                   {11, 50, reference_rules::kLebedev11}};
  for (const Case& c : cases) {
    const std::string what = "Lebedev " + std::to_string(c.degree);
    const CubatureRule rule = Get(MakeLebedevRule(c.degree), what);
    ASSERT_EQ(rule.points(), c.points) << what;
    // Orbit after orbit, each in lexicographic order.
    index_t j = 0;
    for (const reference_rules::LebedevOrbit& orbit : c.orbits) {
      const auto points = Orbit(orbit.x, orbit.y, orbit.z);
      ASSERT_EQ(static_cast<int>(points.size()), orbit.points) << what;
      for (const auto& p : points) {
        ASSERT_LT(j, rule.points()) << what;
        for (int a = 0; a < 3; ++a) {
          EXPECT_NEAR(rule.node(j, a), p[static_cast<std::size_t>(a)],
                      rules_test::kNodeTolerance)
              << what << " point " << j;
        }
        const double w = 4.0 * std::numbers::pi * orbit.weight;
        EXPECT_NEAR(rule.weight(j), w, rules_test::kWeightTolerance * w)
            << what << " point " << j;
        ++j;
      }
    }
    EXPECT_EQ(j, rule.points()) << what;
    ExpectDegree(rule, c.degree, true, SphereMoment, what);
  }
  for (const int degree : {1, 2, 4, 13}) {
    EXPECT_EQ(MakeLebedevRule(degree).status().code(),
              ErrorCode::kInvalidArgument)
        << degree;
  }
}

}  // namespace
}  // namespace imce
