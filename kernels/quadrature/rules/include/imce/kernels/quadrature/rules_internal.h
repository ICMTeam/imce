// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Internal numerical helpers of kernels.quadrature.rules: the
 *   eigenvalues of a symmetric tridiagonal matrix, a small dense solve and
 *   Legendre polynomial values. Not a public interface.
 *
 * Written from the mathematics: the eigenvalues by the implicit QL method
 * with Wilkinson shifts (Golub and Van Loan, Matrix Computations, 8.3), the
 * solve by Gaussian elimination with partial pivoting, the Legendre values
 * by the three-term recurrence.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_QUADRATURE_RULES_INTERNAL_H_
#define IMCE_KERNELS_QUADRATURE_RULES_INTERNAL_H_

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <utility>
#include <vector>

namespace imce::internal_kernels_quadrature_rules_internal {

/// QL sweeps allowed per eigenvalue; a few suffice.
inline constexpr int kMaxSweeps = 60;

/**
 * @brief The eigenvalues, in increasing order, of the symmetric tridiagonal
 *   matrix with diagonal `diagonal` and off-diagonal `off` (entry @f$i@f$
 *   between rows @f$i@f$ and @f$i + 1@f$; the last entry is ignored).
 * @param[in,out] diagonal The diagonal; on success the eigenvalues.
 * @param[in] off The off-diagonal, as long as `diagonal`.
 * @return Whether every eigenvalue converged.
 */
[[nodiscard]] inline bool TridiagonalEigenvalues(
    std::vector<double>& diagonal, std::vector<double> off) noexcept {
  const std::size_t n = diagonal.size();
  std::vector<double>& d = diagonal;
  std::vector<double>& e = off;
  if (n == 0) {
    return true;
  }
  e[n - 1] = 0.0;
  constexpr double kEps = std::numeric_limits<double>::epsilon();
  for (std::size_t l = 0; l < n; ++l) {
    for (int sweep = 0;; ++sweep) {
      std::size_t m = l;
      while (m + 1 < n &&
             std::fabs(e[m]) > kEps * (std::fabs(d[m]) + std::fabs(d[m + 1]))) {
        ++m;
      }
      if (m == l) {
        break;
      }
      if (sweep == kMaxSweeps) {
        return false;
      }
      double g = (d[l + 1] - d[l]) / (2.0 * e[l]);
      double r = std::hypot(g, 1.0);
      g = d[m] - d[l] + (e[l] / (g + std::copysign(r, g)));
      double s = 1.0;
      double c = 1.0;
      double p = 0.0;
      bool deflated = false;
      for (std::size_t i = m; i-- > l;) {
        const double f = s * e[i];
        const double b = c * e[i];
        r = std::hypot(f, g);
        e[i + 1] = r;
        if (r == 0.0) {
          d[i + 1] -= p;
          e[m] = 0.0;
          deflated = true;
          break;
        }
        s = f / r;
        c = g / r;
        g = d[i + 1] - p;
        r = ((d[i] - g) * s) + (2.0 * c * b);
        p = s * r;
        d[i + 1] = g + p;
        g = (c * r) - b;
      }
      if (deflated) {
        continue;
      }
      d[l] -= p;
      e[l] = g;
      e[m] = 0.0;
    }
  }
  std::sort(d.begin(), d.end());
  return true;
}

/**
 * @brief Solves the @f$n \times n@f$ system @f$A x = b@f$ by Gaussian
 *   elimination with partial pivoting.
 * @param[in] matrix @f$A@f$, row after row (overwritten).
 * @param[in,out] rhs @f$b@f$; on success @f$x@f$.
 * @return Whether every pivot was nonzero and finite.
 */
[[nodiscard]] inline bool SolveDense(std::vector<double> matrix,
                                     std::vector<double>& rhs) noexcept {
  const std::size_t n = rhs.size();
  const auto at = [&matrix, n](std::size_t r, std::size_t c) -> double& {
    return matrix[(r * n) + c];
  };
  for (std::size_t c = 0; c < n; ++c) {
    std::size_t pivot = c;
    for (std::size_t r = c + 1; r < n; ++r) {
      if (std::fabs(at(r, c)) > std::fabs(at(pivot, c))) {
        pivot = r;
      }
    }
    if (!std::isfinite(at(pivot, c)) || at(pivot, c) == 0.0) {
      return false;
    }
    if (pivot != c) {
      for (std::size_t k = 0; k < n; ++k) {
        std::swap(at(c, k), at(pivot, k));
      }
      std::swap(rhs[c], rhs[pivot]);
    }
    for (std::size_t r = c + 1; r < n; ++r) {
      const double factor = at(r, c) / at(c, c);
      for (std::size_t k = c; k < n; ++k) {
        at(r, k) -= factor * at(c, k);
      }
      rhs[r] -= factor * rhs[c];
    }
  }
  for (std::size_t r = n; r-- > 0;) {
    double sum = rhs[r];
    for (std::size_t k = r + 1; k < n; ++k) {
      sum -= at(r, k) * rhs[k];
    }
    rhs[r] = sum / at(r, r);
  }
  return true;
}

/**
 * @brief The Legendre values @f$P_0(x), \dots, P_K(x)@f$.
 * @param[in] x The argument.
 * @param[in] top @f$K \ge 0@f$.
 * @param[out] values The @f$K + 1@f$ values (resized).
 */
inline void LegendreValues(double x, int top,
                           std::vector<double>& values) noexcept {
  values.assign(static_cast<std::size_t>(top) + 1, 0.0);
  values[0] = 1.0;
  if (top >= 1) {
    values[1] = x;
  }
  for (int k = 1; k < top; ++k) {
    const auto i = static_cast<std::size_t>(k);
    values[i + 1] = ((static_cast<double>((2 * k) + 1) * x * values[i]) -
                     (static_cast<double>(k) * values[i - 1])) /
                    static_cast<double>(k + 1);
  }
}

/**
 * @brief Makes a rule on a symmetric interval exactly symmetric: node
 *   @f$n - 1 - j@f$ becomes the negation of node @f$j@f$ (their mean
 *   magnitude), a middle node 0, and paired weights their mean.
 * @param[in,out] nodes The nodes, increasing.
 * @param[in,out] weights The weights.
 */
inline void Symmetrize(std::vector<double>& nodes,
                       std::vector<double>& weights) noexcept {
  const std::size_t n = nodes.size();
  for (std::size_t j = 0; j < n / 2; ++j) {
    const std::size_t k = n - 1 - j;
    const double t = 0.5 * (nodes[k] - nodes[j]);
    const double w = 0.5 * (weights[k] + weights[j]);
    nodes[j] = -t;
    nodes[k] = t;
    weights[j] = w;
    weights[k] = w;
  }
  if (n % 2 == 1) {
    nodes[n / 2] = 0.0;
  }
}

}  // namespace imce::internal_kernels_quadrature_rules_internal

#endif  // IMCE_KERNELS_QUADRATURE_RULES_INTERNAL_H_
