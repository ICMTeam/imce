// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief ParallelFor and ParallelReduce over an ExecutionContext and a
 *   Range of rank 1 to 3 (execution model 2).
 *
 * The loop body is written once and runs on the host (serially or on
 * OpenMP threads) and on the device, as the context says. As in
 * parallel.h, device work is launched only from translation units compiled
 * by the device compiler, and OpenMP threads run only in translation units
 * compiled with OpenMP (a build with IMCE_WITH_OPENMP). The definitions
 * therefore differ between four kinds of translation unit; they live in
 * an inline namespace named after the kind (`exec2_<host|device>_<serial|
 * openmp>`), so no two kinds define the same entity. A caller that is
 * itself inline or a template, in a header included by several kinds,
 * is defined out of line in one translation unit (see parallel.h).
 *
 * **Reproducible reductions.** With Determinism::kReproducible (the
 * default), ParallelReduce evaluates the terms in a fixed pattern that
 * depends only on the number @f$n@f$ of terms: the positions are cut into
 * chunks of kReduceChunk = 2048 consecutive positions; in a chunk, lane
 * @f$t \in [0, 256)@f$ joins the terms at positions @f$t, t + 256, \dots,
 * t + 1792@f$ of the chunk in this order, starting from the identity; the
 * 256 lanes are joined by halving (lane @f$t@f$ takes lane @f$t + s@f$ for
 * @f$s = 128, 64, \dots, 1@f$); and the chunk results are joined by
 * pairing (element @f$j@f$ takes the join of elements @f$2j@f$ and
 * @f$2j + 1@f$, an odd last one carried, until one remains). The host,
 * with or without OpenMP and for every number of threads, and the device
 * follow this pattern, so a reproducible reduction gives the same bits
 * everywhere for the same terms (terms computed by different compilers
 * can differ, for example by contraction into fused multiply-adds).
 *
 * **Bound.** For a floating-point SumReducer of @f$n@f$ finite terms
 * @f$x_i@f$ with @f$(n - 1) u < 1@f$, where @f$u@f$ is the unit roundoff of
 * the type (@f$n \le 2^{53}@f$ for double, @f$n \le 2^{24}@f$ for float),
 * and no overflow in any partial sum, the result in any order, so in any
 * context, is within @f$\gamma_{n-1} \sum_i |x_i|@f$ of the exact sum,
 * where @f$\gamma_k = k u / (1 - k u)@f$ (Higham, Accuracy and Stability
 * of Numerical Algorithms, 2nd ed., section 4.2); two contexts therefore
 * agree within twice that. No bound is stated for more terms. MinReducer,
 * MaxReducer, ArgMinReducer, ArgMaxReducer, integer sums without overflow
 * and exact user joins give the same result in every context.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_RUNTIME_EXEC2_EXECUTE_H_
#define IMCE_FOUNDATION_RUNTIME_EXEC2_EXECUTE_H_

#include <initializer_list>
#include <utility>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/annotations.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/exec2/context.h"
#include "imce/foundation/runtime/exec2/range.h"
#include "imce/foundation/runtime/exec2/reducers.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/runtime/parallel.h"

