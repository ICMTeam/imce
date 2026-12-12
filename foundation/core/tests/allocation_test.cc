// SPDX-License-Identifier: Apache-2.0
// Tests of the allocation-failure paths of Status and imce::ToString
// (CTX-F-CORE A1), as status.h and result.h document them. This test binary
// replaces the global operator new so that allocations can be made to fail.
#include <gtest/gtest.h>

#include <atomic>
#include <cstdlib>
#include <new>
#include <string>
#include <utility>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"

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

// Replacing the global allocation functions is what this test is about; the
// replacements use malloc and free as a pair.
// NOLINTBEGIN(cppcoreguidelines-no-malloc,misc-new-delete-overloads)
void* operator new(std::size_t size) {
  if (fail_allocations) {
    throw std::bad_alloc();
  }
  if (void* memory = std::malloc(size == 0 ? 1 : size)) {
    return memory;
  }
  throw std::bad_alloc();
}

void operator delete(void* memory) noexcept { std::free(memory); }

void operator delete(void* memory, std::size_t /*size*/) noexcept {
  std::free(memory);
}
// NOLINTEND(cppcoreguidelines-no-malloc,misc-new-delete-overloads)

namespace {

using imce::ErrorCode;
using imce::Result;
using imce::Status;

TEST(Allocation, StatusKeepsCodeAndNativeCodeWithoutMemory) {
  // Longer than any small-string buffer, so that the strings own memory.
  std::string message(64, 'm');
  std::string provider(64, 'p');
  Status status;
  {
    const FailingAllocations failing;
    status = Status(ErrorCode::kProvider, std::move(message),
                    std::move(provider), -4);
  }
  EXPECT_EQ(status.code(), ErrorCode::kProvider);
  EXPECT_EQ(status.native_code(), -4);
  EXPECT_TRUE(status.message().empty());
  EXPECT_TRUE(status.provider().empty());
}

TEST(Allocation, CopiesOfAStatusDoNotAllocate) {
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
