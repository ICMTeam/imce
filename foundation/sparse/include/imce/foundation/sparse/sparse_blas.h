// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Sparse BLAS on the matrices of sparse_formats.h: the product of a
 *   CSR matrix with a vector (SparseMv()) and with a dense matrix
 *   (SparseMm()) and the solution of a sparse triangular system
 *   (SparseTriangularSolve()), on the host and on the device; the sum
 *   (SparseAdd()), the product (SparseMultiply()) and the transpose
 *   (SparseTranspose(), SparseConjugateTranspose()) of CSR matrices, on the
 *   host.
 *
 * **Conventions.** As in the Reference BLAS, a product
 * @f$y \leftarrow \alpha A x + \beta y@f$ returns at once, leaving
 * @f$y@f$ unchanged, when @f$y@f$ is empty or when @f$\alpha = 0@f$ and
 * @f$\beta = 1@f$; otherwise @f$y@f$ is first set to @f$\beta y@f$ (to
 * zero, without reading it, when @f$\beta = 0@f$), and @f$A@f$ and
 * @f$x@f$ are not read when @f$\alpha = 0@f$. An entry the matrix does not
 * store is zero; a stored entry is used whatever its value.
 *
 * **Order of the operations.** Element @f$y_r@f$ of a product is computed
 * as @f$\beta y_r + \alpha s_r@f$ where @f$s_r@f$ sums the products
 * @f$a_{rj} x_j@f$ of the stored entries of row @f$r@f$ from left to
 * right; in a triangular solve, @f$x_r@f$ is computed as
 * @f$(\alpha b_r - \sum_j t_{rj} x_j) / t_{rr}@f$ (no division for a unit
 * diagonal; a complex quotient @f$s / d@f$ as
 * @f$s \bar d / (d_{re}^2 + d_{im}^2)@f$) with the sum taken from left
 * to right over the stored entries of the triangle in row @f$r@f$, by
 * substitution in an order of levels
 * (a row comes after every row its entries refer to). The host and the
 * device run the same operations in the same order; they may differ only
 * where a compiler contracts a product and a sum into a fused
 * multiply-add.
 *
 * **Stated bound.** Let @f$u@f$ be the unit roundoff of the real type of
 * `T` (@f$2^{-24}@f$ for `float` and `Complex<float>`, @f$2^{-53}@f$ for
 * `double` and `Complex<double>`), @f$\gamma_k = k u / (1 - k u)@f$, and
 * @f$|z|@f$ the modulus. For row @f$r@f$ with @f$k_r@f$ stored entries
 * used, and while @f$(k_r + 10) u < 1@f$ and no overflow or underflow
 * occurs, the result of SparseMv() and SparseMm() (for each column of
 * @f$B@f$, @f$x@f$ that column) satisfies
 * @f[ |\hat y_r - y_r| \le \gamma_{k_r + 6} \Big( |\alpha| \sum_j
 *     |a_{rj}| |x_j| + |\beta| |y_r| \Big), @f]
 * @f$y_r@f$ the exact result, and that of SparseTriangularSolve() has the
 * componentwise residual
 * @f[ |\alpha b_r - (T \hat x)_r| \le \gamma_{k_r + 10} \Big( |\alpha|
 *     |b_r| + \sum_j |t_{rj}| |\hat x_j| \Big) @f]
 * (Higham, *Accuracy and Stability of Numerical Algorithms*, 2nd ed.,
 * sections 3.1, 3.6 and 8.1, with @f$k_r@f$ counting the diagonal entry:
 * a complex product, @f$|\delta| \le \sqrt{2}\gamma_2 \le \gamma_3@f$,
 * counts as three roundings, and the complex quotient
 * @f$s / d@f$, formed as @f$s \bar d / (d_{re}^2 + d_{im}^2)@f$, as six).
 * So a device result and a host result each satisfy the bound, and two
 * products differ by at most twice it.
 *
 * **Refusals.** Each routine first checks its arguments and refuses,
 * writing nothing: with ErrorCode::kInvalidArgument, an option outside its
 * enumerators, a policy outside its enumerators, an operand the routine
 * writes that shares memory with another operand (the arrays of the
 * matrix included, judged on the memory spans), or, in a triangular solve
 * with a non-unit diagonal, a row of the triangle without a stored
 * diagonal entry; with ErrorCode::kShape, extents that do not agree; with
 * ErrorCode::kMemoryAccess, operands in different spaces, or a device
 * operand of a routine that runs on the host only; with
 * ErrorCode::kUnavailable, device operands without the device. A device
 * call may also return ErrorCode::kProvider for a failure the CUDA runtime
 * reports, and a routine that makes a matrix the failure of an
 * allocation. A triangular solve does not test for singularity: a stored
 * zero diagonal gives infinities or NaN.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_SPARSE_SPARSE_BLAS_H_
