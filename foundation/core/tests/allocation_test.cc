// SPDX-License-Identifier: Apache-2.0
// Tests of the allocation-failure paths of Status, imce::ToString and the
// checked integer operations (CTX-F-CORE A1), as status.h and result.h document
// them. This test binary replaces the global operator new and delete (every
// form, so each allocation and its release stay a pair, also under the
// sanitizers) so that allocations can be made to fail.
#include <gtest/gtest.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <new>
#include <string>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"

// The standalone LeakSanitizer and ThreadSanitizer runtimes define the
// global allocation functions themselves, so a second definition does not
// link: under them (Clang's leak_sanitizer and thread_sanitizer features,
// GCC's __SANITIZE_THREAD__) this binary does not replace them, and what
// needs the replacement is skipped with that reason. AddressSanitizer
// allows the replacement.
#if defined(__has_feature)
#if __has_feature(leak_sanitizer) || __has_feature(thread_sanitizer)
#define IMCE_CORE_TEST_REPLACES_ALLOCATION 0
#endif
#endif
#if !defined(IMCE_CORE_TEST_REPLACES_ALLOCATION) && defined(__SANITIZE_THREAD__)
#define IMCE_CORE_TEST_REPLACES_ALLOCATION 0
#endif
#ifndef IMCE_CORE_TEST_REPLACES_ALLOCATION
#define IMCE_CORE_TEST_REPLACES_ALLOCATION 1
#endif

namespace {

std::atomic<bool> fail_allocations{false};

// Makes every allocation of the scope fail.
class FailingAllocations {
 public:
  FailingAllocations() { fail_allocations = true; }
  FailingAllocations(const FailingAllocations&) = delete;
  FailingAllocations& operator=(const FailingAllocations&) = delete;
  FailingAllocations(FailingAllocations&&) = delete;
  FailingAllocations& operator=(FailingAllocations&&) = delete;
  ~FailingAllocations() { fail_allocations = false; }
};

}  // namespace

#if IMCE_CORE_TEST_REPLACES_ALLOCATION
namespace {

// Throws std::bad_alloc inside a FailingAllocations scope.
void CountOrFail() {
  if (fail_allocations) {
    throw std::bad_alloc();
  }
}

// Takes `size` bytes from malloc, or throws std::bad_alloc.
void* Allocate(std::size_t size) {
  CountOrFail();
  // Paired with free in Release().
  // NOLINTNEXTLINE(cppcoreguidelines-no-malloc)
  if (void* memory = std::malloc(size == 0 ? 1 : size)) {
    return memory;
  }
  throw std::bad_alloc();
}

// Takes `size` bytes aligned to `alignment` from aligned_alloc (which
// needs a multiple of the alignment), or throws std::bad_alloc.
void* AllocateAligned(std::size_t size, std::align_val_t alignment) {
  const auto align = static_cast<std::size_t>(alignment);
  const std::size_t rounded =
      size == 0 ? align : ((size + align - 1) / align) * align;
  if (rounded < size) {
    throw std::bad_alloc();
  }
  CountOrFail();
  // Paired with free in Release().
  // NOLINTNEXTLINE(cppcoreguidelines-no-malloc)
  if (void* memory = std::aligned_alloc(align, rounded)) {
    return memory;
  }
  throw std::bad_alloc();
}

// Frees what Allocate() or AllocateAligned() took.
// NOLINTNEXTLINE(cppcoreguidelines-no-malloc)
void Release(void* memory) noexcept { std::free(memory); }

}  // namespace

// Replacing the global allocation functions is what this test is about.
// Every replaceable form of the global allocation functions (plain, array,
// nothrow, sized and aligned), so that no allocation of the binary, the
// standard library's and the sanitizer runtimes' included, takes memory from
// one allocator and returns it to another.
// NOLINTBEGIN(misc-new-delete-overloads)
void* operator new(std::size_t size) { return Allocate(size); }
void* operator new[](std::size_t size) { return Allocate(size); }
void* operator new(std::size_t size, const std::nothrow_t& /*tag*/) noexcept {
  try {
    return Allocate(size);
  } catch (const std::bad_alloc&) {
    return nullptr;
  }
}
void* operator new[](std::size_t size, const std::nothrow_t& /*tag*/) noexcept {
  try {
    return Allocate(size);
  } catch (const std::bad_alloc&) {
    return nullptr;
  }
}
void* operator new(std::size_t size, std::align_val_t alignment) {
  return AllocateAligned(size, alignment);
}
void* operator new[](std::size_t size, std::align_val_t alignment) {
  return AllocateAligned(size, alignment);
}
void* operator new(std::size_t size, std::align_val_t alignment,
                   const std::nothrow_t& /*tag*/) noexcept {
  try {
    return AllocateAligned(size, alignment);
  } catch (const std::bad_alloc&) {
    return nullptr;
  }
}
void* operator new[](std::size_t size, std::align_val_t alignment,
                     const std::nothrow_t& /*tag*/) noexcept {
  try {
    return AllocateAligned(size, alignment);
  } catch (const std::bad_alloc&) {
    return nullptr;
  }
}
void operator delete(void* memory) noexcept { Release(memory); }
void operator delete[](void* memory) noexcept { Release(memory); }
void operator delete(void* memory, std::size_t /*size*/) noexcept {
  Release(memory);
}
void operator delete[](void* memory, std::size_t /*size*/) noexcept {
  Release(memory);
}
void operator delete(void* memory, const std::nothrow_t& /*tag*/) noexcept {
  Release(memory);
}
void operator delete[](void* memory, const std::nothrow_t& /*tag*/) noexcept {
  Release(memory);
}
void operator delete(void* memory, std::align_val_t /*alignment*/) noexcept {
  Release(memory);
}
void operator delete[](void* memory, std::align_val_t /*alignment*/) noexcept {
  Release(memory);
}
void operator delete(void* memory, std::size_t /*size*/,
                     std::align_val_t /*alignment*/) noexcept {
  Release(memory);
}
void operator delete[](void* memory, std::size_t /*size*/,
                       std::align_val_t /*alignment*/) noexcept {
  Release(memory);
}
void operator delete(void* memory, std::align_val_t /*alignment*/,
                     const std::nothrow_t& /*tag*/) noexcept {
  Release(memory);
}
void operator delete[](void* memory, std::align_val_t /*alignment*/,
                       const std::nothrow_t& /*tag*/) noexcept {
  Release(memory);
}
#endif  // IMCE_CORE_TEST_REPLACES_ALLOCATION
// NOLINTEND(misc-new-delete-overloads)

