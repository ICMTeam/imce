// SPDX-License-Identifier: Apache-2.0
// Derived from AI4SciComp/asc-cpp@956a0c98a54d:src/dense/blas_level1.cc
/**
 * @file
 * @brief BLAS level 1 on vectors of `double` in any memory space: Axpy,
 *   Scal, Copy, Swap, Dot, Asum, Nrm2 and Iamax.
 *
 * A vector is an ArrayView<double, 1> of any layout (a stride other than 1
 * is a strided vector). The operations run in the space of their vectors,
 * through ParallelFor and ParallelReduce of foundation.runtime and the
 * element-wise operations of foundation.array; all vectors of a call must
 * be in one space. Vectors an operation only reads are not written.
 *
 * Axpy, Scal, Copy and Swap may return before device work completes, as
 * ParallelFor: until Fence() of the space has returned, the memory of their
 * vectors must stay allocated, and no other work may write a vector they
 * read or read or write a vector they write. A refusal before any work
 * (ErrorCode::kShape, kInvalidArgument, kMemoryAccess, kUnavailable)
 * leaves the vectors unchanged; a device failure reported after the launch
 * (ErrorCode::kProvider) may follow partial writes.
 *
 * As in element_wise.h, the templates are defined in the inline namespace
 * of the kind of translation unit, so device work is launched only from
 * translation units compiled by the device compiler and a device request
 * from any other returns ErrorCode::kUnavailable after its other checks.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_LINALG_BLAS1_H_
#define IMCE_FOUNDATION_LINALG_BLAS1_H_

#include <cmath>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/element_wise.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/annotations.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/parallel.h"

namespace imce {

/**
 * @brief A vector of `double`: a rank-1 ArrayView of any layout.
 * @ingroup imce_foundation
 */
using VectorView = ArrayView<double, 1>;

namespace internal_linalg {

/**
 * @brief @f$|v|@f$, callable on the host and on the device.
 * @param[in] value The value.
 * @return Its magnitude (NaN for NaN).
 * @ingroup imce_foundation
 */
IMCE_HOST_DEVICE inline double Magnitude(double value) noexcept {
  return value < 0.0 ? -value : value;
}

/**
 * @brief Whether `value` is neither infinite nor NaN, callable on the host
 *   and on the device.
 * @param[in] value The value.
 * @return `true` for a finite value.
 * @ingroup imce_foundation
 */
IMCE_HOST_DEVICE inline bool IsFinite(double value) noexcept {
#ifdef __CUDA_ARCH__
  return ::isfinite(value);
#else
  return std::isfinite(value);
#endif
}

/**
 * @brief The correctly rounded square root, callable on the host and on
 *   the device.
 * @param[in] value The value.
 * @return @f$\sqrt{v}@f$.
 * @ingroup imce_foundation
 */
IMCE_HOST_DEVICE inline double SquareRoot(double value) noexcept {
#ifdef __CUDA_ARCH__
  return ::sqrt(value);
#else
  return std::sqrt(value);
#endif
}

/**
 * @brief Adds @f$v^2@f$ to the scaled sum of squares
 *   @f$\mathrm{scale}^2 \cdot \mathrm{sum}@f$, squaring only ratios of
 *   magnitudes so that no square of an element overflows; a very small
 *   ratio, or its square, can underflow (the term is then lost). A NaN
 *   makes both NaN for good, and an infinity makes the norm infinite
 *   unless a NaN comes before or after it.
 * @param[in] value The value added.
 * @param[in,out] scale The largest magnitude so far.
 * @param[in,out] sum The sum of the squares divided by `scale` squared.
 * @ingroup imce_foundation
 */
IMCE_HOST_DEVICE inline void AddScaledSquare(double value, double& scale,
                                             double& sum) noexcept {
  const double absolute = Magnitude(value);
  if (absolute != absolute) {  // NaN
    scale = absolute;
    sum = absolute;
    return;
  }
  if (scale != scale) {  // a NaN came before
    return;
  }
  if (!IsFinite(absolute)) {
    scale = absolute;
    sum = 1.0;
    return;
  }
  if (!IsFinite(scale) || absolute == 0.0) {
    return;
  }
  if (scale < absolute) {
    const double ratio = scale / absolute;
    sum = 1.0 + (sum * ratio * ratio);
    scale = absolute;
  } else {
    const double ratio = absolute / scale;
    sum += ratio * ratio;
  }
}

/**
 * @brief @f$\alpha x + y@f$: the callable of Axpy().
 * @ingroup imce_foundation
 */
struct ScaledSum {
  double alpha;  ///< The factor of `x`.

  /**
   * @brief The term.
   * @param[in] x The element of `x`.
   * @param[in] y The element of `y`.
   * @return @f$\alpha x + y@f$.
   * @ingroup imce_foundation
   */
  IMCE_HOST_DEVICE double operator()(double x, double y) const noexcept {
    return (alpha * x) + y;
  }
};

/**
 * @brief @f$\alpha x@f$: the callable of Scal().
 * @ingroup imce_foundation
 */
struct Scaled {
  double alpha;  ///< The factor.

