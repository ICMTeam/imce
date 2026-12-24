// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief The conversions between the sparse formats of sparse_formats.h
 *   (COO, CSR and CSC, each to each of the other two) and between CSR and
 *   a dense matrix, on the host.
 *
 * Every conversion gives a new matrix of the same rows, columns and
 * entries and leaves its operand unchanged:
 *
 * - from COO (ToCsr(), ToCsc()): the entries are sorted by row then column
 *   (CSR) or by column then row (CSC); entries stored at the same position
 *   are combined by the DuplicatePolicy (summed in the order they are
 *   stored, or refused with ErrorCode::kInvalidArgument); then entries
 *   whose value is zero are kept or dropped by the ExplicitZeros policy (a
 *   sum that cancels to zero included);
 * - between CSR and CSC: the same stored entries, explicit zeros included;
 * - to COO (ToCoo()): the stored entries, explicit zeros included, ordered
 *   by row then column from CSR and by column then row from CSC;
 * - from a dense matrix (CsrFromDense()): the entries whose value is not
 *   zero (`value != T{}`), by row then column;
 * - to a dense matrix (ToDense()): every element, the stored values and
 *   zero elsewhere.
 *
 * The conversions run on the host and complete before they return. They
 * refuse, changing nothing: with ErrorCode::kMemoryAccess, a matrix or
 * view not on the host; with ErrorCode::kInvalidArgument, a policy outside
 * its enumerators or (DuplicatePolicy::kRefuse) a duplicate; with
 * ErrorCode::kShape, a dense view of other extents. They may also return
 * the failure of an allocation.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_SPARSE_SPARSE_CONVERSIONS_H_
#define IMCE_FOUNDATION_SPARSE_SPARSE_CONVERSIONS_H_

#include <type_traits>
#include <utility>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "imce/foundation/sparse/sparse_internal.h"

