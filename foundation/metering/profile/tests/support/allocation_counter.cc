// SPDX-License-Identifier: Apache-2.0
#include "allocation_counter.h"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <new>

// The standalone LeakSanitizer and ThreadSanitizer runtimes define the
// global allocation functions themselves, so a second definition does not
// link: under them (Clang's leak_sanitizer and thread_sanitizer features,
// GCC's __SANITIZE_THREAD__) this binary does not replace them, and what
// needs the replacement is skipped with that reason. AddressSanitizer
// allows the replacement.
#if defined(__has_feature)
#if __has_feature(leak_sanitizer) || __has_feature(thread_sanitizer)
#define IMCE_PROFILE_TEST_REPLACES_ALLOCATION 0
#endif
#endif
#if !defined(IMCE_PROFILE_TEST_REPLACES_ALLOCATION) && \
    defined(__SANITIZE_THREAD__)
#define IMCE_PROFILE_TEST_REPLACES_ALLOCATION 0
#endif
#ifndef IMCE_PROFILE_TEST_REPLACES_ALLOCATION
#define IMCE_PROFILE_TEST_REPLACES_ALLOCATION 1
#endif

namespace imce::internal_profile_allocation_counter {
namespace {

thread_local bool counting = false;
thread_local std::int64_t allocations = 0;

}  // namespace

bool CountingAvailable() noexcept {
  return IMCE_PROFILE_TEST_REPLACES_ALLOCATION != 0;
}

void StartCounting() noexcept {
  allocations = 0;
  counting = true;
}

std::int64_t StopCounting() noexcept {
  counting = false;
  return allocations;
}

}  // namespace imce::internal_profile_allocation_counter

#if IMCE_PROFILE_TEST_REPLACES_ALLOCATION
namespace {

// Counts one allocation of the calling thread while it counts.
void CountOrFail() noexcept {
  using imce::internal_profile_allocation_counter::allocations;
  using imce::internal_profile_allocation_counter::counting;
  if (counting) {
    ++allocations;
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
#endif  // IMCE_PROFILE_TEST_REPLACES_ALLOCATION
// NOLINTEND(misc-new-delete-overloads)