  /**
   * @brief The term.
   * @param[in] x The element.
   * @return @f$\alpha x@f$.
   * @ingroup imce_foundation
   */
  IMCE_HOST_DEVICE double operator()(double x) const noexcept {
    return alpha * x;
  }
};

/**
 * @brief @f$x y@f$: the term of Dot().
 * @ingroup imce_foundation
 */
struct Product {
  /**
   * @brief The term.
   * @param[in] x The element of `x`.
   * @param[in] y The element of `y`.
   * @return @f$x y@f$.
   * @ingroup imce_foundation
   */
  IMCE_HOST_DEVICE double operator()(double x, double y) const noexcept {
    return x * y;
  }
};

/**
 * @brief @f$|x|@f$: the term of Asum().
 * @ingroup imce_foundation
 */
struct AbsoluteValue {
  /**
   * @brief The term.
   * @param[in] x The element.
   * @return @f$|x|@f$.
   * @ingroup imce_foundation
   */
  IMCE_HOST_DEVICE double operator()(double x) const noexcept {
    return Magnitude(x);
  }
};

/**
 * @brief The largest number of elements whose index Iamax() returns:
 *   @f$2^{53}@f$, below which every index is exact in a `double`.
 * @ingroup imce_foundation
 */
inline constexpr extent_t kLargestIamaxSize = extent_t{1} << 53;

/**
 * @brief Whether two vectors share memory without being exactly the same
 *   elements; judged on their spans, as for Transform().
 * @param[in] x A vector.
 * @param[in] y A vector.
 * @return `true` when an operation that writes one of them must refuse
 *   the pair.
 * @ingroup imce_foundation
 */
[[nodiscard]] inline bool OverlapOtherwise(const VectorView& x,
                                           const VectorView& y) noexcept {
  return internal_array::OverlapsOtherwise(x, y);
}

}  // namespace internal_linalg

