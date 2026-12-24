// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief The scalar types, options and matrix conventions of BLAS levels 2
 *   and 3 (blas2.h, blas3.h).
 *
 * Written from the definitions of the Reference BLAS (Reference-LAPACK
 * 3.12.1); the routines and scalar types are those of the dense level 2
 * and level 3 rows of asc-cpp's BLAS coverage contract.
 *
 * **Scalars.** `float` (S), `double` (D), `Complex<float>` (C) and
 * `Complex<double>` (Z). A routine whose scalar type is not listed for it
 * does not compile.
 *
 * **Vectors.** A vector is a rank-1 view of any stride (the BLAS increment;
 * a view has no negative stride, so a negative increment is not
 * expressible).
 *
 * **Matrices.** A matrix is a rank-2 view whose extents are its rows and
 * columns, stored by columns: the stride of dimension 0 is 1 (any stride
 * when there is at most one row) and the stride of dimension 1 is the
 * leading dimension (at least the number of rows, as a unique layout
 * requires). Any other layout, a transposed (right-layout) view among
 * them, is refused with ErrorCode::kInvalidArgument. A band matrix with
 * @f$k_l@f$ diagonals below and @f$k_u@f$ above the main one is such a view
 * of at least @f$k_l + k_u + 1@f$ rows (the BLAS band storage): element
 * @f$a_{ij}@f$ is entry @f$(k_u + i - j, j)@f$. A packed triangle of order
 * @f$n@f$ is a contiguous vector of @f$n(n+1)/2@f$ elements: @f$a_{ij}@f$,
 * @f$i \le j@f$, is element @f$i + j(j+1)/2@f$ of the upper triangle and
 * @f$a_{ij}@f$, @f$i \ge j@f$, element @f$i + j(2n-j-1)/2@f$ of the lower
 * one. Entries a routine does not reference (the other triangle, a unit
 * diagonal, the band positions outside the matrix, rows beyond the
 * leading dimension's use) are neither read nor written.
 *
 * **Spaces and providers.** Every operand of a call is in one memory
 * space, and the routine runs there. The IMCE implementation is always
 * built: it runs through ParallelFor of foundation.runtime (one work item
 * per element of the result for the products and the rank-k updates, per
 * column for the rank-1 and rank-2 updates and for Trmm() and Trsm() on
 * the left, per row on the right, and one sequential work item for the
 * level 2 triangular products and solves), with the same code on the host
 * and on the device; as there, device work is launched only from
 * translation units compiled by the device compiler. With the CMake option
 * `IMCE_WITH_CUBLAS` (OFF by default; it needs the CUDA build), the
 * device calls go by default to the cuBLAS provider (ADR 0016), which
 * calls the cuBLAS routine of the same name through its 64-bit-index
 * entry from any translation unit; SelectBlasProvider() chooses between
 * the two for the process. Host calls always use the IMCE implementation.
 * Device calls may return before the work completes (on the default
 * stream, ordered with ParallelFor): Fence() of the device waits for it.
 * Without the device, device operands are refused with
 * ErrorCode::kUnavailable.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_LINALG_BLAS_OPTIONS_H_
#define IMCE_FOUNDATION_LINALG_BLAS_OPTIONS_H_

#include <concepts>
#include <cstdint>
#include <type_traits>

#include "imce/foundation/array/scalars/complex.h"
#include "imce/foundation/core/status.h"

namespace imce {

/**
 * @brief The scalar types of BLAS levels 2 and 3: `float`, `double`,
 *   `Complex<float>` and `Complex<double>`.
 * @ingroup imce_foundation
 */
template <class T>
concept BlasScalar =
    std::same_as<T, float> || std::same_as<T, double> ||
    std::same_as<T, Complex<float>> || std::same_as<T, Complex<double>>;

/**
 * @brief The complex scalar types of BLAS: `Complex<float>` and
 *   `Complex<double>`.
 * @ingroup imce_foundation
 */
template <class T>
concept ComplexBlasScalar =
    std::same_as<T, Complex<float>> || std::same_as<T, Complex<double>>;

/**
 * @brief The real scalar types of BLAS: `float` and `double`.
 * @ingroup imce_foundation
 */
template <class T>
concept RealBlasScalar = std::same_as<T, float> || std::same_as<T, double>;

namespace internal_blas {

/**
 * @brief The real type of a BLAS scalar: `T` itself for a real `T`, the
 *   type of the parts for a complex one.
 * @tparam T A BLAS scalar type.
 * @ingroup imce_foundation
 */
template <class T>
struct RealOf {
  using type = T;  ///< `T`.
};

/**
 * @brief The real type of `Complex<T>`: `T`.
 * @tparam T `float` or `double`.
 * @ingroup imce_foundation
 */
template <class T>
struct RealOf<Complex<T>> {
  using type = T;  ///< The type of the parts.
};

}  // namespace internal_blas

/**
 * @brief The real type of a BLAS scalar (the type of the real factors of
 *   Herk(), Her() and the like).
 * @tparam T A BLAS scalar type.
 * @ingroup imce_foundation
 */
template <BlasScalar T>
using BlasReal = typename internal_blas::RealOf<T>::type;

/**
 * @brief A parameter whose type is given by the other operands and not
 *   deduced from the argument (so that `2.0` may be passed for a `float`
 *   factor, and a writable view for a read-only one).
 * @tparam T The type.
 * @ingroup imce_foundation
 */
template <class T>
using NotDeduced = std::type_identity_t<T>;

/**
 * @brief The operation applied to a matrix operand: @f$A@f$,
 *   @f$A^T@f$ or @f$A^H@f$ (for a real type @f$A^H = A^T@f$).
 * @ingroup imce_foundation
 */
enum class Transpose : std::uint8_t {
  kNo,                  ///< @f$A@f$ (BLAS 'N').
  kTranspose,           ///< @f$A^T@f$ (BLAS 'T').
  kConjugateTranspose,  ///< @f$A^H@f$ (BLAS 'C').
};

/**
 * @brief The triangle of a symmetric, Hermitian or triangular matrix that
 *   is stored and referenced.
 * @ingroup imce_foundation
 */
enum class Triangle : std::uint8_t {
  kUpper,  ///< The upper triangle, the diagonal included (BLAS 'U').
  kLower,  ///< The lower triangle, the diagonal included (BLAS 'L').
};

/**
 * @brief Whether a triangular matrix has a unit diagonal, which is then
 *   not referenced.
 * @ingroup imce_foundation
 */
enum class Diagonal : std::uint8_t {
  kNonUnit,  ///< The diagonal is stored (BLAS 'N').
  kUnit,     ///< Every diagonal element is 1 and not read (BLAS 'U').
};

/**
 * @brief The side on which a symmetric, Hermitian or triangular matrix
 *   multiplies (level 3).
 * @ingroup imce_foundation
 */
enum class Side : std::uint8_t {
  kLeft,   ///< @f$A B@f$ (BLAS 'L').
  kRight,  ///< @f$B A@f$ (BLAS 'R').
};

/**
 * @brief The implementations of the device calls of BLAS levels 2 and 3
 *   (ADR 0016).
 * @ingroup imce_foundation
 */
enum class BlasProvider : std::uint8_t {
  kImce,    ///< IMCE's own, through ParallelFor (always built).
  kCublas,  ///< cuBLAS, built with `IMCE_WITH_CUBLAS`.
};

/**
 * @brief Whether a provider is built in.
 * @param[in] provider The provider.
 * @return `true` for BlasProvider::kImce, and for BlasProvider::kCublas in
 *   a build with `IMCE_WITH_CUBLAS`; `false` otherwise.
 * @note Thread-safe.
 * @ingroup imce_foundation
 */
[[nodiscard]] bool BlasProviderBuilt(BlasProvider provider) noexcept;

/**
 * @brief Selects the provider of the device calls of BLAS levels 2 and 3
 *   for the process: a call reads the selection once, before its work.
 * @param[in] provider The provider.
 * @return OK; ErrorCode::kInvalidArgument for a value outside the
 *   enumerators; ErrorCode::kUnavailable for a provider not built in (the
 *   selection is then unchanged).
 * @note Thread-safe.
 * @ingroup imce_foundation
 */
Status SelectBlasProvider(BlasProvider provider) noexcept;

/**
 * @brief The selected provider of the device calls.
 * @return BlasProvider::kCublas when it is built in and was not
 *   deselected, otherwise BlasProvider::kImce.
 * @note Thread-safe.
 * @ingroup imce_foundation
 */
[[nodiscard]] BlasProvider SelectedBlasProvider() noexcept;

}  // namespace imce

#endif  // IMCE_FOUNDATION_LINALG_BLAS_OPTIONS_H_
