// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Sequential quadratic programming for equality constraints with
 *   a Lagrangian Hessian and an @f$\ell_1@f$ merit function
 *   (MinimizeSqp()); the method, conventions and outcomes are those
 *   stated in equality_constrained.h.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_OPTIMIZE_SQP_H_
#define IMCE_KERNELS_OPTIMIZE_SQP_H_

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <tuple>
#include <type_traits>
#include <utility>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/dense_factor.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/optimize/equality_constrained.h"
#include "imce/kernels/optimize/optimize.h"

namespace imce {

namespace internal_optimize_sqp {

/**
 * @brief The scratch memory of MinimizeSqp().
 * @ingroup imce_kernels
 */
struct SqpScratch {
  internal_optimize_equality::ConstraintScratch at;  ///< At @f$x_k@f$.
  Array<double, 1> g_trial;   ///< @f$\nabla f@f$ at the trial point.
  Array<double, 1> c_trial;   ///< @f$c@f$ at the trial point.
  Array<double, 1> trial;     ///< The trial point.
  Array<double, 1> step;      ///< @f$p@f$.
  Array<double, 1> estimate;  ///< @f$\hat\lambda@f$.
  Array<double, 2> a_trial;   ///< @f$A@f$ at the accepted trial point.
  Array<double, 2> w;         ///< @f$W_k@f$.
  Array<double, 2> kkt;       ///< The KKT matrix and its factor.
  Array<double, 2> rhs;       ///< The right-hand side and solution.
  Array<index_t, 1> pivots;   ///< The pivots of the factor.
};

/**
 * @brief The checks of the options (besides CheckShared()).
 * @param[in] options The options.
 * @return OK, or ErrorCode::kInvalidArgument for a parameter outside its
 *   range, or the refusals of the criteria.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status CheckOptions(const SqpOptions& options) noexcept {
  if (!internal_optimize::InOpen(options.sufficient_decrease, 0.0, 1.0)) {
    return Status(ErrorCode::kInvalidArgument,
                  "sufficient_decrease must lie in (0, 1)");
  }
  if (!internal_optimize::IsTolerance(options.initial_merit_weight)) {
    return Status(ErrorCode::kInvalidArgument,
                  "initial_merit_weight must be zero or positive of "
                  "magnitude in [2^-500, 2^500]");
  }
  if (options.max_rejections < 0 ||
      options.max_rejections > internal_optimize::kMaxTrials) {
    return Status(ErrorCode::kInvalidArgument,
                  "max_rejections must lie in [0, 1000]");
  }
  return internal_optimize::CheckCriteria(options.criteria);
}

/**
 * @brief Allocates the scratch memory.
 * @param[in] n The unknowns.
 * @param[in] p The constraints.
 * @param[out] scratch The memory.
 * @return OK or the allocation failure.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status AllocateSqp(extent_t n, extent_t p,
                                        SqpScratch& scratch) noexcept {
  Status status =
      internal_optimize_equality::AllocateConstraints(n, p, scratch.at);
  if (status.ok()) {
    status = internal_optimize::AllocateVectors(n, scratch.g_trial,
                                                scratch.trial, scratch.step);
  }
  if (status.ok()) {
    status = internal_optimize::AllocateVectors(p, scratch.c_trial,
                                                scratch.estimate);
  }
  if (!status.ok()) {
    return status;
  }
  Result<Array<double, 2>> a_trial = internal_optimize::HostMatrix(p, n);
  if (!a_trial.ok()) {
    return a_trial.status();
  }
  Result<Array<double, 2>> w = internal_optimize::HostMatrix(n, n);
  if (!w.ok()) {
    return w.status();
  }
  Result<Array<double, 2>> kkt = internal_optimize::HostMatrix(n + p, n + p);
  if (!kkt.ok()) {
    return kkt.status();
  }
  Result<Array<double, 2>> rhs = internal_optimize::HostMatrix(n + p, 1);
  if (!rhs.ok()) {
    return rhs.status();
  }
  const Result<Extents<1>> extents = MakeExtents(n + p);
  if (!extents.ok()) {
    return extents.status();
  }
  Result<Array<index_t, 1>> pivots =
      CreateArray<index_t>(MemorySpace::kHost, *extents);
  if (!pivots.ok()) {
    return pivots.status();
  }
  scratch.a_trial = std::move(a_trial).value();
  scratch.w = std::move(w).value();
  scratch.kkt = std::move(kkt).value();
  scratch.rhs = std::move(rhs).value();
  scratch.pivots = std::move(pivots).value();
  return Status::Ok();
}

/**
 * @brief Assembles and solves the KKT system for @f$p@f$ and
 *   @f$\hat\lambda@f$.
 * @param[in,out] scratch Reads w and at; writes step and estimate.
 * @return Whether the solve succeeded with a finite solution.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline bool SolveKkt(SqpScratch& scratch) noexcept {
  const ArrayView<double, 2> w = scratch.w.view();
  const ArrayView<double, 2> a = scratch.at.a.view();
  const ArrayView<double, 2> k = scratch.kkt.view();
  const ArrayView<double, 2> rhs = scratch.rhs.view();
  const ArrayView<double, 1> g = scratch.at.g.view();
  const ArrayView<double, 1> c = scratch.at.c.view();
  const index_t n = g.size();
  const index_t p = c.size();
  for (index_t j = 0; j < n + p; ++j) {
    for (index_t i = 0; i < n + p; ++i) {
      double entry = 0.0;
      if (i < n && j < n) {
        entry = w(i, j);
      } else if (i < n && j >= n) {
        entry = a(j - n, i);
      } else if (i >= n && j < n) {
        entry = a(i - n, j);
      }
      k(i, j) = entry;
    }
  }
  for (index_t i = 0; i < n; ++i) {
    rhs(i, 0) = -g(i);
  }
  for (index_t i = 0; i < p; ++i) {
    rhs(n + i, 0) = -c(i);
  }
  if (!LuFactor<double>(k, scratch.pivots.view()).ok() ||
      !LuSolve<double>(k, scratch.pivots.view(), rhs).ok()) {
    return false;
  }
  const ArrayView<double, 1> step = scratch.step.view();
  const ArrayView<double, 1> estimate = scratch.estimate.view();
  for (index_t i = 0; i < n; ++i) {
    step(i) = rhs(i, 0);
  }
  for (index_t i = 0; i < p; ++i) {
    estimate(i) = rhs(n + i, 0);
  }
  return internal_optimize::AllFinite(step) &&
         internal_optimize::AllFinite(estimate);
}

/**
 * @brief @f$\|v\|_1@f$, summed in index order.
 * @param[in] v The vector.
 * @return The norm.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline double Norm1(const ArrayView<double, 1>& v) noexcept {
  double sum = 0.0;
  for (index_t i = 0; i < v.size(); ++i) {
    sum += std::fabs(v(i));
  }
  return sum;
}

/**
 * @brief Updates the merit weight and returns the directional derivative
 *   @f$D@f$ of the file.
 * @param[in] scratch Reads at, step and estimate.
 * @param[in,out] nu @f$\nu@f$.
 * @return @f$D@f$.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline double MeritSlope(const SqpScratch& scratch,
                                       double& nu) noexcept {
  const double gp =
      internal_optimize::InnerProduct(scratch.at.g.view(), scratch.step.view());
  const double c1 = Norm1(scratch.at.c.view());
  nu = std::max(nu, 2.0 * internal_optimize::MaxNorm(scratch.estimate.view()));
  if (c1 > 0.0 && gp > 0.0) {
    nu = std::max(nu, 2.0 * gp / c1);
  }
  return gp - (nu * c1);
}

/**
 * @brief The backtracking on the merit function; leaves the accepted point
 *   in the trial and its step length in `alpha`.
 * @tparam Functions The tuple of the three functions.
 * @param[in] functions The functions.
 * @param[in] x The iterate.
 * @param[in] options The options.
 * @param[in] nu @f$\nu@f$.
 * @param[in] slope @f$D@f$.
 * @param[in,out] scratch The scratch.
 * @param[out] alpha The step length.
 * @param[out] value @f$f@f$ at the accepted point.
 * @param[in,out] report The report.
 * @return OK, or the failure.
 * @ingroup imce_kernels
 */
template <typename Functions>
[[nodiscard]] Status MeritSearch(Functions functions,
                                 const ArrayView<double, 1>& x,
                                 const SqpOptions& options, double nu,
                                 double slope, SqpScratch& scratch,
                                 double& alpha, double& value,
                                 OptimizeReport& report) noexcept {
  const double merit = report.objective + (nu * Norm1(scratch.at.c.view()));
  const ArrayView<double, 1> trial = scratch.trial.view();
  alpha = 1.0;
  for (std::int64_t rejections = 0;; ++rejections) {
    internal_optimize::Advance(x, scratch.step.view(), alpha, trial);
    if (internal_optimize::SameBits(trial, x)) {
      break;
    }
    if (internal_optimize::AllFinite(trial)) {
      Status status = internal_optimize_equality::EvaluateAll(
          functions, std::as_const(trial), value, scratch.g_trial.view(),
          scratch.c_trial.view(), scratch.at.a.view(), false, report);
      if (!status.ok()) {
        return internal_optimize::CallbackFailure(status, report);
      }
      if (internal_optimize::BelowLimit(value, options.criteria)) {
        return internal_optimize::Fail(OptimizeOutcome::kUnboundedBelow,
                                       report);
      }
      const double trial_merit = value + (nu * Norm1(scratch.c_trial.view()));
      if (std::isfinite(trial_merit) &&
          trial_merit <=
              merit + (options.sufficient_decrease * alpha * slope)) {
        return Status::Ok();
      }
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
 * @brief Copies a matrix of the same shape.
 * @param[in] from The source.
 * @param[out] to The destination.
 * @ingroup imce_kernels
 */
inline void CopyMatrix(const ArrayView<double, 2>& from,
                       const ArrayView<double, 2>& to) noexcept {
  for (index_t j = 0; j < from.extent(1); ++j) {
    for (index_t i = 0; i < from.extent(0); ++i) {
      to(i, j) = from(i, j);
    }
  }
}

/**
 * @brief Evaluates the Lagrangian Hessian at @f$(x_k, \lambda_k)@f$.
 * @tparam Hessian An OptimizeLagrangianHessian.
 * @param[in] hessian The function.
 * @param[in] x The iterate.
 * @param[in] lambda The multipliers.
 * @param[in,out] scratch Receives w.
 * @param[in,out] report Counts the call.
 * @return OK, kNotFinite or the callback's failure.
 * @ingroup imce_kernels
 */
template <typename Hessian>
[[nodiscard]] Status EvaluateHessian(Hessian& hessian,
                                     const ArrayView<double, 1>& x,
                                     const ArrayView<double, 1>& lambda,
                                     SqpScratch& scratch,
                                     OptimizeReport& report) noexcept {
  ++report.derivative_evaluations;
  Status status = hessian(x, std::as_const(lambda), scratch.w.view());
  if (!status.ok()) {
    return internal_optimize::CallbackFailure(status, report);
  }
  if (!internal_optimize_equality::MatrixFinite(scratch.w.view())) {
    return internal_optimize::Fail(OptimizeOutcome::kNotFinite, report);
  }
  return Status::Ok();
}

/**
 * @brief The iteration of MinimizeSqp() after the checks and the
 *   allocation.
 * @tparam Functions The tuple of the three functions.
 * @tparam Hessian An OptimizeLagrangianHessian.
 * @param[in] functions The functions.
 * @param[in] hessian The Lagrangian Hessian.
 * @param[in,out] x The iterate.
 * @param[in,out] lambda The multipliers.
 * @param[in] options The options.
 * @param[in,out] scratch The scratch.
 * @param[in,out] report The report.
 * @return As MinimizeSqp().
 * @ingroup imce_kernels
 */
template <typename Functions, typename Hessian>
[[nodiscard]] Status Iterate(Functions functions, Hessian& hessian,
                             const ArrayView<double, 1>& x,
                             const ArrayView<double, 1>& lambda,
                             const SqpOptions& options, SqpScratch& scratch,
                             OptimizeReport& report) noexcept {
  Status status = internal_optimize_equality::Begin(
      functions, x, lambda, options.criteria, scratch.at, report);
  if (!status.ok()) {
    return status;
  }
  double nu = options.initial_merit_weight;
  report.penalty = nu;
  for (std::int64_t k = 0;; ++k) {
    if (internal_optimize_equality::Finished(options.criteria,
                                             options.constraint_tolerance, k,
                                             report, status)) {
      return status;
    }
    status = EvaluateHessian(hessian, x, lambda, scratch, report);
    if (!status.ok()) {
      return status;
    }
    if (!SolveKkt(scratch)) {
      return internal_optimize::Fail(OptimizeOutcome::kLinearSolveFailure,
                                     report);
    }
    const double slope = MeritSlope(scratch, nu);
    report.penalty = nu;
    if (!(slope < 0.0)) {
      return internal_optimize::Fail(OptimizeOutcome::kLineSearchFailure,
                                     report);
    }
    double alpha = 0.0;
    double value = 0.0;
    status = MeritSearch(functions, x, options, nu, slope, scratch, alpha,
                         value, report);
    if (!status.ok()) {
      return status;
    }
    // The Jacobian at the trial point before it is accepted: a failure
    // leaves x_k, lambda_k and the report of x_k.
    ++report.constraint_jacobian_evaluations;
    const ArrayView<double, 1> trial = scratch.trial.view();
    status = std::get<2>(functions)(trial, scratch.a_trial.view());
    if (!status.ok()) {
      return internal_optimize::CallbackFailure(status, report);
    }
    if (!internal_optimize::AllFinite(scratch.g_trial.view()) ||
        !internal_optimize_equality::MatrixFinite(scratch.a_trial.view())) {
      return internal_optimize::Fail(OptimizeOutcome::kNotFinite, report);
    }
    internal_optimize::CopyVector(scratch.trial.view(), x);
    internal_optimize::CopyVector(scratch.g_trial.view(), scratch.at.g.view());
    internal_optimize::CopyVector(scratch.c_trial.view(), scratch.at.c.view());
    CopyMatrix(scratch.a_trial.view(), scratch.at.a.view());
    for (index_t i = 0; i < lambda.size(); ++i) {
      lambda(i) += alpha * (scratch.estimate.view()(i) - lambda(i));
    }
    ++report.iterations;
    status =
        internal_optimize_equality::Judge(value, lambda, scratch.at, report);
    if (!status.ok()) {
      return status;
    }
  }
}

}  // namespace internal_optimize_sqp

/**
 * @brief Minimises @f$f@f$ subject to @f$c(x) = 0@f$ by SQP with a
 *   Lagrangian Hessian (see equality_constrained.h).
 * @tparam Objective An OptimizeObjective.
 * @tparam Constraints An OptimizeVectorFunction writing the @f$p@f$
 *   constraints.
 * @tparam Jacobian An OptimizeMatrixFunction writing the @f$p \times n@f$
 *   constraint Jacobian.
 * @tparam Hessian An OptimizeLagrangianHessian.
 * @param[in] objective @f$f@f$ and @f$\nabla f@f$.
 * @param[in] constraints @f$c@f$.
 * @param[in] jacobian @f$A = c'@f$.
 * @param[in] hessian @f$\nabla^2_{xx} L@f$.
 * @param[in] p The number of constraints, at least 1.
 * @param[in,out] x @f$x_0@f$, host memory; on return the last accepted
 *   iterate.
 * @param[in,out] lambda @f$\lambda_0@f$, host memory, @f$p@f$ elements; on
 *   return the multipliers of the last accepted iterate.
 * @param[in] options The options, copied on entry.
 * @param[out] report What the minimisation did; written once the checks
 *   pass.
 * @return OK on kConverged; ErrorCode::kNumerical for the numerical
 *   outcomes of equality_constrained.h; the failed Status of a callback or
 *   an allocation. Refused before any callback, with `x`, `lambda` and
 *   `report` unchanged: the refusals of
 *   internal_optimize_equality::CheckShared() and CheckOptions().
 * @ingroup imce_kernels
 */
template <OptimizeObjective Objective, OptimizeVectorFunction Constraints,
          OptimizeMatrixFunction Jacobian, OptimizeLagrangianHessian Hessian>
[[nodiscard]] Status MinimizeSqp(Objective&& objective,
                                 Constraints&& constraints, Jacobian&& jacobian,
                                 Hessian&& hessian, extent_t p,
                                 const ArrayView<double, 1>& x,
                                 const ArrayView<double, 1>& lambda,
                                 const SqpOptions& options,
                                 OptimizeReport& report) noexcept {
  // A copy: x, lambda or the report may lie over the options.
  const SqpOptions settings = options;
  if (Status s = internal_optimize_sqp::CheckOptions(settings); !s.ok()) {
    return s;
  }
  if (Status s = internal_optimize_equality::CheckShared(
          p, x, lambda, report, settings.constraint_tolerance);
      !s.ok()) {
    return s;
  }
  report = OptimizeReport();
  internal_optimize_sqp::SqpScratch scratch;
  Status status = internal_optimize_sqp::AllocateSqp(x.size(), p, scratch);
  if (!status.ok()) {
    return internal_optimize::CallbackFailure(status, report);
  }
  using Functions = std::tuple<std::remove_reference_t<Objective>&,
                               std::remove_reference_t<Constraints>&,
                               std::remove_reference_t<Jacobian>&>;
  return internal_optimize_sqp::Iterate(
      Functions(objective, constraints, jacobian), hessian, x, lambda, settings,
      scratch, report);
}

}  // namespace imce

#endif  // IMCE_KERNELS_OPTIMIZE_SQP_H_
