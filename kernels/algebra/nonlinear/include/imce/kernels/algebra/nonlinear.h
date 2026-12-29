// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief The common part of the nonlinear solvers of kernels.algebra: the
 *   convergence criteria, the termination outcomes, the report and the
 *   checks shared by SolveFixedPoint() (fixed_point.h),
 *   SolveNonlinearNewton() (nonlinear_newton.h) and SolveNewtonKrylov()
 *   (newton_krylov.h).
 *
 * **Problem.** Each solver looks for @f$x \in \mathbb{R}^n@f$ (double, host
 * memory) with @f$F(x) = 0@f$: for Newton's method and Newton-Krylov
 * @f$F@f$ is the caller's residual, for the fixed-point iteration
 * @f$F(x) = G(x) - x@f$ for the caller's map @f$G@f$. Each starts from the
 * @f$x_0@f$ it is given and keeps the current iterate @f$x_k@f$ in the
 * caller's `x`.
 *
 * **Criteria** (NonlinearCriteria), all judged in the norm
 * NonlinearCriteria::norm (the maximum norm or the Euclidean norm, see
 * NonlinearNorm):
 * - *residual*: @f$x_k@f$ is accepted, NonlinearOutcome::kConvergedResidual,
 *   when @f$\|F(x_k)\| \le \theta = \max(\tau_a, \tau_r \|F(x_0)\|)@f$,
 *   @f$x_0@f$ included, with the absolute tolerance @f$\tau_a@f$ and the
 *   relative tolerance @f$\tau_r@f$;
 * - *step*: otherwise, for @f$k \ge 1@f$, @f$x_k@f$ is accepted,
 *   NonlinearOutcome::kConvergedStep, when the step that produced it changed
 *   the iterate and @f$\|x_k - x_{k-1}\| \le \max(\sigma_a, \sigma_r
 *   \|x_k\|)@f$ with the step tolerances @f$\sigma_a@f$ and @f$\sigma_r@f$
 *   (both 0 by default: the criterion is then never met, since a step that
 *   changes the iterate has a positive norm). The relative forms make the
 *   decisions independent of the scale of @f$x@f$ and @f$F@f$.
 * The difference @f$x_k - x_{k-1}@f$ is formed element by element in
 * double and its norm taken as for @f$F@f$.
 *
 * **Termination** (NonlinearOutcome). Besides the two criteria a solve ends
 * with ErrorCode::kNumerical and
 * - kIterationLimit: NonlinearCriteria::max_iterations iterations were
 *   taken and @f$x_k@f$ meets no criterion (0 iterations only judge
 *   @f$x_0@f$);
 * - kStagnation: a step left every element of the iterate unchanged
 *   (compared bit for bit) while no criterion was met;
 * - kLineSearchFailure: a line search rejected the allowed number of trial
 *   points (nonlinear_newton.h, newton_krylov.h);
 * - kTrustRegionFailure: a trust-region iteration rejected the allowed
 *   number of trial steps (nonlinear_newton.h);
 * - kLinearSolveFailure: the linear solve for a step failed (a singular
 *   or non-finite Jacobian, or a Krylov solve that gave no usable step);
 * - kNotFinite: @f$x_0@f$, a full step's iterate or the residual of an
 *   iterate the solver must accept has an element that is not finite;
 * and with the failed Status of a caller's function, returned unchanged,
 * as kCallbackFailure. On every outcome but kCallbackFailure after an
 * allocation failure, `x` holds the last accepted iterate, whose
 * residual norm, finite, is NonlinearReport::residual_norm (on
 * kNotFinite for @f$x_0@f$ `x` is unchanged and the norm is NaN); a trial
 * point that was rejected or not finite is never returned.
 *
 * **Numeric domain** (docs/OS.md). The tolerances and every scalar
 * parameter are checked: each must be finite and zero or of magnitude in
 * @f$[2^{-500}, 2^{500}]@f$, and each refusal is ErrorCode::kInvalidArgument.
 * The elements of @f$x_0@f$ are scanned once for finiteness (as the
 * existing SolveNewton() does) but not for their magnitude; the values
 * the caller's functions return are not scanned except as the solvers
 * state. Where an intermediate quantity overflows or underflows the result
 * is unspecified but memory-safe; the Euclidean norms are evaluated
 * scaled by the largest magnitude, so that they do not overflow for
 * in-domain vectors.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_ALGEBRA_NONLINEAR_H_
