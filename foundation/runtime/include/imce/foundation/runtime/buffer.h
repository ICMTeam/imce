// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Buffer<T>, owning memory in one space; View<T>, borrowing it; and
 *   Copy(), the only way data move between spaces.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_RUNTIME_BUFFER_H_
#define IMCE_FOUNDATION_RUNTIME_BUFFER_H_

#include <concepts>
#include <cstddef>
#include <memory>
#include <type_traits>
#include <utility>

#include "imce/foundation/core/assert.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/annotations.h"
#include "imce/foundation/runtime/memory_space.h"

namespace imce {

/**
 * @brief The element types a Buffer can hold: trivially copyable,
 *   trivially default-constructible object types without `const` or
 *   `volatile`, which can be copied between spaces byte for byte, aligned
 *   no more strictly than `__STDCPP_DEFAULT_NEW_ALIGNMENT__` (what both the
 *   host and the device allocation guarantee).
 * @tparam T The candidate type.
 * @ingroup imce_foundation
 */
template <typename T>
concept BufferElement =
    std::is_object_v<T> && std::same_as<T, std::remove_cv_t<T>> &&
    std::is_trivially_copyable_v<T> &&
    std::is_trivially_default_constructible_v<T> &&
    alignof(T) <= __STDCPP_DEFAULT_NEW_ALIGNMENT__;

namespace internal_buffer {

/**
 * @brief Allocates `bytes` bytes in `space`, every byte zero.
 *
 * Completes before it returns, the zeroing included. Nonempty device
 * memory is allocated and zeroed on the module's allocation stream, shared by
 * all allocations of the process, and only that stream is waited for (so also
 * allocations other threads have enqueued on it): no dependency on device
 * work launched on the default stream is added, although the zeroing may
 * be delayed while the device is busy with that work.
 * @param[in] space Where to allocate.
 * @param[in] bytes How many bytes; 0 gives a null pointer.
 * @return The memory, aligned to `__STDCPP_DEFAULT_NEW_ALIGNMENT__` or
 *   more; ErrorCode::kAllocation when it cannot be allocated,
 *   ErrorCode::kUnavailable for the device when there is none,
 *   ErrorCode::kProvider (provider `cuda`) for another CUDA error.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<void*> AllocateBytes(MemorySpace space,
                                          std::size_t bytes) noexcept;

/**
 * @brief Frees memory from AllocateBytes(); does nothing for a null pointer.
 *
 * Does not wait: device memory is released once the device work launched
 * before the call has completed.
 * @param[in] space The space `data` was allocated in.
 * @param[in] data The memory.
 * @ingroup imce_foundation
 */
void FreeBytes(MemorySpace space, void* data) noexcept;

/**
 * @brief Copies `bytes` bytes between any two spaces and waits until the
 *   copy has completed; when a device space is involved, also for all
 *   device work launched before it (even when `bytes` is 0).
 * @param[out] destination Where to copy to.
 * @param[in] destination_space The space of `destination`.
 * @param[in] source Where to copy from.
 * @param[in] source_space The space of `source`.
 * @param[in] bytes How many bytes.
 * @return OK; ErrorCode::kUnavailable when a device space is involved and
 *   there is no device; for an error the CUDA runtime reports, also one
 *   left by earlier work, ErrorCode::kProvider (provider `cuda`), or
 *   ErrorCode::kAllocation when it is a CUDA allocation error.
 * @ingroup imce_foundation
 */
[[nodiscard]] Status CopyBytes(void* destination, MemorySpace destination_space,
                               const void* source, MemorySpace source_space,
                               std::size_t bytes) noexcept;

}  // namespace internal_buffer

/**
 * @brief Borrowed access to `size` elements of type `T` in one memory
 *   space.
 *
 * A View does not own its memory and does not extend its lifetime: it is
 * valid while the memory it views is allocated; for a Buffer, until the
 * buffer is destroyed, moved from or assigned to. Copies are shallow.
 * operator[] is callable on the host and on the device; ParallelFor and
 * ParallelReduce check that every View a call lists is in the space where the
 * call executes.
 * @tparam T Element type, a BufferElement.
 * @ingroup imce_foundation
 */
template <BufferElement T>
class View {
 public:
  /**
   * @brief An empty host view.
   * @ingroup imce_foundation
   */
  View() noexcept = default;

  /**
   * @brief Views memory the caller owns.
   * @param[in] data First element, or null when `size` is 0.
   * @param[in] size Number of elements.
   * @param[in] space The space `data` lives in.
   * @pre `size >= 0`, and `data` points to `size` elements in `space` for
   *   as long as the view is used; checked by debug assertions where the
   *   view can see it.
   * @ingroup imce_foundation
   */
  View(T* data, index_t size, MemorySpace space) noexcept
      : data_(data), size_(size), space_(space) {
    IMCE_DEBUG_ASSERT(size >= 0);
    IMCE_DEBUG_ASSERT(data != nullptr || size == 0);
  }

