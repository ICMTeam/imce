// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief BLAS level 3 (matrix-matrix operations) for `float`, `double`,
 *   `Complex<float>` and `Complex<double>` in any memory space, on the
 *   host and through cuBLAS.
 *
 * The routines are those of the Reference BLAS of the same names (xGEMM,
 * xSYMM, xHEMM, xSYRK, xHERK, xSYR2K, xHER2K, xTRMM, xTRSM), for the scalar
 * types the Reference BLAS defines them for, with the conventions of
 * blas_options.h. As there:
 *
 * - an update @f$C \leftarrow \alpha P + \beta C@f$ returns at once, leaving
 *   @f$C@f$ unchanged, when @f$C@f$ is empty or when @f$\beta = 1@f$ and
 *   either @f$\alpha = 0@f$ or the inner dimension @f$k@f$ is 0;
 *   otherwise @f$C@f$ (its referenced triangle, for Syrk(), Herk(),
 *   Syr2k() and Her2k()) becomes @f$\beta C@f$ (zero, without reading it,
 *   when @f$\beta = 0@f$) plus @f$\alpha P@f$, and the factors of @f$P@f$
 *   are not read when @f$\alpha = 0@f$;
 * - Herk() and Her2k() set the imaginary parts of the diagonal of @f$C@f$
 *   to zero whenever they do not return at once, and Hemm() reads only the
 *   real parts of the diagonal of @f$A@f$;
 * - Trmm() and Trsm() return at once when @f$B@f$ is empty and set @f$B@f$
 *   to zero, without reading it or @f$A@f$, when @f$\alpha = 0@f$; Trsm()
 *   does not test for singularity.
 *
 * Syrk() and Syr2k() accept Transpose::kConjugateTranspose only for a real
 * type (where it means Transpose::kTranspose), and Herk() and Her2k() do
 * not accept Transpose::kTranspose; any other option is accepted. The
 * refusals are those of blas2.h.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_LINALG_BLAS3_H_
#define IMCE_FOUNDATION_LINALG_BLAS3_H_

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas23_internal.h"
#include "imce/foundation/linalg/blas_options.h"
#include "imce/foundation/runtime/annotations.h"
#include "imce/foundation/runtime/parallel.h"

