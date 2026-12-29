// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Scalar bracketing root finders: bisection, the Illinois variant of
 *   regula falsi and Brent's method, for a continuous @f$f : [a, b] \to
 *   \mathbb{R}@f$ with @f$f(a) f(b) \le 0@f$: SolveBracketed().
 *
 * **Bracket.** Every method keeps two points @f$u < w@f$ (initially
 * @f$a@f$ and @f$b@f$) whose values have opposite signs, and replaces one
 * of them by a new point strictly inside @f$(u, w)@f$, so the bracket
 * always contains a sign change of @f$f@f$ (a root when @f$f@f$ is
 * continuous). The *best* point @f$x@f$ is the end with the smaller
 * @f$|f|@f$ (Brent's method: its current iterate @f$b@f$, by construction
 * such an end).
 * - BracketMethod::kBisection: the midpoint @f$u + (w - u)/2@f$.
 * - BracketMethod::kIllinois: the secant point of @f$(u, \hat f_u)@f$ and
 *   @f$(w, \hat f_w)@f$, where @f$\hat f@f$ is @f$f@f$ with the value at an
 *   end that was kept in two consecutive steps halved each further time
 *   (Dowell and Jarratt, 1971); the midpoint when rounding puts the secant
 *   point outside @f$(u, w)@f$.
 * - BracketMethod::kBrent: Brent's zeroin (Brent, 1973, chapter 4):
 *   inverse quadratic interpolation or the secant step when it is
 *   accepted by Brent's tests, bisection otherwise, and a step of at
 *   least @f$\delta = \max(\tau_a, \tau_r |x|, 2^{-51}|x|) / 2@f$ (at
 *   least the smallest subnormal).
 *
 * **Criteria** (BracketOptions), tested on each new bracket before any
 * further evaluation:
 * - BracketOutcome::kConvergedResidual: @f$|f(x)| \le \tau_f@f$ (an exact
 *   zero included, also at @f$a@f$ or @f$b@f$);
 * - BracketOutcome::kConvergedInterval: @f$w - u \le \max(\tau_a, \tau_r
 *   |x|, 2^{-51} |x|)@f$, or no double lies strictly between @f$u@f$ and
 *   @f$w@f$ (the bracket cannot shrink), with the absolute and relative
 *   tolerances @f$\tau_a@f$ and @f$\tau_r@f$; the @f$2^{-51}|x|@f$ term (two
 *   units in the last place) lets the default tolerances of 0 end at full
 *   precision.
 * The root returned is @f$x@f$.
 *
 * **Failures** (ErrorCode::kNumerical): BracketOutcome::kNotBracketed when
 * @f$f(a)@f$ and @f$f(b)@f$ are both non-zero of the same sign (checked
 * after the residual criterion at @f$a@f$ and @f$b@f$); kNotFinite when a
 * value of @f$f@f$ is not finite; kIterationLimit after
 * BracketOptions::max_iterations new points. A failed Status of @f$f@f$ is
 * returned unchanged (kCallbackFailure). `root` is written only on
 * success; BracketReport holds the last bracket and its best point.
 *
 * **Work.** BracketReport::evaluations and AlgebraWork::residual_evaluations
 * count the evaluations of @f$f@f$ (two for the ends, one per iteration);
 * the AlgebraWork also gains one nonlinear solve (and one failed solve on
 * failure).
 *
 * **Numeric domain.** @f$a@f$, @f$b@f$ and the tolerances are scalar
 * parameters and are refused outside the domain (finite, zero or of
 * magnitude in @f$[2^{-500}, 2^{500}]@f$).
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_ALGEBRA_BRACKETING_H_
#define IMCE_KERNELS_ALGEBRA_BRACKETING_H_

#include <algorithm>
#include <cmath>
#include <concepts>
#include <cstdint>
#include <limits>

#include "imce/foundation/core/status.h"
#include "imce/kernels/algebra/nonlinear.h"
#include "imce/kernels/algebra/work.h"

