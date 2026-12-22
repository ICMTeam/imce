// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Model-error evidence for the coarse (homogenised) model of a 1D
 *   periodic diffusion problem: a bound with stated hypotheses on each
 *   quantity of interest, and the target decisions that require it.
 * Written from docs/mathematics/error-and-cost.md (M2: a coarse model
 * carries computable, QoI-related model-error evidence, otherwise it
 * cannot be marked as meeting a target) and docs/mathematics/benchmarks.md
 * (section B).
 *
 * **Problem.** On @f$[l, l + L]@f$, @f$u_\varepsilon@f$ solves
 * @f$-(a u_\varepsilon')' = f@f$ and the coarse model @f$u_0@f$ solves
 * @f$-(a^* u_0')' = f@f$ with the same Dirichlet values. Both fluxes
 * @f$q_\varepsilon = a u_\varepsilon'@f$ and @f$q_0 = a^* u_0'@f$ satisfy
 * @f$q' = -f@f$, so @f$q_\varepsilon = q_0 + c@f$ for a constant
 * @f$c@f$. With @f$g = 1/a - 1/a^*@f$,
 * @f$E = u_\varepsilon - u_0@f$ is
 * @f$E(x) = I(x) + c \int_l^x a^{-1}@f$,
 * @f$I(x) = \int_l^x q_0\,g@f$, and @f$E(l + L) = 0@f$ gives
 * @f$c = -I(l + L) / \int_l^{l+L} a^{-1}@f$.
 *
 * **Hypotheses** (PeriodicModelHypotheses; the caller states them, the
 * function checks only their consistency): @f$a@f$ is periodic with
 * period @f$\varepsilon@f$; @f$0 < a_{\min} \le a \le a_{\max}@f$;
 * @f$a^* \in [a_{\min}, a_{\max}]@f$; the mean of @f$1/a@f$ over a period
 * is within @f$\delta^*@f$ of @f$1/a^*@f$; @f$|f| \le F@f$;
 * @f$|q_0| \le Q@f$ on the domain; optionally the domain is a whole number
 * of periods.
 *
 * **Bound.** Then @f$|g| \le D = \max(1/a_{\min} - 1/a^*,
 * 1/a^* - 1/a_{\max})@f$. On a whole period @f$P@f$ with midpoint
 * @f$y_P@f$, @f$|q_0(y) - q_0(y_P)| \le F\varepsilon/2@f$ and
 * @f$|\int_P g| \le \varepsilon\delta^*@f$, so
 * @f$|\int_P q_0 g| \le \varepsilon (F \varepsilon D / 2 + Q \delta^*)@f$;
 * @f$[l, x]@f$ consists of whole periods and at most two partial pieces
 * shorter than @f$\varepsilon@f$, each bounded by @f$Q \varepsilon D@f$.
 * Hence, with @f$w = F \varepsilon D / 2 + Q \delta^*@f$,
 * - @f$\sup_x |I(x)| \le J = 2 \varepsilon D Q + L w@f$;
 * - @f$|I(l + L)| \le J_L@f$: @f$L w@f$ for a whole number of periods,
 *   else @f$J@f$;
 * - @f$\int_l^{l+L} a^{-1} \in [L r_-, L r_+]@f$ with
 *   @f$r_- = 1/a_{\max}@f$, @f$r_+ = 1/a_{\min}@f$, sharpened for a whole
 *   number of periods to @f$r_- = \max(1/a_{\max}, 1/a^* - \delta^*)@f$,
 *   @f$r_+ = \min(1/a_{\min}, 1/a^* + \delta^*)@f$;
 * and the bounds of the quantities of interest are
 * - flux, @f$q_\varepsilon - q_0 = c@f$:
 *   @f$\gamma = J_L / (L r_-)@f$;
 * - solution at any point, @f$\sup_x \lvert E(x) \rvert@f$:
 *   @f$J + \gamma L r_+@f$;
 * - mean, @f$\lvert \frac{1}{L} \int E \rvert@f$: the pointwise bound;
 * - gradient, @f$u_\varepsilon' - u_0' = q_0 g + c/a@f$:
 *   @f$Q D + \gamma / a_{\min}@f$.
 *
 * The flux, solution and mean bounds are of order
 * @f$\varepsilon + \delta^*@f$ (a whole number of periods, which the
 * caller asserts, removes the partial pieces from @f$J_L@f$ and sharpens
 * @f$r_\pm@f$, not the order); the gradient bound is of order 1, so the coarse
 * model cannot meet a small gradient target. These bound the error of the exact
 * coarse solution
 * @f$u_0@f$; the discretisation error of a computed coarse solution is
 * added by DecideCoarseTarget(). Every operation is rounded outward
 * (quantities that are subtracted are rounded down), so a bound is never
 * below its value in exact arithmetic of the stated inputs; the
 * hypotheses themselves are the caller's statement.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_ESTIMATE_MODEL_ERROR_H_
#define IMCE_KERNELS_ESTIMATE_MODEL_ERROR_H_

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/metering/work.h"
#include "imce/kernels/estimate/mesh_doubling.h"
#include "imce/kernels/estimate/spatial_work.h"

namespace imce {

/**
 * @brief The hypotheses of BoundPeriodicModelError(), stated by the caller.
 * @ingroup imce_kernels
 */
struct PeriodicModelHypotheses {
  /// The lower end @f$l@f$ of the domain, finite.
  double lower = 0.0;
  /// The upper end @f$l + L@f$, finite and above `lower`.
  double upper = 0.0;
  /// The period @f$\varepsilon@f$ of @f$a@f$, finite and positive.
  double period = 0.0;
  /// Whether the domain is a whole number of periods of @f$a@f$.
  bool whole_periods = false;
  /// @f$a_{\min}@f$: @f$a \ge a_{\min} > 0@f$ everywhere; finite.
  double coefficient_min = 0.0;
  /// @f$a_{\max}@f$: @f$a \le a_{\max}@f$ everywhere; finite, at least
  /// @f$a_{\min}@f$.
  double coefficient_max = 0.0;
  /// @f$a^*@f$, the coefficient of the coarse model, in
  /// @f$[a_{\min}, a_{\max}]@f$.
  double effective = 0.0;
  /// @f$\delta^* \ge 0@f$, finite: the mean of @f$1/a@f$ over one period
  /// is within it of @f$1/a^*@f$.
  double inverse_mean_error = 0.0;
  /// @f$F \ge 0@f$, finite: @f$|f| \le F@f$.
  double source_max = 0.0;
  /// @f$Q \ge 0@f$, finite: @f$|q_0| \le Q@f$ for the flux of the exact
  /// coarse solution.
  double flux_max = 0.0;
};

/**
 * @brief The quantities of interest a model-error bound covers.
 * @ingroup imce_kernels
 */
enum class ModelQuantity : std::uint8_t {
  /// The solution at any point (the maximum over the domain).
  kSolution,
  /// The mean of the solution over the domain.
  kMean,
  /// The gradient at any point.
  kGradient,
  /// The flux at any point.
  kFlux,
};

/**
 * @brief Model-error evidence: bounds per quantity of interest, or none.
 * Made by Available(); default-constructed, it carries no evidence, and a
 * coarse model without evidence cannot be marked as meeting a target.
 * @ingroup imce_kernels
 */
class ModelErrorAssessment {
 public:
  ModelErrorAssessment() noexcept = default;

  /**
   * @brief Evidence with bounds.
   * @param[in] solution The pointwise solution bound.
   * @param[in] mean The mean bound.
   * @param[in] gradient The gradient bound.
   * @param[in] flux The flux bound.
   * @return It.
   */
  [[nodiscard]] static ModelErrorAssessment Available(double solution,
                                                      double mean,
                                                      double gradient,
                                                      double flux) noexcept {
    ModelErrorAssessment made;
    made.available_ = true;
    made.bounds_ = {solution, mean, gradient, flux};
    return made;
  }

  /// @brief Whether it carries evidence. @return True when it has bounds.
  [[nodiscard]] bool available() const noexcept { return available_; }

  /**
   * @brief The bound of one quantity.
   * @param[in] quantity The quantity of interest.
   * @return Its bound, or nothing without evidence.
   */
  [[nodiscard]] std::optional<double> bound(
      ModelQuantity quantity) const noexcept {
    const auto index = static_cast<std::size_t>(quantity);
    if (!available_ || index >= bounds_.size()) {
      return std::nullopt;
    }
    return bounds_[index];
  }

 private:
  std::array<double, 4> bounds_{};
  bool available_ = false;
};

/**
 * @brief A decision on a target from error evidence.
 * @ingroup imce_kernels
 */
enum class TargetDecision : std::uint8_t {
  /// The evidence is at most the tolerance: met according to the estimate.
  kMet,
  /// The evidence exceeds the tolerance (not that the true error does).
  kExceeded,
  /// Evidence is missing: the target cannot be marked as met.
  kUnavailable,
};

namespace internal_estimate_model_error {

/**
 * @brief The next double above a rounded result.
 * @param[in] value The result.
 * @return The next double toward @f$+\infty@f$.
 */
[[nodiscard]] inline double Up(double value) noexcept {
  return std::nextafter(value, std::numeric_limits<double>::infinity());
}

/**
 * @brief The next double below a rounded result.
 * @param[in] value The result.
 * @return The next double toward @f$-\infty@f$.
 */
[[nodiscard]] inline double Down(double value) noexcept {
  return std::nextafter(value, -std::numeric_limits<double>::infinity());
}

/**
 * @brief Checks the consistency of the hypotheses.
 * @param[in] h The hypotheses.
 * @return OK or kInvalidArgument.
 */
[[nodiscard]] inline Status CheckHypotheses(
    const PeriodicModelHypotheses& h) noexcept {
  for (const double value :
       {h.lower, h.upper, h.period, h.coefficient_min, h.coefficient_max,
        h.effective, h.inverse_mean_error, h.source_max, h.flux_max}) {
    if (!std::isfinite(value)) {
      return Status(ErrorCode::kInvalidArgument,
                    "a model-error hypothesis is not finite");
    }
  }
  if (!(h.upper > h.lower) || !std::isfinite(h.upper - h.lower) ||
      !(h.period > 0.0)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the domain must have positive length and the period "
                  "must be positive");
  }
  if (!(h.coefficient_min > 0.0) || h.coefficient_max < h.coefficient_min ||
      h.effective < h.coefficient_min || h.effective > h.coefficient_max) {
    return Status(ErrorCode::kInvalidArgument,
                  "the coefficient bounds must satisfy 0 < a_min <= a* <= "
                  "a_max");
  }
  if (h.inverse_mean_error < 0.0 || h.source_max < 0.0 || h.flux_max < 0.0) {
    return Status(ErrorCode::kInvalidArgument,
                  "the inverse-mean error, source bound and flux bound must "
                  "not be negative");
  }
  return Status::Ok();
}

/**
 * @brief The bounds of BoundPeriodicModelError() for checked hypotheses.
 * @param[in] h The hypotheses.
 * @return The solution, mean, gradient and flux bounds (some may be
 *   infinite).
 */
[[nodiscard]] inline std::array<double, 4> Bounds(
    const PeriodicModelHypotheses& h) noexcept {
  const double length = Up(h.upper - h.lower);
  const double length_low = Down(h.upper - h.lower);
  const double eps = h.period;
  const double inv_min = Up(1.0 / h.coefficient_min);
  const double inv_max_low = Down(1.0 / h.coefficient_max);
  const double inv_eff = Up(1.0 / h.effective);
  const double inv_eff_low = Down(1.0 / h.effective);
  const double d =
      std::fmax(Up(inv_min - inv_eff_low), Up(inv_eff - inv_max_low));
  const double q = h.flux_max;
  // w = F eps D / 2 + Q delta*.
  const double w = Up(Up(Up(Up(h.source_max * eps) * d) * 0.5) +
                      Up(q * h.inverse_mean_error));
  const double whole = Up(length * w);
  const double sup_i = Up(Up(Up(Up(2.0 * eps) * d) * q) + whole);
  const double end_i = h.whole_periods ? whole : sup_i;
  double r_low = inv_max_low;
  double r_high = inv_min;
  if (h.whole_periods) {
    r_low = std::fmax(r_low, Down(inv_eff_low - h.inverse_mean_error));
    r_high = std::fmin(r_high, Up(inv_eff + h.inverse_mean_error));
  }
  // L r_- rounded down; zero or below (underflow) has no bound.
  const double denominator = Down(length_low * r_low);
  if (!(denominator > 0.0)) {
    constexpr double kNone = std::numeric_limits<double>::quiet_NaN();
    return {kNone, kNone, kNone, kNone};
  }
  const double gamma = Up(end_i / denominator);
  const double solution = Up(sup_i + Up(Up(gamma * length) * r_high));
  const double gradient = Up(Up(q * d) + Up(gamma * inv_min));
  return {solution, solution, gradient, gamma};
}

}  // namespace internal_estimate_model_error

/**
 * @brief Bounds the model error of the coarse model of a 1D periodic
 *   diffusion problem on each quantity of interest, under the stated
 *   hypotheses (the bound of this file).
 * @param[in] hypotheses The hypotheses.
 * @param[out] assessment Evidence with the four bounds; changed only on
 *   success.
 * @param[in,out] work Gains one model-error bound on success.
 * @retval ErrorCode::kOk the evidence is written.
 * @retval ErrorCode::kInvalidArgument a hypothesis that is not finite, a
 *   domain without positive length, a period that is not positive, bounds
 *   that do not satisfy @f$0 < a_{\min} \le a^* \le a_{\max}@f$, or a
 *   negative @f$\delta^*@f$, @f$F@f$ or @f$Q@f$.
 * @retval ErrorCode::kNumerical a bound that is not finite, or
 *   @f$L\,r_-@f$ that rounds down to zero or below (underflow).
 * @retval ErrorCode::kOverflow the work count would overflow.
 * @note Thread-safe for distinct outputs; runs on the host only.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status BoundPeriodicModelError(
    const PeriodicModelHypotheses& hypotheses, ModelErrorAssessment& assessment,
    SpatialEstimateWork& work) noexcept {
  namespace internal = internal_estimate_model_error;
  if (Status checked = internal::CheckHypotheses(hypotheses); !checked.ok()) {
    return checked;
  }
  const std::array<double, 4> bounds = internal::Bounds(hypotheses);
  for (const double bound : bounds) {
    if (!std::isfinite(bound)) {
      return Status(ErrorCode::kNumerical, "a model-error bound is not finite");
    }
  }
  if (Status counted = AddCount(work.model_error_bounds, 1); !counted.ok()) {
    return counted;
  }
  assessment = ModelErrorAssessment::Available(bounds[0], bounds[1], bounds[2],
                                               bounds[3]);
  return Status::Ok();
}

/**
 * @brief The decision on a target of the discretisation of a model without
 *   model error (the finite-scale model) from its mesh-doubling estimate.
 * @param[in] estimate The spatial assessment.
 * @param[in] tolerance The target, finite and positive.
 * @return kMet when the assessment is available and @f$\eta \le@f$
 *   `tolerance`, kExceeded when it is available and above, kUnavailable
 *   when it is unavailable; kInvalidArgument for a tolerance that is not
 *   finite and positive.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Result<TargetDecision> DecideTarget(
    const SpatialAssessment& estimate, double tolerance) noexcept {
  if (!std::isfinite(tolerance) || !(tolerance > 0.0)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the tolerance must be finite and positive");
  }
  const std::optional<double> value = estimate.estimate();
  if (!value.has_value()) {
    return TargetDecision::kUnavailable;
  }
  return *value <= tolerance ? TargetDecision::kMet : TargetDecision::kExceeded;
}

/**
 * @brief The decision on a target of a computed coarse-model solution: its
 *   total error is bounded by the model-error bound plus the estimate of
 *   its discretisation error.
 * @param[in] model The model-error evidence of the coarse model.
 * @param[in] quantity The quantity of interest of the target.
 * @param[in] discretisation The mesh-doubling assessment of the coarse
 *   solution for that quantity.
 * @param[in] tolerance The target, finite and positive.
 * @return kMet when both are available and their sum (rounded upward) is
 *   at most `tolerance`; kExceeded when both are available and the sum is
 *   above; kUnavailable when either is missing (without model-error
 *   evidence the coarse model cannot be marked as meeting a target);
 *   kInvalidArgument for a tolerance that is not finite and positive.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Result<TargetDecision> DecideCoarseTarget(
    const ModelErrorAssessment& model, ModelQuantity quantity,
    const SpatialAssessment& discretisation, double tolerance) noexcept {
  if (!std::isfinite(tolerance) || !(tolerance > 0.0)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the tolerance must be finite and positive");
  }
  const std::optional<double> bound = model.bound(quantity);
  const std::optional<double> estimate = discretisation.estimate();
  if (!bound.has_value() || !estimate.has_value()) {
    return TargetDecision::kUnavailable;
  }
  const double total = internal_estimate_model_error::Up(*bound + *estimate);
  return total <= tolerance ? TargetDecision::kMet : TargetDecision::kExceeded;
}

}  // namespace imce

#endif  // IMCE_KERNELS_ESTIMATE_MODEL_ERROR_H_
