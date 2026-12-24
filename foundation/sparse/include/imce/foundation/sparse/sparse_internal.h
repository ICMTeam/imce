// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Internal to the headers of foundation.sparse: the storage the
 *   matrix classes wrap, the access the factories and routines have to it,
 *   host arrays, the structure checks and the shared host algorithms. Not
 *   part of the umbrella header.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_SPARSE_SPARSE_INTERNAL_H_
#define IMCE_FOUNDATION_SPARSE_SPARSE_INTERNAL_H_

#include <cstddef>
#include <functional>
#include <initializer_list>
#include <limits>
#include <type_traits>
#include <utility>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/scalars/complex.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/annotations.h"
#include "imce/foundation/runtime/memory_space.h"

namespace imce::internal_sparse {

/**
 * @brief Replaces `status` with `next` (nvcc 13 reports the discarded
 *   result of an assignment to a `[[nodiscard]]` type, error 2810).
 * @param[in,out] status The status replaced.
 * @param[in] next The new status.
 * @ingroup imce_foundation
 */
inline void Set(Status& status, Status next) noexcept {
  static_cast<void>(status = std::move(next));
}

/**
 * @brief Whether `T` is `Complex<float>` or `Complex<double>`.
 * @tparam T A sparse scalar type.
 * @ingroup imce_foundation
 */
template <class T>
inline constexpr bool kComplex =
    std::is_same_v<T, Complex<float>> || std::is_same_v<T, Complex<double>>;

/**
 * @brief The complex conjugate of `value`; `value` itself for a real type.
 * @tparam T A sparse scalar type.
 * @param[in] value The value.
 * @return Its conjugate.
 * @ingroup imce_foundation
 */
template <class T>
[[nodiscard]] IMCE_HOST_DEVICE constexpr T Conjugate(T value) noexcept {
  if constexpr (kComplex<T>) {
    return Conj(value);
  } else {
    return value;
  }
}

/**
 * @brief The bytes the elements of a view or an array lie in,
 *   `[begin, end)`; both null without elements.
 * @ingroup imce_foundation
 */
struct Span {
  const std::byte* begin = nullptr;  ///< The first byte.
  const std::byte* end = nullptr;    ///< One past the last byte.
};

/**
 * @brief The span of a view.
 * @tparam View An ArrayView or ReadOnlyArrayView.
 * @param[in] view The view.
 * @return Its span.
 * @ingroup imce_foundation
 */
template <class View>
[[nodiscard]] Span SpanOf(const View& view) noexcept {
  if (view.size() == 0) {
    return {};
  }
  using Element = std::remove_cvref_t<decltype(*view.data())>;
  const auto* begin = reinterpret_cast<const std::byte*>(view.data());
  return {begin, begin + (view.layout().required_span() *
                          static_cast<index_t>(sizeof(Element)))};
}

/**
 * @brief Refuses an operand a routine writes whose span meets the span of
 *   another operand.
 * @param[in] written The span of the operand written.
 * @param[in] others The spans of the other operands.
 * @return OK, or ErrorCode::kInvalidArgument.
 * @ingroup imce_foundation
 */
[[nodiscard]] inline Status CheckWritten(
    Span written, std::initializer_list<Span> others) noexcept {
  if (written.begin == nullptr) {
    return Status::Ok();
  }
  const std::less<> before;
  for (const Span& other : others) {
    if (other.begin != nullptr && before(written.begin, other.end) &&
        before(other.begin, written.end)) {
      return Status(ErrorCode::kInvalidArgument,
                    "an operand the routine writes shares memory with "
                    "another operand");
    }
  }
  return Status::Ok();
}

/**
 * @brief The storage of a compressed matrix (CSR or CSC): `major` lines
 *   (rows of a CSR, columns of a CSC) of `minor` positions each; line
 *   @f$l@f$ holds the entries `offsets[l]` to `offsets[l + 1] - 1`, whose
 *   positions in the line are `indices` and whose values are `values`.
 *   Default-constructed and moved-from storage is 0 by 0 with no arrays.
 * @tparam T The value type.
 * @ingroup imce_foundation
 */
template <class T>
struct Compressed {
  index_t major = 0;          ///< The number of lines.
  index_t minor = 0;          ///< The positions in a line.
  Array<index_t, 1> offsets;  ///< `major + 1` offsets, or none.
  Array<index_t, 1> indices;  ///< The position of each entry.
  Array<T, 1> values;         ///< The value of each entry.