#define IMCE_FOUNDATION_SPARSE_SPARSE_BLAS_H_

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <type_traits>
#include <utility>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/annotations.h"
#include "imce/foundation/runtime/device.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/runtime/parallel.h"
#include "imce/foundation/sparse/sparse_conversions.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "imce/foundation/sparse/sparse_internal.h"

namespace imce {

/**
 * @brief The triangle of a CSR matrix a triangular solve uses; stored
 *   entries of the other triangle are not read.
 * @ingroup imce_foundation
 */
enum class SparseTriangle : std::uint8_t {
  kLower,  ///< The entries on and below the diagonal.
  kUpper,  ///< The entries on and above the diagonal.
};

/**
 * @brief The diagonal of a triangular solve.
 * @ingroup imce_foundation
 */
enum class SparseDiagonal : std::uint8_t {
  kNonUnit,  ///< The stored diagonal entries, one in each row.
  kUnit,     ///< Ones; stored diagonal entries are not read.
};

namespace internal_sparse {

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
 * @brief The checks of a product: spaces, extents, overlap and the device.
 * @tparam T A SparseScalar.
 * @tparam In ReadOnlyArrayView of rank 1 or 2.
 * @tparam Out ArrayView of the same rank.
 * @param[in] a The matrix.
 * @param[in] in The operand read (@f$x@f$ or @f$B@f$).
 * @param[in] out The operand written (@f$y@f$ or @f$C@f$).
 * @param[in] in_columns The columns of `in` (0 for a vector).
 * @param[in] out_columns The columns of `out`, which must equal them.
 * @return OK, or the refusal of sparse_blas.h.
 * @ingroup imce_foundation
 */
template <class T, class In, class Out>
[[nodiscard]] Status CheckProduct(const CsrMatrix<T>& a, const In& in,
                                  const Out& out, index_t in_columns,
                                  index_t out_columns) noexcept {
  const MemorySpace space = a.space();
  if (in.space() != space || out.space() != space) {
    return Status(ErrorCode::kMemoryAccess,
                  "the operands of a routine are in different spaces");
  }
  if (in.extent(0) != a.cols() || out.extent(0) != a.rows() ||
      in_columns != out_columns) {
    return Status(ErrorCode::kShape,
                  "the extents of a sparse product do not agree");
  }
  const Compressed<T>& s = Access::Storage(a);
  Status checked = CheckWritten(
      SpanOf(out), {SpanOf(in), SpanOf(s.offsets.view()),
                    SpanOf(s.indices.view()), SpanOf(s.values.view())});
  if (!checked.ok()) {
    return checked;
  }
  return internal_parallel::CheckSpaces(space, {});
}

/**
 * @brief The CSR arrays a kernel reads.
 * @tparam T A SparseScalar.
 * @ingroup imce_foundation
 */
template <class T>
struct CsrArrays {
  const index_t* offsets = nullptr;  ///< The row offsets.
  const index_t* indices = nullptr;  ///< The column of each entry.
  const T* values = nullptr;         ///< The value of each entry.
};

/**
 * @brief The arrays of a CSR matrix, in its space.
 * @tparam T A SparseScalar.
 * @param[in] a The matrix.
 * @return Its arrays.
 * @ingroup imce_foundation
 */
template <class T>
[[nodiscard]] CsrArrays<T> ArraysOf(const CsrMatrix<T>& a) noexcept {
  const Compressed<T>& s = Access::Storage(a);
  return {s.offsets.view().data(), s.indices.view().data(),
          s.values.view().data()};
}

/**
 * @brief The levels of a triangular solve: `order` lists the rows level
 *   after level (ascending rows within a level), and level @f$l@f$ is
 *   `order[start[l]]` to `order[start[l + 1] - 1]`.
 * @ingroup imce_foundation
 */
struct Levels {
  Array<index_t, 1> order;  ///< The rows, level after level (host).
  Array<index_t, 1> start;  ///< Where each level starts (host).
  index_t count = 0;        ///< The number of levels.
};

/**
 * @brief The quotient @f$s / d@f$ of a triangular solve: `s / d` for a real
 *   type, @f$s \bar d / (d_{re}^2 + d_{im}^2)@f$ for a complex one.
 * @tparam T A SparseScalar.
 * @param[in] s The dividend.
 * @param[in] d The divisor.
 * @return The quotient.
 * @ingroup imce_foundation
 */
template <class T>
[[nodiscard]] IMCE_HOST_DEVICE T Divide(T s, T d) noexcept {
  if constexpr (kComplex<T>) {
    const auto norm = (d.real() * d.real()) + (d.imag() * d.imag());
    const T product = s * Conj(d);
    return T(product.real() / norm, product.imag() / norm);
  } else {
    return s / d;
  }
}

/**
 * @brief Whether entry @f$(r, j)@f$ lies strictly inside the triangle.
 * @param[in] lower Whether the triangle is the lower one.
 * @param[in] r The row.
 * @param[in] j The column.
 * @return `true` inside.
 * @ingroup imce_foundation
 */
[[nodiscard]] IMCE_HOST_DEVICE inline bool Strict(bool lower, index_t r,
                                                  index_t j) noexcept {
  return lower ? j < r : j > r;
}

/**
 * @brief The level of each row of a triangle given by host CSR structure:
 *   0 for a row whose strict triangle stores nothing, else one more than
 *   the largest level of the rows it refers to. Refuses, with a non-unit
 *   diagonal, a row without a stored diagonal entry.
 * @param[in] n The order.
 * @param[in] offsets The row offsets (host).
 * @param[in] indices The columns (host).
 * @param[in] lower Whether the triangle is the lower one.
 * @param[in] unit Whether the diagonal is the unit one.
 * @param[out] level The level of each row (host, `n` elements).
 * @return The number of levels, or ErrorCode::kInvalidArgument.
 * @ingroup imce_foundation
 */
[[nodiscard]] inline Result<index_t> RowLevels(index_t n,
                                               const index_t* offsets,
                                               const index_t* indices,
                                               bool lower, bool unit,
                                               index_t* level) noexcept {
  index_t count = 0;
  for (index_t step = 0; step < n; ++step) {
    const index_t r = lower ? step : n - 1 - step;
    index_t own = 0;
    bool diagonal = false;
    for (index_t k = offsets[r]; k < offsets[r + 1]; ++k) {
      const index_t j = indices[k];
      diagonal = diagonal || j == r;
      if (Strict(lower, r, j)) {
        own = std::max(own, level[j] + 1);
      }
    }
    if (!unit && !diagonal) {
      return Status(ErrorCode::kInvalidArgument,
                    "a row of the triangle stores no diagonal entry");
    }
    level[r] = own;
    count = std::max(count, own + 1);
  }
  return count;
}

/**
 * @brief The levels of a triangular solve from host CSR structure.
 * @param[in] n The order.
 * @param[in] offsets The row offsets (host).
 * @param[in] indices The columns (host).
 * @param[in] lower Whether the triangle is the lower one.
 * @param[in] unit Whether the diagonal is the unit one.
 * @return The levels, or a refusal of RowLevels() or an allocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] inline Result<Levels> MakeLevels(index_t n,
                                               const index_t* offsets,
                                               const index_t* indices,
                                               bool lower, bool unit) noexcept {
  Result<Array<index_t, 1>> level_array = HostArray<index_t>(n);
  Result<Array<index_t, 1>> order = HostArray<index_t>(n);
  if (!level_array.ok() || !order.ok()) {
    return Status(ErrorCode::kAllocation,
                  "no host memory for the levels of a triangular solve");
  }
  index_t* level = level_array->view().data();
  Result<index_t> count = RowLevels(n, offsets, indices, lower, unit, level);
  if (!count.ok()) {
    return count.status();
  }
  Result<Array<index_t, 1>> start = HostArray<index_t>(*count + 1);
  if (!start.ok()) {
    return start.status();
  }
  index_t* first = start->view().data();
  for (index_t r = 0; r < n; ++r) {
    ++first[level[r] + 1];
  }
  for (index_t l = 0; l < *count; ++l) {
    first[l + 1] += first[l];
  }
  Result<Array<index_t, 1>> next_array = HostArray<index_t>(*count);
  if (!next_array.ok()) {
    return next_array.status();
  }
  index_t* next = next_array->view().data();
  std::copy(first, first + *count, next);
  index_t* rows = order->view().data();
  for (index_t r = 0; r < n; ++r) {
    rows[next[level[r]]++] = r;
  }
  Levels levels;
  levels.order = std::move(order).value();
  levels.start = std::move(start).value();
  levels.count = *count;
  return levels;
}

/**
 * @brief The levels of a triangular solve of `a`, whose structure is
 *   copied to the host first when it is on the device.
 * @tparam T A SparseScalar.
 * @param[in] a The matrix, square.
 * @param[in] lower Whether the triangle is the lower one.
 * @param[in] unit Whether the diagonal is the unit one.
 * @return The levels, or a refusal or failure.
 * @ingroup imce_foundation
 */
template <class T>
[[nodiscard]] Result<Levels> LevelsOf(const CsrMatrix<T>& a, bool lower,
                                      bool unit) noexcept {
  const Compressed<T>& s = Access::Storage(a);
  if (a.space() == MemorySpace::kHost) {
    return MakeLevels(a.rows(), s.offsets.view().data(),
                      s.indices.view().data(), lower, unit);
  }
  Result<Array<index_t, 1>> offsets = CopyTo(s.offsets, MemorySpace::kHost);
  if (!offsets.ok()) {
    return offsets.status();
  }
  Result<Array<index_t, 1>> indices = CopyTo(s.indices, MemorySpace::kHost);
  if (!indices.ok()) {
    return indices.status();
  }
  return MakeLevels(a.rows(), offsets->view().data(), indices->view().data(),
                    lower, unit);
}

/**
 * @brief The checks of a triangular solve before its analysis.
 * @tparam T A SparseScalar.
 * @param[in] triangle The triangle.
 * @param[in] diagonal The diagonal.
 * @param[in] a The matrix.
 * @param[in] b The right-hand side.
 * @param[in] x The solution.
 * @return OK, or the refusal of sparse_blas.h.
 * @ingroup imce_foundation
 */
template <class T>
[[nodiscard]] Status CheckTriangular(SparseTriangle triangle,
                                     SparseDiagonal diagonal,
                                     const CsrMatrix<T>& a,
                                     const ReadOnlyArrayView<T, 1>& b,
                                     const ArrayView<T, 1>& x) noexcept {
  if ((triangle != SparseTriangle::kLower &&
       triangle != SparseTriangle::kUpper) ||
      (diagonal != SparseDiagonal::kNonUnit &&
       diagonal != SparseDiagonal::kUnit)) {
    return Status(ErrorCode::kInvalidArgument,
                  "a triangular solve option outside its enumerators");
  }
  if (a.rows() != a.cols()) {
    return Status(ErrorCode::kShape,
                  "a triangular solve needs a square matrix");
  }
  return CheckProduct(a, b, x, 0, 0);
}

}  // namespace internal_sparse

/**
 * @brief The transpose @f$A^T@f$ of a CSR matrix, as a CSR matrix.
 * @tparam T A SparseScalar.
 * @param[in] a The matrix, on the host.
 * @return The transpose, or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <SparseScalar T>
[[nodiscard]] Result<CsrMatrix<T>> SparseTranspose(
    const CsrMatrix<T>& a) noexcept {
  return internal_sparse::Exchanged<CsrMatrix<T>>(a, false);
}

/**
 * @brief The conjugate transpose @f$A^H@f$ of a CSR matrix, as a CSR matrix
 *   (the transpose for a real type).
 * @tparam T A SparseScalar.
 * @param[in] a The matrix, on the host.
 * @return The conjugate transpose, or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <SparseScalar T>
[[nodiscard]] Result<CsrMatrix<T>> SparseConjugateTranspose(
    const CsrMatrix<T>& a) noexcept {
  return internal_sparse::Exchanged<CsrMatrix<T>>(a, true);
}

namespace internal_sparse {

/**
 * @brief Merges row `i` of @f$\alpha A + \beta B@f$: counts the entries it
 *   keeps and, when `values` is not null, writes them from `slot` on.
 * @tparam T A SparseScalar.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] a The arrays of @f$A@f$ (host).
 * @param[in] beta @f$\beta@f$.
 * @param[in] b The arrays of @f$B@f$ (host).
 * @param[in] i The row.
 * @param[in] zeros The zero policy.
 * @param[in] slot Where the row starts in the output.
 * @param[out] indices The output columns, or null.
 * @param[out] values The output values, or null to count only.
 * @return The entries kept.
 * @ingroup imce_foundation
 */
template <class T>
[[nodiscard]] index_t MergeRow(T alpha, const CsrArrays<T>& a, T beta,
                               const CsrArrays<T>& b, index_t i,
                               ExplicitZeros zeros, index_t slot,
                               index_t* indices, T* values) noexcept {
  index_t p = a.offsets[i];
  index_t q = b.offsets[i];
  const index_t p_end = a.offsets[i + 1];
  const index_t q_end = b.offsets[i + 1];
  index_t kept = 0;
  while (p < p_end || q < q_end) {
    const bool take_a =
        q == q_end || (p < p_end && a.indices[p] <= b.indices[q]);
    const bool take_b =
        p == p_end || (q < q_end && b.indices[q] <= a.indices[p]);
    const index_t j = take_a ? a.indices[p] : b.indices[q];
    T value{};
    if (take_a && take_b) {
      value = (alpha * a.values[p++]) + (beta * b.values[q++]);
    } else if (take_a) {
      value = alpha * a.values[p++];
    } else {
      value = beta * b.values[q++];
    }
    if (zeros == ExplicitZeros::kKeep || value != T{}) {
      if (values != nullptr) {
        indices[slot + kept] = j;
        values[slot + kept] = value;
      }
      ++kept;
    }
  }
  return kept;
}

/**
 * @brief Row `i` of @f$AB@f$ (Gustavson): accumulates in `accumulator`,
 *   lists the columns met in `columns` (sorted on return), and counts the
 *   entries kept; when `values` is not null, writes them from `slot` on.
 * @tparam T A SparseScalar.
 * @param[in] a The arrays of @f$A@f$ (host).
 * @param[in] b The arrays of @f$B@f$ (host).
 * @param[in] i The row.
 * @param[in,out] marker For each column, the last row that met it plus one.
 * @param[out] accumulator For each column met, its value.
 * @param[out] columns The columns met.
 * @param[in] zeros The zero policy.
 * @param[in] slot Where the row starts in the output.
 * @param[out] indices The output columns, or null.
 * @param[out] values The output values, or null to count only.
 * @return The entries kept.
 * @ingroup imce_foundation
 */
template <class T>
[[nodiscard]] index_t ProductRow(const CsrArrays<T>& a, const CsrArrays<T>& b,
                                 index_t i, index_t* marker, T* accumulator,
                                 index_t* columns, ExplicitZeros zeros,
                                 index_t slot, index_t* indices,
                                 T* values) noexcept {
  index_t met = 0;
  for (index_t p = a.offsets[i]; p < a.offsets[i + 1]; ++p) {
    const index_t k = a.indices[p];
    for (index_t q = b.offsets[k]; q < b.offsets[k + 1]; ++q) {
      const index_t j = b.indices[q];
      const T term = a.values[p] * b.values[q];
      if (marker[j] != i + 1) {
        marker[j] = i + 1;
        accumulator[j] = term;
        columns[met++] = j;
      } else {
        accumulator[j] += term;
      }
    }
  }
  std::sort(columns, columns + met);
  index_t kept = 0;
  for (index_t c = 0; c < met; ++c) {
    const T value = accumulator[columns[c]];
    if (zeros == ExplicitZeros::kKeep || value != T{}) {
      if (values != nullptr) {
        indices[slot + kept] = columns[c];
        values[slot + kept] = value;
      }
      ++kept;
    }
  }
  return kept;
}

/**
 * @brief The checks of SparseAdd() and SparseMultiply().
 * @tparam T A SparseScalar.
 * @param[in] a @f$A@f$.
 * @param[in] b @f$B@f$.
 * @param[in] zeros The zero policy.
 * @param[in] shapes Whether the extents agree.
 * @return OK, or the refusal of sparse_blas.h.
 * @ingroup imce_foundation
 */
template <class T>
[[nodiscard]] Status CheckPair(const CsrMatrix<T>& a, const CsrMatrix<T>& b,
                               ExplicitZeros zeros, bool shapes) noexcept {
  Status checked = HostOnly(a.space());
  if (checked.ok()) {
    internal_sparse::Set(checked, HostOnly(b.space()));
  }
  if (checked.ok()) {
    internal_sparse::Set(checked, CheckPolicies(DuplicatePolicy::kSum, zeros));
  }
  if (checked.ok() && !shapes) {
    internal_sparse::Set(
        checked, Status(ErrorCode::kShape,
                        "the extents of the sparse matrices do not agree"));
  }
  return checked;
}

/**
 * @brief Builds a host CSR matrix of `rows` by `cols` row by row: `row(i,
 *   slot, indices, values)` returns the entries of row @f$i@f$ and writes
 *   them when `values` is not null. Counts first, then writes.
 * @tparam T A SparseScalar.
 * @tparam Row The row function.
 * @param[in] rows The rows.
 * @param[in] cols The columns.
 * @param[in] row The row function.
 * @return The matrix, or ErrorCode::kOverflow or an allocation failure.
 * @ingroup imce_foundation
 */
template <class T, class Row>
[[nodiscard]] Result<CsrMatrix<T>> BuildRows(index_t rows, index_t cols,
                                             Row row) noexcept {
  index_t total = 0;
  for (index_t i = 0; i < rows; ++i) {
    const Result<index_t> sum = CheckedAdd<index_t>(
        total, row(i, index_t{0}, static_cast<index_t*>(nullptr),
                   static_cast<T*>(nullptr)));
    if (!sum.ok()) {
      return sum.status();
    }
    total = *sum;
  }
  Result<Compressed<T>> made = AllocateCompressed<T>(rows, cols, total);
  if (!made.ok()) {
    return made.status();
  }
  index_t* offsets = made->offsets.view().data();
  index_t* indices = made->indices.view().data();
  T* values = made->values.view().data();
  for (index_t i = 0; i < rows; ++i) {
    offsets[i + 1] = offsets[i] + row(i, offsets[i], indices, values);
  }
  return Access::Make<CsrMatrix<T>>(std::move(made).value());
}

}  // namespace internal_sparse

