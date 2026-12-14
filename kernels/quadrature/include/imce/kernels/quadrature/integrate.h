// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Composite integration over an interval with a QuadratureRule, the
 *   periodic trapezoidal rule, and the counts of their work.
 *
 * Composite rule: @f$[a, b]@f$ is cut into @f$N@f$ cells of width
 * @f$h = (b - a) / N@f$, with ends @f$x_c = \min(a + c h, b)@f$ (and
 * @f$x_N = b@f$ exactly), and the rule is mapped onto each cell:
 * @f$\int_a^b f \approx \sum_{c} h_c \cdot \tfrac12 \sum_j w_j
 * f(p_{cj})@f$, with @f$h_c = x_{c+1} - x_c@f$. The point of the node
 * @f$t_j = -1@f$ is @f$x_c@f$ and that of @f$t_j = 1@f$ is @f$x_{c+1}@f$,
 * exactly; any other point is @f$m_c + \tfrac{h_c}{2} t_j@f$ with
 * @f$m_c = x_c + \tfrac{h_c}{2}@f$, limited to @f$[x_c, x_{c+1}]@f$. So
 * every point lies in @f$[a, b]@f$, the points are non-decreasing, and
 * cells share their ends exactly. Each cell evaluates the integrand at all
 * its points, so a rule with nodes at both ends (trapezoidal, Simpson)
 * evaluates the integrand twice at interior cell ends.
 *
 * The contribution of a cell is computed in scaled form: with
 * @f$2^{e}@f$ the power of two just above the largest @f$|f(p_{cj})|@f$,
 * @f$S = \sum_j w_j f(p_{cj}) 2^{-e}@f$ is summed in order, then written
 * @f$S = \kappa 2^{k}@f$ and @f$h_c = \mu 2^{g}@f$ with
 * @f$\kappa, \mu \in [\tfrac12, 1)@f$ (exactly, by std::frexp), and the
 * contribution is @f$\tfrac12 \mu \kappa@f$ scaled by
 * @f$2^{e+g+k}@f$. So a subnormal width, tiny or huge values and a sum
 * that cancels to far below its terms do not lose the contribution to an
 * intermediate underflow or overflow of the scale factors; the final
 * scaling rounds once, and only a contribution that is itself below the
 * normal range or above it is rounded or overflows there. The remaining
 * error is that of the weighted sum @f$S@f$ in floating point: about
 * @f$(n + 1) u \sum_j |w_j f(p_{cj})| 2^{-e}@f$ relative to the scale
 * (@f$u = 2^{-53}@f$, @f$n@f$ points), plus up to @f$n@f$ times
 * @f$2^{-1074}@f$ for scaled terms below the normal range (values smaller
 * than the largest of their cell by more than about @f$2^{1021}@f$); a
 * sum that cancels keeps only that absolute accuracy, as any
 * floating-point sum does.
 *
 * Periodic trapezoidal rule: for @f$f@f$ of period @f$L = b - a@f$,
 * @f$\int_a^b f \approx \tfrac{L}{N} \sum_{i=0}^{N-1} f(x_i)@f$,
 * @f$x_i = \min(a + i h, b)@f$, computed as @f$(L S) / N@f$ for the sum
 * @f$S@f$ of the values, or @f$(S / N) L@f$ when @f$L S@f$ overflows. It
 * integrates every trigonometric polynomial
 * @f$\sum_{|k| < N} c_k e^{2\pi i k (x - a) / L}@f$ exactly (in exact
 * arithmetic), and for an integrand analytic in a strip around the real
 * axis its error decreases geometrically in @f$N@f$.
 *
 * Both refuse more cells or points than
 * @f$\lfloor (b - a) / s \rfloor@f$, with @f$s@f$ the spacing of doubles
 * just below the larger of @f$|a|@f$ and @f$|b|@f$, compared as integers
 * (as MakeUniformMesh() of kernels.mesh does): the points could not be
 * distinct.
 *
 * The integrand is called on the calling thread, in non-decreasing order
 * of the points, and the sums are accumulated in that order; an integrand
 * value, a partial sum or a cell contribution that is not finite ends the
 * integration at once. The functions are `noexcept`: an integrand, or the
 * conversion of its result to `double`, that throws ends the program
 * (std::terminate), so no exception leaves them (CODING_STANDARD 3.8).
 * Host only.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_QUADRATURE_INTEGRATE_H_
