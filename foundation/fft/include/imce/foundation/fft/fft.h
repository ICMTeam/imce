// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Discrete Fourier transforms of complex and real arrays of rank 1
 *   to 3 and any extents, on the host and on the device: Fft() (complex to
 *   complex), RealFft() (real to half-spectrum) and InverseRealFft()
 *   (half-spectrum to real).
 *
 * **Definitions.** For extents @f$n_0, \ldots, n_{R-1}@f$ the forward
 * transform is
 * @f[ X_{k} = \sum_{j} x_{j} \prod_{d < R}
 *     e^{-2 \pi i j_d k_d / n_d}, @f]
 * the sum over every multi-index @f$j@f$ of the extents, and the backward
 * transform has the exponent @f$+2 \pi i j_d k_d / n_d@f$. Neither is
 * scaled: the backward transform of the forward transform is
 * @f$n_0 \cdots n_{R-1}@f$ times the input (the convention of FFTW).
 * RealFft() gives the elements @f$k_0 \le \lfloor n_0 / 2 \rfloor@f$ of
 * the forward transform of a real array, the others following from
 * @f$X_{k} = \overline{X_{(-k) \bmod n}}@f$. InverseRealFft() gives the
 * real part of the backward transform of the Hermitian extension
 * @f$Y@f$ of its input @f$Z@f$: @f$Y_k = Z_k@f$ for
 * @f$k_0 \le \lfloor n_0 / 2 \rfloor@f$ and
 * @f$Y_k = \overline{Z_{(-k) \bmod n}}@f$ otherwise. That real part is
 * the backward transform of the Hermitian part
 * @f$H_k = (Y_k + \overline{Y_{(-k) \bmod n}}) / 2@f$ of @f$Y@f$, which
 * differs from @f$Y@f$ only in the planes @f$k_0 = 0@f$ and, for even
 * @f$n_0@f$, @f$k_0 = n_0 / 2@f$; InverseRealFft() forms @f$H@f$ there
 * first and transforms @f$H@f$, so the parts a Hermitian spectrum cannot
 * have (the imaginary part of @f$Z_0@f$, or opposite values at
 * @f$k@f$ and @f$-k@f$ in those planes) do not enter the arithmetic.
 *
 * **Translation units.** As the primitives of parallel.h, the routines and
 * their engine are defined in the inline namespace of the kind of
 * translation unit (`device_compiled` under the device compiler,
 * `host_compiled` otherwise): a host-compiled translation unit refuses
 * device operands with ErrorCode::kUnavailable, and the linker cannot use
 * its definitions for a call from a translation unit of the device
 * compiler.
 *
 * **Algorithm.** Each dimension is transformed in turn by the mixed-radix
 * Stockham algorithm (radices 2 to 31), or, for an extent with a prime
 * factor above 31, by Bluestein's algorithm with a power-of-two length
 * (fft_internal.h). The real transforms use the complex transform of the
 * real input. In this IMCE implementation the host and the device run the
 * same operations; they may differ where a compiler contracts a product
 * and a sum into a fused multiply-add. Every call computes its tables of
 * roots on the host and completes before it returns. With the FFTW or
 * cuFFT provider built in and selected for the space of the operands
 * (fft_provider.h), that provider computes the transform along each
 * dimension instead.
 *
 * **Accuracy.** The algorithms are backward stable: the error of the
 * computed transform is a small multiple of the unit roundoff times the
 * norm of the exact one, growing with the logarithm of the length
 * (Higham, *Accuracy and Stability of Numerical Algorithms*, 2nd ed.,
 * section 24.1). The tests of the module state the tolerances they check.
 * The numeric domain is that of `docs/OS.md`, applied to each real
 * number the arithmetic takes as input (each element of a real array, the
 * real and the imaginary part of each complex element): zero or of
 * magnitude in @f$[2^{-500}, 2^{500}]@f$ (double) and
 * @f$[2^{-60}, 2^{60}]@f$ (float). The elements are not scanned, and
 * outside the domain the result is unspecified but memory-safe.
 *
 * **Operands.** The input and the output may be any views (any layout)
 * in the same space; they may share memory, since the input is read
 * completely before the output is written.
 *
 * **Refusals.** Each routine checks its arguments first and refuses,
 * writing nothing: with ErrorCode::kInvalidArgument, a direction outside
 * its enumerators; with ErrorCode::kShape, extents that do not agree (and,
 * for the real transforms, a real first extent of 0); with
 * ErrorCode::kMemoryAccess, operands in different spaces; with
 * ErrorCode::kOverflow, an extent above @f$2^{40}@f$ or more than
 * @f$2^{59}@f$ elements; with ErrorCode::kUnavailable, device operands
 * without the device or in a translation unit not compiled by the device
 * compiler. A call may also return the failure of an allocation or of a
 * device launch (ErrorCode::kAllocation, ErrorCode::kProvider).
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_FFT_FFT_H_
#define IMCE_FOUNDATION_FFT_FFT_H_