#define IMCE_KERNELS_ALGEBRA_NONLINEAR_H_

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas1.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/algebra/work.h"

namespace imce {

/**
 * @brief The norm in which the criteria of the nonlinear solvers are
 *   judged.
 * @ingroup imce_kernels
 */
enum class NonlinearNorm : std::uint8_t {
  /// @f$\|v\|_\infty = \max_i |v_i|@f$ (NaN when an element is NaN): the
  /// norm of the existing SolveNewton().
  kMax,
  /// @f$\|v\|_2 = m \sqrt{\sum_i (v_i / m)^2}@f$ with
  /// @f$m = \max_i |v_i|@f$ (0 for @f$m = 0@f$, NaN when an element is
  /// not finite), the terms added in index order.
  kEuclidean,
};

/**
 * @brief How a nonlinear solve ended (see the file).
 * @ingroup imce_kernels
 */
enum class NonlinearOutcome : std::uint8_t {
  /// No solve has written the report.
  kNotRun,
  /// The residual criterion was met.
  kConvergedResidual,
  /// The step criterion was met.
  kConvergedStep,
  /// The iteration limit was reached.
  kIterationLimit,
  /// A step left the iterate unchanged.
  kStagnation,
  /// A line search rejected the allowed number of trial points.
  kLineSearchFailure,
  /// A trust-region iteration rejected the allowed number of trial steps.
  kTrustRegionFailure,
  /// The linear solve for a step failed.
  kLinearSolveFailure,
  /// The initial guess, a full step's iterate or an accepted residual is
  /// not finite.
  kNotFinite,
  /// A caller's function, or an allocation, failed; its Status is
  /// returned.
  kCallbackFailure,
};

/**
 * @brief The convergence criteria shared by the nonlinear solvers.
 *
 * The defaults are those of the existing NewtonOptions: an absolute
 * tolerance of @f$10^{-12}@f$ on the maximum norm and 50 iterations.
 * @ingroup imce_kernels
 */
struct NonlinearCriteria {
  /// @f$\tau_a \ge 0@f$, the absolute tolerance on @f$\|F(x_k)\|@f$.
  double absolute_tolerance = 1e-12;
  /// @f$\tau_r \ge 0@f$, the tolerance relative to @f$\|F(x_0)\|@f$.
  double relative_tolerance = 0.0;
  /// @f$\sigma_a \ge 0@f$, the absolute tolerance on the step.
  double step_absolute_tolerance = 0.0;
  /// @f$\sigma_r \ge 0@f$, the step tolerance relative to @f$\|x_k\|@f$.
  double step_relative_tolerance = 0.0;
  /// The norm of the residual and of the step.
  NonlinearNorm norm = NonlinearNorm::kMax;
  /// The largest number of iterations, @f$\ge 0@f$.
  std::int64_t max_iterations = 50;
};

/**
 * @brief What a nonlinear solve did; written by every call that passed
 *   its checks.
 * @ingroup imce_kernels
 */
struct NonlinearReport {
  /// How the solve ended.
  NonlinearOutcome outcome = NonlinearOutcome::kNotRun;
  /// Iterations taken (as each solver defines them).
  std::int64_t iterations = 0;
  /// Evaluations of @f$F@f$ (or of @f$G@f$), finite-difference ones
  /// included.
  std::int64_t residual_evaluations = 0;
  /// Jacobians formed, analytic or by finite differences.
  std::int64_t jacobian_evaluations = 0;
  /// Trial points rejected by a line search or a trust region.
  std::int64_t rejected_steps = 0;
  /// Krylov solves started (newton_krylov.h), failed ones included.
  std::int64_t linear_solves = 0;
  /// Krylov iterations, summed over the linear solves.
  std::int64_t linear_iterations = 0;
  /// Applications of the Jacobian operator @f$J_k@f$ by the Krylov solves,
  /// as SolveKrylov() reports them (KrylovReport::operator_applications),
  /// summed.
  std::int64_t jacobian_products = 0;
  /// Applications of the preconditioners by the Krylov solves
  /// (KrylovReport::preconditioner_applications), summed.
  std::int64_t preconditioner_applications = 0;
  /// Krylov solves that ended without meeting their tolerance but gave a
  /// step that was used (newton_krylov.h).
  std::int64_t inexact_linear_solves = 0;
  /// @f$\theta = \max(\tau_a, \tau_r \|F(x_0)\|)@f$; NaN until then.
  double threshold = std::numeric_limits<double>::quiet_NaN();
  /// @f$\|F(x_0)\|@f$; NaN until it is evaluated.
  double initial_residual_norm = std::numeric_limits<double>::quiet_NaN();
  /// @f$\|F(x)\|@f$ of the iterate in `x`; NaN until then.
  double residual_norm = std::numeric_limits<double>::quiet_NaN();
  /// @f$\|x_k - x_{k-1}\|@f$ of the last accepted step; NaN before one.
  double step_norm = std::numeric_limits<double>::quiet_NaN();
};

namespace internal_nonlinear {

/// @brief @f$2^{-500}@f$, the smallest positive magnitude in the domain.
inline constexpr double kDomainLow = 0x1p-500;
/// @brief @f$2^{500}@f$, the largest magnitude in the domain.
inline constexpr double kDomainHigh = 0x1p500;

/**
 * @brief Whether a scalar parameter lies in the numeric domain.
 * @param[in] value The parameter.
 * @return `true` for zero (either sign) and for finite values of
 *   magnitude in @f$[2^{-500}, 2^{500}]@f$.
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
 * @brief Whether a parameter lies in a closed interval.
 * @param[in] value The parameter.
 * @param[in] low The lower end.
 * @param[in] high The upper end.
 * @return `true` for @f$low \le value \le high@f$ (never for NaN).
 * @ingroup imce_kernels
 */
[[nodiscard]] inline bool InRange(double value, double low,
                                  double high) noexcept {
  return value >= low && value <= high;
}

/**
 * @brief Whether a parameter lies in a half-open interval.
 * @param[in] value The parameter.
 * @param[in] low The lower end, included.
 * @param[in] high The upper end, excluded.
 * @return `true` for @f$low \le value < high@f$ (never for NaN).
 * @ingroup imce_kernels
 */
[[nodiscard]] inline bool InHalfOpenRange(double value, double low,
                                          double high) noexcept {
  return value >= low && value < high;
}

/**
 * @brief Whether a tolerance is usable: in the domain and not negative.
 * @param[in] value The tolerance.
 * @return `true` for 0, -0 and positive in-domain values.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline bool IsTolerance(double value) noexcept {
  return InDomain(value) && !(value < 0.0);
}

/**
 * @brief The norm of a host vector.
 * @param[in] v A vector in host memory.
 * @param[in] norm Which norm.
 * @return The norm, 0 for an empty vector, NaN when an element is NaN
 *   (and, for the Euclidean norm, not finite).
 * @ingroup imce_kernels
 */
[[nodiscard]] inline double Norm(const VectorView& v,
                                 NonlinearNorm norm) noexcept {
  double largest = 0.0;
  for (index_t i = 0; i < v.size(); ++i) {
    const double magnitude = std::fabs(v(i));
    if (std::isnan(magnitude)) {
      return magnitude;
    }
    largest = std::max(largest, magnitude);
  }
  if (norm == NonlinearNorm::kMax || largest == 0.0) {
    return largest;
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
 * @brief The Euclidean norm of a host vector (Norm() with
 *   NonlinearNorm::kEuclidean).
 * @param[in] v A vector in host memory.
 * @return As Norm().
 * @ingroup imce_kernels
 */
[[nodiscard]] inline double Norm2(const VectorView& v) noexcept {
  return Norm(v, NonlinearNorm::kEuclidean);
}

/**
 * @brief Whether every element of a host vector is finite.
 * @param[in] v A vector in host memory.
 * @return `true` when no element is infinite or NaN.
 * @ingroup imce_kernels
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
 * @brief Whether two host vectors of one size hold the same bits.
 * @param[in] a One vector.
 * @param[in] b The other.
 * @return `true` when every element has the same bit pattern.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline bool SameBits(const VectorView& a,
                                   const VectorView& b) noexcept {
  for (index_t i = 0; i < a.size(); ++i) {
    if (std::bit_cast<std::uint64_t>(a(i)) !=
        std::bit_cast<std::uint64_t>(b(i))) {
      return false;
    }
  }
  return true;
}

/**
 * @brief Copies one host vector into another of the same size.
 * @param[in] from The source.
 * @param[out] to The destination.
 * @ingroup imce_kernels
 */
inline void CopyVector(const VectorView& from, const VectorView& to) noexcept {
  for (index_t i = 0; i < from.size(); ++i) {
    to(i) = from(i);
  }
}

/**
 * @brief @f$\|a - b\|@f$ of two host vectors of one size, the difference
 *   formed in `scratch`.
 * @param[in] a One vector.
 * @param[in] b The other.
 * @param[out] scratch A vector of the same size, overwritten.
 * @param[in] norm Which norm.
 * @return The norm of the difference.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline double DifferenceNorm(const VectorView& a,
                                           const VectorView& b,
                                           const VectorView& scratch,
                                           NonlinearNorm norm) noexcept {
  for (index_t i = 0; i < a.size(); ++i) {
    scratch(i) = a(i) - b(i);
  }
  return Norm(scratch, norm);
}

/**
 * @brief Whether two byte ranges share an address.
 * @param[in] a The first byte of one range.
 * @param[in] a_bytes Its length.
 * @param[in] b The first byte of the other range.
 * @param[in] b_bytes Its length.
 * @return `true` when both are non-empty and intersect.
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
 * @brief The checks of the criteria.
 * @param[in] criteria The criteria.
 * @return OK, or ErrorCode::kInvalidArgument for a norm outside its
 *   enumerators, a tolerance negative or outside the domain, or a negative
 *   iteration limit.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status CheckCriteria(
    const NonlinearCriteria& criteria) noexcept {
  if (criteria.norm != NonlinearNorm::kMax &&
      criteria.norm != NonlinearNorm::kEuclidean) {
    return Status(ErrorCode::kInvalidArgument,
                  "a NonlinearNorm outside its enumerators");
  }
  if (!IsTolerance(criteria.absolute_tolerance) ||
      !IsTolerance(criteria.relative_tolerance) ||
      !IsTolerance(criteria.step_absolute_tolerance) ||
      !IsTolerance(criteria.step_relative_tolerance)) {
    return Status(ErrorCode::kInvalidArgument,
                  "a tolerance must be zero or positive of magnitude in "
                  "[2^-500, 2^500]");
  }
  if (criteria.max_iterations < 0) {
    return Status(ErrorCode::kInvalidArgument,
                  "max_iterations must not be negative");
  }
  return Status::Ok();
}

/**
 * @brief The checks of the iterate shared by the solvers.
 * @param[in] x The initial guess.
 * @param[in] report The report, which `x` must not overlap.
 * @param[in] work The work, which `x` must not overlap.
 * @return OK; ErrorCode::kMemoryAccess for an `x` outside host memory;
 *   ErrorCode::kInvalidArgument for an `x` over the report or the work.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status CheckIterate(const VectorView& x,
                                         const NonlinearReport& report,
                                         const AlgebraWork& work) noexcept {
  if (x.space() != MemorySpace::kHost) {
    return Status(ErrorCode::kMemoryAccess,
                  "the nonlinear solvers work in host memory; copy x to the "
                  "host");
  }
  const extent_t bytes = x.layout().required_span() * extent_t{sizeof(double)};
  if (Overlap(x.data(), bytes, &report, sizeof(report)) ||
      Overlap(x.data(), bytes, &work, sizeof(work))) {
    return Status(ErrorCode::kInvalidArgument,
                  "x shares memory with the report or the work");
  }
  return Status::Ok();
}

/**
 * @brief Allocates a host vector of @f$n@f$ elements.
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
 * @brief Allocates a host matrix of @f$m \times n@f$ elements.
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
 * @brief The judgement of an accepted iterate against the criteria.
 * @param[in] criteria The criteria.
 * @param[in] residual_norm @f$\|F(x_k)\|@f$, finite.
 * @param[in] threshold @f$\theta@f$.
 * @param[in] k The iteration number of @f$x_k@f$.
 * @param[in] step_norm @f$\|x_k - x_{k-1}\|@f$ (ignored for @f$k = 0@f$).
 * @param[in] x_norm @f$\|x_k\|@f$ (ignored for @f$k = 0@f$).
 * @return kConvergedResidual, kConvergedStep, or kNotRun when no criterion
 *   is met.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline NonlinearOutcome Judge(const NonlinearCriteria& criteria,
                                            double residual_norm,
                                            double threshold, std::int64_t k,
                                            double step_norm,
                                            double x_norm) noexcept {
  if (residual_norm <= threshold) {
    return NonlinearOutcome::kConvergedResidual;
  }
  if (k > 0 && step_norm > 0.0 &&
      step_norm <= std::max(criteria.step_absolute_tolerance,
                            criteria.step_relative_tolerance * x_norm)) {
    return NonlinearOutcome::kConvergedStep;
  }
  return NonlinearOutcome::kNotRun;
}

/**
 * @brief The Status that ends a solve with a numerical outcome.
 * @param[in] outcome The outcome.
 * @return ErrorCode::kNumerical with a message naming the outcome.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status NumericalFailure(
    NonlinearOutcome outcome) noexcept {
  switch (outcome) {
    case NonlinearOutcome::kIterationLimit:
      return Status(ErrorCode::kNumerical,
                    "no criterion was met within max_iterations iterations");
    case NonlinearOutcome::kStagnation:
      return Status(ErrorCode::kNumerical,
                    "a step left the iterate unchanged (stagnation)");
    case NonlinearOutcome::kLineSearchFailure:
      return Status(ErrorCode::kNumerical,
                    "the line search found no sufficient decrease");
    case NonlinearOutcome::kTrustRegionFailure:
      return Status(ErrorCode::kNumerical,
                    "the trust region rejected the allowed number of steps");
    case NonlinearOutcome::kLinearSolveFailure:
      return Status(ErrorCode::kNumerical,
                    "the linear solve for a step failed");
    case NonlinearOutcome::kNotFinite:
    default:
      return Status(ErrorCode::kNumerical,
                    "an iterate or a residual is not finite");
  }
}

/**
 * @brief Starts a solve: refuses an @f$x_0@f$ that is not finite,
 *   evaluates @f$F(x_0)@f$ and writes the threshold and the norms.
 * @tparam Evaluate A function `Status(const VectorView& x, const
 *   VectorView& f)` that writes @f$F(x)@f$ and counts the evaluation.
 * @param[in] evaluate The counted evaluation.
 * @param[in] x @f$x_0@f$.
 * @param[out] f @f$F(x_0)@f$.
 * @param[in] criteria The criteria.
 * @param[in,out] report Receives the threshold, the norms and, on failure,
 *   the outcome.
 * @return OK to continue; kNotFinite (for @f$x_0@f$ or @f$F(x_0)@f$) or the
 *   failed Status of the evaluation otherwise.
 * @ingroup imce_kernels
 */
template <typename Evaluate>
[[nodiscard]] Status Begin(Evaluate& evaluate, const VectorView& x,
                           const VectorView& f,
                           const NonlinearCriteria& criteria,
                           NonlinearReport& report) noexcept {
  if (!AllFinite(x)) {
    report.outcome = NonlinearOutcome::kNotFinite;
    return NumericalFailure(report.outcome);
  }
  Status status = evaluate(x, f);
  if (!status.ok()) {
    report.outcome = NonlinearOutcome::kCallbackFailure;
    return status;
  }
  const double norm = Norm(f, criteria.norm);
  report.initial_residual_norm = norm;
  report.threshold =
      std::max(criteria.absolute_tolerance, criteria.relative_tolerance * norm);
  if (!std::isfinite(norm)) {
    report.outcome = NonlinearOutcome::kNotFinite;
    return NumericalFailure(report.outcome);
  }
  report.residual_norm = norm;
  return Status::Ok();
}

/**
 * @brief Judges the accepted iterate @f$x_k@f$ (its residual norm is
 *   NonlinearReport::residual_norm) against the criteria and the limit.
 * @param[in] x @f$x_k@f$.
 * @param[in] criteria The criteria.
 * @param[in] k The iteration number.
 * @param[in,out] report Receives the outcome when the solve ends.
 * @param[out] status OK on convergence, the failure at the limit.
 * @return Whether the solve ends.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline bool Finished(const VectorView& x,
                                   const NonlinearCriteria& criteria,
                                   std::int64_t k, NonlinearReport& report,
                                   Status& status) noexcept {
  const double x_norm = k > 0 ? Norm(x, criteria.norm) : 0.0;
  const NonlinearOutcome judged =
      Judge(criteria, report.residual_norm, report.threshold, k,
            report.step_norm, x_norm);
  if (judged != NonlinearOutcome::kNotRun) {
    report.outcome = judged;
    status = Status::Ok();
    return true;
  }
  if (k == criteria.max_iterations) {
    report.outcome = NonlinearOutcome::kIterationLimit;
    status = NumericalFailure(report.outcome);
    return true;
  }
  return false;
}

/**
 * @brief Checks and evaluates a full step's iterate: not finite is
 *   kNotFinite, equal to @f$x_k@f$ bit for bit is kStagnation, a residual
 *   whose norm is not finite is kNotFinite.
 * @tparam Evaluate As for Begin().
 * @param[in] evaluate The counted evaluation.
 * @param[in] x @f$x_k@f$.
 * @param[in] trial The iterate of the full step.
 * @param[out] f_trial Its residual.
 * @param[in] norm The norm of the criteria.
 * @param[in,out] report Receives the outcome on failure.
 * @param[out] trial_norm @f$\|F\|@f$ at the trial point.
 * @return OK, or the failure.
 * @ingroup imce_kernels
 */
template <typename Evaluate>
[[nodiscard]] Status TryFullStep(Evaluate& evaluate, const VectorView& x,
                                 const VectorView& trial,
                                 const VectorView& f_trial, NonlinearNorm norm,
                                 NonlinearReport& report,
                                 double& trial_norm) noexcept {
  if (!AllFinite(trial)) {
    report.outcome = NonlinearOutcome::kNotFinite;
    return NumericalFailure(report.outcome);
  }
  if (SameBits(trial, x)) {
    report.outcome = NonlinearOutcome::kStagnation;
    return NumericalFailure(report.outcome);
  }
  Status status = evaluate(trial, f_trial);
  if (!status.ok()) {
    report.outcome = NonlinearOutcome::kCallbackFailure;
    return status;
  }
  trial_norm = Norm(f_trial, norm);
  if (!std::isfinite(trial_norm)) {
    report.outcome = NonlinearOutcome::kNotFinite;
    return NumericalFailure(report.outcome);
  }
  return Status::Ok();
}

/**
 * @brief Accepts a trial point: records the step norm and copies the point
 *   and its residual into the iterate and the current residual.
 * @param[in] trial The trial point.
 * @param[in] f_trial Its residual.
 * @param[in] trial_norm Its residual norm.
 * @param[in] norm The norm of the criteria.
 * @param[in,out] x The iterate.
 * @param[in,out] f The current residual.
 * @param[out] scratch Overwritten.
 * @param[in,out] report Receives the step and residual norms.
 * @ingroup imce_kernels
 */
inline void Accept(const VectorView& trial, const VectorView& f_trial,
                   double trial_norm, NonlinearNorm norm, const VectorView& x,
                   const VectorView& f, const VectorView& scratch,
                   NonlinearReport& report) noexcept {
  report.step_norm = DifferenceNorm(trial, x, scratch, norm);
  CopyVector(trial, x);
  CopyVector(f_trial, f);
  report.residual_norm = trial_norm;
}

}  // namespace internal_nonlinear

}  // namespace imce

#endif  // IMCE_KERNELS_ALGEBRA_NONLINEAR_H_
