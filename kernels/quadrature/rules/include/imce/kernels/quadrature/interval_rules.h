// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Interpolatory rules on @f$[-1, 1]@f$: closed Newton–Cotes,
 *   Clenshaw–Curtis and the Gauss–Kronrod pairs.
 *
 * - Closed Newton–Cotes of @f$n@f$ points (2 to 10):
 *   @f$t_j = -1 + 2j / (n - 1)@f$, the weights of the interpolating
 *   polynomial, degree @f$n - 1@f$ for even @f$n@f$ and @f$n@f$ for odd
 *   @f$n@f$. The weights solve @f$\sum_j w_j P_k(t_j) = 2\delta_{k0}@f$,
 *   @f$k < n@f$, in the Legendre basis (Gaussian elimination with partial
 *   pivoting); the rule of 9 points has negative weights (that of 10 has
 *   none, those of 11 and more would).
 * - Clenshaw–Curtis of @f$n@f$ points (1 to 1025): for @f$n = 1@f$ the
 *   midpoint rule; otherwise, with @f$N = n - 1@f$,
 *   @f$t_j = -\cos(j\pi / N)@f$ (computed as
 *   @f$\sin(\pi (2j - N) / (2N))@f$) and the explicit weights
 *   @f$w_j = \tfrac{c_j}{N} (1 - \sum_{k=1}^{\lfloor N/2 \rfloor}
 *   \tfrac{b_k}{4k^2 - 1} \cos(2kj\pi / N))@f$ with @f$c_0 = c_N = 1@f$,
 *   @f$c_j = 2@f$ otherwise, @f$b_{N/2} = 1@f$ and @f$b_k = 2@f$ otherwise
 *   (Trefethen, SIAM Rev. 50, 2008); positive weights, degree @f$n - 1@f$
 *   for even @f$n@f$ and @f$n@f$ for odd @f$n@f$.
 * - Gauss–Kronrod of @f$n@f$ Gauss points (1 to 20): the Gauss–Legendre
 *   rule of @f$n@f$ points (from MakeGaussJacobiRule()) and its Kronrod
 *   extension of @f$2n + 1@f$ points, which adds the @f$n + 1@f$ zeros of
 *   the Stieltjes polynomial @f$E_{n+1}@f$
 *   (@f$\int_{-1}^{1} P_n E_{n+1} t^j\,dt = 0@f$ for @f$j \le n@f$),
 *   degree @f$3n + 1@f$ for even @f$n@f$ and @f$3n + 2@f$ for odd
 *   @f$n@f$. @f$E_{n+1}@f$ is found in the Legendre basis from those
 *   conditions, the integrals of products of three Legendre polynomials
 *   taken by a Gauss–Legendre rule exact for them; its zeros, which
 *   interlace the Gauss nodes (Szegő), by bisection in each gap; the
 *   Kronrod weights solve the Legendre moment equations of all
 *   @f$2n + 1@f$ nodes. The Gauss nodes of the pair are exactly the Kronrod
 *   nodes of odd index.
 *
 * Every rule is made exactly symmetric. A number of points outside the
 * range is refused with kInvalidArgument; kInternal reports a singular
 * system or a failed bracket (not seen for any allowed input; it would be
 * a defect). Building a rule is set-up work outside the counts of
 * QuadratureWork.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_QUADRATURE_INTERVAL_RULES_H_
#define IMCE_KERNELS_QUADRATURE_INTERVAL_RULES_H_

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/kernels/quadrature/cubature_rule.h"
#include "imce/kernels/quadrature/gauss_rules.h"
#include "imce/kernels/quadrature/rules_internal.h"

