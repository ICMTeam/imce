// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Gauss rules of classical weight functions: Gauss–Jacobi (with
 *   Gauss–Legendre and Gauss–Chebyshev as special cases), Gauss–Hermite,
 *   Gauss–Laguerre, and the Gauss–Lobatto and Gauss–Radau rules of the
 *   Legendre weight.
 *
 * Gauss rule of @f$n@f$ points for a weight @f$\omega@f$: the nodes are the
 * zeros of the degree-@f$n@f$ orthogonal polynomial of @f$\omega@f$, the
 * weights the Christoffel numbers, degree @f$2n - 1@f$.
 *
 * - Jacobi: @f$\omega(t) = (1 - t)^\alpha (1 + t)^\beta@f$ on
 *   @f$[-1, 1]@f$, @f$-1 < \alpha, \beta \le 50@f$ (@f$\alpha = \beta = 0@f$
 *   Legendre, @f$-\tfrac12@f$ Chebyshev of the first kind).
 * - Hermite: @f$\omega(t) = e^{-t^2}@f$ on @f$\mathbb{R}@f$.
 * - Laguerre: @f$\omega(t) = t^\alpha e^{-t}@f$ on @f$(0, \infty)@f$,
 *   @f$-1 < \alpha \le 50@f$.
 * - Lobatto (@f$n \ge 2@f$): nodes @f$\pm 1@f$ and the zeros of
 *   @f$P_{n-1}'@f$, weights @f$2 / (n (n - 1) P_{n-1}(t_j)^2)@f$, degree
 *   @f$2n - 3@f$.
 * - Radau: the node @f$-1@f$ (or @f$+1@f$) and the zeros of
 *   @f$(P_{n-1}(t) + P_n(t)) / (1 + t)@f$, which are the nodes
 *   @f$t_j@f$ of the Gauss–Jacobi rule of @f$n - 1@f$ points with
 *   @f$\alpha = 0@f$, @f$\beta = 1@f$ and weights @f$\lambda_j@f$;
 *   weights @f$2 / n^2@f$ at the end and @f$\lambda_j / (1 + t_j)@f$
 *   elsewhere, degree @f$2n - 2@f$ (mirrored for @f$+1@f$).
 *
 * Computation (Golub and Welsch, Math. Comp. 23, 1969): the orthonormal
 * polynomials satisfy @f$t p_k = b_{k+1} p_{k+1} + a_k p_k + b_k p_{k-1}@f$;
 * the eigenvalues of the symmetric tridiagonal matrix of the @f$a_k@f$ and
 * @f$b_k@f$ (implicit QL) are the nodes. Each node is then polished by
 * Newton's method on @f$p_n@f$ evaluated by the recurrence, and its weight
 * is @f$1 / \sum_{k<n} p_k(t_j)^2 = \mu_0 / \sum_{k<n}
 * \tilde p_k(t_j)^2@f$ with @f$p_0 = \mu_0^{-1/2}@f$,
 * @f$\tilde p_k = \sqrt{\mu_0}\,p_k@f$, @f$\mu_0 = \int \omega@f$. The
 * coefficients: Jacobi @f$a_0 = (\beta - \alpha) / (\alpha + \beta + 2)@f$,
 * @f$a_k = (\beta^2 - \alpha^2) / (s (s + 2))@f$ with
 * @f$s = 2k + \alpha + \beta@f$,
 * @f$b_1^2 = 4 (1 + \alpha)(1 + \beta) / ((2 + \alpha + \beta)^2
 * (3 + \alpha + \beta))@f$,
 * @f$b_k^2 = 4 k (k + \alpha)(k + \beta)(k + \alpha + \beta) /
 * (s^2 (s + 1)(s - 1))@f$,
 * @f$\mu_0 = 2^{\alpha + \beta + 1} \Gamma(\alpha + 1) \Gamma(\beta + 1) /
 * \Gamma(\alpha + \beta + 2)@f$; Hermite @f$a_k = 0@f$,
 * @f$b_k^2 = k / 2@f$, @f$\mu_0 = \sqrt\pi@f$; Laguerre
 * @f$a_k = 2k + \alpha + 1@f$, @f$b_k^2 = k (k + \alpha)@f$,
 * @f$\mu_0 = \Gamma(\alpha + 1)@f$. The rules of a symmetric weight
 * (Hermite, Jacobi with @f$\alpha = \beta@f$, Lobatto) are made exactly
 * symmetric. Building a rule takes @f$O(n^2)@f$ operations; it is set-up
 * work outside the counts of QuadratureWork.
 *
 * Every factory takes @f$1 \le n \le@f$ kMaxGaussPoints (Lobatto
 * @f$n \ge 2@f$) and refuses another number of points or a parameter
 * outside its range (or not finite, or nonzero of magnitude below
 * @f$2^{-500}@f$) with kInvalidArgument. The Jacobi coefficients are
 * formed from @f$1 + \alpha@f$ and @f$1 + \beta@f$ (for example
 * @f$\alpha + \beta + 2 = (1 + \alpha) + (1 + \beta)@f$), so parameters
 * near @f$-1@f$ keep their relative accuracy, and the numerators
 * @f$\beta - \alpha@f$ and @f$\beta + \alpha@f$ from the parameters. A
 * polished node is limited to the open interval: to
 * @f$[-1 + 2^{-53}, 1 - 2^{-53}]@f$ for Jacobi and @f$[2^{-500}, \infty)@f$
 * for Laguerre (a zero within rounding of an end takes the nearest double
 * inside). kInternal
 * reports an eigenvalue iteration that did not converge or nodes that are
 * not strictly increasing (not seen for any allowed input; it would be a
 * defect).
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_QUADRATURE_GAUSS_RULES_H_
#define IMCE_KERNELS_QUADRATURE_GAUSS_RULES_H_

