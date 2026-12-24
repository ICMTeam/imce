// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Sparse matrices in coordinate (COO), compressed sparse row (CSR)
 *   and compressed sparse column (CSC) format, for `float`, `double`,
 *   `Complex<float>` and `Complex<double>` values and index_t indices, in
 *   either memory space.
 *
 * A matrix of @f$m@f$ rows and @f$n@f$ columns stores some of its
 * entries; every entry it does not store is zero. A stored entry may hold
 * the value zero (an explicit zero): structure and values are separate.
 *
 * - **COO** stores, for each entry @f$k@f$, its row, its column and its
 *   value, in any order; an entry may be stored more than once (a
 *   duplicate), and the matrix then means the sum of the duplicates. The
 *   conversions to CSR and CSC decide what a duplicate does
 *   (DuplicatePolicy).
 * - **CSR** stores the rows one after another: row @f$i@f$ holds the
 *   entries `row_offsets()[i]` to `row_offsets()[i + 1] - 1`, with their
 *   columns in `col_indices()`, strictly increasing within the row (sorted
 *   and without duplicates), and their values in `values()`.
 * - **CSC** is CSR with rows and columns exchanged: column @f$j@f$ holds
 *   `col_offsets()[j]` to `col_offsets()[j + 1] - 1`, with strictly
 *   increasing rows `row_indices()`.
 *
 * The factories MakeCoo(), MakeCsr() and MakeCsc() take host arrays and
 * validate the structure; they refuse, keeping nothing: with
 * ErrorCode::kInvalidArgument, negative rows or columns, one array passed
 * for both index arguments, offsets that do
 * not start at 0, decrease or do not end at the number of entries, an
 * index outside the matrix, or (CSR and CSC) indices of a line that do not
 * strictly increase; with ErrorCode::kShape, arrays whose sizes disagree
 * (offsets need one element more than lines; indices and values one per
 * entry); with ErrorCode::kMemoryAccess, an array not on the host. Every
 * matrix therefore holds valid structure. ToSpace() copies a matrix to
 * the other space (to the device, where the routines of sparse_blas.h
 * that state it run on it). The values may be changed through `values()`;
 * the structure only through a new matrix.
 *
 * A default-constructed or moved-from matrix is 0 by 0 on the host and
 * stores no array (its offsets have no element); every routine accepts it
 * as a 0 by 0 matrix.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_SPARSE_SPARSE_FORMATS_H_
#define IMCE_FOUNDATION_SPARSE_SPARSE_FORMATS_H_

#include <concepts>
#include <cstdint>
#include <utility>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/scalars/complex.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/sparse/sparse_internal.h"

namespace imce {

/**
 * @brief The value types of the sparse matrices: `float`, `double`,
 *   `Complex<float>` and `Complex<double>`.
 * @ingroup imce_foundation
 */
template <class T>
concept SparseScalar =
    std::same_as<T, float> || std::same_as<T, double> ||
    std::same_as<T, Complex<float>> || std::same_as<T, Complex<double>>;

/**
 * @brief What a conversion from COO does with an entry stored more than
 *   once.
 * @ingroup imce_foundation
 */
enum class DuplicatePolicy : std::uint8_t {
  kSum,     ///< One entry whose value is the sum of the duplicates, added in
            ///< the order they are stored.
  kRefuse,  ///< Refuse the conversion with ErrorCode::kInvalidArgument.
};

/**
 * @brief What a routine that makes a matrix does with an entry whose value
 *   is zero (`value == T{}`, so also @f$-0@f$; a NaN is not zero).
 * @ingroup imce_foundation
 */
enum class ExplicitZeros : std::uint8_t {
  kKeep,  ///< Store it: the structure does not depend on the values.
  kDrop,  ///< Leave it out of the structure.
};

/**
 * @brief A sparse matrix in coordinate format (see the file). Move-only.
 * @tparam T A SparseScalar.
 * @ingroup imce_foundation
 */
template <SparseScalar T>
class CooMatrix {
 public:
  /**
   * @brief A 0 by 0 matrix on the host.
   * @ingroup imce_foundation
   */
  CooMatrix() noexcept = default;
  CooMatrix(const CooMatrix&) = delete;
  CooMatrix& operator=(const CooMatrix&) = delete;
  /**
   * @brief Takes the matrix of `other`, which becomes 0 by 0.
   * @param[in,out] other The matrix moved from.
   * @ingroup imce_foundation
   */
  CooMatrix(CooMatrix&& other) noexcept = default;
  /**
   * @brief Takes the matrix of `other`, which becomes 0 by 0.
   * @param[in,out] other The matrix moved from.
   * @return This matrix.
   * @ingroup imce_foundation
   */
  CooMatrix& operator=(CooMatrix&& other) noexcept = default;
  ~CooMatrix() = default;

