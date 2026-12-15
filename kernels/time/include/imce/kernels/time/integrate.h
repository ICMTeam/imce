// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Integration of @f$u' = f(t, u)@f$ over @f$[t_0, t_1]@f$: with
 *   @f$N@f$ uniform steps of any method of kernels.time, or with
 *   Heun-Euler 2(1) under local step control.
 * Uniform steps: @f$\Delta t = (t_1 - t_0)/N@f$ and
 * @f$t_i = t_0 + (i/N)(t_1 - t_0)@f$ for @f$i < N@f$, @f$t_N = t_1@f$
 * exactly (step @f$i@f$ evaluates its stages at @f$t_i@f$ and
 * @f$t_{i+1}@f$); a method whose stability predicate
 * fails for @f$\Delta t@f$ is refused before any evaluation, so an
 * explicit method is never run outside @f$r = \Delta t/\varepsilon < 2@f$.
 * The states at every @f$t_i@f$ may be kept, for an observation operator
 * that interpolates between accepted time levels.
 *
 * Local step control (Heun-Euler 2(1)): a step is accepted when its local
 * error indicator (step.h), the difference of the delivered and the
 * embedded solution, is at most the tolerance; after each attempt the next
 * step is @f$\Delta t \cdot \min(\phi_{\max}, \max(\phi_{\min},
 * s\,(\tau/\eta)^{1/2}))@f$ (AcceptLocalStep(), ProposeLocalStep();
 * the exponent is one over the embedded order plus one), kept inside the
 * stability predicate and the interval. The indicator drives these local
 * decisions only (E5): nothing here reports it, or anything made from
 * it, as an error of the solution; the global error is assessed
 * elsewhere (kernels.estimate).
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_TIME_INTEGRATE_H_
#define IMCE_KERNELS_TIME_INTEGRATE_H_

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas1.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/time/method.h"
#include "imce/kernels/time/step.h"

