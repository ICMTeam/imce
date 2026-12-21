// SPDX-License-Identifier: Apache-2.0
// Tests of the conformance prototypes of ADR 0012 item 7 (CTX-CUDA-PROTO A1):
// the same tests run on the host and on the device. The oracles are those of
// the ADR (exact, all values representable in binary); the tolerance and the
// memory spaces are those research/interfaces/parity-proto.json declares
// (parity_declared.h, generated from it). In a CPU-only build the device cases
// return at once and DeviceWorkIsRefusedWithoutTheDevice checks that device
// work is refused as unavailable; in the CUDA build (nvcc,
// IMCE_CONFORMANCE_REQUIRE_DEVICE) they require the device, and
// HostAndDeviceAgreeBitForBit compares the two spaces.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/device.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/runtime/parallel.h"
#include "parity_declared.h"
#include "prototypes.h"

namespace {

using imce::Buffer;
using imce::ErrorCode;
using imce::index_t;
using imce::MemorySpace;
using imce::Result;
using imce::Status;
using imce::View;
namespace declared = imce::conformance::declared;

#ifdef IMCE_CONFORMANCE_REQUIRE_DEVICE
constexpr bool kDeviceBuild = true;
#else
constexpr bool kDeviceBuild = false;
#endif

// Whether work in `space` must succeed in this build.
constexpr bool Runs(MemorySpace space) {
  return space == MemorySpace::kHost || kDeviceBuild;
}

MemorySpace Other(MemorySpace space) {
  return space == MemorySpace::kHost ? MemorySpace::kDevice
                                     : MemorySpace::kHost;
}

// The oracles of ADR 0012 item 7.
constexpr std::array<double, 3> kOracleA = {2, 4, 8};
constexpr std::array<double, 4> kOracleB = {1.5, 1.0, 1.5, 2.0};

// The outcome of one prototype run in one space: the first failure, or the
// results copied back to the host after Fence.
struct Outcome {
  Status status;
  std::vector<double> values;
};

// A new buffer in `space` holding `values`, copied there from the host.
Result<Buffer<double>> Place(MemorySpace space,
                             const std::vector<double>& values) {
  const auto size = static_cast<index_t>(values.size());
  Result<Buffer<double>> host =
      imce::CreateBuffer<double>(MemorySpace::kHost, size);
  if (!host.ok()) {
    return host;
  }
  for (index_t i = 0; i < size; ++i) {
    host->view()[i] = values[static_cast<std::size_t>(i)];
  }
  Result<Buffer<double>> placed = imce::CreateBuffer<double>(space, size);
  if (!placed.ok()) {
    return placed;
  }
  Status copied = imce::Copy(*host, *placed);
  if (!copied.ok()) {
    return copied;
  }
  return placed;
}

// Waits for the work in the space of `out` (explicit completion), then
// copies `out` to the host (explicit copy-back).
Outcome Finish(const imce::Launched& launched, const Buffer<double>& out) {
  if (!launched.ok()) {
    return {launched.status(), {}};
  }
  Status fenced = imce::Fence(out.space());
  if (!fenced.ok()) {
    return {std::move(fenced), {}};
  }
  Result<Buffer<double>> host =
      imce::CreateBuffer<double>(MemorySpace::kHost, out.size());
  if (!host.ok()) {
    return {host.status(), {}};
  }
  Status copied = imce::Copy(out, *host);
  if (!copied.ok()) {
    return {std::move(copied), {}};
  }
  Outcome run{Status::Ok(), {}};
  for (index_t i = 0; i < host->size(); ++i) {
    run.values.push_back(host->view()[i]);
  }
  return run;
}

// Prototype A in `space`: the buffers live in the space for the duration of
// the run and are released after Fence.
Outcome RunA(MemorySpace space) {
  Result<Buffer<double>> u = Place(space, {1, 2, 4, 8});
  if (!u.ok()) {
    return {u.status(), {}};
  }
  Result<Buffer<double>> out = imce::CreateBuffer<double>(space, 3);
  if (!out.ok()) {
    return {out.status(), {}};
  }
  return Finish(
      imce::conformance::ForwardDifference(u->view(), 0.5, out->view()), *out);
}

// Prototype B in `space` with the given shifts on u = [0, 2, 4, 6].
Outcome RunB(MemorySpace space, const std::vector<double>& shifts) {
  Result<Buffer<double>> u = Place(space, {0, 2, 4, 6});
  if (!u.ok()) {
    return {u.status(), {}};
  }
  Result<Buffer<double>> s = Place(space, shifts);
  if (!s.ok()) {
    return {s.status(), {}};
  }
  Result<Buffer<double>> out = imce::CreateBuffer<double>(space, 4);
  if (!out.ok()) {
    return {out.status(), {}};
  }
  return Finish(imce::conformance::PeriodicGather(space, u->view(), s->view(),
                                                  out->view()),
                *out);
}

Outcome RunB(MemorySpace space) { return RunB(space, {0.25, 0.5, 1.25, 2.0}); }

// Whether each value is within the declared tolerance of its oracle.
void ExpectWithinTolerance(const std::vector<double>& values,
                           std::span<const double> oracle) {
  ASSERT_EQ(values.size(), oracle.size());
  for (std::size_t i = 0; i < values.size(); ++i) {
    EXPECT_LE(std::fabs(values[i] - oracle[i]), declared::kAbsoluteTolerance)
        << "element " << i << ": " << values[i] << " against " << oracle[i];
  }
}

// The bit patterns of the values.
std::vector<std::uint64_t> Bits(const std::vector<double>& values) {
  std::vector<std::uint64_t> bits;
  bits.reserve(values.size());
  for (const double value : values) {
    bits.push_back(std::bit_cast<std::uint64_t>(value));
  }
  return bits;
}

// parity-proto.json lists the memory spaces of foundation.runtime, in the
// order of their enumerators.
TEST(Declared, SpacesAreTheRuntimeSpaces) {
  ASSERT_EQ(declared::kMemorySpaces.size(),
            static_cast<std::size_t>(imce::kMemorySpaceCount));
  for (int i = 0; i < imce::kMemorySpaceCount; ++i) {
    EXPECT_EQ(declared::kMemorySpaces[static_cast<std::size_t>(i)],
              imce::MemorySpaceName(static_cast<MemorySpace>(i)));
  }
}

// parity-proto.json states the oracles of ADR 0012 and a tolerance that is a
// finite non-negative number.
TEST(Declared, OraclesAndToleranceAreThoseOfTheAdr) {
  EXPECT_TRUE(std::ranges::equal(declared::kOracleA, kOracleA));
  EXPECT_TRUE(std::ranges::equal(declared::kOracleB, kOracleB));
  EXPECT_TRUE(std::isfinite(declared::kAbsoluteTolerance));
  EXPECT_GE(declared::kAbsoluteTolerance, 0.0);
}

class InSpace : public testing::TestWithParam<MemorySpace> {};

// ADR 0012 prototype A: the forward difference of [1, 2, 4, 8] with h = 0.5
// is [2, 4, 8].
TEST_P(InSpace, PrototypeAMeetsItsOracle) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  const Outcome run = RunA(space);
  ASSERT_TRUE(run.status.ok()) << run.status.message();
  ExpectWithinTolerance(run.values, kOracleA);
}