#define IMCE_KERNELS_QUADRATURE_INTEGRATE_H_

#include <array>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>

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
 * @brief An integrand: an lvalue `f` callable as `f(x)` for an lvalue
 *   `double` `x`, exactly as the integration calls it, with a result
 *   convertible to `double`.
 * @ingroup imce_kernels
 */
template <class F>
concept Integrand = requires(F& f, double& x) {
  { f(x) } -> std::convertible_to<double>;
};

namespace internal_kernels_quadrature_integrate {

/**
 * @brief Checks the interval and the number of cells or points of an
 *   integration.
 * @param[in] lower The left end.
 * @param[in] upper The right end.
 * @param[in] parts The number of cells or points.
 * @return OK, kInvalidArgument for an end that is not finite, an upper end
 *   not above the lower, a length that overflows or one shorter than
 *   `parts` spacings of doubles, or kShape for fewer than one part.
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
  const double length = upper - lower;
  if (!std::isfinite(length)) {
    return Status(ErrorCode::kInvalidArgument, "the length overflows");
  }
  // The spacing is a power of two, so the quotient is exact; it is at most
  // 2^54, as the spacing is at least 2^-53 times the larger end, and the
  // comparison is between integers.
  const double largest = std::fmax(std::fabs(lower), std::fabs(upper));
  const double spacing = largest - std::nextafter(largest, 0.0);
  const auto capacity = static_cast<extent_t>(std::floor(length / spacing));
  if (parts > capacity) {
    return Status(ErrorCode::kInvalidArgument,
                  "the parts are narrower than the spacing of doubles");
  }
  return Status::Ok();
}

/// The sum that is not finite: its message.
inline constexpr const char* kSumNotFinite = "the sum is not finite";

/**
 * @brief Evaluates the integrand and charges the call.
 * @param[in,out] f The integrand.
 * @param[in] x The point.
 * @param[out] value The value.
 * @param[in,out] work The counts.
 * @return OK, or kNumerical for a value that is not finite.
 */
template <Integrand F>
[[nodiscard]] Status Evaluate(F& f, double x, double& value,
                              QuadratureWork& work) noexcept {
  ++work.integrand_evaluations;
  value = f(x);
  if (!std::isfinite(value)) {
    return Status(ErrorCode::kNumerical, "the integrand is not finite");
  }
  return Status::Ok();
}

}  // namespace internal_kernels_quadrature_integrate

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
 *   (an end that is not finite, @f$b \le a@f$, a length that overflows or
 *   is shorter than @f$N@f$ spacings of doubles, @f$N < 1@f$), or
 *   kNumerical for an integrand value, a partial sum or a cell contribution
 *   that is not finite (the integration stops at the first one).
 * @ingroup imce_kernels
 */
