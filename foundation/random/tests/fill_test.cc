// SPDX-License-Identifier: Apache-2.0
// Tests of fill.h (CTX-F-RANDOM, A2): FillBits and FillUniform write the
// words and uniforms that sequential calls of a copy of the engine give
// (the reference: the engine's operator() and UniformUnit, whose outputs
// engines_test.cc and distributions_test.cc check against published
// values), and in the CUDA build the device fills, copied back, are
// bit-identical to the host fills. A CUDA build requires the device; any
// other build checks that the device is refused.
#include "imce/foundation/random/fill.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/random/distributions.h"
#include "imce/foundation/random/engines.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/device.h"
#include "imce/foundation/runtime/memory_space.h"
#include "random_test_support.h"

namespace imce::internal_random_test {
namespace {

// The engines of the tests: fresh, part-way through a block, and at
// counters whose increments carry into word 2 and wrap around 2^128.
std::vector<Philox4x32> Engines() {
  std::vector<Philox4x32> engines;
  const PhiloxKey key{{0xdeadbeefU, 0x01234567U}};
  for (int used = 0; used < 4; ++used) {
    Philox4x32 e(key, PhiloxCounter{{5, 0, 0, 0}});
    e.Discard(static_cast<std::uint64_t>(used));
    engines.push_back(e);
  }
  engines.emplace_back(key, PhiloxCounter{{0xfffffffeU, 0xffffffffU, 0, 0}});
  engines.emplace_back(
      key, PhiloxCounter{{0xffffffffU, 0xffffffffU, 0xffffffffU, 0xffffffffU}});
  return engines;
}

// Every length from 0 to 64 and from 4095 to 4099.
std::vector<index_t> Sizes() {
  std::vector<index_t> sizes;
  for (index_t n = 0; n <= 64; ++n) {
    sizes.push_back(n);
  }
  for (index_t n = 4095; n <= 4099; ++n) {
    sizes.push_back(n);
  }
  return sizes;
}

template <class U>
Array<U, 1> Make(MemorySpace space, index_t n) {
  Result<Array<U, 1>> made = CreateArray<U>(space, *MakeExtents(n));
  EXPECT_TRUE(made.ok()) << made.status().message();
  return std::move(made).value();
}

// The elements of `array` on the host.
template <class U>
std::vector<U> Fetch(const Array<U, 1>& array) {
  Array<U, 1> host = Make<U>(MemorySpace::kHost, array.view().extent(0));
  EXPECT_TRUE(Copy(array, host).ok());
  const auto view = host.view();
  std::vector<U> out(static_cast<std::size_t>(view.extent(0)));
  for (std::size_t i = 0; i < out.size(); ++i) {
    out[i] = view(static_cast<index_t>(i));
  }
  return out;
}

// Runs `fill` into an array of n elements in `space`; returns its elements.
template <class U, class Fill>
std::vector<U> RunFill(MemorySpace space, index_t n, Fill fill) {
  Array<U, 1> out = Make<U>(space, n);
  EXPECT_TRUE(fill(out.view()).ok());
  EXPECT_TRUE(Fence(space).ok());
  return Fetch(out);
}

template <class U>
bool SameBits(const std::vector<U>& a, const std::vector<U>& b) {
  return a.size() == b.size() &&
         (a.empty() ||
          std::memcmp(a.data(), b.data(), a.size() * sizeof(U)) == 0);
}

TEST(Fill, DeviceIsPresentExactlyInTheCudaBuild) {
  Result<Buffer<double>> buffer = CreateBuffer<double>(MemorySpace::kDevice, 1);
  if (kDeviceBuild) {
    EXPECT_TRUE(buffer.ok()) << buffer.status().message();
  } else {
    EXPECT_EQ(buffer.status().code(), ErrorCode::kUnavailable);
  }
}

TEST(Fill, BitsAreTheNextWordsOnEverySpace) {
  for (const Philox4x32& engine : Engines()) {
    for (const index_t n : Sizes()) {
      Philox4x32 copy = engine;
      std::vector<std::uint32_t> expected(static_cast<std::size_t>(n));
      for (std::uint32_t& w : expected) {
        w = copy();
      }
      for (const MemorySpace space : Spaces()) {
        const std::vector<std::uint32_t> got = RunFill<std::uint32_t>(
            space, n, [&](const auto& view) { return FillBits(engine, view); });
        EXPECT_TRUE(SameBits(got, expected)) << "n " << n;
      }
    }
  }
}

using Reals = ::testing::Types<float, double>;
template <class T>
class FillUniformTest : public ::testing::Test {};
TYPED_TEST_SUITE(FillUniformTest, Reals);

TYPED_TEST(FillUniformTest, UniformsAreTheNextUniformUnitsOnEverySpace) {
  using T = TypeParam;
  for (const Philox4x32& engine : Engines()) {
    for (const index_t n : Sizes()) {
      Philox4x32 copy = engine;
      std::vector<T> expected(static_cast<std::size_t>(n));
      for (T& x : expected) {
        x = UniformUnit<T>(copy);
      }
      for (const MemorySpace space : Spaces()) {
        const std::vector<T> got = RunFill<T>(space, n, [&](const auto& view) {
          return FillUniform<T>(engine, view);
        });
        EXPECT_TRUE(SameBits(got, expected)) << "n " << n;
      }
    }
  }
}

TYPED_TEST(FillUniformTest, LargeDeviceFillsAreBitIdenticalToTheHost) {
  using T = TypeParam;
  constexpr index_t kLarge = 1000003;
  const Philox4x32 engine(PhiloxKey{{1, 2}},
                          PhiloxCounter{{0xffff0000U, 0xffffffffU, 7, 0}});
  const std::vector<T> host = RunFill<T>(
      MemorySpace::kHost, kLarge,
      [&](const auto& view) { return FillUniform<T>(engine, view); });
  const std::vector<std::uint32_t> host_bits = RunFill<std::uint32_t>(
      MemorySpace::kHost, kLarge,
      [&](const auto& view) { return FillBits(engine, view); });
  if (kDeviceBuild) {
    const std::vector<T> device = RunFill<T>(
        MemorySpace::kDevice, kLarge,
        [&](const auto& view) { return FillUniform<T>(engine, view); });
    const std::vector<std::uint32_t> device_bits = RunFill<std::uint32_t>(
        MemorySpace::kDevice, kLarge,
        [&](const auto& view) { return FillBits(engine, view); });
    EXPECT_TRUE(SameBits(device, host));
    EXPECT_TRUE(SameBits(device_bits, host_bits));
  }
  Philox4x32 copy = engine;
  for (std::size_t i = 0; i < host.size(); ++i) {
    ASSERT_EQ(host[i], UniformUnit<T>(copy)) << i;
  }
}

// In a build without the device, host memory labelled device is refused
// by each fill and left unchanged (the CUDA build has the device: see
// above).
template <class U, class Fill>
void ExpectDeviceRefused(Fill fill) {
  std::vector<U> memory(4, U{7});
  const Result<ArrayView<U, 1>> labelled =
      MakeArrayView(View<U>(memory.data(), 4, MemorySpace::kDevice),
                    *MakeLayout(*MakeExtents(4)));
  ASSERT_TRUE(labelled.ok());
  EXPECT_EQ(fill(*labelled).code(), ErrorCode::kUnavailable);
  EXPECT_EQ(memory, std::vector<U>(4, U{7}));
}

TEST(Fill, DeviceViewIsRefusedWithoutTheDevice) {
  if (!kDeviceBuild) {
    const Philox4x32 engine(1);
    ExpectDeviceRefused<std::uint32_t>(
        [&](const auto& view) { return FillBits(engine, view); });
    ExpectDeviceRefused<float>(
        [&](const auto& view) { return FillUniform<float>(engine, view); });
    ExpectDeviceRefused<double>(
        [&](const auto& view) { return FillUniform<double>(engine, view); });
  }
}

}  // namespace
}  // namespace imce::internal_random_test
