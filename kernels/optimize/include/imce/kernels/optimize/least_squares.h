// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Nonlinear least squares, @f$\min_x f(x) = \tfrac12 \|r(x)\|_2^2@f$
 *   for a residual @f$r : \mathbb{R}^n \to \mathbb{R}^m@f$, by Gauss-Newton
 *   with a backtracking line search and by Levenberg-Marquardt
 *   (MinimizeLeastSquares()).
 *
 * **Measure.** @f$\pi(x) = \|J(x)^T r(x)\|_\infty = \|\nabla f(x)\|_\infty@f$
 * with the caller's Jacobian @f$J = r'@f$ (@f$m \times n@f$); the
 * criteria are those of optimize.h. The residual and the Jacobian are
 * evaluated at @f$x_0@f$ and at every trial point the step accepts, the
 * Jacobian before the point becomes the iterate (so a failure of the
 * Jacobian there leaves @f$x_k@f$ and its report); a Jacobian with an
 * entry that is not finite, or a residual at @f$x_0@f$ that is not finite,
 * ends the minimisation with OptimizeOutcome::kNotFinite. As everywhere
 * (optimize.h), @f$f@f$ below OptimizeCriteria::objective_lower_limit at
 * @f$x_0@f$ or at a trial point ends the minimisation with
 * OptimizeOutcome::kUnboundedBelow (only a positive limit can be met, as
 * @f$f \ge 0@f$), `x` at the last accepted iterate.
 *
 * **Gauss-Newton** (LeastSquaresMethod::kGaussNewton). The step @f$p_k@f$
 * minimises @f$\|J_k p + r_k\|_2@f$ (the solution of least norm when
 * @f$m < n@f$), computed by LeastSquares() (dense_factor.h, Householder
 * QR); a Jacobian without full rank (as LeastSquares() reports it) or a
 * step that is not finite ends the minimisation with
 * OptimizeOutcome::kLinearSolveFailure. The iterate @f$x_k + \lambda
 * p_k@f$ takes the first @f$\lambda@f$ of @f$1, 1/2, 1/4, \dots@f$ with
 * @f$f(x_k + \lambda p_k) \le f(x_k) + c_1 \lambda \nabla f(x_k)^T p_k@f$
 * (Armijo, @f$c_1@f$ LeastSquaresOptions::sufficient_decrease); a trial
 * point that is not finite, or whose residual is not finite, is rejected.
 * After LeastSquaresOptions::max_rejections rejections at one iterate the
 * next, a trial point equal to @f$x_k@f$, or a step with
 * @f$\nabla f^T p_k \ge 0@f$, ends the minimisation with
 * OptimizeOutcome::kLineSearchFailure. Rejected trials are counted in
 * OptimizeReport::rejected_steps.
 *
 * **Levenberg-Marquardt** (LeastSquaresMethod::kLevenbergMarquardt). The
 * step solves @f$(J_k^T J_k + \mu I) p = -J_k^T r_k@f$, computed as the
 * least-squares solution of @f$[J_k; \sqrt{\mu} I] p \approx [-r_k; 0]@f$
 * by LeastSquares(), with the damping of Madsen, Nielsen and Tingleff
 * (Methods for Non-Linear Least Squares Problems, 2004, Algorithm 3.16):
 * @f$\mu_0 = \tau \max_i (J_0^T J_0)_{ii}@f$ (@f$\tau@f$
 * LeastSquaresOptions::initial_damping), gain ratio
 * @f$\rho = (f(x_k) - f(x_k + p)) / (\tfrac12 p^T (\mu p - \nabla
 * f(x_k)))@f$ (@f$-\infty@f$ when the trial point or its residual is not
 * finite or the denominator is not positive); the step is accepted when
 * @f$\rho > \eta@f$ (LeastSquaresOptions::acceptance), and then
 * @f$\mu \leftarrow \mu \max(1/3, 1 - (2\rho - 1)^3)@f$, @f$\nu = 2@f$;
 * otherwise @f$\mu \leftarrow \mu \nu@f$, @f$\nu \leftarrow 2 \nu@f$ and the
 * rejection is counted. After LeastSquaresOptions::max_rejections
 * rejections at one iterate the next, a @f$\mu@f$ above @f$2^{500}@f$
 * after a rejection (the only place the ceiling is checked: an accepted
 * step only lowers @f$\mu@f$ or keeps it within a factor 3), a
 * failed solve or a trial point equal to @f$x_k@f$ ends the minimisation
 * with OptimizeOutcome::kTrustRegionFailure (kLinearSolveFailure for the
 * solve).
 *
 * **Counts.** OptimizeReport::objective_evaluations counts the residual
 * calls, OptimizeReport::derivative_evaluations the Jacobian calls,
 * OptimizeReport::iterations the accepted steps; OptimizeReport::objective
 * is @f$f@f$ at the iterate.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_OPTIMIZE_LEAST_SQUARES_H_
