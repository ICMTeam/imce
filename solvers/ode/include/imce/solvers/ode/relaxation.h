// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief The relaxation model of solvers.ode and its entry
 *   Solve(model, strategy, context, solution), callable without the
 *   engine.
 * The model (docs/mathematics/benchmarks.md section A) is
 * @f[ u' = -\frac{u - \cos t}{\varepsilon} - \sin t, \qquad
 *     u(t_0) = u_0, \qquad t \in [t_0, t_1], @f]
 * whose solution for @f$t_0 = 0@f$ is
 * @f$\cos t + (u_0 - 1) e^{-t/\varepsilon}@f$. A strategy is one method of
 * kernels.time with @f$N@f$ uniform steps of
 * @f$\Delta t = (t_1 - t_0)/N@f$ (rounded); step @f$i@f$ starts at
 * @f$t_i = t_0 + (i/N)(t_1 - t_0)@f$ (@f$t_N = t_1@f$), as in
 * IntegrateUniform(). The solution is observed at the endpoint and, by
 * linear interpolation between the accepted levels (kernels.observe
 * SampleLinear()), at the observation times the caller gives; the step
 * observer of ADR 0013, if given, sees each accepted level. The error is
 * not assessed here: kernels.estimate does that through the observation
 * operator the caller builds on Solve().
 * @ingroup imce_solvers
 */
#ifndef IMCE_SOLVERS_ODE_RELAXATION_H_
#define IMCE_SOLVERS_ODE_RELAXATION_H_

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <span>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas1.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/algebra/dense.h"
#include "imce/kernels/algebra/newton.h"
#include "imce/kernels/observe/sample.h"
#include "imce/kernels/observe/work.h"
#include "imce/kernels/time/method.h"
#include "imce/kernels/time/step.h"

namespace imce {

/**
 * @brief The relaxation model @f$u' = -(u - \cos t)/\varepsilon - \sin t@f$
 *   on @f$[t_0, t_1]@f$ with @f$u(t_0) = u_0@f$.
 * @ingroup imce_solvers
 */
struct RelaxationModel {
  /// @f$\varepsilon > 0@f$, finite: the relaxation time. No default.
  double epsilon = std::numeric_limits<double>::quiet_NaN();
  /// @f$u_0@f$, finite.
  double initial_value = 2.0;
  /// @f$t_0@f$, finite.
  double start = 0.0;
  /// @f$t_1 > t_0@f$, finite, with @f$t_1 - t_0@f$ finite.
  double end = 1.0;
};

/**
 * @brief A numerical strategy for the relaxation model: a method of
 *   kernels.time with uniform steps.
 * @ingroup imce_solvers
 */
struct OdeStrategy {
  /// The method.
  OdeMethod method = OdeMethod::kForwardEuler;
  /// @f$N \ge 1@f$, the number of uniform steps. No default.
  std::int64_t steps = 0;
  /// The Newton control of the implicit stage (backward Euler only).
  NewtonOptions newton;
};

/**
 * @brief The function of a step observer: called with its data, the
 *   level number @f$i@f$, the time @f$t_i@f$ and a read-only copy of the
 *   state @f$u_i@f$. It cannot change the solve: the state it sees is a
 *   copy, and nothing it does is read back (R11).
 * @ingroup imce_solvers
 */
using OdeStepObserverFunction =
    void (*)(void* data, std::int64_t level, double time,
             std::span<const double> state) noexcept;

/**
 * @brief An optional step observer (ADR 0013): `notify` is called once
 *   for the initial level and once after each accepted step, in order;
 *   none when `notify` is null.
 * @ingroup imce_solvers
 */
struct OdeStepObserver {
  /// The function, or null for no observer.
  OdeStepObserverFunction notify = nullptr;
  /// Passed to `notify` unchanged.
  void* data = nullptr;
};

/**
 * @brief What Solve() observes and who watches it.
 * @ingroup imce_solvers
 */
struct OdeContext {
  /// The observation times, each in @f$[t_0, t_1]@f$, in host memory; may
  /// be empty (endpoint only).
  ArrayView<double, 1> sample_times;
  /// The step observer; none by default.
  OdeStepObserver observer;
};

/**
 * @brief The result of Solve() and its work.
 * @ingroup imce_solvers
 */
struct OdeSolution {
  /// Receives one sample per observation time (host memory, as many
  /// elements as `OdeContext::sample_times`); written only on success.
  ArrayView<double, 1> samples;
  /// @f$u_N@f$, the state at @f$t_1@f$; written only on success.
  double endpoint = std::numeric_limits<double>::quiet_NaN();
  /// Gains the work of the steps (also of a failed solve).
  TimeWork time_work;
  /// Gains the work of the sampling.
  ObserveWork observe_work;
};

namespace internal_solvers_ode_relaxation {

/**
 * @brief The right-hand side of the model.
 */
struct Rhs {
  double epsilon;  ///< @f$\varepsilon@f$.

