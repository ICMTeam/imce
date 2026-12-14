// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Quadrature rules on the reference interval @f$[-1, 1]@f$:
 *   midpoint, trapezoidal, Simpson and Gauss–Legendre.
 *
 * A rule of @f$n@f$ points approximates
 * @f$\int_{-1}^{1} f(t)\,dt \approx \sum_{j} w_j f(t_j)@f$. Its degree
 * @f$d@f$ is the largest with every polynomial of degree at most @f$d@f$
 * integrated exactly (in exact arithmetic); composite use on cells of width
 * @f$h@f$ then has error of order @f$h^{d+1}@f$ for an integrand with
 * @f$d + 1@f$ continuous derivatives. Midpoint: @f$t = 0@f$, @f$w = 2@f$,
 * degree 1. Trapezoidal: @f$t = \mp 1@f$, @f$w = 1@f$, degree 1. Simpson:
 * @f$t = -1, 0, 1@f$, @f$w = \tfrac13, \tfrac43, \tfrac13@f$, degree 3.
 * Gauss–Legendre of @f$n@f$ points: the zeros @f$t_j@f$ of the Legendre
 * polynomial @f$P_n@f$ and @f$w_j = 2 / ((1 - t_j^2) P_n'(t_j)^2)@f$,
 * degree @f$2n - 1@f$.
 *
 * Written from the mathematics. The Gauss–Legendre nodes are computed by
 * Newton's method on @f$P_n@f$, evaluated by the three-term recurrence
 * @f$(k + 1) P_{k+1}(t) = (2k + 1)\,t P_k(t) - k P_{k-1}(t)@f$, with
 * @f$P_n'(t) = n (t P_n(t) - P_{n-1}(t)) / (t^2 - 1)@f$, from the starting
 * values @f$\cos(\pi (j + \tfrac34) / (n + \tfrac12))@f$; one node of
 * each symmetric pair is computed and the other is its negation, and the
 * middle node of an odd rule is 0. Building a rule takes
 * @f$O(n^2)@f$ operations per Newton iteration, once per rule; it is set-up
 * work outside the integration counts of QuadratureWork.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_QUADRATURE_RULE_H_
#define IMCE_KERNELS_QUADRATURE_RULE_H_

#include <array>
#include <cmath>
#include <numbers>

#include "imce/foundation/core/assert.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"

namespace imce {

/// The largest number of points of a QuadratureRule (Gauss–Legendre of 64
/// points has degree 127).
/// @ingroup imce_kernels
inline constexpr int kMaxQuadraturePoints = 64;

class QuadratureRule;

namespace internal_kernels_quadrature_rule {
struct QuadratureRuleAccess;
}  // namespace internal_kernels_quadrature_rule

/**
 * @brief A quadrature rule on @f$[-1, 1]@f$ of at most
 *   kMaxQuadraturePoints points, nodes in increasing order.
 *
 * A value type held inline (no allocation); copies are independent. Made
 * by MidpointRule(), TrapezoidalRule(), SimpsonRule() and
 * MakeGaussLegendreRule().
 * @ingroup imce_kernels
 */
class QuadratureRule {
 public:
  /// @return the number of points @f$n@f$.
  [[nodiscard]] int points() const noexcept { return points_; }
  /// @return the degree @f$d@f$: polynomials of degree at most @f$d@f$ are
  /// exact.
  [[nodiscard]] int degree() const noexcept { return degree_; }
  /// @return the design order @f$d + 1@f$ of the composite rule.
  [[nodiscard]] int order() const noexcept { return degree_ + 1; }

  /**
   * @brief The node @f$t_j@f$.
   * @param[in] j The point; the caller guarantees @f$0 \le j < n@f$
   *   (checked in debug builds).
   * @return The node, in @f$[-1, 1]@f$.
   */
  [[nodiscard]] double node(int j) const noexcept {
    IMCE_DEBUG_ASSERT_MESSAGE(j >= 0 && j < points_,
                              "a point index is outside the rule");
    return nodes_[static_cast<std::size_t>(j)];
  }

  /**
   * @brief The weight @f$w_j@f$.
   * @param[in] j The point; the caller guarantees @f$0 \le j < n@f$
   *   (checked in debug builds).
   * @return The weight.
   */
  [[nodiscard]] double weight(int j) const noexcept {
    IMCE_DEBUG_ASSERT_MESSAGE(j >= 0 && j < points_,
                              "a point index is outside the rule");
    return weights_[static_cast<std::size_t>(j)];
  }

 private:
  friend struct internal_kernels_quadrature_rule::QuadratureRuleAccess;

  QuadratureRule() noexcept = default;

  std::array<double, kMaxQuadraturePoints> nodes_{};
  std::array<double, kMaxQuadraturePoints> weights_{};
  int points_ = 0;
  int degree_ = 0;
};

namespace internal_kernels_quadrature_rule {

/// Builds QuadratureRule values for the factories.
struct QuadratureRuleAccess {
  /**
   * @brief A rule of `points` points with all nodes and weights zero.
   * @param[in] points The number of points, 1 to kMaxQuadraturePoints.
   * @param[in] degree The degree of the rule.
   * @return The rule, to be filled by Set().
   */
  [[nodiscard]] static QuadratureRule Empty(int points, int degree) noexcept {
    QuadratureRule rule;
    rule.points_ = points;
    rule.degree_ = degree;
    return rule;
  }

  /**
   * @brief Sets the node and weight of point `j`.
   * @param[in,out] rule The rule.
   * @param[in] j The point.
   * @param[in] node The node.
   * @param[in] weight The weight.
   */
  static void Set(QuadratureRule& rule, int j, double node,
                  double weight) noexcept {
    rule.nodes_[static_cast<std::size_t>(j)] = node;
    rule.weights_[static_cast<std::size_t>(j)] = weight;
  }
};

/// @f$P_n(t)@f$ and @f$P_{n-1}(t)@f$.
struct Legendre {
  double value;     ///< @f$P_n(t)@f$.
  double previous;  ///< @f$P_{n-1}(t)@f$.
};

/**
 * @brief Evaluates @f$P_n(t)@f$ and @f$P_{n-1}(t)@f$ by the three-term
 *   recurrence.
 * @param[in] n The degree, at least 1.
 * @param[in] t The argument.
 * @return The two values.
 */
[[nodiscard]] inline Legendre EvaluateLegendre(int n, double t) noexcept {
  double previous = 1.0;
  double value = t;
  for (int k = 1; k < n; ++k) {
    const double next = ((static_cast<double>((2 * k) + 1) * t * value) -
                         (static_cast<double>(k) * previous)) /
                        static_cast<double>(k + 1);
    previous = value;
    value = next;
  }
  return {value, previous};
}

/**
 * @brief @f$P_n'(t)@f$ from @f$P_n(t)@f$ and @f$P_{n-1}(t)@f$, for
 *   @f$|t| < 1@f$.
 * @param[in] n The degree.
 * @param[in] t The argument.
 * @param[in] p The values at `t`.
 * @return The derivative.
 */
[[nodiscard]] inline double LegendreDerivative(int n, double t,
                                               const Legendre& p) noexcept {
  return static_cast<double>(n) * ((t * p.value) - p.previous) /
         ((t * t) - 1.0);
}

/// Newton iterations allowed per Gauss–Legendre node; a few suffice.
inline constexpr int kMaxNodeIterations = 100;

/// A Newton step at most this large (the nodes lie in @f$[-1, 1]@f$, where
/// the spacing of doubles is at most @f$2^{-53}@f$ near 1) ends the
/// iteration of a node: four spacings of doubles near 1.
inline constexpr double kNodeStepTolerance = 4.0 * 0x1p-53;

}  // namespace internal_kernels_quadrature_rule

/**
 * @brief The midpoint rule: @f$t = 0@f$, @f$w = 2@f$, degree 1.
 * @return The rule.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline QuadratureRule MidpointRule() noexcept {
  using internal_kernels_quadrature_rule::QuadratureRuleAccess;
  QuadratureRule rule = QuadratureRuleAccess::Empty(1, 1);
  QuadratureRuleAccess::Set(rule, 0, 0.0, 2.0);
  return rule;
}

/**
 * @brief The trapezoidal rule: @f$t = \mp 1@f$, @f$w = 1@f$, degree 1.
 * @return The rule.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline QuadratureRule TrapezoidalRule() noexcept {
  using internal_kernels_quadrature_rule::QuadratureRuleAccess;
  QuadratureRule rule = QuadratureRuleAccess::Empty(2, 1);
  QuadratureRuleAccess::Set(rule, 0, -1.0, 1.0);
  QuadratureRuleAccess::Set(rule, 1, 1.0, 1.0);
  return rule;
}

/**
 * @brief Simpson's rule: @f$t = -1, 0, 1@f$,
 *   @f$w = \tfrac13, \tfrac43, \tfrac13@f$ (rounded), degree 3.
 * @return The rule.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline QuadratureRule SimpsonRule() noexcept {
  using internal_kernels_quadrature_rule::QuadratureRuleAccess;
  QuadratureRule rule = QuadratureRuleAccess::Empty(3, 3);
  QuadratureRuleAccess::Set(rule, 0, -1.0, 1.0 / 3.0);
  QuadratureRuleAccess::Set(rule, 1, 0.0, 4.0 / 3.0);
  QuadratureRuleAccess::Set(rule, 2, 1.0, 1.0 / 3.0);
  return rule;
}

/**
 * @brief The Gauss–Legendre rule of `points` points, degree
 *   @f$2n - 1@f$; the nodes are symmetric (@f$t_{n-1-j} = -t_j@f$ exactly)
 *   and the weights positive and symmetric.
 * @param[in] points The number of points @f$n@f$, 1 to
 *   kMaxQuadraturePoints.
 * @return The rule, kInvalidArgument for another number of points, or
 *   kInternal if Newton's method did not settle on a node (not seen for any
 *   allowed @f$n@f$; it would be a defect).
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Result<QuadratureRule> MakeGaussLegendreRule(
    int points) noexcept {
  using internal_kernels_quadrature_rule::QuadratureRuleAccess;
  if (points < 1 || points > kMaxQuadraturePoints) {
    return Status(ErrorCode::kInvalidArgument,
                  "a Gauss-Legendre rule has 1 to 64 points");
  }
  QuadratureRule rule = QuadratureRuleAccess::Empty(points, (2 * points) - 1);
  const double n = static_cast<double>(points);
  for (int j = 0; j < points / 2; ++j) {
    // The j-th largest zero, from its asymptotic estimate.
    double t = std::cos(std::numbers::pi * (static_cast<double>(j) + 0.75) /
                        (n + 0.5));
    bool settled = false;
    for (int iteration = 0;
         iteration < internal_kernels_quadrature_rule::kMaxNodeIterations;
         ++iteration) {
      const internal_kernels_quadrature_rule::Legendre p =
          internal_kernels_quadrature_rule::EvaluateLegendre(points, t);
      const double step =
          p.value /
          internal_kernels_quadrature_rule::LegendreDerivative(points, t, p);
      t -= step;
      if (std::fabs(step) <=
          internal_kernels_quadrature_rule::kNodeStepTolerance) {
        settled = true;
        break;
      }
    }
    if (!settled || t <= 0.0 || t >= 1.0) {
      return Status(ErrorCode::kInternal,
                    "a Gauss-Legendre node did not settle");
    }
    const internal_kernels_quadrature_rule::Legendre p =
        internal_kernels_quadrature_rule::EvaluateLegendre(points, t);
    const double derivative =
        internal_kernels_quadrature_rule::LegendreDerivative(points, t, p);
    const double weight = 2.0 / ((1.0 - (t * t)) * derivative * derivative);
    QuadratureRuleAccess::Set(rule, j, -t, weight);
    QuadratureRuleAccess::Set(rule, points - 1 - j, t, weight);
  }
  if (points % 2 == 1) {
    // The middle node is 0; P_n'(0) = n P_{n-1}(0) since P_n(0) = 0.
    const int middle = points / 2;
    const internal_kernels_quadrature_rule::Legendre p =
        internal_kernels_quadrature_rule::EvaluateLegendre(points, 0.0);
    const double derivative = n * p.previous;
    QuadratureRuleAccess::Set(rule, middle, 0.0,
                              2.0 / (derivative * derivative));
  }
  return rule;
}

}  // namespace imce

#endif  // IMCE_KERNELS_QUADRATURE_RULE_H_