// ADR 0012 prototype B: on the periodic grid x = 0, 1, 2, 3 (period 4) with
// u = [0, 2, 4, 6], linear interpolation at x - s for s = [0.25, 0.5, 1.25,
// 2.0] gives [1.5, 1.0, 1.5, 2.0].
TEST_P(InSpace, PrototypeBMeetsItsOracle) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  const Outcome run = RunB(space);
  ASSERT_TRUE(run.status.ok()) << run.status.message();
  ExpectWithinTolerance(run.values, kOracleB);
}

// Departure points beyond one period on either side wrap around: with
// u = 2x on [0, 4), the points 0.5, -2, -2.75 and 5.25 (0.5, 2, 1.25 and 1.25
// modulo 4) give 1, 4, 2.5 and 2.5, stated by hand.
TEST_P(InSpace, PrototypeBWrapsBeyondOnePeriod) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  const Outcome run = RunB(space, {-0.5, 3.0, 4.75, -2.25});
  ASSERT_TRUE(run.status.ok()) << run.status.message();
  EXPECT_EQ(run.values, (std::vector<double>{1.0, 4.0, 2.5, 2.5}));
}

// The contents of the output memory of the refusal tests: distinct nonzero
// values, which a refused call must leave unchanged.
std::vector<double> Sentinel() { return {-1.0, -2.0, -3.0, -4.0}; }

// A view of the other space is refused before any work (host memory
// labelled with the spaces, so this runs in every build); the output is
// checked unchanged after each call.
TEST_P(InSpace, AViewOfAnotherSpaceIsRefused) {
  const MemorySpace space = GetParam();
  std::vector<double> u_data = {1, 2, 4, 8};
  std::vector<double> s_data = {0.25, 0.5, 1.25, 2.0};
  std::vector<double> out_data = Sentinel();
  const View<double> u_other(u_data.data(), 4, Other(space));
  const View<double> u_here(u_data.data(), 4, space);
  const View<double> s_other(s_data.data(), 4, Other(space));
  const View<double> out_here(out_data.data(), 3, space);
  const View<double> out4_here(out_data.data(), 4, space);
  EXPECT_EQ(imce::conformance::ForwardDifference(u_other, 0.5, out_here).code(),
            ErrorCode::kMemoryAccess);
  EXPECT_EQ(out_data, Sentinel());
  EXPECT_EQ(imce::conformance::PeriodicGather(space, u_here, s_other, out4_here)
                .code(),
            ErrorCode::kMemoryAccess);
  EXPECT_EQ(out_data, Sentinel());
  EXPECT_EQ(imce::conformance::PeriodicGather(Other(space), u_here, s_other,
                                              out4_here)
                .code(),
            ErrorCode::kMemoryAccess);
  EXPECT_EQ(out_data, Sentinel());
}

