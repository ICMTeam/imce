// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief One step of forward Euler, backward Euler or Heun-Euler 2(1) for
 *   @f$u' = f(t, u)@f$ with @f$n@f$ unknowns in host memory, with the
 *   stability predicate enforced and every evaluation charged.
 * Written from the mathematics (method.h). From @f$u_n@f$ at @f$t@f$ with
 * step @f$\Delta t@f$:
 * - forward Euler: @f$u_{n+1} = u_n + \Delta t\, f(t, u_n)@f$;
 * - backward Euler: @f$u_{n+1}@f$ solves
 *   @f$G(v) = v - u_n - \Delta t\, f(t + \Delta t, v) = 0@f$ by SolveNewton()
 *   from @f$v_0 = u_n@f$, with @f$G'(v) = I - \Delta t\, J_f(t + \Delta t,
 *   v)@f$ (the implicit stage is supplied with the residual @f$f@f$ and its
 *   Jacobian @f$J_f@f$, and its solves are charged);
 * - Heun-Euler 2(1): @f$k_1 = f(t, u_n)@f$, the predictor
 *   @f$\tilde u = u_n + \Delta t\, k_1@f$ (the embedded order-1 solution),
 *   @f$k_2 = f(t + \Delta t, \tilde u)@f$ and @f$u_{n+1} = u_n +
 *   (\Delta t/2)(k_1 + k_2)@f$ (the increment rounded once, as
 *   internal_time_step::HalfStepTimesSum() states); its local error indicator
 * is
 *   @f$\max_i |u_{n+1,i} - \tilde u_i|@f$, an estimate of the local error
 *   of the embedded solution for step control only: it is not the error of
 *   @f$u_{n+1}@f$ and not a global error (E5).
 *
 * The state is advanced in place and written once, on success: a step
 * that fails leaves it unchanged.
 *
 * The callbacks (the right-hand side and its Jacobian) report failure by
 * their Status and do not throw: the concepts OdeRightHandSide and
 * OdeJacobian require them to be nothrow-invocable (declared `noexcept`)
 * with exactly the argument types the steps pass (the time as a prvalue
 * double, the vectors and matrix as const lvalue views), so no exception
 * reaches the steps (docs/CODING_STANDARD.md section 3.8).
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_TIME_STEP_H_
#define IMCE_KERNELS_TIME_STEP_H_

#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <type_traits>
#include <utility>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas1.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/algebra/newton.h"
#include "imce/kernels/algebra/work.h"
#include "imce/kernels/time/method.h"

