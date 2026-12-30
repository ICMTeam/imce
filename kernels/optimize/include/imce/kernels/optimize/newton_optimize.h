// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Newton's method for unconstrained minimisation with a Hessian,
 *   globalised by a line search on a modified Hessian or by a
 *   Steihaug-Toint trust region (MinimizeNewton()).
 *
 * **Hessian.** At each accepted iterate @f$x_k@f$ with
 * @f$\|\nabla f(x_k)\|_\infty > \theta@f$ (optimize.h) the caller's Hessian
 * function writes @f$H_k = \nabla^2 f(x_k)@f$ (symmetric, every entry; the
 * symmetry is not checked). A Hessian with an entry that is not finite
 * ends the minimisation with OptimizeOutcome::kNotFinite.
 *
 * **Line search** (NewtonOptimizeGlobalization::kLineSearch). The direction
 * solves @f$(H_k + \tau I) d_k = -g_k@f$ with the smallest @f$\tau@f$ of
 * the sequence of Nocedal and Wright, Algorithm 3.3 (Cholesky with added
 * multiple of the identity) for which CholeskyFactor() (dense_factor.h)
 * accepts @f$H_k + \tau I@f$: @f$\tau_0 = 0@f$ when every diagonal entry
 * is positive, else @f$\tau_0 = \beta - \min_i h_{ii}@f$; then
 * @f$\tau_{j+1} = \max(2 \tau_j, \beta)@f$, with @f$\beta = 10^{-3}
 * \max_{ij} |h_{ij}|@f$, at most 200 factorisations. An iteration with
 * @f$\tau > 0@f$ is counted in OptimizeReport::hessian_shifts. A zero
 * Hessian gives @f$d_k = -g_k@f$ (counted as a shift); no accepted
 * factorisation, or a direction that is not finite, ends the minimisation
 * with OptimizeOutcome::kLinearSolveFailure. The step length is that of
 * StrongWolfeSearch() (optimize.h) from the first trial @f$\alpha = 1@f$
 * (@f$1 / \|d_k\|_\infty@f$ for a zero Hessian). On a strictly convex
 * quadratic the first step is the exact Newton step up to rounding.
 *
 * **Trust region** (NewtonOptimizeGlobalization::kTrustRegion). The step
 * @f$p@f$ approximately minimises the model @f$m(p) = g_k^T p +
 * \tfrac12 p^T H_k p@f$ in @f$\|p\|_2 \le \Delta@f$ by the truncated
 * conjugate gradients of Steihaug and Toint (Nocedal and Wright,
 * Algorithm 7.2): from @f$p = 0@f$, at most @f$n@f$ CG steps, stopped at
 * the boundary along a direction of non-positive curvature or when a step
 * would leave the ball, or inside once the model gradient has
 * @f$\|r\|_2 \le \epsilon_k = \min(1/2, \sqrt{\|g_k\|_2 / \|g_0\|_2})
 * \|g_k\|_2@f$. With @f$\rho = (f(x_k) - f(x_k + p)) / (-m(p))@f$
 * (@f$-\infty@f$ when the trial point, its value or gradient is not finite
 * or @f$-m(p) \le 0@f$) the step is accepted when @f$\rho >
 * \eta@f$ (NewtonOptimizeOptions::acceptance); @f$\Delta@f$ becomes
 * @f$\|p\|_2 / 4@f$ when @f$\rho < 1/4@f$ (rejected steps included) and
 * @f$\min(2\Delta, \Delta_{\max})@f$ when @f$\rho > 3/4@f$ and @f$p@f$ is on
 * the boundary. A rejection keeps @f$H_k@f$ and tries the shorter step;
 * after NewtonOptimizeOptions::max_rejections rejections at one iterate
 * the next ends the minimisation with
 * OptimizeOutcome::kTrustRegionFailure, and so does a trial point equal to
 * @f$x_k@f$.
 *
 * **Outcomes.** As unconstrained.h, plus kLinearSolveFailure,
 * kTrustRegionFailure and kNotFinite for a Hessian.
 * OptimizeReport::derivative_evaluations counts the Hessians,
 * OptimizeReport::rejected_steps the rejected trust-region steps.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_OPTIMIZE_NEWTON_OPTIMIZE_H_
