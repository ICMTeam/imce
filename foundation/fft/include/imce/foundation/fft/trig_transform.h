// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Discrete cosine and sine transforms of types I to IV
 *   (TrigTransform()) of real arrays of rank 1 to 3, along every dimension,
 *   on the host and on the device.
 *
 * **Definitions.** Along a dimension of extent @f$n@f$ the transforms are
 * those of FFTW (REDFT00, REDFT10, REDFT01, REDFT11, RODFT00, RODFT10,
 * RODFT01 and RODFT11), unscaled, with sums over @f$j@f$ from 0 to
 * @f$n - 1@f$ unless stated:
 *
 * | Kind | @f$Y_k@f$ |
 * |---|---|
 * | kDct1 (@f$n \ge 2@f$) | @f$x_0 + (-1)^k x_{n-1} + 2 \sum_{j=1}^{n-2} x_j
 * \cos(\pi j k / (n-1))@f$ | | kDct2 | @f$2 \sum_j x_j \cos(\pi (j + 1/2) k /
 * n)@f$ | | kDct3 | @f$x_0 + 2 \sum_{j=1}^{n-1} x_j \cos(\pi j (k + 1/2) /
 * n)@f$ | | kDct4 | @f$2 \sum_j x_j \cos(\pi (j + 1/2)(k + 1/2) / n)@f$ | |
 * kDst1 | @f$2 \sum_j x_j \sin(\pi (j + 1)(k + 1) / (n + 1))@f$ | | kDst2 |
 * @f$2 \sum_j x_j \sin(\pi (j + 1/2)(k + 1) / n)@f$ | | kDst3 | @f$(-1)^k
 * x_{n-1} + 2 \sum_{j=0}^{n-2} x_j \sin(\pi (j + 1)(k + 1/2) / n)@f$ | | kDst4
 * | @f$2 \sum_j x_j \sin(\pi (j + 1/2)(k + 1/2) / n)@f$ |
 *
 * A transform of rank 2 or 3 applies the one-dimensional transform of the
 * kind along each dimension in turn. The inverse of kDct2 is kDct3 and
 * that of kDst2 is kDst3, each up to the factor @f$2n@f$; kDct4 and kDst4
 * are their own inverses up to @f$2n@f$, kDct1 up to @f$2(n-1)@f$ and
 * kDst1 up to @f$2(n+1)@f$ (per dimension, the factors multiplying).
 *
 * **Algorithm.** Along each dimension the transform is read off one
 * complex transform (fft.h, fft_internal.h) of length @f$L@f$ (@f$2(n-1)@f$
 * for kDct1, @f$2(n+1)@f$ for kDst1, @f$2n@f$ otherwise) of the input
 * multiplied by fixed factors and padded with zeros: with
 * @f$\theta = \pi / (2n)@f$, @f$Y_k@f$ is the real part (cosine) or minus
 * the imaginary part (sine) of a factor times element @f$k@f$ or
 * @f$k + 1@f$ of that transform, as `MakeFactors()` lists. The factors
 * are roots of unity computed as in fft_internal.h; the complex
 * transform is computed by the provider selected for the space of the
 * operands (fft_provider.h). Every call completes before it returns.
 *
 * **Accuracy and domain.** As in fft.h: backward stable, on the numeric
 * domain of `docs/OS.md`, the elements not scanned.
 *
 * **Refusals.** As in fft.h, with ErrorCode::kInvalidArgument for a kind
 * outside its enumerators and ErrorCode::kShape for extents of the input
 * and the output that differ and, for kDct1, for an extent of 1 (the
 * transform needs @f$n \ge 2@f$). The input and the output may share
 * memory.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_FFT_TRIG_TRANSFORM_H_
#define IMCE_FOUNDATION_FFT_TRIG_TRANSFORM_H_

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
#include "imce/foundation/fft/fft.h"
#include "imce/foundation/fft/fft_internal.h"
#include "imce/foundation/fft/fft_provider.h"
#include "imce/foundation/runtime/annotations.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/runtime/parallel.h"