namespace imce {

/**
 * @brief A right-hand side @f$f@f$: called as `rhs(t, u, f)`, it writes
 *   @f$f(t, u)@f$ into `f` (both of @f$n@f$ elements in host memory) and
 *   returns a Status; a failed Status ends the step and is returned by
 *   it. It is nothrow-invocable (declared `noexcept`).
 * @ingroup imce_kernels
 */
template <typename F>
concept OdeRightHandSide =
    std::is_nothrow_invocable_v<F&, double, const VectorView&,
                                const VectorView&> &&
    std::same_as<
        std::invoke_result_t<F&, double, const VectorView&, const VectorView&>,
        Status>;

/**
 * @brief The Jacobian @f$J_f = \partial f/\partial u@f$: called as
 *   `jacobian(t, u, j)`, it writes @f$J_f(t, u)@f$ into the @f$n \times
 *   n@f$ matrix `j` (in host memory, @f$j(r, c) = \partial f_r/\partial
 *   u_c@f$; every entry must be written) and returns a Status; a failed
 *   Status ends the step and is returned by it. Only backward Euler calls
 *   it. It is nothrow-invocable (declared `noexcept`).
 * @ingroup imce_kernels
 */
template <typename F>
concept OdeJacobian =
    std::is_nothrow_invocable_v<F&, double, const VectorView&,
                                const MatrixView&> &&
    std::same_as<
        std::invoke_result_t<F&, double, const VectorView&, const MatrixView&>,
        Status>;

/**
 * @brief The work of kernels.time, raw counts for the work model; work
 *   done is charged also when the call then fails, and a call refused by
 *   its checks charges nothing.
 * @ingroup imce_kernels
 */
struct TimeWork {
  /// Evaluations of the right-hand side @f$f@f$ (those inside the Newton
  /// iterations of backward Euler included).
  std::int64_t rhs_evaluations = 0;
  /// Evaluations of the Jacobian @f$J_f@f$.
  std::int64_t jacobian_evaluations = 0;
  /// Steps taken: steps that completed and advanced the state.
  std::int64_t steps = 0;
  /// Steps computed and then rejected by local step control
  /// (integrate.h).
  std::int64_t rejected_steps = 0;
  /// Steps that started (passed their checks) and failed.
  std::int64_t failed_steps = 0;
  /// The work of the implicit stages: the residual @f$G@f$ and Jacobian
  /// @f$G'@f$ evaluations, linear solves and Newton iterations.
  AlgebraWork algebra;
};

/**
 * @brief The options of one step.
 * @ingroup imce_kernels
 */
struct OdeStepOptions {
  /// @f$\varepsilon > 0@f$, the problem's relaxation time (its fastest
  /// decay time; @f$+\infty@f$ for none), on which the stability predicate
  /// is evaluated (IsStableStep()). There is no default: NaN is refused.
  double relaxation_time = std::numeric_limits<double>::quiet_NaN();
  /// The convergence control of the implicit stage (backward Euler).
  NewtonOptions newton;
};

class TimeWorkspace;

namespace internal_time_step {
struct TimeWorkspaceAccess;
}  // namespace internal_time_step

/**
 * @brief The memory of the steps and integrations of kernels.time for
 *   @f$n@f$ unknowns: two stage vectors, a trial state, a state, and the
 *   NewtonWorkspace of the implicit stage, all in host memory.
 * Move-only. Made by CreateTimeWorkspace(). A default-constructed or
 * moved-from workspace holds no memory and the steps refuse it.
 * @ingroup imce_kernels
 */
class TimeWorkspace {
 public:
  TimeWorkspace() noexcept = default;

  /// @brief @f$n@f$. @return The number of unknowns.
  [[nodiscard]] extent_t unknowns() const noexcept { return trial_.size(); }
  /// @brief Whether it holds memory. @return False when default-constructed
  ///   or moved from.
  [[nodiscard]] bool holds_memory() const noexcept {
    return newton_.residual_norms().size() > 0;
  }
  /// @brief The first stage vector. @return A view of @f$n@f$ elements.
  [[nodiscard]] VectorView stage1() const noexcept { return stage1_.view(); }
  /// @brief The second stage vector. @return A view of @f$n@f$ elements.
  [[nodiscard]] VectorView stage2() const noexcept { return stage2_.view(); }
  /// @brief The trial state of a step. @return A view of @f$n@f$ elements.
  [[nodiscard]] VectorView trial() const noexcept { return trial_.view(); }
  /// @brief The state of an integration (integrate.h). @return A view of
  ///   @f$n@f$ elements.
  [[nodiscard]] VectorView state() const noexcept { return state_.view(); }
  /// @brief The workspace of the implicit stage. @return It.
  [[nodiscard]] const NewtonWorkspace& newton() const noexcept {
    return newton_;
  }

 private:
  friend struct internal_time_step::TimeWorkspaceAccess;