#include <cstdint>
#include <type_traits>
#include <utility>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/scalars/complex.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/fft/fft_internal.h"
#include "imce/foundation/fft/fft_provider.h"
#include "imce/foundation/runtime/annotations.h"
#include "imce/foundation/runtime/device.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/runtime/parallel.h"

namespace imce {

/**
 * @brief The sign of the exponent of a discrete Fourier transform.
 * @ingroup imce_foundation
 */
enum class FftDirection : std::uint8_t {
  kForward,   ///< @f$X_k = \sum_j x_j e^{-2 \pi i j k / n}@f$.
  kBackward,  ///< @f$x_j = \sum_k X_k e^{+2 \pi i j k / n}@f$ (no 1/n).
};

/**
 * @brief The ranks the transforms accept: 1, 2 and 3.
 * @ingroup imce_foundation
 */
template <rank_t Rank>
concept FftRank = Rank >= 1 && Rank <= 3;

#ifdef __CUDACC__
inline namespace device_compiled {
#else
inline namespace host_compiled {
#endif

namespace internal_fft {

/**
 * @brief The coordinates of element `linear` of `extents`, first index
 *   fastest, in a rank-3 array (unused coordinates 0).
 * @tparam Rank The rank.
 * @param[in] extents The extents.
 * @param[in] linear The number of the element.
 * @param[out] k The coordinates.
 * @ingroup imce_foundation
 */
template <rank_t Rank>
IMCE_HOST_DEVICE inline void Coordinates(const Extents<Rank>& extents,
                                         index_t linear,
                                         index_t (&k)[3]) noexcept {
  k[0] = 0;
  k[1] = 0;
  k[2] = 0;
  for (rank_t d = 0; d < Rank; ++d) {
    const index_t n = extents.extent(d);
    k[d] = linear % n;
    linear /= n;
  }
}

/**
 * @brief The element of a view at rank-3 coordinates.
 * @tparam View An ArrayView or ReadOnlyArrayView.
 * @tparam Rank Its rank.
 * @param[in] view The view.
 * @param[in] k The coordinates (those past the rank ignored).
 * @return A reference to the element.
 * @ingroup imce_foundation
 */
template <rank_t Rank, class View>
IMCE_HOST_DEVICE inline decltype(auto) Element(const View& view,
                                               const index_t (&k)[3]) noexcept {
  if constexpr (Rank == 1) {
    return view(k[0]);
  } else if constexpr (Rank == 2) {
    return view(k[0], k[1]);
  } else {
    return view(k[0], k[1], k[2]);
  }
}

/**
 * @brief The checks shared by the transforms: direction, spaces, extents
 *   and the device.
 * @tparam In The input view.
 * @tparam Out The output view.
 * @param[in] direction The direction (checked when `check_direction`).
 * @param[in] check_direction Whether to check it.
 * @param[in] in The input.
 * @param[in] out The output.
 * @param[in] full The full (complex) extents of the transform.
 * @param[in] shape OK, or the refusal of the extents.
 * @return OK or the refusal of fft.h.
 * @ingroup imce_foundation
 */
template <class In, class Out, rank_t Rank>
[[nodiscard]] Status CheckOperands(FftDirection direction, bool check_direction,
                                   const In& in, const Out& out,
                                   const Extents<Rank>& full,
                                   const Status& shape) noexcept {
  if (check_direction && direction != FftDirection::kForward &&
      direction != FftDirection::kBackward) {
    return Status(ErrorCode::kInvalidArgument,
                  "a transform direction must be kForward or kBackward");
  }
  if (in.space() != out.space()) {
    return Status(ErrorCode::kMemoryAccess,
                  "the input and the output of a transform must be in the "
                  "same space");
  }
  if (!shape.ok()) {
    return shape;
  }
  Status lengths = CheckLengths(full);
  if (!lengths.ok()) {
    return lengths;
  }
  return CheckDevice(out.space());
}

/**
 * @brief Whether two extents are equal.
 * @tparam Rank The rank.
 * @param[in] a The first.
 * @param[in] b The second.
 * @return Whether every extent agrees.
 * @ingroup imce_foundation
 */
template <rank_t Rank>
[[nodiscard]] bool SameExtents(const Extents<Rank>& a,
                               const Extents<Rank>& b) noexcept {
  for (rank_t d = 0; d < Rank; ++d) {
    if (a.extent(d) != b.extent(d)) {
      return false;
    }
  }
  return true;
}

/**
 * @brief The refusal of extents that do not agree.
 * @return ErrorCode::kShape.
 * @ingroup imce_foundation
 */
[[nodiscard]] inline Status ShapeRefusal() noexcept {
  return Status(ErrorCode::kShape,
                "the extents of the input and the output of a transform do "
                "not agree");
}

/**
 * @brief Whether a real/half-spectrum pair of extents agrees: the half
 *   has @f$\lfloor n_0/2 \rfloor + 1@f$ in dimension 0 and the same
 *   extents elsewhere, and @f$n_0 \ge 1@f$.
 * @tparam Rank The rank.
 * @param[in] real The real extents.
 * @param[in] half The half-spectrum extents.
 * @return OK or ErrorCode::kShape.
 * @ingroup imce_foundation
 */
template <rank_t Rank>
[[nodiscard]] Status CheckHalf(const Extents<Rank>& real,
                               const Extents<Rank>& half) noexcept {
  if (real.extent(0) < 1) {
    return Status(ErrorCode::kShape,
                  "a real transform needs a first extent of at least 1");
  }
  if (half.extent(0) != (real.extent(0) / 2) + 1) {
    return ShapeRefusal();
  }
  for (rank_t d = 1; d < Rank; ++d) {
    if (real.extent(d) != half.extent(d)) {
      return ShapeRefusal();
    }
  }
  return Status::Ok();
}

}  // namespace internal_fft

/**
 * @brief The discrete Fourier transform of a complex array of rank 1 to 3
 *   in the given direction, unscaled (see the file).
 * @tparam R float or double.
 * @tparam Rank 1, 2 or 3.
 * @param[in] direction kForward or kBackward.
 * @param[in] in The input, of any extents.
 * @param[out] out The transform, of the extents of `in`, in its space.
 * @return OK, or the refusal or failure described in the file.
 * @ingroup imce_foundation
 */
template <RealScalar R, rank_t Rank>
  requires FftRank<Rank>
[[nodiscard]] Status Fft(
    FftDirection direction,
    const std::type_identity_t<ReadOnlyArrayView<Complex<R>, Rank>>& in,
    const ArrayView<Complex<R>, Rank>& out) noexcept {
  Status checked = internal_fft::CheckOperands(
      direction, true, in, out, out.extents(),
      internal_fft::SameExtents(in.extents(), out.extents())
          ? Status::Ok()
          : internal_fft::ShapeRefusal());
  if (!checked.ok()) {
    return checked;
  }
  const index_t total = out.size();
  if (total == 0) {
    return Status::Ok();
  }
  const MemorySpace space = out.space();
  const FftProvider provider = SelectedFftProvider(space);
  Result<Array<Complex<R>, 1>> work =
      internal_fft::Make<Complex<R>>(space, total);
  if (!work.ok()) {
    return work.status();
  }
  Complex<R>* w = work->view().data();
  const ReadOnlyArrayView<Complex<R>, Rank> source = in;
  Status status =
      ParallelFor(space, total, {}, [=] IMCE_HOST_DEVICE(index_t i) {
        w[i] = source.AtLinear(i);
      }).status();
  if (status.ok()) {
    internal_fft::Keep(status, internal_fft::TransformAll<R, Rank>(
                                   provider, space, w, out.extents(),
                                   direction == FftDirection::kBackward));
  }
  if (status.ok()) {
    const ArrayView<Complex<R>, Rank> target = out;
    internal_fft::Keep(
        status, ParallelFor(space, total, {}, [=] IMCE_HOST_DEVICE(index_t i) {
                  target.AtLinear(i) = w[i];
                }).status());
  }
  internal_fft::Keep(status, Fence(space));
  return status;
}

/**
 * @brief The forward transform of a real array of rank 1 to 3: the
 *   elements @f$k_0 \le \lfloor n_0/2 \rfloor@f$ of its complex transform
 *   (see the file).
 * @tparam R float or double.
 * @tparam Rank 1, 2 or 3.
 * @param[in] in The real input, @f$n_0 \ge 1@f$.
 * @param[out] out The half-spectrum, of extents
 *   @f$(\lfloor n_0/2 \rfloor + 1, n_1, \ldots)@f$, in the space of `in`.
 * @return OK, or the refusal or failure described in the file.
 * @ingroup imce_foundation
 */
template <RealScalar R, rank_t Rank>
  requires FftRank<Rank>
[[nodiscard]] Status RealFft(
    const std::type_identity_t<ReadOnlyArrayView<R, Rank>>& in,
    const ArrayView<Complex<R>, Rank>& out) noexcept {
  Status checked = internal_fft::CheckOperands(
      FftDirection::kForward, false, in, out, in.extents(),
      internal_fft::CheckHalf(in.extents(), out.extents()));
  if (!checked.ok()) {
    return checked;
  }
  const index_t total = in.size();
  if (total == 0) {
    return Status::Ok();
  }
  const MemorySpace space = out.space();
  const FftProvider provider = SelectedFftProvider(space);
  Result<Array<Complex<R>, 1>> work =
      internal_fft::Make<Complex<R>>(space, total);
  if (!work.ok()) {
    return work.status();
  }
  Complex<R>* w = work->view().data();
  const ReadOnlyArrayView<R, Rank> source = in;
  Status status =
      ParallelFor(space, total, {}, [=] IMCE_HOST_DEVICE(index_t i) {
        w[i] = Complex<R>(source.AtLinear(i), R{0});
      }).status();
  const Extents<Rank> full = in.extents();
  if (status.ok()) {
    internal_fft::Keep(status, internal_fft::TransformAll<R, Rank>(
                                   provider, space, w, full, false));
  }
  if (status.ok()) {
    const ArrayView<Complex<R>, Rank> target = out;
    const Extents<Rank> outs = out.extents();
    internal_fft::Keep(
        status,
        ParallelFor(space, out.size(), {}, [=] IMCE_HOST_DEVICE(index_t i) {
          index_t k[3];
          internal_fft::Coordinates(outs, i, k);
          index_t at = k[Rank - 1];
          for (rank_t d = Rank - 1; d > 0; --d) {
            at = (at * full.extent(d - 1)) + k[d - 1];
          }
          target.AtLinear(i) = w[at];
        }).status());
  }
  internal_fft::Keep(status, Fence(space));
  return status;
}

/**
 * @brief The real part of the backward transform of the Hermitian
 *   extension of a half-spectrum, unscaled (see the file).
 * @tparam R float or double.
 * @tparam Rank 1, 2 or 3.
 * @param[in] in The half-spectrum, of extents
 *   @f$(\lfloor n_0/2 \rfloor + 1, n_1, \ldots)@f$.
 * @param[out] out The real result, of extents
 *   @f$(n_0, n_1, \ldots)@f$, @f$n_0 \ge 1@f$, in the space of `in`.
 * @return OK, or the refusal or failure described in the file.
 * @ingroup imce_foundation
 */
template <RealScalar R, rank_t Rank>
  requires FftRank<Rank>
[[nodiscard]] Status InverseRealFft(
    const std::type_identity_t<ReadOnlyArrayView<Complex<R>, Rank>>& in,
    const ArrayView<R, Rank>& out) noexcept {
  Status checked = internal_fft::CheckOperands(
      FftDirection::kBackward, false, in, out, out.extents(),
      internal_fft::CheckHalf(out.extents(), in.extents()));
  if (!checked.ok()) {
    return checked;
  }
  const index_t total = out.size();
  if (total == 0) {
    return Status::Ok();
  }
  const MemorySpace space = out.space();
  const FftProvider provider = SelectedFftProvider(space);
  Result<Array<Complex<R>, 1>> work =
      internal_fft::Make<Complex<R>>(space, total);
  if (!work.ok()) {
    return work.status();
  }
  Complex<R>* w = work->view().data();
  const ReadOnlyArrayView<Complex<R>, Rank> source = in;
  const Extents<Rank> full = out.extents();
  Status status =
      ParallelFor(space, total, {}, [=] IMCE_HOST_DEVICE(index_t i) {
        index_t k[3];
        internal_fft::Coordinates(full, i, k);
        // m = (-k) mod n, the conjugate partner of k.
        index_t m[3] = {0, 0, 0};
        for (rank_t d = 0; d < Rank; ++d) {
          const index_t n = full.extent(d);
          m[d] = k[d] == 0 ? 0 : n - k[d];
        }
        const index_t n0 = full.extent(0);
        if (k[0] == 0 || 2 * k[0] == n0) {
          // A self-conjugate plane: the Hermitian part of Z there.
          const Complex<R> a = internal_fft::Element<Rank>(source, k);
          const Complex<R> b = Conj(internal_fft::Element<Rank>(source, m));
          w[i] = (a + b) * R{0.5};
        } else if (k[0] <= n0 / 2) {
          w[i] = internal_fft::Element<Rank>(source, k);
        } else {
          w[i] = Conj(internal_fft::Element<Rank>(source, m));
        }
      }).status();
  if (status.ok()) {
    internal_fft::Keep(status, internal_fft::TransformAll<R, Rank>(
                                   provider, space, w, full, true));
  }
  if (status.ok()) {
    const ArrayView<R, Rank> target = out;
    internal_fft::Keep(
        status, ParallelFor(space, total, {}, [=] IMCE_HOST_DEVICE(index_t i) {
                  target.AtLinear(i) = w[i].real();
                }).status());
  }
  internal_fft::Keep(status, Fence(space));
  return status;
}

#ifdef __CUDACC__
}  // namespace device_compiled
#else
}  // namespace host_compiled
#endif

}  // namespace imce

#endif  // IMCE_FOUNDATION_FFT_FFT_H_
