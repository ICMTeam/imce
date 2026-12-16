// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Sampling a solution at observation times by linear interpolation
 *   between accepted time levels.
 * The accepted levels are times @f$t_0 < t_1 < \dots < t_K@f$ with the
 * solution's values @f$u_0, \dots, u_K@f$ there (one component of the rows
 * of a levels matrix, as kept by an integrator of kernels.time). The
 * observation at a time @f$s \in [t_0, t_K]@f$ is the piecewise-linear
 * interpolant
 * @f[ I u(s) = u_k + w\,(u_{k+1} - u_k), \qquad
 *     w = \frac{s - t_k}{t_{k+1} - t_k}, \qquad t_k \le s < t_{k+1}, @f]
 * with @f$I u(t_k) = u_k@f$ exactly at every level. It reproduces data
 * that are linear in @f$t@f$; in floating point the computed @f$w@f$ and
 * the value are rounded (see SampleLinear()). Every candidate of a request
 * is observed at the same times (docs/mathematics/benchmarks.md section A,
 * error-and-cost.md E2); the times themselves are given by the caller.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_OBSERVE_SAMPLE_H_
#define IMCE_KERNELS_OBSERVE_SAMPLE_H_

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/observe/work.h"

namespace imce {

namespace internal_kernels_observe_sample {

/**
 * @brief The interpolant between @f$(t_k, u_k)@f$ and
 *   @f$(t_{k+1}, u_{k+1})@f$ at @f$t_k < s < t_{k+1}@f$ (all finite, the
 *   difference of the times finite).
 *
 * @f$w@f$ is rounded from the rounded differences; the value is
 * @f$\mathrm{fma}(w, u_{k+1} - u_k, u_k)@f$, or
 * @f$(1 - w) u_k + w u_{k+1}@f$ when the difference of the values
 * overflows, and is then limited to the closed interval between @f$u_k@f$
 * and @f$u_{k+1}@f$. The limit matters where the rounded @f$w@f$ is 1
 * although @f$s < t_{k+1}@f$ (for example @f$s = 1 - 2^{-53}@f$ between
 * @f$-1@f$ and 1) and the rounded difference of the values is larger in
 * magnitude than the exact one.
 * @param[in] lower @f$t_k@f$.
 * @param[in] upper @f$t_{k+1}@f$.
 * @param[in] at @f$s@f$.
 * @param[in] left @f$u_k@f$.
 * @param[in] right @f$u_{k+1}@f$.
 * @return The interpolated value.
 */
[[nodiscard]] inline double Interpolate(double lower, double upper, double at,
                                        double left, double right) noexcept {
  const double weight = (at - lower) / (upper - lower);
  const double rise = right - left;
  const double value = std::isfinite(rise)
                           ? std::fma(weight, rise, left)
                           : ((1.0 - weight) * left) + (weight * right);
  return std::clamp(value, std::fmin(left, right), std::fmax(left, right));
}

/**
 * @brief Checks the arguments of SampleLinear() (see there) without
 *   reading a level value.
 * @param[in] times The accepted times.
 * @param[in] levels The accepted levels.
 * @param[in] component The column observed.
 * @param[in] at The sample times.
 * @param[in] out The output vector.
 * @param[in] work The counts.
 * @return OK or the refusal.
 */
[[nodiscard]] inline Status CheckSample(const ArrayView<double, 1>& times,
                                        const ArrayView<double, 2>& levels,
                                        index_t component,
                                        const ArrayView<double, 1>& at,
                                        const ArrayView<double, 1>& out,
                                        const ObserveWork& work) noexcept {
  if (times.size() < 1) {
    return Status(ErrorCode::kShape, "there is at least one accepted level");
  }
  if (levels.extent(0) != times.size()) {
    return Status(ErrorCode::kShape, "levels has one row per accepted time");
  }
  if (component < 0 || component >= levels.extent(1)) {
    return Status(ErrorCode::kIndex, "the component is not a column of levels");
  }
  if (out.size() != at.size()) {
    return Status(ErrorCode::kShape, "out has one element per sample time");
  }
  if (times.space() != MemorySpace::kHost ||
      levels.space() != MemorySpace::kHost ||
      at.space() != MemorySpace::kHost || out.space() != MemorySpace::kHost) {
    return Status(ErrorCode::kMemoryAccess,
                  "the arrays must be in host memory");
  }
  if (internal_kernels_observe_work::Shares(out, times) ||
      internal_kernels_observe_work::Shares(out, levels) ||
      internal_kernels_observe_work::Shares(out, at) ||
      internal_kernels_observe_work::IntersectBytes(
          out.data(), internal_kernels_observe_work::SpanBytes(out), &work,
          sizeof(work))) {
    return Status(ErrorCode::kInvalidArgument,
                  "out shares memory with an input or the work");
  }
  for (index_t k = 0; k < times.size(); ++k) {
    if (!std::isfinite(times(k)) || (k > 0 && !(times(k - 1) < times(k)))) {
      return Status(ErrorCode::kInvalidArgument,
                    "the accepted times must be finite and increasing");
    }
  }
  const double first = times(0);
  const double last = times(times.size() - 1);
  if (!std::isfinite(last - first)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the span of the accepted times overflows");
  }
  for (index_t i = 0; i < at.size(); ++i) {
    if (std::isnan(at(i)) || at(i) < first || at(i) > last) {
      return Status(ErrorCode::kInvalidArgument,
                    "a sample time is outside the accepted times");
    }
  }
  const auto read = static_cast<std::uint64_t>(times.size());
  const auto written = static_cast<std::uint64_t>(at.size());
  if (!internal_kernels_observe_work::HasRoom(work, read, written)) {
    return Status(ErrorCode::kOverflow, "the work counts would overflow");
  }
  return Status::Ok();
}

}  // namespace internal_kernels_observe_sample

/**
 * @brief Samples one component of a solution kept at accepted time levels
 *   at the observation times `at` by linear interpolation (see the file
 *   description).
 *
 * `out(i)` is @f$u_k@f$ when `at(i)` equals a level time @f$t_k@f$, and
 * otherwise the interpolant on the level interval
 * @f$t_k < s < t_{k+1}@f$ that holds it (found by bisection): with
 * @f$w@f$ rounded from the rounded differences @f$s - t_k@f$ and
 * @f$t_{k+1} - t_k@f$, the value @f$\mathrm{fma}(w, u_{k+1} - u_k, u_k)@f$
 * (or @f$(1 - w) u_k + w u_{k+1}@f$ when @f$u_{k+1} - u_k@f$ overflows),
 * limited to the closed interval between @f$u_k@f$ and @f$u_{k+1}@f$. So
 * every sample lies between the values of its interval, and when the
 * times, the values and every intermediate result are exactly
 * representable (for example dyadic data linear in @f$t@f$) the sample is
 * the exact interpolant. In general a sample is within
 * @f$12 \cdot 2^{-53} \max(|u_k|, |u_{k+1}|) + 2^{-1073}@f$ of the exact
 * interpolant of the stored times and values (three roundings in @f$w@f$,
 * one in the difference, one in the fused multiply-add, each relative,
 * and an absolute @f$2^{-1075}@f$ for each rounding of a product or sum
 * to a subnormal number; limiting to the interval only brings it closer).
 * @param[in] times The accepted times @f$t_0 < \dots < t_K@f$, @f$K \ge 0@f$:
 *   finite, increasing, with @f$t_K - t_0@f$ finite.
 * @param[in] levels The accepted levels, a @f$(K + 1) \times n@f$ matrix;
 *   row @f$k@f$ is the state at @f$t_k@f$. Only column `component` is read.
 * @param[in] component The column observed, @f$0 \le c < n@f$.
 * @param[in] at The sample times, each in @f$[t_0, t_K]@f$, in any order.
 * @param[out] out One element per sample time; written only on success.
 *   Shares no memory with `times`, `levels`, `at` or `work`.
 * @param[in,out] work Gains the @f$K + 1@f$ level values read, the samples
 *   written and one call; on kNumerical the values read and one failed call.
 * @retval ErrorCode::kOk the samples are written.
 * @retval ErrorCode::kShape there is no level, `levels` has not
 *   @f$K + 1@f$ rows or `out` has not one element per sample time.
 * @retval ErrorCode::kIndex `component` is not a column of `levels`.
 * @retval ErrorCode::kMemoryAccess an array is not in host memory.
 * @retval ErrorCode::kInvalidArgument `out` shares memory with an input or
 *   `work`, the times are not finite and increasing, their span overflows,
 *   or a sample time (not a number included) is outside
 *   @f$[t_0, t_K]@f$.
 * @retval ErrorCode::kOverflow a count of `work` would overflow.
 * @retval ErrorCode::kNumerical a value of the observed component is not
 *   finite; `out` is unchanged.
 * Each refusal reads no level value, writes nothing and charges nothing.
 * @note Not thread-safe for the same arguments; runs on the host only.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status SampleLinear(const ArrayView<double, 1>& times,
                                         const ArrayView<double, 2>& levels,
                                         index_t component,
                                         const ArrayView<double, 1>& at,
                                         const ArrayView<double, 1>& out,
                                         ObserveWork& work) noexcept {
  Status status = internal_kernels_observe_sample::CheckSample(
      times, levels, component, at, out, work);
  if (!status.ok()) {
    return status;
  }
  const index_t count = times.size();
  const auto read = static_cast<std::uint64_t>(count);
  // Every value of the column is read before the outcome is known, so the
  // K + 1 values are charged either way.
  bool finite = true;
  for (index_t k = 0; k < count; ++k) {
    finite = std::isfinite(levels(k, component)) && finite;
  }
  if (!finite) {
    internal_kernels_observe_work::ChargeFailure(read, work);
    return Status(ErrorCode::kNumerical, "a level value is not finite");
  }
  for (index_t i = 0; i < at.size(); ++i) {
    const double s = at(i);
    // The last level not after s: lower <= s < times(lower + 1).
    index_t lower = 0;
    index_t upper = count - 1;
    while (lower < upper) {
      const index_t middle = lower + ((upper - lower + 1) / 2);
      if (times(middle) <= s) {
        lower = middle;
      } else {
        upper = middle - 1;
      }
    }
    if (times(lower) == s) {
      out(i) = levels(lower, component);
    } else {
      out(i) = internal_kernels_observe_sample::Interpolate(
          times(lower), times(lower + 1), s, levels(lower, component),
          levels(lower + 1, component));
    }
  }
  work.values_read += read;
  work.samples += static_cast<std::uint64_t>(at.size());
  ++work.calls;
  return Status::Ok();
}

}  // namespace imce

#endif  // IMCE_KERNELS_OBSERVE_SAMPLE_H_