  /**
   * @brief The element at `index`.
   *
   * On the host, a debug build aborts through imce::AssertionFailure() when
   * the view is in device memory (an implicit host access to device
   * memory) or `index` is outside [0, size()). A release build and device
   * code do not check.
   * @param[in] index Position of the element.
   * @return A reference to the element, valid while the viewed memory is.
   * @pre `0 <= index < size()`; on the host, space() is MemorySpace::kHost.
   * @ingroup imce_foundation
   */
  IMCE_HOST_DEVICE T& operator[](index_t index) const noexcept {
#ifndef __CUDA_ARCH__
    IMCE_DEBUG_ASSERT_MESSAGE(space_ == MemorySpace::kHost,
                              "host access to device memory");
    IMCE_DEBUG_ASSERT(index >= 0 && index < size_);
#endif
    return data_[index];
  }

  /**
   * @brief The elements [offset, offset + count) as a view in the same
   *   space.
   * @param[in] offset First element of the subview.
   * @param[in] count Number of elements.
   * @return The subview.
   * @pre `0 <= offset`, `0 <= count` and `offset + count <= size()`;
   *   checked by debug assertions.
   * @ingroup imce_foundation
   */
  [[nodiscard]] View Sub(index_t offset, index_t count) const noexcept {
    IMCE_DEBUG_ASSERT(offset >= 0 && count >= 0 && offset <= size_ &&
                      count <= size_ - offset);
    return View(count == 0 ? nullptr : data_ + offset, count, space_);
  }

  /**
   * @brief The first element.
   * @return The pointer the view was made with, in `space()`; null for a
   *   default-constructed view and for an empty subview.
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE T* data() const noexcept { return data_; }
  /**
   * @brief The number of elements.
   * @return At least 0.
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE index_t size() const noexcept { return size_; }
  /**
   * @brief Where the elements live.
   * @return The space given at construction.
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE MemorySpace space() const noexcept {
    return space_;
  }

 private:
  T* data_ = nullptr;
  index_t size_ = 0;
  MemorySpace space_ = MemorySpace::kHost;
};

/**
 * @brief The memory space of a View of any element type, as the lists of
 *   views of ParallelFor and ParallelReduce hold them.
 * @ingroup imce_foundation
 */
class ViewSpace {
 public:
  /**
   * @brief Takes the space of `view`.
   * @tparam T Element type of the view.
   * @param[in] view The view.
   * @ingroup imce_foundation
   */
  template <BufferElement T>
  // Implicit, so that a call lists views as {x, y, out}.
  // NOLINTNEXTLINE(google-explicit-constructor)
  ViewSpace(const View<T>& view) noexcept : space_(view.space()) {}

  /**
   * @brief The space of the view.
   * @return The space.
   * @ingroup imce_foundation
   */
  [[nodiscard]] MemorySpace space() const noexcept { return space_; }

 private:
  MemorySpace space_;
};

template <BufferElement T>
class Buffer;

/**
 * @brief Allocates a Buffer of `size` elements in `space`, every byte of
 *   them zero.
 *
 * Completes before it returns, the zeroing included. For a nonempty
 * device buffer it waits for the module's allocation stream, shared by all
 * allocations of the process (so also for allocations other threads have
 * enqueued on it), without a dependency on device work launched on the default
 * stream (which may still delay the zeroing while it keeps the device busy).
 * @tparam T Element type, a BufferElement.
 * @param[in] space Where the elements live.
 * @param[in] size Number of elements.
 * @return The buffer; ErrorCode::kInvalidArgument when `size` is negative,
 *   ErrorCode::kOverflow when the byte count does not fit,
 *   ErrorCode::kAllocation when the memory cannot be allocated (a CUDA
 *   allocation error included),
 *   ErrorCode::kUnavailable for the device when there is none,
 *   ErrorCode::kProvider (provider `cuda`) for another CUDA error.
 * @note Does not throw.
 * @ingroup imce_foundation
 */
template <BufferElement T>
[[nodiscard]] Result<Buffer<T>> CreateBuffer(MemorySpace space,
                                             index_t size) noexcept;

/**
 * @brief Owns `size` elements of type `T` in one memory space.
 *
 * Move-only. Created by CreateBuffer(), which reports failures; the elements
 * are reached through view(), and from host code through HostView(), which
 * refuses device memory. Data move between buffers of different spaces only
 * through Copy(). Host only (the object itself; its view() is what device
 * code uses). Not synchronised.
 * @tparam T Element type, a BufferElement.
 * @ingroup imce_foundation
 */
template <BufferElement T>
class Buffer {
 public:
  /**
   * @brief An empty host buffer.
   * @ingroup imce_foundation
   */
  Buffer() noexcept = default;
  /**
   * @brief Not copyable: a copy between spaces is explicit (Copy()).
   * @ingroup imce_foundation
   */
  Buffer(const Buffer&) = delete;
  /**
   * @brief Not copyable: a copy between spaces is explicit (Copy()).
   * @return Never returns.
   * @ingroup imce_foundation
   */
  Buffer& operator=(const Buffer&) = delete;
  /**
   * @brief Takes over the memory of `other`, which is left empty.
   * @param[in,out] other The buffer to move from.
   * @ingroup imce_foundation
   */
  Buffer(Buffer&& other) noexcept
      : data_(std::exchange(other.data_, nullptr)),
        size_(std::exchange(other.size_, 0)),
        space_(std::exchange(other.space_, MemorySpace::kHost)) {}
  /**
   * @brief Frees this buffer's memory and takes over that of `other`, which
   *   is left empty; moving a buffer onto itself changes nothing.
   * @param[in,out] other The buffer to move from.
   * @return `*this`.
   * @ingroup imce_foundation
   */
  Buffer& operator=(Buffer&& other) noexcept {
    if (this != std::addressof(other)) {
      internal_buffer::FreeBytes(space_, data_);
      data_ = std::exchange(other.data_, nullptr);
      size_ = std::exchange(other.size_, 0);
      space_ = std::exchange(other.space_, MemorySpace::kHost);
    }
    return *this;
  }
  /**
   * @brief Frees the memory without waiting: device memory is released
   *   once the device work launched before has completed; host memory at
   *   once (host work completes before ParallelFor returns).
   * @ingroup imce_foundation
   */
  ~Buffer() { internal_buffer::FreeBytes(space_, data_); }