namespace imce {
namespace internal_sparse {

/**
 * @brief Refuses a policy outside its enumerators.
 * @param[in] duplicates The duplicate policy.
 * @param[in] zeros The zero policy.
 * @return OK, or ErrorCode::kInvalidArgument.
 * @ingroup imce_foundation
 */
[[nodiscard]] inline Status CheckPolicies(DuplicatePolicy duplicates,
                                          ExplicitZeros zeros) noexcept {
  const bool duplicates_valid = duplicates == DuplicatePolicy::kSum ||
                                duplicates == DuplicatePolicy::kRefuse;
  const bool zeros_valid =
      zeros == ExplicitZeros::kKeep || zeros == ExplicitZeros::kDrop;
  if (!duplicates_valid || !zeros_valid) {
    return Status(ErrorCode::kInvalidArgument,
                  "a sparse policy outside its enumerators");
  }
  return Status::Ok();
}

/**
 * @brief A stable counting sort of the entries `order[0..count)` by
 *   `key[order[k]]` in `[0, keys)`: the result is in `sorted`, entries of
 *   equal keys in the order they had in `order`.
 * @param[in] key The key of each entry.
 * @param[in] keys The number of keys.
 * @param[in] order The entries, in their present order.
 * @param[in] count The number of entries.
 * @param[out] sorted The entries sorted.
 * @return OK, or the failure of an allocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] inline Status SortBy(const index_t* key, index_t keys,
                                   const index_t* order, index_t count,
                                   index_t* sorted) noexcept {
  Result<Array<index_t, 1>> start_array = HostArray<index_t>(keys + 1);
  if (!start_array.ok()) {
    return start_array.status();
  }
  index_t* start = start_array->view().data();
  for (index_t k = 0; k < count; ++k) {
    ++start[key[order[k]] + 1];
  }
  for (index_t value = 0; value < keys; ++value) {
    start[value + 1] += start[value];
  }
  for (index_t k = 0; k < count; ++k) {
    sorted[start[key[order[k]]]++] = order[k];
  }
  return Status::Ok();
}

/**
 * @brief The entries of a COO matrix sorted by (`major`, `minor`) with
 *   stored order kept among equal positions: two stable counting sorts,
 *   by the minor index and then by the major one.
 * @param[in] major The major index of each entry.
 * @param[in] majors The number of major indices.
 * @param[in] minor The minor index of each entry.
 * @param[in] minors The number of minor indices.
 * @param[in] count The number of entries.
 * @return The permutation, or the failure of an allocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] inline Result<Array<index_t, 1>> SortedEntries(
    const index_t* major, index_t majors, const index_t* minor, index_t minors,
    index_t count) noexcept {
  Result<Array<index_t, 1>> identity = HostArray<index_t>(count);
  Result<Array<index_t, 1>> by_minor = HostArray<index_t>(count);
  Result<Array<index_t, 1>> sorted = HostArray<index_t>(count);
  if (!identity.ok() || !by_minor.ok() || !sorted.ok()) {
    return Status(ErrorCode::kAllocation,
                  "no host memory to sort the entries of a COO matrix");
  }
  index_t* first = identity->view().data();
  for (index_t k = 0; k < count; ++k) {
    first[k] = k;
  }
  Status status = SortBy(minor, minors, first, count, by_minor->view().data());
  if (status.ok()) {
    internal_sparse::Set(status, SortBy(major, majors, by_minor->view().data(),
                                        count, sorted->view().data()));
  }
  if (!status.ok()) {
    return status;
  }
  return sorted;
}

/**
 * @brief Compressed storage of the entries of a COO matrix: the major
 *   index of an entry is its row (to CSR) or its column (to CSC).
 * @tparam T A SparseScalar.
 * @param[in] coo The host COO storage.
 * @param[in] by_rows Whether the lines are rows (CSR) or columns (CSC).
 * @param[in] duplicates The duplicate policy.
 * @param[in] zeros The zero policy.
 * @return The storage, or the refusal of sparse_conversions.h.
 * @ingroup imce_foundation
 */
template <class T>
[[nodiscard]] Result<Compressed<T>> FromTriplets(const Triplets<T>& coo,
                                                 bool by_rows,
                                                 DuplicatePolicy duplicates,
                                                 ExplicitZeros zeros) noexcept {
  const index_t count = coo.values.size();
  const index_t majors = by_rows ? coo.rows : coo.cols;
  const index_t minors = by_rows ? coo.cols : coo.rows;
  const index_t* major =
      (by_rows ? coo.row_indices : coo.col_indices).view().data();
  const index_t* minor =
      (by_rows ? coo.col_indices : coo.row_indices).view().data();
  const T* value = coo.values.view().data();
  Result<Array<index_t, 1>> sorted_array =
      SortedEntries(major, majors, minor, minors, count);
  if (!sorted_array.ok()) {
    return sorted_array.status();
  }
  const index_t* sorted = sorted_array->view().data();
  // Combined values, one per distinct position, in sorted order.
  Result<Array<T, 1>> combined_array = HostArray<T>(count);
  Result<Array<index_t, 1>> head_array = HostArray<index_t>(count);
  if (!combined_array.ok() || !head_array.ok()) {
    return Status(ErrorCode::kAllocation,
                  "no host memory to convert a COO matrix");
  }
  T* combined = combined_array->view().data();
  index_t* head = head_array->view().data();  // an entry of each position
  index_t distinct = 0;
  for (index_t k = 0; k < count; ++k) {
    const index_t e = sorted[k];
    const bool repeat = k > 0 && major[e] == major[head[distinct - 1]] &&
                        minor[e] == minor[head[distinct - 1]];
    if (!repeat) {
      head[distinct] = e;
      combined[distinct++] = value[e];
    } else if (duplicates == DuplicatePolicy::kRefuse) {
      return Status(ErrorCode::kInvalidArgument,
                    "a COO matrix stores an entry more than once");
    } else {
      combined[distinct - 1] += value[e];
    }
  }
  index_t kept = 0;
  for (index_t d = 0; d < distinct; ++d) {
    kept += (zeros == ExplicitZeros::kKeep || combined[d] != T{}) ? 1 : 0;
  }
  Result<Compressed<T>> made = AllocateCompressed<T>(majors, minors, kept);
  if (!made.ok()) {
    return made.status();
  }
  index_t* offsets = made->offsets.view().data();
  index_t* indices = made->indices.view().data();
  T* values = made->values.view().data();
  index_t slot = 0;
  for (index_t d = 0; d < distinct; ++d) {
    if (zeros == ExplicitZeros::kKeep || combined[d] != T{}) {
      ++offsets[major[head[d]] + 1];
      indices[slot] = minor[head[d]];
      values[slot++] = combined[d];
    }
  }
  for (index_t line = 0; line < majors; ++line) {
    offsets[line + 1] += offsets[line];
  }
  return made;
}

/**
 * @brief The COO storage of host compressed storage, line after line.
 * @tparam T A SparseScalar.
 * @param[in] source The storage.
 * @param[in] by_rows Whether the lines are rows (CSR) or columns (CSC).
 * @return The storage, or the failure of an allocation.
 * @ingroup imce_foundation
 */
template <class T>
[[nodiscard]] Result<Triplets<T>> ToTriplets(const Compressed<T>& source,
                                             bool by_rows) noexcept {
  const index_t count = Entries(source);
  Result<Array<index_t, 1>> majors = HostArray<index_t>(count);
  Result<Array<index_t, 1>> minors = HostArray<index_t>(count);
  Result<Array<T, 1>> values = HostArray<T>(count);
  if (!majors.ok() || !minors.ok() || !values.ok()) {
    return Status(ErrorCode::kAllocation, "no host memory for a COO matrix");
  }
  index_t* major = majors->view().data();
  index_t* minor = minors->view().data();
  T* value = values->view().data();
  const index_t* index = source.indices.view().data();
  const T* stored = source.values.view().data();
  for (index_t line = 0; line < source.major; ++line) {
    for (index_t k = Offset(source, line); k < Offset(source, line + 1); ++k) {
      major[k] = line;
      minor[k] = index[k];
      value[k] = stored[k];
    }
  }
  Triplets<T> made;
  made.rows = by_rows ? source.major : source.minor;
  made.cols = by_rows ? source.minor : source.major;
  made.row_indices = std::move(by_rows ? majors : minors).value();
  made.col_indices = std::move(by_rows ? minors : majors).value();
  made.values = std::move(values).value();
  return made;
}

/**
 * @brief Compressed storage converted from a host COO matrix.
 * @tparam Matrix CsrMatrix or CscMatrix.
 * @tparam T A SparseScalar.
 * @param[in] coo The matrix.
 * @param[in] by_rows Whether the lines are rows (CSR) or columns (CSC).
 * @param[in] duplicates The duplicate policy.
 * @param[in] zeros The zero policy.
 * @return The matrix, or the refusal of sparse_conversions.h.
 * @ingroup imce_foundation
 */
template <class Matrix, class T>
[[nodiscard]] Result<Matrix> FromCoo(const CooMatrix<T>& coo, bool by_rows,
                                     DuplicatePolicy duplicates,
                                     ExplicitZeros zeros) noexcept {
  Status checked = HostOnly(coo.space());
  if (checked.ok()) {
    internal_sparse::Set(checked, CheckPolicies(duplicates, zeros));
  }
  if (!checked.ok()) {
    return checked;
  }
  Result<Compressed<T>> made =
      FromTriplets(Access::Storage(coo), by_rows, duplicates, zeros);
  if (!made.ok()) {
    return made.status();
  }
  return Access::Make<Matrix>(std::move(made).value());
}

/**
 * @brief A host compressed matrix with lines and positions exchanged
 *   (Exchange()) and wrapped as `Matrix`.
 * @tparam Matrix CsrMatrix or CscMatrix.
 * @tparam Source CsrMatrix or CscMatrix.
 * @param[in] source The matrix.
 * @param[in] conjugate Whether to conjugate the values.
 * @return The matrix, or the refusal of sparse_conversions.h.
 * @ingroup imce_foundation
 */
template <class Matrix, class Source>
[[nodiscard]] Result<Matrix> Exchanged(const Source& source,
                                       bool conjugate) noexcept {
  Status checked = HostOnly(source.space());
  if (!checked.ok()) {
    return checked;
  }
  auto made = Exchange(Access::Storage(source), conjugate);
  if (!made.ok()) {
    return made.status();
  }
  return Access::Make<Matrix>(std::move(made).value());
}

/**
 * @brief The COO matrix of a host compressed matrix.
 * @tparam Source CsrMatrix or CscMatrix.
 * @param[in] source The matrix.
 * @param[in] by_rows Whether the lines are rows (CSR) or columns (CSC).
 * @return The matrix, or the refusal of sparse_conversions.h.
 * @ingroup imce_foundation
 */
template <class Source>
[[nodiscard]] auto CooOf(const Source& source, bool by_rows) noexcept -> Result<
    CooMatrix<std::remove_cvref_t<decltype(*source.values().data())>>> {
  using T = std::remove_cvref_t<decltype(*source.values().data())>;
  Status checked = HostOnly(source.space());
  if (!checked.ok()) {
    return checked;
  }
  Result<Triplets<T>> made = ToTriplets(Access::Storage(source), by_rows);
  if (!made.ok()) {
    return made.status();
  }
  return Access::Make<CooMatrix<T>>(std::move(made).value());
}

}  // namespace internal_sparse

/**
 * @brief The CSR matrix of a COO matrix (see the file).
 * @tparam T A SparseScalar.
 * @param[in] coo The matrix, on the host.
 * @param[in] duplicates What an entry stored more than once does.
 * @param[in] zeros What an entry of value zero does.
 * @return The matrix, or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <SparseScalar T>
[[nodiscard]] Result<CsrMatrix<T>> ToCsr(
    const CooMatrix<T>& coo, DuplicatePolicy duplicates = DuplicatePolicy::kSum,
    ExplicitZeros zeros = ExplicitZeros::kKeep) noexcept {
  return internal_sparse::FromCoo<CsrMatrix<T>>(coo, true, duplicates, zeros);
}

/**
 * @brief The CSC matrix of a COO matrix (see the file).
 * @tparam T A SparseScalar.
 * @param[in] coo The matrix, on the host.
 * @param[in] duplicates What an entry stored more than once does.
 * @param[in] zeros What an entry of value zero does.
 * @return The matrix, or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <SparseScalar T>
[[nodiscard]] Result<CscMatrix<T>> ToCsc(
    const CooMatrix<T>& coo, DuplicatePolicy duplicates = DuplicatePolicy::kSum,
    ExplicitZeros zeros = ExplicitZeros::kKeep) noexcept {
  return internal_sparse::FromCoo<CscMatrix<T>>(coo, false, duplicates, zeros);
}

/**
 * @brief The CSC matrix of a CSR matrix: the same entries.
 * @tparam T A SparseScalar.
 * @param[in] csr The matrix, on the host.
 * @return The matrix, or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <SparseScalar T>
[[nodiscard]] Result<CscMatrix<T>> ToCsc(const CsrMatrix<T>& csr) noexcept {
  return internal_sparse::Exchanged<CscMatrix<T>>(csr, false);
}

/**
 * @brief The CSR matrix of a CSC matrix: the same entries.
 * @tparam T A SparseScalar.
 * @param[in] csc The matrix, on the host.
 * @return The matrix, or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <SparseScalar T>
[[nodiscard]] Result<CsrMatrix<T>> ToCsr(const CscMatrix<T>& csc) noexcept {
  return internal_sparse::Exchanged<CsrMatrix<T>>(csc, false);
}

/**
 * @brief The COO matrix of a CSR matrix, by row then column.
 * @tparam T A SparseScalar.
 * @param[in] csr The matrix, on the host.
 * @return The matrix, or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <SparseScalar T>
[[nodiscard]] Result<CooMatrix<T>> ToCoo(const CsrMatrix<T>& csr) noexcept {
  return internal_sparse::CooOf(csr, true);
}

/**
 * @brief The COO matrix of a CSC matrix, by column then row.
 * @tparam T A SparseScalar.
 * @param[in] csc The matrix, on the host.
 * @return The matrix, or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <SparseScalar T>
[[nodiscard]] Result<CooMatrix<T>> ToCoo(const CscMatrix<T>& csc) noexcept {
  return internal_sparse::CooOf(csc, false);
}

/**
 * @brief The CSR matrix of the nonzero elements of a dense matrix.
 * @tparam T A SparseScalar.
 * @param[in] dense The matrix, on the host, in any layout.
 * @return The matrix, or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <SparseScalar T>
[[nodiscard]] Result<CsrMatrix<T>> CsrFromDense(
    const ReadOnlyArrayView<T, 2>& dense) noexcept {
  Status checked = internal_sparse::HostOnly(dense.space());
  if (!checked.ok()) {
    return checked;
  }
  const index_t rows = dense.extent(0);
  const index_t cols = dense.extent(1);
  index_t count = 0;
  for (index_t i = 0; i < rows; ++i) {
    for (index_t j = 0; j < cols; ++j) {
      count += dense(i, j) != T{} ? 1 : 0;
    }
  }
  Result<internal_sparse::Compressed<T>> made =
      internal_sparse::AllocateCompressed<T>(rows, cols, count);
  if (!made.ok()) {
    return made.status();
  }
  index_t* offsets = made->offsets.view().data();
  index_t* indices = made->indices.view().data();
  T* values = made->values.view().data();
  index_t slot = 0;
  for (index_t i = 0; i < rows; ++i) {
    for (index_t j = 0; j < cols; ++j) {
      if (dense(i, j) != T{}) {
        indices[slot] = j;
        values[slot++] = dense(i, j);
      }
    }
    offsets[i + 1] = slot;
  }
  return internal_sparse::Access::Make<CsrMatrix<T>>(std::move(made).value());
}

/**
 * @brief Writes the dense matrix of a CSR matrix into `dense`.
 * @tparam T A SparseScalar.
 * @param[in] csr The matrix, on the host.
 * @param[out] dense A view of `csr.rows()` by `csr.cols()` elements, on the
 *   host, in any layout; unchanged on a refusal.
 * @return OK, or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <SparseScalar T>
[[nodiscard]] Status ToDense(const CsrMatrix<T>& csr,
                             const ArrayView<T, 2>& dense) noexcept {
  Status checked = internal_sparse::HostOnly(csr.space());
  if (checked.ok()) {
    internal_sparse::Set(checked, internal_sparse::HostOnly(dense.space()));
  }
  if (!checked.ok()) {
    return checked;
  }
  if (dense.extent(0) != csr.rows() || dense.extent(1) != csr.cols()) {
    return Status(ErrorCode::kShape,
                  "a dense matrix needs the extents of the sparse one");
  }
  const internal_sparse::Compressed<T>& storage =
      internal_sparse::Access::Storage(csr);
  const index_t* indices = storage.indices.view().data();
  const T* values = storage.values.view().data();
  for (index_t i = 0; i < csr.rows(); ++i) {
    for (index_t j = 0; j < csr.cols(); ++j) {
      dense(i, j) = T{};
    }
    for (index_t k = internal_sparse::Offset(storage, i);
         k < internal_sparse::Offset(storage, i + 1); ++k) {
      dense(i, indices[k]) = values[k];
    }
  }
  return Status::Ok();
}

}  // namespace imce

#endif  // IMCE_FOUNDATION_SPARSE_SPARSE_CONVERSIONS_H_