namespace {

using imce::ErrorCode;
using imce::Result;
using imce::Status;

TEST(Allocation, StatusFromViewsKeepsCodeAndNativeCodeWithoutMemory) {
#if !IMCE_CORE_TEST_REPLACES_ALLOCATION
  GTEST_SKIP() << "this sanitizer's runtime defines the global allocation "
                  "functions, so the test cannot replace them";
#endif
  Status status;
  {
    const FailingAllocations failing;
    status = Status(ErrorCode::kIo,
                    "a message long enough to need memory of its own",
                    "a provider name long enough to need memory too", 3);
  }
  EXPECT_EQ(status.code(), ErrorCode::kIo);
  EXPECT_EQ(status.native_code(), 3);
  EXPECT_TRUE(status.message().empty());
  EXPECT_TRUE(status.provider().empty());
}

TEST(Allocation, CheckedOperationsStillReportOverflowWithoutMemory) {
#if !IMCE_CORE_TEST_REPLACES_ALLOCATION
  GTEST_SKIP() << "this sanitizer's runtime defines the global allocation "
                  "functions, so the test cannot replace them";
#endif
  Result<std::uint8_t> cast(std::uint8_t{0});
  Result<std::int32_t> sum(0);
  Result<std::int32_t> product(0);
  {
    const FailingAllocations failing;
    cast = imce::CheckedCast<std::uint8_t>(256);
    sum = imce::CheckedAdd<std::int32_t>(
        std::numeric_limits<std::int32_t>::max(), 1);
    product = imce::CheckedMultiply<std::int32_t>(
        std::numeric_limits<std::int32_t>::max(), 2);
  }
  for (const Status& status : {cast.status(), sum.status(), product.status()}) {
    EXPECT_EQ(status.code(), ErrorCode::kOverflow);
  }
}

TEST(Allocation, StatusKeepsCodeAndNativeCodeWithoutMemory) {
#if !IMCE_CORE_TEST_REPLACES_ALLOCATION
  GTEST_SKIP() << "this sanitizer's runtime defines the global allocation "
                  "functions, so the test cannot replace them";
#endif
  // Longer than any small-string buffer, so that copies need memory.
  const std::string message(64, 'm');
  const std::string provider(64, 'p');
  Status status;
  {
    const FailingAllocations failing;
    status = Status(ErrorCode::kProvider, message, provider, -4);
  }
  EXPECT_EQ(status.code(), ErrorCode::kProvider);
  EXPECT_EQ(status.native_code(), -4);
  EXPECT_TRUE(status.message().empty());
  EXPECT_TRUE(status.provider().empty());
}

TEST(Allocation, CopiesOfAStatusDoNotAllocate) {
#if !IMCE_CORE_TEST_REPLACES_ALLOCATION
  GTEST_SKIP() << "this sanitizer's runtime defines the global allocation "
                  "functions, so the test cannot replace them";
#endif
  const Status original(ErrorCode::kIo, std::string(64, 'm'), "disk", 2);
  Status copy;
  {
    const FailingAllocations failing;
    copy = original;
    const Status another(copy);
    EXPECT_EQ(another.native_code(), 2);
  }
  EXPECT_EQ(copy.code(), ErrorCode::kIo);
  EXPECT_EQ(copy.message(), std::string(64, 'm'));
  EXPECT_EQ(copy.provider(), "disk");
}

TEST(Allocation, ToStringReportsAllocationFailure) {
#if !IMCE_CORE_TEST_REPLACES_ALLOCATION
  GTEST_SKIP() << "this sanitizer's runtime defines the global allocation "
                  "functions, so the test cannot replace them";
#endif
  const Status status(ErrorCode::kIo, std::string(64, 'm'));
  Result<std::string> text(std::string{});
  {
    const FailingAllocations failing;
    text = imce::ToString(status);
  }
  ASSERT_FALSE(text.ok());
  EXPECT_EQ(text.status().code(), ErrorCode::kAllocation);
  Result<std::string> again = imce::ToString(status);
  ASSERT_TRUE(again.ok());
  EXPECT_EQ(*again, "io: " + std::string(64, 'm'));
}

}  // namespace