  Array<double, 1> stage1_;
  Array<double, 1> stage2_;
  Array<double, 1> trial_;
  Array<double, 1> state_;
  NewtonWorkspace newton_;
};

namespace internal_time_step {

/**
 * @brief Allocates the members of a TimeWorkspace for
 *   CreateTimeWorkspace().
 * @ingroup imce_kernels
 */
struct TimeWorkspaceAccess {
  /**
   * @brief Allocates every member of `made` in host memory.
   * @param[out] made A default-constructed workspace.
   * @param[in] vector The extents of the vectors, @f$n@f$.
   * @param[in] newton The workspace of the implicit stage.
   * @return OK, or the failure of an allocation.
   */
  static Status Allocate(TimeWorkspace& made, const Extents<1>& vector,
                         NewtonWorkspace&& newton) noexcept {
    Array<double, 1>* const members[] = {&made.stage1_, &made.stage2_,
                                         &made.trial_, &made.state_};
    for (Array<double, 1>* member : members) {
      Result<Array<double, 1>> array =
          CreateArray<double>(MemorySpace::kHost, vector);
      if (!array.ok()) {
        return array.status();
      }
      *member = std::move(array).value();
    }
    made.newton_ = std::move(newton);
    return Status::Ok();
  }
};

}  // namespace internal_time_step

/**
 * @brief Allocates a TimeWorkspace.
 * @param[in] unknowns @f$n \ge 0@f$.
 * @param[in] newton_capacity The most Newton iterations of an implicit
 *   stage, @f$\ge 1@f$ (OdeStepOptions::newton.max_iterations may not
 *   exceed it).
 * @return The workspace.
 * @retval ErrorCode::kShape `unknowns` is negative.
 * @retval ErrorCode::kInvalidArgument `newton_capacity` is below 1.
 * @retval ErrorCode::kOverflow As CreateNewtonWorkspace().
 * @retval ErrorCode::kAllocation memory could not be allocated.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Result<TimeWorkspace> CreateTimeWorkspace(
    extent_t unknowns, std::int64_t newton_capacity) noexcept {
  if (unknowns < 0) {
    return Status(ErrorCode::kShape, "the unknowns must not be negative");
  }
  if (newton_capacity < 1) {
    return Status(ErrorCode::kInvalidArgument,
                  "the Newton capacity must be at least 1");
  }
  const Result<Extents<1>> vector = MakeExtents(unknowns);
  if (!vector.ok()) {
    return vector.status();
  }
  Result<NewtonWorkspace> newton =
      CreateNewtonWorkspace(unknowns, newton_capacity);
  if (!newton.ok()) {
    return newton.status();
  }
  TimeWorkspace made;
  const Status status = internal_time_step::TimeWorkspaceAccess::Allocate(
      made, *vector, std::move(newton).value());
  if (!status.ok()) {
    return status;
  }
  return made;
}

namespace internal_time_step {

/**
 * @brief Whether two ranges of bytes share an address.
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
 * @brief The bytes a vector's layout spans.
 * @param[in] v The vector.
 * @return Its required span times the size of a double.
 */
[[nodiscard]] inline std::size_t SpanBytes(const VectorView& v) noexcept {
  return static_cast<std::size_t>(v.layout().required_span()) * sizeof(double);
}

/**
 * @brief The bytes a matrix's layout spans.
 * @param[in] a The matrix.
 * @return Its required span times the size of a double.
 */
[[nodiscard]] inline std::size_t SpanBytes(const MatrixView& a) noexcept {
  return static_cast<std::size_t>(a.layout().required_span()) * sizeof(double);
}

/**
 * @brief Whether a range of bytes shares an address with a TimeWorkspace:
 *   the workspace object, its Newton workspace or any of their memory.
 * @param[in] object The first byte of the range.
 * @param[in] bytes Its length in bytes.
 * @param[in] workspace The workspace.
 * @return Whether they intersect.
 */
[[nodiscard]] inline bool SharesWorkspaceBytes(
    const void* object, std::size_t bytes,
    const TimeWorkspace& workspace) noexcept {
  const NewtonWorkspace& newton = workspace.newton();
  if (IntersectBytes(object, bytes, &workspace, sizeof(workspace)) ||
      IntersectBytes(object, bytes, &newton, sizeof(newton))) {
    return true;
  }
  const VectorView vectors[] = {workspace.stage1(), workspace.stage2(),
                                workspace.trial(),  workspace.state(),
                                newton.iterate(),   newton.residual(),
                                newton.step(),      newton.residual_norms()};
  for (const VectorView& v : vectors) {
    if (IntersectBytes(object, bytes, v.data(), SpanBytes(v))) {
      return true;
    }
  }
  const MatrixView j = newton.jacobian();
  return IntersectBytes(object, bytes, j.data(), SpanBytes(j));
}

/**
 * @brief A time as the callbacks receive it: a prvalue double, the type the
 *   concepts OdeRightHandSide and OdeJacobian check.
 * @param[in] t The time.
 * @return A copy of it.
 */
[[nodiscard]] constexpr double Prvalue(double t) noexcept { return t; }

/**
 * @brief Whether a Newton tolerance is valid.
 * @param[in] value The tolerance.
 * @return Whether it is finite and not negative.
 */
[[nodiscard]] inline bool IsNewtonTolerance(double value) noexcept {
  return std::isfinite(value) && value >= 0.0;
}

/**
 * @brief Whether a vector shares memory with a TimeWorkspace.
 * @param[in] u The vector.
 * @param[in] workspace The workspace.
 * @return Whether `u` intersects any of the workspace's memory.
 */
[[nodiscard]] inline bool SharesWorkspace(
    const VectorView& u, const TimeWorkspace& workspace) noexcept {
  return SharesWorkspaceBytes(u.data(), SpanBytes(u), workspace);
}

/**
 * @brief Whether every element of a host vector is finite.
 * @param[in] v The vector.
 * @return Whether no element is infinite or NaN.
 */
[[nodiscard]] inline bool AllFinite(const VectorView& v) noexcept {
  for (index_t i = 0; i < v.size(); ++i) {
    if (!std::isfinite(v(i))) {
      return false;
    }
  }
  return true;
}

/**
 * @brief Heun's increment @f$\Delta t\,(a + b)/2@f$, rounded once.
 *
 * The sum @f$s = a + b@f$ is rounded first (if it overflows while a and b
 * are finite, @f$s = a/2 + b/2@f$, exact halves rounded once, and no halving
 * follows). Then @f$\Delta t\,s/2@f$ is rounded once to the nearest double,
 * ties to even, also where it is subnormal: the step is not halved and the
 * slopes are not averaged first, either of which could underflow early.
 * The significands are multiplied in the normal range; where the result is
 * subnormal the second rounding is corrected with the exact error of the
 * first (std::fma). A zero or non-finite factor gives @f$\Delta t\,s/2@f$
 * as plain arithmetic does.
 * @param[in] step @f$\Delta t@f$.
 * @param[in] a The first slope.
 * @param[in] b The second slope.
 * @return The increment.
 */
[[nodiscard]] inline double HalfStepTimesSum(double step, double a,
                                             double b) noexcept {
  double sum = a + b;
  int halve = -1;
  if (std::isinf(sum) && std::isfinite(a) && std::isfinite(b)) {
    // |a + b| > DBL_MAX makes |a|, |b| >= 2^970: the halves are exact.
    sum = (0.5 * a) + (0.5 * b);
    halve = 0;
  }
  if (!std::isfinite(step) || !std::isfinite(sum) || step == 0.0 ||
      sum == 0.0) {
    return std::ldexp(step * sum, halve);
  }
  int step_exponent = 0;
  int sum_exponent = 0;
  const double step_fraction = std::frexp(step, &step_exponent);
  const double sum_fraction = std::frexp(sum, &sum_exponent);
  const int exponent = step_exponent + sum_exponent + halve;
  // In [1/4, 1): one rounding in the normal range, its error exact.
  const double product = step_fraction * sum_fraction;
  const double error = std::fma(step_fraction, sum_fraction, -product);
  double result = std::ldexp(product, exponent);
  // Below the normal range ldexp rounds again. Where the rounded product
  // lies half way between two results the exact one does not, unless its
  // error is zero: move to the result on the side of the error.
  const double back = std::ldexp(result, -exponent);
  const double gap = product - back;
  if (error != 0.0 && gap != 0.0 && std::isfinite(gap)) {
    const double half_spacing =
        std::ldexp(std::numeric_limits<double>::denorm_min(), -exponent - 1);
    if (std::fabs(gap) == half_spacing && (gap > 0.0) == (error > 0.0)) {
      result = std::nextafter(
          result, (gap > 0.0) ? std::numeric_limits<double>::infinity()
                              : -std::numeric_limits<double>::infinity());
    }
  }
  return result;
}

/**
 * @brief Copies one host vector into another of the same size.
 * @param[in] from The source.
 * @param[in] to The destination.
 */
inline void CopyElements(const VectorView& from,
                         const VectorView& to) noexcept {
  for (index_t i = 0; i < from.size(); ++i) {
    to(i) = from(i);
  }
}

/**
 * @brief The checks of a step before any work.
 * @param[in] method The method.
 * @param[in] t The time.
 * @param[in] step The step.
 * @param[in] t_last The latest time a stage is evaluated at (t + step for
 *   one step, t1 for a uniform integration).
 * @param[in] u The state.
 * @param[in] options The options.
 * @param[in] workspace The workspace.
 * @param[in] work The work (only its address is used).
 * @return OK, or the refusal StepOde() documents.
 */
[[nodiscard]] inline Status CheckStep(OdeMethod method, double t, double step,
                                      double t_last, const VectorView& u,
                                      const OdeStepOptions& options,
                                      const TimeWorkspace& workspace,
                                      const TimeWork& work) noexcept {
  if (!IsOdeMethod(method)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the method is not a value of OdeMethod");
  }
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
                  "kernels.time steps in host memory; copy u to the host");
  }
  if (SharesWorkspace(u, workspace)) {
    return Status(ErrorCode::kInvalidArgument,
                  "u shares memory with the workspace");
  }
  if (IntersectBytes(u.data(), SpanBytes(u), &work, sizeof(work))) {
    return Status(ErrorCode::kInvalidArgument, "u shares memory with the work");
  }
  if (!std::isfinite(t) || !(step > 0.0) || !std::isfinite(step) ||
      !std::isfinite(t_last)) {
    return Status(ErrorCode::kInvalidArgument,
                  "t, the step and the time of the new state must be finite "
                  "and the step positive");
  }
  if (!IsRelaxationTime(options.relaxation_time)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the relaxation time must be positive (+inf for none)");
  }
  if (!IsStableStep(method, step, options.relaxation_time)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the step is outside the method's stability predicate "
                  "r = dt/epsilon < 2");
  }
  if (method == OdeMethod::kBackwardEuler &&
      (options.newton.max_iterations < 0 ||
       options.newton.max_iterations > workspace.newton().capacity())) {
    return Status(ErrorCode::kInvalidArgument,
                  "newton.max_iterations must be between 0 and the "
                  "workspace's Newton capacity");
  }
  if (method == OdeMethod::kBackwardEuler &&
      (!IsNewtonTolerance(options.newton.absolute_tolerance) ||
       !IsNewtonTolerance(options.newton.relative_tolerance))) {
    return Status(ErrorCode::kInvalidArgument,
                  "the Newton tolerances must be finite and not negative");
  }
  return Status::Ok();
}