namespace imce {

/**
 * @brief Lanes per chunk of a reproducible reduction (see the file
 *   description); also the threads of a device block.
 * @ingroup imce_foundation
 */
inline constexpr int kReduceLanes = 256;

/**
 * @brief Positions per chunk of a reproducible reduction: 8 per lane.
 * @ingroup imce_foundation
 */
inline constexpr index_t kReduceChunk = index_t{8} * kReduceLanes;

#if defined(__CUDACC__) && defined(_OPENMP)
inline namespace exec2_device_openmp {
#elif defined(__CUDACC__)
inline namespace exec2_device_serial {
#elif defined(_OPENMP)
inline namespace exec2_host_openmp {
#else
/**
 * @brief The definitions of a translation unit compiled neither by the
 *   device compiler nor with OpenMP; see the file description.
 * @ingroup imce_foundation
 */
inline namespace exec2_host_serial {
#endif

/**
 * @brief The host backend that work requested in this translation unit
 *   uses for `backend`.
 * @param[in] backend The requested backend.
 * @return HostBackend::kOpenMP or HostBackend::kSerial for
 *   HostBackend::kAutomatic, by whether this translation unit is compiled
 *   with OpenMP; `backend` otherwise.
 * @ingroup imce_foundation
 */
[[nodiscard]] constexpr HostBackend ResolveHostBackend(
    HostBackend backend) noexcept {
  if (backend != HostBackend::kAutomatic) {
    return backend;
  }
#ifdef _OPENMP
  return HostBackend::kOpenMP;
#else
  return HostBackend::kSerial;
#endif
}

namespace internal_exec2_execute {

/**
 * @brief Calls `f` with the components of `index`.
 * @param[in] f The loop body.
 * @param[in] index The multi-index.
 * @return What `f` returns.
 * @ingroup imce_foundation
 */
template <int Rank, class F>
IMCE_HOST_DEVICE inline decltype(auto) Call(F& f,
                                            const MultiIndex<Rank>& index) {
  if constexpr (Rank == 1) {
    return f(index[0]);
  } else if constexpr (Rank == 2) {
    return f(index[0], index[1]);
  } else {
    return f(index[0], index[1], index[2]);
  }
}

/**
 * @brief The checks every call makes before it uses its arguments.
 * @param[in] context The context.
 * @param[in] range The range.
 * @param[in] views The spaces of the views the work uses.
 * @return The size of the range, or the first failure: of the context
 *   (internal_exec2::CheckContext()), of the range (Range::Size()), of the
 *   views (ErrorCode::kMemoryAccess), and ErrorCode::kUnavailable for
 *   OpenMP requested where it is not compiled in.
 * @ingroup imce_foundation
 */
template <int Rank>
[[nodiscard]] Result<index_t> Check(
    const ExecutionContext& context, const Range<Rank>& range,
    std::initializer_list<ViewSpace> views) noexcept {
  Status checked = internal_exec2::CheckContext(context);
  if (!checked.ok()) {
    return checked;
  }
  Result<index_t> size = range.Size();
  if (!size.ok()) {
    return size;
  }
  // A fresh variable: nvcc warns about an assignment of a [[nodiscard]]
  // type whose result is unused.
  Status spaces = internal_parallel::CheckSpaces(context.space(), views);
  if (!spaces.ok()) {
    return spaces;
  }
#ifndef _OPENMP
  if (context.space() == MemorySpace::kHost &&
      context.host_backend() == HostBackend::kOpenMP) {
    return Status(ErrorCode::kUnavailable,
                  "OpenMP is not compiled into this translation unit");
  }
#endif
  return size;
}

/**
 * @brief Runs `body(p)` for every position `p` in [0, n) on the host.
 * @param[in] context The host context.
 * @param[in] n The number of positions.
 * @param[in] body The body; with OpenMP it runs on several threads at once.
 * @ingroup imce_foundation
 */
template <class Body>
void HostPositions(const ExecutionContext& context, index_t n, Body& body) {
#ifdef _OPENMP
  if (ResolveHostBackend(context.host_backend()) == HostBackend::kOpenMP) {
    const int threads = context.threads();
    if (threads > 0) {
#pragma omp parallel for schedule(static) num_threads(threads)
      for (index_t p = 0; p < n; ++p) {
        body(p);
      }
    } else {
#pragma omp parallel for schedule(static)
      for (index_t p = 0; p < n; ++p) {
        body(p);
      }
    }
    return;
  }
#else
  static_cast<void>(context);
#endif
  for (index_t p = 0; p < n; ++p) {
    body(p);
  }
}

/**
 * @brief The partial value of one chunk of a reproducible reduction, in
 *   the device's pattern (see the file description).
 * @param[in] range The range.
 * @param[in] n Its size.
 * @param[in] reducer The reducer.
 * @param[in] f The loop body.
 * @param[in] chunk The chunk, in [0, ceil(n / kReduceChunk)).
 * @return The join of the chunk's terms.
 * @ingroup imce_foundation
 */
template <int Rank, Reducer R, class F>
[[nodiscard]] typename R::value_type HostChunk(const Range<Rank>& range,
                                               index_t n, const R& reducer,
                                               F& f, index_t chunk) {
  using Value = typename R::value_type;
  Value lanes[kReduceLanes];  // NOLINT(modernize-avoid-c-arrays)
  const index_t first = chunk * kReduceChunk;
  const index_t remaining = n - first;
  for (Value& lane : lanes) {
    lane = reducer.Identity();
  }
  for (index_t offset = 0; offset < kReduceChunk && offset < remaining;
       ++offset) {
    const index_t position = first + offset;
    const auto lane = static_cast<int>(offset % kReduceLanes);
    lanes[lane] = reducer.Join(
        lanes[lane], reducer.Lift(Call(f, range.Unravel(position)), position));
  }
  for (int stride = kReduceLanes / 2; stride > 0; stride /= 2) {
    for (int lane = 0; lane < stride; ++lane) {
      lanes[lane] = reducer.Join(lanes[lane], lanes[lane + stride]);
    }
  }
  return lanes[0];
}

/**
 * @brief Joins `count` chunk results by pairing (see the file
 *   description), in place.
 * @param[in] reducer The reducer.
 * @param[in,out] partials The chunk results, in chunk order.
 * @param[in] count Their number.
 * @return The join; the identity for `count == 0`.
 * @ingroup imce_foundation
 */
template <Reducer R>
[[nodiscard]] typename R::value_type JoinChunks(
    const R& reducer, typename R::value_type* partials, index_t count) {
  if (count == 0) {
    return reducer.Identity();
  }
  while (count > 1) {
    const index_t half = count / 2;
    for (index_t j = 0; j < half; ++j) {
      partials[j] = reducer.Join(partials[2 * j], partials[(2 * j) + 1]);
    }
    if (count % 2 == 1) {
      partials[half] = partials[count - 1];
    }
    count = half + (count % 2);
  }
  return partials[0];
}

/**
 * @brief The number of chunks of a reduction of `n` terms.
 * @param[in] n The number of terms, nonnegative.
 * @return ceil(n / kReduceChunk).
 * @ingroup imce_foundation
 */
[[nodiscard]] constexpr index_t ChunkCount(index_t n) noexcept {
  return n == 0 ? 0 : 1 + ((n - 1) / kReduceChunk);
}

/**
 * @brief A reproducible reduction on the host.
 * @param[in] context The host context.
 * @param[in] range The range.
 * @param[in] n Its size.
 * @param[in] reducer The reducer.
 * @param[in] f The loop body.
 * @return The result, or the failure to allocate the chunk results.
 * @ingroup imce_foundation
 */
template <int Rank, Reducer R, class F>
[[nodiscard]] Result<typename R::value_type> HostReproducible(
    const ExecutionContext& context, const Range<Rank>& range, index_t n,
    const R& reducer, F& f) noexcept {
  using Value = typename R::value_type;
  const index_t chunks = ChunkCount(n);
  Result<Buffer<Value>> partials =
      CreateBuffer<Value>(MemorySpace::kHost, chunks);
  if (!partials.ok()) {
    return partials.status();
  }
  Value* data = partials->view().data();
  auto chunk = [&](index_t c) { data[c] = HostChunk(range, n, reducer, f, c); };
  HostPositions(context, chunks, chunk);
  return JoinChunks(reducer, data, chunks);
}

/**
 * @brief A reduction on the host in an order that may depend on the
 *   threads: in ascending order serially; with OpenMP, each thread joins
 *   a contiguous block and the blocks are joined in the order the threads
 *   finish.
 * @param[in] context The host context.
 * @param[in] range The range.
 * @param[in] n Its size.
 * @param[in] reducer The reducer.
 * @param[in] f The loop body.
 * @return The result.
 * @ingroup imce_foundation
 */
template <int Rank, Reducer R, class F>
[[nodiscard]] typename R::value_type HostUnordered(
    const ExecutionContext& context, const Range<Rank>& range, index_t n,
    const R& reducer, F& f) noexcept {
  using Value = typename R::value_type;
  Value total = reducer.Identity();
#ifdef _OPENMP
  if (ResolveHostBackend(context.host_backend()) == HostBackend::kOpenMP) {
    // Each thread joins its static block of positions; the blocks are
    // joined in the order the threads reach the critical section.
    auto region = [&] {
      Value local = reducer.Identity();
#pragma omp for schedule(static) nowait
      for (index_t p = 0; p < n; ++p) {
        local = reducer.Join(local, reducer.Lift(Call(f, range.Unravel(p)), p));
      }
#pragma omp critical(imce_exec2_unordered)
      total = reducer.Join(total, local);
    };
    const int threads = context.threads();
    if (threads > 0) {
#pragma omp parallel num_threads(threads)
      region();
    } else {
#pragma omp parallel
      region();
    }
    return total;
  }
#else
  static_cast<void>(context);
#endif
  for (index_t p = 0; p < n; ++p) {
    total = reducer.Join(total, reducer.Lift(Call(f, range.Unravel(p)), p));
  }
  return total;
}

#ifdef __CUDACC__
/**
 * @brief Runs `f` at every position of `range` (of size `n`).
 * @ingroup imce_foundation
 */
template <int Rank, class F>
__global__ void ForKernel(Range<Rank> range, index_t n, F f) {
  const index_t stride = static_cast<index_t>(gridDim.x) * blockDim.x;
  index_t p = (static_cast<index_t>(blockIdx.x) * blockDim.x) + threadIdx.x;
  // Stops before an increment would reach n, so that p + stride never
  // overflows.
  while (p < n) {
    Call(f, range.Unravel(p));
    if (n - p <= stride) {
      break;
    }
    p += stride;
  }
}

/**
 * @brief Writes the result of each chunk of a reproducible reduction to
 *   `partials` (one block of kReduceLanes threads per chunk at a time).
 * @ingroup imce_foundation
 */
template <int Rank, class R, class F>
__global__ void ReduceKernel(Range<Rank> range, index_t n, index_t chunks,
                             R reducer, F f, typename R::value_type* partials) {
  using Value = typename R::value_type;
  __shared__ Value lanes[kReduceLanes];
  const int lane = static_cast<int>(threadIdx.x);
  for (index_t chunk = blockIdx.x; chunk < chunks; chunk += gridDim.x) {
    const index_t first = chunk * kReduceChunk;
    const index_t remaining = n - first;
    Value value = reducer.Identity();
    for (index_t offset = lane; offset < kReduceChunk && offset < remaining;
         offset += kReduceLanes) {
      const index_t position = first + offset;
      value = reducer.Join(
          value, reducer.Lift(Call(f, range.Unravel(position)), position));
    }
    lanes[lane] = value;
    __syncthreads();
    for (int stride = kReduceLanes / 2; stride > 0; stride /= 2) {
      if (lane < stride) {
        lanes[lane] = reducer.Join(lanes[lane], lanes[lane + stride]);
      }
      __syncthreads();
    }
    if (lane == 0) {
      partials[chunk] = lanes[0];
    }
    __syncthreads();
  }
}

/**
 * @brief The number of blocks for `count` units of work, at most 2^20.
 * @ingroup imce_foundation
 */
constexpr unsigned BlocksFor(index_t count) noexcept {
  constexpr index_t kMaximumBlocks = index_t{1} << 20;
  return static_cast<unsigned>(count < kMaximumBlocks ? count : kMaximumBlocks);
}
#endif

}  // namespace internal_exec2_execute

/**
 * @brief Runs `f` at every multi-index of `range` in `context`.
 *
 * `f` takes one index_t per dimension (`f(i)`, `f(i, j)` or `f(i, j, k)`).
 * Every View it reads or writes must be listed in `views` and be in the
 * context's space. On the host the calls complete before ParallelFor
 * returns: serially in row-major order, or on OpenMP threads, which call
 * the same `f` concurrently (so `f` must not modify shared state without
 * synchronisation).
 * On the device they run concurrently in an unspecified order on the
 * context's stream, and ParallelFor may return before they complete:
 * Fence(context) waits for them and reports their errors. `f` must not
 * throw. In a translation unit compiled by the device compiler, `f` must
 * be annotated IMCE_HOST_DEVICE and capture only values and views.
 * @tparam Rank The rank of the range.
 * @tparam F The loop body.
 * @param[in] context Where and how to run.
 * @param[in] range The multi-indices.
 * @param[in] views The views `f` uses.
 * @param[in] f The loop body.
 * @return Accepted (Launched::ok()) when the work was done (host) or
 *   enqueued (device; nothing for an empty range); otherwise the failures
 *   of the context, the range and the views (in this order; see
 *   internal_exec2_execute::Check()), ErrorCode::kUnavailable for device
 *   work requested from a translation unit not compiled by the device
 *   compiler, and the CUDA errors of ParallelFor of parallel.h.
 * @ingroup imce_foundation
 */
template <int Rank, class F>
Launched ParallelFor(const ExecutionContext& context, const Range<Rank>& range,
                     std::initializer_list<ViewSpace> views, F f) noexcept {
  const Result<index_t> size =
      internal_exec2_execute::Check(context, range, views);
  if (!size.ok()) {
    return Launched(size.status());
  }
  const index_t n = *size;
  if (context.space() == MemorySpace::kHost) {
    auto body = [&](index_t p) {
      internal_exec2_execute::Call(f, range.Unravel(p));
    };
    internal_exec2_execute::HostPositions(context, n, body);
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
  const index_t needed = 1 + ((n - 1) / kBlock);
  internal_exec2_execute::ForKernel<<<
      internal_exec2_execute::BlocksFor(needed), static_cast<unsigned>(kBlock),
      0, static_cast<cudaStream_t>(context.native_stream())>>>(range, n, f);
  return Launched(internal_parallel::TakeLastError());
#else
  return Launched(Status(ErrorCode::kUnavailable,
                         "device work needs a translation unit compiled by "
                         "the device compiler"));
#endif
}

/**
 * @brief Reduces the terms `f(index)` over every multi-index of `range`
 *   with `reducer`, in `context`.
 *
 * `f` returns the term of a multi-index (convertible to
 * `R::input_type`); the requirements on `f` and `views` are those of
 * ParallelFor. The order of the joins follows the context's Determinism
 * (see the file description, which also states the bound between
 * contexts). Completes before it returns: on the device the chunk results
 * are copied to the host, which waits for all device work (Copy()), and
 * joined there; an error of the work is reported here.
 * @tparam Rank The rank of the range.
 * @tparam R A Reducer; for the device, `sizeof(R::value_type)` must be at
 *   most 128 bytes (the lanes are in shared memory).
 * @tparam F The loop body.
 * @param[in] context Where and how to run.
 * @param[in] range The multi-indices.
 * @param[in] views The views `f` uses.
 * @param[in] reducer The reducer.
 * @param[in] f The term.
 * @return The result (the reducer's identity for an empty range), or the
 *   failures of ParallelFor, of CreateBuffer() (the chunk results; for the
 *   device in a translation unit not compiled by the device compiler,
 *   ErrorCode::kUnavailable before anything is allocated) and of Copy().
 * @ingroup imce_foundation
 */
template <int Rank, Reducer R, class F>
[[nodiscard]] Result<typename R::value_type> ParallelReduce(
    const ExecutionContext& context, const Range<Rank>& range,
    std::initializer_list<ViewSpace> views, R reducer, F f) noexcept {
  const Result<index_t> size =
      internal_exec2_execute::Check(context, range, views);
  if (!size.ok()) {
    return size.status();
  }
  const index_t n = *size;
  if (context.space() == MemorySpace::kHost) {
    if (context.determinism() == Determinism::kReproducible) {
      return internal_exec2_execute::HostReproducible(context, range, n,
                                                      reducer, f);
    }
    return internal_exec2_execute::HostUnordered(context, range, n, reducer, f);
  }
#ifdef __CUDACC__
  using Value = typename R::value_type;
  static_assert(sizeof(Value) <= 128,
                "a device reduction's value_type must fit 128 bytes");
  const index_t chunks = internal_exec2_execute::ChunkCount(n);
  if (chunks == 0) {
    return reducer.Identity();
  }
  // Both buffers exist before the launch, so that no failure after it
  // returns while the work may still read the caller's views.
  Result<Buffer<Value>> host = CreateBuffer<Value>(MemorySpace::kHost, chunks);
  if (!host.ok()) {
    return host.status();
  }
  Result<Buffer<Value>> partials =
      CreateBuffer<Value>(MemorySpace::kDevice, chunks);
  if (!partials.ok()) {
    return partials.status();
  }
  Status pending = internal_parallel::TakeLastError();
  if (!pending.ok()) {
    return pending;
  }
  internal_exec2_execute::
      ReduceKernel<<<internal_exec2_execute::BlocksFor(chunks),
                     static_cast<unsigned>(kReduceLanes), 0,
                     static_cast<cudaStream_t>(context.native_stream())>>>(
          range, n, chunks, reducer, f, partials->view().data());
  Status launched = internal_parallel::TakeLastError();
  if (!launched.ok()) {
    // A launch error may come from work that has started: wait for it.
    static_cast<void>(Fence(context));
    return launched;
  }
  Status copied = Copy(*partials, *host);
  if (!copied.ok()) {
    return copied;
  }
  return internal_exec2_execute::JoinChunks(reducer, host->view().data(),
                                            chunks);
#else
  return Status(ErrorCode::kUnavailable,
                "device work needs a translation unit compiled by the device "
                "compiler");
#endif
}

#if defined(__CUDACC__) && defined(_OPENMP)
}  // namespace exec2_device_openmp
#elif defined(__CUDACC__)
}  // namespace exec2_device_serial
#elif defined(_OPENMP)
}  // namespace exec2_host_openmp
#else
}  // namespace exec2_host_serial
#endif

}  // namespace imce

#endif  // IMCE_FOUNDATION_RUNTIME_EXEC2_EXECUTE_H_
