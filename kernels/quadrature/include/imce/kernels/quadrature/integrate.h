// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Composite integration over an interval with a QuadratureRule, the
 *   periodic trapezoidal rule, and the counts of their work.
 *
 * Composite rule: @f$[a, b]@f$ is cut into @f$N@f$ cells of width
 * @f$h = (b - a) / N@f$, with ends @f$x_c = a + c h@f$ (and
 * @f$x_N = b@f$ exactly), and the rule is mapped onto each cell:
 * @f$\int_a^b f \approx \sum_{c} \tfrac{h_c}{2} \sum_j w_j
 * f(m_c + \tfrac{h_c}{2} t_j)@f$, with @f$h_c = x_{c+1} - x_c@f$ and
 * @f$m_c = x_c + \tfrac{h_c}{2}@f$. Each cell evaluates the integrand at
 * all its points, so a rule with nodes at both ends (trapezoidal,
 * Simpson) evaluates the integrand twice at interior cell ends.
 *
 * Periodic trapezoidal rule: for @f$f@f$ of period @f$b - a@f$,
 * @f$\int_a^b f \approx h \sum_{i=0}^{N-1} f(a + i h)@f$. It integrates
 * every trigonometric polynomial
 * @f$\sum_{|k| < N} c_k e^{2\pi i k (x - a) / (b - a)}@f$ exactly (in exact
 * arithmetic), and for an integrand analytic in a strip around the real
 * axis its error decreases geometrically in @f$N@f$.
 *
 * The integrand is called on the calling thread, in increasing order of
 * the points, and the sum is accumulated in that order; a value that is
 * not finite ends the integration. Host only.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_QUADRATURE_INTEGRATE_H_
#define IMCE_KERNELS_QUADRATURE_INTEGRATE_H_

#include <cmath>
#include <concepts>
#include <cstdint>
#include <type_traits>

#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/kernels/quadrature/rule.h"