/**
 * @brief Forward Euler into the trial state, after the checks.
 * @param[in] rhs As in StepOde().
 * @param[in] t As in StepOde().
 * @param[in] step As in StepOde().
 * @param[in] u As in StepOde(); read only.
 * @param[in] workspace As in StepOde().
 * @param[in,out] work As in StepOde().
 * @return OK with @f$u_{n+1}@f$ in `workspace.trial()`, or the failure.
 */
template <typename Rhs>
[[nodiscard]] Status ForwardEulerTrial(Rhs& rhs, double t, double step,
                                       const VectorView& u,
                                       const TimeWorkspace& workspace,
                                       TimeWork& work) noexcept {
  const VectorView k1 = workspace.stage1();
  const VectorView trial = workspace.trial();
  ++work.rhs_evaluations;
  Status status = rhs(Prvalue(t), std::as_const(u), std::as_const(k1));
  if (!status.ok()) {
    return status;
  }
  for (index_t i = 0; i < u.size(); ++i) {
    trial(i) = u(i) + (step * k1(i));
  }
  return Status::Ok();
}

/**
 * @brief Heun-Euler 2(1) into the trial state, after the checks.
 * @param[in] rhs As in StepOde().
 * @param[in] t As in StepOde().
 * @param[in] step As in StepOde().
 * @param[in] t_next The time of the new state, @f$t + \Delta t@f$ up to
 *   rounding, at which the second stage is evaluated.
 * @param[in] u As in StepOde(); read only.
 * @param[in] workspace As in StepOde().
 * @param[out] indicator The local error indicator.
 * @param[in,out] work As in StepOde().
 * @return OK with @f$u_{n+1}@f$ in `workspace.trial()`, or the failure.
 */
