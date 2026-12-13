// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief ParallelFor, ParallelReduce and LinearCombination: work executed
 *   in a memory space (ADR 0012).
 *
 * Device work is launched only from translation units compiled by the
 * device compiler (nvcc, in a build configured with IMCE_RUNTIME_CUDA). In
 * any other translation unit a device request that passes the checks of
 * its arguments, of the spaces of its views and of the device (each with
 * its own error) returns ErrorCode::kUnavailable. The definitions below
 * therefore differ between the two kinds of translation unit; they live in an
 * inline namespace named after the kind, so the two never define the same
 * entity.
 *
 * A caller that is itself inline or a template, defined in a header that
 * both kinds of translation unit include, would not get this separation:
 * it would be one entity defined differently in each (an ODR violation),
 * and the linker could keep the host definition for a device call, which
 * then returns ErrorCode::kUnavailable. Such a caller is defined out of
 * line, in one translation unit compiled by the device compiler.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_RUNTIME_PARALLEL_H_
#define IMCE_FOUNDATION_RUNTIME_PARALLEL_H_

#include <functional>
#include <initializer_list>
#include <utility>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/annotations.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/device.h"
#include "imce/foundation/runtime/memory_space.h"

namespace imce {

/**
 * @brief The outcome of a call that may return before its work completes
 *   (ParallelFor, LinearCombination).
 *
 * ok() means the work was accepted: done, for the host; for the device,
 * enqueued, or nothing to do when the loop is empty. It does not mean that
 * device work has completed or succeeded: Fence() waits for it and reports its
 * errors (CODING_STANDARD 3.9). A CUDA error reported after the launch
 * (ErrorCode::kProvider) does not establish that nothing ran: the work may have
 * started and failed, so Fence() before the memory of its views is released.
 * @ingroup imce_foundation
 */
class [[nodiscard]] Launched {
 public:
  /**
   * @brief Wraps the status of the launch.
   * @param[in] status OK when the work was accepted, else why not.
   * @ingroup imce_foundation
   */
  explicit Launched(Status status) noexcept : status_(std::move(status)) {}
  /**
   * @brief Whether the work was accepted (not whether it has completed).
   * @return `status().ok()`.
   * @ingroup imce_foundation
   */
  [[nodiscard]] bool ok() const noexcept { return status_.ok(); }
  /**
   * @brief The code of the status observed by the call: ErrorCode::kOk
   *   when the work was accepted, otherwise the failure (see the class
   *   description for what a failure after the launch establishes).
   * @return `status().code()`.
   * @ingroup imce_foundation
   */
  [[nodiscard]] ErrorCode code() const noexcept { return status_.code(); }
  /**
   * @brief The status of the launch.
   * @return The status, valid while this object is alive.
   * @ingroup imce_foundation
   */
  [[nodiscard]] const Status& status() const noexcept { return status_; }

