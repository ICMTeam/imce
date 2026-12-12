// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief ParallelFor, ParallelReduce and LinearCombination: work executed
 *   in a memory space (ADR 0012).
 *
 * Device work is launched only from translation units compiled by the
 * device compiler (nvcc, in a build configured with IMCE_RUNTIME_CUDA). In
 * any other translation unit a device request returns
 * ErrorCode::kUnavailable. The definitions below therefore differ between
 * the two kinds of translation unit; they live in an inline namespace named
 * after the kind, so the two never define the same entity.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_RUNTIME_PARALLEL_H_
#define IMCE_FOUNDATION_RUNTIME_PARALLEL_H_

#include <initializer_list>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/annotations.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"

namespace imce {
namespace detail {

/**
 * @brief Checks that work may execute in `space` on the listed views.
 * @param[in] space The execution space.
 * @param[in] views The spaces of the views the work reads or writes.
 * @return OK; ErrorCode::kMemoryAccess when a view is not in `space`;
 *   ErrorCode::kUnavailable for the device when DeviceAvailable() is false.
 * @ingroup imce_foundation
 */
[[nodiscard]] Status CheckSpaces(
    MemorySpace space, std::initializer_list<ViewSpace> views) noexcept;

/**
 * @brief The status of the last device launch: OK, or
 *   ErrorCode::kProvider (provider `cuda`) for a launch error.
 * @return The status; OK in a build without the device.
 * @ingroup imce_foundation
 */
[[nodiscard]] Status LaunchStatus() noexcept;

#ifdef __CUDACC__
template <class F>
__global__ void ForKernel(index_t n, F f) {
  const index_t stride = static_cast<index_t>(gridDim.x) * blockDim.x;
  for (index_t i = static_cast<index_t>(blockIdx.x) * blockDim.x + threadIdx.x;
       i < n; i += stride) {
    f(i);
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

}  // namespace detail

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
 * in an unspecified order and ParallelFor returns before they complete:
 * Fence() waits for them and reports their errors. `f` must not throw (the
 * process terminates if it does). In a translation unit compiled by the
 * device compiler, `f` must be annotated IMCE_HOST_DEVICE, whatever
 * `space` is, and capture only values and views.
 * @tparam F A callable taking an index_t.
 * @param[in] space Where to execute.
 * @param[in] n Number of indices.
 * @param[in] views The views `f` uses.
 * @param[in] f The loop body.
 * @return OK when the work was launched (device) or done (host);
 *   ErrorCode::kInvalidArgument when `n` is negative;
 *   ErrorCode::kMemoryAccess when a listed view is not in `space`;
 *   ErrorCode::kUnavailable for the device when DeviceAvailable() is false
 *   or this translation unit was not compiled by the device compiler;
 *   ErrorCode::kProvider (provider `cuda`) when the launch fails.
 * @ingroup imce_foundation
 */
template <class F>
[[nodiscard]] Status ParallelFor(MemorySpace space, index_t n,
                                 std::initializer_list<ViewSpace> views,
                                 F f) noexcept {
  if (n < 0) {
    return Status(ErrorCode::kInvalidArgument,
                  "a loop length must not be negative");
  }
  Status checked = detail::CheckSpaces(space, views);
  if (!checked.ok()) {
    return checked;
  }
  if (space == MemorySpace::kHost) {
    for (index_t i = 0; i < n; ++i) {
      f(i);
    }
    return Status::Ok();
  }
#ifdef __CUDACC__
  if (n == 0) {
    return Status::Ok();
  }
  constexpr index_t kBlock = 256;
  constexpr index_t kMaximumBlocks = index_t{1} << 20;
  const index_t needed = (n + kBlock - 1) / kBlock;
  const auto blocks =
      static_cast<unsigned>(needed < kMaximumBlocks ? needed : kMaximumBlocks);
  detail::ForKernel<<<blocks, static_cast<unsigned>(kBlock)>>>(n, f);
  return detail::LaunchStatus();
#else
  return Status(ErrorCode::kUnavailable,
                "device work needs a translation unit compiled by the device "
                "compiler");
#endif
}

/**
 * @brief The sum `f(0) + ... + f(n - 1)`, evaluated in `space`.
 *
 * The order of the additions is unspecified (on the host it is ascending
 * `i`); a sum that rounds may differ between spaces and between device
 * runs. Completes before it returns: the device is synchronised when the
 * sum is copied back. The requirements on `views` and `f` are those of
 * ParallelFor.
 * @tparam F A callable taking an index_t and returning a double.
 * @param[in] space Where to evaluate.
 * @param[in] n Number of terms.
 * @param[in] views The views `f` uses.
 * @param[in] f The term.
 * @return The sum (0 for `n == 0`), or the failures of ParallelFor, of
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
  Status checked = detail::CheckSpaces(space, views);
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
  Result<Buffer<double>> partial = CreateBuffer<double>(space, 1);
  if (!partial.ok()) {
    return partial.status();
  }
  const View<double> total = partial->view();
  Status launched =
      ParallelFor(space, n, {total}, [=] IMCE_HOST_DEVICE(index_t i) {
        detail::AtomicAdd(total.data(), f(i));
      });
  if (!launched.ok()) {
    return launched;
  }
  Result<Buffer<double>> host = CreateBuffer<double>(MemorySpace::kHost, 1);
  if (!host.ok()) {
    return host.status();
  }
  Status copied = Copy(*partial, *host);
  if (!copied.ok()) {
    return copied;
  }
  return host->view()[0];
}

/**
 * @brief The fixed primitive `out[i] = a * x[i] + b * y[i]`, executed in
 *   the space of `out`.
 *
 * Like ParallelFor, a device call returns before the work completes.
 * @param[in] a Coefficient of `x`.
 * @param[in] x First operand.
 * @param[in] b Coefficient of `y`.
 * @param[in] y Second operand.
 * @param[out] out The result; may be `x` or `y`.
 * @return OK; ErrorCode::kShape when the sizes differ; otherwise the
 *   failures of ParallelFor.
 * @ingroup imce_foundation
 */
[[nodiscard]] inline Status LinearCombination(double a, View<double> x,
                                              double b, View<double> y,
                                              View<double> out) noexcept {
  if (x.size() != out.size() || y.size() != out.size()) {
    return Status(ErrorCode::kShape,
                  "a linear combination needs views of equal size");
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