  /**
   * @brief The number of rows.
   * @return @f$m@f$.
   * @ingroup imce_foundation
   */
  [[nodiscard]] index_t rows() const noexcept { return storage_.rows; }
  /**
   * @brief The number of columns.
   * @return @f$n@f$.
   * @ingroup imce_foundation
   */
  [[nodiscard]] index_t cols() const noexcept { return storage_.cols; }
  /**
   * @brief The number of stored entries, duplicates included.
   * @return The entries.
   * @ingroup imce_foundation
   */
  [[nodiscard]] index_t entries() const noexcept {
    return storage_.values.size();
  }
  /**
   * @brief Where the arrays are.
   * @return The space.
   * @ingroup imce_foundation
   */
  [[nodiscard]] MemorySpace space() const noexcept {
    return storage_.values.space();
  }
  /**
   * @brief The row of each entry.
   * @return A view of `entries()` elements.
   * @ingroup imce_foundation
   */
  [[nodiscard]] ReadOnlyArrayView<index_t, 1> row_indices() const noexcept {
    return storage_.row_indices.view();
  }
  /**
   * @brief The column of each entry.
   * @return A view of `entries()` elements.
   * @ingroup imce_foundation
   */
  [[nodiscard]] ReadOnlyArrayView<index_t, 1> col_indices() const noexcept {
    return storage_.col_indices.view();
  }
  /**
   * @brief The value of each entry, writable.
   * @return A view of `entries()` elements.
   * @ingroup imce_foundation
   */
  [[nodiscard]] ArrayView<T, 1> values() const noexcept {
    return storage_.values.view();
  }

 private:
  friend struct internal_sparse::Access;
  internal_sparse::Triplets<T> storage_;
};

/**
 * @brief A sparse matrix in compressed sparse row format (see the file).
 *   Move-only.
 * @tparam T A SparseScalar.
 * @ingroup imce_foundation
 */
template <SparseScalar T>
class CsrMatrix {
 public:
  /**
   * @brief A 0 by 0 matrix on the host.
   * @ingroup imce_foundation
   */
  CsrMatrix() noexcept = default;
  CsrMatrix(const CsrMatrix&) = delete;
  CsrMatrix& operator=(const CsrMatrix&) = delete;
  /**
   * @brief Takes the matrix of `other`, which becomes 0 by 0.
   * @param[in,out] other The matrix moved from.
   * @ingroup imce_foundation
   */
  CsrMatrix(CsrMatrix&& other) noexcept = default;
  /**
   * @brief Takes the matrix of `other`, which becomes 0 by 0.
   * @param[in,out] other The matrix moved from.
   * @return This matrix.
   * @ingroup imce_foundation
   */
  CsrMatrix& operator=(CsrMatrix&& other) noexcept = default;
  ~CsrMatrix() = default;

  /**
   * @brief The number of rows.
   * @return @f$m@f$.
   * @ingroup imce_foundation
   */
  [[nodiscard]] index_t rows() const noexcept { return storage_.major; }
  /**
   * @brief The number of columns.
   * @return @f$n@f$.
   * @ingroup imce_foundation
   */
  [[nodiscard]] index_t cols() const noexcept { return storage_.minor; }
  /**
   * @brief The number of stored entries.
   * @return The entries.
   * @ingroup imce_foundation
   */
  [[nodiscard]] index_t entries() const noexcept {
    return storage_.values.size();
  }
  /**
   * @brief Where the arrays are.
   * @return The space.
   * @ingroup imce_foundation
   */
  [[nodiscard]] MemorySpace space() const noexcept {
    return storage_.values.space();
  }
  /**
   * @brief Where each row starts, and the number of entries last.
   * @return A view of `rows() + 1` elements (none for a default-constructed
   *   matrix).
   * @ingroup imce_foundation
   */
  [[nodiscard]] ReadOnlyArrayView<index_t, 1> row_offsets() const noexcept {
    return storage_.offsets.view();
  }
  /**
   * @brief The column of each entry, strictly increasing within a row.
   * @return A view of `entries()` elements.
   * @ingroup imce_foundation
   */
  [[nodiscard]] ReadOnlyArrayView<index_t, 1> col_indices() const noexcept {
    return storage_.indices.view();
  }
  /**
   * @brief The value of each entry, writable.
   * @return A view of `entries()` elements.
   * @ingroup imce_foundation
   */
  [[nodiscard]] ArrayView<T, 1> values() const noexcept {
    return storage_.values.view();
  }

