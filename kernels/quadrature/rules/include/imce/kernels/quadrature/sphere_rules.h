// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Rules on the unit sphere @f$S^2 \subset \mathbb{R}^3@f$: the
 *   Gauss–trapezoidal product rule and Lebedev rules of 6 to 50 points.
 *
 * A sphere rule approximates @f$\int_{S^2} f\,dA@f$ (total measure
 * @f$4\pi@f$) by @f$\sum_j w_j f(x_j)@f$ with points @f$x_j@f$ on the
 * sphere, in Cartesian coordinates (dimension 3). Its degree is the largest
 * @f$d@f$ with every polynomial of total degree at most @f$d@f$ in
 * @f$x, y, z@f$, restricted to the sphere, integrated exactly (in exact
 * arithmetic).
 *
 * Gauss–trapezoidal product: @f$z_j@f$ and @f$w_j@f$ of the Gauss–Legendre
 * rule of @f$n@f$ points (MakeGaussJacobiRule()), azimuths
 * @f$\varphi_k = 2\pi k / M@f$, points
 * @f$(r_j \cos\varphi_k, r_j \sin\varphi_k, z_j)@f$ with
 * @f$r_j = \sqrt{(1 - z_j)(1 + z_j)}@f$ and weights
 * @f$2\pi w_j / M@f$, @f$k@f$ varying fastest. A monomial of degree
 * @f$p@f$ is a sum of terms @f$g(z) e^{i m \varphi}@f$ with @f$|m| \le p@f$,
 * where @f$g@f$ is a polynomial of degree at most @f$p@f$ for @f$m = 0@f$;
 * the trapezoidal sum in @f$\varphi@f$ removes every @f$m \ne 0@f$ with
 * @f$|m| < M@f$ exactly, so the degree is @f$\min(2n - 1, M - 1)@f$.
 *
 * Lebedev rules (Lebedev, USSR Comput. Math. Math. Phys. 15, 1975 and 16,
 * 1976) of degree 3, 5, 7, 9 and 11 with 6, 14, 26, 38 and 50 points: unions
 * of octahedrally invariant orbits (every permutation and sign change of a
 * generating point): @f$a_1@f$ from @f$(1, 0, 0)@f$ (6 points), @f$a_2@f$
 * from @f$(0, 1, 1)/\sqrt2@f$ (12), @f$a_3@f$ from @f$(1, 1, 1)/\sqrt3@f$
 * (8), @f$c_1@f$ from @f$(p, q, 0)@f$ with @f$p^2 = (3 - \sqrt3)/6@f$,
 * @f$q^2 = (3 + \sqrt3)/6@f$ (24), @f$b_1@f$ from @f$(l, l, m)@f$ with
 * @f$l = 1/\sqrt{11}@f$, @f$m = 3/\sqrt{11}@f$ (24); orbit weights (each
 * point, total 1, then times @f$4\pi@f$): degree 3: @f$a_1 = 1/6@f$;
 * degree 5: @f$a_1 = 1/15@f$, @f$a_3 = 3/40@f$; degree 7:
 * @f$a_1 = 1/21@f$, @f$a_2 = 4/105@f$, @f$a_3 = 9/280@f$; degree 9:
 * @f$a_1 = 1/105@f$, @f$a_3 = 9/280@f$, @f$c_1 = 1/35@f$; degree 11:
 * @f$a_1 = 4/315@f$, @f$a_2 = 64/2835@f$, @f$a_3 = 27/1280@f$,
 * @f$b_1 = 14641/725760@f$. The points of each orbit are listed in
 * lexicographic order, orbit after orbit as above.
 *
 * Host only; set-up work outside the counts of QuadratureWork.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_QUADRATURE_SPHERE_RULES_H_
#define IMCE_KERNELS_QUADRATURE_SPHERE_RULES_H_

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/kernels/quadrature/cubature_rule.h"
#include "imce/kernels/quadrature/gauss_rules.h"