#define IMCE_KERNELS_OPTIMIZE_NEWTON_OPTIMIZE_H_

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
 * @brief The globalisation of MinimizeNewton() (see the file).
 * @ingroup imce_kernels
 */
enum class NewtonOptimizeGlobalization : std::uint8_t {
  /// A strong Wolfe line search along the modified Newton direction.
  kLineSearch,
  /// A Steihaug-Toint trust region.
  kTrustRegion,
};

/**
 * @brief The options of MinimizeNewton().
 * @ingroup imce_kernels
 */
struct NewtonOptimizeOptions {
  /// The globalisation.
  NewtonOptimizeGlobalization globalization =
      NewtonOptimizeGlobalization::kLineSearch;
  /// The stopping rules.
  OptimizeCriteria criteria;
  /// The line search (kLineSearch).
  LineSearchOptions line_search;
  /// The initial radius @f$\Delta_0@f$, in @f$(0, \Delta_{\max}]@f$.
  double initial_radius = 1.0;
  /// The largest radius @f$\Delta_{\max}@f$, in the domain.
  double max_radius = 0x1p500;
  /// @f$\eta \in [0, 1/4)@f$: a step is accepted when @f$\rho > \eta@f$.
  double acceptance = 1e-4;
  /// Rejections allowed at one iterate, in @f$[0, 1000]@f$.
  std::int64_t max_rejections = 50;
};