namespace imce {

/**
 * @brief Raw counts of the work of kernels.quadrature; every count starts at
 *   zero and only grows.
 *
 * The counts are 64-bit and are not checked for overflow: a caller that
 * keeps one QuadratureWork across more than @f$2^{63} - 1@f$ evaluations
 * must reset or replace it before then.
 * @note Not thread-safe: one QuadratureWork is updated by one thread at a
 *   time.
 * @ingroup imce_kernels
 */
struct QuadratureWork {
  /// Calls of an integrand.
  std::int64_t integrand_evaluations = 0;
  /// Integrations started (calls that passed their checks).
  std::int64_t integrals = 0;
  /// Integrations started that failed.
  std::int64_t failed_integrals = 0;
};

/**
 * @brief An integrand: callable as `f(x)` for a `double` `x`, returning a
 *   value convertible to `double`.
 * @ingroup imce_kernels
 */
template <class F>
concept Integrand =
    std::invocable<F&, double> &&
    std::convertible_to<std::invoke_result_t<F&, double>, double>;

namespace internal_quadrature {

/**
 * @brief Checks the interval and the number of cells or points of an
 *   integration.
 * @param[in] lower The left end.
 * @param[in] upper The right end.
 * @param[in] parts The number of cells or points.
 * @return OK, kInvalidArgument for an end that is not finite, an upper end
 *   not above the lower or a length that overflows, or kShape for fewer
 *   than one part.
 */
[[nodiscard]] inline Status CheckInterval(double lower, double upper,
                                          extent_t parts) noexcept {
  if (!std::isfinite(lower) || !std::isfinite(upper)) {
    return Status(ErrorCode::kInvalidArgument, "an end is not finite");
  }
  if (!(lower < upper)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the upper end is not above the lower end");
  }
  if (parts < 1) {
    return Status(ErrorCode::kShape, "an integration needs at least one part");
  }
  if (!std::isfinite(upper - lower)) {
    return Status(ErrorCode::kInvalidArgument, "the length overflows");
  }
  return Status::Ok();
}

/**
 * @brief Evaluates the integrand and charges the call.
 * @param[in,out] f The integrand.
 * @param[in] x The point.
 * @param[out] value The value.
 * @param[in,out] work The counts.
 * @return OK, or kNumerical for a value that is not finite.
 */
template <Integrand F>
[[nodiscard]] Status Evaluate(
    F& f, double x, double& value,
    QuadratureWork& work) noexcept(std::is_nothrow_invocable_v<F&, double>) {
  ++work.integrand_evaluations;
  value = static_cast<double>(f(x));
  if (!std::isfinite(value)) {
    return Status(ErrorCode::kNumerical, "the integrand is not finite");
  }
  return Status::Ok();
}

}  // namespace internal_quadrature

/**
 * @brief Integrates `f` over @f$[a, b]@f$ = [`lower`, `upper`] with `rule`
 *   on each of `cells` cells (composite rule).
 *
 * Checks first; a call refused by its checks changes and charges nothing.
 * Otherwise it charges one integral and one integrand evaluation per call
 * (`cells` times `rule.points()` on success), and on failure also one
 * failed integral.
 * @param[in] f The integrand.
 * @param[in] lower The left end @f$a@f$.
 * @param[in] upper The right end @f$b > a@f$.
 * @param[in] cells The number of cells @f$N \ge 1@f$.
 * @param[in] rule The rule mapped onto each cell.
 * @param[out] integral The approximation; changed only on success.
 * @param[in,out] work The counts, increased as described.
 * @return OK, kInvalidArgument or kShape as for the checks of the interval
 *   (an end that is not finite, @f$b \le a@f$, a length that overflows,
 *   @f$N < 1@f$), or kNumerical for an integrand value or a sum that is not
 *   finite (the integration stops at the first such value).
 * @ingroup imce_kernels
 */
template <Integrand F>
[[nodiscard]] Status IntegrateInterval(
    F&& f, double lower, double upper, extent_t cells,
    const QuadratureRule& rule, double& integral,
    QuadratureWork& work) noexcept(std::is_nothrow_invocable_v<F&, double>) {
  if (Status checked = internal_quadrature::CheckInterval(lower, upper, cells);
      !checked.ok()) {
    return checked;
  }
  ++work.integrals;
  const double width = (upper - lower) / static_cast<double>(cells);
  double sum = 0.0;
  double left = lower;
  for (extent_t c = 0; c < cells; ++c) {
    const double right =
        c + 1 == cells ? upper : lower + (static_cast<double>(c + 1) * width);
    const double half = 0.5 * (right - left);
    const double middle = left + half;
    double cell = 0.0;
    for (int j = 0; j < rule.points(); ++j) {
      double value = 0.0;
      if (Status evaluated = internal_quadrature::Evaluate(
              f, middle + (half * rule.node(j)), value, work);
          !evaluated.ok()) {
        ++work.failed_integrals;
        return evaluated;
      }
      cell += rule.weight(j) * value;
    }
    sum += half * cell;
    left = right;
  }
  if (!std::isfinite(sum)) {
    ++work.failed_integrals;
    return Status(ErrorCode::kNumerical, "the sum is not finite");
  }
  integral = sum;
  return Status::Ok();
}

/**
 * @brief Integrates `f`, of period @f$b - a@f$, over one period
 *   [`lower`, `upper`] with the periodic trapezoidal rule of `points`
 *   points, @f$h \sum_{i=0}^{N-1} f(a + i h)@f$.
 *
 * Checks first; a call refused by its checks changes and charges nothing.
 * Otherwise it charges one integral and one integrand evaluation per call
 * (`points` on success), and on failure also one failed integral. The
 * periodicity of `f` is the caller's statement; it is not checked.
 * @param[in] f The integrand.
 * @param[in] lower The left end @f$a@f$.
 * @param[in] upper The right end @f$b > a@f$.
 * @param[in] points The number of points @f$N \ge 1@f$.
 * @param[out] integral The approximation; changed only on success.
 * @param[in,out] work The counts, increased as described.
 * @return OK, kInvalidArgument or kShape as for IntegrateInterval(), or
 *   kNumerical for an integrand value or a sum that is not finite.
 * @ingroup imce_kernels
 */
template <Integrand F>
[[nodiscard]] Status IntegratePeriodic(
    F&& f, double lower, double upper, extent_t points, double& integral,
    QuadratureWork& work) noexcept(std::is_nothrow_invocable_v<F&, double>) {
  if (Status checked = internal_quadrature::CheckInterval(lower, upper, points);
      !checked.ok()) {
    return checked;
  }
  ++work.integrals;
  const double width = (upper - lower) / static_cast<double>(points);
  double sum = 0.0;
  for (extent_t i = 0; i < points; ++i) {
    double value = 0.0;
    if (Status evaluated = internal_quadrature::Evaluate(
            f, lower + (static_cast<double>(i) * width), value, work);
        !evaluated.ok()) {
      ++work.failed_integrals;
      return evaluated;
    }
    sum += value;
  }
  sum *= width;
  if (!std::isfinite(sum)) {
    ++work.failed_integrals;
    return Status(ErrorCode::kNumerical, "the sum is not finite");
  }
  integral = sum;
  return Status::Ok();
}

}  // namespace imce

#endif  // IMCE_KERNELS_QUADRATURE_INTEGRATE_H_
