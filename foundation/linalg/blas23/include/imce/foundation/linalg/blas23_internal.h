// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Internal to blas2.h and blas3.h: the argument checks, the
 *   matrices and vectors the kernels compute with, the kernels of the IMCE
 *   implementation (callable on the host and on the device) and the entries
 *   of the cuBLAS provider. Not part of the umbrella header.
 *
 * The kernels are written from the definitions and loops of the Reference
 * BLAS (Reference-LAPACK 3.12.1). A triangle or symmetric matrix is read
 * through an accessor `at(i, j)`, called only for @f$(i, j)@f$ in the
 * stored triangle and band, so full, band and packed storage share one
 * kernel.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_LINALG_BLAS23_INTERNAL_H_
#define IMCE_FOUNDATION_LINALG_BLAS23_INTERNAL_H_

#include <cstddef>
#include <functional>
#include <initializer_list>
#include <limits>
#include <type_traits>
#include <utility>

#include "imce/foundation/array/scalars/complex.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas_options.h"
#include "imce/foundation/runtime/annotations.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/runtime/parallel.h"

namespace imce::internal_blas {

/**
 * @brief A matrix stored by columns: element @f$(i, j)@f$ at
 *   `data[i + j * ld]`.
 * @tparam T The element type (`const` for a matrix only read).
 * @ingroup imce_foundation
 */
template <class T>
struct Matrix {
  T* data = nullptr;  ///< The first element.
  index_t rows = 0;   ///< The number of rows.
  index_t cols = 0;   ///< The number of columns.
  index_t ld = 1;     ///< The leading dimension, at least `rows`.

  /**
   * @brief Element @f$(i, j)@f$.
   * @param[in] i The row.
   * @param[in] j The column.
   * @return The element.
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE T& operator()(index_t i,
                                               index_t j) const noexcept {
    return data[i + (j * ld)];
  }
};

/**
 * @brief A vector: element @f$i@f$ at `data[i * inc]`.
 * @tparam T The element type (`const` for a vector only read).
 * @ingroup imce_foundation
 */
template <class T>
struct Vector {
  T* data = nullptr;  ///< The first element.
  index_t size = 0;   ///< The number of elements.
  index_t inc = 1;    ///< The increment, positive.

