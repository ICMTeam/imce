// SPDX-License-Identifier: Apache-2.0
// ADR 0012 conformance prototype: the execution interface that the
// foundation layer exports to the layers above it. Only this header and
// src/exec.cc may include vendor headers, call vendor APIs, manage device
// memory or launch device execution. Code of other layers (see ../upper)
// uses IMCE_HOST_DEVICE, View, ParallelFor and ParallelReduce only.
//
// Rules shown here:
// - Memory spaces are explicit: a Buffer owns memory in one space; a View
//   borrows it and carries the space.
// - No implicit copy: data moves between spaces only through Copy.
// - No implicit synchronisation: a device ParallelFor returns before the
//   work completes; Fence waits for it and reports any device error.
//   Copy and ParallelReduce complete before they return.
// - Access from the wrong memory space is rejected with kWrongSpace where
//   the interface can see it: the views a ParallelFor, ParallelReduce or
//   LinearCombination call lists, and Buffer::HostData. View::operator[]
//   does not check the space (it runs inside loop bodies), so host code
//   that subscripts a device view directly is not caught.
// - The scalar type is double.
#ifndef IMCE_ADR0012_EXEC_H_
#define IMCE_ADR0012_EXEC_H_

#include <cstddef>
#include <cstdint>
#include <initializer_list>

#ifdef __CUDACC__
#define IMCE_HOST_DEVICE __host__ __device__
#else
#define IMCE_HOST_DEVICE
#endif

namespace imce::adr0012 {

enum class Space : std::uint8_t { kHost, kDevice };

enum class Status : std::uint8_t {
  kOk,
  kWrongSpace,
  kSizeMismatch,
  kUnavailable,
  kDeviceError
};

// A readable name of a status, for logs.
const char* StatusName(Status status);

// True when the build compiled device code and a device is present.
bool DeviceAvailable();

// Borrowed, non-owning access to doubles in one memory space.
struct View {
  double* data = nullptr;
  std::size_t size = 0;
  Space space = Space::kHost;

  IMCE_HOST_DEVICE double& operator[](std::size_t i) const { return data[i]; }
  // The elements [offset, offset + count). The caller keeps it in range.
  [[nodiscard]] View Sub(std::size_t offset, std::size_t count) const {
    return View{data + offset, count, space};
  }
};

// Owning storage of doubles in one memory space, zero-initialised.
class Buffer {
 public:
  static Status Create(Space space, std::size_t size, Buffer* out);

  Buffer() = default;
  ~Buffer();
  Buffer(const Buffer&) = delete;
  Buffer& operator=(const Buffer&) = delete;
  Buffer(Buffer&& other) noexcept;
  Buffer& operator=(Buffer&& other) noexcept;

  [[nodiscard]] Space space() const { return space_; }
  [[nodiscard]] std::size_t size() const { return size_; }
  [[nodiscard]] View view() const { return View{data_, size_, space_}; }
  // Host access; kWrongSpace unless the buffer lives in host memory.
  Status HostData(double** data) const;

 private:
  void Release();

  double* data_ = nullptr;
  std::size_t size_ = 0;
  Space space_ = Space::kHost;
};

// Copies src into dst (same size, any spaces). Waits for pending device
// work first and synchronises after the transfer, so it completes before
// it returns.
Status Copy(const Buffer& src, const Buffer& dst);

// Waits until the work launched in the space has completed and reports the
// first device error, if any.
Status Fence(Space space);

// Fixed primitive: out[i] = a * x[i] + b * y[i]. All three views must be in
// one space and of one size; the space of out is where it executes.
Status LinearCombination(double a, View x, double b, View y, View out);

namespace detail {

// kWrongSpace when a view is not in the execution space; kUnavailable when
// the space cannot execute in this build.
Status CheckSpaces(Space space, std::initializer_list<View> views);

#ifdef __CUDACC__
Status LaunchStatus();

template <class F>
__global__ void ForKernel(std::size_t n, F f) {
  const std::size_t i =
      static_cast<std::size_t>(blockIdx.x) * blockDim.x + threadIdx.x;
  if (i < n) {
    f(i);
  }
}
#endif

IMCE_HOST_DEVICE inline void AtomicAdd(double* target, double value) {
#ifdef __CUDA_ARCH__
  atomicAdd(target, value);
#else
  *target += value;
#endif
}

}  // namespace detail

// Runs f(i) for i in [0, n) in the space. Every view f reads or writes is
// listed in views and must be in that space. On the device the call
// returns before the work completes (see Fence).
template <class F>
Status ParallelFor(Space space, std::size_t n,
                   std::initializer_list<View> views, F f) {
  const Status checked = detail::CheckSpaces(space, views);
  if (checked != Status::kOk) {
    return checked;
  }
  if (space == Space::kHost) {
    for (std::size_t i = 0; i < n; ++i) {
      f(i);
    }
    return Status::kOk;
  }
#ifdef __CUDACC__
  if (n == 0) {
    return Status::kOk;
  }
  constexpr unsigned kBlock = 128;
  const auto blocks = static_cast<unsigned>((n + kBlock - 1) / kBlock);
  detail::ForKernel<<<blocks, kBlock>>>(n, f);
  return detail::LaunchStatus();
#else
  return Status::kUnavailable;
#endif
}

// *sum = f(0) + ... + f(n - 1), evaluated in the space. The order of the
// additions is unspecified; completes before it returns.
template <class F>
Status ParallelReduce(Space space, std::size_t n,
                      std::initializer_list<View> views, F f, double* sum) {
  const Status checked = detail::CheckSpaces(space, views);
  if (checked != Status::kOk) {
    return checked;
  }
  Buffer partial;
  Status status = Buffer::Create(space, 1, &partial);
  if (status != Status::kOk) {
    return status;
  }
  const View total = partial.view();
  status = ParallelFor(space, n, {total}, [=] IMCE_HOST_DEVICE(std::size_t i) {
    detail::AtomicAdd(&total[0], f(i));
  });
  if (status != Status::kOk) {
    return status;
  }
  Buffer host;
  status = Buffer::Create(Space::kHost, 1, &host);
  if (status == Status::kOk) {
    status = Copy(partial, host);
  }
  double* value = nullptr;
  if (status == Status::kOk) {
    status = host.HostData(&value);
  }
  if (status == Status::kOk) {
    *sum = value[0];
  }
  return status;
}

}  // namespace imce::adr0012

#endif  // IMCE_ADR0012_EXEC_H_
