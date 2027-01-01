// SPDX-License-Identifier: Apache-2.0
// Measured host and device memory, kept apart from estimates
// (CTX-F-METERING A2). The expected changes are the sizes the test itself
// allocates and touches, not values of the code under test; the slack
// constants bound what else the process and the CUDA runtime may do
// between two measurements.
#include "imce/foundation/metering/resources.h"

#include <gtest/gtest.h>

#include <cinttypes>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
#include <string>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/device.h"
#include "imce/foundation/runtime/memory_space.h"

// AddressSanitizer keeps freed blocks in its quarantine, so the resident
// set does not drop after free; the drop is not checked under it.
#if defined(__SANITIZE_ADDRESS__)
#define IMCE_METERING_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define IMCE_METERING_ASAN 1
#endif
#endif
#ifndef IMCE_METERING_ASAN
#define IMCE_METERING_ASAN 0
#endif
// ThreadSanitizer maps shadow memory for every byte the test writes, which
// the resident set counts too (about three times the block on the test
// host), so the upper bounds of the rise are not checked under it.
#if defined(__SANITIZE_THREAD__)
#define IMCE_METERING_TSAN 1
#elif defined(__has_feature)
#if __has_feature(thread_sanitizer)
#define IMCE_METERING_TSAN 1
#endif
#endif
#ifndef IMCE_METERING_TSAN
#define IMCE_METERING_TSAN 0
#endif