/**
 * @brief The sum @f$C = \alpha A + \beta B@f$ of two CSR matrices of the
 *   same extents: @f$C@f$ stores the union of their structures, with
 *   @f$\alpha a_{ij} + \beta b_{ij}@f$ where both store @f$(i, j)@f$ and
 *   @f$\alpha a_{ij}@f$ or @f$\beta b_{ij}@f$ where only one does; entries
 *   whose value is zero are kept or dropped by `zeros`.
 * @tparam T A SparseScalar.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] a @f$A@f$, on the host.
 * @param[in] beta @f$\beta@f$.
 * @param[in] b @f$B@f$, on the host.
 * @param[in] zeros What an entry of value zero does.
 * @return @f$C@f$, or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <SparseScalar T>
[[nodiscard]] Result<CsrMatrix<T>> SparseAdd(
    std::type_identity_t<T> alpha, const CsrMatrix<T>& a,
    std::type_identity_t<T> beta, const CsrMatrix<T>& b,
    ExplicitZeros zeros = ExplicitZeros::kKeep) noexcept {
  Status checked = internal_sparse::CheckPair(
      a, b, zeros, a.rows() == b.rows() && a.cols() == b.cols());
  if (!checked.ok()) {
    return checked;
  }
  const internal_sparse::CsrArrays<T> av = internal_sparse::ArraysOf(a);
  const internal_sparse::CsrArrays<T> bv = internal_sparse::ArraysOf(b);
  return internal_sparse::BuildRows<T>(
      a.rows(), a.cols(),
      [&](index_t i, index_t slot, index_t* indices, T* values) {
        return internal_sparse::MergeRow(alpha, av, beta, bv, i, zeros, slot,
                                         indices, values);
      });
}

/**
 * @brief The product @f$C = AB@f$ of two CSR matrices (@f$A@f$ of
 *   @f$m \times k@f$, @f$B@f$ of @f$k \times n@f$): @f$C@f$ stores
 *   @f$(i, j)@f$ when some @f$a_{il}@f$ and @f$b_{lj}@f$ are both stored,
 *   with @f$\sum_l a_{il} b_{lj}@f$ over those @f$l@f$ (added in the order
 *   of row @f$i@f$ of @f$A@f$); entries whose value is zero are kept or
 *   dropped by `zeros`.
 * @tparam T A SparseScalar.
 * @param[in] a @f$A@f$, on the host.
 * @param[in] b @f$B@f$, on the host.
 * @param[in] zeros What an entry of value zero does.
 * @return @f$C@f$, or the refusal described in the file (also
 *   ErrorCode::kOverflow when its entries do not fit index_t).
 * @ingroup imce_foundation
 */
