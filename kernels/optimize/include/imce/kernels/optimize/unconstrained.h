// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Unconstrained minimisation with gradients: gradient descent,
 *   nonlinear conjugate gradients and L-BFGS, each with the strong Wolfe
 *   line search of optimize.h (MinimizeUnconstrained()).
 *
 * **Iteration.** From @f$x_0@f$, at each accepted iterate @f$x_k@f$ with
 * @f$\|\nabla f(x_k)\|_\infty > \theta@f$ (optimize.h) the minimiser forms
 * a direction @f$d_k@f$ and takes @f$x_{k+1} = x_k + \alpha_k d_k@f$ with
 * the step length of StrongWolfeSearch() (optimize.h):
 * - UnconstrainedMethod::kGradientDescent: @f$d_k = -\nabla f(x_k)@f$.
 * - UnconstrainedMethod::kConjugateGradient: Polak-Ribiere+,
 *   @f$d_0 = -g_0@f$, @f$d_k = -g_k + \beta_k d_{k-1}@f$ with
 *   @f$\beta_k = \max(0, g_k^T (g_k - g_{k-1}) / g_{k-1}^T g_{k-1})@f$
 *   (Nocedal and Wright, eq. 5.45); a @f$d_k@f$ with @f$g_k^T d_k \ge 0@f$ is
 *   replaced by @f$-g_k@f$ and counted in OptimizeReport::restarts.
 * - UnconstrainedMethod::kLbfgs: @f$d_k = -H_k g_k@f$ by the two-loop
 *   recursion (Nocedal and Wright, Algorithm 7.4) over the last
 *   UnconstrainedOptions::memory pairs @f$s_i = x_{i+1} - x_i@f$,
 *   @f$y_i = g_{i+1} - g_i@f$, with @f$H_k^0 = \gamma_k I@f$,
 *   @f$\gamma_k = s^T y / y^T y@f$ of the newest pair (@f$d_k = -g_k@f$
 *   while no pair is stored). A pair is stored only when it meets the
 *   curvature condition @f$s^T y > 2^{-52} \|s\|_2 \|y\|_2@f$; otherwise it
 *   is skipped and counted in OptimizeReport::skipped_updates. A
 *   @f$d_k@f$ with @f$g_k^T d_k \ge 0@f$ empties the memory, is replaced by
 *   @f$-g_k@f$ and is counted as a restart.
 * The first trial step length is @f$1 / \|d_k\|_\infty@f$ for the first
 * iteration and after a restart; afterwards @f$\alpha_{k-1} g_{k-1}^T
 * d_{k-1} / g_k^T d_k@f$ (Nocedal and Wright, eq. 3.60) for gradient descent
 * and conjugate gradients and 1 for L-BFGS; each is limited to
 * @f$2^{500}@f$.
 *
 * **Outcomes.** kConverged; kIterationLimit after
 * OptimizeCriteria::max_iterations accepted steps; kLineSearchFailure;
 * kUnboundedBelow; kNotFinite for @f$x_0@f$ or its value or gradient;
 * kCallbackFailure. OptimizeReport::iterations counts the accepted steps
 * and OptimizeReport::objective_evaluations every call of the objective.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_OPTIMIZE_UNCONSTRAINED_H_
#define IMCE_KERNELS_OPTIMIZE_UNCONSTRAINED_H_

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/kernels/optimize/optimize.h"

