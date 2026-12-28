// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief CubatureRule: the nodes and weights of a quadrature or cubature
 *   rule in one or more dimensions, the value type of the rule set of
 *   kernels.quadrature.rules.
 *
 * A rule of @f$n@f$ points in @f$D@f$ dimensions approximates
 * @f$\int_\Omega \omega(x) f(x)\,dx \approx \sum_j w_j f(x_j)@f$ for the
 * region @f$\Omega@f$ and weight function @f$\omega@f$ that the factory
 * documents. Its degree @f$d@f$ is the largest with every polynomial of
 * total degree at most @f$d@f$ integrated exactly in exact arithmetic (for a
 * sphere rule: every polynomial restricted to the sphere). The nodes and
 * weights are held in `std::vector`: a failure to allocate them terminates
 * the program (no exception leaves a function of the rule set,
 * CODING_STANDARD 3.8). Host only.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_QUADRATURE_CUBATURE_RULE_H_
#define IMCE_KERNELS_QUADRATURE_CUBATURE_RULE_H_

#include <cstddef>
#include <span>
#include <utility>
#include <vector>

#include "imce/foundation/core/assert.h"
#include "imce/foundation/core/types.h"
#include "imce/kernels/quadrature/rule.h"

namespace imce {

/// The largest dimension of a CubatureRule.
/// @ingroup imce_kernels
inline constexpr int kMaxCubatureDimension = 8;

/// The largest number of points of a CubatureRule (@f$2^{22}@f$).
/// @ingroup imce_kernels
inline constexpr index_t kMaxCubaturePoints = index_t{1} << 22;

class CubatureRule;

namespace internal_kernels_quadrature_cubature_rule {
struct CubatureRuleAccess;
}  // namespace internal_kernels_quadrature_cubature_rule

/**
 * @brief The nodes and weights of a rule of @f$n \ge 1@f$ points in
 *   @f$1 \le D \le@f$ kMaxCubatureDimension dimensions, with its degree.
 *
 * A copyable value type; copies are independent. Made by the factories of
 * kernels.quadrature.rules and by ToCubatureRule().
 * @ingroup imce_kernels
 */
class CubatureRule {
 public:
  /// @return the dimension @f$D@f$.
  [[nodiscard]] int dimension() const noexcept { return dimension_; }
  /// @return the number of points @f$n@f$.
  [[nodiscard]] index_t points() const noexcept {
    return static_cast<index_t>(weights_.size());
  }
  /// @return the degree @f$d@f$ (see the file).
  [[nodiscard]] int degree() const noexcept { return degree_; }

  /**
   * @brief Coordinate `axis` of node @f$x_j@f$.
   * @param[in] j The point; the caller guarantees @f$0 \le j < n@f$
   *   (checked in debug builds).
   * @param[in] axis The axis; the caller guarantees
   *   @f$0 \le \mathrm{axis} < D@f$ (checked in debug builds).
   * @return The coordinate.
   */
  [[nodiscard]] double node(index_t j, int axis) const noexcept {
    IMCE_DEBUG_ASSERT_MESSAGE(
        j >= 0 && j < points() && axis >= 0 && axis < dimension_,
        "a point or axis is outside the rule");
    return nodes_[(static_cast<std::size_t>(j) *
                   static_cast<std::size_t>(dimension_)) +
                  static_cast<std::size_t>(axis)];
  }

  /**
   * @brief Node @f$x_j@f$ as @f$D@f$ coordinates.
   * @param[in] j The point; the caller guarantees @f$0 \le j < n@f$
   *   (checked in debug builds).
   * @return A view of the coordinates, valid while the rule lives.
   */
  [[nodiscard]] std::span<const double> point(index_t j) const noexcept {
    IMCE_DEBUG_ASSERT_MESSAGE(j >= 0 && j < points(),
                              "a point index is outside the rule");
    return std::span<const double>(nodes_).subspan(
        static_cast<std::size_t>(j) * static_cast<std::size_t>(dimension_),
        static_cast<std::size_t>(dimension_));
  }

  /**
   * @brief The weight @f$w_j@f$.
   * @param[in] j The point; the caller guarantees @f$0 \le j < n@f$
   *   (checked in debug builds).
   * @return The weight.
   */
  [[nodiscard]] double weight(index_t j) const noexcept {
    IMCE_DEBUG_ASSERT_MESSAGE(j >= 0 && j < points(),
                              "a point index is outside the rule");
    return weights_[static_cast<std::size_t>(j)];
  }

 private:
  friend struct internal_kernels_quadrature_cubature_rule::CubatureRuleAccess;

  CubatureRule() noexcept = default;

  std::vector<double> nodes_;
  std::vector<double> weights_;
  int dimension_ = 1;
  int degree_ = 0;
};

namespace internal_kernels_quadrature_cubature_rule {

/// Builds CubatureRule values for the factories of the rule set.
struct CubatureRuleAccess {
  /**
   * @brief A rule from its parts.
   * @param[in] dimension @f$D@f$, 1 to kMaxCubatureDimension.
   * @param[in] degree The degree.
   * @param[in] nodes @f$n D@f$ coordinates, point after point.
   * @param[in] weights @f$n \ge 1@f$ weights.
   * @return The rule.
   */
  [[nodiscard]] static CubatureRule Make(int dimension, int degree,
                                         std::vector<double> nodes,
                                         std::vector<double> weights) noexcept {
    IMCE_DEBUG_ASSERT_MESSAGE(
        !weights.empty() &&
            nodes.size() ==
                weights.size() * static_cast<std::size_t>(dimension),
        "a rule needs one point of D coordinates per weight");
    CubatureRule rule;
    rule.dimension_ = dimension;
    rule.degree_ = degree;
    rule.nodes_ = std::move(nodes);
    rule.weights_ = std::move(weights);
    return rule;
  }
};

}  // namespace internal_kernels_quadrature_cubature_rule

/**
 * @brief The rule of a QuadratureRule of kernels.quadrature (CTX-K-MESH-QUAD)
 *   on @f$[-1, 1]@f$ as a one-dimensional CubatureRule with the same nodes,
 *   weights and degree.
 * @param[in] rule The rule.
 * @return The CubatureRule.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline CubatureRule ToCubatureRule(
    const QuadratureRule& rule) noexcept {
  std::vector<double> nodes(static_cast<std::size_t>(rule.points()));
  std::vector<double> weights(nodes.size());
  for (int j = 0; j < rule.points(); ++j) {
    nodes[static_cast<std::size_t>(j)] = rule.node(j);
    weights[static_cast<std::size_t>(j)] = rule.weight(j);
  }
  return internal_kernels_quadrature_cubature_rule::CubatureRuleAccess::Make(
      1, rule.degree(), std::move(nodes), std::move(weights));
}

}  // namespace imce

#endif  // IMCE_KERNELS_QUADRATURE_CUBATURE_RULE_H_