namespace internal_optimize_newton {

/// @brief The largest number of factorisations per direction.
inline constexpr int kMaxFactorizations = 200;

/**
 * @brief The scratch memory of MinimizeNewton().
 * @ingroup imce_kernels
 */
struct NewtonScratch {
  Array<double, 1> g;        ///< @f$\nabla f(x_k)@f$.
  Array<double, 1> trial;    ///< The trial point.
  Array<double, 1> g_trial;  ///< Its gradient.
  Array<double, 1> d;        ///< The direction or step.
  Array<double, 1> r;        ///< The CG residual.
  Array<double, 1> u;        ///< A CG direction.
  Array<double, 1> hu;       ///< @f$H u@f$.
  Array<double, 2> h;        ///< @f$H_k@f$.
  Array<double, 2> l;        ///< The Cholesky factor.
  Array<double, 2> b;        ///< The right-hand side, @f$n \times 1@f$.
};

/**
 * @brief The checks of the options.
 * @param[in] options The options.
 * @return OK, or ErrorCode::kInvalidArgument for a globalisation outside
 *   its enumerators, a radius outside @f$(0, \Delta_{\max}]@f$ or the
 *   domain, an acceptance outside @f$[0, 1/4)@f$, a rejection limit
 *   outside @f$[0, 1000]@f$, or the refusals of the criteria and the line
 *   search.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status CheckOptions(
    const NewtonOptimizeOptions& options) noexcept {
  if (options.globalization != NewtonOptimizeGlobalization::kLineSearch &&
      options.globalization != NewtonOptimizeGlobalization::kTrustRegion) {
    return Status(ErrorCode::kInvalidArgument,
                  "a NewtonOptimizeGlobalization outside its enumerators");
  }
  if (!internal_optimize::InDomain(options.max_radius) ||
      !(options.max_radius > 0.0) ||
      !internal_optimize::InDomain(options.initial_radius) ||
      !(options.initial_radius > 0.0) ||
      options.initial_radius > options.max_radius) {
    return Status(ErrorCode::kInvalidArgument,
                  "the radii need 0 < initial_radius <= max_radius, in "
                  "[2^-500, 2^500]");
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
  if (Status s = internal_optimize::CheckCriteria(options.criteria); !s.ok()) {
    return s;
  }
  return internal_optimize::CheckLineSearch(options.line_search);
}

/**
 * @brief Allocates the scratch memory.
 * @param[in] n The size.
 * @param[out] scratch The memory.
 * @return OK or the allocation failure.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status AllocateNewton(extent_t n,
                                           NewtonScratch& scratch) noexcept {
  Status status = internal_optimize::AllocateVectors(
      n, scratch.g, scratch.trial, scratch.g_trial, scratch.d, scratch.r,
      scratch.u, scratch.hu);
  if (!status.ok()) {
    return status;
  }
  Result<Array<double, 2>> h = internal_optimize::HostMatrix(n, n);
  if (!h.ok()) {
    return h.status();
  }
  Result<Array<double, 2>> l = internal_optimize::HostMatrix(n, n);
  if (!l.ok()) {
    return l.status();
  }
  Result<Array<double, 2>> b = internal_optimize::HostMatrix(n, 1);
  if (!b.ok()) {
    return b.status();
  }
  scratch.h = std::move(h).value();
  scratch.l = std::move(l).value();
  scratch.b = std::move(b).value();
  return Status::Ok();
}

/**
 * @brief The largest magnitude of a matrix, or NaN when an entry is not
 *   finite.
 * @param[in] h The matrix.
 * @return The magnitude.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline double MatrixMax(const ArrayView<double, 2>& h) noexcept {
  double largest = 0.0;
  for (index_t j = 0; j < h.extent(1); ++j) {
    for (index_t i = 0; i < h.extent(0); ++i) {
      if (!std::isfinite(h(i, j))) {
        return std::numeric_limits<double>::quiet_NaN();
      }
      largest = std::max(largest, std::fabs(h(i, j)));
    }
  }
  return largest;
}

/**
 * @brief Factors @f$H + \tau I@f$ for the sequence of the file.
 * @param[in] h @f$H@f$.
 * @param[out] l The factor of the accepted @f$H + \tau I@f$.
 * @param[out] tau The accepted shift.
 * @return Whether a factorisation was accepted.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline bool ShiftedCholesky(const ArrayView<double, 2>& h,
                                          const ArrayView<double, 2>& l,
                                          double& tau) noexcept {
  const index_t n = h.extent(0);
  const double beta = 1e-3 * MatrixMax(h);
  double smallest = h(0, 0);
  for (index_t i = 1; i < n; ++i) {
    smallest = std::min(smallest, h(i, i));
  }
  tau = smallest > 0.0 ? 0.0 : beta - smallest;
  for (int attempt = 0; attempt < kMaxFactorizations; ++attempt) {
    for (index_t j = 0; j < n; ++j) {
      for (index_t i = 0; i < n; ++i) {
        l(i, j) = h(i, j) + (i == j ? tau : 0.0);
      }
    }
    if (CholeskyFactor<double>(l).ok()) {
      return true;
    }
    tau = std::max(2.0 * tau, beta);
  }
  return false;
}

/**
 * @brief The modified Newton direction of the line search.
 * @param[in,out] scratch Reads h and g; writes d (and l, b).
 * @param[out] alpha0 The first trial step length.
 * @param[in,out] report Counts shifts.
 * @return OK, or kLinearSolveFailure.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status ModifiedDirection(NewtonScratch& scratch,
                                              double& alpha0,
                                              OptimizeReport& report) noexcept {
  const ArrayView<double, 1> g = scratch.g.view();
  const ArrayView<double, 1> d = scratch.d.view();
  const ArrayView<double, 2> h = scratch.h.view();
  const index_t n = g.size();
  alpha0 = 1.0;
  if (MatrixMax(h) == 0.0) {
    for (index_t i = 0; i < n; ++i) {
      d(i) = -g(i);
    }
    ++report.hessian_shifts;
    alpha0 = std::min(1.0 / internal_optimize::MaxNorm(d),
                      internal_optimize::kDomainHigh);
    return Status::Ok();
  }
  double tau = 0.0;
  if (!ShiftedCholesky(h, scratch.l.view(), tau)) {
    return internal_optimize::Fail(OptimizeOutcome::kLinearSolveFailure,
                                   report);
  }
  if (tau > 0.0) {
    ++report.hessian_shifts;
  }
  const ArrayView<double, 2> b = scratch.b.view();
  for (index_t i = 0; i < n; ++i) {
    b(i, 0) = -g(i);
  }
  if (!CholeskySolve<double>(scratch.l.view(), b).ok()) {
    return internal_optimize::Fail(OptimizeOutcome::kLinearSolveFailure,
                                   report);
  }
  for (index_t i = 0; i < n; ++i) {
    d(i) = b(i, 0);
  }
  if (!internal_optimize::AllFinite(d) ||
      !(internal_optimize::InnerProduct(g, d) < 0.0)) {
    return internal_optimize::Fail(OptimizeOutcome::kLinearSolveFailure,
                                   report);
  }
  return Status::Ok();
}

/**
 * @brief @f$y = H v@f$, summed in index order.
 * @param[in] h The matrix.
 * @param[in] v The vector.
 * @param[out] y The product, distinct from `v`.
 * @ingroup imce_kernels
 */
inline void Multiply(const ArrayView<double, 2>& h,
                     const ArrayView<double, 1>& v,
                     const ArrayView<double, 1>& y) noexcept {
  for (index_t i = 0; i < v.size(); ++i) {
    double sum = 0.0;
    for (index_t j = 0; j < v.size(); ++j) {
      sum += h(i, j) * v(j);
    }
    y(i) = sum;
  }
}

/**
 * @brief The @f$\tau \ge 0@f$ with @f$\|p + \tau u\|_2 = \Delta@f$ for
 *   @f$\|p\|_2 \le \Delta@f$, by the stable form of the quadratic formula.
 * @param[in] p The point inside the ball.
 * @param[in] u The direction, non-zero.
 * @param[in] radius @f$\Delta@f$.
 * @return @f$\tau@f$.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline double ToBoundary(const ArrayView<double, 1>& p,
                                       const ArrayView<double, 1>& u,
                                       double radius) noexcept {
  const double a = internal_optimize::InnerProduct(u, u);
  const double b = 2.0 * internal_optimize::InnerProduct(p, u);
  const double c = internal_optimize::InnerProduct(p, p) - (radius * radius);
  const double root = std::sqrt(std::max(0.0, (b * b) - (4.0 * a * c)));
  if (b > 0.0) {
    return -2.0 * c / (b + root);
  }
  return (-b + root) / (2.0 * a);
}

/**
 * @brief The Steihaug-Toint step of the file.
 * @param[in] h @f$H@f$.
 * @param[in] g @f$g@f$, non-zero.
 * @param[in] radius @f$\Delta > 0@f$.
 * @param[in] tolerance @f$\epsilon@f$.
 * @param[out] p The step.
 * @param[out] r Scratch (the model gradient).
 * @param[out] u Scratch (the CG direction).
 * @param[out] hu Scratch.
 * @return Whether the step lies on the boundary.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline bool Steihaug(const ArrayView<double, 2>& h,
                                   const ArrayView<double, 1>& g, double radius,
                                   double tolerance,
                                   const ArrayView<double, 1>& p,
                                   const ArrayView<double, 1>& r,
                                   const ArrayView<double, 1>& u,
                                   const ArrayView<double, 1>& hu) noexcept {
  const index_t n = g.size();
  for (index_t i = 0; i < n; ++i) {
    p(i) = 0.0;
    r(i) = g(i);
    u(i) = -g(i);
  }
  double rr = internal_optimize::InnerProduct(r, r);
  for (index_t j = 0; j < n; ++j) {
    Multiply(h, u, hu);
    const double curvature = internal_optimize::InnerProduct(u, hu);
    double a = curvature > 0.0 ? rr / curvature : 0.0;
    bool leaves = !(curvature > 0.0);
    if (!leaves) {
      double norm = 0.0;
      for (index_t i = 0; i < n; ++i) {
        const double next = p(i) + (a * u(i));
        norm += next * next;
      }
      leaves = !(std::sqrt(norm) < radius);
    }
    if (leaves) {
      a = ToBoundary(p, u, radius);
      internal_optimize::Advance(p, u, a, r);
      internal_optimize::CopyVector(r, p);
      return true;
    }
    for (index_t i = 0; i < n; ++i) {
      p(i) += a * u(i);
      r(i) += a * hu(i);
    }
    const double rr_new = internal_optimize::InnerProduct(r, r);
    if (std::sqrt(rr_new) <= tolerance) {
      return false;
    }
    const double beta = rr_new / rr;
    rr = rr_new;
    for (index_t i = 0; i < n; ++i) {
      u(i) = -r(i) + (beta * u(i));
    }
  }
  return false;
}

/**
 * @brief Evaluates the Hessian at the iterate.
 * @tparam Hessian An OptimizeMatrixFunction.
 * @param[in] hessian The Hessian function.
 * @param[in] x The iterate.
 * @param[in,out] scratch Receives h.
 * @param[in,out] report Counts the call.
 * @return OK, kNotFinite or the callback's failure.
 * @ingroup imce_kernels
 */
template <typename Hessian>
[[nodiscard]] Status EvaluateHessian(Hessian& hessian,
                                     const ArrayView<double, 1>& x,
                                     NewtonScratch& scratch,
                                     OptimizeReport& report) noexcept {
  ++report.derivative_evaluations;
  Status status = hessian(x, scratch.h.view());
  if (!status.ok()) {
    return internal_optimize::CallbackFailure(status, report);
  }
  if (std::isnan(MatrixMax(scratch.h.view()))) {
    return internal_optimize::Fail(OptimizeOutcome::kNotFinite, report);
  }
  return Status::Ok();
}

/**
 * @brief The ratio @f$\rho@f$ of a trial step of the trust region.
 * @tparam Objective An OptimizeObjective.
 * @param[in] objective The objective.
 * @param[in,out] points The points; the trial is written.
 * @param[in] p The step.
 * @param[in] predicted @f$-m(p)@f$.
 * @param[in] criteria The criteria.
 * @param[out] rho The ratio.
 * @param[in,out] report The report.
 * @return OK, or kTrustRegionFailure for a trial equal to @f$x@f$,
 *   kUnboundedBelow or the callback's failure.
 * @ingroup imce_kernels
 */
template <typename Objective>
[[nodiscard]] Status RegionRatio(Objective& objective,
                                 internal_optimize::SearchPoints& points,
                                 const ArrayView<double, 1>& p,
                                 double predicted,
                                 const OptimizeCriteria& criteria, double& rho,
                                 OptimizeReport& report) noexcept {
  rho = -std::numeric_limits<double>::infinity();
  internal_optimize::Advance(points.x, p, 1.0, points.trial);
  if (!internal_optimize::AllFinite(points.trial) || !(predicted > 0.0)) {
    return Status::Ok();
  }
  if (internal_optimize::SameBits(points.trial, points.x)) {
    return internal_optimize::Fail(OptimizeOutcome::kTrustRegionFailure,
                                   report);
  }
  Status status = internal_optimize::Evaluate(
      objective, points.trial, points.trial_value, points.g_trial, report);
  if (!status.ok()) {
    return internal_optimize::CallbackFailure(status, report);
  }
  if (internal_optimize::BelowLimit(points.trial_value, criteria)) {
    return internal_optimize::Fail(OptimizeOutcome::kUnboundedBelow, report);
  }
  if (std::isfinite(points.trial_value) &&
      internal_optimize::AllFinite(points.g_trial)) {
    rho = (points.value - points.trial_value) / predicted;
  }
  return Status::Ok();
}

/**
 * @brief One trust-region iteration: tries steps until one is accepted.
 * @tparam Objective An OptimizeObjective.
 * @param[in] objective The objective.
 * @param[in,out] points The points; the accepted trial on success.
 * @param[in] options The options.
 * @param[in] g0_norm @f$\|g_0\|_2@f$.
 * @param[in,out] radius @f$\Delta@f$.
 * @param[in,out] scratch The scratch.
 * @param[in,out] report The report.
 * @return OK, or the failure.
 * @ingroup imce_kernels
 */
template <typename Objective>
[[nodiscard]] Status RegionStep(Objective& objective,
                                internal_optimize::SearchPoints& points,
                                const NewtonOptimizeOptions& options,
                                double g0_norm, double& radius,
                                NewtonScratch& scratch,
                                OptimizeReport& report) noexcept {
  const ArrayView<double, 1> p = scratch.d.view();
  const ArrayView<double, 2> h = scratch.h.view();
  const double g_norm = internal_optimize::Norm2(points.g);
  const double tolerance = std::min(0.5, std::sqrt(g_norm / g0_norm)) * g_norm;
  for (std::int64_t rejections = 0;; ++rejections) {
    const bool boundary =
        Steihaug(h, points.g, radius, tolerance, p, scratch.r.view(),
                 scratch.u.view(), scratch.hu.view());
    Multiply(h, p, scratch.hu.view());
    const double predicted =
        -(internal_optimize::InnerProduct(points.g, p) +
          (0.5 * internal_optimize::InnerProduct(p, scratch.hu.view())));
    double rho = 0.0;
    Status status = RegionRatio(objective, points, p, predicted,
                                options.criteria, rho, report);
    if (!status.ok()) {
      return status;
    }
    const double p_norm = internal_optimize::Norm2(p);
    if (rho < 0.25) {
      radius = p_norm / 4.0;
    } else if (rho > 0.75 && boundary) {
      radius = std::min(2.0 * radius, options.max_radius);
    }
    if (rho > options.acceptance) {
      return Status::Ok();
    }
    ++report.rejected_steps;
    if (rejections >= options.max_rejections || !(radius > 0.0)) {
      return internal_optimize::Fail(OptimizeOutcome::kTrustRegionFailure,
                                     report);
    }
  }
}

/**
 * @brief The iteration of MinimizeNewton() after the checks and the
 *   allocation.
 * @tparam Objective An OptimizeObjective.
 * @tparam Hessian An OptimizeMatrixFunction.
 * @param[in] objective The objective.
 * @param[in] hessian The Hessian.
 * @param[in,out] x The iterate.
 * @param[in] options The options.
 * @param[in,out] scratch The scratch.
 * @param[in,out] report The report.
 * @return As MinimizeNewton().
 * @ingroup imce_kernels
 */
template <typename Objective, typename Hessian>
[[nodiscard]] Status Iterate(Objective& objective, Hessian& hessian,
                             const ArrayView<double, 1>& x,
                             const NewtonOptimizeOptions& options,
                             NewtonScratch& scratch,
                             OptimizeReport& report) noexcept {
  internal_optimize::SearchPoints points{x,
                                         0.0,
                                         scratch.g.view(),
                                         scratch.trial.view(),
                                         0.0,
                                         scratch.g_trial.view()};
  Status status = internal_optimize::BeginGradient(
      objective, x, points.value, points.g, options.criteria, report);
  if (!status.ok()) {
    return status;
  }
  const double g0_norm = internal_optimize::Norm2(points.g);
  double radius = options.initial_radius;
  for (std::int64_t k = 0;; ++k) {
    if (internal_optimize::Finished(options.criteria, k, report, status)) {
      return status;
    }
    status = EvaluateHessian(hessian, x, scratch, report);
    if (!status.ok()) {
      return status;
    }
    if (options.globalization == NewtonOptimizeGlobalization::kLineSearch) {
      double alpha0 = 1.0;
      status = ModifiedDirection(scratch, alpha0, report);
      double alpha = 0.0;
      if (status.ok()) {
        status = internal_optimize::StrongWolfeSearch(
            objective, points, scratch.d.view(), alpha0, options.line_search,
            options.criteria, alpha, report);
      }
    } else {
      status = RegionStep(objective, points, options, g0_norm, radius, scratch,
                          report);
    }
    if (!status.ok()) {
      return status;
    }
    internal_optimize::AcceptTrial(points, report);
  }
}

}  // namespace internal_optimize_newton

