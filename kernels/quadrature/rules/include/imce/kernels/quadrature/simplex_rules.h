// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Conical-product (collapsed-coordinate) Gauss rules on the
 *   reference simplex.
 *
 * The reference simplex of dimension @f$D@f$ (1 to 3) is
 * @f$T_D = \{x : x_i \ge 0, \sum_i x_i \le 1\}@f$ (the interval
 * @f$[0, 1]@f$, the unit triangle, the unit tetrahedron), of measure
 * @f$1 / D!@f$. The map from @f$[0, 1]^D@f$
 * @f$x_1 = \xi_1@f$, @f$x_2 = \xi_2 (1 - \xi_1)@f$,
 * @f$x_3 = \xi_3 (1 - \xi_1)(1 - \xi_2)@f$ has the Jacobian
 * @f$\prod_k (1 - \xi_k)^{D - k}@f$ (Stroud, Approximate Calculation of
 * Multiple Integrals, 1971, 2.7; Duffy, SIAM J. Numer. Anal. 19, 1982). On
 * axis @f$k@f$ the rule is the Gauss–Jacobi rule of @f$n@f$ points with
 * @f$\alpha = D - k@f$, @f$\beta = 0@f$ mapped by
 * @f$\xi = (1 + t) / 2@f$ (weights divided by @f$2^{\alpha + 1}@f$). A
 * polynomial of total degree @f$p@f$ in @f$x@f$ is, after the map, a
 * polynomial of degree at most @f$p@f$ in each @f$\xi_k@f$, so the rule of
 * @f$n^D@f$ points is exact to total degree @f$2n - 1@f$; its weights are
 * positive and its points interior.
 *
 * A rule on another simplex with vertices @f$v_0, \dots, v_D@f$ follows by
 * the affine map @f$v_0 + \sum_i x_i (v_i - v_0)@f$, the weights multiplied
 * by @f$|\det(v_1 - v_0, \dots, v_D - v_0)|@f$.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_QUADRATURE_SIMPLEX_RULES_H_
#define IMCE_KERNELS_QUADRATURE_SIMPLEX_RULES_H_

#include <cmath>
#include <cstddef>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/kernels/quadrature/cubature_rule.h"
#include "imce/kernels/quadrature/gauss_rules.h"

namespace imce {

/// The largest number of points per axis of a simplex rule.
/// @ingroup imce_kernels
inline constexpr int kMaxSimplexAxisPoints = 64;

/**
 * @brief The conical-product rule of @f$n^D@f$ points on the reference
 *   simplex @f$T_D@f$ (see the file), degree @f$2n - 1@f$.
 * @param[in] dimension @f$D@f$, 1 to 3.
 * @param[in] axis_points @f$n@f$, 1 to kMaxSimplexAxisPoints.
 * @return The rule; kInvalidArgument for another dimension or number of
 *   points; kInternal if a Gauss–Jacobi rule failed (a defect).
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Result<CubatureRule> MakeSimplexRule(
    int dimension, int axis_points) noexcept {
  if (dimension < 1 || dimension > 3 || axis_points < 1 ||
      axis_points > kMaxSimplexAxisPoints) {
    return Status(ErrorCode::kInvalidArgument,
                  "a simplex rule has dimension 1 to 3 and 1 to 64 points "
                  "per axis");
  }
  const int d = dimension;
  const auto n = static_cast<std::size_t>(axis_points);
  // Axis k (0-based) has the weight (1 - xi)^(D - 1 - k).
  std::vector<std::vector<double>> xi(static_cast<std::size_t>(d));
  std::vector<std::vector<double>> w(static_cast<std::size_t>(d));
  for (int k = 0; k < d; ++k) {
    const int alpha = d - 1 - k;
    Result<CubatureRule> rule =
        MakeGaussJacobiRule(axis_points, static_cast<double>(alpha), 0.0);
    if (!rule.ok()) {
      return Status(ErrorCode::kInternal, "a Gauss-Jacobi rule failed");
    }
    auto& x = xi[static_cast<std::size_t>(k)];
    auto& v = w[static_cast<std::size_t>(k)];
    for (index_t j = 0; j < rule->points(); ++j) {
      x.push_back(0.5 * (1.0 + rule->node(j, 0)));
      v.push_back(std::ldexp(rule->weight(j), -(alpha + 1)));
    }
  }
  std::size_t total = 1;
  for (int k = 0; k < d; ++k) {
    total *= n;
  }
  std::vector<double> nodes;
  std::vector<double> weights;
  nodes.reserve(total * static_cast<std::size_t>(d));
  weights.reserve(total);
  std::vector<std::size_t> index(static_cast<std::size_t>(d), 0);
  for (std::size_t p = 0; p < total; ++p) {
    std::size_t rest = p;
    for (std::size_t k = index.size(); k-- > 0;) {
      index[k] = rest % n;
      rest /= n;
    }
    double remaining = 1.0;
    double weight = 1.0;
    for (std::size_t k = 0; k < index.size(); ++k) {
      const double t = xi[k][index[k]];
      nodes.push_back(t * remaining);
      remaining *= 1.0 - t;
      weight *= w[k][index[k]];
    }
    weights.push_back(weight);
  }
  return internal_kernels_quadrature_cubature_rule::CubatureRuleAccess::Make(
      d, (2 * axis_points) - 1, std::move(nodes), std::move(weights));
}

}  // namespace imce

#endif  // IMCE_KERNELS_QUADRATURE_SIMPLEX_RULES_H_
