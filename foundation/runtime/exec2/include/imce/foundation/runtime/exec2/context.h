// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief The execution context of execution model 2: where work runs (the
 *   host's threads or a device and its stream), whether reductions are
 *   reproducible, and the processes that share the work.
 *
 * The context is passed to every ParallelFor and ParallelReduce of
 * execution model 2, so that a later version can add devices other than
 * device 0, and processes other than the calling one (distributed
 * memory), as values of the context, without changing the calls. In this
 * version a context names device 0 or the host and the one calling
 * process; other devices are refused when the work is requested.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_RUNTIME_EXEC2_CONTEXT_H_
#define IMCE_FOUNDATION_RUNTIME_EXEC2_CONTEXT_H_

#include <cstdint>
#include <string_view>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/runtime/memory_space.h"

namespace imce {

/**
 * @brief Whether a reduction must give the same bits on every call.
 * @ingroup imce_foundation
 */
enum class Determinism : std::uint8_t {
  /**
   * The result depends only on the range, the reducer and the terms: the
   * same on every run, for every number of host threads, with and without
   * OpenMP, and on the device (see ParallelReduce). The default.
   */
  kReproducible = 0,
  /**
   * The order of the joins may depend on the number of host threads; on
   * the device it is the order of kReproducible.
   */
  kUnordered = 1,
};

/**
 * @brief How host work is run.
 * @ingroup imce_foundation
 */
enum class HostBackend : std::uint8_t {
  /**
   * OpenMP when the translation unit that requests the work is compiled
   * with OpenMP (a build with IMCE_WITH_OPENMP), else kSerial. The
   * default.
   */
  kAutomatic = 0,
  /** On the calling thread, in ascending order. */
  kSerial = 1,
  /** On OpenMP threads; refused where OpenMP is not compiled in. */
  kOpenMP = 2,
};

/**
 * @brief The lower-case name of a host backend.
 * @param[in] backend The backend.
 * @return `"automatic"`, `"serial"` or `"openmp"`.
 * @ingroup imce_foundation
 */
[[nodiscard]] constexpr std::string_view HostBackendName(
    HostBackend backend) noexcept {
  switch (backend) {
    case HostBackend::kAutomatic:
      return "automatic";
    case HostBackend::kSerial:
      return "serial";
    case HostBackend::kOpenMP:
      return "openmp";
  }
  return "unknown";
}

/**
 * @brief The processes that share a piece of work, and this process's
 *   place among them.
 *
 * In this version the only group is the calling process alone
 * (Self()): ParallelReduce reduces over the terms of this process, which
 * is the reduction over the group. A later version may add groups of
 * several processes; a reduction over such a group would then combine the
 * results of its processes, with no change to the call.
 * @ingroup imce_foundation
 */
class ProcessGroup {
 public:
  /**
   * @brief The group of the calling process alone.
   * @return The group of size 1 in which this process has rank 0.
   */
  [[nodiscard]] static constexpr ProcessGroup Self() noexcept {
    return ProcessGroup();
  }
  /**
   * @brief The number of processes.
   * @return 1 in this version.
   */
  [[nodiscard]] constexpr int size() const noexcept { return size_; }
  /**
   * @brief This process's rank in the group.
   * @return 0 in this version.
   */
  [[nodiscard]] constexpr int rank() const noexcept { return rank_; }

 private:
  constexpr ProcessGroup() noexcept = default;
  int size_ = 1;
  int rank_ = 0;
};

class Stream;

namespace internal_exec2 {

/**
 * @brief Makes a Stream from a native stream, for CreateStream().
 * @ingroup imce_foundation
 */
struct StreamAccess {
  /**
   * @brief The Stream owning `native` on `device`.
   * @param[in] device The device ordinal.
   * @param[in] native The native stream, now owned by the result.
   * @return The stream.
   */
  static Stream Make(int device, void* native) noexcept;
};

}  // namespace internal_exec2

/**
 * @brief Where and how work of execution model 2 runs.
 *
 * A value: copying it copies the description, not a resource. A device
 * context refers to a Stream (or the default stream), which must outlive
 * the work enqueued on it. Its device is checked when work is requested:
 * ParallelFor, ParallelReduce and Fence refuse a device other than 0, or a
 * device context when there is no device, with ErrorCode::kUnavailable.
 * @ingroup imce_foundation
 */
class ExecutionContext {
 public:
  /**
   * @brief Host work.
   * @param[in] backend How to run it.
   * @param[in] threads The number of OpenMP threads; 0 for OpenMP's
   *   default. Only OpenMP uses it; a negative number is refused when work
   *   is requested (ErrorCode::kInvalidArgument).
   * @return The context, reproducible and of the calling process alone.
   */
  [[nodiscard]] static constexpr ExecutionContext Host(
      HostBackend backend = HostBackend::kAutomatic, int threads = 0) noexcept {
    return ExecutionContext(MemorySpace::kHost, 0, nullptr, backend, threads);
  }
  /**
   * @brief Device work on the default stream of `device`.
   *
   * Work on the default stream is ordered with all work of foundation.runtime
   * (which uses that stream) and Fence() waits for all device work.
   * @param[in] device The device ordinal; only 0 runs in this version.
   * @return The context, reproducible and of the calling process alone.
   */
  [[nodiscard]] static constexpr ExecutionContext Device(
      int device = 0) noexcept {
    return ExecutionContext(MemorySpace::kDevice, device, nullptr,
                            HostBackend::kAutomatic, 0);
  }
  /**
   * @brief Device work on `stream`, on the stream's device.
   *
   * Fence() of the context waits for the work on the stream only. The
   * stream is created blocking, so work on it is also ordered with the
   * default stream (CUDA's legacy default-stream semantics).
   * @param[in] stream The stream; it must outlive the work.
   * @return The context, reproducible and of the calling process alone.
   */
  [[nodiscard]] static ExecutionContext Device(const Stream& stream) noexcept;