/**
 * @brief Minimises a smooth @f$f@f$ without constraints by Newton's method
 *   with a Hessian, globalised by a line search or a trust region (see the
 *   file).
 * @tparam Objective An OptimizeObjective.
 * @tparam Hessian An OptimizeMatrixFunction writing @f$\nabla^2 f(x)@f$.
 * @param[in] objective @f$f@f$ and @f$\nabla f@f$.
 * @param[in] hessian @f$\nabla^2 f@f$, @f$n \times n@f$.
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
 *   ErrorCode::kShape for an empty `x`.
 * @ingroup imce_kernels
 */
template <OptimizeObjective Objective, OptimizeMatrixFunction Hessian>
[[nodiscard]] Status MinimizeNewton(Objective&& objective, Hessian&& hessian,
                                    const ArrayView<double, 1>& x,
                                    const NewtonOptimizeOptions& options,
                                    OptimizeReport& report) noexcept {
  // A copy: x or the report may lie over the options.
  const NewtonOptimizeOptions settings = options;
  if (Status s = internal_optimize_newton::CheckOptions(settings); !s.ok()) {
    return s;
  }
  if (Status s = internal_optimize::CheckIterate(x, report); !s.ok()) {
    return s;
  }
  report = OptimizeReport();
  internal_optimize_newton::NewtonScratch scratch;
  Status status = internal_optimize_newton::AllocateNewton(x.size(), scratch);
  if (!status.ok()) {
    return internal_optimize::CallbackFailure(status, report);
  }
  return internal_optimize_newton::Iterate(objective, hessian, x, settings,
                                           scratch, report);
}

}  // namespace imce

#endif  // IMCE_KERNELS_OPTIMIZE_NEWTON_OPTIMIZE_H_
