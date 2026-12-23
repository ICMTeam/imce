// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief BLAS level 2 (matrix-vector operations) for `float`, `double`,
 *   `Complex<float>` and `Complex<double>` in any memory space, on the
 *   host and through cuBLAS.
 *
 * The routines are those of the Reference BLAS of the same names (xGEMV,
 * xGBMV, xHEMV, xHBMV, xHPMV, xSYMV, xSBMV, xSPMV, xTRMV, xTBMV, xTPMV,
 * xTRSV, xTBSV, xTPSV, xGER, xGERU, xGERC, xHER, xHPR, xHER2, xHPR2, xSYR,
 * xSPR, xSYR2, xSPR2), for the scalar types the Reference BLAS defines
 * them for, with the conventions of blas_options.h. As there:
 *
 * - a product @f$y \leftarrow \alpha\,\mathrm{op}(A) x + \beta y@f$ returns
 *   at once, leaving @f$y@f$ unchanged, when @f$y@f$ or @f$x@f$ is empty
 *   or when @f$\alpha = 0@f$ and @f$\beta = 1@f$; otherwise @f$y@f$ is
 *   first set to @f$\beta y@f$ (to zero, without reading it, when
 *   @f$\beta = 0@f$), and @f$A@f$ and @f$x@f$ are not read when
 *   @f$\alpha = 0@f$;
 * - a rank update returns at once when the matrix is empty or
 *   @f$\alpha = 0@f$; a Hermitian update (Her(), Hpr(), Her2(), Hpr2())
 *   otherwise sets the imaginary parts of the diagonal of @f$A@f$ to zero;
 * - the Hermitian products read only the real parts of the diagonal;
 * - the triangular solves do not test for singularity: a zero diagonal
 *   element gives infinities or NaN.
 *
 * Each routine first checks its arguments and refuses, writing nothing:
 * with ErrorCode::kInvalidArgument, an option outside its enumerators, a
 * negative row or band count, a matrix not stored by columns
 * (blas_options.h), a packed triangle that is not contiguous, or an
 * operand written by the routine that shares memory with another operand
 * (judged on the memory spans of the views, so interleaved views that
 * share no element are refused too); with ErrorCode::kShape, extents that
 * do not agree with each other or with the band counts (a band matrix
 * needs at least @f$k_l + k_u + 1@f$ rows, a packed triangle of order
 * @f$n@f$ exactly @f$n(n+1)/2@f$ elements); with
 * ErrorCode::kMemoryAccess, operands in different spaces; with
 * ErrorCode::kUnavailable, device operands without the device. A device
 * call may also return ErrorCode::kProvider for a failure cuBLAS or the
 * CUDA runtime reports (an error left by earlier device work included);
 * the work may then have started.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_LINALG_BLAS2_H_
#define IMCE_FOUNDATION_LINALG_BLAS2_H_

#include <cstdint>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas23_internal.h"
#include "imce/foundation/linalg/blas_options.h"
#include "imce/foundation/runtime/annotations.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/runtime/parallel.h"