namespace imce {

/// The largest number of azimuths of a Gauss–trapezoidal sphere rule.
/// @ingroup imce_kernels
inline constexpr int kMaxSphereAzimuths = 1 << 12;

namespace internal_kernels_quadrature_sphere_rules {

/**
 * @brief Appends the orbit of a generating point under the permutations and
 *   sign changes of its coordinates, each point once, in lexicographic
 *   order, with weight `weight`.
 * @param[in] point The generating point.
 * @param[in] weight The weight of each point.
 * @param[in,out] nodes Coordinates appended.
 * @param[in,out] weights Weights appended.
 */
inline void AppendOrbit(std::array<double, 3> point, double weight,
                        std::vector<double>& nodes,
                        std::vector<double>& weights) noexcept {
  std::vector<std::array<double, 3>> orbit;
  std::sort(point.begin(), point.end());
  do {
    for (int signs = 0; signs < 8; ++signs) {
      std::array<double, 3> p = point;
      bool distinct = true;
      for (int c = 0; c < 3; ++c) {
        if (((signs >> c) & 1) != 0) {
          // The sign of a zero coordinate gives no new point.
          distinct = distinct && p[static_cast<std::size_t>(c)] != 0.0;
          p[static_cast<std::size_t>(c)] = -p[static_cast<std::size_t>(c)];
        }
      }
      if (distinct) {
        orbit.push_back(p);
      }
    }
  } while (std::next_permutation(point.begin(), point.end()));
  std::sort(orbit.begin(), orbit.end());
  orbit.erase(std::unique(orbit.begin(), orbit.end()), orbit.end());
  for (const auto& p : orbit) {
    nodes.insert(nodes.end(), p.begin(), p.end());
    weights.push_back(weight);
  }
}

}  // namespace internal_kernels_quadrature_sphere_rules

/**
 * @brief The Gauss–trapezoidal product rule on @f$S^2@f$ (see the file),
 *   degree @f$\min(2n - 1, M - 1)@f$.
 * @param[in] polar_points @f$n@f$, 1 to kMaxGaussPoints.
 * @param[in] azimuths @f$M@f$, 1 to kMaxSphereAzimuths.
 * @return The rule; kInvalidArgument for another number of points;
 *   kInternal if the Gauss–Legendre rule failed (a defect).
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Result<CubatureRule> MakeSphereProductRule(
    int polar_points, int azimuths) noexcept {
  if (polar_points < 1 || polar_points > kMaxGaussPoints || azimuths < 1 ||
      azimuths > kMaxSphereAzimuths) {
    return Status(ErrorCode::kInvalidArgument,
                  "a sphere product rule has 1 to 100 polar points and 1 to "
                  "4096 azimuths");
  }
  Result<CubatureRule> gauss = MakeGaussJacobiRule(polar_points, 0.0, 0.0);
  if (!gauss.ok()) {
    return Status(ErrorCode::kInternal, "a Gauss-Legendre rule failed");
  }
  std::vector<double> nodes;
  std::vector<double> weights;
  const auto m = static_cast<double>(azimuths);
  for (index_t j = 0; j < gauss->points(); ++j) {
    const double z = gauss->node(j, 0);
    const double r = std::sqrt((1.0 - z) * (1.0 + z));
    const double w = 2.0 * std::numbers::pi * gauss->weight(j) / m;
    for (int k = 0; k < azimuths; ++k) {
      const double phi = 2.0 * std::numbers::pi * k / m;
      nodes.push_back(r * std::cos(phi));
      nodes.push_back(r * std::sin(phi));
      nodes.push_back(z);
      weights.push_back(w);
    }
  }
  return internal_kernels_quadrature_cubature_rule::CubatureRuleAccess::Make(
      3, std::min((2 * polar_points) - 1, azimuths - 1), std::move(nodes),
      std::move(weights));
}

/**
 * @brief The Lebedev rule of degree `degree` on @f$S^2@f$ (see the file).
 * @param[in] degree 3, 5, 7, 9 or 11.
 * @return The rule of 6, 14, 26, 38 or 50 points; kInvalidArgument for
 *   another degree.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Result<CubatureRule> MakeLebedevRule(int degree) noexcept {
  using internal_kernels_quadrature_sphere_rules::AppendOrbit;
  if (degree != 3 && degree != 5 && degree != 7 && degree != 9 &&
      degree != 11) {
    return Status(ErrorCode::kInvalidArgument,
                  "a Lebedev rule has degree 3, 5, 7, 9 or 11");
  }
  const double s2 = std::numbers::sqrt2 / 2.0;
  const double s3 = std::numbers::inv_sqrt3;
  const std::array<double, 3> a1{1.0, 0.0, 0.0};
  const std::array<double, 3> a2{0.0, s2, s2};
  const std::array<double, 3> a3{s3, s3, s3};
  std::vector<double> nodes;
  std::vector<double> weights;
  switch (degree) {
    case 3:
      AppendOrbit(a1, 1.0 / 6.0, nodes, weights);
      break;
    case 5:
      AppendOrbit(a1, 1.0 / 15.0, nodes, weights);
      AppendOrbit(a3, 3.0 / 40.0, nodes, weights);
      break;
    case 7:
      AppendOrbit(a1, 1.0 / 21.0, nodes, weights);
      AppendOrbit(a2, 4.0 / 105.0, nodes, weights);
      AppendOrbit(a3, 9.0 / 280.0, nodes, weights);
      break;
    case 9: {
      const double r3 = std::numbers::sqrt3;
      AppendOrbit(a1, 1.0 / 105.0, nodes, weights);
      AppendOrbit(a3, 9.0 / 280.0, nodes, weights);
      AppendOrbit(
          {std::sqrt((3.0 - r3) / 6.0), std::sqrt((3.0 + r3) / 6.0), 0.0},
          1.0 / 35.0, nodes, weights);
      break;
    }
    default: {
      const double l = 1.0 / std::sqrt(11.0);
      AppendOrbit(a1, 4.0 / 315.0, nodes, weights);
      AppendOrbit(a2, 64.0 / 2835.0, nodes, weights);
      AppendOrbit(a3, 27.0 / 1280.0, nodes, weights);
      AppendOrbit({l, l, 3.0 * l}, 14641.0 / 725760.0, nodes, weights);
      break;
    }
  }
  for (double& w : weights) {
    w *= 4.0 * std::numbers::pi;
  }
  return internal_kernels_quadrature_cubature_rule::CubatureRuleAccess::Make(
      3, degree, std::move(nodes), std::move(weights));
}

}  // namespace imce

#endif  // IMCE_KERNELS_QUADRATURE_SPHERE_RULES_H_
