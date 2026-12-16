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
 * kernels.time (forward Euler, order 1, method card ode.forward_euler;
 * backward Euler, order 1, ode.backward_euler; Heun-Euler 2(1), order 2,
 * ode.heun_euler_21; cards in catalog/methods/ode) with @f$N@f$ uniform
 * steps of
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
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <utility>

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
#include "imce/kernels/algebra/work.h"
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
 *   state @f$u_i@f$, valid only until the call returns. It cannot change the
 * solve: the state it sees is a copy, and nothing it does is read back (R11).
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
 * @brief The bytes of the memory a view spans.
 * @param[in] view The view.
 * @return The bytes of its elements' range (View), 0 for none.
 */
[[nodiscard]] inline std::size_t SpanBytes(
    const ArrayView<double, 1>& view) noexcept {
  return static_cast<std::size_t>(view.elements().size()) * sizeof(double);
}

/**
 * @brief Whether two ranges of bytes intersect.
 * @param[in] a The first byte of one range.
 * @param[in] a_bytes Its length in bytes.
 * @param[in] b The first byte of the other range.
 * @param[in] b_bytes Its length in bytes.
 * @return Whether both are non-empty and intersect.
 */
[[nodiscard]] inline bool IntersectBytes(const void* a, std::size_t a_bytes,
                                         const void* b,
                                         std::size_t b_bytes) noexcept {
  if (a_bytes == 0 || b_bytes == 0 || a == nullptr || b == nullptr) {
    return false;
  }
  // Compared as integers: the ranges may belong to different objects.
  const auto a_begin = reinterpret_cast<std::uintptr_t>(a);
  const auto b_begin = reinterpret_cast<std::uintptr_t>(b);
  return a_begin < b_begin + b_bytes && b_begin < a_begin + a_bytes;
}

/**
 * @brief Whether the work of a solve fits its counters.
 *
 * A step charges each counter of TimeWork at most @f$B@f$: @f$B = 2@f$
 * for an explicit method (two right-hand sides of Heun-Euler), and
 * @f$B = m + 1@f$ for backward Euler with @f$m@f$ Newton iterations
 * (@f$m + 1@f$ residuals, right-hand sides, Jacobians and linear solves
 * of one unknown). The sampling charges @f$N + 1@f$ values read, one
 * sample per time and one call.
 * @param[in] strategy The method, @f$N@f$ and @f$m@f$.
 * @param[in] solution The work so far.
 * @param[in] sampling Whether there are observation times.
 * @return Whether @f$N B@f$ fits and every counter has room for it.
 */
[[nodiscard]] inline bool HasRoom(const OdeStrategy& strategy,
                                  const OdeSolution& solution,
                                  bool sampling) noexcept {
  constexpr std::int64_t kMax = std::numeric_limits<std::int64_t>::max();
  std::int64_t per_step = 2;
  if (!DescribeOdeMethod(strategy.method).is_explicit) {
    per_step = strategy.newton.max_iterations < kMax
                   ? strategy.newton.max_iterations + 1
                   : kMax;
  }
  if (per_step > kMax / strategy.steps) {
    return false;
  }
  const std::int64_t bound = per_step * strategy.steps;
  const TimeWork& w = solution.time_work;
  const AlgebraWork& a = w.algebra;
  for (const std::int64_t count :
       {w.rhs_evaluations, w.jacobian_evaluations, w.steps, w.rejected_steps,
        w.failed_steps, a.residual_evaluations, a.jacobian_evaluations,
        a.linear_solves, a.linear_unknowns, a.newton_iterations,
        a.nonlinear_solves, a.failed_nonlinear_solves}) {
    if (count > kMax - bound) {
      return false;
    }
  }
  if (!sampling) {
    return true;
  }
  constexpr std::uint64_t kMaxCount = std::numeric_limits<std::uint64_t>::max();
  const ObserveWork& o = solution.observe_work;
  const auto read = static_cast<std::uint64_t>(strategy.steps) + 1;
  const auto written = static_cast<std::uint64_t>(solution.samples.size());
  return read <= kMaxCount - o.values_read &&
         written <= kMaxCount - o.samples && o.calls < kMaxCount &&
         o.failed_calls < kMaxCount;
}