namespace imce {
namespace {

constexpr std::uint64_t kMiB = std::uint64_t{1} << 20U;
// What the test allocates and touches on the host.
constexpr std::uint64_t kHostBlock = 64 * kMiB;
// Resident memory the rest of the test process may gain or lose between
// two measurements (GoogleTest's output, the C library's arenas): well
// under the block, so a change of the block's size cannot be mistaken.
constexpr std::uint64_t kHostSlack = 8 * kMiB;
// What the test allocates on the device.
constexpr std::uint64_t kDeviceBlock = 256 * kMiB;
// The CUDA runtime's pool reserves device memory in chunks of up to 32 MiB
// above a request, and other processes may change the device's use while
// the test runs; 64 MiB bounds both on the test machine.
constexpr std::uint64_t kDeviceSlack = 64 * kMiB;

TEST(ByteAmount, MeasuredAndEstimatedStayApart) {
  constexpr ByteAmount kMeasured = ByteAmount::Measured(100);
  constexpr ByteAmount kEstimated = ByteAmount::Estimated(40);
  static_assert(kMeasured.measured() && !kEstimated.measured());
  static_assert(kMeasured.source() == AmountSource::kMeasured);
  static_assert(kEstimated.source() == AmountSource::kEstimated);
  EXPECT_EQ(kMeasured.bytes(), 100U);
  EXPECT_EQ(kEstimated.bytes(), 40U);

  // Every combination of sources, for both operations: the result is
  // measured only when both amounts are.
  for (const AmountSource a :
       {AmountSource::kMeasured, AmountSource::kEstimated}) {
    for (const AmountSource b :
         {AmountSource::kMeasured, AmountSource::kEstimated}) {
      const ByteAmount left = a == AmountSource::kMeasured
                                  ? ByteAmount::Measured(100)
                                  : ByteAmount::Estimated(100);
      const ByteAmount right = b == AmountSource::kMeasured
                                   ? ByteAmount::Measured(40)
                                   : ByteAmount::Estimated(40);
      const AmountSource expected =
          a == AmountSource::kMeasured && b == AmountSource::kMeasured
              ? AmountSource::kMeasured
              : AmountSource::kEstimated;
      const Result<ByteAmount> sum = AddBytes(left, right);
      ASSERT_TRUE(sum.ok());
      EXPECT_EQ(sum->bytes(), 140U);
      EXPECT_EQ(sum->source(), expected);
      const Result<ByteAmount> difference = SubtractBytes(left, right);
      ASSERT_TRUE(difference.ok());
      EXPECT_EQ(difference->bytes(), 60U);
      EXPECT_EQ(difference->source(), expected);
      // The refusals, whatever the sources.
      const ByteAmount largest =
          a == AmountSource::kMeasured
              ? ByteAmount::Measured(std::numeric_limits<std::uint64_t>::max())
              : ByteAmount::Estimated(
                    std::numeric_limits<std::uint64_t>::max());
      EXPECT_EQ(AddBytes(largest, right).status().code(), ErrorCode::kOverflow);
      EXPECT_EQ(SubtractBytes(right, left).status().code(),
                ErrorCode::kOverflow);
    }
  }
  const Result<ByteAmount> zero =
      SubtractBytes(kMeasured, ByteAmount::Measured(100));
  ASSERT_TRUE(zero.ok());
  EXPECT_EQ(zero->bytes(), 0U);
  EXPECT_TRUE(zero->measured());
}

// Allocating and touching 64 MiB raises the resident set and its peak by
// that much; freeing it lowers the resident set again, while the peak
// keeps it. The baseline: the process has not yet been more than the slack
// above its present resident set (nothing before this test in the binary
// allocates much), so the peak has to rise by the block, not merely stay
// above the resident set.
TEST(HostMemory, PeakAndCurrentFollowAnAllocation) {
  const Result<ByteAmount> current_before = CurrentHostMemory();
  const Result<ByteAmount> peak_before = PeakHostMemory();
  ASSERT_TRUE(current_before.ok());
  ASSERT_TRUE(peak_before.ok());
  EXPECT_TRUE(current_before->measured());
  EXPECT_TRUE(peak_before->measured());
  EXPECT_GE(peak_before->bytes() + kHostSlack, current_before->bytes());
  ASSERT_LE(peak_before->bytes(), current_before->bytes() + kHostSlack);

  std::unique_ptr<std::byte[]> block(new std::byte[kHostBlock]);
  // Touch every byte so that every page becomes resident.
  std::memset(block.get(), 0x5a, kHostBlock);
  const Result<ByteAmount> current_during = CurrentHostMemory();
  const Result<ByteAmount> peak_during = PeakHostMemory();
  ASSERT_TRUE(current_during.ok());
  ASSERT_TRUE(peak_during.ok());
  EXPECT_GE(current_during->bytes() + kHostSlack,
            current_before->bytes() + kHostBlock);
  EXPECT_GE(peak_during->bytes() + kHostSlack, current_during->bytes());
  EXPECT_GE(peak_during->bytes() + kHostSlack,
            peak_before->bytes() + kHostBlock);
  if (IMCE_METERING_TSAN) {
    std::printf(
        "ThreadSanitizer: the upper bounds of the rise are not checked (its "
        "shadow memory of the written block is resident too)\n");
  } else {
    EXPECT_LE(current_during->bytes(),
              current_before->bytes() + kHostBlock + kHostSlack);
    EXPECT_LE(peak_during->bytes(),
              peak_before->bytes() + kHostBlock + kHostSlack);
  }
  // Keep the block alive and written until here.
  EXPECT_EQ(block[kHostBlock - 1], std::byte{0x5a});

  block.reset();
  const Result<ByteAmount> current_after = CurrentHostMemory();
  const Result<ByteAmount> peak_after = PeakHostMemory();
  ASSERT_TRUE(current_after.ok());
  ASSERT_TRUE(peak_after.ok());
  EXPECT_GE(peak_after->bytes(), peak_during->bytes());
  if (IMCE_METERING_ASAN) {
    std::printf(
        "AddressSanitizer: the drop of the resident set after free is not "
        "checked (freed blocks stay in its quarantine)\n");
  } else {
    // A block this large is mapped on its own and returned when freed.
    EXPECT_LE(current_after->bytes() + kHostBlock,
              current_during->bytes() + kHostSlack);
    EXPECT_GE(peak_after->bytes() + kHostSlack,
              current_after->bytes() + kHostBlock);
  }
  std::printf("host resident set %" PRIu64 " B before, %" PRIu64
              " B with the block, %" PRIu64 " B after; peak %" PRIu64
              " B before, %" PRIu64 " B after\n",
              current_before->bytes(), current_during->bytes(),
              current_after->bytes(), peak_before->bytes(),
              peak_after->bytes());
}

#ifndef IMCE_METERING_REQUIRE_DEVICE
#define IMCE_METERING_REQUIRE_DEVICE 0
#endif

// Without a device (a CPU-only build, or no device present) the device
// cannot be measured. With one: the total agrees with the runtime's
// description of the device, used is total - free, and allocating 256 MiB
// through the runtime raises the measured use by at least that and at most
// the slack more. A CUDA build requires the device.
TEST(DeviceMemory, MeasuredOrUnavailable) {
  if (!DeviceAvailable()) {
    ASSERT_FALSE(IMCE_METERING_REQUIRE_DEVICE)
        << "this build requires the device";
    // The runtime's refusal is passed on unchanged.
    EXPECT_EQ(MeasureDeviceMemory().status().code(), ErrorCode::kUnavailable);
    EXPECT_EQ(CurrentDevice().status().code(), ErrorCode::kUnavailable);
    std::printf("no device: MeasureDeviceMemory() reports kUnavailable\n");
    return;
  }
  const Result<DeviceInfo> device = CurrentDevice();
  ASSERT_TRUE(device.ok());
  // A first allocation sets up the runtime's pool, so that the measurement
  // below sees only the block.
  const Result<Buffer<std::byte>> warm_up =
      CreateBuffer<std::byte>(MemorySpace::kDevice, 1);
  ASSERT_TRUE(warm_up.ok());
  const Result<DeviceMemory> before = MeasureDeviceMemory();
  ASSERT_TRUE(before.ok());
  EXPECT_TRUE(before->total.measured() && before->free.measured() &&
              before->used.measured());
  EXPECT_EQ(before->total.bytes(),
            static_cast<std::uint64_t>(device->total_memory()));
  EXPECT_EQ(before->used.bytes(), before->total.bytes() - before->free.bytes());

  Result<DeviceMemory> during = Status(ErrorCode::kInternal, "not measured");
  {
    const Result<Buffer<std::byte>> block = CreateBuffer<std::byte>(
        MemorySpace::kDevice, static_cast<index_t>(kDeviceBlock));
    ASSERT_TRUE(block.ok());
    during = MeasureDeviceMemory();
  }
  ASSERT_TRUE(during.ok());
  const Result<ByteAmount> allocated =
      SubtractBytes(during->used, before->used);
  ASSERT_TRUE(allocated.ok());
  EXPECT_TRUE(allocated->measured());
  EXPECT_GE(allocated->bytes(), kDeviceBlock);
  EXPECT_LE(allocated->bytes(), kDeviceBlock + kDeviceSlack);
  std::printf("device %s: total %" PRIu64 " B, used %" PRIu64
              " B before and %" PRIu64 " B with the block, so %" PRIu64
              " B measured for %" PRIu64 " B\n",
              std::string(device->name()).c_str(), before->total.bytes(),
              before->used.bytes(), during->used.bytes(), allocated->bytes(),
              kDeviceBlock);
}

}  // namespace
}  // namespace imce
