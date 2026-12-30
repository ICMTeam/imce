// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Minimisation subject to bounds @f$l \le x \le u@f$ by projected
 *   gradients (MinimizeBoundConstrained()).
 *
 * **Projection.** @f$P(v)_i = \min(\max(v_i, l_i), u_i)@f$; a bound may be
 * infinite (@f$l_i = -\infty@f$ or @f$u_i = +\infty@f$: no bound). The
 * minimiser first replaces @f$x_0@f$ by @f$P(x_0)@f$ (after refusing an
 * @f$x_0@f$ that is not finite), which is the first accepted iterate.
 *
 * **Measure.** The projected gradient @f$\pi(x) = \|P(x - \nabla f(x)) -
 * x\|_\infty@f$: zero exactly at the first-order (KKT) points of the box,
 * where @f$\partial_i f \ge 0@f$ at a lower bound, @f$\le 0@f$ at an upper
 * bound and @f$= 0@f$ between them. It is evaluated without forming
 * @f$x - \nabla f@f$ (whose rounding could hide a small gradient), as the
 * equal expression @f$\max_i |\min(\max(-\partial_i f, l_i - x_i), u_i -
 * x_i)|@f$ with @f$l_i - x_i@f$ and @f$u_i - x_i@f$ rounded; in particular
 * a coordinate with @f$|\partial_i f| \le \min(x_i - l_i, u_i - x_i)@f$
 * (rounded) contributes @f$|\partial_i f|@f$ exactly. The criteria are
 * those of optimize.h.
 *
 * **Iteration.** From an accepted @f$x_k@f$ with @f$\pi(x_k) > \theta@f$,
 * the trial points are @f$x(\alpha) = P(x_k - \alpha \nabla f(x_k))@f$ for
 * @f$\alpha = \alpha_0, \alpha_0 / 2, \alpha_0 / 4, \dots@f$, and the first
 * one with a finite value and gradient and
 * @f$f(x(\alpha)) \le f(x_k) + c_1 \nabla f(x_k)^T (x(\alpha) - x_k)@f$
 * (Armijo along the projection arc, Bertsekas, Nonlinear Programming,
 * section 2.3; @f$c_1@f$ BoundOptions::sufficient_decrease) is accepted.
 * @f$\alpha_0@f$ is the Barzilai-Borwein step @f$s^T s / s^T y@f$ of the
 * last accepted step (@f$s = x_k - x_{k-1}@f$, @f$y = \nabla f(x_k) -
 * \nabla f(x_{k-1})@f$) when @f$s^T y > 0@f$, otherwise (and at
 * @f$k = 0@f$) @f$1 / \|\nabla f(x_k)\|_\infty@f$; it is limited to
 * @f$2^{500}@f$. Each rejected trial is counted in
 * OptimizeReport::rejected_steps; after BoundOptions::max_rejections
 * rejections at one iterate the next, or a trial point equal to
 * @f$x_k@f$, ends the minimisation with
 * OptimizeOutcome::kLineSearchFailure.
 *
 * **Outcomes.** kConverged; kIterationLimit; kLineSearchFailure;
 * kUnboundedBelow; kNotFinite for @f$x_0@f$ or its value or gradient;
 * kCallbackFailure. A trial point with an element that is not finite
 * (an infinite bound and an overflowing step) is rejected without an
 * evaluation. `x` holds the last accepted iterate, which always lies in
 * the box: @f$P(x_0)@f$ or a later one, also when the value or gradient at
 * @f$P(x_0)@f$ is not finite (only an @f$x_0@f$ with an element that is not
 * finite leaves `x` unchanged).
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_OPTIMIZE_BOUND_CONSTRAINED_H_
#define IMCE_KERNELS_OPTIMIZE_BOUND_CONSTRAINED_H_

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/optimize/optimize.h"