 private:
  Status status_;
};

namespace internal_parallel {

/**
 * @brief Checks that work may execute in `space` on the listed views.
 * @param[in] space The execution space.
 * @param[in] views The spaces of the views the work reads or writes.
 * @return OK; ErrorCode::kMemoryAccess when a view is not in `space`;
 *   ErrorCode::kUnavailable for the device when there is none;
 *   for an error the CUDA runtime reports, ErrorCode::kProvider, or
 *   ErrorCode::kAllocation when it is a CUDA allocation error.
 * @ingroup imce_foundation
 */
[[nodiscard]] Status CheckSpaces(
    MemorySpace space, std::initializer_list<ViewSpace> views) noexcept;

/**
 * @brief Takes the last error of the CUDA runtime: called before a launch
 *   for an error left by earlier calls, and after it for an error of the
 *   launch. Taking it clears a recoverable error, so that it is reported
 *   once; an error that leaves the CUDA context unusable stays and is
 *   reported again (see Fence()).
 * @return OK; ErrorCode::kAllocation for a CUDA allocation error;
 *   otherwise ErrorCode::kProvider (provider `cuda`); OK in a build without
 *   the device.
 * @ingroup imce_foundation
 */
[[nodiscard]] Status TakeLastError() noexcept;

/**
 * @brief Whether two views of equal size share memory without being the
 *   same elements.
 * @param[in] a A view.
 * @param[in] b A view of the size of `a`.
 * @return `true` when the ranges overlap and start at different elements.
 * @ingroup imce_foundation
 */
[[nodiscard]] inline bool OverlapsShifted(const View<double>& a,
                                          const View<double>& b) noexcept {
  if (a.size() == 0 || a.data() == b.data()) {
    return false;
  }
  const std::less<> before;
  return before(a.data(), b.data() + b.size()) &&
         before(b.data(), a.data() + a.size());
}

#ifdef __CUDACC__
template <class F>
__global__ void ForKernel(index_t n, F f) {
  const index_t stride = static_cast<index_t>(gridDim.x) * blockDim.x;
  index_t i = (static_cast<index_t>(blockIdx.x) * blockDim.x) + threadIdx.x;
  // Stops before an increment would reach n, so that i + stride never
  // overflows for n close to the largest index_t.
  while (i < n) {
    f(i);
    if (n - i <= stride) {
      break;
    }
    i += stride;
  }
}
#endif

/**
 * @brief Adds `value` to `*target`; atomically on the device.
 * @param[in,out] target The sum.
 * @param[in] value The term.
 * @ingroup imce_foundation
 */
IMCE_HOST_DEVICE inline void AtomicAdd(double* target, double value) noexcept {
#ifdef __CUDA_ARCH__
  atomicAdd(target, value);
#else
  *target += value;
#endif
}

}  // namespace internal_parallel

#ifdef __CUDACC__
inline namespace device_compiled {
#else
/**
 * @brief The definitions of a translation unit not compiled by the device
 *   compiler (`device_compiled` under it); see the file description.
 * @ingroup imce_foundation
 */
inline namespace host_compiled {
#endif

/**
 * @brief Runs `f(i)` for every `i` in [0, n) in `space`.
 *
 * Every View that `f` reads or writes must be listed in `views` and be in
 * `space`. On the host the calls run in order on the calling thread and
 * complete before ParallelFor returns. On the device they run concurrently
 * in an unspecified order, and ParallelFor may return before they complete
 * (a short loop may have completed already; for `n == 0` nothing is
 * enqueued):
 * Fence() waits for them and reports their errors. `f` must not throw (the
 * process terminates if it does). The memory behind the listed views must
 * stay allocated until the work has completed. In a translation unit
 * compiled by the device compiler, `f` must be annotated IMCE_HOST_DEVICE,
 * whatever `space` is, and capture only values and views.
 * @tparam F A callable taking an index_t.
 * @param[in] space Where to execute.
 * @param[in] n Number of indices.
 * @param[in] views The views `f` uses.
 * @param[in] f The loop body.
 * @return Accepted (Launched::ok()) when the work was done (host) or
 *   enqueued (device; nothing is enqueued for `n == 0`), which is not
 *   completion; otherwise
 *   ErrorCode::kInvalidArgument when `n` is negative,
 *   ErrorCode::kMemoryAccess when a listed view is not in `space`,
 *   ErrorCode::kUnavailable for the device when there is none, or, once
 *   these checks and the device query have passed, when this translation
 *   unit was not compiled by the device compiler, and
 *   ErrorCode::kProvider (provider `cuda`; ErrorCode::kAllocation for a
 *   CUDA allocation error) when an error of earlier device calls is
 *   pending (nothing is launched), or when the launch or the work has
 *   failed by the time ParallelFor checks (the work may have started; see
 *   Launched).
 * @ingroup imce_foundation
 */
template <class F>
Launched ParallelFor(MemorySpace space, index_t n,
                     std::initializer_list<ViewSpace> views, F f) noexcept {
  if (n < 0) {
    return Launched(Status(ErrorCode::kInvalidArgument,
                           "a loop length must not be negative"));
  }
  Status checked = internal_parallel::CheckSpaces(space, views);
  if (!checked.ok()) {
    return Launched(std::move(checked));
  }
  if (space == MemorySpace::kHost) {
    for (index_t i = 0; i < n; ++i) {
      f(i);
    }
    return Launched(Status::Ok());
  }
#ifdef __CUDACC__
  if (n == 0) {
    return Launched(Status::Ok());
  }
  Status pending = internal_parallel::TakeLastError();
  if (!pending.ok()) {
    return Launched(std::move(pending));
  }
  constexpr index_t kBlock = 256;
  constexpr index_t kMaximumBlocks = index_t{1} << 20;
  const index_t needed = 1 + ((n - 1) / kBlock);  // n > 0; cannot overflow
  const auto blocks =
      static_cast<unsigned>(needed < kMaximumBlocks ? needed : kMaximumBlocks);
  internal_parallel::ForKernel<<<blocks, static_cast<unsigned>(kBlock)>>>(n, f);
  return Launched(internal_parallel::TakeLastError());
#else
  return Launched(Status(ErrorCode::kUnavailable,
                         "device work needs a translation unit compiled by "
                         "the device compiler"));
#endif
}

/**
 * @brief The sum @f$\sum_{i=0}^{n-1} f(i)@f$, evaluated in `space`.
 *
 * The order of the additions is unspecified (on the host it is ascending
 * `i`); a sum that rounds may differ between spaces and between device
 * runs. Completes before it returns: the device is synchronised when the
 * sum is copied back, so an error of the work is reported here. The
 * requirements on `views` and `f` are those of ParallelFor.
 * @tparam F A callable taking an index_t and returning a double.
 * @param[in] space Where to evaluate.
 * @param[in] n Number of terms.
 * @param[in] views The views `f` uses.
 * @param[in] f The term.
 * @return The sum (0 for `n == 0`), or the failures of ParallelFor (for
 *   the device in a translation unit not compiled by the device compiler,
 *   ErrorCode::kUnavailable before anything is allocated), of
 *   CreateBuffer() and of Copy().
 * @ingroup imce_foundation
 */
template <class F>
[[nodiscard]] Result<double> ParallelReduce(
    MemorySpace space, index_t n, std::initializer_list<ViewSpace> views,
    F f) noexcept {
  if (n < 0) {
    return Status(ErrorCode::kInvalidArgument,
                  "a sum length must not be negative");
  }
  Status checked = internal_parallel::CheckSpaces(space, views);
  if (!checked.ok()) {
    return checked;
  }
  if (space == MemorySpace::kHost) {
    double sum = 0.0;
    for (index_t i = 0; i < n; ++i) {
      sum += f(i);
    }
    return sum;
  }
#ifdef __CUDACC__
  // Both buffers exist before the launch, so that no failure after it
  // returns while the work may still read the caller's views.
  Result<Buffer<double>> host = CreateBuffer<double>(MemorySpace::kHost, 1);
  if (!host.ok()) {
    return host.status();
  }
  Result<Buffer<double>> partial = CreateBuffer<double>(space, 1);
  if (!partial.ok()) {
    return partial.status();
  }
  const View<double> total = partial->view();
  const Launched launched =
      ParallelFor(space, n, {total}, [=] IMCE_HOST_DEVICE(index_t i) mutable {
        // mutable: `f` may have a non-const call operator, as on the host.
        internal_parallel::AtomicAdd(total.data(), f(i));
      });
  if (!launched.ok()) {
    // A launch error may come from work that has started: wait for it.
    static_cast<void>(Fence(space));
    return launched.status();
  }
  Status copied = Copy(*partial, *host);
  if (!copied.ok()) {
    return copied;
  }
  return host->view()[0];
#else
  return Status(ErrorCode::kUnavailable,
                "device work needs a translation unit compiled by the device "
                "compiler");
#endif
}

/**
 * @brief The fixed primitive @f$\mathrm{out}_i = a x_i + b y_i@f$,
 *   executed in the space of `out`.
 *
 * Like ParallelFor, a device call may return before the work completes, and
 * the memory behind the views must stay allocated until it has. `out` may
 * be exactly `x` or `y` (the same elements) or share no memory with them;
 * a partial overlap is refused.
 * @param[in] a Coefficient of `x`.
 * @param[in] x First operand.
 * @param[in] b Coefficient of `y`.
 * @param[in] y Second operand.
 * @param[out] out The result.
 * @return As ParallelFor; ErrorCode::kShape when the sizes differ;
 *   ErrorCode::kInvalidArgument when `out` partially overlaps `x` or `y`.
 * @ingroup imce_foundation
 */
inline Launched LinearCombination(double a, View<double> x, double b,
                                  View<double> y, View<double> out) noexcept {
  if (x.size() != out.size() || y.size() != out.size()) {
    return Launched(Status(ErrorCode::kShape,
                           "a linear combination needs views of equal size"));
  }
  if (internal_parallel::OverlapsShifted(out, x) ||
      internal_parallel::OverlapsShifted(out, y)) {
    return Launched(Status(ErrorCode::kInvalidArgument,
                           "the output of a linear combination partially "
                           "overlaps an operand"));
  }
  return ParallelFor(
      out.space(), out.size(), {x, y, out},
      [=] IMCE_HOST_DEVICE(index_t i) { out[i] = (a * x[i]) + (b * y[i]); });
}

#ifdef __CUDACC__
}  // namespace device_compiled
#else
}  // namespace host_compiled
#endif

}  // namespace imce

#endif  // IMCE_FOUNDATION_RUNTIME_PARALLEL_H_