#ifdef __CUDACC__
inline namespace device_compiled {
#else
inline namespace host_compiled {
#endif

/**
 * @brief @f$y \leftarrow \alpha x + y@f$, in the space of `y`.
 *
 * `x` may be exactly `y` (the same first element and layout) or share no
 * memory with it. A device call may return before the work completes, as
 * ParallelFor: Fence() waits for it. Whether @f$\alpha x + y@f$ is formed
 * with one rounding (a fused multiply-add) or two depends on the compiler
 * and the space.
 * @param[in] alpha The factor of `x`.
 * @param[in] x The vector added (read only).
 * @param[in,out] y The vector updated.
 * @return As Transform(): ErrorCode::kShape when the sizes differ,
 *   ErrorCode::kInvalidArgument when `x` overlaps `y` otherwise,
 *   ErrorCode::kMemoryAccess when `x` is in another space than `y`,
 *   ErrorCode::kUnavailable for device vectors without the device.
 * @ingroup imce_foundation
 */
inline Launched Axpy(double alpha, const VectorView& x,
                     const VectorView& y) noexcept {
  return Transform(y, internal_linalg::ScaledSum{alpha}, x, y);
}

/**
 * @brief @f$x \leftarrow \alpha x@f$, in the space of `x`.
 *
 * A device call may return before the work completes, as ParallelFor.
 * @param[in] alpha The factor.
 * @param[in,out] x The vector.
 * @return As Transform().
 * @ingroup imce_foundation
 */
inline Launched Scal(double alpha, const VectorView& x) noexcept {
  return Transform(x, internal_linalg::Scaled{alpha}, x);
}

/**
 * @brief @f$y \leftarrow x@f$, element by element, in the space of `y`
 *   (Assign() of foundation.array).
 *
 * A device call may return before the work completes, as ParallelFor.
 * @param[in] x The source (read only).
 * @param[out] y The destination.
 * @return As Axpy().
 * @ingroup imce_foundation
 */
inline Launched Copy(const VectorView& x, const VectorView& y) noexcept {
  return Assign(y, x);
}

/**
 * @brief Exchanges the elements of `x` and `y`, in their space.
 *
 * `x` may be exactly `y` (nothing changes) or share no memory with it. A
 * device call may return before the work completes, as ParallelFor.
 * @param[in,out] x A vector.
 * @param[in,out] y A vector.
 * @return As Axpy().
 * @ingroup imce_foundation
 */
inline Launched Swap(const VectorView& x, const VectorView& y) noexcept {
  if (x.extents() != y.extents()) {
    return Launched(Status(ErrorCode::kShape,
                           "a vector operation needs vectors of equal size"));
  }
  if (internal_linalg::OverlapOtherwise(x, y)) {
    return Launched(Status(ErrorCode::kInvalidArgument,
                           "the vectors overlap without being the same "
                           "elements"));
  }
  const VectorView first = x;
  const VectorView second = y;
  return ParallelFor(first.space(), first.size(),
                     {first.elements(), second.elements()},
                     [=] IMCE_HOST_DEVICE(index_t i) {
                       const double value = first.AtLinear(i);
                       first.AtLinear(i) = second.AtLinear(i);
                       second.AtLinear(i) = value;
                     });
}

/**
 * @brief @f$x^T y = \sum_i x_i y_i@f$, evaluated in the space of `x`.
 *
 * Completes before it returns. The order of the additions is that of
 * ParallelReduce (ascending on the host, unspecified on the device), so
 * the rounded sum may differ between spaces.
 * @param[in] x A vector (read only).
 * @param[in] y A vector (read only).
 * @return The sum (0 for empty vectors); as TransformReduce():
 *   ErrorCode::kShape when the sizes differ, ErrorCode::kMemoryAccess when
 *   `y` is in another space, ErrorCode::kUnavailable for device vectors
 *   without the device.
 * @ingroup imce_foundation
 */
[[nodiscard]] inline Result<double> Dot(const VectorView& x,
                                        const VectorView& y) noexcept {
  return TransformReduce(internal_linalg::Product{}, x, y);
}

/**
 * @brief @f$\sum_i |x_i|@f$, evaluated in the space of `x`.
 *
 * Completes before it returns; the order of the additions is that of
 * Dot().
 * @param[in] x The vector (read only).
 * @return The sum (0 for an empty vector); as TransformReduce().
 * @ingroup imce_foundation
 */
[[nodiscard]] inline Result<double> Asum(const VectorView& x) noexcept {
  return TransformReduce(internal_linalg::AbsoluteValue{}, x);
}

/**
 * @brief The Euclidean norm @f$\|x\|_2@f$, evaluated in the space of `x`
 *   by one sequential pass that keeps a scaled sum of squares, so that the
 *   elements themselves are never squared.
 *
 * Each element is divided by the largest magnitude so far before it is
 * squared, so no square of an element overflows; a ratio that is very
 * small can still underflow when squared (its contribution is then lost,
 * as it is below the rounding of the sum). The result is the largest
 * magnitude times the square root of the scaled sum: near the largest
 * double, the rounding accumulated in the sum and the root can decide
 * between a finite result and infinity in either direction.
 *
 * Completes before it returns. The pass runs in ascending order in every
 * space, as one work item. A NaN element gives NaN; otherwise an infinite
 * element gives infinity.
 * @param[in] x The vector (read only).
 * @return The norm (0 for an empty vector); the failures of
 *   ParallelReduce (ErrorCode::kUnavailable for a device vector without
 *   the device).
 * @ingroup imce_foundation
 */
[[nodiscard]] inline Result<double> Nrm2(const VectorView& x) noexcept {
  const VectorView vector = x;
  return ParallelReduce(
      vector.space(), 1, {vector.elements()},
      [=] IMCE_HOST_DEVICE(index_t /*item*/) {
        double scale = 0.0;
        double sum = 1.0;
        for (index_t i = 0; i < vector.size(); ++i) {
          internal_linalg::AddScaledSquare(vector.AtLinear(i), scale, sum);
        }
        return scale == 0.0 ? 0.0 : scale * internal_linalg::SquareRoot(sum);
      });
}

/**
 * @brief The index of the first element of largest magnitude, evaluated
 *   in the space of `x` by one sequential pass.
 *
 * Completes before it returns. Ties give the smallest index. A NaN
 * element is never larger than the largest magnitude so far, so it is
 * skipped, except that a NaN first element is kept as the result (no
 * comparison with it succeeds).
 * @param[in] x The vector (read only).
 * @return The index, 0-based (-1 for an empty vector);
 *   ErrorCode::kOverflow when `x` has more than @f$2^{53}@f$ elements; the
 *   failures of ParallelReduce.
 * @ingroup imce_foundation
 */
[[nodiscard]] inline Result<index_t> Iamax(const VectorView& x) noexcept {
  if (x.size() > internal_linalg::kLargestIamaxSize) {
    return Status(ErrorCode::kOverflow,
                  "Iamax returns indices below 2^53 only");
  }
  const VectorView vector = x;
  Result<double> found = ParallelReduce(
      vector.space(), 1, {vector.elements()},
      [=] IMCE_HOST_DEVICE(index_t /*item*/) {
        if (vector.size() == 0) {
          return -1.0;
        }
        index_t largest = 0;
        double maximum = internal_linalg::Magnitude(vector.AtLinear(0));
        for (index_t i = 1; i < vector.size(); ++i) {
          const double magnitude =
              internal_linalg::Magnitude(vector.AtLinear(i));
          if (magnitude > maximum) {
            maximum = magnitude;
            largest = i;
          }
        }
        return static_cast<double>(largest);
      });
  if (!found.ok()) {
    return found.status();
  }
  return static_cast<index_t>(*found);
}

#ifdef __CUDACC__
}  // namespace device_compiled
#else
}  // namespace host_compiled
#endif

}  // namespace imce

#endif  // IMCE_FOUNDATION_LINALG_BLAS1_H_