  Compressed() noexcept = default;
  Compressed(const Compressed&) = delete;
  Compressed& operator=(const Compressed&) = delete;
  /**
   * @brief Takes the storage of `other`, which becomes 0 by 0.
   * @param[in,out] other The storage moved from.
   * @ingroup imce_foundation
   */
  Compressed(Compressed&& other) noexcept
      : major(std::exchange(other.major, 0)),
        minor(std::exchange(other.minor, 0)),
        offsets(std::move(other.offsets)),
        indices(std::move(other.indices)),
        values(std::move(other.values)) {}
  /**
   * @brief Takes the storage of `other`, which becomes 0 by 0.
   * @param[in,out] other The storage moved from.
   * @return This storage.
   * @ingroup imce_foundation
   */
  Compressed& operator=(Compressed&& other) noexcept {
    if (this != &other) {
      major = std::exchange(other.major, 0);
      minor = std::exchange(other.minor, 0);
      offsets = std::move(other.offsets);
      indices = std::move(other.indices);
      values = std::move(other.values);
    }
    return *this;
  }
  ~Compressed() = default;
};

/**
 * @brief The storage of a coordinate matrix: entry @f$k@f$ is at row
 *   `row_indices[k]` and column `col_indices[k]` with value `values[k]`.
 *   Default-constructed and moved-from storage is 0 by 0 with no arrays.
 * @tparam T The value type.
 * @ingroup imce_foundation
 */
template <class T>
struct Triplets {
  index_t rows = 0;               ///< The number of rows.
  index_t cols = 0;               ///< The number of columns.
  Array<index_t, 1> row_indices;  ///< The row of each entry.
  Array<index_t, 1> col_indices;  ///< The column of each entry.
  Array<T, 1> values;             ///< The value of each entry.

  Triplets() noexcept = default;
  Triplets(const Triplets&) = delete;
  Triplets& operator=(const Triplets&) = delete;
  /**
   * @brief Takes the storage of `other`, which becomes 0 by 0.
   * @param[in,out] other The storage moved from.
   * @ingroup imce_foundation
   */
  Triplets(Triplets&& other) noexcept
      : rows(std::exchange(other.rows, 0)),
        cols(std::exchange(other.cols, 0)),
        row_indices(std::move(other.row_indices)),
        col_indices(std::move(other.col_indices)),
        values(std::move(other.values)) {}
  /**
   * @brief Takes the storage of `other`, which becomes 0 by 0.
   * @param[in,out] other The storage moved from.
   * @return This storage.
   * @ingroup imce_foundation
   */
  Triplets& operator=(Triplets&& other) noexcept {
    if (this != &other) {
      rows = std::exchange(other.rows, 0);
      cols = std::exchange(other.cols, 0);
      row_indices = std::move(other.row_indices);
      col_indices = std::move(other.col_indices);
      values = std::move(other.values);
    }
    return *this;
  }
  ~Triplets() = default;
};

/**
 * @brief The access of the factories and routines to the storage of the
 *   matrix classes, which are friends of it.
 * @ingroup imce_foundation
 */
struct Access {
  /**
   * @brief The storage of a matrix.
   * @tparam Matrix CooMatrix, CsrMatrix or CscMatrix.
   * @param[in] matrix The matrix.
   * @return Its storage.
   * @ingroup imce_foundation
   */
  template <class Matrix>
  [[nodiscard]] static const auto& Storage(const Matrix& matrix) noexcept {
    return matrix.storage_;
  }