#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/kernels/quadrature/cubature_rule.h"
#include "imce/kernels/quadrature/rules_internal.h"

namespace imce {

/// The largest number of points of a Gauss rule of gauss_rules.h.
/// @ingroup imce_kernels
inline constexpr int kMaxGaussPoints = 100;

/// The largest Jacobi or Laguerre parameter @f$\alpha, \beta@f$.
/// @ingroup imce_kernels
inline constexpr double kMaxGaussParameter = 50.0;

/// The end of @f$[-1, 1]@f$ that a Gauss–Radau rule includes.
/// @ingroup imce_kernels
enum class RadauEnd : unsigned char {
  kLeft,   ///< The node @f$-1@f$.
  kRight,  ///< The node @f$+1@f$.
};

namespace internal_kernels_quadrature_gauss_rules {

using internal_kernels_quadrature_cubature_rule::CubatureRuleAccess;

/// Newton steps allowed per node after the eigenvalue iteration.
inline constexpr int kNewtonSteps = 4;

/// The recurrence of the orthonormal polynomials: @f$a_0..a_{n-1}@f$,
/// @f$b_1..b_n@f$ (`b[k]`, `b[0]` unused) and @f$\mu_0@f$.
struct Recurrence {
  std::vector<double> a;  ///< Diagonal coefficients.
  std::vector<double> b;  ///< Off-diagonal coefficients, index 1 to n.
  double mu0 = 0.0;       ///< The integral of the weight.
  double lower = -std::numeric_limits<double>::infinity();  ///< Left end.
  double upper = std::numeric_limits<double>::infinity();   ///< Right end.
};

/// @f$\tilde p_n(t)@f$, @f$\tilde p_n'(t)@f$ and
/// @f$\sum_{k<n} \tilde p_k(t)^2@f$ for @f$\tilde p_k = \sqrt{\mu_0}\,p_k@f$
/// (@f$\tilde p_0 = 1@f$).
struct Orthonormal {
  double value;       ///< @f$\tilde p_n(t)@f$.
  double derivative;  ///< @f$\tilde p_n'(t)@f$.
  double squares;     ///< @f$\sum_{k<n} \tilde p_k(t)^2@f$.
};

/**
 * @brief Evaluates the orthonormal polynomials at `t`.
 * @param[in] r The recurrence.
 * @param[in] t The argument.
 * @return The values.
 */
[[nodiscard]] inline Orthonormal Evaluate(const Recurrence& r,
                                          double t) noexcept {
  const std::size_t n = r.a.size();
  double previous = 0.0;
  double value = 1.0;
  double previous_derivative = 0.0;
  double derivative = 0.0;
  double squares = 0.0;
  for (std::size_t k = 0; k < n; ++k) {
    squares += value * value;
    const double back = k == 0 ? 0.0 : r.b[k];
    const double next =
        (((t - r.a[k]) * value) - (back * previous)) / r.b[k + 1];
    const double next_derivative =
        (((t - r.a[k]) * derivative) + value - (back * previous_derivative)) /
        r.b[k + 1];
    previous = value;
    value = next;
    previous_derivative = derivative;
    derivative = next_derivative;
  }
  return {value, derivative, squares};
}

/**
 * @brief The Gauss rule of a recurrence of @f$n@f$ points.
 * @param[in] r The recurrence.
 * @param[in] symmetric Whether the weight is even (the rule is then made
 *   exactly symmetric).
 * @param[out] nodes The nodes, increasing.
 * @param[out] weights The weights.
 * @return Whether the eigenvalues converged and the nodes increase.
 */
[[nodiscard]] inline bool GaussFromRecurrence(
    const Recurrence& r, bool symmetric, std::vector<double>& nodes,
    std::vector<double>& weights) noexcept {
  const std::size_t n = r.a.size();
  nodes = r.a;
  std::vector<double> off(n, 0.0);
  for (std::size_t k = 0; k + 1 < n; ++k) {
    off[k] = r.b[k + 1];
  }
  if (!internal_kernels_quadrature_rules_internal::TridiagonalEigenvalues(
          nodes, std::move(off))) {
    return false;
  }
  weights.assign(n, 0.0);
  for (std::size_t j = 0; j < n; ++j) {
    double t = nodes[j];
    for (int step = 0; step < kNewtonSteps; ++step) {
      const Orthonormal p = Evaluate(r, t);
      const double delta = p.value / p.derivative;
      // A step larger than the gap to a neighbour would leave the zero
      // the eigenvalue found; keep the eigenvalue then.
      const double gap =
          0.25 * std::fmin(j > 0 ? nodes[j] - nodes[j - 1] : INFINITY,
                           j + 1 < n ? nodes[j + 1] - nodes[j] : INFINITY);
      if (!std::isfinite(delta) || std::fabs(delta) > gap) {
        break;
      }
      t -= delta;
      if (std::fabs(delta) <= 4.0 * 0x1p-53 * std::fmax(1.0, std::fabs(t))) {
        break;
      }
    }
    // A zero within rounding of an end can land on or just outside it; the
    // zeros lie strictly inside, so the nearest double inside is nearer.
    t = std::fmin(std::fmax(t, r.lower), r.upper);
    nodes[j] = t;
    weights[j] = r.mu0 / Evaluate(r, t).squares;
  }
  if (symmetric) {
    internal_kernels_quadrature_rules_internal::Symmetrize(nodes, weights);
    // The averaged nodes are limited again, so the limits hold whatever
    // the averaging rounds to (the limits of a symmetric weight are
    // symmetric).
    for (double& t : nodes) {
      t = std::fmin(std::fmax(t, r.lower), r.upper);
    }
  }
  for (std::size_t j = 0; j + 1 < n; ++j) {
    if (!(nodes[j] < nodes[j + 1])) {
      return false;
    }
  }
  for (std::size_t j = 0; j < n; ++j) {
    if (!std::isfinite(weights[j]) || weights[j] <= 0.0) {
      return false;
    }
  }
  return true;
}

/**
 * @brief The Jacobi recurrence of @f$n@f$ points.
 * @param[in] n The number of points.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] beta @f$\beta@f$.
 * @return The recurrence.
 */
[[nodiscard]] inline Recurrence JacobiRecurrence(int n, double alpha,
                                                 double beta) noexcept {
  Recurrence r;
  r.a.assign(static_cast<std::size_t>(n), 0.0);
  r.b.assign(static_cast<std::size_t>(n) + 1, 0.0);
  // Near alpha = beta = -1 the sum alpha + beta + 2 cancels; form every
  // shifted quantity from 1 + alpha and 1 + beta (exact for alpha, beta in
  // (-1, -1/2]) so each factor keeps its relative accuracy. The numerators
  // beta - alpha and beta + alpha are formed from the parameters, which
  // keeps a small difference or sum of them.
  const double a1 = 1.0 + alpha;
  const double b1 = 1.0 + beta;
  const double c = a1 + b1;  // alpha + beta + 2
  r.a[0] = (beta - alpha) / c;
  for (int k = 1; k < n; ++k) {
    const double s = (2.0 * (k - 1)) + c;  // 2k + alpha + beta
    r.a[static_cast<std::size_t>(k)] =
        (beta - alpha) * (beta + alpha) / (s * (s + 2.0));
  }
  r.b[1] = std::sqrt(4.0 * a1 * b1 / (c * c * (c + 1.0)));
  for (int k = 2; k <= n; ++k) {
    const double kk = k;
    const double s = (2.0 * (kk - 1.0)) + c;
    r.b[static_cast<std::size_t>(k)] =
        std::sqrt(4.0 * kk * ((kk - 1.0) + a1) * ((kk - 1.0) + b1) *
                  ((kk - 2.0) + c) / (s * s * (s + 1.0) * (s - 1.0)));
  }
  r.mu0 =
      std::exp2(c - 1.0) * std::tgamma(a1) * std::tgamma(b1) / std::tgamma(c);
  r.lower = std::nextafter(-1.0, 0.0);  // The open interval (-1, 1).
  r.upper = std::nextafter(1.0, 0.0);
  return r;
}

/**
 * @brief Checks a number of points and a Jacobi or Laguerre parameter.
 * @param[in] points The number of points.
 * @param[in] least The least number of points.
 * @param[in] parameter The parameter.
 * @return Whether both are in range.
 */
[[nodiscard]] inline bool InRange(int points, int least,
                                  double parameter) noexcept {
  // The numeric domain: a nonzero parameter has magnitude at least 2^-500.
  return points >= least && points <= kMaxGaussPoints && parameter > -1.0 &&
         parameter <= kMaxGaussParameter &&
         (parameter == 0.0 || std::fabs(parameter) >= 0x1p-500);
}

/**
 * @brief Wraps nodes and weights as a one-dimensional rule.
 * @param[in] degree The degree.
 * @param[in] nodes The nodes.
 * @param[in] weights The weights.
 * @return The rule.
 */
[[nodiscard]] inline CubatureRule Wrap(int degree, std::vector<double> nodes,
                                       std::vector<double> weights) noexcept {
  return CubatureRuleAccess::Make(1, degree, std::move(nodes),
                                  std::move(weights));
}

/**
 * @brief The Legendre value @f$P_m(t)@f$ by the recurrence.
 * @param[in] m The degree, at least 0.
 * @param[in] t The argument.
 * @return The value.
 */
[[nodiscard]] inline double Legendre(int m, double t) noexcept {
  std::vector<double> values;
  internal_kernels_quadrature_rules_internal::LegendreValues(t, m, values);
  return values[static_cast<std::size_t>(m)];
}

}  // namespace internal_kernels_quadrature_gauss_rules

/**
 * @brief The Gauss–Jacobi rule of @f$n@f$ points on @f$[-1, 1]@f$ for
 *   @f$\omega(t) = (1 - t)^\alpha (1 + t)^\beta@f$, degree @f$2n - 1@f$.
 * @param[in] points @f$n@f$, 1 to kMaxGaussPoints.
 * @param[in] alpha @f$\alpha@f$, in @f$(-1,@f$ kMaxGaussParameter].
 * @param[in] beta @f$\beta@f$, in @f$(-1,@f$ kMaxGaussParameter].
 * @return The rule, or an error (see the file).
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Result<CubatureRule> MakeGaussJacobiRule(
    int points, double alpha, double beta) noexcept {
  namespace internal = internal_kernels_quadrature_gauss_rules;
  if (!internal::InRange(points, 1, alpha) ||
      !internal::InRange(points, 1, beta)) {
    return Status(ErrorCode::kInvalidArgument,
                  "a Gauss-Jacobi rule has 1 to 100 points and parameters in "
                  "(-1, 50]");
  }
  std::vector<double> nodes;
  std::vector<double> weights;
  if (!internal::GaussFromRecurrence(
          internal::JacobiRecurrence(points, alpha, beta), alpha == beta, nodes,
          weights)) {
    return Status(ErrorCode::kInternal, "a Gauss-Jacobi rule did not settle");
  }
  return internal::Wrap((2 * points) - 1, std::move(nodes), std::move(weights));
}

/**
 * @brief The Gauss–Hermite rule of @f$n@f$ points for
 *   @f$\omega(t) = e^{-t^2}@f$ on @f$\mathbb{R}@f$, degree @f$2n - 1@f$.
 * @param[in] points @f$n@f$, 1 to kMaxGaussPoints.
 * @return The rule, or an error (see the file).
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Result<CubatureRule> MakeGaussHermiteRule(
    int points) noexcept {
  namespace internal = internal_kernels_quadrature_gauss_rules;
  if (!internal::InRange(points, 1, 0.0)) {
    return Status(ErrorCode::kInvalidArgument,
                  "a Gauss-Hermite rule has 1 to 100 points");
  }
  internal::Recurrence r;
  r.a.assign(static_cast<std::size_t>(points), 0.0);
  r.b.assign(static_cast<std::size_t>(points) + 1, 0.0);
  for (int k = 1; k <= points; ++k) {
    r.b[static_cast<std::size_t>(k)] = std::sqrt(0.5 * k);
  }
  r.mu0 = std::sqrt(std::numbers::pi);
  std::vector<double> nodes;
  std::vector<double> weights;
  if (!internal::GaussFromRecurrence(r, true, nodes, weights)) {
    return Status(ErrorCode::kInternal, "a Gauss-Hermite rule did not settle");
  }
  return internal::Wrap((2 * points) - 1, std::move(nodes), std::move(weights));
}

/**
 * @brief The Gauss–Laguerre rule of @f$n@f$ points for
 *   @f$\omega(t) = t^\alpha e^{-t}@f$ on @f$(0, \infty)@f$, degree
 *   @f$2n - 1@f$.
 * @param[in] points @f$n@f$, 1 to kMaxGaussPoints.
 * @param[in] alpha @f$\alpha@f$, in @f$(-1,@f$ kMaxGaussParameter].
 * @return The rule, or an error (see the file).
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Result<CubatureRule> MakeGaussLaguerreRule(
    int points, double alpha) noexcept {
  namespace internal = internal_kernels_quadrature_gauss_rules;
  if (!internal::InRange(points, 1, alpha)) {
    return Status(ErrorCode::kInvalidArgument,
                  "a Gauss-Laguerre rule has 1 to 100 points and a parameter "
                  "in (-1, 50]");
  }
  internal::Recurrence r;
  r.a.assign(static_cast<std::size_t>(points), 0.0);
  r.b.assign(static_cast<std::size_t>(points) + 1, 0.0);
  for (int k = 0; k < points; ++k) {
    r.a[static_cast<std::size_t>(k)] = (2.0 * k) + (1.0 + alpha);
  }
  for (int k = 1; k <= points; ++k) {
    r.b[static_cast<std::size_t>(k)] =
        std::sqrt(k * ((k - 1.0) + (1.0 + alpha)));
  }
  r.mu0 = std::tgamma(alpha + 1.0);
  r.lower = 0x1p-500;  // Inside (0, infinity) and the numeric domain.
  std::vector<double> nodes;
  std::vector<double> weights;
  if (!internal::GaussFromRecurrence(r, false, nodes, weights)) {
    return Status(ErrorCode::kInternal, "a Gauss-Laguerre rule did not settle");
  }
  return internal::Wrap((2 * points) - 1, std::move(nodes), std::move(weights));
}

/**
 * @brief The Gauss–Lobatto rule of @f$n@f$ points on @f$[-1, 1]@f$
 *   (Legendre weight), degree @f$2n - 3@f$; the interior nodes are those
 *   of the Gauss–Jacobi rule of @f$n - 2@f$ points with
 *   @f$\alpha = \beta = 1@f$.
 * @param[in] points @f$n@f$, 2 to kMaxGaussPoints.
 * @return The rule, or an error (see the file).
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Result<CubatureRule> MakeGaussLobattoRule(
    int points) noexcept {
  namespace internal = internal_kernels_quadrature_gauss_rules;
  if (!internal::InRange(points, 2, 0.0)) {
    return Status(ErrorCode::kInvalidArgument,
                  "a Gauss-Lobatto rule has 2 to 100 points");
  }
  const auto n = static_cast<std::size_t>(points);
  std::vector<double> nodes(n);
  std::vector<double> weights(n);
  nodes[0] = -1.0;
  nodes[n - 1] = 1.0;
  if (points > 2) {
    Result<CubatureRule> interior = MakeGaussJacobiRule(points - 2, 1.0, 1.0);
    if (!interior.ok()) {
      return interior.status();
    }
    for (index_t j = 0; j < interior->points(); ++j) {
      nodes[static_cast<std::size_t>(j) + 1] = interior->node(j, 0);
    }
  }
  const double scale = 2.0 / (static_cast<double>(points) * (points - 1));
  for (std::size_t j = 0; j < n; ++j) {
    const double p = internal::Legendre(points - 1, nodes[j]);
    weights[j] = scale / (p * p);
  }
  internal_kernels_quadrature_rules_internal::Symmetrize(nodes, weights);
  return internal::Wrap((2 * points) - 3, std::move(nodes), std::move(weights));
}

/**
 * @brief The Gauss–Radau rule of @f$n@f$ points on @f$[-1, 1]@f$
 *   (Legendre weight) with the node at `end`, degree @f$2n - 2@f$; for the
 *   left end the other nodes are those of the Gauss–Jacobi rule of
 *   @f$n - 1@f$ points with @f$\alpha = 0@f$, @f$\beta = 1@f$; the right
 *   rule is the left one mirrored exactly.
 * @param[in] points @f$n@f$, 1 to kMaxGaussPoints.
 * @param[in] end The end included.
 * @return The rule, or an error (see the file).
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Result<CubatureRule> MakeGaussRadauRule(
    int points, RadauEnd end) noexcept {
  namespace internal = internal_kernels_quadrature_gauss_rules;
  if (!internal::InRange(points, 1, 0.0)) {
    return Status(ErrorCode::kInvalidArgument,
                  "a Gauss-Radau rule has 1 to 100 points");
  }
  const auto n = static_cast<std::size_t>(points);
  std::vector<double> nodes(n);
  std::vector<double> weights(n);
  const double nn = static_cast<double>(points) * points;
  nodes[0] = -1.0;
  weights[0] = 2.0 / nn;
  if (points > 1) {
    Result<CubatureRule> interior = MakeGaussJacobiRule(points - 1, 0.0, 1.0);
    if (!interior.ok()) {
      return interior.status();
    }
    // f = (1 + t) g with g of degree at most 2n - 3 is integrated by the
    // Gauss-Jacobi rule, so w_j (1 + t_j) is its weight; divided by 1 + t_j
    // (near 2 where the weights are largest), not formed from 1 - t_j.
    for (std::size_t j = 1; j < n; ++j) {
      const auto i = static_cast<index_t>(j) - 1;
      const double t = interior->node(i, 0);
      nodes[j] = t;
      weights[j] = interior->weight(i) / (1.0 + t);
    }
  }
  if (end == RadauEnd::kRight) {
    std::vector<double> mirrored_nodes(n);
    std::vector<double> mirrored_weights(n);
    for (std::size_t j = 0; j < n; ++j) {
      mirrored_nodes[j] = -nodes[n - 1 - j];
      mirrored_weights[j] = weights[n - 1 - j];
    }
    nodes = std::move(mirrored_nodes);
    weights = std::move(mirrored_weights);
  }
  return internal::Wrap((2 * points) - 2, std::move(nodes), std::move(weights));
}

}  // namespace imce

#endif  // IMCE_KERNELS_QUADRATURE_GAUSS_RULES_H_