namespace imce {

namespace internal_time_integrate {

/**
 * @brief The checks shared by the integrations before any work.
 * @param[in] t0 @f$t_0@f$.
 * @param[in] t1 @f$t_1@f$.
 * @param[in] u The state.
 * @param[in] options The options.
 * @param[in] workspace The workspace.
 * @param[in] work The work (only its address is used).
 * @return OK, or the refusal the integrations document.
 */
[[nodiscard]] inline Status CheckInterval(double t0, double t1,
                                          const VectorView& u,
                                          const OdeStepOptions& options,
                                          const TimeWorkspace& workspace,
                                          const TimeWork& work) noexcept {
  if (!workspace.holds_memory()) {
    return Status(ErrorCode::kInvalidArgument,
                  "the workspace holds no memory (default-constructed or "
                  "moved from); make it with CreateTimeWorkspace");
  }
  if (u.size() != workspace.unknowns()) {
    return Status(ErrorCode::kShape,
                  "u must have as many elements as the workspace has "
                  "unknowns");
  }
  if (u.space() != MemorySpace::kHost) {
    return Status(ErrorCode::kMemoryAccess,
                  "kernels.time integrates in host memory; copy u to the "
                  "host");
  }
  if (internal_time_step::SharesWorkspace(u, workspace)) {
    return Status(ErrorCode::kInvalidArgument,
                  "u shares memory with the workspace");
  }
  if (internal_time_step::IntersectBytes(
          u.data(), internal_time_step::SpanBytes(u), &work, sizeof(work))) {
    return Status(ErrorCode::kInvalidArgument, "u shares memory with the work");
  }
  if (!std::isfinite(t0) || !std::isfinite(t1) || !(t0 < t1) ||
      !std::isfinite(t1 - t0)) {
    return Status(ErrorCode::kInvalidArgument,
                  "t0 < t1 must be finite, with t1 - t0 finite");
  }
  if (!IsRelaxationTime(options.relaxation_time)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the relaxation time must be positive (+inf for none)");
  }
  return Status::Ok();
}

/**
 * @brief One attempt of local step control: where it ends and its step.
 */
struct Attempt {
  /// @f$t'@f$, the time of its new state.
  double end = 0.0;
  /// @f$t' - t@f$, the step it takes.
  double step = 0.0;
  /// Whether it is the last attempt (@f$t' = t_1@f$).
  bool last = false;
  /// Whether @f$t' > t@f$ with a positive step.
  bool advances = false;
};

/**
 * @brief A key that orders the doubles as their values (-0 and +0 alike).
 * @param[in] x A double, not NaN.
 * @return Its key.
 */
[[nodiscard]] inline std::int64_t OrderKey(double x) noexcept {
  const auto bits = std::bit_cast<std::int64_t>(x);
  return bits >= 0 ? bits : std::numeric_limits<std::int64_t>::min() - bits;
}

/**
 * @brief The double of a key (OrderKey()).
 * @param[in] key The key.
 * @return The double.
 */
[[nodiscard]] inline double FromOrderKey(std::int64_t key) noexcept {
  return std::bit_cast<double>(
      key >= 0 ? key : std::numeric_limits<std::int64_t>::min() - key);
}

/**
 * @brief Plans an attempt of IntegrateHeunEulerLocal() (see its
 *   description).
 * @param[in] t The current time.
 * @param[in] proposed The proposed step.
 * @param[in] t1 The end of the interval.
 * @param[in] ceiling @f$t_1@f$, or the end of the attempt just rejected.
 * @param[in] may_end Whether no attempt from @f$t@f$ was rejected.
 * @param[in] step_cap The largest step allowed: the stability limit, and
 *   after a rejection the largest double below the rejected step.
 * @return The attempt.
 */
[[nodiscard]] inline Attempt PlanAttempt(double t, double proposed, double t1,
                                         double ceiling, bool may_end,
                                         double step_cap) noexcept {
  Attempt attempt;
  attempt.last = may_end && !(proposed < t1 - t) && !(t1 - t > step_cap);
  if (attempt.last) {
    attempt.end = t1;
    attempt.step = t1 - t;
  } else {
    // The largest end e below the ceiling whose step e - t (as computed,
    // non-decreasing in e) is at most min(dt, cap), by bisection over the
    // ordered doubles between t and the ceiling.
    const double target = std::fmin(proposed, step_cap);
    double end = std::nextafter(ceiling, t);
    if (!(end - t <= target)) {
      std::int64_t low = OrderKey(t);
      std::int64_t high = OrderKey(end);
      while (static_cast<std::uint64_t>(high) -
                 static_cast<std::uint64_t>(low) >
             1U) {
        const std::int64_t middle =
            low + static_cast<std::int64_t>((static_cast<std::uint64_t>(high) -
                                             static_cast<std::uint64_t>(low)) /
                                            2U);
        if (FromOrderKey(middle) - t <= target) {
          low = middle;
        } else {
          high = middle;
        }
      }
      end = FromOrderKey(low);
    }
    attempt.end = end;
    attempt.step = end - t;
  }
  attempt.advances = attempt.end > t && attempt.step > 0.0;
  return attempt;
}

}  // namespace internal_time_integrate

/**
 * @brief Integrates with @f$N@f$ uniform steps of `method` from
 *   @f$t_0@f$ to @f$t_1@f$ (see the file description).
 * @param[in] method The method.
 * @param[in] rhs The right-hand side @f$f@f$.
 * @param[in] jacobian Its Jacobian; called by backward Euler only.
 * @param[in] t0 @f$t_0@f$, finite.
 * @param[in] t1 @f$t_1 > t_0@f$, finite, with @f$t_1 - t_0@f$ finite.
 * @param[in] steps @f$N \ge 1@f$.
 * @param[in,out] u @f$u(t_0)@f$ on entry, @f$u_N@f$ on success; unchanged
 *   on failure. @f$n@f$ elements in host memory, sharing none with the
 *   workspace.
 * @param[in] options The relaxation time and the Newton control, as in
 *   StepOde().
 * @param[in,out] workspace The memory of the steps; overwritten.
 * @param[out] levels If not null, an @f$(N + 1) \times n@f$ matrix in host
 *   memory, sharing none with `u`, the workspace or `work`; row @f$i@f$ is
 *   set to @f$u_i@f$, the state at @f$t_i@f$, as the integration reaches
 *   it (rows past a failure are left as they were).
 * @param[in,out] work Gains the work of every step (StepOde()).
 * @retval ErrorCode::kOk the integration completed.
 * @retval ErrorCode::kShape `u` does not have the workspace's @f$n@f$
 *   elements, or `levels` is not @f$(N + 1) \times n@f$.
 * @retval ErrorCode::kMemoryAccess `u` or `levels` is not in host memory.
 * @retval ErrorCode::kInvalidArgument `method` names no method, the
 *   workspace holds no memory, `u` or `levels` shares memory with the
 *   workspace, with `work` or with each other, the interval is not as
 *   stated, @f$N < 1@f$, @f$\Delta t@f$ underflows to zero, the relaxation
 *   time is not positive, @f$\Delta t@f$ is outside the method's stability
 *   predicate, or the Newton control (backward Euler) is refused as in
 *   StepOde(). Nothing is evaluated, written or charged.
 * @return Otherwise the failure of the step that failed (StepOde()).
 * @note Not thread-safe for the same workspace or arguments; runs on the
 *   host only.
 * @ingroup imce_kernels
 */
template <OdeRightHandSide Rhs, OdeJacobian Jacobian>
[[nodiscard]] Status IntegrateUniform(OdeMethod method, Rhs&& rhs,
                                      Jacobian&& jacobian, double t0, double t1,
                                      std::int64_t steps, const VectorView& u,
                                      const OdeStepOptions& options,
                                      const TimeWorkspace& workspace,
                                      const MatrixView* levels,
                                      TimeWork& work) noexcept {
  Status status = internal_time_integrate::CheckInterval(t0, t1, u, options,
                                                         workspace, work);
  if (!status.ok()) {
    return status;
  }
  if (steps < 1) {
    return Status(ErrorCode::kInvalidArgument, "steps must be at least 1");
  }
  const double span = t1 - t0;
  const double step = span / static_cast<double>(steps);
  if (!(step > 0.0)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the step (t1 - t0)/steps underflows to zero");
  }
  // The checks of every step at once: the step is the same throughout and
  // every stage time lies in [t0, t1].
  status = internal_time_step::CheckStep(method, t0, step, t1, u, options,
                                         workspace, work);
  if (!status.ok()) {
    return status;
  }
  if (levels != nullptr) {
    // extent(0) - 1 cannot overflow, where steps + 1 could.
    if (levels->extent(0) - 1 != steps || levels->extent(1) != u.size()) {
      return Status(ErrorCode::kShape, "levels must be (steps + 1) x n");
    }
    if (levels->space() != MemorySpace::kHost) {
      return Status(ErrorCode::kMemoryAccess, "levels must be in host memory");
    }
    const std::size_t bytes = internal_time_step::SpanBytes(*levels);
    if (internal_time_step::SharesWorkspaceBytes(levels->data(), bytes,
                                                 workspace) ||
        internal_time_step::IntersectBytes(levels->data(), bytes, u.data(),
                                           internal_time_step::SpanBytes(u)) ||
        internal_time_step::IntersectBytes(levels->data(), bytes, &work,
                                           sizeof(work))) {
      return Status(ErrorCode::kInvalidArgument,
                    "levels shares memory with u, the workspace or the work");
    }
  }
  // t_i = t0 + (i/N)(t1 - t0), and t_N = t1 exactly.
  const auto time = [&](std::int64_t level) {
    return level == steps ? t1
                          : t0 + ((static_cast<double>(level) /
                                   static_cast<double>(steps)) *
                                  span);
  };
  const VectorView state = workspace.state();
  internal_time_step::CopyElements(u, state);
  const auto keep = [&](std::int64_t row) {
    if (levels != nullptr) {
      for (index_t c = 0; c < state.size(); ++c) {
        (*levels)(row, c) = state(c);
      }
    }
  };
  keep(0);
  for (std::int64_t i = 0; i < steps; ++i) {
    double indicator = 0.0;
    status = internal_time_step::ComputeTrial(method, rhs, jacobian, time(i),
                                              step, time(i + 1), state, options,
                                              workspace, indicator, work);
    if (!status.ok()) {
      ++work.failed_steps;
      return status;
    }
    internal_time_step::CopyElements(workspace.trial(), state);
    ++work.steps;
    keep(i + 1);
  }
  internal_time_step::CopyElements(state, u);
  return Status::Ok();
}

/**
 * @brief The control of local steps (see the file description).
 * @ingroup imce_kernels
 */
struct LocalStepControl {
  /// @f$\tau > 0@f$, the largest accepted local error indicator (absolute,
  /// in the max norm). No default: NaN is refused.
  double tolerance = std::numeric_limits<double>::quiet_NaN();
  /// The first step tried, @f$> 0@f$. No default: NaN is refused.
  double initial_step = std::numeric_limits<double>::quiet_NaN();
  /// @f$s \in (0, 1]@f$, the safety factor.
  double safety = 0.9;
  /// @f$\phi_{\min} \in (0, 1]@f$, the smallest step factor.
  double min_factor = 0.2;
  /// @f$\phi_{\max} \ge 1@f$, finite, the largest step factor.
  double max_factor = 5.0;
  /// The most steps attempted (accepted or rejected), @f$\ge 1@f$.
  std::int64_t max_attempts = 100000;
};

/**
 * @brief What an integration under local step control did. It holds no
 *   error of the solution (E5).
 * @ingroup imce_kernels
 */
struct LocalStepReport {
  /// Accepted steps.
  std::int64_t accepted_steps = 0;
  /// Rejected steps (each one recomputed with a smaller step).
  std::int64_t rejected_steps = 0;
  /// The last accepted step; NaN before the first.
  double last_step = std::numeric_limits<double>::quiet_NaN();
};

/**
 * @brief Whether local step control accepts a step.
 * @param[in] indicator @f$\eta@f$, the step's local error indicator.
 * @param[in] control The control.
 * @return Whether @f$\eta \le \tau@f$ (false for NaN).
 * @ingroup imce_kernels
 */
[[nodiscard]] inline bool AcceptLocalStep(
    double indicator, const LocalStepControl& control) noexcept {
  return indicator <= control.tolerance;
}

/**
 * @brief The step local control proposes after an attempt, before the
 *   stability and interval limits.
 * @param[in] step @f$\Delta t@f$, the step attempted.
 * @param[in] indicator @f$\eta \ge 0@f$, its local error indicator.
 * @param[in] control The control.
 * @return @f$\Delta t \cdot \min(\phi_{\max}, \max(\phi_{\min},
 *   s\,(\tau/\eta)^{1/2}))@f$: @f$\phi_{\max} \Delta t@f$ for
 *   @f$\eta = 0@f$, @f$\phi_{\min} \Delta t@f$ for a NaN @f$\eta@f$.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline double ProposeLocalStep(
    double step, double indicator, const LocalStepControl& control) noexcept {
  double factor = control.min_factor;
  if (indicator == 0.0) {
    factor = control.max_factor;
  } else if (indicator > 0.0) {
    factor =
        std::clamp(control.safety * std::sqrt(control.tolerance / indicator),
                   control.min_factor, control.max_factor);
  }
  return step * factor;
}

/**
 * @brief The largest step inside the stability predicate of an explicit
 *   method: the largest double below @f$2\varepsilon@f$.
 * @param[in] relaxation_time @f$\varepsilon@f$, IsRelaxationTime().
 * @return It; @f$+\infty@f$ when @f$2\varepsilon@f$ is infinite.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline double LargestStableExplicitStep(
    double relaxation_time) noexcept {
  const double limit = 2.0 * relaxation_time;
  if (std::isinf(limit)) {
    return limit;
  }
  return std::nextafter(limit, 0.0);
}

/**
 * @brief Integrates with Heun-Euler 2(1) under local step control from
 *   @f$t_0@f$ to @f$t_1@f$ (see the file description).
 * Each attempt from @f$t@f$ tries the proposed @f$\Delta t@f$ and ends at
 * a double @f$t' > t@f$; the step it takes is @f$t' - t@f$ (as computed),
 * so time and state advance together. Its step is at most the cap: the
 * stability limit LargestStableExplicitStep(), and after a rejection also
 * below the rejected step. When no attempt from @f$t@f$ has been rejected
 * and @f$\Delta t \ge t_1 - t@f$ (within the cap), the attempt is the last
 * one: @f$t' = t_1@f$ exactly, so the last accepted step ends exactly at
 * @f$t_1@f$. Otherwise @f$t'@f$ is the largest double below the ceiling
 * whose step is at most @f$\Delta t@f$ and the cap; the ceiling is
 * @f$t_1@f$, or after a rejection the end of the rejected attempt. So every
 * attempt but the last ends inside the interval, and each retry ends strictly
 * earlier with a strictly shorter step than the attempt it replaces, whatever
 * the control's factors and the rounding; when no step is left the integration
 * fails (kNumerical).
 * @param[in] rhs The right-hand side @f$f@f$.
 * @param[in] t0 @f$t_0@f$, finite.
 * @param[in] t1 @f$t_1 > t_0@f$, finite, with @f$t_1 - t_0@f$ finite.
 * @param[in,out] u @f$u(t_0)@f$ on entry, the state at @f$t_1@f$ on
 *   success; unchanged on failure. @f$n@f$ elements in host memory,
 *   sharing none with the workspace, `report` or `work`.
 * @param[in] control The local step control.
 * @param[in] options The relaxation time (the Newton control is unused).
 * @param[in,out] workspace The memory of the steps; overwritten.
 * @param[out] report Set by every call that passed its checks.
 * @param[in,out] work Gains every evaluation of @f$f@f$, each accepted
 *   step and each rejected step.
 * @retval ErrorCode::kOk @f$t_1@f$ was reached.
 * @retval ErrorCode::kShape `u` does not have the workspace's @f$n@f$
 *   elements.
 * @retval ErrorCode::kMemoryAccess `u` is not in host memory.
 * @retval ErrorCode::kInvalidArgument the workspace holds no memory, `u`
 *   shares memory with it, with `report` or with `work`, the interval is
 *   not as stated, the relaxation time is not positive, or a field of
 *   `control` is outside its domain. Nothing is evaluated, written or
 *   charged.
 * @retval ErrorCode::kNumerical `control.max_attempts` attempts did not
 *   reach @f$t_1@f$, the step became too small to advance @f$t@f$, or a
 *   state had an element that is not finite.
 * @return Otherwise the failed Status of `rhs`.
 * @note Not thread-safe for the same workspace or arguments; runs on the
 *   host only.
 * @ingroup imce_kernels
 */
template <OdeRightHandSide Rhs>
[[nodiscard]] Status IntegrateHeunEulerLocal(Rhs&& rhs, double t0, double t1,
                                             const VectorView& u,
                                             const LocalStepControl& control,
                                             const OdeStepOptions& options,
                                             const TimeWorkspace& workspace,
                                             LocalStepReport& report,
                                             TimeWork& work) noexcept {
  Status status = internal_time_integrate::CheckInterval(t0, t1, u, options,
                                                         workspace, work);
  if (!status.ok()) {
    return status;
  }
  if (internal_time_step::IntersectBytes(u.data(),
                                         internal_time_step::SpanBytes(u),
                                         &report, sizeof(report))) {
    return Status(ErrorCode::kInvalidArgument,
                  "u shares memory with the report");
  }
  if (!(control.tolerance > 0.0) || !std::isfinite(control.tolerance) ||
      !(control.initial_step > 0.0) || !std::isfinite(control.initial_step) ||
      !(control.safety > 0.0) || !(control.safety <= 1.0) ||
      !(control.min_factor > 0.0) || !(control.min_factor <= 1.0) ||
      !(control.max_factor >= 1.0) || !std::isfinite(control.max_factor) ||
      control.max_attempts < 1) {
    return Status(ErrorCode::kInvalidArgument,
                  "a field of the local step control is outside its domain");
  }
  report = LocalStepReport();
  const auto no_jacobian = [](double, const VectorView&,
                              const MatrixView&) noexcept {
    return Status(ErrorCode::kInternal, "Heun-Euler has no implicit stage");
  };
  const double largest_stable =
      LargestStableExplicitStep(options.relaxation_time);
  const VectorView state = workspace.state();
  internal_time_step::CopyElements(u, state);
  double t = t0;
  double step = std::min(control.initial_step, largest_stable);
  // The end of every attempt but the last is below the ceiling: t1, or the
  // end of the attempt just rejected.
  double ceiling = t1;
  bool may_end = true;
  double step_cap = largest_stable;
  for (std::int64_t attempt = 0; attempt < control.max_attempts; ++attempt) {
    const internal_time_integrate::Attempt planned =
        internal_time_integrate::PlanAttempt(t, step, t1, ceiling, may_end,
                                             step_cap);
    if (!planned.advances) {
      return Status(ErrorCode::kNumerical,
                    "the step became too small to advance t");
    }
    const bool last = planned.last;
    const double t_next = planned.end;
    step = planned.step;
    double indicator = 0.0;
    status = internal_time_step::ComputeTrial(
        OdeMethod::kHeunEuler21, rhs, no_jacobian, t, step, t_next, state,
        options, workspace, indicator, work);
    if (!status.ok()) {
      ++work.failed_steps;
      return status;
    }
    if (AcceptLocalStep(indicator, control)) {
      internal_time_step::CopyElements(workspace.trial(), state);
      ++work.steps;
      ++report.accepted_steps;
      report.last_step = step;
      if (last) {
        internal_time_step::CopyElements(state, u);
        return Status::Ok();
      }
      t = t_next;
      ceiling = t1;
      may_end = true;
      step_cap = largest_stable;
    } else {
      ++work.rejected_steps;
      ++report.rejected_steps;
      ceiling = t_next;
      may_end = false;
      step_cap = std::fmin(largest_stable, std::nextafter(step, 0.0));
    }
    step = std::min(ProposeLocalStep(step, indicator, control), largest_stable);
  }
  return Status(ErrorCode::kNumerical,
                "local step control did not reach t1 within max_attempts");
}

}  // namespace imce

#endif  // IMCE_KERNELS_TIME_INTEGRATE_H_
