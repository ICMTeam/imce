// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Adaptive integration over an interval with a Gauss–Kronrod pair
 *   and global error control (bisection of the interval with the largest
 *   error estimate, as QUADPACK's QAG does).
 *
 * Each interval @f$[\alpha, \beta]@f$ is integrated by the Kronrod rule
 * @f$K@f$ and the Gauss rule @f$G@f$ of a pair (MakeGaussKronrodPair()),
 * mapped by @f$x = m + h t@f$, @f$m = \alpha + h@f$,
 * @f$h = (\beta - \alpha) / 2@f$ (points limited to the interval); the
 * Gauss rule reuses the values at its nodes. The error estimate of the
 * interval is @f$|K - G| + 50 u h \sum_j |w_j f(x_j)|@f$
 * (@f$u = 2^{-53}@f$): an estimate of the error of the Gauss rule, which
 * for a smooth integrand is far larger than that of @f$K@f$, the value
 * kept, plus a rounding term for the weighted sum; the total estimate
 * @f$E@f$ is the sum of the interval estimates plus
 * @f$N u \sum_i |K_i|@f$ for the rounding of the sum over the @f$N@f$
 * intervals. The integration starts with @f$[a, b]@f$ and, while the sum
 * @f$E@f$ of the estimates exceeds
 * @f$\max(\tau_a, \tau_r |Q|)@f$ (@f$Q@f$ the sum of the values), bisects
 * the interval of largest estimate. It stops with success when the
 * tolerance is met, and with kNumerical when `max_intervals` intervals are
 * in use or the interval to bisect has no double strictly inside it (that
 * interval is left in place). The tolerance test uses the sums formed
 * afresh from the intervals, and the status returned is decided once from
 * exactly the value and estimate returned: kNumerical only when that
 * estimate exceeds the tolerance. An
 * estimate is not a bound: an integrand with features that no rule point
 * sees (a narrow spike between the points) can be misjudged, and so can an
 * interior singularity such as @f$|x - \tfrac13|^{-1/2}@f$ on
 * @f$[0, 1]@f$, where the Kronrod and Gauss values err alike (there the
 * error was seen to exceed the estimate about threefold).
 *
 * The integrand is called on the calling thread; a value that is not
 * finite ends the integration with kNumerical. The functions are
 * `noexcept`: an integrand that throws ends the program (std::terminate).
 * The intervals are held in a `std::vector`, whose allocation failure
 * terminates. Host only.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_QUADRATURE_ADAPTIVE_H_
#define IMCE_KERNELS_QUADRATURE_ADAPTIVE_H_

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/kernels/quadrature/cubature_rule.h"
#include "imce/kernels/quadrature/integrate.h"
#include "imce/kernels/quadrature/interval_rules.h"

namespace imce {

/// The largest `max_intervals` of an adaptive integration (@f$2^{20}@f$).
/// @ingroup imce_kernels
inline constexpr index_t kMaxAdaptiveIntervals = index_t{1} << 20;

/**
 * @brief The tolerances and limits of IntegrateAdaptive().
 * @ingroup imce_kernels
 */
struct AdaptiveOptions {
  /// @f$\tau_a \ge 0@f$, zero or of magnitude in
  /// @f$[2^{-500}, 2^{500}]@f$.
  double absolute_tolerance = 0.0;
  /// @f$\tau_r \ge 0@f$, zero or in @f$[2^{-500}, 2^{500}]@f$; not both
  /// tolerances zero.
  double relative_tolerance = 1e-10;
  /// The Gauss points @f$n@f$ of the pair, 1 to kMaxKronrodGaussPoints.
  int gauss_points = 7;
  /// The largest number of intervals, 1 to kMaxAdaptiveIntervals.
  index_t max_intervals = 1000;
};

/**
 * @brief The outcome of IntegrateAdaptive().
 * @ingroup imce_kernels
 */
struct AdaptiveResult {
  double value = 0.0;           ///< @f$Q@f$, the sum of the Kronrod values.
  double error_estimate = 0.0;  ///< @f$E@f$, the sum of the estimates.
  index_t intervals = 0;        ///< The number of intervals in use.
};

namespace internal_kernels_quadrature_adaptive {

/// The rounding term of an interval's estimate is this many units
/// @f$u = 2^{-53}@f$ of @f$h \sum_j |w_j f(x_j)|@f$ (QUADPACK takes 50).
inline constexpr double kRoundingFactor = 50.0;

/// An interval with its Kronrod value and error estimate.
struct Piece {
  double lower;  ///< Left end.
  double upper;  ///< Right end.
  double value;  ///< Kronrod value.
  double error;  ///< @f$|K - G|@f$.
};

/// Orders pieces by error for a max-heap.
struct ByError {
  /**
   * @brief Compares two pieces.
   * @param[in] a A piece.
   * @param[in] b A piece.
   * @return Whether `a` has the smaller estimate.
   */
  bool operator()(const Piece& a, const Piece& b) const noexcept {
    return a.error < b.error;
  }
};

/**
 * @brief Whether a number is zero or of magnitude in
 *   @f$[2^{-500}, 2^{500}]@f$ (the numeric domain of OS.md).
 * @param[in] x The number.
 * @return The answer (false for NaN and infinities).
 */
[[nodiscard]] inline bool InDomain(double x) noexcept {
  const double m = std::fabs(x);
  return m == 0.0 || (m >= 0x1p-500 && m <= 0x1p500);
}

/**
 * @brief Integrates one piece with the pair.
 * @param[in,out] f The integrand.
 * @param[in] pair The pair.
 * @param[in,out] piece The piece; its value and error are set.
 * @param[in,out] work The counts.
 * @return OK, or kNumerical for a value that is not finite.
 */
template <Integrand F>
[[nodiscard]] Status Integrate(F& f, const GaussKronrodPair& pair, Piece& piece,
                               QuadratureWork& work) noexcept {
  const double half = 0.5 * (piece.upper - piece.lower);
  const double middle = piece.lower + half;
  double kronrod = 0.0;
  double gauss = 0.0;
  double magnitude = 0.0;
  for (index_t j = 0; j < pair.kronrod.points(); ++j) {
    // A non-const lvalue, as the Integrand concept requires.
    double x = std::fmin(
        std::fmax(middle + (half * pair.kronrod.node(j, 0)), piece.lower),
        piece.upper);
    ++work.integrand_evaluations;
    const double value = f(x);
    if (!std::isfinite(value)) {
      return Status(ErrorCode::kNumerical, "the integrand is not finite");
    }
    kronrod += pair.kronrod.weight(j) * value;
    magnitude += std::fabs(pair.kronrod.weight(j) * value);
    if (j % 2 == 1) {
      gauss += pair.gauss.weight(j / 2) * value;
    }
  }
  piece.value = half * kronrod;
  piece.error = std::fabs(half * (kronrod - gauss)) +
                (kRoundingFactor * 0x1p-53 * half * magnitude);
  if (!std::isfinite(piece.value) || !std::isfinite(piece.error)) {
    return Status(ErrorCode::kNumerical, "an interval value is not finite");
  }
  return Status::Ok();
}

/**
 * @brief Checks the arguments of IntegrateAdaptive().
 * @param[in] lower The left end.
 * @param[in] upper The right end.
 * @param[in] options The options.
 * @return OK or kInvalidArgument.
 */
[[nodiscard]] inline Status Check(double lower, double upper,
                                  const AdaptiveOptions& options) noexcept {
  if (!InDomain(lower) || !InDomain(upper)) {
    return Status(ErrorCode::kInvalidArgument,
                  "an end is not finite or outside the numeric domain");
  }
  if (!(lower < upper)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the upper end is not above the lower end");
  }
  if (!InDomain(options.absolute_tolerance) ||
      !InDomain(options.relative_tolerance) ||
      options.absolute_tolerance < 0.0 || options.relative_tolerance < 0.0 ||
      (options.absolute_tolerance == 0.0 &&
       options.relative_tolerance == 0.0)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the tolerances are non-negative numbers of the domain, "
                  "not both zero");
  }
  if (options.gauss_points < 1 ||
      options.gauss_points > kMaxKronrodGaussPoints) {
    return Status(ErrorCode::kInvalidArgument,
                  "a Gauss-Kronrod pair has 1 to 20 Gauss points");
  }
  if (options.max_intervals < 1 ||
      options.max_intervals > kMaxAdaptiveIntervals) {
    return Status(ErrorCode::kInvalidArgument,
                  "the interval limit is 1 to 2^20");
  }
  return Status::Ok();
}

/// The intervals of a running integration, a max-heap by error estimate.
///
/// The running sums of the values, estimates and magnitudes are updated
/// per bisection together with a bound on their rounding drift. Met()
/// decides by the sums formed afresh (Totals()); it skips forming them
/// only when the running sums, widened by their drift and by the rounding
/// of a fresh sum, show that the fresh estimate would exceed the tolerance.
class Pieces {
 public:
  /**
   * @brief Starts with one integrated piece.
   * @param[in] first The piece.
   */
  explicit Pieces(const Piece& first) noexcept
      : heap_{first},
        value_(first.value),
        error_(first.error),
        magnitude_(std::fabs(first.value)) {}

  /// @return the number of pieces.
  [[nodiscard]] index_t size() const noexcept {
    return static_cast<index_t>(heap_.size());
  }

  /**
   * @brief Whether the tolerance is met by the sums formed afresh
   *   (Totals()); the running sums only rule out a fresh sum that would
   *   certainly fail, and are replaced by a fresh sum when one is formed.
   * @param[in] options The tolerances.
   * @return The answer.
   */
  [[nodiscard]] bool Met(const AdaptiveOptions& options) noexcept {
    if (CertainlyNotMet(options)) {
      return false;
    }
    const AdaptiveResult fresh = Totals();
    Reset();
    return fresh.error_estimate <=
           std::fmax(options.absolute_tolerance,
                     options.relative_tolerance * std::fabs(fresh.value));
  }

  /// @return the piece of largest estimate, left in the heap.
  [[nodiscard]] const Piece& Worst() const noexcept { return heap_.front(); }

  /// @return the piece of largest estimate, removed from the heap.
  [[nodiscard]] Piece PopWorst() noexcept {
    std::pop_heap(heap_.begin(), heap_.end(), ByError{});
    const Piece worst = heap_.back();
    heap_.pop_back();
    return worst;
  }

  /**
   * @brief Adds a piece.
   * @param[in] piece The piece.
   * @param[in] sign +1 to add it to the running sums, -1 to remove a piece
   *   that was popped (the piece is then pushed back only when `push`).
   * @param[in] push Whether to push it onto the heap.
   */
  void Account(const Piece& piece, double sign, bool push) noexcept {
    if (push) {
      heap_.push_back(piece);
      std::push_heap(heap_.begin(), heap_.end(), ByError{});
    }
    value_ += sign * piece.value;
    error_ += sign * piece.error;
    magnitude_ += sign * std::fabs(piece.value);
    // Each addition rounds by at most u |result| <= 2u |rounded result|.
    value_drift_ += 2.0 * kUnit * std::fabs(value_);
    error_drift_ += 2.0 * kUnit * std::fabs(error_);
    magnitude_drift_ += 2.0 * kUnit * std::fabs(magnitude_);
  }

  /**
   * @brief The sums formed afresh: the values, and the estimates plus
   *   @f$N u \sum_i |K_i|@f$ for the rounding of the sum.
   * @return The value, estimate and number of pieces.
   */
  [[nodiscard]] AdaptiveResult Totals() const noexcept {
    double value = 0.0;
    double error = 0.0;
    double magnitude = 0.0;
    for (const Piece& p : heap_) {
      value += p.value;
      error += p.error;
      magnitude += std::fabs(p.value);
    }
    error += static_cast<double>(heap_.size()) * kUnit * magnitude;
    return {value, error, size()};
  }

 private:
  static constexpr double kUnit = 0x1p-53;

  /**
   * @brief Whether the running sums prove that the fresh estimate exceeds
   *   the tolerance. A fresh sum of @f$N@f$ terms differs from the exact
   *   sum by at most @f$2 N u@f$ times the sum of their magnitudes, and the
   *   running sums from the exact ones by their drift bounds; the test
   *   compares a lower bound of the fresh estimate with an upper bound of
   *   the fresh tolerance, each widened by a further @f$4 N u@f$.
   * @param[in] options The tolerances.
   * @return The answer; false when in doubt.
   */
  [[nodiscard]] bool CertainlyNotMet(
      const AdaptiveOptions& options) const noexcept {
    const double n = static_cast<double>(heap_.size());
    const double slack = 8.0 * (n + 2.0) * kUnit;
    const double magnitude_low = std::fmax(0.0, magnitude_ - magnitude_drift_);
    const double magnitude_high = magnitude_ + magnitude_drift_;
    const double error_low =
        (1.0 - slack) *
        (std::fmax(0.0, error_ - error_drift_) + (n * kUnit * magnitude_low));
    const double value_high =
        std::fabs(value_) + value_drift_ + (slack * magnitude_high);
    const double tolerance_high =
        (1.0 + slack) * std::fmax(options.absolute_tolerance,
                                  options.relative_tolerance * value_high);
    return error_low > tolerance_high;
  }

  /// Replaces the running sums by sums formed afresh.
  void Reset() noexcept {
    value_ = 0.0;
    error_ = 0.0;
    magnitude_ = 0.0;
    for (const Piece& p : heap_) {
      value_ += p.value;
      error_ += p.error;
      magnitude_ += std::fabs(p.value);
    }
    const double n = static_cast<double>(heap_.size());
    value_drift_ = 2.0 * n * kUnit * magnitude_;
    error_drift_ = 2.0 * n * kUnit * error_;
    magnitude_drift_ = 2.0 * n * kUnit * magnitude_;
  }

  std::vector<Piece> heap_;
  double value_;
  double error_;
  double magnitude_;
  double value_drift_ = 0.0;
  double error_drift_ = 0.0;
  double magnitude_drift_ = 0.0;
};

/**
 * @brief Bisects pieces until the tolerance is met or the run stops.
 * @param[in,out] f The integrand.
 * @param[in] pair The pair.
 * @param[in] options The options.
 * @param[in,out] pieces The pieces.
 * @param[out] failed_value Set when an integrand or interval value is not
 *   finite.
 * @param[in,out] work The counts.
 * @return OK; kNumerical for a tolerance not reached, an interval that
 *   cannot be bisected or a value that is not finite (`failed_value` is then
 *   set).
 */
template <Integrand F>
[[nodiscard]] Status Refine(F& f, const GaussKronrodPair& pair,
                            const AdaptiveOptions& options, Pieces& pieces,
                            bool& failed_value, QuadratureWork& work) noexcept {
  while (!pieces.Met(options)) {
    if (pieces.size() >= options.max_intervals) {
      return Status(ErrorCode::kNumerical,
                    "the tolerance was not reached within the interval limit");
    }
    // Inspect the worst piece in place: a piece that cannot be bisected
    // ends the run with the heap, and so its sums, as Met() saw them.
    const Piece& peek = pieces.Worst();
    const double middle = peek.lower + (0.5 * (peek.upper - peek.lower));
    if (middle <= peek.lower || middle >= peek.upper) {
      return Status(ErrorCode::kNumerical,
                    "an interval cannot be bisected further");
    }
    const Piece worst = pieces.PopWorst();
    Piece left{worst.lower, middle, 0.0, 0.0};
    Piece right{middle, worst.upper, 0.0, 0.0};
    for (Piece* half : {&left, &right}) {
      if (Status s = Integrate(f, pair, *half, work); !s.ok()) {
        failed_value = true;
        return s;
      }
    }
    pieces.Account(worst, -1.0, false);
    pieces.Account(left, 1.0, true);
    pieces.Account(right, 1.0, true);
  }
  return Status::Ok();
}

}  // namespace internal_kernels_quadrature_adaptive

/**
 * @brief Integrates `f` over @f$[a, b]@f$ = [`lower`, `upper`] adaptively
 *   to @f$E \le \max(\tau_a, \tau_r |Q|)@f$ (see the file).
 *
 * Checks first; a refused call changes and charges nothing. Otherwise it
 * charges one integral and one integrand evaluation per call
 * (@f$(2n + 1)@f$ per integrated interval: one interval, then two per
 * bisection), and on failure one failed integral.
 * @param[in] f The integrand.
 * @param[in] lower @f$a@f$, zero or of magnitude in
 *   @f$[2^{-500}, 2^{500}]@f$.
 * @param[in] upper @f$b > a@f$, likewise.
 * @param[in] options The tolerances and limits.
 * @param[out] result The value, the error estimate and the intervals: set
 *   on success and when the tolerance is not reached (kNumerical, with the
 *   estimate at the stop); unchanged otherwise.
 * @param[in,out] work The counts, increased as described.
 * @return OK; kInvalidArgument for an end outside the domain or not finite,
 *   @f$b \le a@f$, tolerances outside the domain, negative or both zero, a
 *   number of Gauss points outside 1 to kMaxKronrodGaussPoints or an
 *   interval limit outside 1 to kMaxAdaptiveIntervals; kNumerical for an
 *   integrand value or interval value that is not finite (result
 *   unchanged), or for a tolerance not reached; kInternal if the pair could
 *   not be built or the stopping decision changed (defects).
 * @ingroup imce_kernels
 */
template <Integrand F>
[[nodiscard]] Status IntegrateAdaptive(F&& f, double lower, double upper,
                                       const AdaptiveOptions& options,
                                       AdaptiveResult& result,
                                       QuadratureWork& work) noexcept {
  namespace internal = internal_kernels_quadrature_adaptive;
  if (Status checked = internal::Check(lower, upper, options); !checked.ok()) {
    return checked;
  }
  Result<GaussKronrodPair> pair = MakeGaussKronrodPair(options.gauss_points);
  if (!pair.ok()) {
    return pair.status();
  }
  ++work.integrals;
  internal::Piece first{lower, upper, 0.0, 0.0};
  if (Status s = internal::Integrate(f, *pair, first, work); !s.ok()) {
    ++work.failed_integrals;
    return s;
  }
  internal::Pieces pieces(first);
  bool failed_value = false;
  Status status =
      internal::Refine(f, *pair, options, pieces, failed_value, work);
  if (failed_value) {
    ++work.failed_integrals;
    return status;
  }
  // The outcome is decided once, from exactly the totals returned.
  const AdaptiveResult totals = pieces.Totals();
  if (totals.error_estimate <=
      std::fmax(options.absolute_tolerance,
                options.relative_tolerance * std::fabs(totals.value))) {
    status = Status::Ok();
  } else if (status.ok()) {
    status = Status(ErrorCode::kInternal, "the stopping decision changed");
  }
  if (!status.ok()) {
    ++work.failed_integrals;
  }
  result = totals;
  return status;
}

}  // namespace imce

#endif  // IMCE_KERNELS_QUADRATURE_ADAPTIVE_H_
