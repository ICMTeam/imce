// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Sum of complex views and of read-only views.
 *
 * Like the operations of element_wise.h, these templates are defined in the
 * inline namespace of the kind of translation unit (`device_compiled` under
 * the device compiler, `host_compiled` otherwise), because they call
 * TransformReduce(), whose definition differs between the two.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_ARRAY_SCALARS_SUMS_H_
#define IMCE_FOUNDATION_ARRAY_SCALARS_SUMS_H_

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/element_wise.h"
#include "imce/foundation/array/scalars/complex.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/annotations.h"
#include "imce/foundation/runtime/buffer.h"

namespace imce {

namespace internal_sums {

/**
 * @brief The real part as `double`.
 * @ingroup imce_foundation
 */
struct RealPart {
  /**
   * @brief The real part.
   * @tparam T The part type.
   * @param[in] z The number.
   * @return `Re(z)` as `double`.
   * @ingroup imce_foundation
   */
  template <RealScalar T>
  IMCE_HOST_DEVICE double operator()(const Complex<T>& z) const noexcept {
    return static_cast<double>(z.real());
  }
};

/**
 * @brief The imaginary part as `double`.
 * @ingroup imce_foundation
 */
struct ImagPart {
  /**
   * @brief The imaginary part.
   * @tparam T The part type.
   * @param[in] z The number.
   * @return `Im(z)` as `double`.
   * @ingroup imce_foundation
   */
  template <RealScalar T>
  IMCE_HOST_DEVICE double operator()(const Complex<T>& z) const noexcept {
    return static_cast<double>(z.imag());
  }
};

}  // namespace internal_sums

#ifdef __CUDACC__
inline namespace device_compiled {
#else
inline namespace host_compiled {
#endif

/**
 * @brief The sum of the elements of a complex view, each part summed as
 *   `double` by TransformReduce() in the view's space (two reductions, so
 *   the order of additions of each part is as unspecified as there).
 * @tparam T The part type, `float` or `double`.
 * @tparam Rank Number of dimensions.
 * @param[in] view The view.
 * @return The sum (0 when there are no elements); the failures of
 *   TransformReduce().
 * @ingroup imce_foundation
 */
template <RealScalar T, rank_t Rank>
[[nodiscard]] Result<Complex<double>> Sum(
    const ArrayView<Complex<T>, Rank>& view) noexcept {
  const Result<double> real = TransformReduce(internal_sums::RealPart{}, view);
  if (!real.ok()) {
    return real.status();
  }
  const Result<double> imag = TransformReduce(internal_sums::ImagPart{}, view);
  if (!imag.ok()) {
    return imag.status();
  }
  return Complex<double>(*real, *imag);
}

/**
 * @brief The sum of the elements of a read-only real view, as Sum() of an
 *   ArrayView.
 * @tparam T Element type, convertible to `double`.
 * @tparam Rank Number of dimensions.
 * @param[in] view The view.
 * @return As Sum() of an ArrayView.
 * @ingroup imce_foundation
 */
template <BufferElement T, rank_t Rank>
  requires requires(double& target, const T& element) {
    target = static_cast<double>(element);
  }
[[nodiscard]] Result<double> Sum(
    const ReadOnlyArrayView<T, Rank>& view) noexcept {
  return Sum(internal_read_only_view::Underlying(view));
}

/**
 * @brief The sum of the elements of a read-only complex view, as Sum() of
 *   a complex ArrayView.
 * @tparam T The part type.
 * @tparam Rank Number of dimensions.
 * @param[in] view The view.
 * @return As Sum() of a complex ArrayView.
 * @ingroup imce_foundation
 */
template <RealScalar T, rank_t Rank>
[[nodiscard]] Result<Complex<double>> Sum(
    const ReadOnlyArrayView<Complex<T>, Rank>& view) noexcept {
  return Sum(internal_read_only_view::Underlying(view));
}

#ifdef __CUDACC__
}  // namespace device_compiled
#else
}  // namespace host_compiled
#endif

}  // namespace imce

#endif  // IMCE_FOUNDATION_ARRAY_SCALARS_SUMS_H_