namespace imce {

/**
 * @brief The direction of MinimizeUnconstrained() (see the file).
 * @ingroup imce_kernels
 */
enum class UnconstrainedMethod : std::uint8_t {
  /// Steepest descent.
  kGradientDescent,
  /// Polak-Ribiere+ nonlinear conjugate gradients.
  kConjugateGradient,
  /// Limited-memory BFGS.
  kLbfgs,
};

/**
 * @brief The options of MinimizeUnconstrained().
 * @ingroup imce_kernels
 */
struct UnconstrainedOptions {
  /// The method.
  UnconstrainedMethod method = UnconstrainedMethod::kLbfgs;
  /// The stopping rules.
  OptimizeCriteria criteria;
  /// The line search.
  LineSearchOptions line_search;
  /// The number of L-BFGS pairs kept, in @f$[1, 1000]@f$.
  std::int64_t memory = 10;
};

namespace internal_optimize_unconstrained {

/// @brief The relative curvature floor of a stored L-BFGS pair.
inline constexpr double kCurvatureFloor = 0x1p-52;

/**
 * @brief The pairs of L-BFGS, kept in a ring.
 * @ingroup imce_kernels
 */
struct LbfgsMemory {
  Array<double, 2> s;            ///< The @f$s_i@f$, one per column.
  Array<double, 2> y;            ///< The @f$y_i@f$, one per column.
  Array<double, 1> rho;          ///< @f$1 / y_i^T s_i@f$.
  Array<double, 1> coefficient;  ///< The @f$\alpha_i@f$ of the first loop.
  std::int64_t capacity = 0;     ///< The number of columns.
  std::int64_t count = 0;        ///< The pairs stored.
  std::int64_t newest = -1;      ///< The column of the newest pair.
};

/**
 * @brief Allocates the L-BFGS memory.
 * @param[in] n The size of the problem.
 * @param[in] m The number of pairs.
 * @param[out] memory The memory, empty.
 * @return OK or the allocation failure.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status AllocateLbfgs(extent_t n, std::int64_t m,
                                          LbfgsMemory& memory) noexcept {
  const auto columns = static_cast<extent_t>(m);
  Result<Array<double, 2>> s = internal_optimize::HostMatrix(n, columns);
  if (!s.ok()) {
    return s.status();
  }
  Result<Array<double, 2>> y = internal_optimize::HostMatrix(n, columns);
  if (!y.ok()) {
    return y.status();
  }
  Status status = internal_optimize::AllocateVectors(columns, memory.rho,
                                                     memory.coefficient);
  if (!status.ok()) {
    return status;
  }
  memory.s = std::move(s).value();
  memory.y = std::move(y).value();
  memory.capacity = m;
  memory.count = 0;
  memory.newest = -1;
  return Status::Ok();
}

/**
 * @brief Offers a pair to the memory: stores it in place of the oldest
 *   when @f$s^T y > 2^{-52} \|s\|_2 \|y\|_2@f$.
 * @param[in,out] memory The memory.
 * @param[in] s @f$s@f$.
 * @param[in] y @f$y@f$.
 * @return Whether the pair was stored (`false`: skipped).
 * @ingroup imce_kernels
 */
[[nodiscard]] inline bool PushPair(LbfgsMemory& memory,
                                   const ArrayView<double, 1>& s,
                                   const ArrayView<double, 1>& y) noexcept {
  const double sy = internal_optimize::InnerProduct(s, y);
  const double floor = kCurvatureFloor * internal_optimize::Norm2(s) *
                       internal_optimize::Norm2(y);
  if (!(sy > floor) || !std::isfinite(sy)) {
    return false;
  }
  memory.newest = (memory.newest + 1) % memory.capacity;
  const auto column = static_cast<index_t>(memory.newest);
  const ArrayView<double, 2> sm = memory.s.view();
  const ArrayView<double, 2> ym = memory.y.view();
  for (index_t i = 0; i < s.size(); ++i) {
    sm(i, column) = s(i);
    ym(i, column) = y(i);
  }
  memory.rho.view()(column) = 1.0 / sy;
  memory.count = std::min(memory.count + 1, memory.capacity);
  return true;
}

/**
 * @brief The inner product of column `column` of a matrix with a vector.
 * @param[in] m The matrix.
 * @param[in] column The column.
 * @param[in] v The vector.
 * @return The product, summed in index order.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline double ColumnDot(const ArrayView<double, 2>& m,
                                      index_t column,
                                      const ArrayView<double, 1>& v) noexcept {
  double sum = 0.0;
  for (index_t i = 0; i < v.size(); ++i) {
    sum += m(i, column) * v(i);
  }
  return sum;
}

/**
 * @brief The two-loop recursion: @f$d = -H g@f$ for the stored pairs
 *   (@f$d = -g@f$ for none).
 * @param[in] memory The memory.
 * @param[in] g The gradient.
 * @param[out] d The direction, distinct from `g`.
 * @ingroup imce_kernels
 */
inline void LbfgsDirection(const LbfgsMemory& memory,
                           const ArrayView<double, 1>& g,
                           const ArrayView<double, 1>& d) noexcept {
  const index_t n = g.size();
  for (index_t i = 0; i < n; ++i) {
    d(i) = g(i);
  }
  if (memory.count == 0) {
    for (index_t i = 0; i < n; ++i) {
      d(i) = -d(i);
    }
    return;
  }
  const ArrayView<double, 2> s = memory.s.view();
  const ArrayView<double, 2> y = memory.y.view();
  const ArrayView<double, 1> rho = memory.rho.view();
  const ArrayView<double, 1> a = memory.coefficient.view();
  const std::int64_t m = memory.capacity;
  for (std::int64_t j = 0; j < memory.count; ++j) {
    const auto c = static_cast<index_t>((memory.newest - j + m) % m);
    a(c) = rho(c) * ColumnDot(s, c, d);
    for (index_t i = 0; i < n; ++i) {
      d(i) -= a(c) * y(i, c);
    }
  }
  const auto newest = static_cast<index_t>(memory.newest);
  double yy = 0.0;
  for (index_t i = 0; i < n; ++i) {
    yy += y(i, newest) * y(i, newest);
  }
  // gamma = s^T y / y^T y of the newest pair.
  const double gamma = 1.0 / (rho(newest) * yy);
  for (index_t i = 0; i < n; ++i) {
    d(i) *= gamma;
  }
  for (std::int64_t j = memory.count - 1; j >= 0; --j) {
    const auto c = static_cast<index_t>((memory.newest - j + m) % m);
    const double b = rho(c) * ColumnDot(y, c, d);
    for (index_t i = 0; i < n; ++i) {
      d(i) += s(i, c) * (a(c) - b);
    }
  }
  for (index_t i = 0; i < n; ++i) {
    d(i) = -d(i);
  }
}

/**
 * @brief The scratch memory of MinimizeUnconstrained().
 * @ingroup imce_kernels
 */
struct UnconstrainedScratch {
  Array<double, 1> g;        ///< @f$\nabla f(x_k)@f$.
  Array<double, 1> trial;    ///< The trial point.
  Array<double, 1> g_trial;  ///< Its gradient.
  Array<double, 1> d;        ///< The direction.
  Array<double, 1> g_old;    ///< @f$\nabla f(x_{k-1})@f$.
  Array<double, 1> s;        ///< @f$s_{k-1}@f$.
  Array<double, 1> y;        ///< @f$y_{k-1}@f$.
  LbfgsMemory lbfgs;         ///< The L-BFGS pairs.
};

/**
 * @brief The checks of the options of MinimizeUnconstrained().
 * @param[in] options The options.
 * @return OK, or ErrorCode::kInvalidArgument for a method outside its
 *   enumerators, a memory outside @f$[1, 1000]@f$, or the refusals of the
 *   criteria and the line search.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status CheckOptions(
    const UnconstrainedOptions& options) noexcept {
  if (options.method != UnconstrainedMethod::kGradientDescent &&
      options.method != UnconstrainedMethod::kConjugateGradient &&
      options.method != UnconstrainedMethod::kLbfgs) {
    return Status(ErrorCode::kInvalidArgument,
                  "an UnconstrainedMethod outside its enumerators");
  }
  if (options.memory < 1 || options.memory > internal_optimize::kMaxTrials) {
    return Status(ErrorCode::kInvalidArgument, "memory must lie in [1, 1000]");
  }
  if (Status s = internal_optimize::CheckCriteria(options.criteria); !s.ok()) {
    return s;
  }
  return internal_optimize::CheckLineSearch(options.line_search);
}

/**
 * @brief Allocates the scratch memory.
 * @param[in] n The size.
 * @param[in] options The options.
 * @param[out] scratch The memory.
 * @return OK or the allocation failure.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status AllocateUnconstrained(
    extent_t n, const UnconstrainedOptions& options,
    UnconstrainedScratch& scratch) noexcept {
  Status status = internal_optimize::AllocateVectors(
      n, scratch.g, scratch.trial, scratch.g_trial, scratch.d, scratch.g_old,
      scratch.s, scratch.y);
  if (status.ok() && options.method == UnconstrainedMethod::kLbfgs) {
    status = AllocateLbfgs(n, options.memory, scratch.lbfgs);
  }
  return status;
}

/**
 * @brief Forms @f$d_k@f$ and the first trial step length.
 * @param[in] options The options.
 * @param[in] k The iteration number.
 * @param[in] previous @f$\alpha_{k-1} g_{k-1}^T d_{k-1}@f$ (unused for
 *   @f$k = 0@f$).
 * @param[in,out] scratch The scratch (reads g, g_old and the previous d;
 *   writes d).
 * @param[in,out] report Counts restarts.
 * @return The first trial step length.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline double Direction(const UnconstrainedOptions& options,
                                      std::int64_t k, double previous,
                                      UnconstrainedScratch& scratch,
                                      OptimizeReport& report) noexcept {
  const ArrayView<double, 1> g = scratch.g.view();
  const ArrayView<double, 1> d = scratch.d.view();
  const index_t n = g.size();
  bool fresh = k == 0;
  if (options.method == UnconstrainedMethod::kLbfgs) {
    LbfgsDirection(scratch.lbfgs, g, d);
  } else if (options.method == UnconstrainedMethod::kConjugateGradient &&
             k > 0) {
    const ArrayView<double, 1> g_old = scratch.g_old.view();
    double numerator = 0.0;
    for (index_t i = 0; i < n; ++i) {
      numerator += g(i) * (g(i) - g_old(i));
    }
    const double beta = std::max(
        0.0, numerator / internal_optimize::InnerProduct(g_old, g_old));
    for (index_t i = 0; i < n; ++i) {
      d(i) = -g(i) + (beta * d(i));
    }
  } else {
    for (index_t i = 0; i < n; ++i) {
      d(i) = -g(i);
    }
  }
  const double slope = internal_optimize::InnerProduct(g, d);
  if (!(slope < 0.0) || !internal_optimize::AllFinite(d)) {
    for (index_t i = 0; i < n; ++i) {
      d(i) = -g(i);
    }
    scratch.lbfgs.count = 0;
    scratch.lbfgs.newest = -1;
    ++report.restarts;
    fresh = true;
  }
  double alpha = 1.0;
  if (fresh || (options.method == UnconstrainedMethod::kLbfgs &&
                scratch.lbfgs.count == 0)) {
    alpha = 1.0 / internal_optimize::MaxNorm(d);
  } else if (options.method != UnconstrainedMethod::kLbfgs) {
    alpha = previous / internal_optimize::InnerProduct(g, d);
    if (!(alpha > 0.0) || !std::isfinite(alpha)) {
      alpha = 1.0 / internal_optimize::MaxNorm(d);
    }
  }
  return std::min(alpha, internal_optimize::kDomainHigh);
}

/**
 * @brief After an accepted step: forms @f$s_k@f$ and @f$y_k@f$ and offers
 *   the pair to the L-BFGS memory.
 * @param[in] x_old @f$x_k@f$ (the trial buffer before acceptance is not
 *   used).
 * @param[in] x @f$x_{k+1}@f$.
 * @param[in,out] scratch The scratch.
 * @param[in,out] report Counts skipped pairs.
 * @ingroup imce_kernels
 */
inline void UpdatePairs(const ArrayView<double, 1>& x_old,
                        const ArrayView<double, 1>& x,
                        UnconstrainedScratch& scratch,
                        OptimizeReport& report) noexcept {
  const ArrayView<double, 1> s = scratch.s.view();
  const ArrayView<double, 1> y = scratch.y.view();
  const ArrayView<double, 1> g = scratch.g.view();
  const ArrayView<double, 1> g_old = scratch.g_old.view();
  for (index_t i = 0; i < x.size(); ++i) {
    s(i) = x(i) - x_old(i);
    y(i) = g(i) - g_old(i);
  }
  if (!PushPair(scratch.lbfgs, s, y)) {
    ++report.skipped_updates;
  }
}

/**
 * @brief The iteration of MinimizeUnconstrained() after the checks and the
 *   allocation.
 * @tparam Objective An OptimizeObjective.
 * @param[in] objective The objective.
 * @param[in,out] x The iterate.
 * @param[in] options The options.
 * @param[in,out] scratch The scratch.
 * @param[in,out] report The report.
 * @return As MinimizeUnconstrained().
 * @ingroup imce_kernels
 */
template <typename Objective>
[[nodiscard]] Status Iterate(Objective& objective,
                             const ArrayView<double, 1>& x,
                             const UnconstrainedOptions& options,
                             UnconstrainedScratch& scratch,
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
  const ArrayView<double, 1> x_old = scratch.s.view();
  double previous = 0.0;
  for (std::int64_t k = 0;; ++k) {
    if (internal_optimize::Finished(options.criteria, k, report, status)) {
      return status;
    }
    const double alpha0 = Direction(options, k, previous, scratch, report);
    const ArrayView<double, 1> d = scratch.d.view();
    double alpha = 0.0;
    status = internal_optimize::StrongWolfeSearch(
        objective, points, d, alpha0, options.line_search, options.criteria,
        alpha, report);
    if (!status.ok()) {
      return status;
    }
    previous = alpha * internal_optimize::InnerProduct(points.g, d);
    internal_optimize::CopyVector(points.g, scratch.g_old.view());
    internal_optimize::CopyVector(x, x_old);
    internal_optimize::AcceptTrial(points, report);
    if (options.method == UnconstrainedMethod::kLbfgs) {
      // s is formed in place: x_old lives in scratch.s.
      UpdatePairs(x_old, x, scratch, report);
    }
  }
}

}  // namespace internal_optimize_unconstrained

/**
 * @brief Minimises a smooth @f$f@f$ without constraints by gradient
 *   descent, Polak-Ribiere+ conjugate gradients or L-BFGS with a strong
 *   Wolfe line search (see the file).
 * @tparam Objective An OptimizeObjective.
 * @param[in] objective @f$f@f$ and @f$\nabla f@f$.
 * @param[in,out] x @f$x_0@f$ on entry, host memory, at least one element;
 *   on return the last accepted iterate (optimize.h).
 * @param[in] options The options, copied on entry.
 * @param[out] report What the minimisation did; written once the checks
 *   pass.
 * @return OK on kConverged; ErrorCode::kNumerical for the numerical
 *   outcomes of the file; the failed Status of the objective or of an
 *   allocation. Refused before any callback, with `x` and `report`
 *   unchanged: ErrorCode::kInvalidArgument for options outside their
 *   ranges (CheckOptions()) or `x` over the report;
 *   ErrorCode::kMemoryAccess for `x` outside host memory;
 *   ErrorCode::kShape for an empty `x`.
 * @ingroup imce_kernels
 */
template <OptimizeObjective Objective>
[[nodiscard]] Status MinimizeUnconstrained(Objective&& objective,
                                           const ArrayView<double, 1>& x,
                                           const UnconstrainedOptions& options,
                                           OptimizeReport& report) noexcept {
  // A copy: x or the report may lie over the options.
  const UnconstrainedOptions settings = options;
  if (Status s = internal_optimize_unconstrained::CheckOptions(settings);
      !s.ok()) {
    return s;
  }
  if (Status s = internal_optimize::CheckIterate(x, report); !s.ok()) {
    return s;
  }
  report = OptimizeReport();
  internal_optimize_unconstrained::UnconstrainedScratch scratch;
  Status status = internal_optimize_unconstrained::AllocateUnconstrained(
      x.size(), settings, scratch);
  if (!status.ok()) {
    return internal_optimize::CallbackFailure(status, report);
  }
  return internal_optimize_unconstrained::Iterate(objective, x, settings,
                                                  scratch, report);
}

}  // namespace imce

#endif  // IMCE_KERNELS_OPTIMIZE_UNCONSTRAINED_H_