namespace imce {

/**
 * @brief A scalar function: called as `f(x, value)`, it writes @f$f(x)@f$
 *   into `value` and returns a Status; a failed Status ends the solve and
 *   is returned by it.
 * @tparam F The function type.
 * @ingroup imce_kernels
 */
template <typename F>
concept ScalarFunction =
    std::invocable<F&, double, double&> &&
    std::same_as<std::invoke_result_t<F&, double, double&>, Status>;

/**
 * @brief The methods of SolveBracketed().
 * @ingroup imce_kernels
 */
enum class BracketMethod : std::uint8_t {
  /// Bisection.
  kBisection,
  /// Regula falsi with the Illinois modification.
  kIllinois,
  /// Brent's method.
  kBrent,
};

/**
 * @brief How SolveBracketed() ended (see the file).
 * @ingroup imce_kernels
 */
enum class BracketOutcome : std::uint8_t {
  /// No solve has written the report.
  kNotRun,
  /// The interval criterion was met.
  kConvergedInterval,
  /// The residual criterion was met.
  kConvergedResidual,
  /// BracketOptions::max_iterations new points were taken.
  kIterationLimit,
  /// @f$f(a)@f$ and @f$f(b)@f$ have the same sign.
  kNotBracketed,
  /// A value of @f$f@f$ is not finite.
  kNotFinite,
  /// The function failed; its Status is returned.
  kCallbackFailure,
};

/**
 * @brief The options of SolveBracketed().
 * @ingroup imce_kernels
 */
struct BracketOptions {
  /// The method.
  BracketMethod method = BracketMethod::kBrent;
  /// @f$\tau_a \ge 0@f$ on the width of the bracket.
  double absolute_tolerance = 0.0;
  /// @f$\tau_r \ge 0@f$ on the width relative to @f$|x|@f$.
  double relative_tolerance = 0.0;
  /// @f$\tau_f \ge 0@f$ on @f$|f(x)|@f$.
  double residual_tolerance = 0.0;
  /// The most new points, @f$\ge 0@f$.
  std::int64_t max_iterations = 2000;
};

/**
 * @brief What SolveBracketed() did; written after its checks.
 * @ingroup imce_kernels
 */
struct BracketReport {
  /// How the solve ended.
  BracketOutcome outcome = BracketOutcome::kNotRun;
  /// New points taken.
  std::int64_t iterations = 0;
  /// Evaluations of @f$f@f$.
  std::int64_t evaluations = 0;
  /// The lower end @f$u@f$ of the last bracket.
  double lower = std::numeric_limits<double>::quiet_NaN();
  /// The upper end @f$w@f$ of the last bracket.
  double upper = std::numeric_limits<double>::quiet_NaN();
  /// The best point @f$x@f$.
  double best = std::numeric_limits<double>::quiet_NaN();
  /// @f$f(x)@f$.
  double residual = std::numeric_limits<double>::quiet_NaN();
};

namespace internal_nonlinear {

/**
 * @brief The interval criterion (see bracketing.h).
 * @param[in] u One end.
 * @param[in] w The other end.
 * @param[in] x The best point.
 * @param[in] options The tolerances.
 * @return Whether the bracket is narrow enough.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline bool NarrowEnough(double u, double w, double x,
                                       const BracketOptions& options) noexcept {
  const double low = std::min(u, w);
  const double high = std::max(u, w);
  if (std::nextafter(low, high) == high || low == high) {
    return true;
  }
  const double width = high - low;
  return width <= std::max({options.absolute_tolerance,
                            options.relative_tolerance * std::fabs(x),
                            0x1p-51 * std::fabs(x)});
}

/**
 * @brief Evaluates @f$f@f$, counting the evaluation.
 * @param[in] f The function.
 * @param[in] x The point.
 * @param[out] value @f$f(x)@f$.
 * @param[in,out] report Gains one evaluation.
 * @param[in,out] work Gains one residual evaluation.
 * @return The Status of `f`.
 * @ingroup imce_kernels
 */
template <typename F>
[[nodiscard]] Status EvaluateScalar(F& f, double x, double& value,
                                    BracketReport& report,
                                    AlgebraWork& work) noexcept {
  ++report.evaluations;
  ++work.residual_evaluations;
  return f(x, value);
}

/**
 * @brief Records the bracket and judges it.
 * @param[in] u One end.
 * @param[in] w The other end.
 * @param[in] x The best point.
 * @param[in] fx @f$f(x)@f$.
 * @param[in] options The tolerances.
 * @param[out] report Receives the bracket.
 * @return kConvergedResidual, kConvergedInterval or kNotRun.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline BracketOutcome JudgeBracket(
    double u, double w, double x, double fx, const BracketOptions& options,
    BracketReport& report) noexcept {
  report.lower = std::min(u, w);
  report.upper = std::max(u, w);
  report.best = x;
  report.residual = fx;
  if (std::fabs(fx) <= options.residual_tolerance) {
    return BracketOutcome::kConvergedResidual;
  }
  if (NarrowEnough(u, w, x, options)) {
    return BracketOutcome::kConvergedInterval;
  }
  return BracketOutcome::kNotRun;
}

/**
 * @brief Ends a bracketing solve with a numerical outcome.
 * @param[in] outcome kIterationLimit or kNotFinite.
 * @param[out] report Receives the outcome.
 * @return ErrorCode::kNumerical with a message naming the outcome.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status BracketFailure(BracketOutcome outcome,
                                           BracketReport& report) noexcept {
  report.outcome = outcome;
  if (outcome == BracketOutcome::kIterationLimit) {
    return Status(ErrorCode::kNumerical,
                  "no criterion was met within max_iterations points");
  }
  return Status(ErrorCode::kNumerical, "a value of f is not finite");
}

/**
 * @brief Brent's method (see bracketing.h) after the ends are evaluated
 *   and bracket a sign change.
 * @param[in] f The function.
 * @param[in] a The lower end.
 * @param[in] fa @f$f(a)@f$, non-zero.
 * @param[in] b The upper end.
 * @param[in] fb @f$f(b)@f$, of the other sign.
 * @param[in] options The method and the criteria.
 * @param[in,out] report What the solve did.
 * @param[in,out] work The work.
 * @return OK on convergence, else the failure.
 * @ingroup imce_kernels
 */
template <typename F>
[[nodiscard]] Status IterateBrent(F& f, double a, double fa, double b,
                                  double fb, const BracketOptions& options,
                                  BracketReport& report,
                                  AlgebraWork& work) noexcept {
  // Brent's zeroin: b is the best point, c the other end of the bracket,
  // a the previous b.
  double c = a;
  double fc = fa;
  double d = b - a;
  double e = d;
  for (;;) {
    if ((fb > 0.0) == (fc > 0.0)) {
      c = a;
      fc = fa;
      d = b - a;
      e = d;
    }
    if (std::fabs(fc) < std::fabs(fb)) {
      a = b;
      b = c;
      c = a;
      fa = fb;
      fb = fc;
      fc = fa;
    }
    const BracketOutcome judged = JudgeBracket(b, c, b, fb, options, report);
    if (judged != BracketOutcome::kNotRun) {
      report.outcome = judged;
      return Status::Ok();
    }
    if (report.iterations == options.max_iterations) {
      return BracketFailure(BracketOutcome::kIterationLimit, report);
    }
    double tolerance =
        0.5 * std::max({options.absolute_tolerance,
                        options.relative_tolerance * std::fabs(b),
                        0x1p-51 * std::fabs(b)});
    tolerance = std::max(tolerance, std::numeric_limits<double>::denorm_min());
    const double half = 0.5 * (c - b);
    if (std::fabs(e) >= tolerance && std::fabs(fa) > std::fabs(fb)) {
      const double ratio_b = fb / fa;
      double p = 0.0;
      double q = 0.0;
      if (a == c) {
        p = 2.0 * half * ratio_b;
        q = 1.0 - ratio_b;
      } else {
        const double ratio_a = fa / fc;
        const double ratio_c = fb / fc;
        p = ratio_b * ((2.0 * half * ratio_a * (ratio_a - ratio_c)) -
                       ((b - a) * (ratio_c - 1.0)));
        q = (ratio_a - 1.0) * (ratio_c - 1.0) * (ratio_b - 1.0);
      }
      if (p > 0.0) {
        q = -q;
      } else {
        p = -p;
      }
      if (2.0 * p < std::min((3.0 * half * q) - std::fabs(tolerance * q),
                             std::fabs(e * q))) {
        e = d;
        d = p / q;
      } else {
        d = half;
        e = d;
      }
    } else {
      d = half;
      e = d;
    }
    a = b;
    fa = fb;
    b += std::fabs(d) > tolerance ? d : std::copysign(tolerance, half);
    ++report.iterations;
    Status status = EvaluateScalar(f, b, fb, report, work);
    if (!status.ok()) {
      report.outcome = BracketOutcome::kCallbackFailure;
      return status;
    }
    if (!std::isfinite(fb)) {
      return BracketFailure(BracketOutcome::kNotFinite, report);
    }
  }
}

/**
 * @brief Bisection or the Illinois method (see bracketing.h) after the
 *   ends are evaluated and bracket a sign change.
 * @param[in] f The function.
 * @param[in] a The lower end.
 * @param[in] fa @f$f(a)@f$, non-zero.
 * @param[in] b The upper end.
 * @param[in] fb @f$f(b)@f$, of the other sign.
 * @param[in] options The method and the criteria.
 * @param[in,out] report What the solve did.
 * @param[in,out] work The work.
 * @return OK on convergence, else the failure.
 * @ingroup imce_kernels
 */
template <typename F>
[[nodiscard]] Status IterateInterval(F& f, double a, double fa, double b,
                                     double fb, const BracketOptions& options,
                                     BracketReport& report,
                                     AlgebraWork& work) noexcept {
  // Bisection and Illinois keep u < w with f(u), f(w) of opposite signs;
  // Illinois interpolates with the weighted values gu, gw.
  double u = a;
  double fu = fa;
  double w = b;
  double fw = fb;
  double gu = fa;
  double gw = fb;
  int kept = 0;  // -1: u kept in the last step, +1: w kept, 0: neither
  for (;;) {
    const double x = std::fabs(fu) <= std::fabs(fw) ? u : w;
    const BracketOutcome judged =
        JudgeBracket(u, w, x, x == u ? fu : fw, options, report);
    if (judged != BracketOutcome::kNotRun) {
      report.outcome = judged;
      return Status::Ok();
    }
    if (report.iterations == options.max_iterations) {
      return BracketFailure(BracketOutcome::kIterationLimit, report);
    }
    const double middle = u + (0.5 * (w - u));
    double next = middle;
    if (options.method == BracketMethod::kIllinois) {
      next = w - (gw * ((w - u) / (gw - gu)));
      const bool inside = next > u && next < w;
      if (!inside) {
        next = middle;
      }
    }
    ++report.iterations;
    double value = 0.0;
    Status status = EvaluateScalar(f, next, value, report, work);
    if (!status.ok()) {
      report.outcome = BracketOutcome::kCallbackFailure;
      return status;
    }
    if (!std::isfinite(value)) {
      return BracketFailure(BracketOutcome::kNotFinite, report);
    }
    if (value == 0.0) {
      report.lower = next;
      report.upper = next;
      report.best = next;
      report.residual = value;
      report.outcome = BracketOutcome::kConvergedResidual;
      return Status::Ok();
    }
    if ((value > 0.0) == (fw > 0.0)) {
      w = next;
      fw = value;
      gw = value;
      if (kept == -1) {
        gu *= 0.5;
      }
      kept = -1;
    } else {
      u = next;
      fu = value;
      gu = value;
      if (kept == 1) {
        gw *= 0.5;
      }
      kept = 1;
    }
  }
}

}  // namespace internal_nonlinear

/**
 * @brief Finds a root of @f$f@f$ in @f$[a, b]@f$ by the bracketing method
 *   chosen (see the file).
 *
 * Runs on the calling thread and completes before it returns; `f` is
 * called with points of @f$[a, b]@f$ only.
 * @param[in] f The function, a ScalarFunction.
 * @param[in] a The lower end.
 * @param[in] b The upper end, @f$a < b@f$.
 * @param[in] options The method and the criteria.
 * @param[out] root The best point, written on success only.
 * @param[out] report What the solve did; reset and written after the
 *   checks.
 * @param[in,out] work The work charged (see the file).
 * @retval ErrorCode::kOk a criterion was met (BracketReport::outcome says
 *   which); the best point is in `root`.
 * @retval ErrorCode::kInvalidArgument a method outside its enumerators;
 *   @f$a@f$ or @f$b@f$ outside the domain or @f$a \ge b@f$; a tolerance
 *   negative or outside the domain; a negative iteration limit; `root`
 *   inside `report`. These checks change nothing and do not call `f`.
 * @retval ErrorCode::kNumerical kNotBracketed, kNotFinite or
 *   kIterationLimit (BracketReport::outcome).
 * @return Otherwise the failed Status of `f`.
 * @note Not thread-safe for the same arguments.
 * @ingroup imce_kernels
 */
template <ScalarFunction F>
[[nodiscard]] Status SolveBracketed(F&& f, double a, double b,
                                    const BracketOptions& options, double& root,
                                    BracketReport& report,
                                    AlgebraWork& work) noexcept {
  using internal_nonlinear::InDomain;
  using internal_nonlinear::IsTolerance;
  if (options.method != BracketMethod::kBisection &&
      options.method != BracketMethod::kIllinois &&
      options.method != BracketMethod::kBrent) {
    return Status(ErrorCode::kInvalidArgument,
                  "a BracketMethod outside its enumerators");
  }
  if (!InDomain(a) || !InDomain(b) || !(a < b)) {
    return Status(ErrorCode::kInvalidArgument,
                  "a and b must be zero or of magnitude in [2^-500, 2^500] "
                  "with a < b");
  }
  if (!IsTolerance(options.absolute_tolerance) ||
      !IsTolerance(options.relative_tolerance) ||
      !IsTolerance(options.residual_tolerance)) {
    return Status(ErrorCode::kInvalidArgument,
                  "a tolerance must be zero or positive of magnitude in "
                  "[2^-500, 2^500]");
  }
  if (options.max_iterations < 0) {
    return Status(ErrorCode::kInvalidArgument,
                  "max_iterations must not be negative");
  }
  if (internal_nonlinear::Overlap(&root, sizeof(root), &report,
                                  sizeof(report))) {
    return Status(ErrorCode::kInvalidArgument, "root lies inside the report");
  }
  report = BracketReport();
  ++work.nonlinear_solves;
  double fa = 0.0;
  double fb = 0.0;
  Status status = internal_nonlinear::EvaluateScalar(f, a, fa, report, work);
  if (status.ok()) {
    status = internal_nonlinear::EvaluateScalar(f, b, fb, report, work);
  }
  if (!status.ok()) {
    report.outcome = BracketOutcome::kCallbackFailure;
  } else if (!std::isfinite(fa) || !std::isfinite(fb)) {
    report.outcome = BracketOutcome::kNotFinite;
    status = Status(ErrorCode::kNumerical, "a value of f is not finite");
  } else {
    const bool a_best = std::fabs(fa) <= std::fabs(fb);
    report.lower = a;
    report.upper = b;
    report.best = a_best ? a : b;
    report.residual = a_best ? fa : fb;
    if (std::fabs(report.residual) <= options.residual_tolerance) {
      report.outcome = BracketOutcome::kConvergedResidual;
    } else if ((fa > 0.0) == (fb > 0.0)) {
      report.outcome = BracketOutcome::kNotBracketed;
      status =
          Status(ErrorCode::kNumerical, "f(a) and f(b) have the same sign");
    } else {
      status = options.method == BracketMethod::kBrent
                   ? internal_nonlinear::IterateBrent(f, a, fa, b, fb, options,
                                                      report, work)
                   : internal_nonlinear::IterateInterval(f, a, fa, b, fb,
                                                         options, report, work);
    }
  }
  if (status.ok()) {
    root = report.best;
  } else {
    ++work.failed_nonlinear_solves;
  }
  return status;
}

}  // namespace imce

#endif  // IMCE_KERNELS_ALGEBRA_BRACKETING_H_