namespace imce {

/**
 * @brief The options of MinimizeBoundConstrained().
 * @ingroup imce_kernels
 */
struct BoundOptions {
  /// The stopping rules.
  OptimizeCriteria criteria;
  /// @f$c_1 \in (0, 1)@f$ of the Armijo condition.
  double sufficient_decrease = 1e-4;
  /// Rejections allowed at one iterate, in @f$[0, 1000]@f$.
  std::int64_t max_rejections = 50;
};

namespace internal_optimize_bounds {

/**
 * @brief The scratch memory of MinimizeBoundConstrained().
 * @ingroup imce_kernels
 */
struct BoundScratch {
  Array<double, 1> g;        ///< @f$\nabla f(x_k)@f$.
  Array<double, 1> trial;    ///< The trial point.
  Array<double, 1> g_trial;  ///< Its gradient.
  Array<double, 1> s;        ///< @f$x_k - x_{k-1}@f$.
  Array<double, 1> y;        ///< @f$\nabla f(x_k) - \nabla f(x_{k-1})@f$.
};

/**
 * @brief The checks of the options.
 * @param[in] options The options.
 * @return OK, or ErrorCode::kInvalidArgument for a parameter outside its
 *   range, or the refusals of the criteria.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status CheckOptions(const BoundOptions& options) noexcept {
  if (!internal_optimize::InOpen(options.sufficient_decrease, 0.0, 1.0)) {
    return Status(ErrorCode::kInvalidArgument,
                  "sufficient_decrease must lie in (0, 1)");
  }
  if (options.max_rejections < 0 ||
      options.max_rejections > internal_optimize::kMaxTrials) {
    return Status(ErrorCode::kInvalidArgument,
                  "max_rejections must lie in [0, 1000]");
  }
  return internal_optimize::CheckCriteria(options.criteria);
}

/**
 * @brief The checks of the bounds.
 * @param[in] lower @f$l@f$.
 * @param[in] upper @f$u@f$.
 * @param[in] x The iterate.
 * @param[in] report The report.
 * @return OK; ErrorCode::kMemoryAccess for bounds outside host memory;
 *   ErrorCode::kShape for bounds of another size than `x`;
 *   ErrorCode::kInvalidArgument for a NaN bound, @f$l_i > u_i@f$,
 *   @f$l_i = +\infty@f$, @f$u_i = -\infty@f$, or bounds sharing memory with
 *   each other, `x` or the report.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status CheckBounds(const ArrayView<double, 1>& lower,
                                        const ArrayView<double, 1>& upper,
                                        const ArrayView<double, 1>& x,
                                        const OptimizeReport& report) noexcept {
  if (lower.space() != MemorySpace::kHost ||
      upper.space() != MemorySpace::kHost) {
    return Status(ErrorCode::kMemoryAccess,
                  "the bounds must be in host memory");
  }
  if (lower.size() != x.size() || upper.size() != x.size()) {
    return Status(ErrorCode::kShape, "the bounds must have the size of x");
  }
  const extent_t x_bytes = internal_optimize::Bytes(x);
  if (internal_optimize::Overlap(lower.data(), internal_optimize::Bytes(lower),
                                 x.data(), x_bytes) ||
      internal_optimize::Overlap(upper.data(), internal_optimize::Bytes(upper),
                                 x.data(), x_bytes) ||
      internal_optimize::Overlap(lower.data(), internal_optimize::Bytes(lower),
                                 upper.data(),
                                 internal_optimize::Bytes(upper)) ||
      internal_optimize::OverReport(lower, report) ||
      internal_optimize::OverReport(upper, report)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the bounds share memory with each other, x or the report");
  }
  for (index_t i = 0; i < x.size(); ++i) {
    const double l = lower(i);
    const double u = upper(i);
    if (std::isnan(l) || std::isnan(u) || l > u ||
        l == std::numeric_limits<double>::infinity() ||
        u == -std::numeric_limits<double>::infinity()) {
      return Status(ErrorCode::kInvalidArgument,
                    "each bound pair needs l <= u, not NaN, l < +inf and "
                    "u > -inf");
    }
  }
  return Status::Ok();
}

/**
 * @brief Writes @f$P(x - \alpha g)@f$.
 * @param[in] x The point.
 * @param[in] g The gradient.
 * @param[in] alpha The step length (0 projects @f$x@f$ itself).
 * @param[in] lower @f$l@f$.
 * @param[in] upper @f$u@f$.
 * @param[out] out The projected point.
 * @ingroup imce_kernels
 */
inline void ProjectedStep(const ArrayView<double, 1>& x,
                          const ArrayView<double, 1>& g, double alpha,
                          const ArrayView<double, 1>& lower,
                          const ArrayView<double, 1>& upper,
                          const ArrayView<double, 1>& out) noexcept {
  for (index_t i = 0; i < x.size(); ++i) {
    out(i) = std::min(std::max(x(i) - (alpha * g(i)), lower(i)), upper(i));
  }
}

/**
 * @brief The projected-gradient measure @f$\|P(x - g) - x\|_\infty@f$,
 *   evaluated as @f$\max_i |\min(\max(-g_i, l_i - x_i), u_i - x_i)|@f$.
 * @param[in] x The point, in the box.
 * @param[in] g Its gradient.
 * @param[in] lower @f$l@f$.
 * @param[in] upper @f$u@f$.
 * @return The measure.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline double ProjectedGradient(
    const ArrayView<double, 1>& x, const ArrayView<double, 1>& g,
    const ArrayView<double, 1>& lower,
    const ArrayView<double, 1>& upper) noexcept {
  double largest = 0.0;
  for (index_t i = 0; i < x.size(); ++i) {
    const double moved =
        std::min(std::max(-g(i), lower(i) - x(i)), upper(i) - x(i));
    largest = std::max(largest, std::fabs(moved));
  }
  return largest;
}

/**
 * @brief One backtracking search along the projection arc; leaves the
 *   accepted point in the trial.
 * @tparam Objective An OptimizeObjective.
 * @param[in] objective The objective.
 * @param[in,out] points The points.
 * @param[in] lower @f$l@f$.
 * @param[in] upper @f$u@f$.
 * @param[in] alpha0 The first step length.
 * @param[in] options The options.
 * @param[in,out] report The report.
 * @return OK, or the failure.
 * @ingroup imce_kernels
 */
template <typename Objective>
[[nodiscard]] Status ArcSearch(Objective& objective,
                               internal_optimize::SearchPoints& points,
                               const ArrayView<double, 1>& lower,
                               const ArrayView<double, 1>& upper, double alpha0,
                               const BoundOptions& options,
                               OptimizeReport& report) noexcept {
  double alpha = alpha0;
  for (std::int64_t rejections = 0;; ++rejections) {
    ProjectedStep(points.x, points.g, alpha, lower, upper, points.trial);
    if (internal_optimize::SameBits(points.trial, points.x)) {
      break;
    }
    if (!internal_optimize::AllFinite(points.trial)) {
      ++report.rejected_steps;
      if (rejections >= options.max_rejections) {
        break;
      }
      alpha /= 2.0;
      continue;
    }
    Status status = internal_optimize::Evaluate(
        objective, points.trial, points.trial_value, points.g_trial, report);
    if (!status.ok()) {
      return internal_optimize::CallbackFailure(status, report);
    }
    if (internal_optimize::BelowLimit(points.trial_value, options.criteria)) {
      return internal_optimize::Fail(OptimizeOutcome::kUnboundedBelow, report);
    }
    double decrease = 0.0;
    for (index_t i = 0; i < points.x.size(); ++i) {
      decrease += points.g(i) * (points.trial(i) - points.x(i));
    }
    if (std::isfinite(points.trial_value) &&
        internal_optimize::AllFinite(points.g_trial) &&
        points.trial_value <=
            points.value + (options.sufficient_decrease * decrease)) {
      return Status::Ok();
    }
    ++report.rejected_steps;
    if (rejections >= options.max_rejections) {
      break;
    }
    alpha /= 2.0;
  }
  return internal_optimize::Fail(OptimizeOutcome::kLineSearchFailure, report);
}

/**
 * @brief The first step length of an iteration.
 * @param[in] k The iteration number.
 * @param[in] scratch Reads s, y and g.
 * @return @f$\alpha_0@f$ (see the file).
 * @ingroup imce_kernels
 */
[[nodiscard]] inline double FirstStep(std::int64_t k,
                                      const BoundScratch& scratch) noexcept {
  double alpha = 0.0;
  if (k > 0) {
    const double sy =
        internal_optimize::InnerProduct(scratch.s.view(), scratch.y.view());
    if (sy > 0.0) {
      alpha =
          internal_optimize::InnerProduct(scratch.s.view(), scratch.s.view()) /
          sy;
    }
  }
  if (!(alpha > 0.0) || !std::isfinite(alpha)) {
    alpha = 1.0 / internal_optimize::MaxNorm(scratch.g.view());
  }
  return std::min(alpha, internal_optimize::kDomainHigh);
}

/**
 * @brief The iteration of MinimizeBoundConstrained() after the checks and
 *   the allocation.
 * @tparam Objective An OptimizeObjective.
 * @param[in] objective The objective.
 * @param[in] lower @f$l@f$.
 * @param[in] upper @f$u@f$.
 * @param[in,out] x The iterate.
 * @param[in] options The options.
 * @param[in,out] scratch The scratch.
 * @param[in,out] report The report.
 * @return As MinimizeBoundConstrained().
 * @ingroup imce_kernels
 */
template <typename Objective>
[[nodiscard]] Status Iterate(Objective& objective,
                             const ArrayView<double, 1>& lower,
                             const ArrayView<double, 1>& upper,
                             const ArrayView<double, 1>& x,
                             const BoundOptions& options, BoundScratch& scratch,
                             OptimizeReport& report) noexcept {
  internal_optimize::SearchPoints points{x,
                                         0.0,
                                         scratch.g.view(),
                                         scratch.trial.view(),
                                         0.0,
                                         scratch.g_trial.view()};
  if (!internal_optimize::AllFinite(x)) {
    return internal_optimize::Fail(OptimizeOutcome::kNotFinite, report);
  }
  ProjectedStep(x, x, 0.0, lower, upper, points.trial);
  internal_optimize::CopyVector(points.trial, x);
  Status status = internal_optimize::BeginGradient(
      objective, x, points.value, points.g, options.criteria, report);
  if (!status.ok()) {
    return status;
  }
  report.optimality = ProjectedGradient(x, points.g, lower, upper);
  report.initial_optimality = report.optimality;
  report.threshold =
      std::max(options.criteria.absolute_tolerance,
               options.criteria.relative_tolerance * report.initial_optimality);
  for (std::int64_t k = 0;; ++k) {
    if (internal_optimize::Finished(options.criteria, k, report, status)) {
      return status;
    }
    status = ArcSearch(objective, points, lower, upper, FirstStep(k, scratch),
                       options, report);
    if (!status.ok()) {
      return status;
    }
    const ArrayView<double, 1> s = scratch.s.view();
    const ArrayView<double, 1> y = scratch.y.view();
    for (index_t i = 0; i < x.size(); ++i) {
      s(i) = points.trial(i) - x(i);
      y(i) = points.g_trial(i) - points.g(i);
    }
    internal_optimize::AcceptTrial(points, report);
    report.optimality = ProjectedGradient(x, points.g, lower, upper);
  }
}

}  // namespace internal_optimize_bounds

/**
 * @brief Minimises a smooth @f$f@f$ subject to @f$l \le x \le u@f$ by
 *   projected gradients (see the file).
 * @tparam Objective An OptimizeObjective.
 * @param[in] objective @f$f@f$ and @f$\nabla f@f$.
 * @param[in] lower @f$l@f$, host memory, the size of `x` (elements may be
 *   @f$-\infty@f$).
 * @param[in] upper @f$u@f$, host memory, the size of `x` (elements may be
 *   @f$+\infty@f$).
 * @param[in,out] x @f$x_0@f$ on entry, host memory, at least one element;
 *   on return the last accepted iterate, in the box.
 * @param[in] options The options, copied on entry.
 * @param[out] report What the minimisation did; written once the checks
 *   pass.
 * @return OK on kConverged; ErrorCode::kNumerical for the numerical
 *   outcomes of the file; the failed Status of the objective or an
 *   allocation. Refused before any callback, with `x` and `report`
 *   unchanged: ErrorCode::kInvalidArgument for options outside their
 *   ranges (CheckOptions()), invalid bounds (CheckBounds()) or `x` over
 *   the report; ErrorCode::kMemoryAccess for `x` or the bounds outside host
 *   memory; ErrorCode::kShape for an empty `x` or bounds of another size.
 * @ingroup imce_kernels
 */
template <OptimizeObjective Objective>
[[nodiscard]] Status MinimizeBoundConstrained(Objective&& objective,
                                              const ArrayView<double, 1>& lower,
                                              const ArrayView<double, 1>& upper,
                                              const ArrayView<double, 1>& x,
                                              const BoundOptions& options,
                                              OptimizeReport& report) noexcept {
  // A copy: x or the report may lie over the options.
  const BoundOptions settings = options;
  if (Status s = internal_optimize_bounds::CheckOptions(settings); !s.ok()) {
    return s;
  }
  if (Status s = internal_optimize::CheckIterate(x, report); !s.ok()) {
    return s;
  }
  if (Status s = internal_optimize_bounds::CheckBounds(lower, upper, x, report);
      !s.ok()) {
    return s;
  }
  report = OptimizeReport();
  internal_optimize_bounds::BoundScratch scratch;
  Status status =
      internal_optimize::AllocateVectors(x.size(), scratch.g, scratch.trial,
                                         scratch.g_trial, scratch.s, scratch.y);
  if (!status.ok()) {
    return internal_optimize::CallbackFailure(status, report);
  }
  return internal_optimize_bounds::Iterate(objective, lower, upper, x, settings,
                                           scratch, report);
}

}  // namespace imce

#endif  // IMCE_KERNELS_OPTIMIZE_BOUND_CONSTRAINED_H_