 private:
  friend struct internal_sparse::Access;
  internal_sparse::Compressed<T> storage_;
};

/**
 * @brief A sparse matrix in compressed sparse column format (see the
 *   file). Move-only.
 * @tparam T A SparseScalar.
 * @ingroup imce_foundation
 */
template <SparseScalar T>
class CscMatrix {
 public:
  /**
   * @brief A 0 by 0 matrix on the host.
   * @ingroup imce_foundation
   */
  CscMatrix() noexcept = default;
  CscMatrix(const CscMatrix&) = delete;
  CscMatrix& operator=(const CscMatrix&) = delete;
  /**
   * @brief Takes the matrix of `other`, which becomes 0 by 0.
   * @param[in,out] other The matrix moved from.
   * @ingroup imce_foundation
   */
  CscMatrix(CscMatrix&& other) noexcept = default;
  /**
   * @brief Takes the matrix of `other`, which becomes 0 by 0.
   * @param[in,out] other The matrix moved from.
   * @return This matrix.
   * @ingroup imce_foundation
   */
  CscMatrix& operator=(CscMatrix&& other) noexcept = default;
  ~CscMatrix() = default;

  /**
   * @brief The number of rows.
   * @return @f$m@f$.
   * @ingroup imce_foundation
   */
  [[nodiscard]] index_t rows() const noexcept { return storage_.minor; }
  /**
   * @brief The number of columns.
   * @return @f$n@f$.
   * @ingroup imce_foundation
   */
  [[nodiscard]] index_t cols() const noexcept { return storage_.major; }
  /**
   * @brief The number of stored entries.
   * @return The entries.
   * @ingroup imce_foundation
   */
  [[nodiscard]] index_t entries() const noexcept {
    return storage_.values.size();
  }
  /**
   * @brief Where the arrays are.
   * @return The space.
   * @ingroup imce_foundation
   */
  [[nodiscard]] MemorySpace space() const noexcept {
    return storage_.values.space();
  }
  /**
   * @brief Where each column starts, and the number of entries last.
   * @return A view of `cols() + 1` elements (none for a default-constructed
   *   matrix).
   * @ingroup imce_foundation
   */
  [[nodiscard]] ReadOnlyArrayView<index_t, 1> col_offsets() const noexcept {
    return storage_.offsets.view();
  }
  /**
   * @brief The row of each entry, strictly increasing within a column.
   * @return A view of `entries()` elements.
   * @ingroup imce_foundation
   */
  [[nodiscard]] ReadOnlyArrayView<index_t, 1> row_indices() const noexcept {
    return storage_.indices.view();
  }
  /**
   * @brief The value of each entry, writable.
   * @return A view of `entries()` elements.
   * @ingroup imce_foundation
   */
  [[nodiscard]] ArrayView<T, 1> values() const noexcept {
    return storage_.values.view();
  }