// The helpers are in the inline namespace with the routines, as they hold
// the device lambdas (see blas1.h).
namespace imce {  // NOLINT(modernize-concat-nested-namespaces)
#ifdef __CUDACC__
inline namespace device_compiled {
#else
inline namespace host_compiled {
#endif

namespace internal_blas2 {

using internal_blas::BadCount;
using internal_blas::BadOption;
using internal_blas::BadShape;
using internal_blas::CheckPacked;
using internal_blas::CheckWritten;
using internal_blas::Conjugates;
using internal_blas::Matrix;
using internal_blas::MatrixOf;
using internal_blas::Maybe;
using internal_blas::Set;
using internal_blas::Spaces;
using internal_blas::SpanOf;
using internal_blas::Valid;
using internal_blas::Vector;
using internal_blas::VectorOf;

/**
 * @brief The work of xGEMV and xGBMV: one work item per element @f$r@f$ of
 *   @f$y@f$, @f$y_r \leftarrow \beta y_r + \alpha \sum_j
 *   \mathrm{op}(A)_{rj} x_j@f$ over the band (@f$\beta y_r@f$ is 0 for
 *   @f$\beta = 0@f$, and the sum is not formed for @f$\alpha = 0@f$).
 * @tparam T A BLAS scalar type.
 * @tparam At The accessor of @f$A@f$.
 * @param[in] trans @f$\mathrm{op}@f$.
 * @param[in] m The rows of @f$A@f$.
 * @param[in] n The columns of @f$A@f$.
 * @param[in] kl The subdiagonals (@f$m - 1@f$ for a full matrix).
 * @param[in] ku The superdiagonals (@f$n - 1@f$ for a full matrix).
 * @param[in] at The accessor.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] x @f$x@f$.
 * @param[in] beta @f$\beta@f$.
 * @param[in] y @f$y@f$.
 * @param[in] space The space of the operands.
 * @return As ParallelFor.
 * @ingroup imce_foundation
 */
template <class T, class At>
Launched GeneralItems(Transpose trans, index_t m, index_t n, index_t kl,
                      index_t ku, At at, T alpha, Vector<const T> x, T beta,
                      Vector<T> y, MemorySpace space) noexcept {
  const bool plain = trans == Transpose::kNo;
  const bool conjugate = Conjugates<T>(trans);
  return ParallelFor(space, y.size, {}, [=] IMCE_HOST_DEVICE(index_t r) {
    T value = beta == T{} ? T{} : beta * y[r];
    if (alpha != T{}) {
      T sum{};
      if (plain) {  // row r of A: columns r - kl to r + ku
        const index_t first = r - kl > 0 ? r - kl : 0;
        const index_t last = r + ku < n - 1 ? r + ku : n - 1;
        for (index_t j = first; j <= last; ++j) {
          sum += at(r, j) * x[j];
        }
      } else {  // column r of A: rows r - ku to r + kl
        const index_t first = r - ku > 0 ? r - ku : 0;
        const index_t last = r + kl < m - 1 ? r + kl : m - 1;
        for (index_t i = first; i <= last; ++i) {
          sum += Maybe(conjugate, at(i, r)) * x[i];
        }
      }
      value += alpha * sum;
    }
    y[r] = value;
  });
}

/**
 * @brief The checks and the work of xGEMV and xGBMV.
 * @tparam T A BLAS scalar type.
 * @param[in] band Whether @f$A@f$ is in band storage (xGBMV).
 * @param[in] trans @f$\mathrm{op}@f$.
 * @param[in] m The rows of @f$A@f$.
 * @param[in] kl The subdiagonals (band only).
 * @param[in] ku The superdiagonals (band only).
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] a @f$A@f$.
 * @param[in] x @f$x@f$.
 * @param[in] beta @f$\beta@f$.
 * @param[in] y @f$y@f$.
 * @return As Gemv() or Gbmv().
 * @ingroup imce_foundation
 */
template <class T>
Launched GeneralMv(bool band, Transpose trans, index_t m, index_t kl,
                   index_t ku, T alpha, const ReadOnlyArrayView<T, 2>& a,
                   const ReadOnlyArrayView<T, 1>& x, T beta,
                   const ArrayView<T, 1>& y) noexcept {
  if (!Valid(trans)) {
    return Launched(BadOption());
  }
  if (m < 0 || kl < 0 || ku < 0) {
    return Launched(BadCount());
  }
  const Result<Matrix<const T>> matrix = MatrixOf(a);
  if (!matrix.ok()) {
    return Launched(matrix.status());
  }
  const index_t n = a.extent(1);
  const bool plain = trans == Transpose::kNo;
  // kl + ku + 1 rows, compared without forming the sum (no overflow).
  if ((band && (kl >= a.extent(0) || ku > a.extent(0) - 1 - kl)) ||
      x.size() != (plain ? n : m) || y.size() != (plain ? m : n)) {
    return Launched(BadShape());
  }
  Status status = CheckWritten(SpanOf(y), {SpanOf(a), SpanOf(x)});
  if (status.ok()) {
    Set(status, Spaces(y, a, x));
  }
  if (!status.ok() || m == 0 || n == 0 || (alpha == T{} && beta == T(1))) {
    return Launched(status);
  }
  if (alpha != T{} && internal_blas::UseCublas(y.space())) {
    return Launched(
        band ? internal_blas::CublasGbmv(trans, m, kl, ku, *matrix, VectorOf(x),
                                         alpha, beta, VectorOf(y))
             : internal_blas::CublasGemv(trans, *matrix, VectorOf(x), alpha,
                                         beta, VectorOf(y)));
  }
  if (band) {
    return GeneralItems(trans, m, n, kl, ku,
                        internal_blas::BandAt<T>{*matrix, ku}, alpha,
                        VectorOf(x), beta, VectorOf(y), y.space());
  }
  return GeneralItems(trans, m, n, m - 1, n - 1,
                      internal_blas::FullAt<T>{*matrix}, alpha, VectorOf(x),
                      beta, VectorOf(y), y.space());
}

/**
 * @brief The storage of a symmetric, Hermitian or triangular matrix.
 * @ingroup imce_foundation
 */
enum class Storage : std::uint8_t {
  kFull,    ///< A matrix of n x n.
  kBand,    ///< Band storage of at least k + 1 rows and n columns.
  kPacked,  ///< A packed triangle.
};

/**
 * @brief Checks the stored matrix of order @f$n@f$.
 * @tparam T A BLAS scalar type.
 * @param[in] storage The storage.
 * @param[in] n The order.
 * @param[in] k The off-diagonals (band only).
 * @param[in] a The matrix (full or band storage).
 * @param[in] ap The packed triangle.
 * @return OK, or the refusal.
 * @ingroup imce_foundation
 */
template <class T>
Status CheckStored(Storage storage, index_t n, index_t k,
                   const ReadOnlyArrayView<T, 2>& a,
                   const ReadOnlyArrayView<T, 1>& ap) noexcept {
  if (k < 0) {
    return BadCount();
  }
  if (storage == Storage::kPacked) {
    return CheckPacked(ap, n);
  }
  const Result<Matrix<const T>> matrix = MatrixOf(a);
  if (!matrix.ok()) {
    return matrix.status();
  }
  const bool fits = storage == Storage::kFull
                        ? a.extent(0) == n && a.extent(1) == n
                        : k < a.extent(0) && a.extent(1) == n;
  return fits ? Status::Ok() : BadShape();
}

/**
 * @brief The work of xSYMV and its kin: one work item per element @f$i@f$
 *   of @f$y@f$, @f$y_i \leftarrow \beta y_i + \alpha \sum_j a_{ij} x_j@f$
 *   over the band of @f$k@f$ off-diagonals, @f$a_{ij}@f$ read from the
 *   stored triangle (internal_blas::Symmetric()).
 * @tparam T A BLAS scalar type.
 * @tparam At The accessor of the triangle.
 * @param[in] hermitian Whether @f$A@f$ is Hermitian.
 * @param[in] upper Whether the upper triangle is stored.
 * @param[in] k The off-diagonals (@f$n - 1@f$ for full or packed storage).
 * @param[in] at The accessor.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] x @f$x@f$.
 * @param[in] beta @f$\beta@f$.
 * @param[in] y @f$y@f$.
 * @param[in] space The space of the operands.
 * @return As ParallelFor.
 * @ingroup imce_foundation
 */
template <class T, class At>
Launched SymmetricItems(bool hermitian, bool upper, index_t k, At at, T alpha,
                        Vector<const T> x, T beta, Vector<T> y,
                        MemorySpace space) noexcept {
  const index_t n = y.size;
  return ParallelFor(space, n, {}, [=] IMCE_HOST_DEVICE(index_t i) {
    T value = beta == T{} ? T{} : beta * y[i];
    if (alpha != T{}) {
      T sum{};
      const index_t first = i - k > 0 ? i - k : 0;
      const index_t last = i + k < n - 1 ? i + k : n - 1;
      for (index_t j = first; j <= last; ++j) {
        sum += internal_blas::Symmetric<T>(at, upper, hermitian, i, j) * x[j];
      }
      value += alpha * sum;
    }
    y[i] = value;
  });
}

/**
 * @brief The work of the triangular products and solves: one sequential
 *   work item (internal_blas::TriangularProduct() and
 *   internal_blas::TriangularSolve()).
 * @tparam T A BLAS scalar type.
 * @tparam At The accessor of the triangle.
 * @param[in] solve Whether to solve.
 * @param[in] options The options of the kernel.
 * @param[in] k The off-diagonals (@f$n - 1@f$ for full or packed storage).
 * @param[in] at The accessor.
 * @param[in] x @f$x@f$.
 * @param[in] space The space of the operands.
 * @return As ParallelFor.
 * @ingroup imce_foundation
 */
template <class T, class At>
Launched TriangularItems(bool solve, internal_blas::TriangleOptions options,
                         index_t k, At at, Vector<T> x,
                         MemorySpace space) noexcept {
  return ParallelFor(space, 1, {}, [=] IMCE_HOST_DEVICE(index_t) {
    if (solve) {
      internal_blas::TriangularSolve(options, k, at, x);
    } else {
      internal_blas::TriangularProduct(options, k, at, x);
    }
  });
}

/**
 * @brief The checks and the work of xSYMV, xHEMV, xSBMV, xHBMV, xSPMV and
 *   xHPMV: one work item per element @f$i@f$ of @f$y@f$, @f$y_i \leftarrow
 *   \beta y_i + \alpha \sum_j a_{ij} x_j@f$ over the band, @f$a_{ij}@f$
 *   read from the stored triangle (internal_blas::Symmetric()).
 * @tparam T A BLAS scalar type.
 * @param[in] hermitian Whether @f$A@f$ is Hermitian.
 * @param[in] storage The storage.
 * @param[in] triangle The triangle stored.
 * @param[in] k The off-diagonals (band only).
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] a The matrix (full or band storage).
 * @param[in] ap The packed triangle.
 * @param[in] x @f$x@f$.
 * @param[in] beta @f$\beta@f$.
 * @param[in] y @f$y@f$.
 * @return As Symv() and the others.
 * @ingroup imce_foundation
 */
template <class T>
Launched SymmetricMv(bool hermitian, Storage storage, Triangle triangle,
                     index_t k, T alpha, const ReadOnlyArrayView<T, 2>& a,
                     const ReadOnlyArrayView<T, 1>& ap,
                     const ReadOnlyArrayView<T, 1>& x, T beta,
                     const ArrayView<T, 1>& y) noexcept {
  if (!Valid(triangle)) {
    return Launched(BadOption());
  }
  const index_t n = x.size();
  const bool packed = storage == Storage::kPacked;
  Status status = CheckStored(storage, n, k, a, ap);
  if (status.ok() && y.size() != n) {
    Set(status, BadShape());
  }
  if (status.ok()) {
    Set(status,
        CheckWritten(SpanOf(y), {packed ? SpanOf(ap) : SpanOf(a), SpanOf(x)}));
  }
  if (status.ok()) {
    Set(status, packed ? Spaces(y, ap, x) : Spaces(y, a, x));
  }
  if (!status.ok() || n == 0 || (alpha == T{} && beta == T(1))) {
    return Launched(status);
  }
  if (alpha != T{} && internal_blas::UseCublas(y.space())) {
    switch (storage) {
      case Storage::kFull:
        return Launched(internal_blas::CublasSymv(
            triangle, *MatrixOf(a), VectorOf(x), alpha, beta, VectorOf(y)));
      case Storage::kBand:
        return Launched(internal_blas::CublasSbmv(
            triangle, k, *MatrixOf(a), VectorOf(x), alpha, beta, VectorOf(y)));
      case Storage::kPacked:
        return Launched(internal_blas::CublasSpmv(
            triangle, ap.data(), VectorOf(x), alpha, beta, VectorOf(y)));
    }
  }
  const bool upper = triangle == Triangle::kUpper;
  const MemorySpace space = y.space();
  switch (storage) {
    case Storage::kPacked:
      return SymmetricItems(hermitian, upper, n - 1,
                            internal_blas::PackedAt<T>{ap.data(), n, upper},
                            alpha, VectorOf(x), beta, VectorOf(y), space);
    case Storage::kBand:
      return SymmetricItems(
          hermitian, upper, k,
          internal_blas::BandAt<T>{*MatrixOf(a), upper ? k : 0}, alpha,
          VectorOf(x), beta, VectorOf(y), space);
    case Storage::kFull:
      break;
  }
  return SymmetricItems(hermitian, upper, n - 1,
                        internal_blas::FullAt<T>{*MatrixOf(a)}, alpha,
                        VectorOf(x), beta, VectorOf(y), space);
}

/**
 * @brief The checks and the work of the triangular products and solves:
 *   one sequential work item (internal_blas::TriangularProduct() and
 *   internal_blas::TriangularSolve()).
 * @tparam T A BLAS scalar type.
 * @param[in] solve Whether to solve.
 * @param[in] storage The storage.
 * @param[in] triangle The triangle.
 * @param[in] trans @f$\mathrm{op}@f$.
 * @param[in] diagonal Whether the diagonal is unit.
 * @param[in] k The off-diagonals (band only).
 * @param[in] a The matrix (full or band storage).
 * @param[in] ap The packed triangle.
 * @param[in] x @f$x@f$.
 * @return As Trmv() and the others.
 * @ingroup imce_foundation
 */
template <class T>
Launched TriangularMv(bool solve, Storage storage, Triangle triangle,
                      Transpose trans, Diagonal diagonal, index_t k,
                      const ReadOnlyArrayView<T, 2>& a,
                      const ReadOnlyArrayView<T, 1>& ap,
                      const ArrayView<T, 1>& x) noexcept {
  if (!Valid(triangle) || !Valid(trans) || !Valid(diagonal)) {
    return Launched(BadOption());
  }
  const index_t n = x.size();
  const bool packed = storage == Storage::kPacked;
  Status status = CheckStored(storage, n, k, a, ap);
  if (status.ok()) {
    Set(status, CheckWritten(SpanOf(x), {packed ? SpanOf(ap) : SpanOf(a)}));
  }
  if (status.ok()) {
    Set(status, packed ? Spaces(x, ap) : Spaces(x, a));
  }
  if (!status.ok() || n == 0) {
    return Launched(status);
  }
  if (internal_blas::UseCublas(x.space())) {
    switch (storage) {
      case Storage::kFull:
        return Launched(internal_blas::CublasTrmv(
            solve, triangle, trans, diagonal, *MatrixOf(a), VectorOf(x)));
      case Storage::kBand:
        return Launched(internal_blas::CublasTbmv(
            solve, triangle, trans, diagonal, k, *MatrixOf(a), VectorOf(x)));
      case Storage::kPacked:
        return Launched(internal_blas::CublasTpmv(
            solve, triangle, trans, diagonal, ap.data(), VectorOf(x)));
    }
  }
  const internal_blas::TriangleOptions options{
      triangle == Triangle::kUpper, trans != Transpose::kNo,
      Conjugates<T>(trans), diagonal == Diagonal::kUnit};
  const MemorySpace space = x.space();
  switch (storage) {
    case Storage::kPacked:
      return TriangularItems(
          solve, options, n - 1,
          internal_blas::PackedAt<T>{ap.data(), n, options.upper}, VectorOf(x),
          space);
    case Storage::kBand:
      return TriangularItems(
          solve, options, k,
          internal_blas::BandAt<T>{*MatrixOf(a), options.upper ? k : 0},
          VectorOf(x), space);
    case Storage::kFull:
      break;
  }
  return TriangularItems(solve, options, n - 1,
                         internal_blas::FullAt<T>{*MatrixOf(a)}, VectorOf(x),
                         space);
}

/**
 * @brief The checks and the work of xGER, xGERU and xGERC: one work item
 *   per column @f$j@f$ of @f$A@f$, @f$a_{ij} \leftarrow a_{ij} + x_i
 *   (\alpha \bar y_j)@f$ (@f$y_j@f$ unconjugated for xGER and xGERU).
 * @tparam T A BLAS scalar type.
 * @param[in] conjugate Whether @f$y@f$ is conjugated (xGERC).
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] x @f$x@f$.
 * @param[in] y @f$y@f$.
 * @param[in] a @f$A@f$.
 * @return As Ger().
 * @ingroup imce_foundation
 */
template <class T>
Launched GeneralRank1(bool conjugate, T alpha, const ReadOnlyArrayView<T, 1>& x,
                      const ReadOnlyArrayView<T, 1>& y,
                      const ArrayView<T, 2>& a) noexcept {
  const Result<Matrix<T>> matrix = MatrixOf(a);
  if (!matrix.ok()) {
    return Launched(matrix.status());
  }
  const index_t m = a.extent(0);
  const index_t n = a.extent(1);
  Status status = x.size() == m && y.size() == n ? Status::Ok() : BadShape();
  if (status.ok()) {
    Set(status, CheckWritten(SpanOf(a), {SpanOf(x), SpanOf(y)}));
  }
  if (status.ok()) {
    Set(status, Spaces(a, x, y));
  }
  if (!status.ok() || m == 0 || n == 0 || alpha == T{}) {
    return Launched(status);
  }
  if (internal_blas::UseCublas(a.space())) {
    return Launched(internal_blas::CublasGer(conjugate, alpha, VectorOf(x),
                                             VectorOf(y), *matrix));
  }
  const Vector<const T> xv = VectorOf(x);
  const Vector<const T> yv = VectorOf(y);
  const Matrix<T> av = *matrix;
  return ParallelFor(a.space(), n, {}, [=] IMCE_HOST_DEVICE(index_t j) {
    const T temp = alpha * Maybe(conjugate, yv[j]);
    for (index_t i = 0; i < m; ++i) {
      av(i, j) += xv[i] * temp;
    }
  });
}

/**
 * @brief The elements of a symmetric or Hermitian matrix written by a rank
 *   update: full storage, or a packed triangle when `ap` is not null.
 * @tparam T A BLAS scalar type.
 * @ingroup imce_foundation
 */
template <class T>
struct Written {
  Matrix<T> a;  ///< The matrix in full storage.
  T* ap;        ///< The packed triangle, or null.
  index_t n;    ///< The order.
  bool upper;   ///< Whether the upper triangle is stored.
  /**
   * @brief Element @f$(i, j)@f$, inside the triangle.
   * @param[in] i The row.
   * @param[in] j The column.
   * @return The element.
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE T& operator()(index_t i,
                                               index_t j) const noexcept {
    return ap != nullptr ? ap[internal_blas::PackedOffset(upper, n, i, j)]
                         : a(i, j);
  }
};

/**
 * @brief Column @f$j@f$ of the rank updates xSYR, xHER, xSPR, xHPR (rank 1,
 *   `two` false: @f$A \leftarrow \alpha x x^H + A@f$) and xSYR2, xHER2,
 *   xSPR2, xHPR2 (@f$A \leftarrow \alpha x y^H + \bar\alpha y x^H + A@f$),
 *   as the Reference BLAS loop for column @f$j@f$ (the conjugates only for
 *   a Hermitian matrix, whose diagonal keeps its real part).
 * @tparam T A BLAS scalar type.
 * @param[in] hermitian Whether @f$A@f$ is Hermitian.
 * @param[in] two Whether the update has rank 2.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] x @f$x@f$.
 * @param[in] y @f$y@f$ (`x` for rank 1).
 * @param[in] w The elements of @f$A@f$.
 * @param[in] j The column.
 * @ingroup imce_foundation
 */
template <class T>
IMCE_HOST_DEVICE void RankColumn(bool hermitian, bool two, T alpha,
                                 Vector<const T> x, Vector<const T> y,
                                 Written<T> w, index_t j) noexcept {
  T& diagonal = w(j, j);
  if (x[j] == T{} && (!two || y[j] == T{})) {
    if (hermitian) {
      diagonal = internal_blas::RealPart(diagonal);
    }
    return;
  }
  const T temp1 = alpha * Maybe(hermitian, two ? y[j] : x[j]);
  const T temp2 = two ? Maybe(hermitian, alpha * x[j]) : T{};
  const index_t first = w.upper ? 0 : j + 1;
  const index_t last = w.upper ? j - 1 : w.n - 1;
  for (index_t i = first; i <= last; ++i) {
    w(i, j) += two ? (x[i] * temp1) + (y[i] * temp2) : x[i] * temp1;
  }
  const T term = two ? (x[j] * temp1) + (y[j] * temp2) : x[j] * temp1;
  diagonal = hermitian ? internal_blas::RealPart(diagonal) +
                             internal_blas::RealPart(term)
                       : diagonal + term;
}

/**
 * @brief The checks and the work of the symmetric and Hermitian rank
 *   updates: one work item per column (RankColumn()).
 * @tparam T A BLAS scalar type.
 * @param[in] hermitian Whether @f$A@f$ is Hermitian.
 * @param[in] two Whether the update has rank 2.
 * @param[in] packed Whether @f$A@f$ is a packed triangle.
 * @param[in] triangle The triangle stored.
 * @param[in] alpha @f$\alpha@f$ (real for a Hermitian rank-1 update).
 * @param[in] x @f$x@f$.
 * @param[in] y @f$y@f$ (rank 2 only).
 * @param[in] a @f$A@f$ in full storage.
 * @param[in] ap @f$A@f$ as a packed triangle.
 * @return As Syr() and the others.
 * @ingroup imce_foundation
 */
template <class T>
Launched SymmetricUpdate(bool hermitian, bool two, bool packed,
                         Triangle triangle, T alpha,
                         const ReadOnlyArrayView<T, 1>& x,
                         const ReadOnlyArrayView<T, 1>& y,
                         const ArrayView<T, 2>& a,
                         const ArrayView<T, 1>& ap) noexcept {
  if (!Valid(triangle)) {
    return Launched(BadOption());
  }
  const index_t n = x.size();
  Status status = Status::Ok();
  Matrix<T> matrix;
  if (packed) {
    Set(status, CheckPacked(ap, n));
  } else {
    const Result<Matrix<T>> made = MatrixOf(a);
    Set(status, made.status());
    if (status.ok()) {
      matrix = *made;
      Set(status,
          a.extent(0) == n && a.extent(1) == n ? Status::Ok() : BadShape());
    }
  }
  if (status.ok() && two && y.size() != n) {
    Set(status, BadShape());
  }
  if (status.ok()) {
    Set(status,
        CheckWritten(packed ? SpanOf(ap) : SpanOf(a), {SpanOf(x), SpanOf(y)}));
  }
  if (status.ok()) {
    if (packed) {
      Set(status, two ? Spaces(ap, x, y) : Spaces(ap, x));
    } else {
      Set(status, two ? Spaces(a, x, y) : Spaces(a, x));
    }
  }
  if (!status.ok() || n == 0 || alpha == T{}) {
    return Launched(status);
  }
  const MemorySpace space = packed ? ap.space() : a.space();
  if (internal_blas::UseCublas(space)) {
    if (two) {
      return Launched(
          packed ? internal_blas::CublasSpr2(triangle, alpha, VectorOf(x),
                                             VectorOf(y), ap.data())
                 : internal_blas::CublasSyr2(triangle, alpha, VectorOf(x),
                                             VectorOf(y), matrix));
    }
    const BlasReal<T> real = internal_blas::RealValue(alpha);
    return Launched(
        packed
            ? internal_blas::CublasSpr(triangle, real, VectorOf(x), ap.data())
            : internal_blas::CublasSyr(triangle, real, VectorOf(x), matrix));
  }
  const Written<T> w{matrix, packed ? ap.data() : nullptr, n,
                     triangle == Triangle::kUpper};
  const Vector<const T> xv = VectorOf(x);
  const Vector<const T> yv = two ? VectorOf(y) : xv;
  return ParallelFor(space, n, {}, [=] IMCE_HOST_DEVICE(index_t j) {
    RankColumn(hermitian, two, alpha, xv, yv, w, j);
  });
}

}  // namespace internal_blas2

/**
 * @brief xGEMV: @f$y \leftarrow \alpha\,\mathrm{op}(A) x + \beta y@f$ for an
 *   @f$m \times n@f$ matrix @f$A@f$.
 * @tparam T A BLAS scalar type.
 * @param[in] trans @f$\mathrm{op}@f$.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] a @f$A@f$, @f$m \times n@f$.
 * @param[in] x @f$x@f$, of @f$n@f$ elements (@f$m@f$ when transposed).
 * @param[in] beta @f$\beta@f$.
 * @param[in,out] y @f$y@f$, of @f$m@f$ elements (@f$n@f$ when transposed).
 * @return Accepted, or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <BlasScalar T>
Launched Gemv(Transpose trans, NotDeduced<T> alpha,
              const NotDeduced<ReadOnlyArrayView<T, 2>>& a,
              const NotDeduced<ReadOnlyArrayView<T, 1>>& x, NotDeduced<T> beta,
              const ArrayView<T, 1>& y) noexcept {
  return internal_blas2::GeneralMv<T>(false, trans, a.extent(0), 0, 0, alpha, a,
                                      x, beta, y);
}

/**
 * @brief xGBMV: @f$y \leftarrow \alpha\,\mathrm{op}(A) x + \beta y@f$ for an
 *   @f$m \times n@f$ band matrix @f$A@f$ with @f$k_l@f$ sub- and
 *   @f$k_u@f$ superdiagonals.
 * @tparam T A BLAS scalar type.
 * @param[in] trans @f$\mathrm{op}@f$.
 * @param[in] m The number of rows of @f$A@f$.
 * @param[in] kl @f$k_l@f$.
 * @param[in] ku @f$k_u@f$.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] a @f$A@f$ in band storage: at least @f$k_l + k_u + 1@f$ rows,
 *   @f$n@f$ columns.
 * @param[in] x @f$x@f$, of @f$n@f$ elements (@f$m@f$ when transposed).
 * @param[in] beta @f$\beta@f$.
 * @param[in,out] y @f$y@f$, of @f$m@f$ elements (@f$n@f$ when transposed).
 * @return Accepted, or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <BlasScalar T>
Launched Gbmv(Transpose trans, extent_t m, extent_t kl, extent_t ku,
              NotDeduced<T> alpha, const NotDeduced<ReadOnlyArrayView<T, 2>>& a,
              const NotDeduced<ReadOnlyArrayView<T, 1>>& x, NotDeduced<T> beta,
              const ArrayView<T, 1>& y) noexcept {
  return internal_blas2::GeneralMv<T>(true, trans, m, kl, ku, alpha, a, x, beta,
                                      y);
}

/**
 * @brief xHEMV: @f$y \leftarrow \alpha A x + \beta y@f$ for a Hermitian
 *   @f$n \times n@f$ matrix @f$A@f$ given by one triangle.
 * @tparam T A complex BLAS scalar type.
 * @param[in] triangle The triangle of @f$A@f$ referenced.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] a @f$A@f$, @f$n \times n@f$.
 * @param[in] x @f$x@f$, of @f$n@f$ elements.
 * @param[in] beta @f$\beta@f$.
 * @param[in,out] y @f$y@f$, of @f$n@f$ elements.
 * @return Accepted, or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <ComplexBlasScalar T>
Launched Hemv(Triangle triangle, NotDeduced<T> alpha,
              const NotDeduced<ReadOnlyArrayView<T, 2>>& a,
              const NotDeduced<ReadOnlyArrayView<T, 1>>& x, NotDeduced<T> beta,
              const ArrayView<T, 1>& y) noexcept {
  return internal_blas2::SymmetricMv<T>(true, internal_blas2::Storage::kFull,
                                        triangle, 0, alpha, a, {}, x, beta, y);
}

/**
 * @brief xHBMV: @f$y \leftarrow \alpha A x + \beta y@f$ for a Hermitian
 *   band matrix @f$A@f$ of order @f$n@f$ with @f$k@f$ off-diagonals, given
 *   by one triangle in band storage (@f$k_l = 0, k_u = k@f$ for the upper,
 *   @f$k_l = k, k_u = 0@f$ for the lower triangle).
 * @tparam T A complex BLAS scalar type.
 * @param[in] triangle The triangle of @f$A@f$ referenced.
 * @param[in] k @f$k@f$.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] a The triangle in band storage: at least @f$k + 1@f$ rows,
 *   @f$n@f$ columns.
 * @param[in] x @f$x@f$, of @f$n@f$ elements.
 * @param[in] beta @f$\beta@f$.
 * @param[in,out] y @f$y@f$, of @f$n@f$ elements.
 * @return Accepted, or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <ComplexBlasScalar T>
Launched Hbmv(Triangle triangle, extent_t k, NotDeduced<T> alpha,
              const NotDeduced<ReadOnlyArrayView<T, 2>>& a,
              const NotDeduced<ReadOnlyArrayView<T, 1>>& x, NotDeduced<T> beta,
              const ArrayView<T, 1>& y) noexcept {
  return internal_blas2::SymmetricMv<T>(true, internal_blas2::Storage::kBand,
                                        triangle, k, alpha, a, {}, x, beta, y);
}

/**
 * @brief xHPMV: @f$y \leftarrow \alpha A x + \beta y@f$ for a Hermitian
 *   matrix @f$A@f$ of order @f$n@f$ given by one packed triangle.
 * @tparam T A complex BLAS scalar type.
 * @param[in] triangle The triangle of @f$A@f$ stored.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] ap The packed triangle, @f$n(n+1)/2@f$ contiguous elements.
 * @param[in] x @f$x@f$, of @f$n@f$ elements.
 * @param[in] beta @f$\beta@f$.
 * @param[in,out] y @f$y@f$, of @f$n@f$ elements.
 * @return Accepted, or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <ComplexBlasScalar T>
Launched Hpmv(Triangle triangle, NotDeduced<T> alpha,
              const NotDeduced<ReadOnlyArrayView<T, 1>>& ap,
              const NotDeduced<ReadOnlyArrayView<T, 1>>& x, NotDeduced<T> beta,
              const ArrayView<T, 1>& y) noexcept {
  return internal_blas2::SymmetricMv<T>(true, internal_blas2::Storage::kPacked,
                                        triangle, 0, alpha, {}, ap, x, beta, y);
}

/**
 * @brief xSYMV: @f$y \leftarrow \alpha A x + \beta y@f$ for a symmetric
 *   @f$n \times n@f$ matrix @f$A@f$ given by one triangle.
 * @tparam T A real BLAS scalar type.
 * @param[in] triangle The triangle of @f$A@f$ referenced.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] a @f$A@f$, @f$n \times n@f$.
 * @param[in] x @f$x@f$, of @f$n@f$ elements.
 * @param[in] beta @f$\beta@f$.
 * @param[in,out] y @f$y@f$, of @f$n@f$ elements.
 * @return Accepted, or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <RealBlasScalar T>
Launched Symv(Triangle triangle, NotDeduced<T> alpha,
              const NotDeduced<ReadOnlyArrayView<T, 2>>& a,
              const NotDeduced<ReadOnlyArrayView<T, 1>>& x, NotDeduced<T> beta,
              const ArrayView<T, 1>& y) noexcept {
  return internal_blas2::SymmetricMv<T>(false, internal_blas2::Storage::kFull,
                                        triangle, 0, alpha, a, {}, x, beta, y);
}

/**
 * @brief xSBMV: @f$y \leftarrow \alpha A x + \beta y@f$ for a symmetric
 *   band matrix @f$A@f$ of order @f$n@f$ with @f$k@f$ off-diagonals, given
 *   by one triangle in band storage (as Hbmv()).
 * @tparam T A real BLAS scalar type.
 * @param[in] triangle The triangle of @f$A@f$ referenced.
 * @param[in] k @f$k@f$.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] a The triangle in band storage: at least @f$k + 1@f$ rows,
 *   @f$n@f$ columns.
 * @param[in] x @f$x@f$, of @f$n@f$ elements.
 * @param[in] beta @f$\beta@f$.
 * @param[in,out] y @f$y@f$, of @f$n@f$ elements.
 * @return Accepted, or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <RealBlasScalar T>
Launched Sbmv(Triangle triangle, extent_t k, NotDeduced<T> alpha,
              const NotDeduced<ReadOnlyArrayView<T, 2>>& a,
              const NotDeduced<ReadOnlyArrayView<T, 1>>& x, NotDeduced<T> beta,
              const ArrayView<T, 1>& y) noexcept {
  return internal_blas2::SymmetricMv<T>(false, internal_blas2::Storage::kBand,
                                        triangle, k, alpha, a, {}, x, beta, y);
}

/**
 * @brief xSPMV: @f$y \leftarrow \alpha A x + \beta y@f$ for a symmetric
 *   matrix @f$A@f$ of order @f$n@f$ given by one packed triangle.
 * @tparam T A real BLAS scalar type.
 * @param[in] triangle The triangle of @f$A@f$ stored.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] ap The packed triangle, @f$n(n+1)/2@f$ contiguous elements.
 * @param[in] x @f$x@f$, of @f$n@f$ elements.
 * @param[in] beta @f$\beta@f$.
 * @param[in,out] y @f$y@f$, of @f$n@f$ elements.
 * @return Accepted, or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <RealBlasScalar T>
Launched Spmv(Triangle triangle, NotDeduced<T> alpha,
              const NotDeduced<ReadOnlyArrayView<T, 1>>& ap,
              const NotDeduced<ReadOnlyArrayView<T, 1>>& x, NotDeduced<T> beta,
              const ArrayView<T, 1>& y) noexcept {
  return internal_blas2::SymmetricMv<T>(false, internal_blas2::Storage::kPacked,
                                        triangle, 0, alpha, {}, ap, x, beta, y);
}

/**
 * @brief xTRMV: @f$x \leftarrow \mathrm{op}(A) x@f$ for a triangular
 *   @f$n \times n@f$ matrix @f$A@f$.
 * @tparam T A BLAS scalar type.
 * @param[in] triangle The triangle of @f$A@f$.
 * @param[in] trans @f$\mathrm{op}@f$.
 * @param[in] diagonal Whether @f$A@f$ has a unit diagonal.
 * @param[in] a @f$A@f$, @f$n \times n@f$.
 * @param[in,out] x @f$x@f$, of @f$n@f$ elements.
 * @return Accepted, or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <BlasScalar T>
Launched Trmv(Triangle triangle, Transpose trans, Diagonal diagonal,
              const NotDeduced<ReadOnlyArrayView<T, 2>>& a,
              const ArrayView<T, 1>& x) noexcept {
  return internal_blas2::TriangularMv<T>(false, internal_blas2::Storage::kFull,
                                         triangle, trans, diagonal, 0, a, {},
                                         x);
}

/**
 * @brief xTBMV: @f$x \leftarrow \mathrm{op}(A) x@f$ for a triangular band
 *   matrix @f$A@f$ of order @f$n@f$ with @f$k@f$ off-diagonals in band
 *   storage (as Hbmv()).
 * @tparam T A BLAS scalar type.
 * @param[in] triangle The triangle of @f$A@f$.
 * @param[in] trans @f$\mathrm{op}@f$.
 * @param[in] diagonal Whether @f$A@f$ has a unit diagonal.
 * @param[in] k @f$k@f$.
 * @param[in] a @f$A@f$ in band storage: at least @f$k + 1@f$ rows,
 *   @f$n@f$ columns.
 * @param[in,out] x @f$x@f$, of @f$n@f$ elements.
 * @return Accepted, or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <BlasScalar T>
Launched Tbmv(Triangle triangle, Transpose trans, Diagonal diagonal, extent_t k,
              const NotDeduced<ReadOnlyArrayView<T, 2>>& a,
              const ArrayView<T, 1>& x) noexcept {
  return internal_blas2::TriangularMv<T>(false, internal_blas2::Storage::kBand,
                                         triangle, trans, diagonal, k, a, {},
                                         x);
}

/**
 * @brief xTPMV: @f$x \leftarrow \mathrm{op}(A) x@f$ for a triangular
 *   matrix @f$A@f$ of order @f$n@f$ given as a packed triangle.
 * @tparam T A BLAS scalar type.
 * @param[in] triangle The triangle of @f$A@f$.
 * @param[in] trans @f$\mathrm{op}@f$.
 * @param[in] diagonal Whether @f$A@f$ has a unit diagonal.
 * @param[in] ap The packed triangle, @f$n(n+1)/2@f$ contiguous elements.
 * @param[in,out] x @f$x@f$, of @f$n@f$ elements.
 * @return Accepted, or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <BlasScalar T>
Launched Tpmv(Triangle triangle, Transpose trans, Diagonal diagonal,
              const NotDeduced<ReadOnlyArrayView<T, 1>>& ap,
              const ArrayView<T, 1>& x) noexcept {
  return internal_blas2::TriangularMv<T>(
      false, internal_blas2::Storage::kPacked, triangle, trans, diagonal, 0, {},
      ap, x);
}

/**
 * @brief xTRSV: @f$x \leftarrow \mathrm{op}(A)^{-1} x@f$ for a triangular
 *   @f$n \times n@f$ matrix @f$A@f$ (no singularity test).
 * @tparam T A BLAS scalar type.
 * @param[in] triangle The triangle of @f$A@f$.
 * @param[in] trans @f$\mathrm{op}@f$.
 * @param[in] diagonal Whether @f$A@f$ has a unit diagonal.
 * @param[in] a @f$A@f$, @f$n \times n@f$.
 * @param[in,out] x The right-hand side on entry, the solution on return;
 *   @f$n@f$ elements.
 * @return Accepted, or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <BlasScalar T>
Launched Trsv(Triangle triangle, Transpose trans, Diagonal diagonal,
              const NotDeduced<ReadOnlyArrayView<T, 2>>& a,
              const ArrayView<T, 1>& x) noexcept {
  return internal_blas2::TriangularMv<T>(true, internal_blas2::Storage::kFull,
                                         triangle, trans, diagonal, 0, a, {},
                                         x);
}

/**
 * @brief xTBSV: @f$x \leftarrow \mathrm{op}(A)^{-1} x@f$ for a triangular
 *   band matrix @f$A@f$ of order @f$n@f$ with @f$k@f$ off-diagonals in
 *   band storage (no singularity test).
 * @tparam T A BLAS scalar type.
 * @param[in] triangle The triangle of @f$A@f$.
 * @param[in] trans @f$\mathrm{op}@f$.
 * @param[in] diagonal Whether @f$A@f$ has a unit diagonal.
 * @param[in] k @f$k@f$.
 * @param[in] a @f$A@f$ in band storage: at least @f$k + 1@f$ rows,
 *   @f$n@f$ columns.
 * @param[in,out] x The right-hand side on entry, the solution on return;
 *   @f$n@f$ elements.
 * @return Accepted, or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <BlasScalar T>
Launched Tbsv(Triangle triangle, Transpose trans, Diagonal diagonal, extent_t k,
              const NotDeduced<ReadOnlyArrayView<T, 2>>& a,
              const ArrayView<T, 1>& x) noexcept {
  return internal_blas2::TriangularMv<T>(true, internal_blas2::Storage::kBand,
                                         triangle, trans, diagonal, k, a, {},
                                         x);
}

/**
 * @brief xTPSV: @f$x \leftarrow \mathrm{op}(A)^{-1} x@f$ for a triangular
 *   matrix @f$A@f$ of order @f$n@f$ given as a packed triangle (no
 *   singularity test).
 * @tparam T A BLAS scalar type.
 * @param[in] triangle The triangle of @f$A@f$.
 * @param[in] trans @f$\mathrm{op}@f$.
 * @param[in] diagonal Whether @f$A@f$ has a unit diagonal.
 * @param[in] ap The packed triangle, @f$n(n+1)/2@f$ contiguous elements.
 * @param[in,out] x The right-hand side on entry, the solution on return;
 *   @f$n@f$ elements.
 * @return Accepted, or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <BlasScalar T>
Launched Tpsv(Triangle triangle, Transpose trans, Diagonal diagonal,
              const NotDeduced<ReadOnlyArrayView<T, 1>>& ap,
              const ArrayView<T, 1>& x) noexcept {
  return internal_blas2::TriangularMv<T>(true, internal_blas2::Storage::kPacked,
                                         triangle, trans, diagonal, 0, {}, ap,
                                         x);
}

/**
 * @brief xGER: @f$A \leftarrow \alpha x y^T + A@f$ for an @f$m \times n@f$
 *   matrix @f$A@f$.
 * @tparam T A real BLAS scalar type.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] x @f$x@f$, of @f$m@f$ elements.
 * @param[in] y @f$y@f$, of @f$n@f$ elements.
 * @param[in,out] a @f$A@f$, @f$m \times n@f$.
 * @return Accepted, or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <RealBlasScalar T>
Launched Ger(NotDeduced<T> alpha, const NotDeduced<ReadOnlyArrayView<T, 1>>& x,
             const NotDeduced<ReadOnlyArrayView<T, 1>>& y,
             const ArrayView<T, 2>& a) noexcept {
  return internal_blas2::GeneralRank1<T>(false, alpha, x, y, a);
}

/**
 * @brief xGERU: @f$A \leftarrow \alpha x y^T + A@f$ for an
 *   @f$m \times n@f$ matrix @f$A@f$.
 * @tparam T A complex BLAS scalar type.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] x @f$x@f$, of @f$m@f$ elements.
 * @param[in] y @f$y@f$, of @f$n@f$ elements.
 * @param[in,out] a @f$A@f$, @f$m \times n@f$.
 * @return Accepted, or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <ComplexBlasScalar T>
Launched Geru(NotDeduced<T> alpha, const NotDeduced<ReadOnlyArrayView<T, 1>>& x,
              const NotDeduced<ReadOnlyArrayView<T, 1>>& y,
              const ArrayView<T, 2>& a) noexcept {
  return internal_blas2::GeneralRank1<T>(false, alpha, x, y, a);
}

/**
 * @brief xGERC: @f$A \leftarrow \alpha x y^H + A@f$ for an
 *   @f$m \times n@f$ matrix @f$A@f$.
 * @tparam T A complex BLAS scalar type.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] x @f$x@f$, of @f$m@f$ elements.
 * @param[in] y @f$y@f$, of @f$n@f$ elements.
 * @param[in,out] a @f$A@f$, @f$m \times n@f$.
 * @return Accepted, or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <ComplexBlasScalar T>
Launched Gerc(NotDeduced<T> alpha, const NotDeduced<ReadOnlyArrayView<T, 1>>& x,
              const NotDeduced<ReadOnlyArrayView<T, 1>>& y,
              const ArrayView<T, 2>& a) noexcept {
  return internal_blas2::GeneralRank1<T>(true, alpha, x, y, a);
}

/**
 * @brief xHER: @f$A \leftarrow \alpha x x^H + A@f$ on one triangle of a
 *   Hermitian @f$n \times n@f$ matrix @f$A@f$ (real @f$\alpha@f$).
 * @tparam T A complex BLAS scalar type.
 * @param[in] triangle The triangle of @f$A@f$ referenced and updated.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] x @f$x@f$, of @f$n@f$ elements.
 * @param[in,out] a @f$A@f$, @f$n \times n@f$.
 * @return Accepted, or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <ComplexBlasScalar T>
Launched Her(Triangle triangle, NotDeduced<BlasReal<T>> alpha,
             const NotDeduced<ReadOnlyArrayView<T, 1>>& x,
             const ArrayView<T, 2>& a) noexcept {
  return internal_blas2::SymmetricUpdate<T>(true, false, false, triangle,
                                            T(alpha), x, {}, a, {});
}

/**
 * @brief xHPR: @f$A \leftarrow \alpha x x^H + A@f$ on a Hermitian matrix
 *   @f$A@f$ of order @f$n@f$ given by one packed triangle (real
 *   @f$\alpha@f$).
 * @tparam T A complex BLAS scalar type.
 * @param[in] triangle The triangle of @f$A@f$ stored.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] x @f$x@f$, of @f$n@f$ elements.
 * @param[in,out] ap The packed triangle, @f$n(n+1)/2@f$ contiguous
 *   elements.
 * @return Accepted, or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <ComplexBlasScalar T>
Launched Hpr(Triangle triangle, NotDeduced<BlasReal<T>> alpha,
             const NotDeduced<ReadOnlyArrayView<T, 1>>& x,
             const ArrayView<T, 1>& ap) noexcept {
  return internal_blas2::SymmetricUpdate<T>(true, false, true, triangle,
                                            T(alpha), x, {}, {}, ap);
}

/**
 * @brief xHER2: @f$A \leftarrow \alpha x y^H + \bar\alpha y x^H + A@f$ on
 *   one triangle of a Hermitian @f$n \times n@f$ matrix @f$A@f$.
 * @tparam T A complex BLAS scalar type.
 * @param[in] triangle The triangle of @f$A@f$ referenced and updated.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] x @f$x@f$, of @f$n@f$ elements.
 * @param[in] y @f$y@f$, of @f$n@f$ elements.
 * @param[in,out] a @f$A@f$, @f$n \times n@f$.
 * @return Accepted, or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <ComplexBlasScalar T>
Launched Her2(Triangle triangle, NotDeduced<T> alpha,
              const NotDeduced<ReadOnlyArrayView<T, 1>>& x,
              const NotDeduced<ReadOnlyArrayView<T, 1>>& y,
              const ArrayView<T, 2>& a) noexcept {
  return internal_blas2::SymmetricUpdate<T>(true, true, false, triangle, alpha,
                                            x, y, a, {});
}

/**
 * @brief xHPR2: @f$A \leftarrow \alpha x y^H + \bar\alpha y x^H + A@f$ on
 *   a Hermitian matrix @f$A@f$ of order @f$n@f$ given by one packed
 *   triangle.
 * @tparam T A complex BLAS scalar type.
 * @param[in] triangle The triangle of @f$A@f$ stored.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] x @f$x@f$, of @f$n@f$ elements.
 * @param[in] y @f$y@f$, of @f$n@f$ elements.
 * @param[in,out] ap The packed triangle, @f$n(n+1)/2@f$ contiguous
 *   elements.
 * @return Accepted, or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <ComplexBlasScalar T>
Launched Hpr2(Triangle triangle, NotDeduced<T> alpha,
              const NotDeduced<ReadOnlyArrayView<T, 1>>& x,
              const NotDeduced<ReadOnlyArrayView<T, 1>>& y,
              const ArrayView<T, 1>& ap) noexcept {
  return internal_blas2::SymmetricUpdate<T>(true, true, true, triangle, alpha,
                                            x, y, {}, ap);
}

/**
 * @brief xSYR: @f$A \leftarrow \alpha x x^T + A@f$ on one triangle of a
 *   symmetric @f$n \times n@f$ matrix @f$A@f$.
 * @tparam T A real BLAS scalar type.
 * @param[in] triangle The triangle of @f$A@f$ referenced and updated.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] x @f$x@f$, of @f$n@f$ elements.
 * @param[in,out] a @f$A@f$, @f$n \times n@f$.
 * @return Accepted, or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <RealBlasScalar T>
Launched Syr(Triangle triangle, NotDeduced<T> alpha,
             const NotDeduced<ReadOnlyArrayView<T, 1>>& x,
             const ArrayView<T, 2>& a) noexcept {
  return internal_blas2::SymmetricUpdate<T>(false, false, false, triangle,
                                            alpha, x, {}, a, {});
}

/**
 * @brief xSPR: @f$A \leftarrow \alpha x x^T + A@f$ on a symmetric matrix
 *   @f$A@f$ of order @f$n@f$ given by one packed triangle.
 * @tparam T A real BLAS scalar type.
 * @param[in] triangle The triangle of @f$A@f$ stored.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] x @f$x@f$, of @f$n@f$ elements.
 * @param[in,out] ap The packed triangle, @f$n(n+1)/2@f$ contiguous
 *   elements.
 * @return Accepted, or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <RealBlasScalar T>
Launched Spr(Triangle triangle, NotDeduced<T> alpha,
             const NotDeduced<ReadOnlyArrayView<T, 1>>& x,
             const ArrayView<T, 1>& ap) noexcept {
  return internal_blas2::SymmetricUpdate<T>(false, false, true, triangle, alpha,
                                            x, {}, {}, ap);
}

/**
 * @brief xSYR2: @f$A \leftarrow \alpha x y^T + \alpha y x^T + A@f$ on one
 *   triangle of a symmetric @f$n \times n@f$ matrix @f$A@f$.
 * @tparam T A real BLAS scalar type.
 * @param[in] triangle The triangle of @f$A@f$ referenced and updated.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] x @f$x@f$, of @f$n@f$ elements.
 * @param[in] y @f$y@f$, of @f$n@f$ elements.
 * @param[in,out] a @f$A@f$, @f$n \times n@f$.
 * @return Accepted, or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <RealBlasScalar T>
Launched Syr2(Triangle triangle, NotDeduced<T> alpha,
              const NotDeduced<ReadOnlyArrayView<T, 1>>& x,
              const NotDeduced<ReadOnlyArrayView<T, 1>>& y,
              const ArrayView<T, 2>& a) noexcept {
  return internal_blas2::SymmetricUpdate<T>(false, true, false, triangle, alpha,
                                            x, y, a, {});
}

/**
 * @brief xSPR2: @f$A \leftarrow \alpha x y^T + \alpha y x^T + A@f$ on a
 *   symmetric matrix @f$A@f$ of order @f$n@f$ given by one packed
 *   triangle.
 * @tparam T A real BLAS scalar type.
 * @param[in] triangle The triangle of @f$A@f$ stored.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] x @f$x@f$, of @f$n@f$ elements.
 * @param[in] y @f$y@f$, of @f$n@f$ elements.
 * @param[in,out] ap The packed triangle, @f$n(n+1)/2@f$ contiguous
 *   elements.
 * @return Accepted, or the refusal described in the file.
 * @ingroup imce_foundation
 */
template <RealBlasScalar T>
Launched Spr2(Triangle triangle, NotDeduced<T> alpha,
              const NotDeduced<ReadOnlyArrayView<T, 1>>& x,
              const NotDeduced<ReadOnlyArrayView<T, 1>>& y,
              const ArrayView<T, 1>& ap) noexcept {
  return internal_blas2::SymmetricUpdate<T>(false, true, true, triangle, alpha,
                                            x, y, {}, ap);
}

#ifdef __CUDACC__
}  // namespace device_compiled
#else
}  // namespace host_compiled
#endif
}  // namespace imce

#endif  // IMCE_FOUNDATION_LINALG_BLAS2_H_