template <typename Rhs>
[[nodiscard]] Status HeunEulerTrial(Rhs& rhs, double t, double step,
                                    double t_next, const VectorView& u,
                                    const TimeWorkspace& workspace,
                                    double& indicator,
                                    TimeWork& work) noexcept {
  const VectorView k1 = workspace.stage1();
  const VectorView k2 = workspace.stage2();
  const VectorView trial = workspace.trial();
  // The predictor (the embedded order-1 solution) goes into the trial
  // state, k2 = f(t + dt, predictor), then the trial state becomes Heun's.
  Status status = ForwardEulerTrial(rhs, t, step, u, workspace, work);
  if (!status.ok()) {
    return status;
  }
  ++work.rhs_evaluations;
  status = rhs(Prvalue(t_next), std::as_const(trial), std::as_const(k2));
  if (!status.ok()) {
    return status;
  }
  double largest = 0.0;
  for (index_t i = 0; i < u.size(); ++i) {
    const double predictor = trial(i);
    trial(i) = u(i) + HalfStepTimesSum(step, k1(i), k2(i));
    largest = std::fmax(largest, std::fabs(trial(i) - predictor));
    if (std::isnan(trial(i) - predictor)) {
      largest = std::numeric_limits<double>::quiet_NaN();
    }
  }
  indicator = largest;
  return Status::Ok();
}

