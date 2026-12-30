// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief The common part of kernels.optimize: the outcomes, criteria,
 *   line-search options and report of the minimisers, the callback
 *   concepts, and the strong Wolfe line search they share.
 *
 * **Problems.** Every minimiser of the module looks for a local minimiser
 * of a smooth @f$f : \mathbb{R}^n \to \mathbb{R}@f$ (double, host memory)
 * from the @f$x_0@f$ in the caller's `x`, and keeps the current iterate
 * @f$x_k@f$ there:
 * - unconstrained.h: gradient descent, nonlinear conjugate gradients
 *   (Polak-Ribiere+) and L-BFGS with the strong Wolfe line search of this
 *   file (MinimizeUnconstrained());
 * - newton_optimize.h: Newton's method with a Hessian, with a line search
 *   on a modified Hessian or with a Steihaug-Toint trust region
 *   (MinimizeNewton());
 * - least_squares.h: @f$f = \tfrac12 \|r(x)\|_2^2@f$ by Gauss-Newton and
 *   Levenberg-Marquardt (MinimizeLeastSquares());
 * - bound_constrained.h: @f$l \le x \le u@f$ by projected gradients
 *   (MinimizeBoundConstrained());
 * - equality_constrained.h: @f$c(x) = 0@f$ by an augmented Lagrangian
 *   (MinimizeAugmentedLagrangian()) and by SQP (MinimizeSqp());
 * - nelder_mead.h: derivative-free Nelder-Mead (MinimizeNelderMead()).
 * No other problem class is solved: general inequality constraints, and
 * bounds together with equality constraints, have no minimiser here.
 *
 * **Convergence** (the first-order optimality measure of each minimiser,
 * in the maximum norm @f$\|v\|_\infty = \max_i |v_i|@f$). An accepted
 * iterate is *converged*, OptimizeOutcome::kConverged, when its measure
 * @f$\pi(x_k)@f$ is at most @f$\theta = \max(\tau_a, \tau_r\,\pi(x_0))@f$
 * (OptimizeCriteria, @f$x_0@f$ included): @f$\pi = \|\nabla f\|_\infty@f$
 * without constraints, @f$\|J^T r\|_\infty@f$ for least squares, the
 * projected gradient for bounds, and for equality constraints the KKT
 * residual together with @f$\|c\|_\infty@f$ (each header states its
 * measure). Converged means first-order stationary within that tolerance:
 * the minimisers do not prove that a stationary point is a minimiser.
 * Nelder-Mead uses no derivatives and has its own simplex criterion
 * (nelder_mead.h).
 *
 * **Termination** (OptimizeOutcome). Besides kConverged (Status ok) a
 * minimisation ends with ErrorCode::kNumerical and kIterationLimit,
 * kLineSearchFailure, kTrustRegionFailure, kLinearSolveFailure, kNotFinite,
 * kUnboundedBelow or kPenaltyLimit as each header states, or with the
 * failed Status of a caller's function, returned unchanged, as
 * kCallbackFailure (also for an allocation that fails). On every outcome
 * `x` holds the last accepted iterate (@f$x_0@f$ when none was accepted)
 * and OptimizeReport::objective its value: a trial point that was
 * rejected, not finite or below the lower limit is never returned. The
 * only exception is kNotFinite for an @f$x_0@f$ with an element that is not
 * finite, or whose value or gradient is not finite: `x` is then unchanged
 * and the value is NaN or the non-finite value.
 *
 * **Unbounded below.** A finite value below
 * OptimizeCriteria::objective_lower_limit at any evaluated point ends the
 * minimisation at once with OptimizeOutcome::kUnboundedBelow; that point
 * is not accepted (it is @f$x_0@f$ only when @f$x_0@f$ itself is below).
 * The limit is how a problem that is unbounded below is told apart from
 * slow progress; no other test of boundedness is made.
 *
 * **Strong Wolfe line search** (StrongWolfeSearch(), used by
 * unconstrained.h and newton_optimize.h). Along a descent direction
 * @f$d@f$ (@f$\phi'(0) = \nabla f(x)^T d < 0@f$) it accepts the first
 * evaluated @f$\alpha > 0@f$ with
 * @f$f(x + \alpha d) \le f(x) + c_1 \alpha \phi'(0)@f$ (sufficient
 * decrease, Armijo) and @f$|\nabla f(x + \alpha d)^T d| \le -c_2
 * \phi'(0)@f$ (strong curvature), @f$0 < c_1 < c_2 < 1@f$
 * (LineSearchOptions). It is the bracketing search of Nocedal and Wright,
 * Numerical Optimization, 2nd ed., Algorithms 3.5 and 3.6, with doubling
 * while no bracket is known and bisection of the bracket (the zoom) once
 * one is: a trial that violates sufficient decrease, has a value not below
 * that of the best point so far or is not finite closes the bracket; a
 * trial with a non-negative slope swaps its ends as Algorithm 3.6 does. A
 * trial point with an element that is not finite is not evaluated; a
 * value or gradient that is not finite counts as a violation. After
 * LineSearchOptions::max_evaluations evaluations without an accepted
 * point, or when the bisection can no longer split the bracket or gives
 * a trial point equal to @f$x@f$, the minimisation ends with
 * OptimizeOutcome::kLineSearchFailure. Values are compared as computed:
 * close to a minimiser where the decrease that sufficient decrease asks
 * for falls below the rounding of @f$f@f$ (about @f$\|\nabla f\|_2^2 /
 * \lambda_{\max}(\nabla^2 f) \lesssim u\,|f|@f$, @f$u = 2^{-53}@f$) no
 * trial can be accepted, and the search ends with kLineSearchFailure: the
 * tolerances must lie above that level (for example by writing @f$f@f$
 * with its minimum value near 0).
 *
 * **Numeric domain** (docs/OS.md). Every tolerance and scalar parameter
 * must be finite and zero or of magnitude in @f$[2^{-500}, 2^{500}]@f$ and
 * lie in its stated range, or the call is refused with
 * ErrorCode::kInvalidArgument before any callback. The elements of
 * @f$x_0@f$ are scanned for finiteness; the values the callbacks return are
 * not scanned except as stated.
 *
 * **Callbacks.** Each callback is called on the host with views of the
 * minimiser's own scratch memory or of `x`; it must not keep them. Its
 * failed Status ends the minimisation and is returned unchanged.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_OPTIMIZE_OPTIMIZE_H_