#define IMCE_KERNELS_OPTIMIZE_LEAST_SQUARES_H_

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <utility>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/dense_factor.h"
#include "imce/kernels/optimize/optimize.h"

namespace imce {

/**
 * @brief The method of MinimizeLeastSquares() (see the file).
 * @ingroup imce_kernels
 */
enum class LeastSquaresMethod : std::uint8_t {
  /// Gauss-Newton with backtracking.
  kGaussNewton,
  /// Levenberg-Marquardt.
  kLevenbergMarquardt,
};

/**
 * @brief The options of MinimizeLeastSquares().
 * @ingroup imce_kernels
 */
struct LeastSquaresOptions {
  /// The method.
  LeastSquaresMethod method = LeastSquaresMethod::kLevenbergMarquardt;
  /// The stopping rules (the lower limit is not used).
  OptimizeCriteria criteria;
  /// @f$c_1 \in (0, 1)@f$ of the Gauss-Newton backtracking.
  double sufficient_decrease = 1e-4;
  /// @f$\tau > 0@f$, the relative initial damping of Levenberg-Marquardt.
  double initial_damping = 1e-3;
  /// @f$\eta \in [0, 1/4)@f$ of Levenberg-Marquardt.
  double acceptance = 1e-4;
  /// Rejections allowed at one iterate, in @f$[0, 1000]@f$.
  std::int64_t max_rejections = 50;
};

namespace internal_optimize_least_squares {

/**
 * @brief The scratch memory of MinimizeLeastSquares().
 * @ingroup imce_kernels
 */
struct LeastSquaresScratch {
  Array<double, 1> r;        ///< @f$r(x_k)@f$.
  Array<double, 1> r_trial;  ///< The residual at the trial point.
  Array<double, 1> g;        ///< @f$J^T r@f$.
  Array<double, 1> p;        ///< The step.
  Array<double, 1> trial;    ///< The trial point.
  Array<double, 2> j;        ///< @f$J(x_k)@f$.
  Array<double, 1> g_trial;  ///< @f$J^T r@f$ at the trial point.
  Array<double, 2> j_trial;  ///< The Jacobian at the trial point.
  Array<double, 2> a;        ///< The matrix of the linear least squares.
  Array<double, 2> b;        ///< Its right-hand side.
};

/**
 * @brief The checks of the options.
 * @param[in] options The options.
 * @return OK, or ErrorCode::kInvalidArgument for a method outside its
 *   enumerators, a parameter outside its range or the domain, or the
 *   refusals of the criteria.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status CheckOptions(
    const LeastSquaresOptions& options) noexcept {
  if (options.method != LeastSquaresMethod::kGaussNewton &&
      options.method != LeastSquaresMethod::kLevenbergMarquardt) {
    return Status(ErrorCode::kInvalidArgument,
                  "a LeastSquaresMethod outside its enumerators");
  }
  if (!internal_optimize::InOpen(options.sufficient_decrease, 0.0, 1.0)) {
    return Status(ErrorCode::kInvalidArgument,
                  "sufficient_decrease must lie in (0, 1)");
  }
  if (!internal_optimize::InDomain(options.initial_damping) ||
      !(options.initial_damping > 0.0)) {
    return Status(ErrorCode::kInvalidArgument,
                  "initial_damping must be positive, in [2^-500, 2^500]");
  }
  if (!internal_optimize::InDomain(options.acceptance) ||
      options.acceptance < 0.0 || options.acceptance >= 0.25) {
    return Status(ErrorCode::kInvalidArgument,
                  "acceptance must lie in [0, 1/4)");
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
 * @param[in] m The residuals.
 * @param[in] n The unknowns.
 * @param[in] method The method.
 * @param[out] scratch The memory.
 * @return OK or the allocation failure.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status AllocateLeastSquares(
    extent_t m, extent_t n, LeastSquaresMethod method,
    LeastSquaresScratch& scratch) noexcept {
  Status status =
      internal_optimize::AllocateVectors(m, scratch.r, scratch.r_trial);
  if (status.ok()) {
    status = internal_optimize::AllocateVectors(n, scratch.g, scratch.p,
                                                scratch.trial, scratch.g_trial);
  }
  if (!status.ok()) {
    return status;
  }
  const extent_t rows = method == LeastSquaresMethod::kGaussNewton ? m : m + n;
  Result<Array<double, 2>> j = internal_optimize::HostMatrix(m, n);
  if (!j.ok()) {
    return j.status();
  }
  Result<Array<double, 2>> j_trial = internal_optimize::HostMatrix(m, n);
  if (!j_trial.ok()) {
    return j_trial.status();
  }
  Result<Array<double, 2>> a = internal_optimize::HostMatrix(rows, n);
  if (!a.ok()) {
    return a.status();
  }
  Result<Array<double, 2>> b =
      internal_optimize::HostMatrix(std::max(rows, n), 1);
  if (!b.ok()) {
    return b.status();
  }
  scratch.j = std::move(j).value();
  scratch.j_trial = std::move(j_trial).value();
  scratch.a = std::move(a).value();
  scratch.b = std::move(b).value();
  return Status::Ok();
}

/**
 * @brief @f$\tfrac12 \|r\|_2^2@f$.
 * @param[in] r The residual.
 * @return The value; NaN when an element is not finite.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline double HalfSquare(const ArrayView<double, 1>& r) noexcept {
  const double norm = internal_optimize::Norm2(r);
  return 0.5 * norm * norm;
}

/**
 * @brief Evaluates the Jacobian at a point and forms @f$g = J^T r@f$ and
 *   its measure @f$\|g\|_\infty@f$.
 * @tparam Jacobian An OptimizeMatrixFunction.
 * @param[in] jacobian The Jacobian function.
 * @param[in] x The point.
 * @param[in] r The residual at the point.
 * @param[out] j The Jacobian.
 * @param[out] g @f$J^T r@f$.
 * @param[out] measure @f$\|g\|_\infty@f$.
 * @param[in,out] report Counts the call; its outcome on a failure.
 * @return OK, kNotFinite or the callback's failure.
 * @ingroup imce_kernels
 */
template <typename Jacobian>
[[nodiscard]] Status Linearize(Jacobian& jacobian,
                               const ArrayView<double, 1>& x,
                               const ArrayView<double, 1>& r,
                               const ArrayView<double, 2>& j,
                               const ArrayView<double, 1>& g, double& measure,
                               OptimizeReport& report) noexcept {
  ++report.derivative_evaluations;
  Status status = jacobian(x, j);
  if (!status.ok()) {
    return internal_optimize::CallbackFailure(status, report);
  }
  for (index_t c = 0; c < g.size(); ++c) {
    double sum = 0.0;
    for (index_t i = 0; i < r.size(); ++i) {
      if (!std::isfinite(j(i, c))) {
        return internal_optimize::Fail(OptimizeOutcome::kNotFinite, report);
      }
      sum += j(i, c) * r(i);
    }
    g(c) = sum;
  }
  measure = internal_optimize::MaxNorm(g);
  if (!std::isfinite(measure)) {
    return internal_optimize::Fail(OptimizeOutcome::kNotFinite, report);
  }
  return Status::Ok();
}

/**
 * @brief Solves the linear least-squares problem of a step: Gauss-Newton
 *   for @f$\mu < 0@f$, Levenberg-Marquardt with damping @f$\mu \ge 0@f$
 *   otherwise.
 * @param[in] mu The damping, or a negative value for Gauss-Newton.
 * @param[in,out] scratch Reads j and r; writes p (and a, b).
 * @return Whether the solve succeeded with a finite step.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline bool SolveStep(double mu,
                                    LeastSquaresScratch& scratch) noexcept {
  const ArrayView<double, 2> j = scratch.j.view();
  const ArrayView<double, 2> a = scratch.a.view();
  const ArrayView<double, 2> b = scratch.b.view();
  const ArrayView<double, 1> r = scratch.r.view();
  const ArrayView<double, 1> p = scratch.p.view();
  const index_t m = j.extent(0);
  const index_t n = j.extent(1);
  const double root = mu < 0.0 ? 0.0 : std::sqrt(mu);
  for (index_t c = 0; c < n; ++c) {
    for (index_t i = 0; i < m; ++i) {
      a(i, c) = j(i, c);
    }
    for (index_t i = m; i < a.extent(0); ++i) {
      a(i, c) = i - m == c ? root : 0.0;
    }
  }
  for (index_t i = 0; i < b.extent(0); ++i) {
    b(i, 0) = i < m ? -r(i) : 0.0;
  }
  if (!LeastSquares<double>(a, b).ok()) {
    return false;
  }
  for (index_t c = 0; c < n; ++c) {
    p(c) = b(c, 0);
  }
  return internal_optimize::AllFinite(p);
}

/**
 * @brief Evaluates the residual at the trial point @f$x + \lambda p@f$.
 * @tparam Residual An OptimizeVectorFunction.
 * @param[in] residual The residual function.
 * @param[in] x The iterate.
 * @param[in] lambda The step length.
 * @param[in] criteria Holds the lower limit.
 * @param[in,out] scratch Writes trial and r_trial.
 * @param[out] value @f$f@f$ at the trial point (NaN when it is not
 *   finite or not evaluated).
 * @param[out] same Whether the trial point equals @f$x@f$ (then it is
 *   not evaluated).
 * @param[in,out] report The report.
 * @return OK; or `same` set for a trial point equal to @f$x@f$; or the
 *   callback's failure.
 * @ingroup imce_kernels
 */
template <typename Residual>
[[nodiscard]] Status TrialValue(Residual& residual,
                                const ArrayView<double, 1>& x, double lambda,
                                const OptimizeCriteria& criteria,
                                LeastSquaresScratch& scratch, double& value,
                                bool& same, OptimizeReport& report) noexcept {
  value = std::numeric_limits<double>::quiet_NaN();
  same = false;
  const ArrayView<double, 1> trial = scratch.trial.view();
  internal_optimize::Advance(x, scratch.p.view(), lambda, trial);
  if (!internal_optimize::AllFinite(trial)) {
    return Status::Ok();
  }
  if (internal_optimize::SameBits(trial, x)) {
    same = true;
    return Status::Ok();
  }
  ++report.objective_evaluations;
  Status status = residual(std::as_const(trial), scratch.r_trial.view());
  if (!status.ok()) {
    return internal_optimize::CallbackFailure(status, report);
  }
  value = HalfSquare(scratch.r_trial.view());
  if (internal_optimize::BelowLimit(value, criteria)) {
    return internal_optimize::Fail(OptimizeOutcome::kUnboundedBelow, report);
  }
  return Status::Ok();
}

/**
 * @brief The Gauss-Newton step with backtracking; leaves the accepted
 *   point in the trial.
 * @tparam Residual An OptimizeVectorFunction.
 * @param[in] residual The residual function.
 * @param[in] x The iterate.
 * @param[in] options The options.
 * @param[in,out] scratch The scratch.
 * @param[in,out] report The report.
 * @return OK, or the failure.
 * @ingroup imce_kernels
 */
template <typename Residual>
[[nodiscard]] Status GaussNewtonStep(Residual& residual,
                                     const ArrayView<double, 1>& x,
                                     const LeastSquaresOptions& options,
                                     LeastSquaresScratch& scratch,
                                     OptimizeReport& report) noexcept {
  if (!SolveStep(-1.0, scratch)) {
    return internal_optimize::Fail(OptimizeOutcome::kLinearSolveFailure,
                                   report);
  }
  const double slope =
      internal_optimize::InnerProduct(scratch.g.view(), scratch.p.view());
  if (!(slope < 0.0)) {
    return internal_optimize::Fail(OptimizeOutcome::kLineSearchFailure, report);
  }
  double lambda = 1.0;
  for (std::int64_t rejections = 0;; ++rejections) {
    double value = 0.0;
    bool same = false;
    Status status = TrialValue(residual, x, lambda, options.criteria, scratch,
                               value, same, report);
    if (!status.ok()) {
      return status;
    }
    if (same) {
      break;
    }
    if (value <=
        report.objective + (options.sufficient_decrease * lambda * slope)) {
      return Status::Ok();
    }
    ++report.rejected_steps;
    if (rejections >= options.max_rejections) {
      break;
    }
    lambda /= 2.0;
  }
  return internal_optimize::Fail(OptimizeOutcome::kLineSearchFailure, report);
}

/**
 * @brief The Levenberg-Marquardt step; leaves the accepted point in the
 *   trial.
 * @tparam Residual An OptimizeVectorFunction.
 * @param[in] residual The residual function.
 * @param[in] x The iterate.
 * @param[in] options The options.
 * @param[in,out] mu The damping @f$\mu@f$.
 * @param[in,out] nu The factor @f$\nu@f$.
 * @param[in,out] scratch The scratch.
 * @param[in,out] report The report.
 * @return OK, or the failure.
 * @ingroup imce_kernels
 */
template <typename Residual>
[[nodiscard]] Status MarquardtStep(Residual& residual,
                                   const ArrayView<double, 1>& x,
                                   const LeastSquaresOptions& options,
                                   double& mu, double& nu,
                                   LeastSquaresScratch& scratch,
                                   OptimizeReport& report) noexcept {
  const ArrayView<double, 1> p = scratch.p.view();
  const ArrayView<double, 1> g = scratch.g.view();
  for (std::int64_t rejections = 0;; ++rejections) {
    if (!SolveStep(mu, scratch)) {
      return internal_optimize::Fail(OptimizeOutcome::kLinearSolveFailure,
                                     report);
    }
    double predicted = 0.0;
    for (index_t i = 0; i < p.size(); ++i) {
      predicted += p(i) * (mu * p(i) - g(i));
    }
    predicted *= 0.5;
    double value = 0.0;
    bool same = false;
    Status status = TrialValue(residual, x, 1.0, options.criteria, scratch,
                               value, same, report);
    if (!status.ok()) {
      return status;
    }
    if (same) {
      break;
    }
    double rho = -std::numeric_limits<double>::infinity();
    if (std::isfinite(value) && predicted > 0.0) {
      rho = (report.objective - value) / predicted;
    }
    if (rho > options.acceptance) {
      const double t = (2.0 * rho) - 1.0;
      mu *= std::max(1.0 / 3.0, 1.0 - (t * t * t));
      nu = 2.0;
      return Status::Ok();
    }
    ++report.rejected_steps;
    mu *= nu;
    nu *= 2.0;
    if (rejections >= options.max_rejections ||
        !(mu <= internal_optimize::kDomainHigh)) {
      break;
    }
  }
  return internal_optimize::Fail(OptimizeOutcome::kTrustRegionFailure, report);
}

/**
 * @brief The largest diagonal entry of @f$J^T J@f$.
 * @param[in] j The Jacobian.
 * @return The entry.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline double LargestDiagonal(
    const ArrayView<double, 2>& j) noexcept {
  double largest = 0.0;
  for (index_t c = 0; c < j.extent(1); ++c) {
    double sum = 0.0;
    for (index_t i = 0; i < j.extent(0); ++i) {
      sum += j(i, c) * j(i, c);
    }
    largest = std::max(largest, sum);
  }
  return largest;
}

/**
 * @brief Starts the minimisation: evaluates @f$r(x_0)@f$ and
 *   @f$J(x_0)@f$ and writes the threshold.
 * @tparam Residual An OptimizeVectorFunction.
 * @tparam Jacobian An OptimizeMatrixFunction.
 * @param[in] residual The residual function.
 * @param[in] jacobian The Jacobian function.
 * @param[in] x @f$x_0@f$.
 * @param[in] options The options.
 * @param[in,out] scratch The scratch.
 * @param[in,out] report The report.
 * @return OK to continue, or the failure.
 * @ingroup imce_kernels
 */
template <typename Residual, typename Jacobian>
[[nodiscard]] Status Begin(Residual& residual, Jacobian& jacobian,
                           const ArrayView<double, 1>& x,
                           const LeastSquaresOptions& options,
                           LeastSquaresScratch& scratch,
                           OptimizeReport& report) noexcept {
  if (!internal_optimize::AllFinite(x)) {
    return internal_optimize::Fail(OptimizeOutcome::kNotFinite, report);
  }
  ++report.objective_evaluations;
  Status status = residual(x, scratch.r.view());
  if (!status.ok()) {
    return internal_optimize::CallbackFailure(status, report);
  }
  report.objective = HalfSquare(scratch.r.view());
  if (!std::isfinite(report.objective)) {
    return internal_optimize::Fail(OptimizeOutcome::kNotFinite, report);
  }
  if (internal_optimize::BelowLimit(report.objective, options.criteria)) {
    return internal_optimize::Fail(OptimizeOutcome::kUnboundedBelow, report);
  }
  status = Linearize(jacobian, x, scratch.r.view(), scratch.j.view(),
                     scratch.g.view(), report.optimality, report);
  if (!status.ok()) {
    return status;
  }
  report.initial_optimality = report.optimality;
  report.threshold =
      std::max(options.criteria.absolute_tolerance,
               options.criteria.relative_tolerance * report.optimality);
  return Status::Ok();
}

/**
 * @brief The iteration of MinimizeLeastSquares() after the checks and the
 *   allocation.
 * @tparam Residual An OptimizeVectorFunction.
 * @tparam Jacobian An OptimizeMatrixFunction.
 * @param[in] residual The residual function.
 * @param[in] jacobian The Jacobian function.
 * @param[in,out] x The iterate.
 * @param[in] options The options.
 * @param[in,out] scratch The scratch.
 * @param[in,out] report The report.
 * @return As MinimizeLeastSquares().
 * @ingroup imce_kernels
 */
template <typename Residual, typename Jacobian>
[[nodiscard]] Status Iterate(Residual& residual, Jacobian& jacobian,
                             const ArrayView<double, 1>& x,
                             const LeastSquaresOptions& options,
                             LeastSquaresScratch& scratch,
                             OptimizeReport& report) noexcept {
  Status status = Begin(residual, jacobian, x, options, scratch, report);
  if (!status.ok()) {
    return status;
  }
  double mu = options.initial_damping * LargestDiagonal(scratch.j.view());
  double nu = 2.0;
  for (std::int64_t k = 0;; ++k) {
    if (internal_optimize::Finished(options.criteria, k, report, status)) {
      return status;
    }
    if (options.method == LeastSquaresMethod::kGaussNewton) {
      status = GaussNewtonStep(residual, x, options, scratch, report);
    } else {
      status = MarquardtStep(residual, x, options, mu, nu, scratch, report);
    }
    if (!status.ok()) {
      return status;
    }
    // The Jacobian at the trial point before it is accepted: a failure
    // leaves x_k and the report of x_k.
    double measure = 0.0;
    status = Linearize(jacobian, scratch.trial.view(), scratch.r_trial.view(),
                       scratch.j_trial.view(), scratch.g_trial.view(), measure,
                       report);
    if (!status.ok()) {
      return status;
    }
    internal_optimize::CopyVector(scratch.trial.view(), x);
    internal_optimize::CopyVector(scratch.r_trial.view(), scratch.r.view());
    std::swap(scratch.j, scratch.j_trial);
    std::swap(scratch.g, scratch.g_trial);
    report.objective = HalfSquare(scratch.r.view());
    report.optimality = measure;
    ++report.iterations;
  }
}

}  // namespace internal_optimize_least_squares

/**
 * @brief Minimises @f$\tfrac12 \|r(x)\|_2^2@f$ by Gauss-Newton or
 *   Levenberg-Marquardt (see the file).
 * @tparam Residual An OptimizeVectorFunction writing the @f$m@f$ residuals.
 * @tparam Jacobian An OptimizeMatrixFunction writing the @f$m \times n@f$
 *   Jacobian.
 * @param[in] residual @f$r@f$.
 * @param[in] jacobian @f$J = r'@f$.
 * @param[in] m The number of residuals, at least 1.
 * @param[in,out] x @f$x_0@f$ on entry, host memory, at least one element;
 *   on return the last accepted iterate (optimize.h).
 * @param[in] options The options, copied on entry.
 * @param[out] report What the minimisation did; written once the checks
 *   pass.
 * @return OK on kConverged; ErrorCode::kNumerical for the numerical
 *   outcomes of the file; the failed Status of a callback or an
 *   allocation. Refused before any callback, with `x` and `report`
 *   unchanged: ErrorCode::kInvalidArgument for options outside their
 *   ranges (CheckOptions()) or `x` over the report;
 *   ErrorCode::kMemoryAccess for `x` outside host memory;
 *   ErrorCode::kShape for an empty `x` or @f$m < 1@f$.
 * @ingroup imce_kernels
 */
template <OptimizeVectorFunction Residual, OptimizeMatrixFunction Jacobian>
[[nodiscard]] Status MinimizeLeastSquares(Residual&& residual,
                                          Jacobian&& jacobian, extent_t m,
                                          const ArrayView<double, 1>& x,
                                          const LeastSquaresOptions& options,
                                          OptimizeReport& report) noexcept {
  // A copy: x or the report may lie over the options.
  const LeastSquaresOptions settings = options;
  if (Status s = internal_optimize_least_squares::CheckOptions(settings);
      !s.ok()) {
    return s;
  }
  if (Status s = internal_optimize::CheckIterate(x, report); !s.ok()) {
    return s;
  }
  if (m < 1) {
    return Status(ErrorCode::kShape, "m must be at least 1");
  }
  report = OptimizeReport();
  internal_optimize_least_squares::LeastSquaresScratch scratch;
  Status status = internal_optimize_least_squares::AllocateLeastSquares(
      m, x.size(), settings.method, scratch);
  if (!status.ok()) {
    return internal_optimize::CallbackFailure(status, report);
  }
  return internal_optimize_least_squares::Iterate(residual, jacobian, x,
                                                  settings, scratch, report);
}

}  // namespace imce

#endif  // IMCE_KERNELS_OPTIMIZE_LEAST_SQUARES_H_