/**
 * @brief Backward Euler into the trial state, after the checks.
 * @param[in] rhs As in StepOde().
 * @param[in] jacobian As in StepOde().
 * @param[in] step As in StepOde().
 * @param[in] t_next The time of the new state, @f$t + \Delta t@f$ up to
 *   rounding, at which the implicit stage is evaluated.
 * @param[in] u As in StepOde(); read only.
 * @param[in] options As in StepOde().
 * @param[in] workspace As in StepOde().
 * @param[in,out] work As in StepOde().
 * @return OK with @f$u_{n+1}@f$ in `workspace.trial()`, or the failure.
 */
template <typename Rhs, typename Jacobian>
[[nodiscard]] Status BackwardEulerTrial(Rhs& rhs, Jacobian& jacobian,
                                        double step, double t_next,
                                        const VectorView& u,
                                        const OdeStepOptions& options,
                                        const TimeWorkspace& workspace,
                                        TimeWork& work) noexcept {
  const VectorView trial = workspace.trial();
  CopyElements(u, trial);
  // G(v) = v - u - dt f(t + dt, v).
  auto residual = [&](const VectorView& v,
                      const VectorView& g) noexcept -> Status {
    ++work.rhs_evaluations;
    Status status = rhs(Prvalue(t_next), v, g);
    if (!status.ok()) {
      return status;
    }
    for (index_t i = 0; i < v.size(); ++i) {
      g(i) = v(i) - u(i) - (step * g(i));
    }
    return Status::Ok();
  };
  // G'(v) = I - dt J_f(t + dt, v).
  auto derivative = [&](const VectorView& v,
                        const MatrixView& j) noexcept -> Status {
    ++work.jacobian_evaluations;
    Status status = jacobian(Prvalue(t_next), v, j);
    if (!status.ok()) {
      return status;
    }
    for (index_t c = 0; c < v.size(); ++c) {
      for (index_t r = 0; r < v.size(); ++r) {
        j(r, c) = (r == c ? 1.0 : 0.0) - (step * j(r, c));
      }
    }
    return Status::Ok();
  };
  NewtonReport report;
  return SolveNewton(residual, derivative, trial, options.newton,
                     workspace.newton(), report, work.algebra);
}