/**
 * @brief Checks the model and strategy of Solve() (see there).
 * @param[in] model The model.
 * @param[in] strategy The method, steps and Newton control.
 * @return OK or the refusal.
 */
[[nodiscard]] inline Status CheckProblem(const RelaxationModel& model,
                                         const OdeStrategy& strategy) noexcept {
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
  return Status::Ok();
}

/**
 * @brief Checks the observation times and samples of Solve() (see there).
 * @param[in] model The model.
 * @param[in] context The observation times.
 * @param[in] solution The samples.
 * @return OK or the refusal.
 */
[[nodiscard]] inline Status CheckObservation(
    const RelaxationModel& model, const OdeContext& context,
    const OdeSolution& solution) noexcept {
  if (solution.samples.size() != context.sample_times.size()) {
    return Status(ErrorCode::kShape,
                  "there is one sample per observation time");
  }
  if (context.sample_times.space() != MemorySpace::kHost ||
      solution.samples.space() != MemorySpace::kHost) {
    return Status(ErrorCode::kMemoryAccess,
                  "the observation times and samples must be in host memory");
  }
  const std::size_t sample_bytes = SpanBytes(solution.samples);
  const double* const samples = solution.samples.elements().data();
  if (IntersectBytes(samples, sample_bytes,
                     context.sample_times.elements().data(),
                     SpanBytes(context.sample_times)) ||
      IntersectBytes(samples, sample_bytes, &solution, sizeof(solution))) {
    return Status(ErrorCode::kInvalidArgument,
                  "the samples share memory with the observation times or "
                  "the solution");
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
 * @brief Checks the times of every step of Solve() (see there).
 * @param[in] model The model.
 * @param[in] strategy The steps.
 * @param[in] sampling Whether there are observation times.
 * @return OK or the refusal.
 */
[[nodiscard]] inline Status CheckLevels(const RelaxationModel& model,
                                        const OdeStrategy& strategy,
                                        bool sampling) noexcept {
  // Every step's times, as StepOde() checks them one step at a time: the
  // end of its stages t_i + dt finite; with observation times, the levels
  // increasing, as SampleLinear() requires.
  const std::int64_t steps = strategy.steps;
  const double step = (model.end - model.start) / static_cast<double>(steps);
  for (std::int64_t i = 0; i < steps; ++i) {
    const double t = LevelTime(model, i, steps);
    if (!std::isfinite(t + step) ||
        (sampling && !(t < LevelTime(model, i + 1, steps)))) {
      return Status(ErrorCode::kInvalidArgument,
                    "the level times do not increase or a stage time "
                    "overflows");
    }
  }
  return Status::Ok();
}

/**
 * @brief Checks the model, strategy, context and solution of Solve() (see
 *   there) before any work.
 * @param[in] model The model.
 * @param[in] strategy The method and steps.
 * @param[in] context The observation times.
 * @param[in] solution The samples and the work so far.
 * @return OK or the refusal.
 */
[[nodiscard]] inline Status CheckSolve(const RelaxationModel& model,
                                       const OdeStrategy& strategy,
                                       const OdeContext& context,
                                       const OdeSolution& solution) noexcept {
  Status status = CheckProblem(model, strategy);
  if (!status.ok()) {
    return status;
  }
  status = CheckObservation(model, context, solution);
  if (!status.ok()) {
    return status;
  }
  const bool sampling = context.sample_times.size() > 0;
  status = CheckLevels(model, strategy, sampling);
  if (!status.ok()) {
    return status;
  }
  if (!HasRoom(strategy, solution, sampling)) {
    return Status(ErrorCode::kOverflow, "the work counts would overflow");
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

/**
 * @brief The memory of Solve(): the level times and values, a copy of the
 *   observation times, the state and the step workspace, with host views.
 */
struct SolveMemory {
  Buffer<double> time_memory;   ///< The level times.
  Buffer<double> level_memory;  ///< The level values.
  Buffer<double> at_memory;     ///< The copy of the observation times.
  Buffer<double> state_memory;  ///< The state.
  TimeWorkspace workspace;      ///< The memory of the steps.
  ArrayView<double, 1> times;   ///< The level times.
  ArrayView<double, 2> levels;  ///< The level values, (levels x 1).
  ArrayView<double, 1> at;      ///< The copy of the observation times.
  ArrayView<double, 1> state;   ///< The state.
};

/**
 * @brief Allocates the memory of Solve().
 * @param[in] levels The levels kept (@f$N + 1@f$ when sampling, else 1).
 * @param[in] observations The observation times.
 * @param[in] is_explicit Whether the method is explicit; only backward
 *   Euler uses the Newton workspace, sized for its iteration limit.
 * @param[in] max_iterations The Newton iteration limit.
 * @param[out] memory Receives the memory.
 * @return OK, or the failure of an allocation or a view.
 */
[[nodiscard]] inline Status AllocateSolveMemory(index_t levels,
                                                index_t observations,
                                                bool is_explicit,
                                                std::int64_t max_iterations,
                                                SolveMemory& memory) noexcept {
  Buffer<double>* const buffers[] = {&memory.time_memory, &memory.level_memory,
                                     &memory.at_memory, &memory.state_memory};
  const index_t sizes[] = {levels, levels, std::max<index_t>(1, observations),
                           1};
  for (std::size_t i = 0; i < 4; ++i) {
    Result<Buffer<double>> buffer =
        CreateBuffer<double>(MemorySpace::kHost, sizes[i]);
    if (!buffer.ok()) {
      return buffer.status();
    }
    *buffers[i] = std::move(buffer).value();
  }
  Result<TimeWorkspace> workspace = CreateTimeWorkspace(
      1, is_explicit ? 1 : std::max<std::int64_t>(1, max_iterations));
  if (!workspace.ok()) {
    return workspace.status();
  }
  memory.workspace = std::move(workspace).value();
  ArrayView<double, 1>* const views[] = {&memory.times, &memory.at,
                                         &memory.state};
  const Buffer<double>* const sources[] = {
      &memory.time_memory, &memory.at_memory, &memory.state_memory};
  const index_t lengths[] = {levels, observations, 1};
  for (std::size_t i = 0; i < 3; ++i) {
    Result<ArrayView<double, 1>> view = VectorOf(*sources[i], lengths[i]);
    if (!view.ok()) {
      return view.status();
    }
    *views[i] = *view;
  }
  const Result<Extents<2>> extents = MakeExtents(levels, extent_t{1});
  if (!extents.ok()) {
    return extents.status();
  }
  const Result<Layout<2>> layout = MakeLayout(*extents, LayoutRight{});
  if (!layout.ok()) {
    return layout.status();
  }
  const Result<ArrayView<double, 2>> level_view =
      MakeArrayView(memory.level_memory.view(), *layout);
  if (!level_view.ok()) {
    return level_view.status();
  }
  memory.levels = *level_view;
  return Status::Ok();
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
 * reaches the level. Before the first call, Solve() copies the model, the
 * strategy, the context and the observation times; the solve reads only
 * those copies and its own memory, so an observer that changes the
 * caller's model, strategy, context or times changes nothing. The
 * observer must not write to `solution` (Solve() writes its samples and
 * endpoint and charges its work), must not change the floating-point
 * environment, must not call Solve() with the same solution, and its data
 * must outlive the call. Under these conditions the samples, the endpoint
 * and the work are the same with and without it, bit for bit (R11).
 * @param[in] model The model.
 * @param[in] strategy The method and steps.
 * @param[in] context The observation times and the step observer.
 * @param[in,out] solution Receives the samples and the endpoint on success
 *   and gains the work, also on failure.
 * @retval ErrorCode::kOk the model was solved and observed.
 * @retval ErrorCode::kInvalidArgument the model or strategy is outside its
 *   domain (see RelaxationModel, OdeStrategy), @f$N > 2^{40}@f$,
 *   @f$\Delta t@f$ underflows or is outside the method's stability
 *   predicate (an explicit method with @f$\Delta t \ge 2\varepsilon@f$),
 *   the Newton control of an implicit method has a negative iteration
 *   limit or a tolerance that is negative or not finite, the samples
 *   share memory with the observation times or with `solution`, an
 *   observation time is outside @f$[t_0, t_1]@f$ or not a number, a stage
 *   time @f$t_i + \Delta t@f$ overflows, or (with observation times) two
 *   level times round to the same value.
 * @retval ErrorCode::kShape `solution.samples` has not one element per
 *   observation time.
 * @retval ErrorCode::kMemoryAccess the times or samples are not in host
 *   memory.
 * @retval ErrorCode::kOverflow the work could overflow a counter of
 *   `solution` (see the bound of internal_solvers_ode_relaxation::HasRoom).
 * @return For each refusal above nothing is evaluated, written, charged
 *   or observed. Otherwise the failure of an allocation (CreateBuffer(),
 *   CreateTimeWorkspace(); nothing evaluated, charged or observed), of a
 *   step (StepOde(); kNumerical for a state that is not finite or a failed
 *   implicit stage) or of the sampling (SampleLinear()); the samples and
 *   the endpoint are then unchanged.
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
  // The solve reads these copies only (see the observer's conditions).
  const RelaxationModel m = model;
  const OdeStrategy s = strategy;
  const OdeStepObserver observer = context.observer;
  const ArrayView<double, 1> samples = solution.samples;
  const std::int64_t steps = s.steps;
  const double step = (m.end - m.start) / static_cast<double>(steps);
  const index_t observations = context.sample_times.size();
  const bool sampling = observations > 0;
  const index_t levels = sampling ? static_cast<index_t>(steps + 1) : 1;
  internal::SolveMemory memory;
  status = internal::AllocateSolveMemory(
      levels, observations, DescribeOdeMethod(s.method).is_explicit,
      s.newton.max_iterations, memory);
  if (!status.ok()) {
    return status;
  }
  const ArrayView<double, 1> state = memory.state;
  const ArrayView<double, 1> time_view = memory.times;
  const ArrayView<double, 2> level_view = memory.levels;
  const ArrayView<double, 1> at = memory.at;
  for (index_t k = 0; k < observations; ++k) {
    at(k) = context.sample_times(k);
  }
  OdeStepOptions options;
  options.relaxation_time = m.epsilon;
  options.newton = s.newton;
  const internal::Rhs rhs{m.epsilon};
  const internal::Jacobian jacobian{m.epsilon};
  state(0) = m.initial_value;
  const auto keep = [&](std::int64_t level) {
    const double t = internal::LevelTime(m, level, steps);
    if (sampling) {
      time_view(static_cast<index_t>(level)) = t;
      level_view(static_cast<index_t>(level), 0) = state(0);
    }
    if (observer.notify != nullptr) {
      const double copy = state(0);
      observer.notify(observer.data, level, t,
                      std::span<const double>(&copy, 1));
    }
  };
  keep(0);
  // StepOde() charges each step's work, also a failed one's.
  for (std::int64_t i = 0; i < steps; ++i) {
    status =
        StepOde(s.method, rhs, jacobian, internal::LevelTime(m, i, steps), step,
                state, options, memory.workspace, nullptr, solution.time_work);
    if (!status.ok()) {
      return status;
    }
    keep(i + 1);
  }
  if (sampling) {
    status = SampleLinear(time_view, level_view, 0, at, samples,
                          solution.observe_work);
    if (!status.ok()) {
      return status;
    }
  }
  solution.endpoint = state(0);
  return Status::Ok();
}

}  // namespace imce

#endif  // IMCE_SOLVERS_ODE_RELAXATION_H_