template <SparseScalar T>
[[nodiscard]] Result<CsrMatrix<T>> SparseMultiply(
    const CsrMatrix<T>& a, const CsrMatrix<T>& b,
    ExplicitZeros zeros = ExplicitZeros::kKeep) noexcept {
  Status checked =
      internal_sparse::CheckPair(a, b, zeros, a.cols() == b.rows());
  if (!checked.ok()) {
    return checked;
  }
  const index_t n = b.cols();
  Result<Array<index_t, 1>> marker = internal_sparse::HostArray<index_t>(n);
  Result<Array<T, 1>> accumulator = internal_sparse::HostArray<T>(n);
  Result<Array<index_t, 1>> columns = internal_sparse::HostArray<index_t>(n);
  if (!marker.ok() || !accumulator.ok() || !columns.ok()) {
    return Status(ErrorCode::kAllocation,
                  "no host memory for a sparse product");
  }
  const internal_sparse::CsrArrays<T> av = internal_sparse::ArraysOf(a);
  const internal_sparse::CsrArrays<T> bv = internal_sparse::ArraysOf(b);
  index_t* mark = marker->view().data();
  T* sum = accumulator->view().data();
  index_t* met = columns->view().data();
  return internal_sparse::BuildRows<T>(
      a.rows(), n, [&](index_t i, index_t slot, index_t* indices, T* values) {
        if (i == 0) {  // each pass starts with no column met
          std::fill(mark, mark + n, index_t{0});
        }
        return internal_sparse::ProductRow(av, bv, i, mark, sum, met, zeros,
                                           slot, indices, values);
      });
}

