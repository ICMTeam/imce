// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Minimisation subject to equality constraints @f$c(x) = 0@f$,
 *   @f$c : \mathbb{R}^n \to \mathbb{R}^p@f$, by an augmented Lagrangian
 *   (MinimizeAugmentedLagrangian()) and by sequential quadratic
 *   programming (MinimizeSqp(), sqp.h, which shares this file's
 *   conventions).
 *
 * **Convention and measure.** The Lagrangian is @f$L(x, \lambda) = f(x) +
 * \lambda^T c(x)@f$, so a KKT point has @f$\nabla f(x) + A(x)^T \lambda =
 * 0@f$ and @f$c(x) = 0@f$, with the constraint Jacobian @f$A = c'@f$
 * (@f$p \times n@f$). The minimisers keep the multipliers in the caller's
 * `lambda` (@f$\lambda_0@f$ on entry). An iterate is converged,
 * OptimizeOutcome::kConverged, when the stationarity
 * @f$\pi = \|\nabla f(x) + A(x)^T \lambda\|_\infty \le \theta@f$
 * (optimize.h, with @f$\pi(x_0, \lambda_0)@f$ as the reference of the
 * relative tolerance) and the violation @f$\|c(x)\|_\infty \le \tau_c@f$
 * (the constraint tolerance of the options); OptimizeReport::optimality
 * holds @f$\pi@f$ and OptimizeReport::constraint_violation the violation.
 * The constraint function, its Jacobian and the objective are evaluated
 * at @f$x_0@f$ and at every accepted iterate; a value, gradient,
 * constraint or Jacobian at @f$x_0@f$ (or a @f$\lambda_0@f$) that is not
 * finite ends the minimisation with OptimizeOutcome::kNotFinite. The
 * lower limit OptimizeCriteria::objective_lower_limit applies to @f$f@f$
 * (never to @f$L_A@f$ or the merit function) at every evaluation: at
 * @f$x_0@f$, at each inner trial point of the augmented Lagrangian and at
 * its evaluation of the inner result, and at each SQP trial point; a finite
 * @f$f@f$ below it ends the minimisation with OptimizeOutcome::kUnboundedBelow,
 * `x` and @f$\lambda@f$ at the last accepted (outer) iterate. When a callback
 * fails at @f$x_0@f$ after the objective succeeded, OptimizeReport::objective
 * holds @f$f(x_0)@f$.
 *
 * **Augmented Lagrangian** (Nocedal and Wright, Framework 17.3, with
 * exact inner tolerances). With penalty @f$\mu@f$ the inner problem
 * minimises @f$L_A(x) = f(x) + \lambda^T c(x) + \tfrac{\mu}{2}
 * \|c(x)\|_2^2@f$, @f$\nabla L_A = \nabla f + A^T (\lambda + \mu c)@f$,
 * by MinimizeUnconstrained()'s iteration (unconstrained.h, with
 * AugmentedLagrangianOptions::inner; its absolute tolerance replaced by
 * @f$\theta@f$, its relative tolerance by 0) from the current iterate. A
 * value, gradient, constraint or Jacobian that is not finite at a trial
 * point makes that point unusable to the inner line search. After each
 * inner minimisation that converged, reached its iteration limit or ended
 * with a line-search failure (an inexact inner solution: early in the
 * outer iteration @f$L_A@f$ need not be small at its minimiser, so its
 * decreases can fall below rounding before @f$\theta@f$ is met; `x` is
 * then the inner minimisation's last accepted iterate),
 * @f$f@f$, @f$c@f$ and @f$A@f$ are evaluated again at its result @f$x@f$
 * and @f$\lambda \leftarrow \lambda + \mu c(x)@f$ (so @f$\pi@f$ is
 * @f$\|\nabla L_A(x)\|_\infty@f$ as the inner minimisation judged it, for
 * a deterministic objective); this is one (outer) iteration. If the
 * violation has not fallen to a quarter of the previous one, @f$\mu
 * \leftarrow \gamma \mu@f$ (AugmentedLagrangianOptions::penalty_growth); a
 * @f$\mu@f$ above AugmentedLagrangianOptions::max_penalty ends the
 * minimisation with OptimizeOutcome::kPenaltyLimit (the usual end for
 * inconsistent constraints). Any other inner outcome, a callback that
 * fails at the inner result, or a value, gradient, constraint or Jacobian
 * there that is not finite (OptimizeOutcome::kNotFinite) ends the
 * minimisation with that outcome, `x` restored to the iterate the outer
 * iteration started from (the last accepted outer iterate) and
 * @f$\lambda@f$ unchanged.
 * OptimizeReport::inner_iterations sums the inner iterations;
 * OptimizeReport::penalty is the final @f$\mu@f$.
 *
 * **SQP** (Nocedal and Wright, Algorithm 18.3 with an @f$\ell_1@f$ merit
 * function). At @f$(x_k, \lambda_k)@f$ the caller's Lagrangian Hessian
 * @f$W_k = \nabla^2_{xx} L(x_k, \lambda_k)@f$ is evaluated (an entry that is
 * not finite is OptimizeOutcome::kNotFinite) and the KKT system
 * @f$\begin{bmatrix} W_k & A_k^T \\ A_k & 0 \end{bmatrix}
 * \begin{bmatrix} p \\ \hat\lambda \end{bmatrix} =
 * -\begin{bmatrix} \nabla f_k \\ c_k \end{bmatrix}@f$
 * is solved by LuFactor() and LuSolve() (dense_factor.h); a factor
 * reported singular or a solution that is not finite ends the
 * minimisation with OptimizeOutcome::kLinearSolveFailure. The merit
 * function is @f$\phi(x) = f(x) + \nu \|c(x)\|_1@f$ with @f$\nu \leftarrow
 * \max(\nu, 2 \|\hat\lambda\|_\infty, 2 \nabla f_k^T p / \|c_k\|_1)@f$ (the
 * last term only when @f$c_k \ne 0@f$ and it is positive; @f$\nu_0@f$
 * SqpOptions::initial_merit_weight); its directional derivative is
 * @f$D = \nabla f_k^T p - \nu \|c_k\|_1@f$, negative in the usual case
 * but not always (for example @f$D = 0@f$ when @f$\nabla f_k^T p = 0@f$,
 * @f$\hat\lambda = 0@f$ and @f$\nu_0 = 0@f$); a @f$D@f$ that is not
 * negative ends the minimisation with
 * OptimizeOutcome::kLineSearchFailure. The step is
 * @f$x_{k+1} = x_k + \alpha p@f$ for the first @f$\alpha@f$ of
 * @f$1, 1/2, 1/4, \dots@f$ with @f$\phi(x_k + \alpha p) \le \phi(x_k) + c_1
 * \alpha D@f$ (SqpOptions::sufficient_decrease; a trial whose value or
 * constraints are not finite is rejected), and @f$\lambda_{k+1} =
 * \lambda_k + \alpha (\hat\lambda - \lambda_k)@f$; the constraint
 * Jacobian is evaluated at that point before it is accepted, so a failure
 * of it, or a gradient or Jacobian there that is not finite
 * (OptimizeOutcome::kNotFinite), leaves @f$(x_k, \lambda_k)@f$ and their
 * report. Rejected trials are
 * counted; after SqpOptions::max_rejections rejections at one iterate the
 * next, or a trial point equal to @f$x_k@f$, ends the minimisation with
 * OptimizeOutcome::kLineSearchFailure. OptimizeReport::penalty is the
 * final @f$\nu@f$.
 *
 * **Counts.** OptimizeReport::objective_evaluations,
 * constraint_evaluations and constraint_jacobian_evaluations count the
 * calls of each function, derivative_evaluations the Lagrangian Hessians
 * (SQP). Neither minimiser handles bounds or inequalities.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_OPTIMIZE_EQUALITY_CONSTRAINED_H_
#define IMCE_KERNELS_OPTIMIZE_EQUALITY_CONSTRAINED_H_

#include <algorithm>
#include <cmath>
#include <concepts>
#include <cstdint>
#include <limits>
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
#include "imce/kernels/optimize/optimize.h"
#include "imce/kernels/optimize/unconstrained.h"

namespace imce {

/**
 * @brief A Lagrangian Hessian: called as `hessian(x, lambda, matrix)`, it
 *   writes @f$\nabla^2 f(x) + \sum_i \lambda_i \nabla^2 c_i(x)@f$ into the
 *   @f$n \times n@f$ `matrix` (host memory, every entry) and returns a
 *   Status.
 * @tparam F The callable.
 * @ingroup imce_kernels
 */
template <typename F>
concept OptimizeLagrangianHessian =
    std::invocable<F&, const ArrayView<double, 1>&, const ArrayView<double, 1>&,
                   const ArrayView<double, 2>&> &&
    std::same_as<std::invoke_result_t<F&, const ArrayView<double, 1>&,
                                      const ArrayView<double, 1>&,
                                      const ArrayView<double, 2>&>,
                 Status>;

/**
 * @brief The options of MinimizeAugmentedLagrangian().
 * @ingroup imce_kernels
 */
struct AugmentedLagrangianOptions {
  /// The outer stopping rules (tolerance on @f$\pi@f$, outer iterations).
  OptimizeCriteria criteria;
  /// @f$\tau_c \ge 0@f$, the tolerance on @f$\|c\|_\infty@f$.
  double constraint_tolerance = 1e-8;
  /// @f$\mu_0 > 0@f$.
  double initial_penalty = 10.0;
  /// @f$\gamma > 1@f$.
  double penalty_growth = 10.0;
  /// The largest @f$\mu@f$, at least @f$\mu_0@f$.
  double max_penalty = 1e12;
  /// The inner minimiser (its tolerances are replaced, see the file).
  UnconstrainedOptions inner;
};

/**
 * @brief The options of MinimizeSqp().
 * @ingroup imce_kernels
 */
struct SqpOptions {
  /// The stopping rules.
  OptimizeCriteria criteria;
  /// @f$\tau_c \ge 0@f$, the tolerance on @f$\|c\|_\infty@f$.
  double constraint_tolerance = 1e-8;
  /// @f$c_1 \in (0, 1)@f$ of the merit backtracking.
  double sufficient_decrease = 1e-4;
  /// @f$\nu_0 \ge 0@f$.
  double initial_merit_weight = 0.0;
  /// Rejections allowed at one iterate, in @f$[0, 1000]@f$.
  std::int64_t max_rejections = 50;
};

namespace internal_optimize_equality {

/**
 * @brief The constraint values and Jacobian at a point, with the
 *   objective gradient.
 * @ingroup imce_kernels
 */
struct ConstraintScratch {
  Array<double, 1> g;        ///< @f$\nabla f@f$.
  Array<double, 1> c;        ///< @f$c@f$.
  Array<double, 2> a;        ///< @f$A@f$.
  Array<double, 1> w;        ///< A multiplier vector.
  Array<double, 1> x_saved;  ///< The last outer iterate.
};

/**
 * @brief The checks shared by both minimisers.
 * @param[in] p The number of constraints.
 * @param[in] x The iterate.
 * @param[in] lambda The multipliers.
 * @param[in] report The report.
 * @param[in] constraint_tolerance @f$\tau_c@f$.
 * @return OK; ErrorCode::kShape for @f$p < 1@f$ or `lambda` without
 *   @f$p@f$ elements; ErrorCode::kMemoryAccess for `lambda` outside host
 *   memory; ErrorCode::kInvalidArgument for `lambda` over `x` or the
 *   report, or @f$\tau_c@f$ negative or outside the domain.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status CheckShared(extent_t p,
                                        const ArrayView<double, 1>& x,
                                        const ArrayView<double, 1>& lambda,
                                        const OptimizeReport& report,
                                        double constraint_tolerance) noexcept {
  if (!internal_optimize::IsTolerance(constraint_tolerance)) {
    return Status(ErrorCode::kInvalidArgument,
                  "constraint_tolerance must be zero or positive of "
                  "magnitude in [2^-500, 2^500]");
  }
  if (Status s = internal_optimize::CheckIterate(x, report); !s.ok()) {
    return s;
  }
  if (lambda.space() != MemorySpace::kHost) {
    return Status(ErrorCode::kMemoryAccess, "lambda must be in host memory");
  }
  if (p < 1 || lambda.size() != p) {
    return Status(ErrorCode::kShape,
                  "p must be at least 1 and lambda must have p elements");
  }
  if (internal_optimize::Overlap(lambda.data(),
                                 internal_optimize::Bytes(lambda), x.data(),
                                 internal_optimize::Bytes(x)) ||
      internal_optimize::OverReport(lambda, report)) {
    return Status(ErrorCode::kInvalidArgument,
                  "lambda shares memory with x or the report");
  }
  return Status::Ok();
}

/**
 * @brief Allocates the constraint scratch.
 * @param[in] n The unknowns.
 * @param[in] p The constraints.
 * @param[out] scratch The scratch.
 * @return OK or the allocation failure.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status AllocateConstraints(
    extent_t n, extent_t p, ConstraintScratch& scratch) noexcept {
  Status status =
      internal_optimize::AllocateVectors(n, scratch.g, scratch.x_saved);
  if (status.ok()) {
    status = internal_optimize::AllocateVectors(p, scratch.c, scratch.w);
  }
  if (!status.ok()) {
    return status;
  }
  Result<Array<double, 2>> a = internal_optimize::HostMatrix(p, n);
  if (!a.ok()) {
    return a.status();
  }
  scratch.a = std::move(a).value();
  return Status::Ok();
}

/**
 * @brief @f$\|g + A^T w\|_\infty@f$.
 * @param[in] g The gradient.
 * @param[in] a The constraint Jacobian.
 * @param[in] w The multipliers.
 * @return The norm (NaN when an element is NaN).
 * @ingroup imce_kernels
 */
[[nodiscard]] inline double Stationarity(
    const ArrayView<double, 1>& g, const ArrayView<double, 2>& a,
    const ArrayView<double, 1>& w) noexcept {
  double largest = 0.0;
  for (index_t j = 0; j < g.size(); ++j) {
    double sum = g(j);
    for (index_t i = 0; i < w.size(); ++i) {
      sum += a(i, j) * w(i);
    }
    if (std::isnan(sum)) {
      return sum;
    }
    largest = std::max(largest, std::fabs(sum));
  }
  return largest;
}

/**
 * @brief Whether every entry of a matrix is finite.
 * @param[in] a The matrix.
 * @return Whether it is.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline bool MatrixFinite(const ArrayView<double, 2>& a) noexcept {
  for (index_t j = 0; j < a.extent(1); ++j) {
    for (index_t i = 0; i < a.extent(0); ++i) {
      if (!std::isfinite(a(i, j))) {
        return false;
      }
    }
  }
  return true;
}

/**
 * @brief Evaluates @f$f@f$, @f$\nabla f@f$, @f$c@f$ and (optionally)
 *   @f$A@f$ at a point, counting each call.
 * @tparam Objective An OptimizeObjective.
 * @tparam Constraints An OptimizeVectorFunction.
 * @tparam Jacobian An OptimizeMatrixFunction.
 * @param[in] functions The three functions.
 * @param[in] x The point.
 * @param[out] value @f$f(x)@f$.
 * @param[out] g @f$\nabla f(x)@f$.
 * @param[out] c @f$c(x)@f$.
 * @param[out] a @f$A(x)@f$, written when `with_jacobian`.
 * @param[in] with_jacobian Whether to evaluate @f$A@f$.
 * @param[in,out] report Counts the calls.
 * @return The first failed Status, or OK.
 * @ingroup imce_kernels
 */
template <typename Objective, typename Constraints, typename Jacobian>
[[nodiscard]] Status EvaluateAll(
    std::tuple<Objective&, Constraints&, Jacobian&> functions,
    const ArrayView<double, 1>& x, double& value, const ArrayView<double, 1>& g,
    const ArrayView<double, 1>& c, const ArrayView<double, 2>& a,
    bool with_jacobian, OptimizeReport& report) noexcept {
  ++report.objective_evaluations;
  Status status = std::get<0>(functions)(x, value, g);
  if (!status.ok()) {
    return status;
  }
  ++report.constraint_evaluations;
  status = std::get<1>(functions)(x, c);
  if (!status.ok() || !with_jacobian) {
    return status;
  }
  ++report.constraint_jacobian_evaluations;
  return std::get<2>(functions)(x, a);
}

/**
 * @brief Writes the value, violation and stationarity of an evaluated
 *   iterate for the multipliers `w`.
 * @param[in] value @f$f@f$ at the iterate.
 * @param[in] w The multipliers to judge with.
 * @param[in] scratch Holds g, c and a of the iterate.
 * @param[in,out] report The report.
 * @return OK, or kNotFinite.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status Judge(double value, const ArrayView<double, 1>& w,
                                  const ConstraintScratch& scratch,
                                  OptimizeReport& report) noexcept {
  report.objective = value;
  report.constraint_violation = internal_optimize::MaxNorm(scratch.c.view());
  report.optimality = Stationarity(scratch.g.view(), scratch.a.view(), w);
  if (!std::isfinite(value) ||
      !internal_optimize::AllFinite(scratch.g.view()) ||
      !std::isfinite(report.constraint_violation) ||
      !MatrixFinite(scratch.a.view()) || !internal_optimize::AllFinite(w)) {
    return internal_optimize::Fail(OptimizeOutcome::kNotFinite, report);
  }
  return Status::Ok();
}

/**
 * @brief Evaluates everything at an iterate and judges it with the
 *   multipliers `w`.
 * @tparam Functions The tuple of the three functions.
 * @param[in] functions The functions.
 * @param[in] x The iterate.
 * @param[in] w The multipliers to judge with.
 * @param[in,out] scratch Receives g, c and a.
 * @param[in,out] report The report.
 * @return OK, kNotFinite or the callback's failure.
 * @ingroup imce_kernels
 */
template <typename Functions>
[[nodiscard]] Status EvaluateIterate(Functions functions,
                                     const ArrayView<double, 1>& x,
                                     const ArrayView<double, 1>& w,
                                     ConstraintScratch& scratch,
                                     OptimizeReport& report) noexcept {
  double value = 0.0;
  const std::int64_t constraint_calls = report.constraint_evaluations;
  Status status = EvaluateAll(functions, x, value, scratch.g.view(),
                              scratch.c.view(), scratch.a.view(), true, report);
  if (!status.ok()) {
    if (report.constraint_evaluations > constraint_calls) {
      // The objective succeeded: its value at x is known.
      report.objective = value;
    }
    return internal_optimize::CallbackFailure(status, report);
  }
  return Judge(value, w, scratch, report);
}

/**
 * @brief Starts a minimisation at @f$(x_0, \lambda_0)@f$.
 * @tparam Functions The tuple of the three functions.
 * @param[in] functions The functions.
 * @param[in] x @f$x_0@f$.
 * @param[in] lambda @f$\lambda_0@f$.
 * @param[in] criteria The criteria.
 * @param[in,out] scratch The scratch.
 * @param[in,out] report The report.
 * @return OK, kNotFinite or the callback's failure.
 * @ingroup imce_kernels
 */
template <typename Functions>
[[nodiscard]] Status Begin(Functions functions, const ArrayView<double, 1>& x,
                           const ArrayView<double, 1>& lambda,
                           const OptimizeCriteria& criteria,
                           ConstraintScratch& scratch,
                           OptimizeReport& report) noexcept {
  if (!internal_optimize::AllFinite(x) ||
      !internal_optimize::AllFinite(lambda)) {
    return internal_optimize::Fail(OptimizeOutcome::kNotFinite, report);
  }
  Status status = EvaluateIterate(functions, x, lambda, scratch, report);
  if (!status.ok()) {
    return status;
  }
  if (internal_optimize::BelowLimit(report.objective, criteria)) {
    return internal_optimize::Fail(OptimizeOutcome::kUnboundedBelow, report);
  }
  report.initial_optimality = report.optimality;
  report.threshold = std::max(criteria.absolute_tolerance,
                              criteria.relative_tolerance * report.optimality);
  return Status::Ok();
}

/**
 * @brief Judges the accepted iterate.
 * @param[in] criteria The criteria.
 * @param[in] constraint_tolerance @f$\tau_c@f$.
 * @param[in] k The iteration number.
 * @param[in,out] report The report.
 * @param[out] status OK on convergence, the failure at the limit.
 * @return Whether the minimisation ends.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline bool Finished(const OptimizeCriteria& criteria,
                                   double constraint_tolerance, std::int64_t k,
                                   OptimizeReport& report,
                                   Status& status) noexcept {
  if (report.optimality <= report.threshold &&
      report.constraint_violation <= constraint_tolerance) {
    report.outcome = OptimizeOutcome::kConverged;
    status = Status::Ok();
    return true;
  }
  if (k >= criteria.max_iterations) {
    status = internal_optimize::Fail(OptimizeOutcome::kIterationLimit, report);
    return true;
  }
  return false;
}

/**
 * @brief The checks of the augmented Lagrangian options (besides
 *   CheckShared()).
 * @param[in] options The options.
 * @return OK, or ErrorCode::kInvalidArgument for a parameter outside its
 *   range, or the refusals of the criteria and of the inner options.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status CheckAugmented(
    const AugmentedLagrangianOptions& options) noexcept {
  if (!internal_optimize::InDomain(options.initial_penalty) ||
      !(options.initial_penalty > 0.0) ||
      !internal_optimize::InDomain(options.max_penalty) ||
      !(options.max_penalty >= options.initial_penalty) ||
      !internal_optimize::InDomain(options.penalty_growth) ||
      !(options.penalty_growth > 1.0)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the penalty needs 0 < initial_penalty <= max_penalty and "
                  "penalty_growth > 1, in [2^-500, 2^500]");
  }
  if (Status s = internal_optimize::CheckCriteria(options.criteria); !s.ok()) {
    return s;
  }
  return internal_optimize_unconstrained::CheckOptions(options.inner);
}

/**
 * @brief The objective of the inner minimisation: @f$L_A@f$ and its
 *   gradient.
 * @tparam Functions The tuple of the three functions.
 * @ingroup imce_kernels
 */
template <typename Functions>
struct AugmentedObjective {
  Functions functions;               ///< The caller's functions.
  ArrayView<double, 1> lambda;       ///< @f$\lambda@f$.
  double mu = 0.0;                   ///< @f$\mu@f$.
  ArrayView<double, 1> c;            ///< Scratch for @f$c@f$.
  ArrayView<double, 2> a;            ///< Scratch for @f$A@f$.
  ArrayView<double, 1> w;            ///< Scratch for @f$\lambda + \mu c@f$.
  OptimizeReport* counts = nullptr;  ///< The outer report's counts.
  double limit = 0.0;                ///< The lower limit on @f$f@f$.
  bool below = false;                ///< Set when an @f$f@f$ fell below it.

  /**
   * @brief Evaluates @f$L_A(x)@f$ and @f$\nabla L_A(x)@f$.
   * @param[in] x The point.
   * @param[out] value @f$L_A(x)@f$.
   * @param[out] gradient @f$\nabla L_A(x)@f$.
   * @return The callbacks' Status.
   * @ingroup imce_kernels
   */
  Status operator()(const ArrayView<double, 1>& x, double& value,
                    const ArrayView<double, 1>& gradient) noexcept {
    double f = 0.0;
    Status status = EvaluateAll(functions, x, f, gradient, c, a, true, *counts);
    if (!status.ok()) {
      return status;
    }
    if (std::isfinite(f) && f < limit) {
      below = true;
      return Status(ErrorCode::kNumerical,
                    "a value below objective_lower_limit: unbounded below");
    }
    double penalty = 0.0;
    double linear = 0.0;
    for (index_t i = 0; i < c.size(); ++i) {
      linear += lambda(i) * c(i);
      penalty += c(i) * c(i);
      w(i) = lambda(i) + (mu * c(i));
    }
    value = f + linear + (0.5 * mu * penalty);
    for (index_t j = 0; j < gradient.size(); ++j) {
      double sum = gradient(j);
      for (index_t i = 0; i < c.size(); ++i) {
        sum += a(i, j) * w(i);
      }
      gradient(j) = sum;
    }
    return Status::Ok();
  }
};

/**
 * @brief Moves the counts of an inner report into the outer report.
 * @param[in] inner The inner report.
 * @param[in,out] report The outer report.
 * @ingroup imce_kernels
 */
inline void AddInner(const OptimizeReport& inner,
                     OptimizeReport& report) noexcept {
  report.inner_iterations += inner.iterations;
  report.skipped_updates += inner.skipped_updates;
  report.restarts += inner.restarts;
}

/**
 * @brief One inner minimisation of the augmented Lagrangian.
 * @tparam Functions The tuple of the three functions.
 * @param[in] functions The functions.
 * @param[in,out] x The iterate.
 * @param[in] lambda @f$\lambda@f$.
 * @param[in] mu @f$\mu@f$.
 * @param[in] options The options.
 * @param[in,out] scratch The constraint scratch.
 * @param[in,out] inner The inner scratch.
 * @param[in,out] report The outer report.
 * @return OK to continue (inner converged, at its limit or after a line
 *   search failure), or the inner
 *   failure with the report's outcome set and `x` restored to the
 *   iterate it started from.
 * @ingroup imce_kernels
 */
template <typename Functions>
[[nodiscard]] Status InnerSolve(
    Functions functions, const ArrayView<double, 1>& x,
    const ArrayView<double, 1>& lambda, double mu,
    const AugmentedLagrangianOptions& options, ConstraintScratch& scratch,
    internal_optimize_unconstrained::UnconstrainedScratch& inner,
    OptimizeReport& report) noexcept {
  AugmentedObjective<Functions> objective{
      functions,
      lambda,
      mu,
      scratch.c.view(),
      scratch.a.view(),
      scratch.w.view(),
      &report,
      options.criteria.objective_lower_limit};
  UnconstrainedOptions settings = options.inner;
  settings.criteria.absolute_tolerance = report.threshold;
  settings.criteria.relative_tolerance = 0.0;
  // The limit applies to f (AugmentedObjective), not to L_A.
  settings.criteria.objective_lower_limit =
      -std::numeric_limits<double>::infinity();
  OptimizeReport inner_report;
  internal_optimize::CopyVector(x, scratch.x_saved.view());
  Status status = internal_optimize_unconstrained::Iterate(
      objective, x, settings, inner, inner_report);
  AddInner(inner_report, report);
  if (status.ok() || inner_report.outcome == OptimizeOutcome::kIterationLimit ||
      inner_report.outcome == OptimizeOutcome::kLineSearchFailure) {
    return Status::Ok();
  }
  internal_optimize::CopyVector(scratch.x_saved.view(), x);
  if (objective.below) {
    return internal_optimize::Fail(OptimizeOutcome::kUnboundedBelow, report);
  }
  report.outcome = inner_report.outcome;
  return status;
}

/**
 * @brief The iteration of MinimizeAugmentedLagrangian() after the checks
 *   and the allocation.
 * @tparam Functions The tuple of the three functions.
 * @param[in] functions The functions.
 * @param[in,out] x The iterate.
 * @param[in,out] lambda The multipliers.
 * @param[in] options The options.
 * @param[in,out] scratch The constraint scratch.
 * @param[in,out] inner The inner scratch.
 * @param[in,out] report The report.
 * @return As MinimizeAugmentedLagrangian().
 * @ingroup imce_kernels
 */
template <typename Functions>
[[nodiscard]] Status IterateAugmented(
    Functions functions, const ArrayView<double, 1>& x,
    const ArrayView<double, 1>& lambda,
    const AugmentedLagrangianOptions& options, ConstraintScratch& scratch,
    internal_optimize_unconstrained::UnconstrainedScratch& inner,
    OptimizeReport& report) noexcept {
  Status status =
      Begin(functions, x, lambda, options.criteria, scratch, report);
  if (!status.ok()) {
    return status;
  }
  double mu = options.initial_penalty;
  report.penalty = mu;
  for (std::int64_t k = 0;; ++k) {
    if (Finished(options.criteria, options.constraint_tolerance, k, report,
                 status)) {
      return status;
    }
    const double previous = report.constraint_violation;
    status =
        InnerSolve(functions, x, lambda, mu, options, scratch, inner, report);
    if (!status.ok()) {
      return status;
    }
    // Evaluates at the inner result and judges with the new multipliers.
    double value = 0.0;
    status = EvaluateAll(functions, x, value, scratch.g.view(),
                         scratch.c.view(), scratch.a.view(), true, report);
    if (!status.ok()) {
      internal_optimize::CopyVector(scratch.x_saved.view(), x);
      return internal_optimize::CallbackFailure(status, report);
    }
    if (!std::isfinite(value) ||
        !internal_optimize::AllFinite(scratch.g.view()) ||
        !internal_optimize::AllFinite(scratch.c.view()) ||
        !MatrixFinite(scratch.a.view())) {
      internal_optimize::CopyVector(scratch.x_saved.view(), x);
      return internal_optimize::Fail(OptimizeOutcome::kNotFinite, report);
    }
    if (internal_optimize::BelowLimit(value, options.criteria)) {
      internal_optimize::CopyVector(scratch.x_saved.view(), x);
      return internal_optimize::Fail(OptimizeOutcome::kUnboundedBelow, report);
    }
    for (index_t i = 0; i < lambda.size(); ++i) {
      lambda(i) += mu * scratch.c.view()(i);
    }
    status = Judge(value, lambda, scratch, report);
    if (!status.ok()) {
      return status;
    }
    ++report.iterations;
    const bool converged =
        report.optimality <= report.threshold &&
        report.constraint_violation <= options.constraint_tolerance;
    if (!converged && report.constraint_violation > previous / 4.0) {
      mu *= options.penalty_growth;
      report.penalty = mu;
      if (!(mu <= options.max_penalty)) {
        return internal_optimize::Fail(OptimizeOutcome::kPenaltyLimit, report);
      }
    }
  }
}

}  // namespace internal_optimize_equality

/**
 * @brief Minimises @f$f@f$ subject to @f$c(x) = 0@f$ by an augmented
 *   Lagrangian with L-BFGS (or another UnconstrainedMethod) inner
 *   minimisations (see the file).
 * @tparam Objective An OptimizeObjective.
 * @tparam Constraints An OptimizeVectorFunction writing the @f$p@f$
 *   constraints.
 * @tparam Jacobian An OptimizeMatrixFunction writing the @f$p \times n@f$
 *   constraint Jacobian.
 * @param[in] objective @f$f@f$ and @f$\nabla f@f$.
 * @param[in] constraints @f$c@f$.
 * @param[in] jacobian @f$A = c'@f$.
 * @param[in] p The number of constraints, at least 1.
 * @param[in,out] x @f$x_0@f$, host memory; on return the last accepted
 *   iterate.
 * @param[in,out] lambda @f$\lambda_0@f$, host memory, @f$p@f$ elements; on
 *   return the multipliers of the last accepted iterate.
 * @param[in] options The options, copied on entry.
 * @param[out] report What the minimisation did; written once the checks
 *   pass.
 * @return OK on kConverged; ErrorCode::kNumerical for the numerical
 *   outcomes of the file; the failed Status of a callback or an
 *   allocation. Refused before any callback, with `x`, `lambda` and
 *   `report` unchanged: the refusals of CheckShared() and
 *   CheckAugmented().
 * @ingroup imce_kernels
 */
template <OptimizeObjective Objective, OptimizeVectorFunction Constraints,
          OptimizeMatrixFunction Jacobian>
[[nodiscard]] Status MinimizeAugmentedLagrangian(
    Objective&& objective, Constraints&& constraints, Jacobian&& jacobian,
    extent_t p, const ArrayView<double, 1>& x,
    const ArrayView<double, 1>& lambda,
    const AugmentedLagrangianOptions& options,
    OptimizeReport& report) noexcept {
  // A copy: x, lambda or the report may lie over the options.
  const AugmentedLagrangianOptions settings = options;
  if (Status s = internal_optimize_equality::CheckAugmented(settings);
      !s.ok()) {
    return s;
  }
  if (Status s = internal_optimize_equality::CheckShared(
          p, x, lambda, report, settings.constraint_tolerance);
      !s.ok()) {
    return s;
  }
  report = OptimizeReport();
  internal_optimize_equality::ConstraintScratch scratch;
  internal_optimize_unconstrained::UnconstrainedScratch inner;
  Status status =
      internal_optimize_equality::AllocateConstraints(x.size(), p, scratch);
  if (status.ok()) {
    status = internal_optimize_unconstrained::AllocateUnconstrained(
        x.size(), settings.inner, inner);
  }
  if (!status.ok()) {
    return internal_optimize::CallbackFailure(status, report);
  }
  using Functions = std::tuple<std::remove_reference_t<Objective>&,
                               std::remove_reference_t<Constraints>&,
                               std::remove_reference_t<Jacobian>&>;
  return internal_optimize_equality::IterateAugmented(
      Functions(objective, constraints, jacobian), x, lambda, settings, scratch,
      inner, report);
}

}  // namespace imce

#endif  // IMCE_KERNELS_OPTIMIZE_EQUALITY_CONSTRAINED_H_