namespace imce {

/**
 * @brief The kind of a discrete cosine or sine transform (see the file).
 * @ingroup imce_foundation
 */
enum class TrigKind : std::uint8_t {
  kDct1,  ///< DCT-I (FFTW REDFT00).
  kDct2,  ///< DCT-II (REDFT10).
  kDct3,  ///< DCT-III (REDFT01).
  kDct4,  ///< DCT-IV (REDFT11).
  kDst1,  ///< DST-I (RODFT00).
  kDst2,  ///< DST-II (RODFT10).
  kDst3,  ///< DST-III (RODFT01).
  kDst4,  ///< DST-IV (RODFT11).
};

#ifdef __CUDACC__
inline namespace device_compiled {
#else
inline namespace host_compiled {
#endif

namespace internal_fft {

/**
 * @brief How one kind is read off a complex transform of length `length`:
 *   @f$u_{j + \mathrm{shift}} = \mathrm{pre}_j x_j@f$ (zero elsewhere),
 *   @f$Y_k = \mathrm{Re}@f$ (cosine) or @f$-\mathrm{Im}@f$ (sine) of
 *   @f$\mathrm{post}_k U_{k + \mathrm{offset}}@f$.
 * @tparam R float or double.
 * @ingroup imce_foundation
 */
template <RealScalar R>
struct TrigFactors {
  index_t length = 0;         ///< L.
  index_t shift = 0;          ///< Where x_0 goes.
  index_t offset = 0;         ///< Which element gives Y_0.
  bool sine = false;          ///< Whether to take minus the imaginary part.
  Array<Complex<R>, 1> pre;   ///< n factors on the input.
  Array<Complex<R>, 1> post;  ///< n factors on the output.
};

/**
 * @brief Whether `kind` is one of the enumerators.
 * @param[in] kind The kind.
 * @return Whether it is.
 * @ingroup imce_foundation
 */
[[nodiscard]] constexpr bool KnownKind(TrigKind kind) noexcept {
  return static_cast<std::uint8_t>(kind) <=
         static_cast<std::uint8_t>(TrigKind::kDst4);
}

/**
 * @brief The factors of `kind` for extent `n` (with @f$\theta = \pi/(2n)@f$,
 *   @f$c_j@f$ 1 at the ends named and 2 elsewhere):
 *   kDct1 @f$L = 2(n-1)@f$, pre @f$c_j@f$ (1 at 0 and n-1), post 1;
 *   kDct2 pre 2, post @f$e^{-i \theta k}@f$;
 *   kDct3 pre @f$c_j e^{-i \theta j}@f$ (1 at 0), post 1;
 *   kDct4 pre @f$2 e^{-i \theta j}@f$, post @f$e^{-i \theta (k + 1/2)}@f$;
 *   kDst1 @f$L = 2(n+1)@f$, shift 1, pre 2, offset 1, post 1;
 *   kDst2 pre 2, offset 1, post @f$e^{-i \theta (k+1)}@f$;
 *   kDst3 shift 1, pre @f$c_j e^{-i \theta (j+1)}@f$ (1 at n-1), post 1;
 *   kDst4 as kDct4; the others have @f$L = 2n@f$, shift and offset 0.
 * @tparam R float or double.
 * @param[in] kind The kind.
 * @param[in] n The extent, at least 1 (2 for kDct1).
 * @param[in] space The space of the data.
 * @return The factors, or the failure of an allocation or a copy.
 * @ingroup imce_foundation
 */
template <RealScalar R>
[[nodiscard]] Result<TrigFactors<R>> MakeFactors(TrigKind kind, index_t n,
                                                 MemorySpace space) noexcept {
  TrigFactors<R> f;
  f.length = 2 * n;
  f.sine = kind == TrigKind::kDst1 || kind == TrigKind::kDst2 ||
           kind == TrigKind::kDst3 || kind == TrigKind::kDst4;
  Result<Array<Complex<R>, 1>> pre = Make<Complex<R>>(MemorySpace::kHost, n);
  Result<Array<Complex<R>, 1>> post = Make<Complex<R>>(MemorySpace::kHost, n);
  if (!pre.ok()) {
    return pre.status();
  }
  if (!post.ok()) {
    return post.status();
  }
  Complex<R>* a = pre->view().data();
  Complex<R>* b = post->view().data();
  const index_t quarter = 4 * n;  // e^{-i theta j} = root j of 4n
  for (index_t j = 0; j < n; ++j) {
    a[j] = Complex<R>(R{2});
    b[j] = Complex<R>(R{1});
    switch (kind) {
      case TrigKind::kDct1:
        if (j == 0 || j == n - 1) {
          a[j] = Complex<R>(R{1});
        }
        break;
      case TrigKind::kDct2:
        b[j] = RootOf<R>(j, quarter);
        break;
      case TrigKind::kDct3:
        a[j] =
            RootOf<R>(j, quarter) * Complex<R>(static_cast<R>(j == 0 ? 1 : 2));
        break;
      case TrigKind::kDct4:
      case TrigKind::kDst4:
        a[j] = RootOf<R>(j, quarter) * Complex<R>(R{2});
        b[j] = RootOf<R>((2 * j) + 1, 2 * quarter);
        break;
      case TrigKind::kDst1:
        break;
      case TrigKind::kDst2:
        b[j] = RootOf<R>(j + 1, quarter);
        break;
      default:  // kDst3
        a[j] = RootOf<R>(j + 1, quarter) *
               Complex<R>(static_cast<R>(j == n - 1 ? 1 : 2));
        break;
    }
  }
  if (kind == TrigKind::kDct1) {
    f.length = 2 * (n - 1);
  } else if (kind == TrigKind::kDst1) {
    f.length = 2 * (n + 1);
    f.shift = 1;
    f.offset = 1;
  } else if (kind == TrigKind::kDst2) {
    f.offset = 1;
  } else if (kind == TrigKind::kDst3) {
    f.shift = 1;
  }
  Result<Array<Complex<R>, 1>> pre_moved = ToSpaceOf(std::move(*pre), space);
  Result<Array<Complex<R>, 1>> post_moved = ToSpaceOf(std::move(*post), space);
  if (!pre_moved.ok()) {
    return pre_moved.status();
  }
  if (!post_moved.ok()) {
    return post_moved.status();
  }
  f.pre = std::move(pre_moved).value();
  f.post = std::move(post_moved).value();
  return f;
}

/**
 * @brief The transform of `kind` along dimension `d` of a contiguous real
 *   work array (first index fastest), in place.
 * @tparam R float or double.
 * @tparam Rank The rank.
 * @param[in] provider The provider of the complex line transforms
 *   (fft_provider.h).
 * @param[in] space The space.
 * @param[in,out] work The data.
 * @param[in] extents The extents, each at least 1 (2 for kDct1).
 * @param[in] d The dimension.
 * @param[in] kind The kind.
 * @return OK, or the first failure.
 * @ingroup imce_foundation
 */
template <RealScalar R, rank_t Rank>
[[nodiscard]] Status TrigAlong(FftProvider provider, MemorySpace space, R* work,
                               const Extents<Rank>& extents, rank_t d,
                               TrigKind kind) noexcept {
  const index_t n = extents.extent(d);
  index_t inner = 1;
  index_t outer = 1;
  Around(extents, d, inner, outer);
  Result<TrigFactors<R>> factors = MakeFactors<R>(kind, n, space);
  if (!factors.ok()) {
    return factors.status();
  }
  const index_t length = factors->length;
  const index_t total = length * inner * outer;
  Result<Array<Complex<R>, 1>> buffer = Make<Complex<R>>(space, total);
  if (!buffer.ok()) {
    return buffer.status();
  }
  Complex<R>* u = buffer->view().data();
  const Complex<R>* pre = factors->pre.view().data();
  const Complex<R>* post = factors->post.view().data();
  const index_t shift = factors->shift;
  const index_t offset = factors->offset;
  const bool sine = factors->sine;
  const index_t block = n * inner;
  const index_t long_block = length * inner;
  Status status =
      ParallelFor(space, total, {}, [=] IMCE_HOST_DEVICE(index_t i) {
        const index_t o = i / long_block;
        const index_t rest = i % long_block;
        const index_t q = rest % inner;
        const index_t j = (rest / inner) - shift;
        if (j >= 0 && j < n) {
          u[i] = pre[j] * Complex<R>(work[(o * block) + q + (inner * j)]);
        } else {
          u[i] = Complex<R>();
        }
      }).status();
  bool served = false;
  if (status.ok()) {
    Keep(status, internal_fft_provider::Lines(provider, space, u, length, inner,
                                              outer, false, &served));
  }
  if (status.ok() && !served) {
    Result<LinePlan<R>> plan = MakePlan<R>(length, space);
    if (plan.ok()) {
      Keep(status, TransformLines<R>(space, u, *plan, inner, outer, false));
    } else {
      Keep(status, plan.status());
    }
  }
  if (status.ok()) {
    Keep(status,
         ParallelFor(space, n * inner * outer, {},
                     [=] IMCE_HOST_DEVICE(index_t i) {
                       const index_t o = i / block;
                       const index_t rest = i % block;
                       const index_t q = rest % inner;
                       const index_t k = rest / inner;
                       const Complex<R> v =
                           post[k] *
                           u[(o * long_block) + q + (inner * (k + offset))];
                       work[i] = sine ? -v.imag() : v.real();
                     })
             .status());
  }
  Keep(status, Fence(space));
  return status;
}

}  // namespace internal_fft

/**
 * @brief The discrete cosine or sine transform of `kind` of a real array
 *   of rank 1 to 3, along every dimension, unscaled (see the file).
 * @tparam R float or double.
 * @tparam Rank 1, 2 or 3.
 * @param[in] kind The kind.
 * @param[in] in The input.
 * @param[out] out The transform, of the extents of `in`, in its space.
 * @return OK, or the refusal or failure described in the file.
 * @ingroup imce_foundation
 */
template <RealScalar R, rank_t Rank>
  requires FftRank<Rank>
[[nodiscard]] Status TrigTransform(
    TrigKind kind, const std::type_identity_t<ReadOnlyArrayView<R, Rank>>& in,
    const ArrayView<R, Rank>& out) noexcept {
  if (!internal_fft::KnownKind(kind)) {
    return Status(ErrorCode::kInvalidArgument,
                  "a trigonometric transform kind must be one of TrigKind");
  }
  Status shape = internal_fft::SameExtents(in.extents(), out.extents())
                     ? Status::Ok()
                     : internal_fft::ShapeRefusal();
  if (shape.ok() && kind == TrigKind::kDct1) {
    for (rank_t d = 0; d < Rank; ++d) {
      if (out.extent(d) == 1) {
        static_cast<void>(shape =
                              Status(ErrorCode::kShape,
                                     "a DCT-I needs extents of at least 2"));
        break;
      }
    }
  }
  Status checked = internal_fft::CheckOperands(FftDirection::kForward, false,
                                               in, out, out.extents(), shape);
  if (!checked.ok()) {
    return checked;
  }
  const index_t total = out.size();
  if (total == 0) {
    return Status::Ok();
  }
  const MemorySpace space = out.space();
  const FftProvider provider = SelectedFftProvider(space);
  Result<Array<R, 1>> work = internal_fft::Make<R>(space, total);
  if (!work.ok()) {
    return work.status();
  }
  R* w = work->view().data();
  const ReadOnlyArrayView<R, Rank> source = in;
  Status status =
      ParallelFor(space, total, {}, [=] IMCE_HOST_DEVICE(index_t i) {
        w[i] = source.AtLinear(i);
      }).status();
  for (rank_t d = 0; d < Rank && status.ok(); ++d) {
    internal_fft::Keep(status, internal_fft::TrigAlong<R, Rank>(
                                   provider, space, w, out.extents(), d, kind));
  }
  if (status.ok()) {
    const ArrayView<R, Rank> target = out;
    internal_fft::Keep(
        status, ParallelFor(space, total, {}, [=] IMCE_HOST_DEVICE(index_t i) {
                  target.AtLinear(i) = w[i];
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

#endif  // IMCE_FOUNDATION_FFT_TRIG_TRANSFORM_H_