  /**
   * @brief A matrix that takes `storage`, which the caller has checked.
   * @tparam Matrix CooMatrix, CsrMatrix or CscMatrix.
   * @tparam S Its storage type.
   * @param[in,out] storage The storage, moved from.
   * @return The matrix.
   * @ingroup imce_foundation
   */
  template <class Matrix, class S>
  [[nodiscard]] static Matrix Make(S&& storage) noexcept {
    Matrix matrix;
    matrix.storage_ = std::forward<S>(storage);
    return matrix;
  }
};

/**
 * @brief A host array of `size` elements, every element zero.
 * @tparam U The element type.
 * @param[in] size The number of elements, at least 0.
 * @return The array, or the failure of the allocation.
 * @ingroup imce_foundation
 */
template <class U>
[[nodiscard]] Result<Array<U, 1>> HostArray(index_t size) noexcept {
  const Result<Extents<1>> extents = MakeExtents(size);
  if (!extents.ok()) {
    return extents.status();
  }
  return CreateArray<U>(MemorySpace::kHost, *extents);
}

/**
 * @brief A copy of `source` in `space`.
 * @tparam U The element type.
 * @param[in] source The array copied.
 * @param[in] space The space of the copy.
 * @return The copy, or the failure of the allocation or the copy.
 * @ingroup imce_foundation
 */
template <class U>
[[nodiscard]] Result<Array<U, 1>> CopyTo(const Array<U, 1>& source,
                                         MemorySpace space) noexcept {
  Result<Array<U, 1>> copy = CreateArray<U>(space, source.extents());
  if (!copy.ok()) {
    return copy.status();
  }
  Status copied = Copy(source, *copy);
  if (!copied.ok()) {
    return copied;
  }
  return copy;
}

/**
 * @brief Refuses `space` unless it is the host, for the routines that run
 *   on the host only.
 * @param[in] space The space of a matrix.
 * @return OK, or ErrorCode::kMemoryAccess.
 * @ingroup imce_foundation
 */
[[nodiscard]] inline Status HostOnly(MemorySpace space) noexcept {
  if (space != MemorySpace::kHost) {
    return Status(ErrorCode::kMemoryAccess,
                  "this sparse routine runs on the host: copy the matrix to "
                  "the host first (ToSpace)");
  }
  return Status::Ok();
}

/**
 * @brief Refuses a negative row or column count.
 * @param[in] rows The rows.
 * @param[in] cols The columns.
 * @return OK, or ErrorCode::kInvalidArgument.
 * @ingroup imce_foundation
 */
[[nodiscard]] inline Status CheckDimensions(index_t rows,
                                            index_t cols) noexcept {
  if (rows < 0 || cols < 0) {
    return Status(ErrorCode::kInvalidArgument,
                  "a sparse matrix needs nonnegative rows and columns");
  }
  return Status::Ok();
}

/**
 * @brief The refusal of one array passed for two index arguments of a
 *   factory, which would be validated twice and moved twice.
 * @return ErrorCode::kInvalidArgument.
 * @ingroup imce_foundation
 */
[[nodiscard]] inline Status OneArrayTwice() noexcept {
  return Status(ErrorCode::kInvalidArgument,
                "a sparse matrix needs two different index arrays");
}

/**
 * @brief Refuses arrays that are not on the host, for the factories.
 * @param[in] spaces The spaces of the arrays.
 * @return OK, or ErrorCode::kMemoryAccess.
 * @ingroup imce_foundation
 */
[[nodiscard]] inline Status HostArrays(
    std::initializer_list<MemorySpace> spaces) noexcept {
  for (const MemorySpace space : spaces) {
    if (space != MemorySpace::kHost) {
      return Status(ErrorCode::kMemoryAccess,
                    "a sparse matrix is made from host arrays; copy it to "
                    "the device afterwards (ToSpace)");
    }
  }
  return Status::Ok();
}

/**
 * @brief Checks compressed storage: `offsets` has `major + 1` elements,
 *   starts at 0, never decreases and ends at the number of entries, which
 *   `indices` and `values` both have; each index is in `[0, minor)` and the
 *   indices of each line strictly increase.
 * @param[in] major The lines, at least 0.
 * @param[in] minor The positions in a line, at least 0.
 * @param[in] offsets The offsets (host).
 * @param[in] offset_count The elements of `offsets`.
 * @param[in] indices The indices (host).
 * @param[in] index_count The elements of `indices`.
 * @param[in] value_count The elements of the values.
 * @return OK; ErrorCode::kShape for counts that disagree;
 *   ErrorCode::kInvalidArgument for offsets or indices that break the
 *   rules.
 * @ingroup imce_foundation
 */
[[nodiscard]] inline Status CheckCompressed(
    index_t major, index_t minor, const index_t* offsets, index_t offset_count,
    const index_t* indices, index_t index_count, index_t value_count) noexcept {
  if (major == std::numeric_limits<index_t>::max() ||
      offset_count != major + 1) {
    return Status(ErrorCode::kShape,
                  "compressed storage needs one offset more than lines");
  }
  if (index_count != value_count) {
    return Status(ErrorCode::kShape,
                  "compressed storage needs as many indices as values");
  }
  if (offsets[0] != 0 || offsets[major] != index_count) {
    return Status(ErrorCode::kInvalidArgument,
                  "compressed offsets must start at 0 and end at the number "
                  "of entries");
  }
  for (index_t line = 0; line < major; ++line) {
    const index_t begin = offsets[line];
    const index_t end = offsets[line + 1];
    if (end < begin || end > index_count) {
      return Status(ErrorCode::kInvalidArgument,
                    "compressed offsets must not decrease");
    }
    for (index_t k = begin; k < end; ++k) {
      if (indices[k] < 0 || indices[k] >= minor) {
        return Status(ErrorCode::kInvalidArgument,
                      "a sparse index lies outside the matrix");
      }
      if (k > begin && indices[k] <= indices[k - 1]) {
        return Status(ErrorCode::kInvalidArgument,
                      "the indices of a compressed line must strictly "
                      "increase (sorted, no duplicates)");
      }
    }
  }
  return Status::Ok();
}

/**
 * @brief Allocates host compressed storage of `major` lines, `minor`
 *   positions and `entries` entries (offsets, indices and values zero).
 * @tparam T The value type.
 * @param[in] major The lines.
 * @param[in] minor The positions in a line.
 * @param[in] entries The entries.
 * @return The storage; ErrorCode::kOverflow when `major + 1` does not fit
 *   index_t; or the failure of an allocation.
 * @ingroup imce_foundation
 */
template <class T>
[[nodiscard]] Result<Compressed<T>> AllocateCompressed(
    index_t major, index_t minor, index_t entries) noexcept {
  if (major == std::numeric_limits<index_t>::max()) {
    return Status(ErrorCode::kOverflow,
                  "the offsets of a compressed matrix (one more than its "
                  "lines) do not fit index_t");
  }
  Compressed<T> made;
  made.major = major;
  made.minor = minor;
  Result<Array<index_t, 1>> offsets = HostArray<index_t>(major + 1);
  if (!offsets.ok()) {
    return offsets.status();
  }
  Result<Array<index_t, 1>> indices = HostArray<index_t>(entries);
  if (!indices.ok()) {
    return indices.status();
  }
  Result<Array<T, 1>> values = HostArray<T>(entries);
  if (!values.ok()) {
    return values.status();
  }
  made.offsets = std::move(offsets).value();
  made.indices = std::move(indices).value();
  made.values = std::move(values).value();
  return made;
}

/**
 * @brief The number of entries of compressed storage.
 * @tparam T The value type.
 * @param[in] storage The storage.
 * @return The entries.
 * @ingroup imce_foundation
 */
template <class T>
[[nodiscard]] index_t Entries(const Compressed<T>& storage) noexcept {
  return storage.values.size();
}

/**
 * @brief The offset that starts line `line` of host storage (0 for storage
 *   without offsets, which has no line).
 * @tparam T The value type.
 * @param[in] storage The storage.
 * @param[in] line The line, in `[0, major]`.
 * @return The offset.
 * @ingroup imce_foundation
 */
template <class T>
[[nodiscard]] index_t Offset(const Compressed<T>& storage,
                             index_t line) noexcept {
  return storage.offsets.size() == 0 ? 0 : storage.offsets.view().data()[line];
}

/**
 * @brief Host compressed storage with the lines and positions exchanged:
 *   the storage of the same matrix in the other compressed format, or of
 *   the transpose in the same format. The entries of each new line come in
 *   the order of the old lines, so they strictly increase.
 * @tparam T The value type.
 * @param[in] source Host storage.
 * @param[in] conjugate Whether to conjugate the values (complex types).
 * @return The exchanged storage; ErrorCode::kOverflow when its offsets do
 *   not fit index_t; or the failure of an allocation.
 * @ingroup imce_foundation
 */
template <class T>
[[nodiscard]] Result<Compressed<T>> Exchange(const Compressed<T>& source,
                                             bool conjugate) noexcept {
  const index_t entries = Entries(source);
  Result<Compressed<T>> made =
      AllocateCompressed<T>(source.minor, source.major, entries);
  if (!made.ok()) {
    return made.status();
  }
  const index_t* in_index = source.indices.view().data();
  const T* in_value = source.values.view().data();
  index_t* offsets = made->offsets.view().data();
  index_t* out_index = made->indices.view().data();
  T* out_value = made->values.view().data();
  for (index_t k = 0; k < entries; ++k) {  // count, shifted by one
    ++offsets[in_index[k] + 1];
  }
  for (index_t line = 0; line < source.minor; ++line) {
    offsets[line + 1] += offsets[line];
  }
  // offsets[l] is now the start of new line l; `next` advances through it.
  Result<Array<index_t, 1>> next_array = HostArray<index_t>(source.minor);
  if (!next_array.ok()) {
    return next_array.status();
  }
  index_t* next = next_array->view().data();
  for (index_t line = 0; line < source.minor; ++line) {
    next[line] = offsets[line];
  }
  for (index_t line = 0; line < source.major; ++line) {
    for (index_t k = Offset(source, line); k < Offset(source, line + 1); ++k) {
      const index_t slot = next[in_index[k]]++;
      out_index[slot] = line;
      out_value[slot] = conjugate ? Conjugate(in_value[k]) : in_value[k];
    }
  }
  return made;
}

}  // namespace imce::internal_sparse

#endif  // IMCE_FOUNDATION_SPARSE_SPARSE_INTERNAL_H_
