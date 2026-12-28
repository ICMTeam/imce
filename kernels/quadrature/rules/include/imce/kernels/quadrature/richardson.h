// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Richardson extrapolation over levels and Romberg integration
 *   (multilevel trapezoidal sums with Richardson extrapolation).
 *
 * Richardson extrapolation: values @f$A_0, \dots, A_L@f$ of an
 * approximation at step sizes @f$h_l = h_0 / r^l@f$ (ratio @f$r > 1@f$)
 * whose error expands as @f$A(h) = A + c_1 h^{p_1} + c_2 h^{p_2} + \dots@f$
 * with @f$p_k = p + (k - 1) q@f$ are combined by the Neville tableau
 * @f$T_{l,0} = A_l@f$,
 * @f$T_{l,k} = T_{l,k-1} + (T_{l,k-1} - T_{l-1,k-1}) / (r^{p_k} - 1)@f$;
 * @f$T_{L,L}@f$ removes the first @f$L@f$ error terms exactly (in exact
 * arithmetic). The denominators are formed as
 * @f$\operatorname{expm1}(p_k \log r)@f$, accurate also for small
 * @f$p_k@f$. The error estimate is @f$|T_{L,L} - T_{L-1,L-1}|@f$.
 *
 * Romberg integration over @f$[a, b]@f$ with @f$L@f$ levels: the
 * trapezoidal sums @f$A_l@f$ of @f$2^l@f$ cells, @f$l = 0, \dots, L@f$,
 * each reusing the values of the previous level (@f$2^L + 1@f$ integrand
 * calls in all), extrapolated with @f$r = 2@f$, @f$p = q = 2@f$ (the
 * Euler–Maclaurin expansion of the trapezoidal rule). @f$T_{L,L}@f$
 * integrates every polynomial of degree at most @f$2L + 1@f$ exactly.
 *
 * Arguments are checked first (a refused call changes and charges nothing).
 * Host only; RichardsonExtrapolate() and IntegrateRomberg() are `noexcept`
 * (an integrand that throws ends the program).
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_QUADRATURE_RICHARDSON_H_
#define IMCE_KERNELS_QUADRATURE_RICHARDSON_H_

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "imce/foundation/core/status.h"
#include "imce/kernels/quadrature/integrate.h"

