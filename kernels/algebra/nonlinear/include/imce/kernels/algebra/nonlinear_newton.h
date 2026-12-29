// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Newton's method with a line search or a trust region, with an
 *   analytic or a forward-difference Jacobian, for @f$F(x) = 0@f$ in host
 *   memory: SolveNonlinearNewton().
 *
 * **Iteration.** From @f$x_0@f$ (in the caller's `x`), at each iterate
 * @f$x_k@f$ that meets no criterion of NonlinearCriteria (nonlinear.h) the
 * solver forms the Jacobian @f$J_k = F'(x_k)@f$, solves @f$J_k d_k =
 * -F(x_k)@f$ with SolveDense() (dense.h: Gaussian elimination with partial
 * pivoting, charged to the AlgebraWork) and takes a step along it as
 * NonlinearNewtonOptions::globalization chooses:
 * - NewtonGlobalization::kNone: the full step @f$x_{k+1} = x_k + d_k@f$,
 *   the iteration of the existing SolveNewton() (newton.h). An iterate
 *   with an element that is not finite, or whose residual norm is not
 *   finite, ends the solve with NonlinearOutcome::kNotFinite.
 * - NewtonGlobalization::kLineSearch: @f$x_{k+1} = x_k + \lambda d_k@f$
 *   for the first @f$\lambda@f$ of the backtracking sequence
 *   @f$\lambda_0 = 1@f$, @f$\lambda_{j+1} \in [\lambda_j / 10, \lambda_j /
 *   2]@f$ (the minimiser of the quadratic through @f$\phi(0) = 1@f$,
 *   @f$\phi'(0) = -2@f$ and @f$\phi(\lambda_j) = \rho_j^2@f$, clipped to that
 *   interval; @f$\lambda_j / 10@f$ when @f$\rho_j@f$ is not finite) that
 *   satisfies the sufficient decrease @f$\rho_j = \|F(x_k + \lambda_j
 *   d_k)\|_2 / \|F(x_k)\|_2 \le 1 - \alpha \lambda_j@f$ (Armijo's condition
 *   on @f$\|F\|_2@f$, @f$\alpha@f$
 * NonlinearNewtonOptions::sufficient_decrease). A trial point that is not
 * finite, whose residual is not finite or that equals @f$x_k@f$ is rejected
 * (the residual is not evaluated at a point that is not finite or equals
 * @f$x_k@f$). After NonlinearNewtonOptions::max_rejections rejections at one
 * iterate the next rejection ends the solve with
 * NonlinearOutcome::kLineSearchFailure.
 * - NewtonGlobalization::kTrustRegion: Powell's dogleg step @f$s@f$ in the
 *   ball @f$\|s\|_2 \le \Delta@f$ for the model @f$\|F(x_k) + J_k s\|_2@f$:
 *   the Newton step @f$d_k@f$ when @f$\|d_k\|_2 \le \Delta@f$; otherwise the
 *   Cauchy point @f$s_C = -(\|g\|_2^2 / \|J_k g\|_2^2)\, g@f$,
 *   @f$g = J_k^T F(x_k)@f$, cut to the boundary when it lies outside, else
 *   the point where the segment from @f$s_C@f$ to @f$d_k@f$ meets the
 *   boundary. With @f$\rho = (1 - (\|F(x_k + s)\|_2 / \|F(x_k)\|_2)^2) / (1 -
 *   (\|F(x_k) + J_k s\|_2 / \|F(x_k)\|_2)^2)@f$ (actual over predicted
 *   reduction; @f$-\infty@f$ when the trial point or its residual is not
 *   finite or the prediction is not positive) the step is accepted when
 *   @f$\rho > 10^{-4}@f$; @f$\Delta@f$ becomes @f$\|s\|_2 / 4@f$ when
 *   @f$\rho < 1/4@f$ (rejected steps included), and @f$\min(2\Delta,
 *   2^{500})@f$ when @f$\rho > 3/4@f$ for a step on the boundary (every
 *   step but a Newton step with @f$\|d_k\|_2 < \Delta@f$). A
 *   rejection keeps @f$J_k@f$ and @f$d_k@f$ and tries a shorter step;
 *   after NonlinearNewtonOptions::max_rejections rejections at one iterate
 *   the next ends the solve with NonlinearOutcome::kTrustRegionFailure. The
 *   initial @f$\Delta@f$ is NonlinearNewtonOptions::initial_radius, or
 *   @f$\|d_0\|_2@f$ when that is 0 (so the first step is Newton's).
 * A full step (@f$\lambda = 1@f$, or the Newton step inside the trust
 * region) that leaves every element of @f$x_k@f$ unchanged ends the solve
 * with NonlinearOutcome::kStagnation. A failed linear solve ends it with
 * NonlinearOutcome::kLinearSolveFailure and returns the Status of
 * SolveDense() (ErrorCode::kNumerical); no fallback step is tried.
 *
 * **Jacobian.** An analytic NewtonJacobian (newton.h), or
 * FiniteDifferenceJacobian: column @f$j@f$ is @f$(F(x + h_j e_j) - F(x)) /
 * h_j@f$ with @f$h_j = 2^{-26} \max(|x_j|, t)@f$, @f$t@f$
 * NonlinearNewtonOptions::typical_magnitude (@f$h_j = 2^{-26}@f$ when both
 * are 0), and @f$h_j@f$ replaced by the representable difference
 * @f$(x_j + h_j) - x_j@f$; it costs @f$n@f$ residual evaluations, each
 * counted. Relative increments keep the difference quotient meaningful at
 * every scale of @f$x@f$.
 *
 * **Iterations and work.** NonlinearReport::iterations counts the steps
 * taken: with kNone each full step as soon as it is formed (also the one
 * whose iterate or residual then turns out not to be finite, as the
 * existing SolveNewton() counts it), otherwise each accepted step. The
 * AlgebraWork gains one nonlinear solve (and one failed solve on failure),
 * every residual evaluation (finite-difference ones included), every
 * Jacobian formed, every SolveDense() call (SolveDense() charges it) and
 * every iteration (as a Newton iteration).
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_ALGEBRA_NONLINEAR_NEWTON_H_
#define IMCE_KERNELS_ALGEBRA_NONLINEAR_NEWTON_H_

#include <algorithm>
#include <cmath>
#include <concepts>
#include <cstdint>
#include <limits>
#include <type_traits>
#include <utility>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas1.h"
#include "imce/kernels/algebra/dense.h"
#include "imce/kernels/algebra/newton.h"
#include "imce/kernels/algebra/nonlinear.h"
#include "imce/kernels/algebra/work.h"

namespace imce {

/**
 * @brief The Jacobian argument of SolveNonlinearNewton() that asks for
 *   forward differences (see the file).
 * @ingroup imce_kernels
 */
struct FiniteDifferenceJacobian {};

/**
 * @brief A Jacobian argument: a NewtonJacobian or FiniteDifferenceJacobian.
 * @tparam J The argument type.
 * @ingroup imce_kernels
 */
template <typename J>
concept NonlinearJacobian =
    NewtonJacobian<J> ||
    std::same_as<std::remove_cvref_t<J>, FiniteDifferenceJacobian>;

/**
 * @brief The globalisation of SolveNonlinearNewton() (see the file).
 * @ingroup imce_kernels
 */
enum class NewtonGlobalization : std::uint8_t {
  /// Full steps.
  kNone,
  /// Backtracking line search with Armijo's condition on @f$\|F\|_2@f$.
  kLineSearch,
  /// Powell's dogleg trust region on @f$\|F + J s\|_2@f$.
  kTrustRegion,
};

/**
 * @brief The largest NonlinearNewtonOptions::max_rejections (and
 *   NewtonKrylovOptions::max_rejections).
 * @ingroup imce_kernels
 */
inline constexpr std::int64_t kMaxNonlinearRejections = 1000;

/**
 * @brief The options of SolveNonlinearNewton().
 * @ingroup imce_kernels
 */
struct NonlinearNewtonOptions {
  /// The criteria and the iteration limit.
  NonlinearCriteria criteria;
  /// The globalisation.
  NewtonGlobalization globalization = NewtonGlobalization::kNone;
  /// @f$\alpha@f$ of the line search, in @f$[2^{-500}, 1/2]@f$.
  double sufficient_decrease = 1e-4;
  /// The rejections allowed at one iterate, 0 to kMaxNonlinearRejections.
  std::int64_t max_rejections = 30;
  /// The initial trust radius @f$\Delta@f$: 0 for @f$\|d_0\|_2@f$, else
  /// positive in the domain.
  double initial_radius = 0.0;
  /// @f$t \ge 0@f$ of the finite-difference increments, in the domain.
  double typical_magnitude = 0.0;
};

namespace internal_nonlinear {

/**
 * @brief The checks of the options of SolveNonlinearNewton().
 * @param[in] options The options.
 * @return OK, or ErrorCode::kInvalidArgument as SolveNonlinearNewton()
 *   documents.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status CheckNewtonOptions(
    const NonlinearNewtonOptions& options) noexcept {
  if (Status checked = CheckCriteria(options.criteria); !checked.ok()) {
    return checked;
  }
  if (options.globalization != NewtonGlobalization::kNone &&
      options.globalization != NewtonGlobalization::kLineSearch &&
      options.globalization != NewtonGlobalization::kTrustRegion) {
    return Status(ErrorCode::kInvalidArgument,
                  "a NewtonGlobalization outside its enumerators");
  }
  if (!InRange(options.sufficient_decrease, kDomainLow, 0.5)) {
    return Status(ErrorCode::kInvalidArgument,
                  "sufficient_decrease must lie in [2^-500, 1/2]");
  }
  if (options.max_rejections < 0 ||
      options.max_rejections > kMaxNonlinearRejections) {
    return Status(ErrorCode::kInvalidArgument,
                  "max_rejections must lie in 0 to kMaxNonlinearRejections");
  }
  if (!IsTolerance(options.initial_radius) ||
      !IsTolerance(options.typical_magnitude)) {
    return Status(ErrorCode::kInvalidArgument,
                  "initial_radius and typical_magnitude must be zero or "
                  "positive of magnitude in [2^-500, 2^500]");
  }
  return Status::Ok();
}

/**
 * @brief The memory of one SolveNonlinearNewton() call, allocated after
 *   its checks.
 * @ingroup imce_kernels
 */
struct NewtonScratch {
  Array<double, 1> f;        ///< @f$F(x_k)@f$.
  Array<double, 1> trial;    ///< The trial point.
  Array<double, 1> f_trial;  ///< @f$F@f$ at the trial point.
  Array<double, 1> step;     ///< @f$d_k@f$.
  Array<double, 1> s;        ///< The step tried, and scratch.
  Array<double, 1> g;        ///< @f$g = J^T F@f$ (trust region).
  Array<double, 1> jg;       ///< @f$J g@f$ (trust region).
  Array<double, 1> model;    ///< @f$F + J s@f$ (trust region).
  Array<double, 2> j;        ///< The Jacobian, factored by SolveDense().
  Array<double, 2> j_copy;   ///< A copy of the Jacobian (trust region).
};

/**
 * @brief Allocates the scratch memory of SolveNonlinearNewton().
 * @param[in] n The unknowns.
 * @param[in] trust_region Whether the trust-region vectors are needed.
 * @param[out] scratch The memory.
 * @return OK, or the failure of an allocation.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status AllocateNewton(extent_t n, bool trust_region,
                                           NewtonScratch& scratch) noexcept {
  const extent_t m = trust_region ? n : 0;
  Array<double, 1>* vectors[] = {&scratch.f, &scratch.trial, &scratch.f_trial,
                                 &scratch.step, &scratch.s};
  for (Array<double, 1>* v : vectors) {
    Result<Array<double, 1>> made = HostVector(n);
    if (!made.ok()) {
      return made.status();
    }
    *v = std::move(made).value();
  }
  Array<double, 1>* region[] = {&scratch.g, &scratch.jg, &scratch.model};
  for (Array<double, 1>* v : region) {
    Result<Array<double, 1>> made = HostVector(m);
    if (!made.ok()) {
      return made.status();
    }
    *v = std::move(made).value();
  }
  Result<Array<double, 2>> j = HostMatrix(n, n);
  if (!j.ok()) {
    return j.status();
  }
  scratch.j = std::move(j).value();
  Result<Array<double, 2>> j_copy = HostMatrix(m, m);
  if (!j_copy.ok()) {
    return j_copy.status();
  }
  scratch.j_copy = std::move(j_copy).value();
  return Status::Ok();
}

/**
 * @brief Evaluates the residual, counting the evaluation.
 * @param[in] residual @f$F@f$.
 * @param[in] x The point.
 * @param[out] f @f$F(x)@f$.
 * @param[in,out] report Gains one residual evaluation.
 * @param[in,out] work Gains one residual evaluation.
 * @return The Status of `residual`.
 * @ingroup imce_kernels
 */
template <typename Residual>
[[nodiscard]] Status Evaluate(Residual& residual, const VectorView& x,
                              const VectorView& f, NonlinearReport& report,
                              AlgebraWork& work) noexcept {
  ++work.residual_evaluations;
  ++report.residual_evaluations;
  return residual(std::as_const(x), std::as_const(f));
}

/**
 * @brief The forward-difference Jacobian (see the file).
 * @param[in] residual @f$F@f$.
 * @param[in] x The point.
 * @param[in] f @f$F(x)@f$.
 * @param[in] typical @f$t@f$.
 * @param[out] trial Scratch of @f$n@f$ elements.
 * @param[out] f_trial Scratch of @f$n@f$ elements.
 * @param[out] j The Jacobian.
 * @param[in,out] report Gains the residual evaluations.
 * @param[in,out] work Gains the residual evaluations.
 * @return OK, or the failed Status of `residual`.
 * @ingroup imce_kernels
 */
template <typename Residual>
[[nodiscard]] Status DifferenceJacobian(
    Residual& residual, const VectorView& x, const VectorView& f,
    double typical, const VectorView& trial, const VectorView& f_trial,
    const MatrixView& j, NonlinearReport& report, AlgebraWork& work) noexcept {
  CopyVector(x, trial);
  for (index_t c = 0; c < x.size(); ++c) {
    double magnitude = std::max(std::fabs(x(c)), typical);
    if (magnitude == 0.0) {
      magnitude = 1.0;
    }
    trial(c) = x(c) + (0x1p-26 * magnitude);
    const double h = trial(c) - x(c);
    Status status = Evaluate(residual, trial, f_trial, report, work);
    trial(c) = x(c);
    if (!status.ok()) {
      return status;
    }
    for (index_t r = 0; r < x.size(); ++r) {
      j(r, c) = (f_trial(r) - f(r)) / h;
    }
  }
  return Status::Ok();
}

/**
 * @brief The next backtracking factor of a line search (see
 *   nonlinear_newton.h).
 * @param[in] lambda @f$\lambda_j@f$.
 * @param[in] ratio @f$\rho_j@f$, or a value that is not finite.
 * @return @f$\lambda_{j+1}@f$.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline double Backtrack(double lambda, double ratio) noexcept {
  if (!std::isfinite(ratio)) {
    return lambda / 10.0;
  }
  const double curvature = (ratio * ratio) - 1.0 + (2.0 * lambda);
  const double minimiser = (lambda * lambda) / curvature;
  if (!(minimiser >= lambda / 10.0)) {
    return lambda / 10.0;
  }
  return std::min(minimiser, lambda / 2.0);
}

/**
 * @brief The dogleg step of the trust region (see nonlinear_newton.h).
 * @param[in] newton @f$d_k@f$.
 * @param[in] g @f$g = J^T F@f$.
 * @param[in] jg @f$J g@f$.
 * @param[in] radius @f$\Delta > 0@f$.
 * @param[out] s The step.
 * @return Whether the step is the Newton step.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline bool Dogleg(const VectorView& newton, const VectorView& g,
                                 const VectorView& jg, double radius,
                                 const VectorView& s) noexcept {
  const double newton_norm = Norm2(newton);
  if (newton_norm <= radius) {
    CopyVector(newton, s);
    return true;
  }
  const double g_norm = Norm2(g);
  const double jg_norm = Norm2(jg);
  if (!(g_norm > 0.0) || !(jg_norm > 0.0)) {
    for (index_t i = 0; i < s.size(); ++i) {
      s(i) = newton(i) * (radius / newton_norm);
    }
    return false;
  }
  // s_C = -alpha g with alpha = (|g| / |J g|)^2, so |s_C| = alpha |g|.
  const double ratio = g_norm / jg_norm;
  const double cauchy_norm = ratio * ratio * g_norm;
  if (cauchy_norm >= radius) {
    for (index_t i = 0; i < s.size(); ++i) {
      s(i) = -g(i) * (radius / g_norm);
    }
    return false;
  }
  // |p + tau q| = 1 with p = s_C / Delta, q = (d - s_C) / Delta.
  double a = 0.0;
  double b = 0.0;
  double c = -1.0;
  const double alpha = ratio * ratio;
  for (index_t i = 0; i < s.size(); ++i) {
    const double p = (-alpha * g(i)) / radius;
    const double q = (newton(i) / radius) - p;
    a += q * q;
    b += p * q;
    c += p * p;
  }
  const double discriminant = std::max((b * b) - (a * c), 0.0);
  const double tau = a > 0.0 ? (-b + std::sqrt(discriminant)) / a : 0.0;
  for (index_t i = 0; i < s.size(); ++i) {
    const double cauchy = -alpha * g(i);
    s(i) = cauchy + (tau * (newton(i) - cauchy));
  }
  return false;
}

/**
 * @brief Forms @f$x + \lambda d@f$ (@f$x + d@f$ exactly for
 *   @f$\lambda = 1@f$).
 * @param[in] x The iterate.
 * @param[in] d The direction.
 * @param[in] lambda @f$\lambda@f$.
 * @param[out] trial The point.
 * @ingroup imce_kernels
 */
inline void Advance(const VectorView& x, const VectorView& d, double lambda,
                    const VectorView& trial) noexcept {
  for (index_t i = 0; i < x.size(); ++i) {
    trial(i) = lambda == 1.0 ? x(i) + d(i) : x(i) + (lambda * d(i));
  }
}

/**
 * @brief The backtracking line search of SolveNonlinearNewton() and
 *   SolveNewtonKrylov() (see nonlinear_newton.h): accepts the first
 *   @f$x_k + \lambda d@f$ of the sequence with @f$\rho \le 1 - \alpha
 *   \lambda \sigma@f$.
 * @tparam Evaluate A counted evaluation (as for Begin()).
 * @param[in] evaluate The counted evaluation.
 * @param[in] x @f$x_k@f$.
 * @param[in] d The direction.
 * @param[in] f_norm2 @f$\|F(x_k)\|_2 > 0@f$.
 * @param[in] slope @f$\sigma@f$: 1 for Newton's method, @f$1 -
 *   \hat\eta_k@f$ for Newton-Krylov.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] max_rejections The rejections allowed.
 * @param[out] trial The accepted point.
 * @param[out] f_trial Its residual.
 * @param[in,out] report Gains the rejections; receives the outcome on
 *   failure.
 * @return OK when a point was accepted; otherwise kStagnation,
 *   kLineSearchFailure or the failed Status of the evaluation.
 * @ingroup imce_kernels
 */
template <typename Evaluate>
[[nodiscard]] Status LineSearch(Evaluate& evaluate, const VectorView& x,
                                const VectorView& d, double f_norm2,
                                double slope, double alpha,
                                std::int64_t max_rejections,
                                const VectorView& trial,
                                const VectorView& f_trial,
                                NonlinearReport& report) noexcept {
  double lambda = 1.0;
  for (std::int64_t rejections = 0;;) {
    Advance(x, d, lambda, trial);
    const bool same = SameBits(trial, x);
    if (lambda == 1.0 && same) {
      report.outcome = NonlinearOutcome::kStagnation;
      return NumericalFailure(report.outcome);
    }
    double ratio = std::numeric_limits<double>::infinity();
    if (!same && AllFinite(trial)) {
      Status status = evaluate(trial, f_trial);
      if (!status.ok()) {
        report.outcome = NonlinearOutcome::kCallbackFailure;
        return status;
      }
      ratio = Norm2(f_trial) / f_norm2;
    }
    if (std::isfinite(ratio) && ratio <= 1.0 - (alpha * lambda * slope)) {
      return Status::Ok();
    }
    ++report.rejected_steps;
    if (++rejections > max_rejections) {
      report.outcome = NonlinearOutcome::kLineSearchFailure;
      return NumericalFailure(report.outcome);
    }
    lambda = Backtrack(lambda, ratio);
  }
}

/**
 * @brief The ratio @f$\rho@f$ of actual to predicted reduction of a trust
 *   region step (see nonlinear_newton.h).
 * @param[in] ratio @f$\|F(x_k + s)\|_2 / \|F(x_k)\|_2@f$, or a value that is
 *   not finite.
 * @param[in] f @f$F(x_k)@f$.
 * @param[in] j_copy @f$J_k@f$.
 * @param[in] s The step.
 * @param[out] model @f$F(x_k) + J_k s@f$.
 * @param[in] f_norm2 @f$\|F(x_k)\|_2@f$.
 * @return @f$\rho@f$, @f$-\infty@f$ for a ratio that is not finite or a
 *   prediction that is not positive.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline double RegionRatio(double ratio, const VectorView& f,
                                        const MatrixView& j_copy,
                                        const VectorView& s,
                                        const VectorView& model,
                                        double f_norm2) noexcept {
  if (!std::isfinite(ratio)) {
    return -std::numeric_limits<double>::infinity();
  }
  for (index_t r = 0; r < f.size(); ++r) {
    double sum = f(r);
    for (index_t c = 0; c < f.size(); ++c) {
      sum += j_copy(r, c) * s(c);
    }
    model(r) = sum;
  }
  const double predicted_ratio = Norm2(model) / f_norm2;
  const double predicted = 1.0 - (predicted_ratio * predicted_ratio);
  if (!(predicted > 0.0)) {
    return -std::numeric_limits<double>::infinity();
  }
  return (1.0 - (ratio * ratio)) / predicted;
}

/**
 * @brief The trust-region iteration at one iterate (see
 *   nonlinear_newton.h): tries dogleg steps until one is accepted.
 * @tparam Evaluate A counted evaluation (as for Begin()).
 * @param[in] evaluate The counted evaluation.
 * @param[in] x @f$x_k@f$.
 * @param[in] f @f$F(x_k)@f$.
 * @param[in] scratch The memory: `step` holds @f$d_k@f$, `g`, `jg` and
 *   `j_copy` the gradient, @f$J_k g@f$ and @f$J_k@f$; `trial` and
 *   `f_trial` receive the accepted point and its residual.
 * @param[in] max_rejections The rejections allowed.
 * @param[in,out] radius @f$\Delta@f$.
 * @param[in,out] report Gains the rejections; receives the outcome on
 *   failure.
 * @return OK when a step was accepted; otherwise kStagnation,
 *   kTrustRegionFailure or the failed Status of the evaluation.
 * @ingroup imce_kernels
 */
template <typename Evaluate>
[[nodiscard]] Status TrustRegion(Evaluate& evaluate, const VectorView& x,
                                 const VectorView& f,
                                 const NewtonScratch& scratch,
                                 std::int64_t max_rejections, double& radius,
                                 NonlinearReport& report) noexcept {
  const VectorView trial = scratch.trial.view();
  const VectorView f_trial = scratch.f_trial.view();
  const VectorView s = scratch.s.view();
  const double f_norm2 = Norm2(f);
  for (std::int64_t rejections = 0;;) {
    const bool full = Dogleg(scratch.step.view(), scratch.g.view(),
                             scratch.jg.view(), radius, s);
    Advance(x, s, 1.0, trial);
    const bool same = SameBits(trial, x);
    if (full && same) {
      report.outcome = NonlinearOutcome::kStagnation;
      return NumericalFailure(report.outcome);
    }
    double ratio = std::numeric_limits<double>::infinity();
    if (!same && AllFinite(trial)) {
      Status status = evaluate(trial, f_trial);
      if (!status.ok()) {
        report.outcome = NonlinearOutcome::kCallbackFailure;
        return status;
      }
      ratio = Norm2(f_trial) / f_norm2;
    }
    const double rho = RegionRatio(ratio, f, scratch.j_copy.view(), s,
                                   scratch.model.view(), f_norm2);
    // On the boundary: every dogleg step but a Newton step strictly
    // inside the region (a Newton step of length exactly Delta is on it).
    const bool boundary = !full || !(Norm2(scratch.step.view()) < radius);
    if (rho < 0.25) {
      radius = Norm2(s) / 4.0;
    } else if (rho > 0.75 && boundary) {
      radius = std::min(2.0 * radius, kDomainHigh);
    }
    if (rho > 1e-4) {
      return Status::Ok();
    }
    ++report.rejected_steps;
    if (++rejections > max_rejections) {
      report.outcome = NonlinearOutcome::kTrustRegionFailure;
      return NumericalFailure(report.outcome);
    }
  }
}

/**
 * @brief Copies @f$J@f$ and forms @f$g = J^T F@f$ and @f$J g@f$ for the
 *   trust region.
 * @param[in] j @f$J_k@f$.
 * @param[in] f @f$F(x_k)@f$.
 * @param[in] scratch Receives the copy in `j_copy`, @f$g@f$ in `g` and
 *   @f$J g@f$ in `jg`.
 * @ingroup imce_kernels
 */
inline void GradientProducts(const MatrixView& j, const VectorView& f,
                             const NewtonScratch& scratch) noexcept {
  const MatrixView jc = scratch.j_copy.view();
  const VectorView g = scratch.g.view();
  const VectorView jg = scratch.jg.view();
  for (index_t c = 0; c < f.size(); ++c) {
    double sum = 0.0;
    for (index_t r = 0; r < f.size(); ++r) {
      jc(r, c) = j(r, c);
      sum += j(r, c) * f(r);
    }
    g(c) = sum;
  }
  for (index_t r = 0; r < f.size(); ++r) {
    double sum = 0.0;
    for (index_t c = 0; c < f.size(); ++c) {
      sum += jc(r, c) * g(c);
    }
    jg(r) = sum;
  }
}

/**
 * @brief Forms the Jacobian at @f$x_k@f$ (analytic or by differences) and
 *   solves for the Newton step @f$d_k@f$ into `scratch.step`.
 * @param[in] residual As in SolveNonlinearNewton().
 * @param[in] jacobian As in SolveNonlinearNewton().
 * @param[in] x @f$x_k@f$.
 * @param[in] f @f$F(x_k)@f$.
 * @param[in] options As in SolveNonlinearNewton().
 * @param[in] scratch The memory.
 * @param[in,out] report Gains the Jacobian and its evaluations; receives
 *   the outcome on failure.
 * @param[in,out] work Gains the Jacobian, its evaluations and the solve.
 * @return OK, the failed Status of a function (kCallbackFailure) or of
 *   SolveDense() (kLinearSolveFailure).
 * @ingroup imce_kernels
 */
template <typename Residual, typename Jacobian>
[[nodiscard]] Status NewtonDirection(Residual& residual, Jacobian& jacobian,
                                     const VectorView& x, const VectorView& f,
                                     const NonlinearNewtonOptions& options,
                                     const NewtonScratch& scratch,
                                     NonlinearReport& report,
                                     AlgebraWork& work) noexcept {
  const MatrixView j = scratch.j.view();
  const VectorView step = scratch.step.view();
  ++work.jacobian_evaluations;
  ++report.jacobian_evaluations;
  Status status;
  if constexpr (std::same_as<std::remove_cvref_t<Jacobian>,
                             FiniteDifferenceJacobian>) {
    status = DifferenceJacobian(residual, x, f, options.typical_magnitude,
                                scratch.trial.view(), scratch.f_trial.view(), j,
                                report, work);
  } else {
    status = jacobian(std::as_const(x), j);
  }
  if (!status.ok()) {
    report.outcome = NonlinearOutcome::kCallbackFailure;
    return status;
  }
  if (options.globalization == NewtonGlobalization::kTrustRegion) {
    GradientProducts(j, f, scratch);
  }
  for (index_t i = 0; i < x.size(); ++i) {
    step(i) = -f(i);
  }
  status = SolveDense(j, step, work);
  if (!status.ok()) {
    report.outcome = NonlinearOutcome::kLinearSolveFailure;
  }
  return status;
}

/**
 * @brief The iteration of SolveNonlinearNewton() after its checks and
 *   allocation.
 * @param[in] residual As in SolveNonlinearNewton().
 * @param[in] jacobian As in SolveNonlinearNewton().
 * @param[in,out] x As in SolveNonlinearNewton().
 * @param[in] options As in SolveNonlinearNewton().
 * @param[in] scratch The memory.
 * @param[in,out] report As in SolveNonlinearNewton().
 * @param[in,out] work As in SolveNonlinearNewton().
 * @return As SolveNonlinearNewton() after its checks.
 * @ingroup imce_kernels
 */
template <typename Residual, typename Jacobian>
[[nodiscard]] Status IterateNonlinearNewton(
    Residual& residual, Jacobian& jacobian, const VectorView& x,
    const NonlinearNewtonOptions& options, const NewtonScratch& scratch,
    NonlinearReport& report, AlgebraWork& work) noexcept {
  const NonlinearCriteria& criteria = options.criteria;
  const VectorView f = scratch.f.view();
  const VectorView trial = scratch.trial.view();
  const VectorView f_trial = scratch.f_trial.view();
  const VectorView step = scratch.step.view();
  const auto evaluate = [&](const VectorView& point, const VectorView& out) {
    return Evaluate(residual, point, out, report, work);
  };
  Status status = Begin(evaluate, x, f, criteria, report);
  if (!status.ok()) {
    return status;
  }
  double radius = options.initial_radius;
  for (std::int64_t k = 0;; ++k) {
    if (Finished(x, criteria, k, report, status)) {
      return status;
    }
    status = NewtonDirection(residual, jacobian, x, f, options, scratch, report,
                             work);
    if (!status.ok()) {
      return status;
    }
    double trial_norm = 0.0;
    if (options.globalization == NewtonGlobalization::kNone) {
      Advance(x, step, 1.0, trial);
      ++work.newton_iterations;
      ++report.iterations;
      status = TryFullStep(evaluate, x, trial, f_trial, criteria.norm, report,
                           trial_norm);
    } else {
      if (options.globalization == NewtonGlobalization::kLineSearch) {
        status = LineSearch(evaluate, x, step, Norm2(f), 1.0,
                            options.sufficient_decrease, options.max_rejections,
                            trial, f_trial, report);
      } else {
        if (k == 0 && radius == 0.0) {
          radius = Norm2(step);
        }
        status = TrustRegion(evaluate, x, f, scratch, options.max_rejections,
                             radius, report);
      }
      if (status.ok()) {
        trial_norm = Norm(f_trial, criteria.norm);
        ++work.newton_iterations;
        ++report.iterations;
      }
    }
    if (!status.ok()) {
      return status;
    }
    Accept(trial, f_trial, trial_norm, criteria.norm, x, f, scratch.s.view(),
           report);
  }
}

}  // namespace internal_nonlinear

/**
 * @brief Solves @f$F(x) = 0@f$ by Newton's method with the globalisation
 *   and the Jacobian chosen (see the file), from the initial guess in `x`.
 *
 * Runs on the calling thread and completes before it returns. `residual`
 * is called with `x` (the current iterate) or with scratch memory holding
 * a trial point, and writes into scratch memory; `jacobian` is called with
 * `x` and writes every entry of a scratch @f$n \times n@f$ matrix. They
 * must not keep the views, and must not change `x`.
 *
 * The checks before any work leave `x`, `report` and `work` unchanged and
 * call neither function. After them `report` is reset and written, and
 * `work` gains what was done (see the file), also on failure.
 * @param[in] residual @f$F@f$, a NewtonResidual (newton.h).
 * @param[in] jacobian A NewtonJacobian, or FiniteDifferenceJacobian.
 * @param[in,out] x @f$x_0@f$ on entry; the last accepted iterate on
 *   return (see nonlinear.h); host memory, sharing none with `report` or
 *   `work`.
 * @param[in] options The criteria, the globalisation and its parameters.
 *   They are copied on entry, so `x`, `report` or `work` may lie over
 *   them without changing the criteria during the solve.
 * @param[out] report What the solve did.
 * @param[in,out] work The work charged.
 * @retval ErrorCode::kOk a criterion was met (NonlinearReport::outcome
 *   says which); the iterate is in `x`.
 * @retval ErrorCode::kMemoryAccess `x` is not in host memory.
 * @retval ErrorCode::kInvalidArgument a criterion is refused
 *   (nonlinear.h), the globalisation is outside its enumerators,
 *   `sufficient_decrease` lies outside @f$[2^{-500}, 1/2]@f$,
 *   `max_rejections` outside 0 to kMaxNonlinearRejections,
 *   `initial_radius` or `typical_magnitude` is negative or outside the
 *   domain, or `x` shares memory with `report` or `work`.
 * @retval ErrorCode::kNumerical the outcome in NonlinearReport::outcome
 *   (for kLinearSolveFailure the Status of SolveDense()).
 * @return Otherwise the failed Status of `residual` or `jacobian`, or of an
 *   allocation (NonlinearOutcome::kCallbackFailure).
 * @note Not thread-safe for the same arguments; runs on the host only.
 * @ingroup imce_kernels
 */
template <NewtonResidual Residual, NonlinearJacobian Jacobian>
[[nodiscard]] Status SolveNonlinearNewton(Residual&& residual,
                                          Jacobian&& jacobian,
                                          const VectorView& x,
                                          const NonlinearNewtonOptions& options,
                                          NonlinearReport& report,
                                          AlgebraWork& work) noexcept {
  // A copy: x, report or work may lie over the options, which the
  // iteration must not see change.
  const NonlinearNewtonOptions settings = options;
  if (Status checked = internal_nonlinear::CheckNewtonOptions(settings);
      !checked.ok()) {
    return checked;
  }
  if (Status checked = internal_nonlinear::CheckIterate(x, report, work);
      !checked.ok()) {
    return checked;
  }
  report = NonlinearReport();
  ++work.nonlinear_solves;
  internal_nonlinear::NewtonScratch scratch;
  Status status = internal_nonlinear::AllocateNewton(
      x.size(), settings.globalization == NewtonGlobalization::kTrustRegion,
      scratch);
  if (status.ok()) {
    status = internal_nonlinear::IterateNonlinearNewton(
        residual, jacobian, x, settings, scratch, report, work);
  } else {
    report.outcome = NonlinearOutcome::kCallbackFailure;
  }
  if (!status.ok()) {
    ++work.failed_nonlinear_solves;
  }
  return status;
}

}  // namespace imce

#endif  // IMCE_KERNELS_ALGEBRA_NONLINEAR_NEWTON_H_