// The helpers are in the inline namespace with the routines, as they hold
// the device lambdas (see blas1.h).
namespace imce {  // NOLINT(modernize-concat-nested-namespaces)
#ifdef __CUDACC__
inline namespace device_compiled {
#else
inline namespace host_compiled {
#endif

namespace internal_blas3 {

using internal_blas::BadOption;
using internal_blas::BadShape;
using internal_blas::CheckWritten;
using internal_blas::Conjugates;
using internal_blas::Matrix;
using internal_blas::MatrixOf;
using internal_blas::Maybe;
using internal_blas::RealPart;
using internal_blas::Set;
using internal_blas::Spaces;
using internal_blas::SpanOf;
using internal_blas::Valid;
using internal_blas::Vector;

/**
 * @brief @f$\beta c + \alpha t@f$, without reading @f$c@f$ when
 *   @f$\beta = 0@f$ and without forming @f$\alpha t@f$ when
 *   @f$\alpha = 0@f$.
 * @tparam T A BLAS scalar type.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] t @f$t@f$.
 * @param[in] beta @f$\beta@f$.
 * @param[in] c @f$c@f$.
 * @return The value.
 * @ingroup imce_foundation
 */
template <class T>
[[nodiscard]] IMCE_HOST_DEVICE T Update(T alpha, const T& t, T beta,
                                        const T& c) noexcept {
  T value = beta == T{} ? T{} : beta * c;
  if (alpha != T{}) {
    value += alpha * t;
  }
  return value;
}

/**
 * @brief The elements of @f$\mathrm{op}(A)@f$.
 * @tparam T A BLAS scalar type.
 * @ingroup imce_foundation
 */
template <class T>
struct Operand {
  Matrix<const T> a;  ///< @f$A@f$.
  bool transposed;    ///< Whether @f$\mathrm{op}@f$ transposes.
  bool conjugate;     ///< Whether @f$\mathrm{op}@f$ conjugates.
  /**
   * @brief Element @f$(i, l)@f$ of @f$\mathrm{op}(A)@f$.
   * @param[in] i The row.
   * @param[in] l The column.
   * @return The element.
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE T operator()(index_t i,
                                              index_t l) const noexcept {
    return transposed ? Maybe(conjugate, a(l, i)) : a(i, l);
  }
};

/**
 * @brief The checks of three matrices stored by columns.
 * @tparam A, B, C The matrix types.
 * @param[in] a A matrix.
 * @param[in] b A matrix.
 * @param[in] c A matrix.
 * @return OK, or the first refusal.
 * @ingroup imce_foundation
 */
template <class A, class B, class C>
Status CheckMatrices(const Result<A>& a, const Result<B>& b,
                     const Result<C>& c) noexcept {
  if (!a.ok()) {
    return a.status();
  }
  return !b.ok() ? b.status() : c.status();
}

/**
 * @brief The checks and the work of xGEMM: one work item per element of
 *   @f$C@f$, @f$c_{ij} \leftarrow \beta c_{ij} + \alpha \sum_l
 *   \mathrm{op}_a(A)_{il}\,\mathrm{op}_b(B)_{lj}@f$ (Update()).
 * @tparam T A BLAS scalar type.
 * @param[in] trans_a @f$\mathrm{op}_a@f$.
 * @param[in] trans_b @f$\mathrm{op}_b@f$.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] a @f$A@f$.
 * @param[in] b @f$B@f$.
 * @param[in] beta @f$\beta@f$.
 * @param[in] c @f$C@f$.
 * @return As Gemm().
 * @ingroup imce_foundation
 */
template <class T>
Launched GemmImpl(Transpose trans_a, Transpose trans_b, T alpha,
                  const ReadOnlyArrayView<T, 2>& a,
                  const ReadOnlyArrayView<T, 2>& b, T beta,
                  const ArrayView<T, 2>& c) noexcept {
  if (!Valid(trans_a) || !Valid(trans_b)) {
    return Launched(BadOption());
  }
  const Result<Matrix<const T>> ma = MatrixOf(a);
  const Result<Matrix<const T>> mb = MatrixOf(b);
  const Result<Matrix<T>> mc = MatrixOf(c);
  Status status = CheckMatrices(ma, mb, mc);
  if (!status.ok()) {
    return Launched(status);
  }
  const index_t m = c.extent(0);
  const index_t n = c.extent(1);
  const bool plain_a = trans_a == Transpose::kNo;
  const bool plain_b = trans_b == Transpose::kNo;
  const index_t k = plain_a ? a.extent(1) : a.extent(0);
  if ((plain_a ? a.extent(0) : a.extent(1)) != m ||
      (plain_b ? b.extent(0) : b.extent(1)) != k ||
      (plain_b ? b.extent(1) : b.extent(0)) != n) {
    return Launched(BadShape());
  }
  Set(status, CheckWritten(SpanOf(c), {SpanOf(a), SpanOf(b)}));
  if (status.ok()) {
    Set(status, Spaces(c, a, b));
  }
  if (!status.ok() || m == 0 || n == 0 ||
      ((alpha == T{} || k == 0) && beta == T(1))) {
    return Launched(status);
  }
  if (alpha != T{} && internal_blas::UseCublas(c.space())) {
    return Launched(internal_blas::CublasGemm(trans_a, trans_b, k, alpha, *ma,
                                              *mb, beta, *mc));
  }
  const Operand<T> op_a{*ma, !plain_a, Conjugates<T>(trans_a)};
  const Operand<T> op_b{*mb, !plain_b, Conjugates<T>(trans_b)};
  const Matrix<T> cv = *mc;
  return ParallelFor(c.space(), m * n, {}, [=] IMCE_HOST_DEVICE(index_t e) {
    const index_t i = e % m;
    const index_t j = e / m;
    T sum{};
    if (alpha != T{}) {
      for (index_t l = 0; l < k; ++l) {
        sum += op_a(i, l) * op_b(l, j);
      }
    }
    cv(i, j) = Update(alpha, sum, beta, cv(i, j));
  });
}

/**
 * @brief The checks and the work of xSYMM and xHEMM: one work item per
 *   element of @f$C@f$, @f$c_{ij} \leftarrow \beta c_{ij} + \alpha \sum_l
 *   a_{il} b_{lj}@f$ (left) or @f$\alpha \sum_l b_{il} a_{lj}@f$ (right),
 *   @f$a@f$ read from the stored triangle (internal_blas::Symmetric()).
 * @tparam T A BLAS scalar type.
 * @param[in] hermitian Whether @f$A@f$ is Hermitian.
 * @param[in] side The side of @f$A@f$.
 * @param[in] triangle The triangle stored.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] a @f$A@f$.
 * @param[in] b @f$B@f$.
 * @param[in] beta @f$\beta@f$.
 * @param[in] c @f$C@f$.
 * @return As Symm() and Hemm().
 * @ingroup imce_foundation
 */
template <class T>
Launched SymmImpl(bool hermitian, Side side, Triangle triangle, T alpha,
                  const ReadOnlyArrayView<T, 2>& a,
                  const ReadOnlyArrayView<T, 2>& b, T beta,
                  const ArrayView<T, 2>& c) noexcept {
  if (!Valid(side) || !Valid(triangle)) {
    return Launched(BadOption());
  }
  const Result<Matrix<const T>> ma = MatrixOf(a);
  const Result<Matrix<const T>> mb = MatrixOf(b);
  const Result<Matrix<T>> mc = MatrixOf(c);
  Status status = CheckMatrices(ma, mb, mc);
  if (!status.ok()) {
    return Launched(status);
  }
  const index_t m = c.extent(0);
  const index_t n = c.extent(1);
  const bool left = side == Side::kLeft;
  const index_t order = left ? m : n;
  if (a.extent(0) != order || a.extent(1) != order || b.extent(0) != m ||
      b.extent(1) != n) {
    return Launched(BadShape());
  }
  Set(status, CheckWritten(SpanOf(c), {SpanOf(a), SpanOf(b)}));
  if (status.ok()) {
    Set(status, Spaces(c, a, b));
  }
  if (!status.ok() || m == 0 || n == 0 || (alpha == T{} && beta == T(1))) {
    return Launched(status);
  }
  if (alpha != T{} && internal_blas::UseCublas(c.space())) {
    return Launched(internal_blas::CublasSymm(hermitian, side, triangle, alpha,
                                              *ma, *mb, beta, *mc));
  }
  const internal_blas::FullAt<T> at{*ma};
  const bool upper = triangle == Triangle::kUpper;
  const Matrix<const T> bv = *mb;
  const Matrix<T> cv = *mc;
  return ParallelFor(c.space(), m * n, {}, [=] IMCE_HOST_DEVICE(index_t e) {
    const index_t i = e % m;
    const index_t j = e / m;
    T sum{};
    if (alpha != T{}) {
      for (index_t l = 0; l < order; ++l) {
        sum += left ? internal_blas::Symmetric<T>(at, upper, hermitian, i, l) *
                          bv(l, j)
                    : bv(i, l) * internal_blas::Symmetric<T>(at, upper,
                                                             hermitian, l, j);
      }
    }
    cv(i, j) = Update(alpha, sum, beta, cv(i, j));
  });
}

/**
 * @brief The options of the rank-k and rank-2k updates.
 * @ingroup imce_foundation
 */
struct RankOptions {
  bool two;        ///< Rank 2k (with @f$B@f$).
  bool hermitian;  ///< A Hermitian @f$C@f$ (conjugates).
  bool upper;      ///< The upper triangle of @f$C@f$.
  bool plain;      ///< Transpose::kNo: @f$C@f$ from the rows of @f$A@f$.
};

/**
 * @brief Element @f$(i, j)@f$ of a rank-k or rank-2k update. With
 *   @f$u_i@f$ row @f$i@f$ of @f$A@f$ (column @f$i@f$ when transposed), it
 *   is @f$\alpha \sum_l f(uA_i, uB_j) + \alpha_2 \sum_l f(uB_i, uA_j) +
 *   \beta c_{ij}@f$, with @f$f(p, q) = p \bar q@f$ (no transpose) or
 *   @f$\bar p q@f$ (conjugate transpose) for a Hermitian @f$C@f$ and
 *   @f$p q@f$ for a symmetric one, @f$\alpha_2 = \bar\alpha@f$ for a
 *   Hermitian @f$C@f$ and @f$\alpha@f$ for a symmetric one; rank k has
 *   @f$B = A@f$ and no second sum. A Hermitian @f$C@f$ keeps the real part
 *   of its diagonal.
 * @tparam T A BLAS scalar type.
 * @param[in] o The options.
 * @param[in] k The inner dimension.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] a @f$A@f$.
 * @param[in] b @f$B@f$ (@f$A@f$ for rank k).
 * @param[in] beta @f$\beta@f$.
 * @param[in] c @f$C@f$.
 * @param[in] i The row, in the triangle.
 * @param[in] j The column.
 * @ingroup imce_foundation
 */
template <class T>
IMCE_HOST_DEVICE void RankElement(RankOptions o, index_t k, T alpha,
                                  Matrix<const T> a, Matrix<const T> b, T beta,
                                  Matrix<T> c, index_t i, index_t j) noexcept {
  T sum1{};
  T sum2{};
  if (alpha != T{}) {
    for (index_t l = 0; l < k; ++l) {
      const T ai = o.plain ? a(i, l) : a(l, i);
      const T aj = o.plain ? a(j, l) : a(l, j);
      const T bi = o.plain ? b(i, l) : b(l, i);
      const T bj = o.plain ? b(j, l) : b(l, j);
      const bool conj_first = o.hermitian && !o.plain;
      const bool conj_second = o.hermitian && o.plain;
      sum1 += Maybe(conj_first, ai) * Maybe(conj_second, bj);
      if (o.two) {
        sum2 += Maybe(conj_first, bi) * Maybe(conj_second, aj);
      }
    }
  }
  T term{};
  if (alpha != T{}) {
    term = alpha * sum1;
    if (o.two) {
      term += Maybe(o.hermitian, alpha) * sum2;
    }
  }
  T& cij = c(i, j);
  if (o.hermitian && i == j) {
    // In the real type, as the Reference BLAS does: a complex product of 0
    // and an infinite real part would give the diagonal a NaN imaginary part.
    using R = BlasReal<T>;
    const R scaled = beta == T{} ? R{}
                                 : internal_blas::RealValue(beta) *
                                       internal_blas::RealValue(cij);
    cij = T(internal_blas::RealValue(term) + scaled);
  } else {
    cij = beta == T{} ? term : term + (beta * cij);
  }
}

/**
 * @brief Whether `trans` is accepted by a symmetric (Hermitian) rank-k
 *   update.
 * @tparam T A BLAS scalar type.
 * @param[in] hermitian Whether @f$C@f$ is Hermitian.
 * @param[in] trans The option.
 * @return `true` when accepted.
 * @ingroup imce_foundation
 */
template <class T>
bool RankTransposeValid(bool hermitian, Transpose trans) noexcept {
  if (!Valid(trans)) {
    return false;
  }
  if (hermitian) {
    return trans != Transpose::kTranspose;
  }
  return RealBlasScalar<T> || trans != Transpose::kConjugateTranspose;
}

/**
 * @brief The provider call of a rank-k or rank-2k update.
 * @tparam T A BLAS scalar type.
 * @param[in] o The options.
 * @param[in] triangle The triangle of @f$C@f$.
 * @param[in] trans The option.
 * @param[in] k The inner dimension.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] a @f$A@f$.
 * @param[in] b @f$B@f$.
 * @param[in] beta @f$\beta@f$.
 * @param[in] c @f$C@f$.
 * @return The status of the provider.
 * @ingroup imce_foundation
 */
template <class T>
Status RankCublas(RankOptions o, Triangle triangle, Transpose trans, index_t k,
                  T alpha, Matrix<const T> a, Matrix<const T> b, T beta,
                  Matrix<T> c) noexcept {
  using internal_blas::RealValue;
  if (o.two) {
    return o.hermitian ? internal_blas::CublasHer2k(triangle, trans, k, alpha,
                                                    a, b, RealValue(beta), c)
                       : internal_blas::CublasSyr2k(triangle, trans, k, alpha,
                                                    a, b, beta, c);
  }
  return o.hermitian
             ? internal_blas::CublasHerk(triangle, trans, k, RealValue(alpha),
                                         a, RealValue(beta), c)
             : internal_blas::CublasSyrk(triangle, trans, k, alpha, a, beta, c);
}

/**
 * @brief The checks and the work of the rank-k and rank-2k updates: one
 *   work item per element of @f$C@f$, those outside its triangle doing
 *   nothing (RankElement()).
 * @tparam T A BLAS scalar type.
 * @param[in] o The options (`upper` and `plain` are set here).
 * @param[in] triangle The triangle of @f$C@f$.
 * @param[in] trans The option.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] a @f$A@f$.
 * @param[in] b @f$B@f$ (rank 2k only).
 * @param[in] beta @f$\beta@f$.
 * @param[in] c @f$C@f$.
 * @return As Syrk() and the others.
 * @ingroup imce_foundation
 */
template <class T>
Launched RankImpl(RankOptions o, Triangle triangle, Transpose trans, T alpha,
                  const ReadOnlyArrayView<T, 2>& a,
                  const ReadOnlyArrayView<T, 2>& b, T beta,
                  const ArrayView<T, 2>& c) noexcept {
  if (!Valid(triangle) || !RankTransposeValid<T>(o.hermitian, trans)) {
    return Launched(BadOption());
  }
  o.upper = triangle == Triangle::kUpper;
  o.plain = trans == Transpose::kNo;
  const Result<Matrix<const T>> ma = MatrixOf(a);
  const Result<Matrix<const T>> mb = o.two ? MatrixOf(b) : MatrixOf(a);
  const Result<Matrix<T>> mc = MatrixOf(c);
  Status status = CheckMatrices(ma, mb, mc);
  if (!status.ok()) {
    return Launched(status);
  }
  const index_t n = c.extent(0);
  const index_t k = o.plain ? a.extent(1) : a.extent(0);
  if (c.extent(1) != n || (o.plain ? a.extent(0) : a.extent(1)) != n ||
      (o.two && b.extents() != a.extents())) {
    return Launched(BadShape());
  }
  Set(status, CheckWritten(SpanOf(c), {SpanOf(a), SpanOf(b)}));
  if (status.ok()) {
    Set(status, o.two ? Spaces(c, a, b) : Spaces(c, a));
  }
  if (!status.ok() || n == 0 || ((alpha == T{} || k == 0) && beta == T(1))) {
    return Launched(status);
  }
  if (alpha != T{} && internal_blas::UseCublas(c.space())) {
    return Launched(
        RankCublas(o, triangle, trans, k, alpha, *ma, *mb, beta, *mc));
  }
  const Matrix<const T> av = *ma;
  const Matrix<const T> bv = *mb;
  const Matrix<T> cv = *mc;
  return ParallelFor(c.space(), n * n, {}, [=] IMCE_HOST_DEVICE(index_t e) {
    const index_t i = e % n;
    const index_t j = e / n;
    if (o.upper ? i <= j : i >= j) {
      RankElement(o, k, alpha, av, bv, beta, cv, i, j);
    }
  });
}

/**
 * @brief The checks and the work of xTRMM and xTRSM: one work item per
 *   column of @f$B@f$ (left) or row (right). On the left a column
 *   @f$x@f$ becomes @f$\alpha\,\mathrm{op}(A) x@f$ (Trmm, the product
 *   first) or @f$\mathrm{op}(A)^{-1} (\alpha x)@f$ (Trsm); on the right a
 *   row @f$r@f$ is handled as @f$(\mathrm{op}(A)^T r^T)^T@f$, through the
 *   kernels of internal_blas::TriangularProduct() and
 *   internal_blas::TriangularSolve(). @f$B@f$ becomes 0 without being read
 *   when @f$\alpha = 0@f$.
 * @tparam T A BLAS scalar type.
 * @param[in] solve Whether to solve.
 * @param[in] side The side of @f$A@f$.
 * @param[in] triangle The triangle of @f$A@f$.
 * @param[in] trans @f$\mathrm{op}@f$.
 * @param[in] diagonal Whether the diagonal is unit.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] a @f$A@f$.
 * @param[in] b @f$B@f$.
 * @return As Trmm() and Trsm().
 * @ingroup imce_foundation
 */
template <class T>
Launched TriangularMm(bool solve, Side side, Triangle triangle, Transpose trans,
                      Diagonal diagonal, T alpha,
                      const ReadOnlyArrayView<T, 2>& a,
                      const ArrayView<T, 2>& b) noexcept {
  if (!Valid(side) || !Valid(triangle) || !Valid(trans) || !Valid(diagonal)) {
    return Launched(BadOption());
  }
  const Result<Matrix<const T>> ma = MatrixOf(a);
  const Result<Matrix<T>> mb = MatrixOf(b);
  Status status = CheckMatrices(ma, mb, mb);
  if (!status.ok()) {
    return Launched(status);
  }
  const index_t m = b.extent(0);
  const index_t n = b.extent(1);
  const bool left = side == Side::kLeft;
  const index_t order = left ? m : n;
  if (a.extent(0) != order || a.extent(1) != order) {
    return Launched(BadShape());
  }
  Set(status, CheckWritten(SpanOf(b), {SpanOf(a)}));
  if (status.ok()) {
    Set(status, Spaces(b, a));
  }
  if (!status.ok() || m == 0 || n == 0) {
    return Launched(status);
  }
  if (alpha != T{} && internal_blas::UseCublas(b.space())) {
    return Launched(internal_blas::CublasTrmm(solve, side, triangle, trans,
                                              diagonal, alpha, *ma, *mb));
  }
  const internal_blas::TriangleOptions options{
      triangle == Triangle::kUpper,
      left ? trans != Transpose::kNo : trans == Transpose::kNo,
      Conjugates<T>(trans), diagonal == Diagonal::kUnit};
  const internal_blas::FullAt<T> at{*ma};
  const Matrix<T> bv = *mb;
  return ParallelFor(
      b.space(), left ? n : m, {}, [=] IMCE_HOST_DEVICE(index_t line) {
        const Vector<T> v = left ? Vector<T>{&bv(0, line), m, 1}
                                 : Vector<T>{&bv(line, 0), n, bv.ld};
        if (alpha == T{}) {
          for (index_t p = 0; p < v.size; ++p) {
            v[p] = T{};
          }
          return;
        }
        if (solve) {
          for (index_t p = 0; p < v.size; ++p) {
            v[p] *= alpha;
          }
          internal_blas::TriangularSolve(options, order - 1, at, v);
        } else {
          internal_blas::TriangularProduct(options, order - 1, at, v);
          for (index_t p = 0; p < v.size; ++p) {
            v[p] *= alpha;
          }
        }
      });
}

}  // namespace internal_blas3

/**
 * @brief xGEMM: @f$C \leftarrow \alpha\,\mathrm{op}_a(A)\,\mathrm{op}_b(B)
 *   + \beta C@f$ for an @f$m \times n@f$ matrix @f$C@f$ and inner
 *   dimension @f$k@f$.
 * @tparam T A BLAS scalar type.
 * @param[in] trans_a @f$\mathrm{op}_a@f$.
 * @param[in] trans_b @f$\mathrm{op}_b@f$.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] a @f$A@f$: @f$m \times k@f$, or @f$k \times m@f$ when
 *   transposed.
 * @param[in] b @f$B@f$: @f$k \times n@f$, or @f$n \times k@f$ when
 *   transposed.
 * @param[in] beta @f$\beta@f$.
 * @param[in,out] c @f$C@f$, @f$m \times n@f$.
 * @return Accepted, or the refusal described in blas2.h.
 * @ingroup imce_foundation
 */
template <BlasScalar T>
Launched Gemm(Transpose trans_a, Transpose trans_b, NotDeduced<T> alpha,
              const NotDeduced<ReadOnlyArrayView<T, 2>>& a,
              const NotDeduced<ReadOnlyArrayView<T, 2>>& b, NotDeduced<T> beta,
              const ArrayView<T, 2>& c) noexcept {
  return internal_blas3::GemmImpl<T>(trans_a, trans_b, alpha, a, b, beta, c);
}

/**
 * @brief xSYMM: @f$C \leftarrow \alpha A B + \beta C@f$ (left) or
 *   @f$C \leftarrow \alpha B A + \beta C@f$ (right) for a symmetric
 *   @f$A@f$ given by one triangle and an @f$m \times n@f$ matrix @f$C@f$.
 * @tparam T A BLAS scalar type.
 * @param[in] side The side of @f$A@f$.
 * @param[in] triangle The triangle of @f$A@f$ referenced.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] a @f$A@f$: @f$m \times m@f$ (left) or @f$n \times n@f$
 *   (right).
 * @param[in] b @f$B@f$, @f$m \times n@f$.
 * @param[in] beta @f$\beta@f$.
 * @param[in,out] c @f$C@f$, @f$m \times n@f$.
 * @return Accepted, or the refusal described in blas2.h.
 * @ingroup imce_foundation
 */
template <BlasScalar T>
Launched Symm(Side side, Triangle triangle, NotDeduced<T> alpha,
              const NotDeduced<ReadOnlyArrayView<T, 2>>& a,
              const NotDeduced<ReadOnlyArrayView<T, 2>>& b, NotDeduced<T> beta,
              const ArrayView<T, 2>& c) noexcept {
  return internal_blas3::SymmImpl<T>(false, side, triangle, alpha, a, b, beta,
                                     c);
}

/**
 * @brief xHEMM: @f$C \leftarrow \alpha A B + \beta C@f$ (left) or
 *   @f$C \leftarrow \alpha B A + \beta C@f$ (right) for a Hermitian
 *   @f$A@f$ given by one triangle and an @f$m \times n@f$ matrix @f$C@f$.
 * @tparam T A complex BLAS scalar type.
 * @param[in] side The side of @f$A@f$.
 * @param[in] triangle The triangle of @f$A@f$ referenced.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] a @f$A@f$: @f$m \times m@f$ (left) or @f$n \times n@f$
 *   (right).
 * @param[in] b @f$B@f$, @f$m \times n@f$.
 * @param[in] beta @f$\beta@f$.
 * @param[in,out] c @f$C@f$, @f$m \times n@f$.
 * @return Accepted, or the refusal described in blas2.h.
 * @ingroup imce_foundation
 */
template <ComplexBlasScalar T>
Launched Hemm(Side side, Triangle triangle, NotDeduced<T> alpha,
              const NotDeduced<ReadOnlyArrayView<T, 2>>& a,
              const NotDeduced<ReadOnlyArrayView<T, 2>>& b, NotDeduced<T> beta,
              const ArrayView<T, 2>& c) noexcept {
  return internal_blas3::SymmImpl<T>(true, side, triangle, alpha, a, b, beta,
                                     c);
}

/**
 * @brief xSYRK: @f$C \leftarrow \alpha A A^T + \beta C@f$ (no transpose)
 *   or @f$C \leftarrow \alpha A^T A + \beta C@f$ (transpose) on one
 *   triangle of a symmetric @f$n \times n@f$ matrix @f$C@f$.
 * @tparam T A BLAS scalar type.
 * @param[in] triangle The triangle of @f$C@f$ referenced and updated.
 * @param[in] trans Transpose::kNo or Transpose::kTranspose
 *   (Transpose::kConjugateTranspose too for a real type).
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] a @f$A@f$: @f$n \times k@f$, or @f$k \times n@f$ when
 *   transposed.
 * @param[in] beta @f$\beta@f$.
 * @param[in,out] c @f$C@f$, @f$n \times n@f$.
 * @return Accepted, or the refusal described in blas2.h.
 * @ingroup imce_foundation
 */
template <BlasScalar T>
Launched Syrk(Triangle triangle, Transpose trans, NotDeduced<T> alpha,
              const NotDeduced<ReadOnlyArrayView<T, 2>>& a, NotDeduced<T> beta,
              const ArrayView<T, 2>& c) noexcept {
  return internal_blas3::RankImpl<T>({false, false, false, false}, triangle,
                                     trans, alpha, a, {}, beta, c);
}

/**
 * @brief xHERK: @f$C \leftarrow \alpha A A^H + \beta C@f$ (no transpose)
 *   or @f$C \leftarrow \alpha A^H A + \beta C@f$ (conjugate transpose) on
 *   one triangle of a Hermitian @f$n \times n@f$ matrix @f$C@f$ (real
 *   @f$\alpha, \beta@f$).
 * @tparam T A complex BLAS scalar type.
 * @param[in] triangle The triangle of @f$C@f$ referenced and updated.
 * @param[in] trans Transpose::kNo or Transpose::kConjugateTranspose.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] a @f$A@f$: @f$n \times k@f$, or @f$k \times n@f$ when
 *   transposed.
 * @param[in] beta @f$\beta@f$.
 * @param[in,out] c @f$C@f$, @f$n \times n@f$.
 * @return Accepted, or the refusal described in blas2.h.
 * @ingroup imce_foundation
 */
template <ComplexBlasScalar T>
Launched Herk(Triangle triangle, Transpose trans, NotDeduced<BlasReal<T>> alpha,
              const NotDeduced<ReadOnlyArrayView<T, 2>>& a,
              NotDeduced<BlasReal<T>> beta, const ArrayView<T, 2>& c) noexcept {
  return internal_blas3::RankImpl<T>({false, true, false, false}, triangle,
                                     trans, T(alpha), a, {}, T(beta), c);
}

/**
 * @brief xSYR2K: @f$C \leftarrow \alpha A B^T + \alpha B A^T + \beta C@f$
 *   (no transpose) or @f$C \leftarrow \alpha A^T B + \alpha B^T A + \beta
 *   C@f$ (transpose) on one triangle of a symmetric @f$n \times n@f$ matrix
 *   @f$C@f$.
 * @tparam T A BLAS scalar type.
 * @param[in] triangle The triangle of @f$C@f$ referenced and updated.
 * @param[in] trans Transpose::kNo or Transpose::kTranspose
 *   (Transpose::kConjugateTranspose too for a real type).
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] a @f$A@f$: @f$n \times k@f$, or @f$k \times n@f$ when
 *   transposed.
 * @param[in] b @f$B@f$, of the extents of @f$A@f$.
 * @param[in] beta @f$\beta@f$.
 * @param[in,out] c @f$C@f$, @f$n \times n@f$.
 * @return Accepted, or the refusal described in blas2.h.
 * @ingroup imce_foundation
 */
template <BlasScalar T>
Launched Syr2k(Triangle triangle, Transpose trans, NotDeduced<T> alpha,
               const NotDeduced<ReadOnlyArrayView<T, 2>>& a,
               const NotDeduced<ReadOnlyArrayView<T, 2>>& b, NotDeduced<T> beta,
               const ArrayView<T, 2>& c) noexcept {
  return internal_blas3::RankImpl<T>({true, false, false, false}, triangle,
                                     trans, alpha, a, b, beta, c);
}

/**
 * @brief xHER2K: @f$C \leftarrow \alpha A B^H + \bar\alpha B A^H + \beta
 *   C@f$ (no transpose) or @f$C \leftarrow \alpha A^H B + \bar\alpha B^H A
 *   + \beta C@f$ (conjugate transpose) on one triangle of a Hermitian
 *   @f$n \times n@f$ matrix @f$C@f$ (real @f$\beta@f$).
 * @tparam T A complex BLAS scalar type.
 * @param[in] triangle The triangle of @f$C@f$ referenced and updated.
 * @param[in] trans Transpose::kNo or Transpose::kConjugateTranspose.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] a @f$A@f$: @f$n \times k@f$, or @f$k \times n@f$ when
 *   transposed.
 * @param[in] b @f$B@f$, of the extents of @f$A@f$.
 * @param[in] beta @f$\beta@f$.
 * @param[in,out] c @f$C@f$, @f$n \times n@f$.
 * @return Accepted, or the refusal described in blas2.h.
 * @ingroup imce_foundation
 */
template <ComplexBlasScalar T>
Launched Her2k(Triangle triangle, Transpose trans, NotDeduced<T> alpha,
               const NotDeduced<ReadOnlyArrayView<T, 2>>& a,
               const NotDeduced<ReadOnlyArrayView<T, 2>>& b,
               NotDeduced<BlasReal<T>> beta,
               const ArrayView<T, 2>& c) noexcept {
  return internal_blas3::RankImpl<T>({true, true, false, false}, triangle,
                                     trans, alpha, a, b, T(beta), c);
}

/**
 * @brief xTRMM: @f$B \leftarrow \alpha\,\mathrm{op}(A) B@f$ (left) or
 *   @f$B \leftarrow \alpha B\,\mathrm{op}(A)@f$ (right) for a triangular
 *   @f$A@f$ and an @f$m \times n@f$ matrix @f$B@f$.
 * @tparam T A BLAS scalar type.
 * @param[in] side The side of @f$A@f$.
 * @param[in] triangle The triangle of @f$A@f$.
 * @param[in] trans @f$\mathrm{op}@f$.
 * @param[in] diagonal Whether @f$A@f$ has a unit diagonal.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] a @f$A@f$: @f$m \times m@f$ (left) or @f$n \times n@f$
 *   (right).
 * @param[in,out] b @f$B@f$, @f$m \times n@f$.
 * @return Accepted, or the refusal described in blas2.h.
 * @ingroup imce_foundation
 */
template <BlasScalar T>
Launched Trmm(Side side, Triangle triangle, Transpose trans, Diagonal diagonal,
              NotDeduced<T> alpha, const NotDeduced<ReadOnlyArrayView<T, 2>>& a,
              const ArrayView<T, 2>& b) noexcept {
  return internal_blas3::TriangularMm<T>(false, side, triangle, trans, diagonal,
                                         alpha, a, b);
}

/**
 * @brief xTRSM: solves @f$\mathrm{op}(A) X = \alpha B@f$ (left) or
 *   @f$X\,\mathrm{op}(A) = \alpha B@f$ (right) for a triangular @f$A@f$,
 *   @f$X@f$ overwriting the @f$m \times n@f$ matrix @f$B@f$ (no
 *   singularity test).
 * @tparam T A BLAS scalar type.
 * @param[in] side The side of @f$A@f$.
 * @param[in] triangle The triangle of @f$A@f$.
 * @param[in] trans @f$\mathrm{op}@f$.
 * @param[in] diagonal Whether @f$A@f$ has a unit diagonal.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] a @f$A@f$: @f$m \times m@f$ (left) or @f$n \times n@f$
 *   (right).
 * @param[in,out] b @f$B@f$ on entry, @f$X@f$ on return; @f$m \times n@f$.
 * @return Accepted, or the refusal described in blas2.h.
 * @ingroup imce_foundation
 */
template <BlasScalar T>
Launched Trsm(Side side, Triangle triangle, Transpose trans, Diagonal diagonal,
              NotDeduced<T> alpha, const NotDeduced<ReadOnlyArrayView<T, 2>>& a,
              const ArrayView<T, 2>& b) noexcept {
  return internal_blas3::TriangularMm<T>(true, side, triangle, trans, diagonal,
                                         alpha, a, b);
}

#ifdef __CUDACC__
}  // namespace device_compiled
#else
}  // namespace host_compiled
#endif
}  // namespace imce

#endif  // IMCE_FOUNDATION_LINALG_BLAS3_H_
