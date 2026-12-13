// SPDX-License-Identifier: Apache-2.0
// Tests of MemorySpace (CTX-F-RUNTIME A3): the names that
// research/interfaces/runtime.json lists.
#include "imce/foundation/runtime/memory_space.h"

#include <gtest/gtest.h>

#include <cstdint>

namespace {

using imce::MemorySpace;

static_assert(imce::kMemorySpaceCount == 2);
static_assert(imce::MemorySpaceName(MemorySpace::kHost) == "host");
static_assert(imce::MemorySpaceName(MemorySpace::kDevice) == "device");

TEST(MemorySpace, NamesAreThoseOfTheInterface) {
  EXPECT_EQ(imce::MemorySpaceName(MemorySpace::kHost), "host");
  EXPECT_EQ(imce::MemorySpaceName(MemorySpace::kDevice), "device");
  // A value outside the enumeration is what the test is about.
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  EXPECT_EQ(imce::MemorySpaceName(static_cast<MemorySpace>(std::uint8_t{7})),
            "unknown");
}

}  // namespace
