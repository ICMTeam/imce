// SPDX-License-Identifier: Apache-2.0
// ADR 0012 conformance prototype: the foundation side of the execution
// interface. The only translation unit that calls the CUDA runtime.
#include "imce/adr0012/exec.h"

#include <algorithm>
#include <cstddef>
#include <initializer_list>
#include <utility>

#ifdef IMCE_ADR0012_CUDA
#include <cuda_runtime.h>
#endif

namespace imce::adr0012 {

namespace {

#ifdef IMCE_ADR0012_CUDA
Status FromCuda(cudaError_t error) {
  return error == cudaSuccess ? Status::kOk : Status::kDeviceError;
}

__global__ void LinearCombinationKernel(double a, View x, double b, View y,
                                        View out) {
  const std::size_t i =
      static_cast<std::size_t>(blockIdx.x) * blockDim.x + threadIdx.x;
  if (i < out.size) {
    out[i] = (a * x[i]) + (b * y[i]);
  }
}
#endif

}  // namespace

const char* StatusName(Status status) {
  switch (status) {
    case Status::kOk:
      return "ok";
    case Status::kWrongSpace:
      return "wrong-space";
    case Status::kSizeMismatch:
      return "size-mismatch";
    case Status::kUnavailable:
      return "unavailable";
    case Status::kDeviceError:
      return "device-error";
  }
  return "unknown";
}

bool DeviceAvailable() {
#ifdef IMCE_ADR0012_CUDA
  int count = 0;
  return cudaGetDeviceCount(&count) == cudaSuccess && count > 0;
#else
  return false;
#endif
}

Status Buffer::Create(Space space, std::size_t size, Buffer* out) {
  Buffer made;
  made.space_ = space;
  made.size_ = size;
  if (space == Space::kHost) {
    made.data_ = new double[size]();
  } else {
#ifdef IMCE_ADR0012_CUDA
    void* raw = nullptr;
    Status status = FromCuda(cudaMalloc(&raw, size * sizeof(double)));
    if (status != Status::kOk) {
      return status;
    }
    made.data_ = static_cast<double*>(raw);
    status = FromCuda(cudaMemset(raw, 0, size * sizeof(double)));
    if (status != Status::kOk) {
      return status;
    }
#else
    return Status::kUnavailable;
#endif
  }
  *out = std::move(made);
  return Status::kOk;
}

Buffer::~Buffer() { Release(); }

Buffer::Buffer(Buffer&& other) noexcept
    : data_(std::exchange(other.data_, nullptr)),
      size_(std::exchange(other.size_, 0)),
      space_(other.space_) {}

Buffer& Buffer::operator=(Buffer&& other) noexcept {
  if (this != &other) {
    Release();
    data_ = std::exchange(other.data_, nullptr);
    size_ = std::exchange(other.size_, 0);
    space_ = other.space_;
  }
  return *this;
}

void Buffer::Release() {
  if (data_ == nullptr) {
    return;
  }
  if (space_ == Space::kHost) {
    delete[] data_;
  } else {
#ifdef IMCE_ADR0012_CUDA
    cudaFree(data_);
#endif
  }
  data_ = nullptr;
}

Status Buffer::HostData(double** data) const {
  if (space_ != Space::kHost) {
    return Status::kWrongSpace;
  }
  *data = data_;
  return Status::kOk;
}

Status Copy(const Buffer& src, const Buffer& dst) {
  if (src.size() != dst.size()) {
    return Status::kSizeMismatch;
  }
  if (src.space() == Space::kHost && dst.space() == Space::kHost) {
    const View from = src.view();
    std::copy(from.data, from.data + from.size, dst.view().data);
    return Status::kOk;
  }
#ifdef IMCE_ADR0012_CUDA
  const Status pending = Fence(Space::kDevice);
  if (pending != Status::kOk) {
    return pending;
  }
  // cudaMemcpy may return before a pageable host-to-device or a
  // device-to-device transfer has completed: synchronise after it too.
  const Status copied =
      FromCuda(cudaMemcpy(dst.view().data, src.view().data,
                          src.size() * sizeof(double), cudaMemcpyDefault));
  return copied != Status::kOk ? copied : Fence(Space::kDevice);
#else
  return Status::kUnavailable;
#endif
}

Status Fence(Space space) {
  if (space == Space::kHost) {
    return Status::kOk;
  }
#ifdef IMCE_ADR0012_CUDA
  const Status synced = FromCuda(cudaDeviceSynchronize());
  return synced != Status::kOk ? synced : FromCuda(cudaGetLastError());
#else
  return Status::kUnavailable;
#endif
}

Status LinearCombination(double a, View x, double b, View y, View out) {
  const Status checked = detail::CheckSpaces(out.space, {x, y, out});
  if (checked != Status::kOk) {
    return checked;
  }
  if (x.size != out.size || y.size != out.size) {
    return Status::kSizeMismatch;
  }
  if (out.space == Space::kHost) {
    for (std::size_t i = 0; i < out.size; ++i) {
      out[i] = (a * x[i]) + (b * y[i]);
    }
    return Status::kOk;
  }
#ifdef IMCE_ADR0012_CUDA
  if (out.size == 0) {
    return Status::kOk;
  }
  constexpr unsigned kBlock = 128;
  const auto blocks = static_cast<unsigned>((out.size + kBlock - 1) / kBlock);
  LinearCombinationKernel<<<blocks, kBlock>>>(a, x, b, y, out);
  return detail::LaunchStatus();
#else
  return Status::kUnavailable;
#endif
}

namespace detail {

Status CheckSpaces(Space space, std::initializer_list<View> views) {
  for (const View& view : views) {
    if (view.space != space) {
      return Status::kWrongSpace;
    }
  }
  if (space == Space::kDevice && !DeviceAvailable()) {
    return Status::kUnavailable;
  }
  return Status::kOk;
}

#ifdef IMCE_ADR0012_CUDA
Status LaunchStatus() { return FromCuda(cudaGetLastError()); }
#endif

}  // namespace detail

}  // namespace imce::adr0012
