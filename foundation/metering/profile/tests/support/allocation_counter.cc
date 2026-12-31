// SPDX-License-Identifier: Apache-2.0
#include "allocation_counter.h"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <new>

namespace imce::internal_profile_allocation_counter {
namespace {

thread_local bool counting = false;
thread_local std::int64_t allocations = 0;

}  // namespace

void StartCounting() noexcept {
  allocations = 0;
  counting = true;
}

std::int64_t StopCounting() noexcept {
  counting = false;
  return allocations;
}

}  // namespace imce::internal_profile_allocation_counter

void* operator new(std::size_t size) {
  using imce::internal_profile_allocation_counter::allocations;
  using imce::internal_profile_allocation_counter::counting;
  if (counting) {
    ++allocations;
  }
  void* memory = std::malloc(size == 0 ? 1 : size);
  if (memory == nullptr) {
    throw std::bad_alloc();
  }
  return memory;
}

void operator delete(void* memory) noexcept { std::free(memory); }

void operator delete(void* memory, std::size_t /*size*/) noexcept {
  std::free(memory);
}