namespace imce {

/// The largest number of levels of a Richardson tableau (values minus one)
/// and of a Romberg integration.
/// @ingroup imce_kernels
inline constexpr int kMaxRichardsonLevels = 30;

/**
 * @brief The outcome of an extrapolation.
 * @ingroup imce_kernels
 */
struct ExtrapolationResult {
  double value = 0.0;           ///< @f$T_{L,L}@f$.
  double error_estimate = 0.0;  ///< @f$|T_{L,L} - T_{L-1,L-1}|@f$.
};

namespace internal_kernels_quadrature_richardson {

/**
 * @brief The tableau of finite values, without checks.
 * @param[in] values The @f$A_l@f$, at least two.
 * @param[in] ratio @f$r@f$.
 * @param[in] order @f$p@f$.
 * @param[in] step @f$q@f$.
 * @return The value and estimate; NaN if an entry is not finite.
 */
[[nodiscard]] inline ExtrapolationResult Tableau(std::span<const double> values,
                                                 double ratio, double order,
                                                 double step) noexcept {
  const std::size_t n = values.size();
  std::vector<double> row(values.begin(), values.end());
  double previous_diagonal = values[0];
  double diagonal = values[0];
  // Column k overwrites row[l] for l >= k from the bottom up.
  for (std::size_t k = 1; k < n; ++k) {
    // r^p - 1 as expm1(p log r): no cancellation for a small p or an r
    // near 1 (r - 1 is exact for r in (1, 2]); it overflows to infinity
    // only where the correction is negligible.
    const double factor =
        std::expm1((order + (static_cast<double>(k - 1) * step)) *
                   std::log1p(ratio - 1.0));
    for (std::size_t l = n - 1; l >= k; --l) {
      row[l] += (row[l] - row[l - 1]) / factor;
    }
    previous_diagonal = diagonal;
    diagonal = row[k];
  }
  return {diagonal, std::fabs(diagonal - previous_diagonal)};
}

}  // namespace internal_kernels_quadrature_richardson

/**
 * @brief Richardson extrapolation of `values` (see the file).
 * @param[in] values @f$A_0, \dots, A_L@f$, @f$2 \le L + 1 \le@f$
 *   kMaxRichardsonLevels + 1, finite, coarse to fine.
 * @param[in] ratio @f$r@f$, in @f$(1, 2^{10}]@f$.
 * @param[in] order @f$p@f$, in @f$[2^{-500}, 64]@f$.
 * @param[in] step @f$q@f$, in @f$[2^{-500}, 64]@f$.
 * @param[out] result @f$T_{L,L}@f$ and the estimate; changed only on
 *   success.
 * @return OK; kShape for fewer than two or more than
 *   kMaxRichardsonLevels + 1 values; kInvalidArgument for a parameter
 *   outside its range or not finite; kNumerical for a value or tableau
 *   entry that is not finite.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status RichardsonExtrapolate(
    std::span<const double> values, double ratio, double order, double step,
    ExtrapolationResult& result) noexcept {
  if (values.size() < 2 ||
      values.size() > static_cast<std::size_t>(kMaxRichardsonLevels) + 1) {
    return Status(ErrorCode::kShape, "an extrapolation takes 2 to 31 values");
  }
  // In (lo, hi]; false for NaN.
  const auto within = [](double x, double lo, double hi) {
    return x > lo && x <= hi;
  };
  // The orders are positive numbers of the numeric domain.
  const auto order_in = [](double x) { return x >= 0x1p-500 && x <= 64.0; };
  if (!within(ratio, 1.0, 0x1p10) || !order_in(order) || !order_in(step)) {
    return Status(ErrorCode::kInvalidArgument,
                  "an extrapolation has a ratio in (1, 1024] and orders in "
                  "[2^-500, 64]");
  }
  for (const double v : values) {
    if (!std::isfinite(v)) {
      return Status(ErrorCode::kNumerical, "a value is not finite");
    }
  }
  const ExtrapolationResult r = internal_kernels_quadrature_richardson::Tableau(
      values, ratio, order, step);
  if (!std::isfinite(r.value) || !std::isfinite(r.error_estimate)) {
    return Status(ErrorCode::kNumerical, "a tableau entry is not finite");
  }
  result = r;
  return Status::Ok();
}

/**
 * @brief Romberg integration of `f` over @f$[a, b]@f$ with `levels` levels
 *   (see the file).
 *
 * Charges one integral and one evaluation per integrand call
 * (@f$2^L + 1@f$ on success), and on failure one failed integral.
 * @param[in] f The integrand.
 * @param[in] lower @f$a@f$, zero or of magnitude in
 *   @f$[2^{-500}, 2^{500}]@f$.
 * @param[in] upper @f$b > a@f$, likewise.
 * @param[in] levels @f$L@f$, 1 to kMaxRichardsonLevels.
 * @param[out] result @f$T_{L,L}@f$ and its estimate; changed only on
 *   success.
 * @param[in,out] work The counts.
 * @return OK; kInvalidArgument for ends outside the domain or not finite,
 *   @f$b \le a@f$, or @f$L@f$ outside its range; kNumerical for an
 *   integrand value or a sum that is not finite.
 * @ingroup imce_kernels
 */
template <Integrand F>
[[nodiscard]] Status IntegrateRomberg(F&& f, double lower, double upper,
                                      int levels, ExtrapolationResult& result,
                                      QuadratureWork& work) noexcept {
  const auto in_domain = [](double x) {
    const double m = std::fabs(x);
    return m == 0.0 || (m >= 0x1p-500 && m <= 0x1p500);
  };
  if (!in_domain(lower) || !in_domain(upper) || !(lower < upper) ||
      levels < 1 || levels > kMaxRichardsonLevels) {
    return Status(ErrorCode::kInvalidArgument,
                  "Romberg integration takes ends of the domain, a < b, and "
                  "1 to 30 levels");
  }
  ++work.integrals;
  const auto fail = [&work]() {
    ++work.failed_integrals;
    return Status(ErrorCode::kNumerical, "a value or sum is not finite");
  };
  const auto call = [&f, &work](double x, double& value) {
    ++work.integrand_evaluations;
    value = f(x);
    return std::isfinite(value);
  };
  const double width = upper - lower;
  std::vector<double> sums(static_cast<std::size_t>(levels) + 1);
  double fa = 0.0;
  double fb = 0.0;
  if (!call(lower, fa) || !call(upper, fb)) {
    return fail();
  }
  double sum = 0.5 * (fa + fb);  // Sum of the values with end weights 1/2.
  sums[0] = width * sum;
  for (int l = 1; l <= levels; ++l) {
    // New midpoints (2k + 1) / 2^l of the cells of the previous level.
    const double cells = std::ldexp(1.0, l);
    const std::int64_t count = std::int64_t{1} << (l - 1);
    for (std::int64_t k = 0; k < count; ++k) {
      const double x =
          lower + (width * (static_cast<double>((2 * k) + 1) / cells));
      double value = 0.0;
      if (!call(x, value)) {
        return fail();
      }
      sum += value;
    }
    sums[static_cast<std::size_t>(l)] = width * sum / cells;
    if (!std::isfinite(sums[static_cast<std::size_t>(l)])) {
      return fail();
    }
  }
  const ExtrapolationResult r =
      internal_kernels_quadrature_richardson::Tableau(sums, 2.0, 2.0, 2.0);
  if (!std::isfinite(r.value) || !std::isfinite(r.error_estimate)) {
    return fail();
  }
  result = r;
  return Status::Ok();
}

}  // namespace imce

#endif  // IMCE_KERNELS_QUADRATURE_RICHARDSON_H_