template <Integrand F>
[[nodiscard]] Status IntegrateInterval(F&& f, double lower, double upper,
                                       extent_t cells,
                                       const QuadratureRule& rule,
                                       double& integral,
                                       QuadratureWork& work) noexcept {
  if (Status checked = internal_kernels_quadrature_integrate::CheckInterval(
          lower, upper, cells);
      !checked.ok()) {
    return checked;
  }
  ++work.integrals;
  const auto fail = [&work](Status status) {
    ++work.failed_integrals;
    return status;
  };
  const double width = (upper - lower) / static_cast<double>(cells);
  double sum = 0.0;
  double left = lower;
  for (extent_t c = 0; c < cells; ++c) {
    const double right =
        c + 1 == cells
            ? upper
            : std::fmin(lower + (static_cast<double>(c + 1) * width), upper);
    const double half = 0.5 * (right - left);
    const double middle = left + half;
    std::array<double, kMaxQuadraturePoints> values{};
    double largest = 0.0;
    for (int j = 0; j < rule.points(); ++j) {
      const double t = rule.node(j);
      double point = right;
      if (t == -1.0) {
        point = left;
      } else if (t != 1.0) {
        point = std::fmin(std::fmax(middle + (half * t), left), right);
      }
      double value = 0.0;
      if (Status evaluated = internal_kernels_quadrature_integrate::Evaluate(
              f, point, value, work);
          !evaluated.ok()) {
        return fail(evaluated);
      }
      values[static_cast<std::size_t>(j)] = value;
      largest = std::fmax(largest, std::fabs(value));
    }
    double contribution = 0.0;
    if (largest > 0.0) {
      int value_exponent = 0;
      static_cast<void>(std::frexp(largest, &value_exponent));
      int width_exponent = 0;
      const double width_fraction = std::frexp(right - left, &width_exponent);
      double cell = 0.0;
      for (int j = 0; j < rule.points(); ++j) {
        cell += rule.weight(j) * std::ldexp(values[static_cast<std::size_t>(j)],
                                            -value_exponent);
      }
      int cell_exponent = 0;
      const double cell_fraction = std::frexp(cell, &cell_exponent);
      contribution =
          std::ldexp(0.5 * width_fraction * cell_fraction,
                     value_exponent + width_exponent + cell_exponent);
    }
    sum += contribution;
    if (!std::isfinite(sum)) {
      return fail(Status(ErrorCode::kNumerical,
                         internal_kernels_quadrature_integrate::kSumNotFinite));
    }
    left = right;
  }
  integral = sum;
  return Status::Ok();
}

/**
 * @brief Integrates `f`, of period @f$b - a@f$, over one period
 *   [`lower`, `upper`] with the periodic trapezoidal rule of `points`
 *   points (see the file description).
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
 *   kNumerical for an integrand value, a partial sum or the scaled sum that
 *   is not finite (the integration stops at the first one).
 * @ingroup imce_kernels
 */
template <Integrand F>
[[nodiscard]] Status IntegratePeriodic(F&& f, double lower, double upper,
                                       extent_t points, double& integral,
                                       QuadratureWork& work) noexcept {
  if (Status checked = internal_kernels_quadrature_integrate::CheckInterval(
          lower, upper, points);
      !checked.ok()) {
    return checked;
  }
  ++work.integrals;
  const auto fail = [&work](Status status) {
    ++work.failed_integrals;
    return status;
  };
  const double length = upper - lower;
  const auto n = static_cast<double>(points);
  const double width = length / n;
  double sum = 0.0;
  for (extent_t i = 0; i < points; ++i) {
    const double point =
        std::fmin(lower + (static_cast<double>(i) * width), upper);
    double value = 0.0;
    if (Status evaluated = internal_kernels_quadrature_integrate::Evaluate(
            f, point, value, work);
        !evaluated.ok()) {
      return fail(evaluated);
    }
    sum += value;
    if (!std::isfinite(sum)) {
      return fail(Status(ErrorCode::kNumerical,
                         internal_kernels_quadrature_integrate::kSumNotFinite));
    }
  }
  const double scaled = sum * length;
  const double result = std::isfinite(scaled) ? scaled / n : (sum / n) * length;
  if (!std::isfinite(result)) {
    return fail(Status(ErrorCode::kNumerical,
                       internal_kernels_quadrature_integrate::kSumNotFinite));
  }
  integral = result;
  return Status::Ok();
}

}  // namespace imce

#endif  // IMCE_KERNELS_QUADRATURE_INTEGRATE_H_
