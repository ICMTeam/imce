// SPDX-License-Identifier: Apache-2.0
// Allocation failure of Substructuring::assembled() (CTX-K-DD, M1 layer-end
// change): substructuring.h documents ErrorCode::kAllocation when the copy
// cannot be made. This test binary replaces the global operator new and
// delete (every form, so each allocation and its release stay a pair) so
// that allocations can be made to fail; foundation's host allocations use
// operator new(std::nothrow), whose replacement returns null when the
// allocation fails.
#include <gtest/gtest.h>

#include <atomic>
#include <cstddef>
#include <cstdlib>
#include <new>
#include <vector>

#include "decomposition_test_support.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "imce/kernels/algebra/substructuring.h"

// The standalone LeakSanitizer and ThreadSanitizer runtimes define the
// global allocation functions themselves, so a second definition does not
// link: under them (Clang's leak_sanitizer and thread_sanitizer features,
// GCC's __SANITIZE_THREAD__) this binary does not replace them, and what
// needs the replacement is skipped with that reason. AddressSanitizer
// allows the replacement.
#if defined(__has_feature)
#if __has_feature(leak_sanitizer) || __has_feature(thread_sanitizer)
#define IMCE_DD_TEST_REPLACES_ALLOCATION 0
#endif
#endif
#if !defined(IMCE_DD_TEST_REPLACES_ALLOCATION) && defined(__SANITIZE_THREAD__)
#define IMCE_DD_TEST_REPLACES_ALLOCATION 0
#endif
#ifndef IMCE_DD_TEST_REPLACES_ALLOCATION
#define IMCE_DD_TEST_REPLACES_ALLOCATION 1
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

#if IMCE_DD_TEST_REPLACES_ALLOCATION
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
#endif  // IMCE_DD_TEST_REPLACES_ALLOCATION

}  // namespace

#if IMCE_DD_TEST_REPLACES_ALLOCATION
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
#endif  // IMCE_DD_TEST_REPLACES_ALLOCATION
// NOLINTEND(misc-new-delete-overloads)

namespace {

using imce::CsrMatrix;
using imce::ErrorCode;
using imce::index_t;
using imce::MakeSubstructuring;
using imce::Result;
using imce::Substructure;
using imce::Substructuring;
using imce::decomposition_test::Csr;
using imce::decomposition_test::Entries;

TEST(SubstructuringAllocation, AssembledReportsAFailedCopy) {
#if !IMCE_DD_TEST_REPLACES_ALLOCATION
  GTEST_SKIP() << "this sanitizer's runtime defines the global allocation "
                  "functions, so the test cannot replace them";
#endif
  // Two substructures [1] sharing unknown 0: A = [2].
  const Entries one{{{0, 0}, 1.0}};
  std::vector<Substructure> subs(2);
  for (Substructure& s : subs) {
    s.matrix = Csr(1, one);
    s.unknowns = {0};
  }
  Result<Substructuring> s = MakeSubstructuring(1, subs);
  ASSERT_TRUE(s.ok()) << s.status().message();
  {
    const FailingAllocations failing;
    const Result<CsrMatrix<double>> copy = s->assembled();
    EXPECT_FALSE(copy.ok());
    EXPECT_EQ(copy.status().code(), ErrorCode::kAllocation);
  }
  // With memory the copy is A = [2].
  const Result<CsrMatrix<double>> copy = s->assembled();
  ASSERT_TRUE(copy.ok()) << copy.status().message();
  EXPECT_EQ(copy->rows(), index_t{1});
  EXPECT_EQ(copy->entries(), index_t{1});
}

}  // namespace