/**
 * @brief One step of `method` into the trial state, after the checks:
 *   everything StepOde() does except writing @f$u@f$ and counting the step.
 * @param[in] method As in StepOde().
 * @param[in] rhs As in StepOde().
 * @param[in] jacobian As in StepOde().
 * @param[in] t As in StepOde().
 * @param[in] step As in StepOde().
 * @param[in] t_next The time of the new state: @f$t + \Delta t@f$ up to
 *   rounding (the end of an interval is passed exactly).
 * @param[in] u The state @f$u_n@f$; read only (it may be the workspace's
 *   state()).
 * @param[in] options As in StepOde().
 * @param[in] workspace As in StepOde().
 * @param[out] indicator The local error indicator of Heun-Euler 2(1),
 *   NaN for the other methods.
 * @param[in,out] work As in StepOde(), without the step.
 * @return OK with a finite @f$u_{n+1}@f$ in `workspace.trial()`, or the
 *   failure StepOde() documents after its checks.
 */
template <typename Rhs, typename Jacobian>
[[nodiscard]] Status ComputeTrial(OdeMethod method, Rhs& rhs,
                                  Jacobian& jacobian, double t, double step,
                                  double t_next, const VectorView& u,
                                  const OdeStepOptions& options,
                                  const TimeWorkspace& workspace,
                                  double& indicator, TimeWork& work) noexcept {
  indicator = std::numeric_limits<double>::quiet_NaN();
  Status status = Status::Ok();
  switch (method) {
    case OdeMethod::kForwardEuler:
      status = ForwardEulerTrial(rhs, t, step, u, workspace, work);
      break;
    case OdeMethod::kBackwardEuler:
      status = BackwardEulerTrial(rhs, jacobian, step, t_next, u, options,
                                  workspace, work);
      break;
    case OdeMethod::kHeunEuler21:
      status =
          HeunEulerTrial(rhs, t, step, t_next, u, workspace, indicator, work);
      break;
    default:
      status = Status(ErrorCode::kInternal, "the method is not checked");
      break;
  }
  if (status.ok() && !AllFinite(workspace.trial())) {
    status = Status(ErrorCode::kNumerical,
                    "the new state has an element that is not finite");
  }
  return status;
}

}  // namespace internal_time_step