 private:
  friend struct internal_sparse::Access;
  internal_sparse::Compressed<T> storage_;
};

/**
 * @brief A COO matrix of `rows` by `cols` that takes the three host
 *   arrays, after validating them (see the file). Duplicates and any order
 *   are allowed.
 * @tparam T A SparseScalar.
 * @param[in] rows @f$m@f$.
 * @param[in] cols @f$n@f$.
 * @param[in,out] row_indices The row of each entry, in @f$[0, m)@f$;
 *   moved from only on success.
 * @param[in,out] col_indices The column of each entry, in @f$[0, n)@f$;
 *   moved from only on success.
 * @param[in,out] values The value of each entry; moved from only on
 *   success.
 * @return The matrix, or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <SparseScalar T>
[[nodiscard]] Result<CooMatrix<T>> MakeCoo(index_t rows, index_t cols,
                                           Array<index_t, 1>& row_indices,
                                           Array<index_t, 1>& col_indices,
                                           Array<T, 1>& values) noexcept {
  // One array object as both index arguments (checked first, so that the
  // moves below never see one object twice).
  if (&row_indices == &col_indices) {
    return internal_sparse::OneArrayTwice();
  }
  Status checked = internal_sparse::CheckDimensions(rows, cols);
  if (checked.ok()) {
    internal_sparse::Set(checked, internal_sparse::HostArrays(
                                      {row_indices.space(), col_indices.space(),
                                       values.space()}));
  }
  if (!checked.ok()) {
    return checked;
  }
  const index_t count = values.size();
  if (row_indices.size() != count || col_indices.size() != count) {
    return Status(ErrorCode::kShape,
                  "a COO matrix needs as many rows and columns as values");
  }
  const index_t* row = row_indices.view().data();
  const index_t* col = col_indices.view().data();
  for (index_t k = 0; k < count; ++k) {
    if (row[k] < 0 || row[k] >= rows || col[k] < 0 || col[k] >= cols) {
      return Status(ErrorCode::kInvalidArgument,
                    "a sparse index lies outside the matrix");
    }
  }
  internal_sparse::Triplets<T> storage;
  storage.rows = rows;
  storage.cols = cols;
  storage.row_indices = std::move(row_indices);
  storage.col_indices = std::move(col_indices);
  storage.values = std::move(values);
  return internal_sparse::Access::Make<CooMatrix<T>>(std::move(storage));
}

namespace internal_sparse {

/**
 * @brief Validates host compressed storage and takes the arrays.
 * @tparam T A SparseScalar.
 * @param[in] major The lines.
 * @param[in] minor The positions in a line.
 * @param[in,out] offsets The offsets; moved from only on success.
 * @param[in,out] indices The indices; moved from only on success.
 * @param[in,out] values The values; moved from only on success.
 * @return The storage, or the refusal of sparse_formats.h.
 * @ingroup imce_foundation
 */
template <class T>
[[nodiscard]] Result<Compressed<T>> TakeCompressed(
    index_t major, index_t minor, Array<index_t, 1>& offsets,
    Array<index_t, 1>& indices, Array<T, 1>& values) noexcept {
  // One array object as both index arguments (checked first, so that the
  // moves below never see one object twice).
  if (&offsets == &indices) {
    return OneArrayTwice();
  }
  Status checked = CheckDimensions(major, minor);
  if (checked.ok()) {
    internal_sparse::Set(checked, HostArrays({offsets.space(), indices.space(),
                                              values.space()}));
  }
  if (checked.ok()) {
    Set(checked,
        CheckCompressed(major, minor, offsets.view().data(), offsets.size(),
                        indices.view().data(), indices.size(), values.size()));
  }
  if (!checked.ok()) {
    return checked;
  }
  Compressed<T> storage;
  storage.major = major;
  storage.minor = minor;
  storage.offsets = std::move(offsets);
  storage.indices = std::move(indices);
  storage.values = std::move(values);
  return storage;
}

}  // namespace internal_sparse

/**
 * @brief A CSR matrix of `rows` by `cols` that takes the three host
 *   arrays, after validating them (see the file).
 * @tparam T A SparseScalar.
 * @param[in] rows @f$m@f$.
 * @param[in] cols @f$n@f$.
 * @param[in,out] row_offsets @f$m + 1@f$ offsets; moved from only on
 *   success.
 * @param[in,out] col_indices The column of each entry; moved from only on
 *   success.
 * @param[in,out] values The value of each entry; moved from only on
 *   success.
 * @return The matrix, or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <SparseScalar T>
[[nodiscard]] Result<CsrMatrix<T>> MakeCsr(index_t rows, index_t cols,
                                           Array<index_t, 1>& row_offsets,
                                           Array<index_t, 1>& col_indices,
                                           Array<T, 1>& values) noexcept {
  Result<internal_sparse::Compressed<T>> storage =
      internal_sparse::TakeCompressed<T>(rows, cols, row_offsets, col_indices,
                                         values);
  if (!storage.ok()) {
    return storage.status();
  }
  return internal_sparse::Access::Make<CsrMatrix<T>>(
      std::move(storage).value());
}

/**
 * @brief A CSC matrix of `rows` by `cols` that takes the three host
 *   arrays, after validating them (see the file).
 * @tparam T A SparseScalar.
 * @param[in] rows @f$m@f$.
 * @param[in] cols @f$n@f$.
 * @param[in,out] col_offsets @f$n + 1@f$ offsets; moved from only on
 *   success.
 * @param[in,out] row_indices The row of each entry; moved from only on
 *   success.
 * @param[in,out] values The value of each entry; moved from only on
 *   success.
 * @return The matrix, or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <SparseScalar T>
[[nodiscard]] Result<CscMatrix<T>> MakeCsc(index_t rows, index_t cols,
                                           Array<index_t, 1>& col_offsets,
                                           Array<index_t, 1>& row_indices,
                                           Array<T, 1>& values) noexcept {
  Result<internal_sparse::Compressed<T>> storage =
      internal_sparse::TakeCompressed<T>(cols, rows, col_offsets, row_indices,
                                         values);
  if (!storage.ok()) {
    return storage.status();
  }
  return internal_sparse::Access::Make<CscMatrix<T>>(
      std::move(storage).value());
}

namespace internal_sparse {

/**
 * @brief A copy of compressed storage in `space`.
 * @tparam T The value type.
 * @param[in] source The storage.
 * @param[in] space The space of the copy.
 * @return The copy, or the failure of an allocation or a copy.
 * @ingroup imce_foundation
 */