#define IMCE_KERNELS_OPTIMIZE_OPTIMIZE_H_

#include <algorithm>
#include <bit>
#include <cmath>
#include <concepts>
#include <cstdint>
#include <limits>
#include <type_traits>
#include <utility>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/memory_space.h"

namespace imce {

/**
 * @brief How a minimisation ended (see the file).
 * @ingroup imce_kernels
 */
enum class OptimizeOutcome : std::uint8_t {
  /// No minimisation has written the report.
  kNotRun,
  /// The optimality measure met its threshold (for Nelder-Mead, the
  /// simplex criterion was met).
  kConverged,
  /// The iteration limit was reached first.
  kIterationLimit,
  /// A line search found no acceptable point.
  kLineSearchFailure,
  /// A trust region, or the damping of Levenberg-Marquardt, rejected the
  /// allowed number of trial steps.
  kTrustRegionFailure,
  /// The linear solve for a step failed (a singular or non-finite
  /// matrix).
  kLinearSolveFailure,
  /// The initial point, its value or its derivatives, or a matrix the
  /// step needs, is not finite.
  kNotFinite,
  /// An evaluated value was finite and below the lower limit.
  kUnboundedBelow,
  /// The penalty of the augmented Lagrangian reached its limit.
  kPenaltyLimit,
  /// A caller's function or an allocation failed; its Status is returned.
  kCallbackFailure,
};

/**
 * @brief The stopping rules shared by the minimisers.
 * @ingroup imce_kernels
 */
struct OptimizeCriteria {
  /// @f$\tau_a \ge 0@f$, the absolute tolerance on the measure.
  double absolute_tolerance = 1e-8;
  /// @f$\tau_r \ge 0@f$, the tolerance relative to the measure at
  /// @f$x_0@f$.
  double relative_tolerance = 0.0;
  /// The largest number of (outer) iterations, @f$\ge 0@f$.
  std::int64_t max_iterations = 1000;
  /// A value below this ends the minimisation as unbounded below.
  double objective_lower_limit = -0x1p500;
};

/**
 * @brief The constants of the strong Wolfe line search.
 * @ingroup imce_kernels
 */
struct LineSearchOptions {
  /// @f$c_1@f$, the sufficient decrease constant, in @f$(0, c_2)@f$.
  double sufficient_decrease = 1e-4;
  /// @f$c_2@f$, the curvature constant, in @f$(c_1, 1)@f$.
  double curvature = 0.9;
  /// Evaluations allowed per search, in @f$[1, 1000]@f$.
  std::int64_t max_evaluations = 60;
};

/**
 * @brief What a minimisation did; written by every call that passed its
 *   checks.
 * @ingroup imce_kernels
 */
struct OptimizeReport {
  /// How the minimisation ended.
  OptimizeOutcome outcome = OptimizeOutcome::kNotRun;
  /// Accepted steps (outer iterations for the augmented Lagrangian).
  std::int64_t iterations = 0;
  /// Iterations of the inner minimisations (augmented Lagrangian).
  std::int64_t inner_iterations = 0;
  /// Calls of the objective (or residual, or value) function.
  std::int64_t objective_evaluations = 0;
  /// Calls of a Hessian or a Jacobian function.
  std::int64_t derivative_evaluations = 0;
  /// Calls of the constraint function.
  std::int64_t constraint_evaluations = 0;
  /// Calls of the constraint Jacobian function.
  std::int64_t constraint_jacobian_evaluations = 0;
  /// Trial points or steps rejected (trust region, damping,
  /// backtracking).
  std::int64_t rejected_steps = 0;
  /// L-BFGS pairs skipped because the curvature condition failed.
  std::int64_t skipped_updates = 0;
  /// Restarts with the steepest descent direction.
  std::int64_t restarts = 0;
  /// Newton iterations whose Hessian was shifted to be positive definite.
  std::int64_t hessian_shifts = 0;
  /// Nelder-Mead shrink steps.
  std::int64_t shrinks = 0;
  /// @f$f@f$ at the iterate in `x`; NaN until it is evaluated.
  double objective = std::numeric_limits<double>::quiet_NaN();
  /// The optimality measure at @f$x_0@f$; NaN until it is evaluated.
  double initial_optimality = std::numeric_limits<double>::quiet_NaN();
  /// The optimality measure at the iterate in `x`; NaN until then.
  double optimality = std::numeric_limits<double>::quiet_NaN();
  /// @f$\theta@f$; NaN until it is known.
  double threshold = std::numeric_limits<double>::quiet_NaN();
  /// @f$\|c(x)\|_\infty@f$ at the iterate (equality constraints); NaN
  /// otherwise.
  double constraint_violation = std::numeric_limits<double>::quiet_NaN();
  /// The final penalty @f$\mu@f$ (augmented Lagrangian) or merit weight
  /// @f$\nu@f$ (SQP); NaN otherwise.
  double penalty = std::numeric_limits<double>::quiet_NaN();
};

/**
 * @brief An objective with its gradient: called as `objective(x, value,
 *   gradient)`, it writes @f$f(x)@f$ into `value` and @f$\nabla f(x)@f$
 *   into the @f$n@f$ elements of `gradient` (host memory; every element
 *   must be written) and returns a Status.
 * @tparam F The callable.
 * @ingroup imce_kernels
 */
template <typename F>
concept OptimizeObjective =
    std::invocable<F&, const ArrayView<double, 1>&, double&,
                   const ArrayView<double, 1>&> &&
    std::same_as<std::invoke_result_t<F&, const ArrayView<double, 1>&, double&,
                                      const ArrayView<double, 1>&>,
                 Status>;

/**
 * @brief An objective without derivatives: called as `function(x, value)`,
 *   it writes @f$f(x)@f$ into `value` and returns a Status.
 * @tparam F The callable.
 * @ingroup imce_kernels
 */
template <typename F>
concept OptimizeValue =
    std::invocable<F&, const ArrayView<double, 1>&, double&> &&
    std::same_as<std::invoke_result_t<F&, const ArrayView<double, 1>&, double&>,
                 Status>;

/**
 * @brief A vector function (a least-squares residual or equality
 *   constraints): called as `function(x, value)`, it writes every element
 *   of `value` (host memory) and returns a Status.
 * @tparam F The callable.
 * @ingroup imce_kernels
 */
template <typename F>
concept OptimizeVectorFunction =
    std::invocable<F&, const ArrayView<double, 1>&,
                   const ArrayView<double, 1>&> &&
    std::same_as<std::invoke_result_t<F&, const ArrayView<double, 1>&,
                                      const ArrayView<double, 1>&>,
                 Status>;

/**
 * @brief A matrix function (a Hessian or a Jacobian): called as
 *   `function(x, matrix)`, it writes every entry of `matrix` (host memory,
 *   stored by columns; @f$matrix(i, j) = \partial^2 f / \partial x_i
 *   \partial x_j@f$ for a Hessian, @f$\partial F_i / \partial x_j@f$ for a
 *   Jacobian) and returns a Status.
 * @tparam F The callable.
 * @ingroup imce_kernels
 */
template <typename F>
concept OptimizeMatrixFunction =
    std::invocable<F&, const ArrayView<double, 1>&,
                   const ArrayView<double, 2>&> &&
    std::same_as<std::invoke_result_t<F&, const ArrayView<double, 1>&,
                                      const ArrayView<double, 2>&>,
                 Status>;

namespace internal_optimize {

/// @brief @f$2^{-500}@f$, the smallest positive magnitude in the domain.
inline constexpr double kDomainLow = 0x1p-500;
/// @brief @f$2^{500}@f$, the largest magnitude in the domain.
inline constexpr double kDomainHigh = 0x1p500;
/// @brief The largest LineSearchOptions::max_evaluations and rejection
///   limit.
inline constexpr std::int64_t kMaxTrials = 1000;

/**
 * @brief Whether a scalar parameter lies in the numeric domain.
 * @param[in] value The parameter.
 * @return `true` for zero and for finite values of magnitude in
 *   @f$[2^{-500}, 2^{500}]@f$.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline bool InDomain(double value) noexcept {
  if (value == 0.0) {
    return true;
  }
  const double magnitude = std::fabs(value);
  return magnitude >= kDomainLow && magnitude <= kDomainHigh;
}

/**
 * @brief Whether a tolerance is usable: in the domain and not negative.
 * @param[in] value The tolerance.
 * @return `true` for zero and positive in-domain values.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline bool IsTolerance(double value) noexcept {
  return InDomain(value) && !(value < 0.0);
}

/**
 * @brief Whether a parameter is in the domain and strictly inside
 *   @f$(low, high)@f$.
 * @param[in] value The parameter.
 * @param[in] low The lower end, excluded.
 * @param[in] high The upper end, excluded.
 * @return Whether it is.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline bool InOpen(double value, double low,
                                 double high) noexcept {
  return InDomain(value) && value > low && value < high;
}

/**
 * @brief @f$\|v\|_\infty@f$ of a host vector.
 * @param[in] v The vector.
 * @return The largest magnitude, 0 when empty, NaN when an element is
 *   NaN.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline double MaxNorm(const ArrayView<double, 1>& v) noexcept {
  double largest = 0.0;
  for (index_t i = 0; i < v.size(); ++i) {
    const double magnitude = std::fabs(v(i));
    if (std::isnan(magnitude)) {
      return magnitude;
    }
    largest = std::max(largest, magnitude);
  }
  return largest;
}

/**
 * @brief @f$\|v\|_2@f$ of a host vector, scaled by its largest magnitude
 *   so that it does not overflow for in-domain elements.
 * @param[in] v The vector.
 * @return The norm; NaN when an element is not finite.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline double Norm2(const ArrayView<double, 1>& v) noexcept {
  const double largest = MaxNorm(v);
  if (largest == 0.0) {
    return 0.0;
  }
  if (!std::isfinite(largest)) {
    return std::numeric_limits<double>::quiet_NaN();
  }
  double sum = 0.0;
  for (index_t i = 0; i < v.size(); ++i) {
    const double scaled = v(i) / largest;
    sum += scaled * scaled;
  }
  return largest * std::sqrt(sum);
}

/**
 * @brief @f$a^T b@f$ of two host vectors of one size, summed in index
 *   order.
 * @param[in] a One vector.
 * @param[in] b The other.
 * @return The inner product.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline double InnerProduct(
    const ArrayView<double, 1>& a, const ArrayView<double, 1>& b) noexcept {
  double sum = 0.0;
  for (index_t i = 0; i < a.size(); ++i) {
    sum += a(i) * b(i);
  }
  return sum;
}

/**
 * @brief Whether every element of a host vector is finite.
 * @param[in] v The vector.
 * @return Whether no element is infinite or NaN.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline bool AllFinite(const ArrayView<double, 1>& v) noexcept {
  for (index_t i = 0; i < v.size(); ++i) {
    if (!std::isfinite(v(i))) {
      return false;
    }
  }
  return true;
}

/**
 * @brief Whether two host vectors of one size hold the same bits.
 * @param[in] a One vector.
 * @param[in] b The other.
 * @return Whether every element has the same bit pattern.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline bool SameBits(const ArrayView<double, 1>& a,
                                   const ArrayView<double, 1>& b) noexcept {
  for (index_t i = 0; i < a.size(); ++i) {
    if (std::bit_cast<std::uint64_t>(a(i)) !=
        std::bit_cast<std::uint64_t>(b(i))) {
      return false;
    }
  }
  return true;
}

/**
 * @brief Copies a host vector into another of the same size.
 * @param[in] from The source.
 * @param[out] to The destination.
 * @ingroup imce_kernels
 */
inline void CopyVector(const ArrayView<double, 1>& from,
                       const ArrayView<double, 1>& to) noexcept {
  for (index_t i = 0; i < from.size(); ++i) {
    to(i) = from(i);
  }
}

/**
 * @brief Writes @f$x + \alpha d@f$.
 * @param[in] x The point.
 * @param[in] d The direction.
 * @param[in] alpha The step length.
 * @param[out] out The result, a vector distinct from both.
 * @ingroup imce_kernels
 */
inline void Advance(const ArrayView<double, 1>& x,
                    const ArrayView<double, 1>& d, double alpha,
                    const ArrayView<double, 1>& out) noexcept {
  for (index_t i = 0; i < x.size(); ++i) {
    out(i) = x(i) + (alpha * d(i));
  }
}

/**
 * @brief The number of bytes a view reaches.
 * @tparam Rank The rank.
 * @param[in] v The view.
 * @return Its span in bytes.
 * @ingroup imce_kernels
 */
template <rank_t Rank>
[[nodiscard]] extent_t Bytes(const ArrayView<double, Rank>& v) noexcept {
  return v.layout().required_span() * extent_t{sizeof(double)};
}

/**
 * @brief Whether two byte ranges share an address.
 * @param[in] a The first byte of one range.
 * @param[in] a_bytes Its length.
 * @param[in] b The first byte of the other.
 * @param[in] b_bytes Its length.
 * @return Whether both are non-empty and intersect.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline bool Overlap(const void* a, extent_t a_bytes,
                                  const void* b, extent_t b_bytes) noexcept {
  if (a_bytes <= 0 || b_bytes <= 0) {
    return false;
  }
  // Compared as integers: the ranges may belong to different objects.
  const auto a_begin = reinterpret_cast<std::uintptr_t>(a);
  const auto b_begin = reinterpret_cast<std::uintptr_t>(b);
  return a_begin < b_begin + static_cast<std::uintptr_t>(b_bytes) &&
         b_begin < a_begin + static_cast<std::uintptr_t>(a_bytes);
}

/**
 * @brief Whether a host vector shares memory with the report.
 * @param[in] v The vector.
 * @param[in] report The report.
 * @return Whether it does.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline bool OverReport(const ArrayView<double, 1>& v,
                                     const OptimizeReport& report) noexcept {
  return Overlap(v.data(), Bytes(v), &report, sizeof(report));
}

/**
 * @brief The checks of the iterate shared by the minimisers.
 * @param[in] x The initial point.
 * @param[in] report The report, which `x` must not overlap.
 * @return OK; ErrorCode::kMemoryAccess for `x` outside host memory;
 *   ErrorCode::kShape for an empty `x`; ErrorCode::kInvalidArgument for
 *   `x` over the report.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status CheckIterate(
    const ArrayView<double, 1>& x, const OptimizeReport& report) noexcept {
  if (x.space() != MemorySpace::kHost) {
    return Status(ErrorCode::kMemoryAccess,
                  "the minimisers work in host memory; copy x to the host");
  }
  if (x.size() == 0) {
    return Status(ErrorCode::kShape, "x must have at least one element");
  }
  if (OverReport(x, report)) {
    return Status(ErrorCode::kInvalidArgument,
                  "x shares memory with the report");
  }
  return Status::Ok();
}

/**
 * @brief The checks of the criteria.
 * @param[in] criteria The criteria.
 * @return OK, or ErrorCode::kInvalidArgument for a tolerance negative or
 *   outside the domain, a negative iteration limit or a lower limit
 *   outside the domain.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status CheckCriteria(
    const OptimizeCriteria& criteria) noexcept {
  if (!IsTolerance(criteria.absolute_tolerance) ||
      !IsTolerance(criteria.relative_tolerance)) {
    return Status(ErrorCode::kInvalidArgument,
                  "a tolerance must be zero or positive of magnitude in "
                  "[2^-500, 2^500]");
  }
  if (criteria.max_iterations < 0) {
    return Status(ErrorCode::kInvalidArgument,
                  "max_iterations must not be negative");
  }
  if (!InDomain(criteria.objective_lower_limit)) {
    return Status(ErrorCode::kInvalidArgument,
                  "objective_lower_limit must be zero or of magnitude in "
                  "[2^-500, 2^500]");
  }
  return Status::Ok();
}

/**
 * @brief The checks of the line-search options.
 * @param[in] options The options.
 * @return OK, or ErrorCode::kInvalidArgument unless @f$0 < c_1 < c_2 <
 *   1@f$ (both in the domain) and the evaluation limit is in
 *   @f$[1, 1000]@f$.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status CheckLineSearch(
    const LineSearchOptions& options) noexcept {
  if (!InOpen(options.sufficient_decrease, 0.0, 1.0) ||
      !InOpen(options.curvature, options.sufficient_decrease, 1.0)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the line search needs 0 < sufficient_decrease < "
                  "curvature < 1");
  }
  if (options.max_evaluations < 1 || options.max_evaluations > kMaxTrials) {
    return Status(ErrorCode::kInvalidArgument,
                  "max_evaluations must lie in [1, 1000]");
  }
  return Status::Ok();
}

/**
 * @brief Allocates a host vector.
 * @param[in] n The size.
 * @return The vector, or the failure of the allocation.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Result<Array<double, 1>> HostVector(extent_t n) noexcept {
  const Result<Extents<1>> extents = MakeExtents(n);
  if (!extents.ok()) {
    return extents.status();
  }
  return CreateArray<double>(MemorySpace::kHost, *extents);
}

/**
 * @brief Allocates a host matrix stored by columns.
 * @param[in] m The rows.
 * @param[in] n The columns.
 * @return The matrix, or the failure of the allocation.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Result<Array<double, 2>> HostMatrix(extent_t m,
                                                         extent_t n) noexcept {
  const Result<Extents<2>> extents = MakeExtents(m, n);
  if (!extents.ok()) {
    return extents.status();
  }
  return CreateArray<double>(MemorySpace::kHost, *extents);
}

/**
 * @brief Allocates several host vectors of one size.
 * @param[in] n The size.
 * @param[out] arrays The arrays to allocate.
 * @return OK, or the first failure.
 * @ingroup imce_kernels
 */
template <typename... Arrays>
[[nodiscard]] Status AllocateVectors(extent_t n, Arrays&... arrays) noexcept {
  Status status = Status::Ok();
  const auto one = [&](Array<double, 1>& array) {
    if (!status.ok()) {
      return;
    }
    Result<Array<double, 1>> made = HostVector(n);
    if (!made.ok()) {
      status = made.status();
      return;
    }
    array = std::move(made).value();
  };
  (one(arrays), ...);
  return status;
}

/**
 * @brief The Status that ends a minimisation with a numerical outcome.
 * @param[in] outcome The outcome.
 * @return ErrorCode::kNumerical with a message naming it.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status NumericalFailure(OptimizeOutcome outcome) noexcept {
  switch (outcome) {
    case OptimizeOutcome::kIterationLimit:
      return Status(ErrorCode::kNumerical,
                    "not converged within max_iterations iterations");
    case OptimizeOutcome::kLineSearchFailure:
      return Status(ErrorCode::kNumerical,
                    "the line search found no acceptable point");
    case OptimizeOutcome::kTrustRegionFailure:
      return Status(ErrorCode::kNumerical,
                    "the trust region rejected the allowed number of steps");
    case OptimizeOutcome::kLinearSolveFailure:
      return Status(ErrorCode::kNumerical,
                    "the linear solve for a step failed");
    case OptimizeOutcome::kUnboundedBelow:
      return Status(ErrorCode::kNumerical,
                    "a value below objective_lower_limit: unbounded below");
    case OptimizeOutcome::kPenaltyLimit:
      return Status(ErrorCode::kNumerical,
                    "the penalty reached its limit without feasibility");
    case OptimizeOutcome::kNotFinite:
    default:
      return Status(ErrorCode::kNumerical,
                    "the initial point, a value or a derivative is not "
                    "finite");
  }
}

/**
 * @brief Ends a minimisation with a numerical outcome.
 * @param[in] outcome The outcome.
 * @param[out] report Receives it.
 * @return NumericalFailure(outcome).
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status Fail(OptimizeOutcome outcome,
                                 OptimizeReport& report) noexcept {
  report.outcome = outcome;
  return NumericalFailure(outcome);
}

/**
 * @brief Ends a minimisation with a caller's failure.
 * @param[in] status The failed Status.
 * @param[out] report Receives kCallbackFailure.
 * @return `status`.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status CallbackFailure(Status status,
                                            OptimizeReport& report) noexcept {
  report.outcome = OptimizeOutcome::kCallbackFailure;
  return status;
}

/**
 * @brief Calls the objective and counts the call.
 * @tparam Objective An OptimizeObjective.
 * @param[in] objective The objective.
 * @param[in] x The point.
 * @param[out] value @f$f(x)@f$.
 * @param[out] gradient @f$\nabla f(x)@f$.
 * @param[in,out] report Its evaluation count grows by one.
 * @return The Status of the call.
 * @ingroup imce_kernels
 */
template <typename Objective>
[[nodiscard]] Status Evaluate(Objective& objective,
                              const ArrayView<double, 1>& x, double& value,
                              const ArrayView<double, 1>& gradient,
                              OptimizeReport& report) noexcept {
  ++report.objective_evaluations;
  return objective(x, value, gradient);
}

/**
 * @brief Whether a value is finite and below the lower limit.
 * @param[in] value The value.
 * @param[in] criteria The criteria.
 * @return Whether it is.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline bool BelowLimit(
    double value, const OptimizeCriteria& criteria) noexcept {
  return std::isfinite(value) && value < criteria.objective_lower_limit;
}

/**
 * @brief Starts a gradient-based minimisation: refuses an @f$x_0@f$ that
 *   is not finite, evaluates @f$f(x_0)@f$ and @f$\nabla f(x_0)@f$ and
 *   writes the value, the measure @f$\|\nabla f(x_0)\|_\infty@f$ and the
 *   threshold.
 * @tparam Objective An OptimizeObjective.
 * @param[in] objective The objective.
 * @param[in] x @f$x_0@f$.
 * @param[out] value @f$f(x_0)@f$.
 * @param[out] gradient @f$\nabla f(x_0)@f$.
 * @param[in] criteria The criteria.
 * @param[in,out] report The report.
 * @return OK to continue, or the failure (kNotFinite, kUnboundedBelow, the
 *   callback's Status).
 * @ingroup imce_kernels
 */
template <typename Objective>
[[nodiscard]] Status BeginGradient(Objective& objective,
                                   const ArrayView<double, 1>& x, double& value,
                                   const ArrayView<double, 1>& gradient,
                                   const OptimizeCriteria& criteria,
                                   OptimizeReport& report) noexcept {
  if (!AllFinite(x)) {
    return Fail(OptimizeOutcome::kNotFinite, report);
  }
  Status status = Evaluate(objective, x, value, gradient, report);
  if (!status.ok()) {
    return CallbackFailure(status, report);
  }
  report.objective = value;
  const double measure = MaxNorm(gradient);
  if (!std::isfinite(value) || !std::isfinite(measure)) {
    return Fail(OptimizeOutcome::kNotFinite, report);
  }
  if (BelowLimit(value, criteria)) {
    return Fail(OptimizeOutcome::kUnboundedBelow, report);
  }
  report.initial_optimality = measure;
  report.optimality = measure;
  report.threshold = std::max(criteria.absolute_tolerance,
                              criteria.relative_tolerance * measure);
  return Status::Ok();
}

/**
 * @brief Judges the accepted iterate (its measure is
 *   OptimizeReport::optimality) against the threshold and the limit.
 * @param[in] criteria The criteria.
 * @param[in] k Its iteration number.
 * @param[in,out] report Receives the outcome when the minimisation ends.
 * @param[out] status OK on convergence, the failure at the limit.
 * @return Whether the minimisation ends.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline bool Finished(const OptimizeCriteria& criteria,
                                   std::int64_t k, OptimizeReport& report,
                                   Status& status) noexcept {
  if (report.optimality <= report.threshold) {
    report.outcome = OptimizeOutcome::kConverged;
    status = Status::Ok();
    return true;
  }
  if (k >= criteria.max_iterations) {
    status = Fail(OptimizeOutcome::kIterationLimit, report);
    return true;
  }
  return false;
}

/**
 * @brief The current point and its derivatives, and a trial point.
 * @ingroup imce_kernels
 */
struct SearchPoints {
  ArrayView<double, 1> x;        ///< The accepted iterate.
  double value = 0.0;            ///< @f$f(x)@f$.
  ArrayView<double, 1> g;        ///< @f$\nabla f(x)@f$.
  ArrayView<double, 1> trial;    ///< The trial point.
  double trial_value = 0.0;      ///< @f$f@f$ at the trial point.
  ArrayView<double, 1> g_trial;  ///< @f$\nabla f@f$ at the trial point.
};

/**
 * @brief One trial of the line search.
 * @ingroup imce_kernels
 */
struct Trial {
  bool usable = false;  ///< Finite point, value and gradient.
  double value = 0.0;   ///< @f$\phi(\alpha)@f$.
  double slope = 0.0;   ///< @f$\phi'(\alpha)@f$.
};

/**
 * @brief Evaluates @f$\phi(\alpha)@f$ and @f$\phi'(\alpha)@f$ at
 *   @f$x + \alpha d@f$ into the trial of `points`.
 * @tparam Objective An OptimizeObjective.
 * @param[in] objective The objective.
 * @param[in,out] points The points.
 * @param[in] d The direction.
 * @param[in] alpha The step length.
 * @param[in] criteria The criteria (lower limit).
 * @param[out] trial The trial.
 * @param[in,out] report The report.
 * @return OK; kLineSearchFailure for a trial point equal to @f$x@f$;
 *   kUnboundedBelow; or the callback's failure.
 * @ingroup imce_kernels
 */
template <typename Objective>
[[nodiscard]] Status Probe(Objective& objective, SearchPoints& points,
                           const ArrayView<double, 1>& d, double alpha,
                           const OptimizeCriteria& criteria, Trial& trial,
                           OptimizeReport& report) noexcept {
  Advance(points.x, d, alpha, points.trial);
  trial = Trial{};
  if (!AllFinite(points.trial)) {
    return Status::Ok();
  }
  if (SameBits(points.trial, points.x)) {
    return Fail(OptimizeOutcome::kLineSearchFailure, report);
  }
  Status status = Evaluate(objective, points.trial, points.trial_value,
                           points.g_trial, report);
  if (!status.ok()) {
    return CallbackFailure(status, report);
  }
  if (BelowLimit(points.trial_value, criteria)) {
    return Fail(OptimizeOutcome::kUnboundedBelow, report);
  }
  trial.value = points.trial_value;
  trial.slope = InnerProduct(points.g_trial, d);
  trial.usable = std::isfinite(trial.value) && std::isfinite(trial.slope) &&
                 AllFinite(points.g_trial);
  return Status::Ok();
}

/**
 * @brief The strong Wolfe line search of the file along a descent
 *   direction.
 * @tparam Objective An OptimizeObjective.
 * @param[in] objective The objective.
 * @param[in,out] points The current point (read) and the trial point,
 *   which holds the accepted point, its value and gradient on success.
 * @param[in] d The direction, @f$\phi'(0) = \nabla f(x)^T d < 0@f$.
 * @param[in] alpha0 The first trial step length, @f$> 0@f$.
 * @param[in] options The constants.
 * @param[in] criteria The criteria (lower limit).
 * @param[out] alpha The accepted step length.
 * @param[in,out] report The report.
 * @return OK; or kLineSearchFailure, kUnboundedBelow or the callback's
 *   failure.
 * @ingroup imce_kernels
 */
template <typename Objective>
[[nodiscard]] Status StrongWolfeSearch(
    Objective& objective, SearchPoints& points, const ArrayView<double, 1>& d,
    double alpha0, const LineSearchOptions& options,
    const OptimizeCriteria& criteria, double& alpha,
    OptimizeReport& report) noexcept {
  const double slope0 = InnerProduct(points.g, d);
  double lo = 0.0;
  double value_lo = points.value;
  double hi = 0.0;
  bool bracketed = false;
  double a = alpha0;
  for (std::int64_t e = 0; e < options.max_evaluations; ++e) {
    Trial trial;
    Status status = Probe(objective, points, d, a, criteria, trial, report);
    if (!status.ok()) {
      return status;
    }
    if (!trial.usable ||
        trial.value >
            points.value + (options.sufficient_decrease * a * slope0) ||
        trial.value >= value_lo) {
      hi = a;
      bracketed = true;
    } else {
      if (std::fabs(trial.slope) <= -options.curvature * slope0) {
        alpha = a;
        return Status::Ok();
      }
      if (bracketed ? trial.slope * (hi - lo) >= 0.0 : trial.slope >= 0.0) {
        hi = lo;
        bracketed = true;
      }
      lo = a;
      value_lo = trial.value;
    }
    if (bracketed) {
      a = lo + ((hi - lo) / 2.0);
      if (a == lo || a == hi) {
        break;
      }
    } else {
      a = 2.0 * a;
    }
  }
  return Fail(OptimizeOutcome::kLineSearchFailure, report);
}

/**
 * @brief Accepts the trial point of `points` as the new iterate and
 *   writes its value and measure into the report.
 * @param[in,out] points The points.
 * @param[in,out] report The report.
 * @ingroup imce_kernels
 */
inline void AcceptTrial(SearchPoints& points, OptimizeReport& report) noexcept {
  CopyVector(points.trial, points.x);
  CopyVector(points.g_trial, points.g);
  points.value = points.trial_value;
  report.objective = points.value;
  report.optimality = MaxNorm(points.g);
  ++report.iterations;
}

}  // namespace internal_optimize

}  // namespace imce

#endif  // IMCE_KERNELS_OPTIMIZE_OPTIMIZE_H_