/**
 * @brief Advances @f$u@f$ by one step of `method` from @f$t@f$ to
 *   @f$t + \Delta t@f$ (see the file description).
 * @param[in] method The method.
 * @param[in] rhs The right-hand side @f$f@f$.
 * @param[in] jacobian Its Jacobian @f$J_f@f$; called by backward Euler
 *   only.
 * @param[in] t @f$t@f$, finite.
 * @param[in] step @f$\Delta t > 0@f$, finite, with @f$t + \Delta t@f$
 *   finite, inside the method's stability predicate on
 *   `options.relaxation_time` (IsStableStep()).
 * @param[in,out] u @f$u_n@f$ on entry, @f$u_{n+1}@f$ on success; unchanged
 *   on failure. @f$n@f$ elements in host memory, sharing none with the
 *   workspace.
 * @param[in] options The relaxation time and the Newton control.
 * @param[in,out] workspace The memory of the step; overwritten.
 * @param[out] local_error_indicator If not null, set on success: for
 *   Heun-Euler 2(1) to @f$\max_i |u_{n+1,i} - \tilde u_i|@f$, the
 *   difference of the delivered and the embedded solution, for local step
 *   control only (E5); for the other methods to NaN (they have none). It
 *   may not point into `u`, the workspace or `work`.
 * @param[in,out] work Gains each evaluation of @f$f@f$ and @f$J_f@f$, the
 *   work of the implicit stage, and one step on success (one failed step
 *   when it fails after its checks).
 * @retval ErrorCode::kOk the step was taken.
 * @retval ErrorCode::kShape `u` does not have the workspace's @f$n@f$
 *   elements.
 * @retval ErrorCode::kMemoryAccess `u` is not in host memory.
 * @retval ErrorCode::kInvalidArgument `method` names no method
 *   (IsOdeMethod()), the workspace holds no memory, `u` shares memory with
 *   it or with `work`, `local_error_indicator` points into `u`, the
 *   workspace or `work`, @f$t@f$, @f$\Delta t@f$ or
 *   @f$t + \Delta t@f$ is not finite or @f$\Delta t \le 0@f$, the
 *   relaxation time is not positive, the step is outside the stability
 *   predicate (an explicit method with @f$\Delta t \ge 2\varepsilon@f$), or
 *   `options.newton.max_iterations` (backward Euler) is negative or above
 *   the workspace's Newton capacity, or a Newton tolerance (backward Euler)
 *   is negative, infinite or NaN. Nothing is evaluated, written or
 *   charged.
 * @retval ErrorCode::kNumerical the new state has an element that is not
 *   finite, or the implicit stage failed (SolveNewton()'s kNumerical).
 * @return Otherwise the failed Status of `rhs` or `jacobian`.
 * @note Not thread-safe for the same workspace or arguments; runs on the
 *   host only.
 * @ingroup imce_kernels
 */
template <OdeRightHandSide Rhs, OdeJacobian Jacobian>
[[nodiscard]] Status StepOde(OdeMethod method, Rhs&& rhs, Jacobian&& jacobian,
                             double t, double step, const VectorView& u,
                             const OdeStepOptions& options,
                             const TimeWorkspace& workspace,
                             double* local_error_indicator,
                             TimeWork& work) noexcept {
  Status status = internal_time_step::CheckStep(method, t, step, t + step, u,
                                                options, workspace, work);
  if (!status.ok()) {
    return status;
  }
  if (local_error_indicator != nullptr) {
    const double* const at = local_error_indicator;
    if (internal_time_step::IntersectBytes(at, sizeof(double), u.data(),
                                           internal_time_step::SpanBytes(u)) ||
        internal_time_step::SharesWorkspaceBytes(at, sizeof(double),
                                                 workspace) ||
        internal_time_step::IntersectBytes(at, sizeof(double), &work,
                                           sizeof(work))) {
      return Status(ErrorCode::kInvalidArgument,
                    "local_error_indicator points into u, the workspace or "
                    "the work");
    }
  }
  double indicator = std::numeric_limits<double>::quiet_NaN();
  status =
      internal_time_step::ComputeTrial(method, rhs, jacobian, t, step, t + step,
                                       u, options, workspace, indicator, work);
  if (!status.ok()) {
    ++work.failed_steps;
    return status;
  }
  internal_time_step::CopyElements(workspace.trial(), u);
  ++work.steps;
  if (local_error_indicator != nullptr) {
    *local_error_indicator = indicator;
  }
  return Status::Ok();
}

}  // namespace imce

#endif  // IMCE_KERNELS_TIME_STEP_H_
