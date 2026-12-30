// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Derivative-free minimisation by the Nelder-Mead simplex method
 *   (MinimizeNelderMead()).
 *
 * **Simplex.** The initial simplex has the vertices @f$v_0 = x_0@f$ and
 * @f$v_{i+1} = x_0 + h_i e_i@f$ with @f$h_i = \delta\, x_{0,i}@f$
 * (NelderMeadOptions::relative_step) when @f$x_{0,i} \ne 0@f$ and
 * @f$h_i = \delta_0@f$ (NelderMeadOptions::zero_step) otherwise, the
 * construction of MATLAB's `fminsearch`. A value that is not finite counts
 * as @f$+\infty@f$ in every comparison; a value at @f$x_0@f$ that is not
 * finite (or an @f$x_0@f$ with an element that is not finite) ends the
 * minimisation with OptimizeOutcome::kNotFinite and `x` unchanged.
 *
 * **Iteration** (Lagarias, Reeds, Wright and Wright, SIAM J. Optim. 9
 * (1998) 112-147, with reflection 1, expansion 2, contraction 1/2 and
 * shrink 1/2). The vertices are kept ordered by value, @f$f_0 \le f_1 \le
 * \dots \le f_n@f$, by a stable insertion sort (a vertex entering the
 * simplex is placed after the vertices of equal value; the vertices kept
 * by a shrink keep their order). With the centroid @f$\bar x@f$ of
 * @f$v_0, \dots, v_{n-1}@f$ and @f$x_r = 2 \bar x - v_n@f$:
 * - @f$f_0 \le f_r < f_{n-1}@f$: @f$v_n \leftarrow x_r@f$ (reflection);
 * - @f$f_r < f_0@f$: @f$x_e = 3 \bar x - 2 v_n@f$, and @f$v_n \leftarrow
 *   x_e@f$ when @f$f_e < f_r@f$, else @f$x_r@f$ (expansion);
 * - @f$f_{n-1} \le f_r < f_n@f$: @f$x_c = (3 \bar x - v_n) / 2@f$
 *   (outside contraction), accepted when @f$f_c \le f_r@f$;
 * - @f$f_r \ge f_n@f$: @f$x_{cc} = (\bar x + v_n) / 2@f$ (inside
 *   contraction), accepted when @f$f_{cc} < f_n@f$;
 * - a contraction that is not accepted shrinks the simplex towards
 *   @f$v_0@f$: @f$v_i \leftarrow (v_0 + v_i) / 2@f$, @f$i \ge 1@f$, each
 *   evaluated, counted in OptimizeReport::shrinks.
 * Each of these is one iteration (OptimizeReport::iterations).
 *
 * **Termination.** The minimisation ends with OptimizeOutcome::kConverged
 * (Status ok) when the ordered simplex has @f$\max_{i \ge 1} \|v_i -
 * v_0\|_\infty \le \tau_x@f$ (NelderMeadOptions::point_tolerance) and
 * @f$\max_{i \ge 1} |f_i - f_0| \le \tau_f@f$
 * (NelderMeadOptions::value_tolerance), judged before each iteration. This
 * is the simplex criterion of `fminsearch`; it does not prove
 * stationarity, and Nelder-Mead can converge to a non-stationary point
 * (McKinnon, SIAM J. Optim. 9 (1998) 148-158). Otherwise it ends with
 * kIterationLimit after NelderMeadOptions::max_iterations iterations,
 * kUnboundedBelow for a finite value below
 * NelderMeadOptions::objective_lower_limit, or kCallbackFailure. On every
 * outcome but kNotFinite `x` holds @f$v_0@f$, the best vertex of the last
 * complete simplex, OptimizeReport::objective its value and
 * OptimizeReport::optimality @f$\max_{i \ge 1} \|v_i - v_0\|_\infty@f$
 * (OptimizeReport::threshold is @f$\tau_x@f$).
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_OPTIMIZE_NELDER_MEAD_H_
#define IMCE_KERNELS_OPTIMIZE_NELDER_MEAD_H_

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
#include "imce/kernels/optimize/optimize.h"