template <class T>
[[nodiscard]] Result<Compressed<T>> CopyTo(const Compressed<T>& source,
                                           MemorySpace space) noexcept {
  Result<Array<index_t, 1>> offsets = CopyTo(source.offsets, space);
  if (!offsets.ok()) {
    return offsets.status();
  }
  Result<Array<index_t, 1>> indices = CopyTo(source.indices, space);
  if (!indices.ok()) {
    return indices.status();
  }
  Result<Array<T, 1>> values = CopyTo(source.values, space);
  if (!values.ok()) {
    return values.status();
  }
  Compressed<T> copy;
  copy.major = source.major;
  copy.minor = source.minor;
  copy.offsets = std::move(offsets).value();
  copy.indices = std::move(indices).value();
  copy.values = std::move(values).value();
  return copy;
}

}  // namespace internal_sparse

/**
 * @brief A copy of `matrix` with its arrays in `space`; it completes
 *   before it returns.
 * @tparam T A SparseScalar.
 * @param[in] matrix The matrix.
 * @param[in] space The space of the copy.
 * @return The copy; ErrorCode::kUnavailable for the device without one;
 *   or the failure of an allocation or a copy.
 * @ingroup imce_foundation
 */
template <SparseScalar T>
[[nodiscard]] Result<CsrMatrix<T>> ToSpace(const CsrMatrix<T>& matrix,
                                           MemorySpace space) noexcept {
  Result<internal_sparse::Compressed<T>> copy =
      internal_sparse::CopyTo(internal_sparse::Access::Storage(matrix), space);
  if (!copy.ok()) {
    return copy.status();
  }
  return internal_sparse::Access::Make<CsrMatrix<T>>(std::move(copy).value());
}

/**
 * @brief A copy of `matrix` with its arrays in `space`; it completes
 *   before it returns.
 * @tparam T A SparseScalar.
 * @param[in] matrix The matrix.
 * @param[in] space The space of the copy.
 * @return The copy; ErrorCode::kUnavailable for the device without one;
 *   or the failure of an allocation or a copy.
 * @ingroup imce_foundation
 */
template <SparseScalar T>
[[nodiscard]] Result<CscMatrix<T>> ToSpace(const CscMatrix<T>& matrix,
                                           MemorySpace space) noexcept {
  Result<internal_sparse::Compressed<T>> copy =
      internal_sparse::CopyTo(internal_sparse::Access::Storage(matrix), space);
  if (!copy.ok()) {
    return copy.status();
  }
  return internal_sparse::Access::Make<CscMatrix<T>>(std::move(copy).value());
}

/**
 * @brief A copy of `matrix` with its arrays in `space`; it completes
 *   before it returns.
 * @tparam T A SparseScalar.
 * @param[in] matrix The matrix.
 * @param[in] space The space of the copy.
 * @return The copy; ErrorCode::kUnavailable for the device without one;
 *   or the failure of an allocation or a copy.
 * @ingroup imce_foundation
 */
template <SparseScalar T>
[[nodiscard]] Result<CooMatrix<T>> ToSpace(const CooMatrix<T>& matrix,
                                           MemorySpace space) noexcept {
  const internal_sparse::Triplets<T>& source =
      internal_sparse::Access::Storage(matrix);
  Result<Array<index_t, 1>> rows =
      internal_sparse::CopyTo(source.row_indices, space);
  if (!rows.ok()) {
    return rows.status();
  }
  Result<Array<index_t, 1>> cols =
      internal_sparse::CopyTo(source.col_indices, space);
  if (!cols.ok()) {
    return cols.status();
  }
  Result<Array<T, 1>> values = internal_sparse::CopyTo(source.values, space);
  if (!values.ok()) {
    return values.status();
  }
  internal_sparse::Triplets<T> copy;
  copy.rows = source.rows;
  copy.cols = source.cols;
  copy.row_indices = std::move(rows).value();
  copy.col_indices = std::move(cols).value();
  copy.values = std::move(values).value();
  return internal_sparse::Access::Make<CooMatrix<T>>(std::move(copy));
}

}  // namespace imce

#endif  // IMCE_FOUNDATION_SPARSE_SPARSE_FORMATS_H_