  /**
   * @brief Where the elements live.
   * @return The space given to CreateBuffer().
   * @ingroup imce_foundation
   */
  [[nodiscard]] MemorySpace space() const noexcept { return space_; }
  /**
   * @brief The number of elements.
   * @return At least 0.
   * @ingroup imce_foundation
   */
  [[nodiscard]] index_t size() const noexcept { return size_; }
  /**
   * @brief A view of all elements, in the buffer's space.
   * @return The view, valid until this buffer is destroyed, moved from or
   *   assigned to.
   * @ingroup imce_foundation
   */
  [[nodiscard]] View<T> view() const noexcept {
    return View<T>(data_, size_, space_);
  }
  /**
   * @brief A view of all elements for host code.
   * @return The view; ErrorCode::kMemoryAccess when the buffer is in device
   *   memory: host access to device memory goes through Copy().
   * @ingroup imce_foundation
   */
  [[nodiscard]] Result<View<T>> HostView() const noexcept {
    if (space_ != MemorySpace::kHost) {
      return Status(ErrorCode::kMemoryAccess,
                    "host access to a device buffer; copy it to the host");
    }
    return view();
  }

 private:
  template <BufferElement U>
  friend Result<Buffer<U>> CreateBuffer(MemorySpace space,
                                        index_t size) noexcept;

  Buffer(T* data, index_t size, MemorySpace space) noexcept
      : data_(data), size_(size), space_(space) {}

  T* data_ = nullptr;
  index_t size_ = 0;
  MemorySpace space_ = MemorySpace::kHost;
};

template <BufferElement T>
Result<Buffer<T>> CreateBuffer(MemorySpace space, index_t size) noexcept {
  if (size < 0) {
    return Status(ErrorCode::kInvalidArgument,
                  "a buffer size must not be negative");
  }
  const Result<index_t> bytes =
      CheckedMultiply<index_t>(size, static_cast<index_t>(sizeof(T)));
  if (!bytes.ok()) {
    return bytes.status();
  }
  Result<void*> memory =
      internal_buffer::AllocateBytes(space, static_cast<std::size_t>(*bytes));
  if (!memory.ok()) {
    return memory.status();
  }
  return Buffer<T>(static_cast<T*>(*memory), size, space);
}

/**
 * @brief Copies the elements of `source` into `destination`, between any
 *   two spaces.
 *
 * Once the sizes are found equal and a device buffer is involved, waits
 * for all device work launched before it, also when the buffers are
 * empty; a copy refused for its sizes, and a copy between host buffers, do
 * not wait for device work. Completes before it returns (ADR 0012 item 4).
 * A failure reported after the transfer has started (a CUDA error of the
 * copy or of the wait after it) can leave `destination` modified.
 * @tparam T Element type.
 * @param[in] source The buffer to copy from.
 * @param[in,out] destination The buffer to copy into; its space and size
 *   are kept.
 * @return OK; ErrorCode::kShape when the sizes differ (nothing is copied);
 *   ErrorCode::kUnavailable when a device buffer is involved and there is
 *   no device (a CPU-only build, or no usable device or driver);
 *   for an error the CUDA runtime reports, also one left by earlier device
 *   work, ErrorCode::kProvider (provider `cuda`), or ErrorCode::kAllocation
 *   when it is a CUDA allocation error.
 * @note Does not throw.
 * @ingroup imce_foundation
 */
template <BufferElement T>
[[nodiscard]] Status Copy(const Buffer<T>& source,
                          Buffer<T>& destination) noexcept {
  if (source.size() != destination.size()) {
    return Status(ErrorCode::kShape, "a copy needs buffers of equal size");
  }
  return internal_buffer::CopyBytes(
      destination.view().data(), destination.space(), source.view().data(),
      source.space(), static_cast<std::size_t>(source.size()) * sizeof(T));
}

}  // namespace imce

#endif  // IMCE_FOUNDATION_RUNTIME_BUFFER_H_