  /**
   * @brief Writes @f$f(t, u) = -(u - \cos t)/\varepsilon - \sin t@f$.
   * @param[in] t The time.
   * @param[in] u The state (one element).
   * @param[out] f The value (one element).
   * @return OK.
   */
  Status operator()(double t, const VectorView& u,
                    const VectorView& f) const noexcept {
    f(0) = (-(u(0) - std::cos(t)) / epsilon) - std::sin(t);
    return Status::Ok();
  }
};

/**
 * @brief The Jacobian of the model, @f$-1/\varepsilon@f$.
 */
struct Jacobian {
  double epsilon;  ///< @f$\varepsilon@f$.

  /**
   * @brief Writes @f$\partial f/\partial u = -1/\varepsilon@f$.
   * @param[in] t The time (unused).
   * @param[in] u The state (unused).
   * @param[out] j The 1 x 1 Jacobian.
   * @return OK.
   */
  Status operator()(double t, const VectorView& u,
                    const MatrixView& j) const noexcept {
    static_cast<void>(t);
    static_cast<void>(u);
    j(0, 0) = -1.0 / epsilon;
    return Status::Ok();
  }
};

/**
 * @brief The time of level @f$i@f$ of @f$N@f$ uniform steps, as
 *   IntegrateUniform() computes it.
 * @param[in] model The model.
 * @param[in] level @f$i@f$, @f$0 \le i \le N@f$.
 * @param[in] steps @f$N@f$.
 * @return @f$t_0 + (i/N)(t_1 - t_0)@f$, or @f$t_1@f$ for @f$i = N@f$.
 */
[[nodiscard]] inline double LevelTime(const RelaxationModel& model,
                                      std::int64_t level,
                                      std::int64_t steps) noexcept {
  if (level == steps) {
    return model.end;
  }
  return model.start +
         ((static_cast<double>(level) / static_cast<double>(steps)) *
          (model.end - model.start));
}

/**
 * @brief Checks the model, strategy, context and solution of Solve() (see
 *   there) before any work.
 * @param[in] model The model.
 * @param[in] strategy The method and steps.
 * @param[in] context The observation times.
 * @param[in] solution The samples.
 * @return OK or the refusal.
 */
[[nodiscard]] inline Status CheckSolve(const RelaxationModel& model,
                                       const OdeStrategy& strategy,
                                       const OdeContext& context,
                                       const OdeSolution& solution) noexcept {
  // isfinite() refuses NaN before the comparison.
  if (!std::isfinite(model.epsilon) || model.epsilon <= 0.0) {
    return Status(ErrorCode::kInvalidArgument,
                  "epsilon must be positive and finite");
  }
  if (!std::isfinite(model.initial_value) || !std::isfinite(model.start) ||
      !std::isfinite(model.end) || !(model.start < model.end) ||
      !std::isfinite(model.end - model.start)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the initial value and interval must be finite and ordered");
  }
  if (!IsOdeMethod(strategy.method)) {
    return Status(ErrorCode::kInvalidArgument, "the method names no method");
  }
  // Below 2^62 levels, so N + 1 and the level buffers' byte sizes fit.
  constexpr std::int64_t kMaxSteps = std::int64_t{1} << 40;
  if (strategy.steps < 1 || strategy.steps > kMaxSteps) {
    return Status(ErrorCode::kInvalidArgument,
                  "steps must be between 1 and 2^40");
  }
  const double step =
      (model.end - model.start) / static_cast<double>(strategy.steps);
  if (!(step > 0.0)) {
    return Status(ErrorCode::kInvalidArgument, "the step underflows to zero");
  }
  if (!IsStableStep(strategy.method, step, model.epsilon)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the step is outside the method's stability predicate");
  }
  // StepOde() checks the Newton control too, but only at the first step,
  // after the observer has seen the initial level.
  const NewtonOptions& newton = strategy.newton;
  if (!DescribeOdeMethod(strategy.method).is_explicit &&
      (newton.max_iterations < 0 || !std::isfinite(newton.absolute_tolerance) ||
       newton.absolute_tolerance < 0.0 ||
       !std::isfinite(newton.relative_tolerance) ||
       newton.relative_tolerance < 0.0)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the Newton control of the implicit stage is refused");
  }
  if (solution.samples.size() != context.sample_times.size()) {
    return Status(ErrorCode::kShape,
                  "there is one sample per observation time");
  }
  if (context.sample_times.space() != MemorySpace::kHost ||
      solution.samples.space() != MemorySpace::kHost) {
    return Status(ErrorCode::kMemoryAccess,
                  "the observation times and samples must be in host memory");
  }
  for (index_t i = 0; i < context.sample_times.size(); ++i) {
    const double t = context.sample_times(i);
    if (std::isnan(t) || t < model.start || t > model.end) {
      return Status(ErrorCode::kInvalidArgument,
                    "an observation time is outside the interval");
    }
  }
  return Status::Ok();
}

/**
 * @brief A host vector over the elements of a buffer.
 * @param[in] buffer The buffer.
 * @param[in] size The number of elements viewed.
 * @return The view, or the failure of MakeArrayView().
 */
[[nodiscard]] inline Result<ArrayView<double, 1>> VectorOf(
    const Buffer<double>& buffer, extent_t size) noexcept {
  const Result<Extents<1>> extents = MakeExtents(size);
  if (!extents.ok()) {
    return extents.status();
  }
  const Result<Layout<1>> layout = MakeLayout(*extents, LayoutLeft{});
  if (!layout.ok()) {
    return layout.status();
  }
  return MakeArrayView(buffer.view(), *layout);
}

}  // namespace internal_solvers_ode_relaxation

/**
 * @brief Solves the relaxation model with a strategy (see the file
 *   description): @f$N@f$ steps of StepOde() of @f$\Delta t@f$ from
 *   @f$t_i@f$, the levels kept when observation times are given, then the
 *   samples by SampleLinear() between the levels at the times @f$t_i@f$.
 *
 * The step observer, if any, is called with the level number, @f$t_i@f$
 * and a copy of @f$u_i@f$ for @f$i = 0, \dots, N@f$, after the step that
 * reaches the level; the numbers, the samples, the endpoint and the work
 * are the same with and without it, bit for bit (R11).
 * @param[in] model The model.
 * @param[in] strategy The method and steps.
 * @param[in] context The observation times and the step observer.
 * @param[in,out] solution Receives the samples and the endpoint on success
 *   and gains the work, also on failure.
 * @retval ErrorCode::kOk the model was solved and observed.
 * @retval ErrorCode::kInvalidArgument the model or strategy is outside its
 *   domain (see RelaxationModel, OdeStrategy), @f$N > 2^{40}@f$,
 *   @f$\Delta t@f$ underflows or is outside the method's stability
 *   predicate (an explicit method with @f$\Delta t \ge 2\varepsilon@f$), an
 *   observation time is outside @f$[t_0, t_1]@f$ or not a number, or the
 *   Newton control of an implicit method has a negative iteration limit
 *   or a tolerance that is negative or not finite. Nothing is evaluated,
 *   written, charged or observed.
 * @retval ErrorCode::kShape `solution.samples` has not one element per
 *   observation time.
 * @retval ErrorCode::kMemoryAccess the times or samples are not in host
 *   memory.
 * @retval ErrorCode::kAllocation memory for the steps or levels could not
 *   be allocated.
 * @return Otherwise the failure of a step (StepOde(); kNumerical for a
 *   state that is not finite or a failed implicit stage) or of the
 *   sampling (SampleLinear()); the samples and the endpoint are then
 *   unchanged.
 * @note Not thread-safe for the same solution; runs on the host only.
 * @ingroup imce_solvers
 */
[[nodiscard]] inline Status Solve(const RelaxationModel& model,
                                  const OdeStrategy& strategy,
                                  const OdeContext& context,
                                  OdeSolution& solution) noexcept {
  namespace internal = internal_solvers_ode_relaxation;
  Status status = internal::CheckSolve(model, strategy, context, solution);
  if (!status.ok()) {
    return status;
  }
  const std::int64_t steps = strategy.steps;
  const double step = (model.end - model.start) / static_cast<double>(steps);
  const bool sampling = context.sample_times.size() > 0;
  const index_t levels = sampling ? static_cast<index_t>(steps + 1) : 1;
  Result<Buffer<double>> times =
      CreateBuffer<double>(MemorySpace::kHost, levels);
  Result<Buffer<double>> values =
      CreateBuffer<double>(MemorySpace::kHost, levels);
  Result<TimeWorkspace> workspace = CreateTimeWorkspace(
      1, std::max<std::int64_t>(1, strategy.newton.max_iterations));
  Result<Buffer<double>> state_memory =
      CreateBuffer<double>(MemorySpace::kHost, 1);
  if (!times.ok() || !values.ok() || !workspace.ok() || !state_memory.ok()) {
    return Status(ErrorCode::kAllocation, "the solve memory");
  }
  const Result<ArrayView<double, 1>> state =
      internal::VectorOf(*state_memory, 1);
  const Result<ArrayView<double, 1>> time_view =
      internal::VectorOf(*times, levels);
  if (!state.ok() || !time_view.ok()) {
    return Status(ErrorCode::kInternal, "a view of the solve memory");
  }
  const Result<Layout<2>> level_layout =
      MakeLayout(*MakeExtents(levels, extent_t{1}), LayoutRight{});
  if (!level_layout.ok()) {
    return level_layout.status();
  }
  const Result<ArrayView<double, 2>> level_view =
      MakeArrayView(values->view(), *level_layout);
  if (!level_view.ok()) {
    return level_view.status();
  }
  OdeStepOptions options;
  options.relaxation_time = model.epsilon;
  options.newton = strategy.newton;
  const internal::Rhs rhs{model.epsilon};
  const internal::Jacobian jacobian{model.epsilon};
  (*state)(0) = model.initial_value;
  const auto keep = [&](std::int64_t level) {
    const double t = internal::LevelTime(model, level, steps);
    if (sampling) {
      (*time_view)(static_cast<index_t>(level)) = t;
      (*level_view)(static_cast<index_t>(level), 0) = (*state)(0);
    }
    if (context.observer.notify != nullptr) {
      const double copy = (*state)(0);
      context.observer.notify(context.observer.data, level, t,
                              std::span<const double>(&copy, 1));
    }
  };
  keep(0);
  // StepOde() charges each step's work, also a failed one's.
  for (std::int64_t i = 0; i < steps; ++i) {
    status = StepOde(strategy.method, rhs, jacobian,
                     internal::LevelTime(model, i, steps), step, *state,
                     options, *workspace, nullptr, solution.time_work);
    if (!status.ok()) {
      break;
    }
    keep(i + 1);
  }
  if (!status.ok()) {
    return status;
  }
  if (sampling) {
    status = SampleLinear(*time_view, *level_view, 0, context.sample_times,
                          solution.samples, solution.observe_work);
    if (!status.ok()) {
      return status;
    }
  }
  solution.endpoint = (*state)(0);
  return Status::Ok();
}

}  // namespace imce

#endif  // IMCE_SOLVERS_ODE_RELAXATION_H_