namespace imce {

/**
 * @brief The options of MinimizeNelderMead().
 * @ingroup imce_kernels
 */
struct NelderMeadOptions {
  /// @f$\delta@f$, the relative initial edge, non-zero, in the domain.
  double relative_step = 0.05;
  /// @f$\delta_0@f$, the edge for a zero coordinate, non-zero, in the
  /// domain.
  double zero_step = 0.00025;
  /// @f$\tau_x \ge 0@f$.
  double point_tolerance = 1e-8;
  /// @f$\tau_f \ge 0@f$.
  double value_tolerance = 1e-8;
  /// The largest number of iterations, @f$\ge 0@f$.
  std::int64_t max_iterations = 10000;
  /// A value below this ends the minimisation as unbounded below.
  double objective_lower_limit = -0x1p500;
};

namespace internal_optimize_nelder_mead {

/**
 * @brief The scratch memory of MinimizeNelderMead().
 * @ingroup imce_kernels
 */
struct Simplex {
  Array<double, 2> v;         ///< The vertices, one per column, ordered.
  Array<double, 1> f;         ///< Their values (@f$+\infty@f$ if not finite).
  Array<double, 1> centroid;  ///< @f$\bar x@f$.
  Array<double, 1> point;     ///< A trial point.
  Array<double, 1> best;      ///< The best trial point of an iteration.
};

/**
 * @brief The checks of the options.
 * @param[in] options The options.
 * @return OK, or ErrorCode::kInvalidArgument for a step that is zero or
 *   outside the domain, a tolerance negative or outside the domain, a
 *   negative iteration limit or a lower limit outside the domain.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status CheckOptions(
    const NelderMeadOptions& options) noexcept {
  if (!internal_optimize::InDomain(options.relative_step) ||
      options.relative_step == 0.0 ||
      !internal_optimize::InDomain(options.zero_step) ||
      options.zero_step == 0.0) {
    return Status(ErrorCode::kInvalidArgument,
                  "the initial steps must be non-zero, of magnitude in "
                  "[2^-500, 2^500]");
  }
  if (!internal_optimize::IsTolerance(options.point_tolerance) ||
      !internal_optimize::IsTolerance(options.value_tolerance)) {
    return Status(ErrorCode::kInvalidArgument,
                  "a tolerance must be zero or positive of magnitude in "
                  "[2^-500, 2^500]");
  }
  if (options.max_iterations < 0) {
    return Status(ErrorCode::kInvalidArgument,
                  "max_iterations must not be negative");
  }
  if (!internal_optimize::InDomain(options.objective_lower_limit)) {
    return Status(ErrorCode::kInvalidArgument,
                  "objective_lower_limit must be zero or of magnitude in "
                  "[2^-500, 2^500]");
  }
  return Status::Ok();
}

/**
 * @brief Allocates the simplex.
 * @param[in] n The size.
 * @param[out] simplex The memory.
 * @return OK or the allocation failure.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status AllocateSimplex(extent_t n,
                                            Simplex& simplex) noexcept {
  Result<Array<double, 2>> v = internal_optimize::HostMatrix(n, n + 1);
  if (!v.ok()) {
    return v.status();
  }
  Status status = internal_optimize::AllocateVectors(n + 1, simplex.f);
  if (status.ok()) {
    status = internal_optimize::AllocateVectors(n, simplex.centroid,
                                                simplex.point, simplex.best);
  }
  if (status.ok()) {
    simplex.v = std::move(v).value();
  }
  return status;
}

/**
 * @brief Calls the function at `point`, counts the call and maps a value
 *   that is not finite to @f$+\infty@f$.
 * @tparam Function An OptimizeValue.
 * @param[in] function The function.
 * @param[in] point The point.
 * @param[in] options The options (lower limit).
 * @param[out] value The value.
 * @param[in,out] report The report.
 * @return OK, kUnboundedBelow or the callback's failure.
 * @ingroup imce_kernels
 */
template <typename Function>
[[nodiscard]] Status Value(Function& function,
                           const ArrayView<double, 1>& point,
                           const NelderMeadOptions& options, double& value,
                           OptimizeReport& report) noexcept {
  ++report.objective_evaluations;
  Status status = function(point, value);
  if (!status.ok()) {
    return internal_optimize::CallbackFailure(status, report);
  }
  if (!std::isfinite(value)) {
    value = std::numeric_limits<double>::infinity();
  } else if (value < options.objective_lower_limit) {
    return internal_optimize::Fail(OptimizeOutcome::kUnboundedBelow, report);
  }
  return Status::Ok();
}

/**
 * @brief Moves the vertex in column `from` down to its place in the
 *   ordered simplex, after the vertices of equal value.
 * @param[in,out] simplex The simplex, ordered except for column `from`.
 * @param[in] from The column.
 * @ingroup imce_kernels
 */
inline void Sift(Simplex& simplex, index_t from) noexcept {
  const ArrayView<double, 2> v = simplex.v.view();
  const ArrayView<double, 1> f = simplex.f.view();
  for (index_t j = from; j > 0 && f(j) < f(j - 1); --j) {
    std::swap(f(j), f(j - 1));
    for (index_t i = 0; i < v.extent(0); ++i) {
      std::swap(v(i, j), v(i, j - 1));
    }
  }
}

/**
 * @brief Replaces the worst vertex by a point and re-orders.
 * @param[in,out] simplex The simplex.
 * @param[in] point The new vertex.
 * @param[in] value Its value.
 * @ingroup imce_kernels
 */
inline void ReplaceWorst(Simplex& simplex, const ArrayView<double, 1>& point,
                         double value) noexcept {
  const ArrayView<double, 2> v = simplex.v.view();
  const index_t n = v.extent(0);
  for (index_t i = 0; i < n; ++i) {
    v(i, n) = point(i);
  }
  simplex.f.view()(n) = value;
  Sift(simplex, n);
}

/**
 * @brief Writes @f$\bar x + t (\bar x - v_n)@f$ into `out`.
 * @param[in] simplex The simplex (its centroid is current).
 * @param[in] t The coefficient.
 * @param[out] out The point.
 * @ingroup imce_kernels
 */
inline void Along(const Simplex& simplex, double t,
                  const ArrayView<double, 1>& out) noexcept {
  const ArrayView<double, 2> v = simplex.v.view();
  const ArrayView<double, 1> c = simplex.centroid.view();
  const index_t n = v.extent(0);
  for (index_t i = 0; i < n; ++i) {
    out(i) = c(i) + (t * (c(i) - v(i, n)));
  }
}

/**
 * @brief Shrinks the simplex towards @f$v_0@f$ and re-orders it.
 * @tparam Function An OptimizeValue.
 * @param[in] function The function.
 * @param[in] options The options.
 * @param[in,out] simplex The simplex.
 * @param[in,out] report The report.
 * @return OK, or the failure.
 * @ingroup imce_kernels
 */
template <typename Function>
[[nodiscard]] Status Shrink(Function& function,
                            const NelderMeadOptions& options, Simplex& simplex,
                            OptimizeReport& report) noexcept {
  const ArrayView<double, 2> v = simplex.v.view();
  const ArrayView<double, 1> f = simplex.f.view();
  const ArrayView<double, 1> point = simplex.point.view();
  const index_t n = v.extent(0);
  ++report.shrinks;
  for (index_t j = 1; j <= n; ++j) {
    for (index_t i = 0; i < n; ++i) {
      v(i, j) = v(i, 0) + ((v(i, j) - v(i, 0)) / 2.0);
      point(i) = v(i, j);
    }
    Status status = Value(function, point, options, f(j), report);
    if (!status.ok()) {
      return status;
    }
  }
  for (index_t j = 1; j <= n; ++j) {
    Sift(simplex, j);
  }
  return Status::Ok();
}

/**
 * @brief One iteration of the method on the ordered simplex.
 * @tparam Function An OptimizeValue.
 * @param[in] function The function.
 * @param[in] options The options.
 * @param[in,out] simplex The simplex.
 * @param[in,out] report The report.
 * @return OK, or the failure.
 * @ingroup imce_kernels
 */
template <typename Function>
[[nodiscard]] Status Step(Function& function, const NelderMeadOptions& options,
                          Simplex& simplex, OptimizeReport& report) noexcept {
  const ArrayView<double, 2> v = simplex.v.view();
  const ArrayView<double, 1> f = simplex.f.view();
  const ArrayView<double, 1> c = simplex.centroid.view();
  const ArrayView<double, 1> point = simplex.point.view();
  const ArrayView<double, 1> best = simplex.best.view();
  const index_t n = v.extent(0);
  for (index_t i = 0; i < n; ++i) {
    double sum = 0.0;
    for (index_t j = 0; j < n; ++j) {
      sum += v(i, j);
    }
    c(i) = sum / static_cast<double>(n);
  }
  double fr = 0.0;
  Along(simplex, 1.0, best);
  Status status = Value(function, best, options, fr, report);
  if (!status.ok()) {
    return status;
  }
  if (fr < f(0)) {
    double fe = 0.0;
    Along(simplex, 2.0, point);
    status = Value(function, point, options, fe, report);
    if (!status.ok()) {
      return status;
    }
    if (fe < fr) {
      ReplaceWorst(simplex, point, fe);
    } else {
      ReplaceWorst(simplex, best, fr);
    }
    return Status::Ok();
  }
  if (fr < f(n - 1)) {
    ReplaceWorst(simplex, best, fr);
    return Status::Ok();
  }
  const bool outside = fr < f(n);
  double fc = 0.0;
  Along(simplex, outside ? 0.5 : -0.5, point);
  status = Value(function, point, options, fc, report);
  if (!status.ok()) {
    return status;
  }
  if (outside ? fc <= fr : fc < f(n)) {
    ReplaceWorst(simplex, point, fc);
    return Status::Ok();
  }
  return Shrink(function, options, simplex, report);
}

/**
 * @brief The size of the ordered simplex, @f$\max_{i \ge 1} \|v_i -
 *   v_0\|_\infty@f$, and the spread @f$\max_{i \ge 1} |f_i - f_0|@f$.
 * @param[in] simplex The simplex.
 * @param[out] spread The spread of the values.
 * @return The size.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline double Size(const Simplex& simplex,
                                 double& spread) noexcept {
  const ArrayView<double, 2> v = simplex.v.view();
  const ArrayView<double, 1> f = simplex.f.view();
  double size = 0.0;
  spread = 0.0;
  for (index_t j = 1; j < v.extent(1); ++j) {
    for (index_t i = 0; i < v.extent(0); ++i) {
      size = std::max(size, std::fabs(v(i, j) - v(i, 0)));
    }
    spread = std::max(spread, std::fabs(f(j) - f(0)));
  }
  return size;
}

/**
 * @brief Builds and evaluates the initial simplex.
 * @tparam Function An OptimizeValue.
 * @param[in] function The function.
 * @param[in] x @f$x_0@f$.
 * @param[in] options The options.
 * @param[in,out] simplex The simplex.
 * @param[in,out] report The report.
 * @return OK, or the failure.
 * @ingroup imce_kernels
 */
template <typename Function>
[[nodiscard]] Status Begin(Function& function, const ArrayView<double, 1>& x,
                           const NelderMeadOptions& options, Simplex& simplex,
                           OptimizeReport& report) noexcept {
  if (!internal_optimize::AllFinite(x)) {
    return internal_optimize::Fail(OptimizeOutcome::kNotFinite, report);
  }
  const ArrayView<double, 2> v = simplex.v.view();
  const ArrayView<double, 1> f = simplex.f.view();
  const ArrayView<double, 1> point = simplex.point.view();
  const index_t n = x.size();
  for (index_t j = 0; j <= n; ++j) {
    for (index_t i = 0; i < n; ++i) {
      const double step =
          x(i) != 0.0 ? options.relative_step * x(i) : options.zero_step;
      v(i, j) = x(i) + (j == i + 1 ? step : 0.0);
      point(i) = v(i, j);
    }
    Status status = Value(function, point, options, f(j), report);
    if (j == 0 && report.outcome == OptimizeOutcome::kUnboundedBelow) {
      report.objective = f(0);
    }
    if (!status.ok()) {
      return status;
    }
    if (j == 0 && std::isinf(f(0))) {
      return internal_optimize::Fail(OptimizeOutcome::kNotFinite, report);
    }
    report.objective = f(0);
  }
  for (index_t j = 1; j <= n; ++j) {
    Sift(simplex, j);
  }
  return Status::Ok();
}

/**
 * @brief Writes the best vertex into `x` and the report.
 * @param[in] simplex The simplex.
 * @param[out] x The iterate.
 * @param[in,out] report The report.
 * @ingroup imce_kernels
 */
inline void Publish(const Simplex& simplex, const ArrayView<double, 1>& x,
                    OptimizeReport& report) noexcept {
  const ArrayView<double, 2> v = simplex.v.view();
  for (index_t i = 0; i < x.size(); ++i) {
    x(i) = v(i, 0);
  }
  double spread = 0.0;
  report.optimality = Size(simplex, spread);
  report.objective = simplex.f.view()(0);
}

/**
 * @brief The iteration of MinimizeNelderMead() after the checks and the
 *   allocation.
 * @tparam Function An OptimizeValue.
 * @param[in] function The function.
 * @param[in,out] x The iterate.
 * @param[in] options The options.
 * @param[in,out] simplex The simplex.
 * @param[in,out] report The report.
 * @return As MinimizeNelderMead().
 * @ingroup imce_kernels
 */
template <typename Function>
[[nodiscard]] Status Iterate(Function& function, const ArrayView<double, 1>& x,
                             const NelderMeadOptions& options, Simplex& simplex,
                             OptimizeReport& report) noexcept {
  report.threshold = options.point_tolerance;
  Status status = Begin(function, x, options, simplex, report);
  if (!status.ok()) {
    if (report.outcome != OptimizeOutcome::kNotFinite) {
      // x keeps x_0, the only vertex judged so far.
      report.optimality = std::numeric_limits<double>::quiet_NaN();
    }
    return status;
  }
  double spread = 0.0;
  report.initial_optimality = Size(simplex, spread);
  for (std::int64_t k = 0;; ++k) {
    Publish(simplex, x, report);
    const double size = Size(simplex, spread);
    if (size <= options.point_tolerance && spread <= options.value_tolerance) {
      report.outcome = OptimizeOutcome::kConverged;
      return Status::Ok();
    }
    if (k >= options.max_iterations) {
      return internal_optimize::Fail(OptimizeOutcome::kIterationLimit, report);
    }
    status = Step(function, options, simplex, report);
    if (!status.ok()) {
      return status;
    }
    ++report.iterations;
  }
}

}  // namespace internal_optimize_nelder_mead

/**
 * @brief Minimises @f$f@f$ without derivatives by the Nelder-Mead method
 *   (see the file).
 * @tparam Function An OptimizeValue.
 * @param[in] function @f$f@f$.
 * @param[in,out] x @f$x_0@f$ on entry, host memory, at least one element;
 *   on return the best vertex (see the file).
 * @param[in] options The options, copied on entry.
 * @param[out] report What the minimisation did; written once the checks
 *   pass.
 * @return OK on kConverged; ErrorCode::kNumerical for kIterationLimit,
 *   kUnboundedBelow and kNotFinite; the failed Status of the function or
 *   an allocation. Refused before any call, with `x` and `report`
 *   unchanged: ErrorCode::kInvalidArgument for options outside their
 *   ranges (CheckOptions()) or `x` over the report;
 *   ErrorCode::kMemoryAccess for `x` outside host memory;
 *   ErrorCode::kShape for an empty `x`.
 * @ingroup imce_kernels
 */
template <OptimizeValue Function>
[[nodiscard]] Status MinimizeNelderMead(Function&& function,
                                        const ArrayView<double, 1>& x,
                                        const NelderMeadOptions& options,
                                        OptimizeReport& report) noexcept {
  // A copy: x or the report may lie over the options.
  const NelderMeadOptions settings = options;
  if (Status s = internal_optimize_nelder_mead::CheckOptions(settings);
      !s.ok()) {
    return s;
  }
  if (Status s = internal_optimize::CheckIterate(x, report); !s.ok()) {
    return s;
  }
  report = OptimizeReport();
  internal_optimize_nelder_mead::Simplex simplex;
  Status status =
      internal_optimize_nelder_mead::AllocateSimplex(x.size(), simplex);
  if (!status.ok()) {
    return internal_optimize::CallbackFailure(status, report);
  }
  return internal_optimize_nelder_mead::Iterate(function, x, settings, simplex,
                                                report);
}

}  // namespace imce

#endif  // IMCE_KERNELS_OPTIMIZE_NELDER_MEAD_H_
