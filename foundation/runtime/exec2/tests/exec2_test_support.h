// SPDX-License-Identifier: Apache-2.0
// What the execution model 2 tests expect of this build, the contexts they
// run in, and buffers filled from and read back to the host.
//
// A CUDA build of the tests (IMCE_EXEC2_REQUIRE_DEVICE, compiled by nvcc)
// requires the device; a CPU-only build must report it unavailable. A
// build with IMCE_WITH_OPENMP compiles the C++ tests with OpenMP
// (IMCE_EXEC2_REQUIRE_OPENMP), where the OpenMP contexts must run; else
// they must be refused.
#ifndef IMCE_FOUNDATION_RUNTIME_EXEC2_TESTS_EXEC2_TEST_SUPPORT_H_
#define IMCE_FOUNDATION_RUNTIME_EXEC2_TESTS_EXEC2_TEST_SUPPORT_H_

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/exec2/context.h"
#include "imce/foundation/runtime/memory_space.h"

#if defined(IMCE_EXEC2_REQUIRE_OPENMP) && !defined(_OPENMP)
#error "this build must compile the tests with OpenMP"
#endif
#if !defined(IMCE_EXEC2_REQUIRE_OPENMP) && defined(_OPENMP)
#error "this build must compile the tests without OpenMP"
#endif

namespace imce::internal_exec2_test {

#ifdef IMCE_EXEC2_REQUIRE_DEVICE
inline constexpr bool kDeviceBuild = true;
#else
inline constexpr bool kDeviceBuild = false;
#endif

#ifdef IMCE_EXEC2_REQUIRE_OPENMP
inline constexpr bool kOpenMPBuild = true;
#else
inline constexpr bool kOpenMPBuild = false;
#endif

// The contexts the tests run in.
enum class Kind : std::uint8_t {
  kSerial,     // Host(kSerial)
  kAutomatic,  // Host()
  kOpenMP1,    // Host(kOpenMP, 1)
  kOpenMP3,    // Host(kOpenMP, 3)
  kOpenMP,     // Host(kOpenMP), OpenMP's default number of threads
  kDevice,     // Device(), the default stream
  kStream,     // Device(stream), a stream of its own
};

inline const std::vector<Kind>& AllKinds() {
  static const std::vector<Kind> kinds = {
      Kind::kSerial, Kind::kAutomatic, Kind::kOpenMP1, Kind::kOpenMP3,
      Kind::kOpenMP, Kind::kDevice,    Kind::kStream};
  return kinds;
}

inline std::string KindName(Kind kind) {
  switch (kind) {
    case Kind::kSerial:
      return "serial";
    case Kind::kAutomatic:
      return "automatic";
    case Kind::kOpenMP1:
      return "openmp1";
    case Kind::kOpenMP3:
      return "openmp3";
    case Kind::kOpenMP:
      return "openmp";
    case Kind::kDevice:
      return "device";
    case Kind::kStream:
      return "stream";
  }
  return "unknown";
}

inline bool IsOpenMP(Kind kind) {
  return kind == Kind::kOpenMP1 || kind == Kind::kOpenMP3 ||
         kind == Kind::kOpenMP;
}

inline bool IsDevice(Kind kind) {
  return kind == Kind::kDevice || kind == Kind::kStream;
}

// Whether work in a context of `kind` must succeed in this build.
inline bool Runs(Kind kind) {
  if (IsDevice(kind)) {
    return kDeviceBuild;
  }
  if (IsOpenMP(kind)) {
    return kOpenMPBuild;
  }
  return true;
}

// The space of a context of `kind`.
inline MemorySpace SpaceOf(Kind kind) {
  return IsDevice(kind) ? MemorySpace::kDevice : MemorySpace::kHost;
}

// A context of `kind`; for kStream, on `stream` (which must exist then).
inline ExecutionContext ContextOf(Kind kind, const Stream* stream) {
  switch (kind) {
    case Kind::kSerial:
      return ExecutionContext::Host(HostBackend::kSerial);
    case Kind::kAutomatic:
      return ExecutionContext::Host();
    case Kind::kOpenMP1:
      return ExecutionContext::Host(HostBackend::kOpenMP, 1);
    case Kind::kOpenMP3:
      return ExecutionContext::Host(HostBackend::kOpenMP, 3);
    case Kind::kOpenMP:
      return ExecutionContext::Host(HostBackend::kOpenMP);
    case Kind::kDevice:
      return ExecutionContext::Device();
    case Kind::kStream:
      return ExecutionContext::Device(*stream);
  }
  return ExecutionContext::Host();
}

// A buffer in `space` holding `values` (copied from the host).
template <typename T>
Buffer<T> Filled(MemorySpace space, const std::vector<T>& values) {
  const auto size = static_cast<index_t>(values.size());
  Result<Buffer<T>> host = CreateBuffer<T>(MemorySpace::kHost, size);
  EXPECT_TRUE(host.ok());
  for (index_t i = 0; i < size; ++i) {
    host->view()[i] = values[static_cast<std::size_t>(i)];
  }
  if (space == MemorySpace::kHost) {
    return std::move(host).value();
  }
  Result<Buffer<T>> placed = CreateBuffer<T>(space, size);
  EXPECT_TRUE(placed.ok());
  EXPECT_TRUE(Copy(*host, *placed).ok());
  return std::move(placed).value();
}

// The elements of `buffer`, after all work in its space has completed.
template <typename T>
std::vector<T> Read(const Buffer<T>& buffer) {
  EXPECT_TRUE(Fence(buffer.space()).ok());
  Result<Buffer<T>> host = CreateBuffer<T>(MemorySpace::kHost, buffer.size());
  EXPECT_TRUE(host.ok());
  EXPECT_TRUE(Copy(buffer, *host).ok());
  std::vector<T> values;
  values.reserve(static_cast<std::size_t>(host->size()));
  for (index_t i = 0; i < host->size(); ++i) {
    values.push_back(host->view()[i]);
  }
  return values;
}

// A test fixture parameterised by the kind of context, with the stream of
// kStream created when the device runs.
class InContext : public ::testing::TestWithParam<Kind> {
 protected:
  void SetUp() override {
    if (GetParam() == Kind::kStream && kDeviceBuild) {
      Result<Stream> created = imce::CreateStream();
      ASSERT_TRUE(created.ok()) << created.status().message();
      stream_.emplace(std::move(created).value());
    }
  }
  // The context of the test; kStream without a device gives Device().
  [[nodiscard]] ExecutionContext context() const {
    if (GetParam() == Kind::kStream && !kDeviceBuild) {
      return ExecutionContext::Device();
    }
    return ContextOf(GetParam(), stream_ ? &*stream_ : nullptr);
  }
  [[nodiscard]] static MemorySpace space() { return SpaceOf(GetParam()); }
  [[nodiscard]] static bool runs() { return Runs(GetParam()); }

 private:
  std::optional<Stream> stream_;
};

inline std::string ParamName(const ::testing::TestParamInfo<Kind>& info) {
  return KindName(info.param);
}

}  // namespace imce::internal_exec2_test

#endif  // IMCE_FOUNDATION_RUNTIME_EXEC2_TESTS_EXEC2_TEST_SUPPORT_H_
