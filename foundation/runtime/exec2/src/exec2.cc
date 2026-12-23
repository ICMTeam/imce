// SPDX-License-Identifier: Apache-2.0
// The host side of execution model 2: streams, the checks of a context and
// Fence of a context. With IMCE_RUNTIME_CUDA it calls the CUDA runtime API
// (a C interface, compiled by the host compiler); without it every device
// request returns ErrorCode::kUnavailable, through foundation.runtime's
// device check.
#include <utility>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/exec2/context.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/runtime/parallel.h"

#ifdef IMCE_RUNTIME_CUDA
#include <cuda_runtime_api.h>
#include <driver_types.h>

#include <cstdint>
#endif

namespace imce {
namespace {

#ifdef IMCE_RUNTIME_CUDA
// The status of a CUDA runtime call that returned `error`, as
// foundation.runtime reports it; the runtime's last error is taken, so that
// a later launch does not report it again.
Status CudaStatus(cudaError_t error) noexcept {
  if (error == cudaSuccess) {
    return Status::Ok();
  }
  static_cast<void>(cudaGetLastError());
  const ErrorCode code = error == cudaErrorMemoryAllocation
                             ? ErrorCode::kAllocation
                             : ErrorCode::kProvider;
  return Status(code, cudaGetErrorString(error), "cuda",
                static_cast<std::int64_t>(error));
}
#endif

// OK when device work may be requested on `device`.
Status CheckDevice(int device) noexcept {
  if (device < 0) {
    return Status(ErrorCode::kInvalidArgument,
                  "a device ordinal must not be negative");
  }
  if (device != 0) {
    return Status(ErrorCode::kUnavailable,
                  "only device 0 is supported in this version");
  }
  return internal_parallel::CheckSpaces(MemorySpace::kDevice, {});
}

}  // namespace

namespace internal_exec2 {

Status CheckContext(const ExecutionContext& context) noexcept {
  if (context.space() == MemorySpace::kHost) {
    if (context.threads() < 0) {
      return Status(ErrorCode::kInvalidArgument,
                    "a number of threads must not be negative");
    }
    return Status::Ok();
  }
  return CheckDevice(context.device());
}

Stream StreamAccess::Make(int device, void* native) noexcept {
  return Stream(device, native);
}

}  // namespace internal_exec2

ExecutionContext ExecutionContext::Device(const Stream& stream) noexcept {
  return ExecutionContext(MemorySpace::kDevice, stream.device(),
                          stream.native(), HostBackend::kAutomatic, 0);
}

Result<Stream> CreateStream(int device) noexcept {
  Status status = CheckDevice(device);
  if (!status.ok()) {
    return status;
  }
#ifdef IMCE_RUNTIME_CUDA
  cudaStream_t native = nullptr;
  status = CudaStatus(cudaStreamCreateWithFlags(&native, cudaStreamDefault));
  if (!status.ok()) {
    return status;
  }
  return internal_exec2::StreamAccess::Make(device, native);
#else
  return Status(ErrorCode::kUnavailable, "no device in this build");
#endif
}

Stream::~Stream() {
#ifdef IMCE_RUNTIME_CUDA
  if (native_ != nullptr) {
    // Returns at once; the work already on the stream still completes.
    static_cast<void>(cudaStreamDestroy(static_cast<cudaStream_t>(native_)));
  }
#endif
}

Stream::Stream(Stream&& other) noexcept
    : device_(other.device_), native_(std::exchange(other.native_, nullptr)) {}

Stream& Stream::operator=(Stream&& other) noexcept {
  if (this != &other) {
    Stream taken(std::move(other));
    std::swap(device_, taken.device_);
    std::swap(native_, taken.native_);
  }
  return *this;
}

Status Fence(const ExecutionContext& context) noexcept {
  Status status = internal_exec2::CheckContext(context);
  if (!status.ok() || context.space() == MemorySpace::kHost) {
    return status;
  }
  if (context.native_stream() == nullptr) {
    return Fence(MemorySpace::kDevice);
  }
#ifdef IMCE_RUNTIME_CUDA
  return CudaStatus(cudaStreamSynchronize(
      static_cast<cudaStream_t>(context.native_stream())));
#else
  return Status(ErrorCode::kUnavailable, "no device in this build");
#endif
}

}  // namespace imce