namespace imce {

/// The largest number of points of a closed Newton–Cotes rule.
/// @ingroup imce_kernels
inline constexpr int kMaxNewtonCotesPoints = 10;

/// The largest number of points of a Clenshaw–Curtis rule.
/// @ingroup imce_kernels
inline constexpr int kMaxClenshawCurtisPoints = 1025;

/// The largest number of Gauss points of a Gauss–Kronrod pair.
/// @ingroup imce_kernels
inline constexpr int kMaxKronrodGaussPoints = 20;

/**
 * @brief A Gauss–Kronrod pair on @f$[-1, 1]@f$: the Kronrod rule of
 *   @f$2n + 1@f$ points and the Gauss rule of its @f$n@f$ nodes of odd
 *   index.
 * @ingroup imce_kernels
 */
struct GaussKronrodPair {
  CubatureRule kronrod;  ///< @f$2n + 1@f$ points.
  CubatureRule gauss;    ///< @f$n@f$ points, the odd Kronrod nodes.
};

namespace internal_kernels_quadrature_interval_rules {

using internal_kernels_quadrature_cubature_rule::CubatureRuleAccess;
namespace rules = internal_kernels_quadrature_rules_internal;

/**
 * @brief The weights of the interpolatory rule at `nodes`: the solution of
 *   @f$\sum_j w_j P_k(t_j) = 2\delta_{k0}@f$, @f$k < n@f$.
 * @param[in] nodes The distinct nodes in @f$[-1, 1]@f$.
 * @param[out] weights The weights.
 * @return Whether the system was solved.
 */
[[nodiscard]] inline bool InterpolatoryWeights(
    const std::vector<double>& nodes, std::vector<double>& weights) noexcept {
  const std::size_t n = nodes.size();
  std::vector<double> matrix(n * n);
  std::vector<double> values;
  for (std::size_t j = 0; j < n; ++j) {
    rules::LegendreValues(nodes[j], static_cast<int>(n) - 1, values);
    for (std::size_t k = 0; k < n; ++k) {
      matrix[(k * n) + j] = values[k];
    }
  }
  weights.assign(n, 0.0);
  weights[0] = 2.0;
  return rules::SolveDense(std::move(matrix), weights);
}

/**
 * @brief @f$E(t) = \sum_k c_k P_k(t)@f$.
 * @param[in] coefficients The @f$c_k@f$.
 * @param[in] t The argument.
 * @return The value.
 */
[[nodiscard]] inline double LegendreSeries(
    const std::vector<double>& coefficients, double t) noexcept {
  std::vector<double> values;
  rules::LegendreValues(t, static_cast<int>(coefficients.size()) - 1, values);
  double sum = 0.0;
  for (std::size_t k = 0; k < coefficients.size(); ++k) {
    sum += coefficients[k] * values[k];
  }
  return sum;
}

/**
 * @brief The Legendre coefficients of the Stieltjes polynomial
 *   @f$E_{n+1}@f$ (leading coefficient @f$c_{n+1} = 1@f$).
 * @param[in] n The number of Gauss points.
 * @param[out] coefficients The @f$n + 2@f$ coefficients.
 * @return Whether the system was solved.
 */
[[nodiscard]] inline bool Stieltjes(
    int n, std::vector<double>& coefficients) noexcept {
  // Products P_n P_j P_k with j <= n, k <= n + 1 have degree at most 3n + 1;
  // m points with 2m - 1 >= 3n + 1 integrate them exactly.
  const int m = ((3 * n) + 3) / 2;
  Result<CubatureRule> gauss = MakeGaussJacobiRule(m, 0.0, 0.0);
  if (!gauss.ok()) {
    return false;
  }
  // P_n E_{n+1} is odd, so the conditions of even j hold by parity; the
  // conditions of odd j <= n determine the coefficients c_k, k <= n, of the
  // parity of n + 1 (the others vanish). Both sets have floor((n + 1) / 2)
  // members.
  std::vector<std::size_t> rows;
  std::vector<std::size_t> columns;
  for (int k = 0; k <= n; ++k) {
    if (k % 2 == 1) {
      rows.push_back(static_cast<std::size_t>(k));
    }
    if (k % 2 == (n + 1) % 2) {
      columns.push_back(static_cast<std::size_t>(k));
    }
  }
  const std::size_t size = rows.size();
  std::vector<double> matrix(size * size, 0.0);
  std::vector<double> rhs(size, 0.0);
  std::vector<double> values;
  const auto top = static_cast<std::size_t>(n) + 1;
  for (index_t q = 0; q < gauss->points(); ++q) {
    rules::LegendreValues(gauss->node(q, 0), n + 1, values);
    const double w = gauss->weight(q) * values[static_cast<std::size_t>(n)];
    for (std::size_t r = 0; r < size; ++r) {
      const double wr = w * values[rows[r]];
      for (std::size_t c = 0; c < size; ++c) {
        matrix[(r * size) + c] += wr * values[columns[c]];
      }
      rhs[r] -= wr * values[top];
    }
  }
  if (size > 0 && !rules::SolveDense(std::move(matrix), rhs)) {
    return false;
  }
  coefficients.assign(top + 1, 0.0);
  for (std::size_t c = 0; c < size; ++c) {
    coefficients[columns[c]] = rhs[c];
  }
  coefficients[top] = 1.0;
  return true;
}

/**
 * @brief The zero of `f` in @f$(lo, hi)@f$ by bisection, given a sign
 *   change.
 * @param[in] coefficients The Legendre coefficients of the function.
 * @param[in] lo The left end.
 * @param[in] hi The right end.
 * @param[out] zero The zero.
 * @return Whether the ends have opposite signs.
 */
[[nodiscard]] inline bool Bisect(const std::vector<double>& coefficients,
                                 double lo, double hi, double& zero) noexcept {
  double f_lo = LegendreSeries(coefficients, lo);
  const double f_hi = LegendreSeries(coefficients, hi);
  const bool opposite =
      (f_lo < 0.0 && f_hi > 0.0) || (f_lo > 0.0 && f_hi < 0.0);
  if (!opposite) {
    return false;
  }
  for (int i = 0; i < 200; ++i) {
    const double mid = 0.5 * (lo + hi);
    if (mid <= lo || mid >= hi) {
      break;
    }
    const double f_mid = LegendreSeries(coefficients, mid);
    if (f_mid == 0.0) {
      lo = mid;
      hi = mid;
      break;
    }
    if ((f_mid < 0.0) == (f_lo < 0.0)) {
      lo = mid;
      f_lo = f_mid;
    } else {
      hi = mid;
    }
  }
  zero = 0.5 * (lo + hi);
  return true;
}

}  // namespace internal_kernels_quadrature_interval_rules

/**
 * @brief The closed Newton–Cotes rule of @f$n@f$ points on @f$[-1, 1]@f$
 *   (see the file).
 * @param[in] points @f$n@f$, 2 to kMaxNewtonCotesPoints.
 * @return The rule, or an error (see the file).
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Result<CubatureRule> MakeNewtonCotesRule(
    int points) noexcept {
  namespace internal = internal_kernels_quadrature_interval_rules;
  if (points < 2 || points > kMaxNewtonCotesPoints) {
    return Status(ErrorCode::kInvalidArgument,
                  "a closed Newton-Cotes rule has 2 to 10 points");
  }
  const auto n = static_cast<std::size_t>(points);
  std::vector<double> nodes(n);
  for (std::size_t j = 0; j < n; ++j) {
    // (2j - (n - 1)) / (n - 1): exact numerator, one rounding.
    nodes[j] = static_cast<double>((2 * static_cast<int>(j)) - (points - 1)) /
               static_cast<double>(points - 1);
  }
  std::vector<double> weights;
  if (!internal::InterpolatoryWeights(nodes, weights)) {
    return Status(ErrorCode::kInternal, "a Newton-Cotes system is singular");
  }
  internal::rules::Symmetrize(nodes, weights);
  return internal::CubatureRuleAccess::Make(
      1, points % 2 == 0 ? points - 1 : points, std::move(nodes),
      std::move(weights));
}

/**
 * @brief The Clenshaw–Curtis rule of @f$n@f$ points on @f$[-1, 1]@f$ (see
 *   the file).
 * @param[in] points @f$n@f$, 1 to kMaxClenshawCurtisPoints.
 * @return The rule, or an error (see the file).
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Result<CubatureRule> MakeClenshawCurtisRule(
    int points) noexcept {
  namespace internal = internal_kernels_quadrature_interval_rules;
  if (points < 1 || points > kMaxClenshawCurtisPoints) {
    return Status(ErrorCode::kInvalidArgument,
                  "a Clenshaw-Curtis rule has 1 to 1025 points");
  }
  if (points == 1) {
    return internal::CubatureRuleAccess::Make(1, 1, {0.0}, {2.0});
  }
  const int big_n = points - 1;
  const auto n = static_cast<std::size_t>(points);
  std::vector<double> nodes(n);
  std::vector<double> weights(n);
  for (int j = 0; j < points; ++j) {
    const auto i = static_cast<std::size_t>(j);
    nodes[i] = std::sin(std::numbers::pi * ((2.0 * j) - big_n) / (2.0 * big_n));
    double sum = 0.0;
    for (int k = 1; k <= big_n / 2; ++k) {
      const double b = (2 * k == big_n) ? 1.0 : 2.0;
      // cos(2 k j pi / N) with the argument reduced exactly modulo 2 pi.
      const int r = static_cast<int>((std::int64_t{2} * k * j) %
                                     (std::int64_t{2} * big_n));
      sum += b / ((4.0 * k * k) - 1.0) * std::cos(std::numbers::pi * r / big_n);
    }
    const double c = (j == 0 || j == big_n) ? 1.0 : 2.0;
    weights[i] = c / big_n * (1.0 - sum);
  }
  internal::rules::Symmetrize(nodes, weights);
  return internal::CubatureRuleAccess::Make(
      1, points % 2 == 0 ? points - 1 : points, std::move(nodes),
      std::move(weights));
}

/**
 * @brief The Gauss–Kronrod pair of @f$n@f$ Gauss points on @f$[-1, 1]@f$
 *   (see the file).
 * @param[in] gauss_points @f$n@f$, 1 to kMaxKronrodGaussPoints.
 * @return The pair, or an error (see the file).
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Result<GaussKronrodPair> MakeGaussKronrodPair(
    int gauss_points) noexcept {
  namespace internal = internal_kernels_quadrature_interval_rules;
  if (gauss_points < 1 || gauss_points > kMaxKronrodGaussPoints) {
    return Status(ErrorCode::kInvalidArgument,
                  "a Gauss-Kronrod pair has 1 to 20 Gauss points");
  }
  const int n = gauss_points;
  Result<CubatureRule> gauss = MakeGaussJacobiRule(n, 0.0, 0.0);
  std::vector<double> stieltjes;
  if (!gauss.ok() || !internal::Stieltjes(n, stieltjes)) {
    return Status(ErrorCode::kInternal, "a Stieltjes system is singular");
  }
  const std::size_t size = (2 * static_cast<std::size_t>(n)) + 1;
  std::vector<double> nodes(size);
  for (int j = 0; j <= n; ++j) {
    const double lo = j == 0 ? -1.0 : gauss->node(j - 1, 0);
    const double hi = j == n ? 1.0 : gauss->node(j, 0);
    double zero = 0.0;
    if (!internal::Bisect(stieltjes, lo, hi, zero)) {
      return Status(ErrorCode::kInternal, "a Kronrod node is not bracketed");
    }
    nodes[2 * static_cast<std::size_t>(j)] = zero;
    if (j < n) {
      nodes[(2 * static_cast<std::size_t>(j)) + 1] = hi;
    }
  }
  std::vector<double> weights;
  if (!internal::InterpolatoryWeights(nodes, weights)) {
    return Status(ErrorCode::kInternal, "a Kronrod system is singular");
  }
  internal::rules::Symmetrize(nodes, weights);
  std::vector<double> gauss_nodes(static_cast<std::size_t>(n));
  std::vector<double> gauss_weights(static_cast<std::size_t>(n));
  for (int j = 0; j < n; ++j) {
    const auto i = static_cast<std::size_t>(j);
    gauss_nodes[i] = nodes[(2 * i) + 1];
    gauss_weights[i] = gauss->weight(j);
  }
  return GaussKronrodPair{
      internal::CubatureRuleAccess::Make(1,
                                         n % 2 == 0 ? (3 * n) + 1 : (3 * n) + 2,
                                         std::move(nodes), std::move(weights)),
      internal::CubatureRuleAccess::Make(1, (2 * n) - 1, std::move(gauss_nodes),
                                         std::move(gauss_weights))};
}

}  // namespace imce

#endif  // IMCE_KERNELS_QUADRATURE_INTERVAL_RULES_H_