// Sizes that do not fit and a step that is zero or not finite are refused
// before any work; the output is checked unchanged after each call.
TEST_P(InSpace, MalformedArgumentsAreRefused) {
  const MemorySpace space = GetParam();
  std::vector<double> data = {1, 2, 4, 8};
  std::vector<double> out_data = Sentinel();
  const View<double> u(data.data(), 4, space);
  const View<double> out3(out_data.data(), 3, space);
  const View<double> out4(out_data.data(), 4, space);
  EXPECT_EQ(imce::conformance::ForwardDifference(u, 0.5, out4).code(),
            ErrorCode::kShape);
  EXPECT_EQ(out_data, Sentinel());
  constexpr double kInfinity = std::numeric_limits<double>::infinity();
  for (const double h : {0.0, -0.0, kInfinity, -kInfinity,
                         std::numeric_limits<double>::quiet_NaN()}) {
    EXPECT_EQ(imce::conformance::ForwardDifference(u, h, out3).code(),
              ErrorCode::kInvalidArgument)
        << h;
    EXPECT_EQ(out_data, Sentinel()) << h;
  }
  EXPECT_EQ(
      imce::conformance::PeriodicGather(space, u, u.Sub(0, 3), out4).code(),
      ErrorCode::kShape);
  EXPECT_EQ(out_data, Sentinel());
  EXPECT_EQ(imce::conformance::PeriodicGather(space, u, u, out3).code(),
            ErrorCode::kShape);
  EXPECT_EQ(out_data, Sentinel());
}

INSTANTIATE_TEST_SUITE_P(
    Spaces, InSpace, testing::Values(MemorySpace::kHost, MemorySpace::kDevice),
    [](const testing::TestParamInfo<MemorySpace>& info) {
      return std::string(imce::MemorySpaceName(info.param));
    });

// In a build without the device, a device run of either prototype stops at
// its first device buffer, which CreateBuffer refuses as unavailable (the
// prototype is not called); and each prototype itself refuses device work on
// host memory labelled device as unavailable, its output checked unchanged
// after each call.
TEST(Parity, DeviceWorkIsRefusedWithoutTheDevice) {
  if (kDeviceBuild) {
    return;  // HostAndDeviceAgreeBitForBit
  }
  EXPECT_EQ(RunA(MemorySpace::kDevice).status.code(), ErrorCode::kUnavailable);
  EXPECT_EQ(RunB(MemorySpace::kDevice).status.code(), ErrorCode::kUnavailable);
  std::vector<double> data = {0, 2, 4, 6};
  std::vector<double> out_data = Sentinel();
  const View<double> u(data.data(), 4, MemorySpace::kDevice);
  const View<double> out3(out_data.data(), 3, MemorySpace::kDevice);
  const View<double> out4(out_data.data(), 4, MemorySpace::kDevice);
  EXPECT_EQ(imce::conformance::ForwardDifference(u, 0.5, out3).code(),
            ErrorCode::kUnavailable);
  EXPECT_EQ(out_data, Sentinel());
  EXPECT_EQ(imce::conformance::PeriodicGather(MemorySpace::kDevice, u, u, out4)
                .code(),
            ErrorCode::kUnavailable);
  EXPECT_EQ(out_data, Sentinel());
}

// In the CUDA build both prototypes give the same bits on the host and on the
// device, each within the declared tolerance of its oracle, so the
// declaration within_tolerance = true of parity-proto.json holds.
TEST(Parity, HostAndDeviceAgreeBitForBit) {
  if (!kDeviceBuild) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  const Outcome host_a = RunA(MemorySpace::kHost);
  const Outcome device_a = RunA(MemorySpace::kDevice);
  const Outcome host_b = RunB(MemorySpace::kHost);
  const Outcome device_b = RunB(MemorySpace::kDevice);
  ASSERT_TRUE(host_a.status.ok()) << host_a.status.message();
  ASSERT_TRUE(device_a.status.ok()) << device_a.status.message();
  ASSERT_TRUE(host_b.status.ok()) << host_b.status.message();
  ASSERT_TRUE(device_b.status.ok()) << device_b.status.message();
  EXPECT_EQ(Bits(host_a.values), Bits(device_a.values));
  EXPECT_EQ(Bits(host_b.values), Bits(device_b.values));
  ExpectWithinTolerance(device_a.values, kOracleA);
  ExpectWithinTolerance(device_b.values, kOracleB);
  EXPECT_TRUE(declared::kWithinTolerance);
}

}  // namespace