// The routines with kernels are in an inline namespace, as in
// foundation.linalg: a translation unit compiled by the device compiler
// defines other lambdas than one compiled by the host compiler.
#ifdef __CUDACC__
inline namespace device_compiled {
#else
inline namespace host_compiled {
#endif

/**
 * @brief The product @f$y \leftarrow \alpha A x + \beta y@f$ of an
 *   @f$m \times n@f$ CSR matrix with a vector, on the host or the device
 *   (see the file for the conventions, the order of the operations and
 *   the stated bound).
 * @tparam T A SparseScalar.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] a @f$A@f$.
 * @param[in] x @f$x@f$, of @f$n@f$ elements, in the space of @f$A@f$.
 * @param[in] beta @f$\beta@f$.
 * @param[in,out] y @f$y@f$, of @f$m@f$ elements, in the space of @f$A@f$.
 * @return Accepted (on the device, the work may still run: Fence() waits
 *   for it), or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <SparseScalar T>
Launched SparseMv(std::type_identity_t<T> alpha, const CsrMatrix<T>& a,
                  const std::type_identity_t<ReadOnlyArrayView<T, 1>>& x,
                  std::type_identity_t<T> beta,
                  const ArrayView<T, 1>& y) noexcept {
  Status checked = internal_sparse::CheckProduct(a, x, y, 0, 0);
  if (!checked.ok()) {
    return Launched(std::move(checked));
  }
  if (a.rows() == 0 || (alpha == T{} && beta == T{1})) {
    return Launched(Status::Ok());
  }
  const internal_sparse::CsrArrays<T> m = internal_sparse::ArraysOf(a);
  return ParallelFor(a.space(), a.rows(), {}, [=] IMCE_HOST_DEVICE(index_t r) {
    T value = beta == T{} ? T{} : beta * y(r);
    if (alpha != T{}) {
      T sum{};
      for (index_t k = m.offsets[r]; k < m.offsets[r + 1]; ++k) {
        sum += m.values[k] * x(m.indices[k]);
      }
      value += alpha * sum;
    }
    y(r) = value;
  });
}

/**
 * @brief The product @f$C \leftarrow \alpha A B + \beta C@f$ of an
 *   @f$m \times n@f$ CSR matrix with a dense @f$n \times p@f$ matrix, on
 *   the host or the device (each column of @f$C@f$ as SparseMv() with the
 *   column of @f$B@f$; see the file).
 * @tparam T A SparseScalar.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] a @f$A@f$.
 * @param[in] b @f$B@f$, @f$n \times p@f$ in any layout, in the space of
 *   @f$A@f$.
 * @param[in] beta @f$\beta@f$.
 * @param[in,out] c @f$C@f$, @f$m \times p@f$ in any layout, in the space
 *   of @f$A@f$.
 * @return Accepted (on the device, the work may still run: Fence() waits
 *   for it), or the refusal described in the file (also
 *   ErrorCode::kOverflow when @f$mp@f$ does not fit index_t).
 * @ingroup imce_foundation
 */
template <SparseScalar T>
Launched SparseMm(std::type_identity_t<T> alpha, const CsrMatrix<T>& a,
                  const std::type_identity_t<ReadOnlyArrayView<T, 2>>& b,
                  std::type_identity_t<T> beta,
                  const ArrayView<T, 2>& c) noexcept {
  Status checked =
      internal_sparse::CheckProduct(a, b, c, b.extent(1), c.extent(1));
  if (!checked.ok()) {
    return Launched(std::move(checked));
  }
  const index_t rows = a.rows();
  const Result<index_t> items = CheckedMultiply<index_t>(rows, c.extent(1));
  if (!items.ok()) {
    return Launched(items.status());
  }
  if (*items == 0 || (alpha == T{} && beta == T{1})) {
    return Launched(Status::Ok());
  }
  const internal_sparse::CsrArrays<T> m = internal_sparse::ArraysOf(a);
  return ParallelFor(a.space(), *items, {}, [=] IMCE_HOST_DEVICE(index_t t) {
    const index_t r = t % rows;
    const index_t col = t / rows;
    T value = beta == T{} ? T{} : beta * c(r, col);
    if (alpha != T{}) {
      T sum{};
      for (index_t k = m.offsets[r]; k < m.offsets[r + 1]; ++k) {
        sum += m.values[k] * b(m.indices[k], col);
      }
      value += alpha * sum;
    }
    c(r, col) = value;
  });
}

/**
 * @brief Solves @f$T x = \alpha b@f$ for @f$x@f$, @f$T@f$ the given
 *   triangle of a square CSR matrix with the given diagonal, on the host
 *   or the device (see the file for the order of the operations and the
 *   stated bound). The levels are found on the host (the structure of a
 *   device matrix is copied there), and each level runs as one parallel
 *   loop. The solve completes before it returns.
 * @tparam T A SparseScalar.
 * @param[in] triangle Which triangle of @f$A@f$ is @f$T@f$.
 * @param[in] diagonal The diagonal of @f$T@f$.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] a @f$A@f$, @f$n \times n@f$.
 * @param[in] b @f$b@f$, of @f$n@f$ elements, in the space of @f$A@f$.
 * @param[out] x @f$x@f$, of @f$n@f$ elements, in the space of @f$A@f$;
 *   unchanged on a refusal.
 * @return OK, or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <SparseScalar T>
[[nodiscard]] Status SparseTriangularSolve(
    SparseTriangle triangle, SparseDiagonal diagonal,
    std::type_identity_t<T> alpha, const CsrMatrix<T>& a,
    const std::type_identity_t<ReadOnlyArrayView<T, 1>>& b,
    const ArrayView<T, 1>& x) noexcept {
  Status checked =
      internal_sparse::CheckTriangular(triangle, diagonal, a, b, x);
  if (!checked.ok()) {
    return checked;
  }
  const bool lower = triangle == SparseTriangle::kLower;
  const bool unit = diagonal == SparseDiagonal::kUnit;
  Result<internal_sparse::Levels> levels =
      internal_sparse::LevelsOf(a, lower, unit);
  if (!levels.ok()) {
    return levels.status();
  }
  const MemorySpace space = a.space();
  Result<Array<index_t, 1>> order_array =
      internal_sparse::CopyTo(levels->order, space);
  if (!order_array.ok()) {
    return order_array.status();
  }
  const index_t* order = order_array->view().data();
  const index_t* start = levels->start.view().data();
  const internal_sparse::CsrArrays<T> m = internal_sparse::ArraysOf(a);
  for (index_t l = 0; l < levels->count; ++l) {
    const index_t first = start[l];
    const Launched launched = ParallelFor(
        space, start[l + 1] - first, {}, [=] IMCE_HOST_DEVICE(index_t t) {
          const index_t r = order[first + t];
          T sum = alpha * b(r);
          T pivot{};
          for (index_t k = m.offsets[r]; k < m.offsets[r + 1]; ++k) {
            const index_t j = m.indices[k];
            if (j == r) {
              pivot = m.values[k];
            } else if (internal_sparse::Strict(lower, r, j)) {
              sum -= m.values[k] * x(j);
            }
          }
          x(r) = unit ? sum : internal_sparse::Divide(sum, pivot);
        });
    if (!launched.ok()) {
      // Earlier levels may still run on the device: wait before the
      // order array is released.
      static_cast<void>(Fence(space));
      return launched.status();
    }
  }
  return Fence(space);
}

#ifdef __CUDACC__
}  // namespace device_compiled
#else
}  // namespace host_compiled
#endif

}  // namespace imce

#endif  // IMCE_FOUNDATION_SPARSE_SPARSE_BLAS_H_