  /**
   * @brief Element @f$i@f$.
   * @param[in] i The index.
   * @return The element.
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE T& operator[](index_t i) const noexcept {
    return data[i * inc];
  }
};

/**
 * @brief The bytes the elements of a view lie in, `[begin, end)`; both
 *   null for a view without elements.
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
 * @brief The matrix of a rank-2 view stored by columns (blas_options.h).
 * @tparam View An ArrayView or ReadOnlyArrayView of rank 2.
 * @param[in] view The view.
 * @return The matrix; ErrorCode::kInvalidArgument for another layout.
 * @ingroup imce_foundation
 */
template <class View>
[[nodiscard]] auto MatrixOf(const View& view) noexcept
    -> Result<Matrix<std::remove_reference_t<decltype(*view.data())>>> {
  using Element = std::remove_reference_t<decltype(*view.data())>;
  const index_t rows = view.extent(0);
  const index_t cols = view.extent(1);
  const index_t least = rows > 1 ? rows : 1;
  if (rows == 0 || cols == 0) {  // no element: any layout will do
    return Matrix<Element>{view.data(), rows, cols, least};
  }
  if (rows > 1 && view.layout().stride(0) != 1) {
    return Status(ErrorCode::kInvalidArgument,
                  "a matrix must be stored by columns (stride 1 down a "
                  "column)");
  }
  const index_t ld = cols > 1 ? view.layout().stride(1) : least;
  if (ld < least) {
    return Status(ErrorCode::kInvalidArgument,
                  "a matrix's leading dimension is below its rows");
  }
  return Matrix<Element>{view.data(), rows, cols, ld};
}

/**
 * @brief The vector of a rank-1 view.
 * @tparam View An ArrayView or ReadOnlyArrayView of rank 1.
 * @param[in] view The view.
 * @return The vector (increment 1 when it has at most one element).
 * @ingroup imce_foundation
 */
template <class View>
[[nodiscard]] auto VectorOf(const View& view) noexcept
    -> Vector<std::remove_reference_t<decltype(*view.data())>> {
  const index_t inc = view.size() > 1 ? view.layout().stride(0) : 1;
  return {view.data(), view.size(), inc};
}

/**
 * @brief Whether @f$n(n+1)/2 = size@f$, decided without overflow.
 * @param[in] n The order, at least 0.
 * @param[in] size The number of elements, at least 0.
 * @return `true` when they agree.
 * @ingroup imce_foundation
 */
[[nodiscard]] inline bool PackedSizeIs(index_t n, index_t size) noexcept {
  // n(n+1)/2 = half * other with the even factor halved first.
  const bool even = n % 2 == 0;
  const index_t half = even ? n / 2 : (n / 2) + 1;
  const index_t other = even ? n + 1 : n;
  if (half != 0 && other > std::numeric_limits<index_t>::max() / half) {
    return false;  // larger than any size
  }
  return size == half * other;
}

/**
 * @brief Checks a packed triangle of order @f$n@f$.
 * @tparam View An ArrayView or ReadOnlyArrayView of rank 1.
 * @param[in] view The packed triangle.
 * @param[in] n The order.
 * @return OK; ErrorCode::kInvalidArgument when it is not contiguous;
 *   ErrorCode::kShape when it has not @f$n(n+1)/2@f$ elements.
 * @ingroup imce_foundation
 */
template <class View>
[[nodiscard]] Status CheckPacked(const View& view, index_t n) noexcept {
  if (view.size() > 1 && view.layout().stride(0) != 1) {
    return Status(ErrorCode::kInvalidArgument,
                  "a packed triangle must be contiguous");
  }
  return PackedSizeIs(n, view.size())
             ? Status::Ok()
             : Status(ErrorCode::kShape,
                      "a packed triangle of order n needs n(n+1)/2 elements");
}

/**
 * @brief Whether an option is one of its enumerators.
 * @param[in] trans The option.
 * @return `true` for an enumerator.
 * @ingroup imce_foundation
 */
[[nodiscard]] inline bool Valid(Transpose trans) noexcept {
  return trans == Transpose::kNo || trans == Transpose::kTranspose ||
         trans == Transpose::kConjugateTranspose;
}
/**
 * @brief Whether an option is one of its enumerators.
 * @param[in] triangle The option.
 * @return `true` for an enumerator.
 * @ingroup imce_foundation
 */
[[nodiscard]] inline bool Valid(Triangle triangle) noexcept {
  return triangle == Triangle::kUpper || triangle == Triangle::kLower;
}
/**
 * @brief Whether an option is one of its enumerators.
 * @param[in] diagonal The option.
 * @return `true` for an enumerator.
 * @ingroup imce_foundation
 */
[[nodiscard]] inline bool Valid(Diagonal diagonal) noexcept {
  return diagonal == Diagonal::kNonUnit || diagonal == Diagonal::kUnit;
}
/**
 * @brief Whether an option is one of its enumerators.
 * @param[in] side The option.
 * @return `true` for an enumerator.
 * @ingroup imce_foundation
 */
[[nodiscard]] inline bool Valid(Side side) noexcept {
  return side == Side::kLeft || side == Side::kRight;
}

/**
 * @brief The larger of two indices, on the host and the device.
 * @param[in] a One index.
 * @param[in] b The other.
 * @return The larger.
 */
IMCE_HOST_DEVICE constexpr index_t Max(index_t a, index_t b) noexcept {
  return a > b ? a : b;
}
/**
 * @brief The smaller of two indices, on the host and the device.
 * @param[in] a One index.
 * @param[in] b The other.
 * @return The smaller.
 */
IMCE_HOST_DEVICE constexpr index_t Min(index_t a, index_t b) noexcept {
  return a < b ? a : b;
}

/**
 * @brief Replaces `status` with `next`.
 *
 * The routines update their Status through this function rather than by
 * assignment: in a function that holds a device lambda, nvcc reports the
 * discarded `Status&` of an assignment to a [[nodiscard]] type.
 * @param[out] status The Status to replace.
 * @param[in] next Its new value.
 */
inline void Set(Status& status, Status next) noexcept {
  static_cast<void>(status = std::move(next));
}

/**
 * @brief The refusal of an option.
 * @return ErrorCode::kInvalidArgument.
 * @ingroup imce_foundation
 */
[[nodiscard]] inline Status BadOption() noexcept {
  return Status(ErrorCode::kInvalidArgument,
                "an option is outside its enumerators or not accepted by "
                "the routine");
}
/**
 * @brief The refusal of extents that do not agree.
 * @return ErrorCode::kShape.
 * @ingroup imce_foundation
 */
[[nodiscard]] inline Status BadShape() noexcept {
  return Status(ErrorCode::kShape, "the extents of the operands do not agree");
}
/**
 * @brief The refusal of a negative row or band count.
 * @return ErrorCode::kInvalidArgument.
 * @ingroup imce_foundation
 */
[[nodiscard]] inline Status BadCount() noexcept {
  return Status(ErrorCode::kInvalidArgument, "a row or band count is negative");
}

/**
 * @brief Refuses operands in different spaces, and device operands
 *   without the device.
 * @tparam Output The view type of the operand written.
 * @tparam Inputs The view types of the other operands.
 * @param[in] output The operand written.
 * @param[in] inputs The other operands.
 * @return OK; ErrorCode::kMemoryAccess for operands in different spaces;
 *   the refusals of the device check of ParallelFor (ErrorCode::kUnavailable
 *   without the device).
 * @ingroup imce_foundation
 */
template <class Output, class... Inputs>
[[nodiscard]] Status Spaces(const Output& output,
                            const Inputs&... inputs) noexcept {
  const MemorySpace space = output.space();
  if (((inputs.space() != space) || ...)) {
    return Status(ErrorCode::kMemoryAccess,
                  "the operands of a routine are in different spaces");
  }
  return internal_parallel::CheckSpaces(space, {});
}

/**
 * @brief The complex conjugate (the value itself for a real type).
 * @tparam T A BLAS scalar type.
 * @param[in] value The value.
 * @return Its conjugate.
 * @ingroup imce_foundation
 */
template <class T>
[[nodiscard]] IMCE_HOST_DEVICE T Conjugate(const T& value) noexcept {
  if constexpr (ComplexBlasScalar<T>) {
    return Conj(value);
  } else {
    return value;
  }
}

/**
 * @brief The real part, as the scalar type.
 * @tparam T A BLAS scalar type.
 * @param[in] value The value.
 * @return Its real part.
 * @ingroup imce_foundation
 */
template <class T>
[[nodiscard]] IMCE_HOST_DEVICE T RealPart(const T& value) noexcept {
  if constexpr (ComplexBlasScalar<T>) {
    return T(value.real());
  } else {
    return value;
  }
}

/**
 * @brief The real part, as the real type.
 * @tparam T A BLAS scalar type.
 * @param[in] value The value.
 * @return Its real part.
 * @ingroup imce_foundation
 */
template <class T>
[[nodiscard]] IMCE_HOST_DEVICE BlasReal<T> RealValue(const T& value) noexcept {
  if constexpr (ComplexBlasScalar<T>) {
    return value.real();
  } else {
    return value;
  }
}

/**
 * @brief The value, conjugated when `conjugate` holds.
 * @tparam T A BLAS scalar type.
 * @param[in] conjugate Whether to conjugate.
 * @param[in] value The value.
 * @return The value or its conjugate.
 * @ingroup imce_foundation
 */
template <class T>
[[nodiscard]] IMCE_HOST_DEVICE T Maybe(bool conjugate,
                                       const T& value) noexcept {
  return conjugate ? Conjugate(value) : value;
}

/**
 * @brief Whether `trans` conjugates the elements (only for a complex type).
 * @tparam T A BLAS scalar type.
 * @param[in] trans The option.
 * @return `true` for Transpose::kConjugateTranspose and a complex type.
 * @ingroup imce_foundation
 */
template <class T>
[[nodiscard]] bool Conjugates(Transpose trans) noexcept {
  return ComplexBlasScalar<T> && trans == Transpose::kConjugateTranspose;
}

/**
 * @brief The elements of a matrix in full storage.
 * @tparam T A BLAS scalar type.
 * @ingroup imce_foundation
 */
template <class T>
struct FullAt {
  Matrix<const T> a;  ///< The matrix.
  /**
   * @brief Element @f$(i, j)@f$.
   * @param[in] i The row.
   * @param[in] j The column.
   * @return The element, by reference (so that the real part of a
   *   Hermitian diagonal is read alone).
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE const T& operator()(index_t i,
                                                     index_t j) const noexcept {
    return a(i, j);
  }
};

/**
 * @brief The elements of a band matrix in band storage whose main diagonal
 *   is row `diagonal_row` (@f$k_u@f$ for a general or upper band, 0 for a
 *   lower one).
 * @tparam T A BLAS scalar type.
 * @ingroup imce_foundation
 */
template <class T>
struct BandAt {
  Matrix<const T> a;     ///< The band storage.
  index_t diagonal_row;  ///< The row of the main diagonal.
  /**
   * @brief Element @f$(i, j)@f$, inside the band.
   * @param[in] i The row.
   * @param[in] j The column.
   * @return The element, by reference (so that the real part of a
   *   Hermitian diagonal is read alone).
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE const T& operator()(index_t i,
                                                     index_t j) const noexcept {
    return a(diagonal_row + i - j, j);
  }
};

/**
 * @brief The offset of element @f$(i, j)@f$ of a packed triangle of order
 *   @f$n@f$ (@f$i \le j@f$ in the upper, @f$i \ge j@f$ in the lower one).
 * @param[in] upper Whether it is the upper triangle.
 * @param[in] n The order.
 * @param[in] i The row.
 * @param[in] j The column.
 * @return The offset.
 * @ingroup imce_foundation
 */
[[nodiscard]] IMCE_HOST_DEVICE inline index_t PackedOffset(bool upper,
                                                           index_t n, index_t i,
                                                           index_t j) noexcept {
  return upper ? i + (j * (j + 1) / 2) : i + (j * ((2 * n) - j - 1) / 2);
}

/**
 * @brief The elements of a packed triangle.
 * @tparam T A BLAS scalar type.
 * @ingroup imce_foundation
 */
template <class T>
struct PackedAt {
  const T* ap;  ///< The packed triangle.
  index_t n;    ///< Its order.
  bool upper;   ///< Whether it is the upper triangle.
  /**
   * @brief Element @f$(i, j)@f$, inside the triangle.
   * @param[in] i The row.
   * @param[in] j The column.
   * @return The element, by reference (so that the real part of a
   *   Hermitian diagonal is read alone).
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE const T& operator()(index_t i,
                                                     index_t j) const noexcept {
    return ap[PackedOffset(upper, n, i, j)];
  }
};

/**
 * @brief The element @f$(i, j)@f$ of the full symmetric (Hermitian) matrix
 *   whose triangle `at` reads: the stored element, or the conjugate (for a
 *   Hermitian matrix) of its mirror; the real part on the diagonal of a
 *   Hermitian matrix.
 * @tparam T A BLAS scalar type.
 * @tparam At The accessor of the triangle.
 * @param[in] at The accessor.
 * @param[in] upper Whether the upper triangle is stored.
 * @param[in] hermitian Whether the matrix is Hermitian.
 * @param[in] i The row.
 * @param[in] j The column.
 * @return The element.
 * @ingroup imce_foundation
 */
template <class T, class At>
[[nodiscard]] IMCE_HOST_DEVICE T Symmetric(const At& at, bool upper,
                                           bool hermitian, index_t i,
                                           index_t j) noexcept {
  if (i == j) {
    return hermitian ? RealPart(at(i, i)) : at(i, i);
  }
  return (i < j) == upper ? at(i, j) : Maybe(hermitian, at(j, i));
}

/**
 * @brief The options of a triangular kernel: `transposed` applies
 *   @f$A^T@f$ and `conjugate` conjugates the elements, so that @f$A^H@f$
 *   is both and @f$\bar A@f$ (for a row of @f$B@f$ in Trmm() and Trsm()
 *   on the right) is `conjugate` alone.
 * @ingroup imce_foundation
 */
struct TriangleOptions {
  bool upper;       ///< Whether @f$A@f$ is upper triangular.
  bool transposed;  ///< Whether @f$A^T@f$ is applied.
  bool conjugate;   ///< Whether the elements are conjugated.
  bool unit;        ///< Whether the diagonal is 1 and not read.
};

/**
 * @brief @f$x \leftarrow \mathrm{op}(A) x@f$ for a triangular matrix of
 *   order @f$n@f$ with @f$k@f$ off-diagonals (xTRMV, xTBMV, xTPMV), in the
 *   order of the Reference BLAS loops; one sequential work item.
 * @tparam T A BLAS scalar type.
 * @tparam At The accessor of the triangle.
 * @param[in] o The options.
 * @param[in] k The number of off-diagonals (@f$n - 1@f$ for a full or
 *   packed triangle).
 * @param[in] at The accessor.
 * @param[in] x The vector.
 * @ingroup imce_foundation
 */
template <class T, class At>
IMCE_HOST_DEVICE void TriangularProduct(TriangleOptions o, index_t k,
                                        const At& at, Vector<T> x) noexcept {
  const index_t n = x.size;
  // A x moves down (upper) or up (lower) the columns; A^T x forms each
  // x_j from the elements of column j.
  const bool forward = o.upper != o.transposed;
  for (index_t step = 0; step < n; ++step) {
    const index_t j = forward ? step : n - 1 - step;
    const index_t first = o.upper ? Max(j - k, 0) : j + 1;
    const index_t last = o.upper ? j - 1 : Min(j + k, n - 1);
    if (!o.transposed) {
      const T temp = x[j];
      for (index_t i = first; i <= last; ++i) {
        x[i] += temp * Maybe(o.conjugate, at(i, j));
      }
      if (!o.unit) {
        x[j] *= Maybe(o.conjugate, at(j, j));
      }
    } else {
      T temp = x[j];
      if (!o.unit) {
        temp *= Maybe(o.conjugate, at(j, j));
      }
      for (index_t i = first; i <= last; ++i) {
        temp += Maybe(o.conjugate, at(i, j)) * x[i];
      }
      x[j] = temp;
    }
  }
}

/**
 * @brief @f$x \leftarrow \mathrm{op}(A)^{-1} x@f$ (xTRSV, xTBSV, xTPSV), in
 *   the order of the Reference BLAS loops; one sequential work item, no
 *   singularity test.
 * @tparam T A BLAS scalar type.
 * @tparam At The accessor of the triangle.
 * @param[in] o The options.
 * @param[in] k The number of off-diagonals.
 * @param[in] at The accessor.
 * @param[in] x The right-hand side, then the solution.
 * @ingroup imce_foundation
 */
template <class T, class At>
IMCE_HOST_DEVICE void TriangularSolve(TriangleOptions o, index_t k,
                                      const At& at, Vector<T> x) noexcept {
  const index_t n = x.size;
  // A x = b is solved from the last row up (upper) or the first row down
  // (lower); A^T x = b in the other direction.
  const bool forward = o.upper == o.transposed;
  for (index_t step = 0; step < n; ++step) {
    const index_t j = forward ? step : n - 1 - step;
    const index_t first = o.upper ? Max(j - k, 0) : j + 1;
    const index_t last = o.upper ? j - 1 : Min(j + k, n - 1);
    if (!o.transposed) {
      if (!o.unit) {
        x[j] /= Maybe(o.conjugate, at(j, j));
      }
      const T temp = x[j];
      for (index_t i = first; i <= last; ++i) {
        x[i] -= temp * Maybe(o.conjugate, at(i, j));
      }
    } else {
      T temp = x[j];
      for (index_t i = first; i <= last; ++i) {
        temp -= Maybe(o.conjugate, at(i, j)) * x[i];
      }
      if (!o.unit) {
        temp /= Maybe(o.conjugate, at(j, j));
      }
      x[j] = temp;
    }
  }
}

/**
 * @brief Whether device calls go to the cuBLAS provider: it is built in
 *   and selected (SelectBlasProvider()). The routines with a factor
 *   @f$\alpha@f$ also require @f$\alpha \ne 0@f$: cuBLAS may read the
 *   operands that the Reference BLAS leaves unread for @f$\alpha = 0@f$
 *   (and propagate a NaN from them), so those calls run the IMCE
 *   implementation.
 * @param[in] space The space of the call.
 * @return `true` for the device when cuBLAS is built in and selected.
 * @ingroup imce_foundation
 */
[[nodiscard]] bool UseCublas(MemorySpace space) noexcept;

// The cuBLAS entries (src/blas23_cublas.cc). Each calls the cuBLAS routine
// of the same name through its 64-bit-index entry on the default stream;
// the routines call them only after their checks, for device operands,
// when UseCublas() holds. Without the provider they return kUnavailable.
// Complex types use the H routines and real types the S routines where
// both exist (Symv for Hemv, Syr for Her and so on), except Symm and Ger,
// which take the choice as an argument.

/// @cond INTERNAL
template <class T>
Status CublasGemv(Transpose trans, Matrix<const T> a, Vector<const T> x,
                  T alpha, T beta, Vector<T> y) noexcept;
template <class T>
Status CublasGbmv(Transpose trans, index_t m, index_t kl, index_t ku,
                  Matrix<const T> a, Vector<const T> x, T alpha, T beta,
                  Vector<T> y) noexcept;
template <class T>
Status CublasSymv(Triangle triangle, Matrix<const T> a, Vector<const T> x,
                  T alpha, T beta, Vector<T> y) noexcept;
template <class T>
Status CublasSbmv(Triangle triangle, index_t k, Matrix<const T> a,
                  Vector<const T> x, T alpha, T beta, Vector<T> y) noexcept;
template <class T>
Status CublasSpmv(Triangle triangle, const T* ap, Vector<const T> x, T alpha,
                  T beta, Vector<T> y) noexcept;
template <class T>
Status CublasTrmv(bool solve, Triangle triangle, Transpose trans,
                  Diagonal diagonal, Matrix<const T> a, Vector<T> x) noexcept;
template <class T>
Status CublasTbmv(bool solve, Triangle triangle, Transpose trans,
                  Diagonal diagonal, index_t k, Matrix<const T> a,
                  Vector<T> x) noexcept;
template <class T>
Status CublasTpmv(bool solve, Triangle triangle, Transpose trans,
                  Diagonal diagonal, const T* ap, Vector<T> x) noexcept;
template <class T>
Status CublasGer(bool conjugate, T alpha, Vector<const T> x, Vector<const T> y,
                 Matrix<T> a) noexcept;
template <class T>
Status CublasSyr(Triangle triangle, BlasReal<T> alpha, Vector<const T> x,
                 Matrix<T> a) noexcept;
template <class T>
Status CublasSpr(Triangle triangle, BlasReal<T> alpha, Vector<const T> x,
                 T* ap) noexcept;
template <class T>
Status CublasSyr2(Triangle triangle, T alpha, Vector<const T> x,
                  Vector<const T> y, Matrix<T> a) noexcept;
template <class T>
Status CublasSpr2(Triangle triangle, T alpha, Vector<const T> x,
                  Vector<const T> y, T* ap) noexcept;
template <class T>
Status CublasGemm(Transpose trans_a, Transpose trans_b, index_t k, T alpha,
                  Matrix<const T> a, Matrix<const T> b, T beta,
                  Matrix<T> c) noexcept;
template <class T>
Status CublasSymm(bool hermitian, Side side, Triangle triangle, T alpha,
                  Matrix<const T> a, Matrix<const T> b, T beta,
                  Matrix<T> c) noexcept;
template <class T>
Status CublasSyrk(Triangle triangle, Transpose trans, index_t k, T alpha,
                  Matrix<const T> a, T beta, Matrix<T> c) noexcept;
template <class T>
Status CublasHerk(Triangle triangle, Transpose trans, index_t k,
                  BlasReal<T> alpha, Matrix<const T> a, BlasReal<T> beta,
                  Matrix<T> c) noexcept;
template <class T>
Status CublasSyr2k(Triangle triangle, Transpose trans, index_t k, T alpha,
                   Matrix<const T> a, Matrix<const T> b, T beta,
                   Matrix<T> c) noexcept;
template <class T>
Status CublasHer2k(Triangle triangle, Transpose trans, index_t k, T alpha,
                   Matrix<const T> a, Matrix<const T> b, BlasReal<T> beta,
                   Matrix<T> c) noexcept;
template <class T>
Status CublasTrmm(bool solve, Side side, Triangle triangle, Transpose trans,
                  Diagonal diagonal, T alpha, Matrix<const T> a,
                  Matrix<T> b) noexcept;
/// @endcond

}  // namespace imce::internal_blas

#endif  // IMCE_FOUNDATION_LINALG_BLAS23_INTERNAL_H_
