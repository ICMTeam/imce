// SPDX-License-Identifier: Apache-2.0
// Allocation failure of Substructuring::assembled() (CTX-K-DD, M1 layer-end
// change): substructuring.h documents ErrorCode::kAllocation when the copy
// cannot be made. This test binary replaces the global operator new and
// delete (every form, so each allocation and its release stay a pair) so
// that allocations can be made to fail; foundation's host allocations use
// operator new(std::nothrow), which returns null when operator new throws.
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

void* Allocate(std::size_t size) {
  if (fail_allocations) {
    throw std::bad_alloc();
  }
  // The replacement allocates with malloc, paired with free below.
  // NOLINTNEXTLINE(cppcoreguidelines-no-malloc)
  if (void* memory = std::malloc(size == 0 ? 1 : size)) {
    return memory;
  }
  throw std::bad_alloc();
}

// Frees what Allocate took from malloc.
// NOLINTNEXTLINE(cppcoreguidelines-no-malloc)
void Release(void* memory) noexcept { std::free(memory); }

}  // namespace

// Replacing the global allocation functions is what this test is about.
// NOLINTBEGIN(misc-new-delete-overloads)
void* operator new(std::size_t size) { return Allocate(size); }
void* operator new[](std::size_t size) { return Allocate(size); }
void operator delete(void* memory) noexcept { Release(memory); }
void operator delete[](void* memory) noexcept { Release(memory); }
void operator delete(void* memory, std::size_t /*size*/) noexcept {
  Release(memory);
}
void operator delete[](void* memory, std::size_t /*size*/) noexcept {
  Release(memory);
}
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