  /**
   * @brief The same context with another determinism.
   * @param[in] determinism The determinism of reductions.
   * @return The context.
   */
  [[nodiscard]] constexpr ExecutionContext WithDeterminism(
      Determinism determinism) const noexcept {
    ExecutionContext copy = *this;
    copy.determinism_ = determinism;
    return copy;
  }

  /**
   * @brief Where the work runs and where its views must be.
   * @return MemorySpace::kHost or MemorySpace::kDevice.
   */
  [[nodiscard]] constexpr MemorySpace space() const noexcept { return space_; }
  /**
   * @brief The device ordinal of a device context.
   * @return The ordinal; 0 for a host context.
   */
  [[nodiscard]] constexpr int device() const noexcept { return device_; }
  /**
   * @brief The native stream of a device context (a `cudaStream_t`), for
   *   foundation's device code.
   * @return The stream; `nullptr` for the default stream and for the host.
   */
  [[nodiscard]] constexpr void* native_stream() const noexcept {
    return stream_;
  }
  /**
   * @brief Whether reductions are reproducible.
   * @return The determinism.
   */
  [[nodiscard]] constexpr Determinism determinism() const noexcept {
    return determinism_;
  }
  /**
   * @brief How host work is run.
   * @return The backend requested (see HostBackend).
   */
  [[nodiscard]] constexpr HostBackend host_backend() const noexcept {
    return backend_;
  }
  /**
   * @brief The number of OpenMP threads requested.
   * @return The number; 0 for OpenMP's default.
   */
  [[nodiscard]] constexpr int threads() const noexcept { return threads_; }
  /**
   * @brief The processes that share the work.
   * @return ProcessGroup::Self() in this version.
   */
  [[nodiscard]] constexpr ProcessGroup processes() const noexcept {
    return processes_;
  }

 private:
  constexpr ExecutionContext(MemorySpace space, int device, void* stream,
                             HostBackend backend, int threads) noexcept
      : space_(space),
        device_(device),
        stream_(stream),
        backend_(backend),
        threads_(threads) {}

  MemorySpace space_;
  int device_;
  void* stream_;
  HostBackend backend_;
  int threads_;
  Determinism determinism_ = Determinism::kReproducible;
  ProcessGroup processes_ = ProcessGroup::Self();
};

/**
 * @brief An owned device stream: a queue of device work, ordered within
 *   itself. Move-only; destroying it does not wait for its work, which
 *   still completes.
 * @ingroup imce_foundation
 */
class Stream {
 public:
  /** @brief Destroys the stream (see the class description). */
  ~Stream();
  /**
   * @brief Takes the stream of `other`, which becomes empty.
   * @param[in,out] other The stream to take.
   */
  Stream(Stream&& other) noexcept;
  /**
   * @brief Destroys this stream and takes the one of `other`.
   * @param[in,out] other The stream to take.
   * @return This stream.
   */
  Stream& operator=(Stream&& other) noexcept;
  Stream(const Stream&) = delete;
  Stream& operator=(const Stream&) = delete;

  /**
   * @brief The device of the stream.
   * @return The ordinal.
   */
  [[nodiscard]] int device() const noexcept { return device_; }
  /**
   * @brief The native stream (a `cudaStream_t`).
   * @return The stream; `nullptr` for a moved-from stream.
   */
  [[nodiscard]] void* native() const noexcept { return native_; }

 private:
  friend struct internal_exec2::StreamAccess;
  Stream(int device, void* native) noexcept
      : device_(device), native_(native) {}
  int device_ = 0;
  void* native_ = nullptr;
};

/**
 * @brief Creates a blocking stream on `device`.
 * @param[in] device The device ordinal; only 0 in this version.
 * @return The stream; ErrorCode::kInvalidArgument for a negative ordinal;
 *   ErrorCode::kUnavailable when there is no device or `device` is not 0;
 *   ErrorCode::kProvider (provider `cuda`) when the CUDA runtime refuses.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<Stream> CreateStream(int device = 0) noexcept;

/**
 * @brief Waits for the device work of `context` and reports its errors.
 *
 * For the host, returns at once (host work completes before ParallelFor
 * returns). For the default stream, waits for all device work, as
 * Fence(MemorySpace::kDevice); for a Stream, for the work on it.
 * @param[in] context The context.
 * @return OK; ErrorCode::kUnavailable when there is no device or the
 *   context's device is not 0; ErrorCode::kProvider (provider `cuda`) for
 *   an error of the work or of the wait.
 * @ingroup imce_foundation
 */
[[nodiscard]] Status Fence(const ExecutionContext& context) noexcept;

namespace internal_exec2 {

/**
 * @brief Checks that work may be requested in `context`: a host context
 *   with a nonnegative number of threads, or a device context on device 0
 *   when the device exists.
 * @param[in] context The context.
 * @return OK; ErrorCode::kInvalidArgument for a negative number of
 *   threads; ErrorCode::kUnavailable for a device other than 0 or no
 *   device; the CUDA error of the device query as ErrorCode::kProvider.
 * @ingroup imce_foundation
 */
[[nodiscard]] Status CheckContext(const ExecutionContext& context) noexcept;

}  // namespace internal_exec2

}  // namespace imce

#endif  // IMCE_FOUNDATION_RUNTIME_EXEC2_CONTEXT_H_
