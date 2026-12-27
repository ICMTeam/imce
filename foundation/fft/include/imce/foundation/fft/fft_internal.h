// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief The engine behind fft.h and trig_transform.h (not a public
 *   interface): tables of roots of unity, the mixed-radix Stockham
 *   transform along one dimension of a work array, Bluestein's algorithm
 *   for lengths with a large prime factor, and the checks the public
 *   routines share.
 *
 * **Work arrays.** A transform copies its input into a contiguous work
 * array of `size` elements numbered with the first index fastest. A
 * transform along dimension @f$d@f$ of extent @f$n@f$ sees the work array
 * as `outer` blocks of @f$n \cdot s@f$ elements, @f$s@f$ the product of
 * the extents before @f$d@f$; element @f$j@f$ of line @f$q < s@f$ of
 * block @f$o@f$ is at @f$q + s (j + n o)@f$.
 *
 * **Stockham stages.** With @f$n = p_1 p_2 \cdots p_t@f$, stage @f$i@f$
 * takes a problem of length @f$N@f$ and stride @f$S@f$ (first @f$N = n@f$,
 * @f$S = s@f$), with @f$m = N / p_i@f$, and for each @f$q < S@f$ and
 * @f$r < m@f$ writes
 * @f$y_{q + S (p_i r + t)} = \omega_N^{r t} \sum_{l < p_i}
 * x_{q + S (r + l m)} \omega_{p_i}^{l t}@f$ for @f$t < p_i@f$, with
 * @f$\omega_N = e^{\mp 2 \pi i / N}@f$; the next stage has length
 * @f$m@f$ and stride @f$S p_i@f$. After the last stage the transform of
 * line @f$q@f$ is at @f$q + s k@f$ in natural order (decimation in
 * frequency; Van Loan, *Computational Frameworks for the Fast Fourier
 * Transform*, SIAM 1992, section 1.7). Every root @f$\omega_N^e@f$ is
 * entry @f$e n / N@f$ of one table of @f$\omega_n^k@f$, @f$k < n@f$.
 *
 * **Bluestein.** A length whose largest prime factor exceeds
 * kLargestRadix is transformed as the cyclic convolution of length
 * @f$M@f$, the smallest power of two at least @f$2n - 1@f$, of
 * @f$a_j = x_j c_j@f$ and @f$b_l = \bar c_l@f$ (@f$b_{M-l} = \bar c_l@f$),
 * with the chirp @f$c_j = e^{\mp i \pi j^2 / n}@f$, as
 * @f$X_k = c_k (a * b)_k@f$; the convolution uses two Stockham transforms
 * of length @f$M@f$ and the transform of @f$b@f$, made on the host
 * (Bluestein, IEEE Trans. Audio Electroacoust. 18, 1970).
 *
 * **Tables.** Every root and chirp is computed on the host in `long
 * double` from an angle @f$2 \pi k / d@f$ with @f$0 \le k < d@f$ reduced to
 * the first octant by the symmetries of sine and cosine (the square
 * @f$j^2@f$ of a chirp reduced modulo @f$2n@f$ in exact integer
 * arithmetic), then rounded to the real type; device tables are copies.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_FFT_FFT_INTERNAL_H_
#define IMCE_FOUNDATION_FFT_FFT_INTERNAL_H_

#include <cmath>
#include <cstdint>
#include <utility>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/scalars/complex.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/fft/fft_provider.h"
#include "imce/foundation/runtime/annotations.h"
#include "imce/foundation/runtime/device.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/runtime/parallel.h"

namespace imce {  // NOLINT(modernize-concat-nested-namespaces)
#ifdef __CUDACC__
inline namespace device_compiled {
#else
inline namespace host_compiled {
#endif
namespace internal_fft {

/**
 * @brief The largest prime factor the Stockham stages take as a radix;
 *   a length with a larger prime factor uses Bluestein's algorithm.
 * @ingroup imce_foundation
 */
inline constexpr index_t kLargestRadix = 31;

/**
 * @brief The largest length of one dimension: every table size and index
 *   the transforms form (at most @f$8n@f$ in Root()) then fits index_t.
 * @ingroup imce_foundation
 */
inline constexpr index_t kLargestLength = index_t{1} << 40;

/**
 * @brief The stages of a Stockham transform: the radices, first to last.
 * @ingroup imce_foundation
 */
struct Factors {
  index_t radix[64] = {};  ///< The radices (at most 63 for n < 2^63).
  int count = 0;           ///< How many.
  bool bluestein = false;  ///< A prime factor exceeds kLargestRadix.
};

/**
 * @brief Factors `n` into radices 4, 2, 3, 5 and the other primes up to
 *   kLargestRadix, or marks it for Bluestein's algorithm.
 * @param[in] n The length, at least 1.
 * @return The factors.
 * @ingroup imce_foundation
 */
[[nodiscard]] inline Factors Factor(index_t n) noexcept {
  Factors f;
  index_t rest = n;
  while (rest % 4 == 0) {
    f.radix[f.count++] = 4;
    rest /= 4;
  }
  for (index_t p = 2; p <= kLargestRadix && rest > 1; ++p) {
    while (rest % p == 0) {
      f.radix[f.count++] = p;
      rest /= p;
    }
  }
  f.bluestein = rest > 1;
  return f;
}

/**
 * @brief @f$e^{-2 \pi i k / d}@f$ in `long double`, the angle reduced to
 *   the first octant.
 * @param[in] k The numerator, in [0, d).
 * @param[in] d The denominator, at least 1.
 * @param[out] re The real part.
 * @param[out] im The imaginary part.
 * @ingroup imce_foundation
 */
inline void Root(index_t k, index_t d, long double& re,
                 long double& im) noexcept {
  // 8k = o d + r with 0 <= r < d: the angle is (o + r / d) pi / 4.
  // 8k does not overflow: k < d <= 8 kLargestLength.
  const index_t eight = 8 * k;
  const index_t octant = eight / d;
  const index_t r = eight % d;
  constexpr long double kQuarterPi =
      0.785398163397448309615660845819875721049292349843776L;
  const auto angle = [&](index_t numerator) {
    return kQuarterPi * static_cast<long double>(numerator) /
           static_cast<long double>(d);
  };
  long double c = 0;
  long double s = 0;
  // In each octant use the smaller of the remaining angles.
  switch (octant) {
    case 0:  // [0, pi/4): (cos a, sin a)
      c = std::cos(angle(r));
      s = std::sin(angle(r));
      break;
    case 1:  // [pi/4, pi/2): a = pi/2 - b
      c = std::sin(angle(d - r));
      s = std::cos(angle(d - r));
      break;
    case 2:  // [pi/2, 3pi/4): a = pi/2 + b
      c = -std::sin(angle(r));
      s = std::cos(angle(r));
      break;
    case 3:  // [3pi/4, pi): a = pi - b
      c = -std::cos(angle(d - r));
      s = std::sin(angle(d - r));
      break;
    case 4:  // [pi, 5pi/4): a = pi + b
      c = -std::cos(angle(r));
      s = -std::sin(angle(r));
      break;
    case 5:  // [5pi/4, 3pi/2): a = 3pi/2 - b
      c = -std::sin(angle(d - r));
      s = -std::cos(angle(d - r));
      break;
    case 6:  // [3pi/2, 7pi/4): a = 3pi/2 + b
      c = std::sin(angle(r));
      s = -std::cos(angle(r));
      break;
    default:  // [7pi/4, 2pi): a = 2pi - b
      c = std::cos(angle(d - r));
      s = -std::sin(angle(d - r));
      break;
  }
  if (r == 0) {
    // Exact values at multiples of pi/4 where cos or sin is 0 or 1.
    switch (octant) {
      case 0:
        c = 1;
        s = 0;
        break;
      case 2:
        c = 0;
        s = 1;
        break;
      case 4:
        c = -1;
        s = 0;
        break;
      case 6:
        c = 0;
        s = -1;
        break;
      default:
        break;
    }
  }
  re = c;
  im = -s;
}

/**
 * @brief @f$e^{-2 \pi i k / d}@f$ rounded to `Complex<R>`.
 * @tparam R float or double.
 * @param[in] k The numerator, in [0, d).
 * @param[in] d The denominator.
 * @return The root.
 * @ingroup imce_foundation
 */
template <RealScalar R>
[[nodiscard]] Complex<R> RootOf(index_t k, index_t d) noexcept {
  long double re = 0;
  long double im = 0;
  Root(k, d, re, im);
  return Complex<R>(static_cast<R>(re), static_cast<R>(im));
}

/**
 * @brief @f$j^2 \bmod m@f$ without overflow, for @f$0 \le j < m@f$.
 * @param[in] j The base.
 * @param[in] m The modulus, at most 2 kLargestLength.
 * @return The residue.
 * @ingroup imce_foundation
 */
[[nodiscard]] inline index_t SquareModulo(index_t j, index_t m) noexcept {
  // Double and add over the bits of j: every intermediate stays below 2m.
  index_t result = 0;
  index_t base = j % m;
  for (index_t e = j; e > 0; e >>= 1) {
    if ((e & 1) != 0) {
      result = (result + base) % m;
    }
    base = (base + base) % m;
  }
  return result;
}

/**
 * @brief A host array of `n` elements, refusing a negative or excessive
 *   length with the failure of the allocation.
 * @tparam T The element type.
 * @param[in] space The space.
 * @param[in] n The number of elements.
 * @return The array, zero.
 * @ingroup imce_foundation
 */
template <class T>
[[nodiscard]] Result<Array<T, 1>> Make(MemorySpace space, index_t n) noexcept {
  Result<Extents<1>> extents = MakeExtents(n);
  if (!extents.ok()) {
    return extents.status();
  }
  return CreateArray<T>(space, *extents);
}

/**
 * @brief Copies a host array into `space` (the same array for the host).
 * @tparam T The element type.
 * @param[in] host The host array.
 * @param[in] space The target space.
 * @return The copy, or the failure of the allocation or the copy.
 * @ingroup imce_foundation
 */
template <class T>
[[nodiscard]] Result<Array<T, 1>> ToSpaceOf(Array<T, 1> host,
                                            MemorySpace space) noexcept {
  if (space == MemorySpace::kHost) {
    return host;
  }
  Result<Array<T, 1>> copy = CreateArray<T>(space, host.extents());
  if (!copy.ok()) {
    return copy.status();
  }
  Status copied = Copy(host, *copy);
  if (!copied.ok()) {
    return copied;
  }
  return copy;
}

/**
 * @brief Records the first failure: `first` keeps its value once it is
 *   not OK (a new variable for each check avoids re-assigning a Status).
 * @param[in,out] first The first failure so far.
 * @param[in] next The next status.
 * @ingroup imce_foundation
 */
inline void Keep(Status& first, const Status& next) noexcept {
  if (first.ok() && !next.ok()) {
    static_cast<void>(first = next);
  }
}

/**
 * @brief The plan of a transform of length @f$n@f$ along one dimension:
 *   the stages and the tables, in the space of the data.
 * @tparam R float or double.
 * @ingroup imce_foundation
 */
template <RealScalar R>
struct LinePlan {
  index_t n = 0;                     ///< The length.
  Factors factors;                   ///< The stages (of `m` for Bluestein).
  index_t m = 0;                     ///< The Stockham length (n, or M).
  bool bluestein = false;            ///< Whether Bluestein's algorithm is used.
  Array<Complex<R>, 1> roots;        ///< @f$e^{-2\pi i k/m}@f$, k < m.
  Array<Complex<R>, 1> chirp;        ///< Bluestein: @f$c_j@f$, j < n.
  Array<Complex<R>, 1> kernel;       ///< Bluestein: the transform of b.
  Array<Complex<R>, 1> kernel_back;  ///< Bluestein, backward: of conj b.
};

/**
 * @brief Entry `e` of a table of roots, conjugated for a backward
 *   transform.
 * @tparam R float or double.
 * @param[in] roots The table.
 * @param[in] e The entry.
 * @param[in] backward Whether to conjugate.
 * @return The root.
 * @ingroup imce_foundation
 */
template <RealScalar R>
[[nodiscard]] IMCE_HOST_DEVICE inline Complex<R> Rooted(
    const Complex<R>* roots, index_t e, bool backward) noexcept {
  const Complex<R> w = roots[e];
  return backward ? Conj(w) : w;
}

/**
 * @brief One Stockham stage over a work array (see the file): `count`
 *   butterflies of radix `p`, reading `x` and writing `y`.
 * @tparam R float or double.
 * @param[in] space The space.
 * @param[in] x The input.
 * @param[out] y The output.
 * @param[in] roots The table @f$e^{-2\pi i k / n}@f$, k < n.
 * @param[in] n The length of the whole transform.
 * @param[in] big The length N of this stage.
 * @param[in] stride The stride S of this stage.
 * @param[in] p The radix.
 * @param[in] outer The blocks; each holds n s elements.
 * @param[in] block The elements of a block, n s.
 * @param[in] backward Whether the roots are conjugated.
 * @return The status of the launch.
 * @ingroup imce_foundation
 */
template <RealScalar R>
[[nodiscard]] Launched Stage(MemorySpace space, const Complex<R>* x,
                             Complex<R>* y, const Complex<R>* roots, index_t n,
                             index_t big, index_t stride, index_t p,
                             index_t outer, index_t block,
                             bool backward) noexcept {
  const index_t m = big / p;
  const index_t per_block = m * stride;  // butterflies in a block
  const index_t step = n / big;          // omega_N^e = roots[e step]
  const index_t root_p = n / p;          // omega_p^l = roots[l root_p]
  return ParallelFor(
      space, per_block * outer, {}, [=] IMCE_HOST_DEVICE(index_t i) {
        const index_t o = i / per_block;
        const index_t rest = i % per_block;
        const index_t q = rest % stride;
        const index_t r = rest / stride;
        const Complex<R>* in = x + (o * block) + q + (stride * r);
        Complex<R>* out = y + (o * block) + q + (stride * p * r);
        if (p == 2) {
          const Complex<R> a = in[0];
          const Complex<R> b = in[stride * m];
          out[0] = a + b;
          out[stride] = (a - b) * Rooted(roots, r * step, backward);
          return;
        }
        if (p == 4) {
          const Complex<R> a0 = in[0];
          const Complex<R> a1 = in[stride * m];
          const Complex<R> a2 = in[stride * 2 * m];
          const Complex<R> a3 = in[stride * 3 * m];
          const Complex<R> s02 = a0 + a2;
          const Complex<R> d02 = a0 - a2;
          const Complex<R> s13 = a1 + a3;
          const Complex<R> d13 = a1 - a3;
          // -i d13 (forward) or +i d13 (backward).
          const Complex<R> rot = backward ? Complex<R>(-d13.imag(), d13.real())
                                          : Complex<R>(d13.imag(), -d13.real());
          out[0] = s02 + s13;
          out[stride] = (d02 + rot) * Rooted(roots, r * step, backward);
          out[stride * 2] = (s02 - s13) * Rooted(roots, 2 * r * step, backward);
          out[stride * 3] = (d02 - rot) * Rooted(roots, 3 * r * step, backward);
          return;
        }
        for (index_t t = 0; t < p; ++t) {
          Complex<R> sum = in[0];
          for (index_t l = 1; l < p; ++l) {
            sum += in[stride * l * m] *
                   Rooted(roots, ((l * t) % p) * root_p, backward);
          }
          out[stride * t] =
              t == 0 ? sum : sum * Rooted(roots, r * t * step, backward);
        }
      });
}

/**
 * @brief The Stockham transform of every line of length `plan.m` along a
 *   dimension of stride `stride` in `outer` blocks of `work`, which holds
 *   the result on return; `scratch` has as many elements.
 * @tparam R float or double.
 * @param[in] space The space.
 * @param[in,out] work The data.
 * @param[in,out] scratch Scratch of the same size.
 * @param[in] plan The plan (its `m`, `factors` and `roots`).
 * @param[in] stride The stride of the dimension.
 * @param[in] outer The number of blocks.
 * @param[in] backward Whether the transform is backward.
 * @return OK, or the first failure of a launch.
 * @ingroup imce_foundation
 */
template <RealScalar R>
[[nodiscard]] Status Stockham(MemorySpace space, Complex<R>* work,
                              Complex<R>* scratch, const LinePlan<R>& plan,
                              index_t stride, index_t outer,
                              bool backward) noexcept {
  const index_t n = plan.m;
  const index_t block = n * stride;
  const Complex<R>* roots = plan.roots.view().data();
  Complex<R>* x = work;
  Complex<R>* y = scratch;
  index_t big = n;
  index_t s = stride;
  for (int i = 0; i < plan.factors.count; ++i) {
    const index_t p = plan.factors.radix[i];
    const Launched launched =
        Stage<R>(space, x, y, roots, n, big, s, p, outer, block, backward);
    if (!launched.ok()) {
      return launched.status();
    }
    std::swap(x, y);
    big /= p;
    s *= p;
  }
  if (x != work) {
    const index_t total = block * outer;
    const Complex<R>* from = x;
    const Launched copied =
        ParallelFor(space, total, {},
                    [=] IMCE_HOST_DEVICE(index_t i) { work[i] = from[i]; });
    if (!copied.ok()) {
      return copied.status();
    }
  }
  return Status::Ok();
}

/**
 * @brief The host table @f$e^{-2\pi i k / m}@f$, k < m.
 * @tparam R float or double.
 * @param[in] m The length.
 * @return The table, or the failure of the allocation.
 * @ingroup imce_foundation
 */
template <RealScalar R>
[[nodiscard]] Result<Array<Complex<R>, 1>> RootTable(index_t m) noexcept {
  Result<Array<Complex<R>, 1>> table = Make<Complex<R>>(MemorySpace::kHost, m);
  if (!table.ok()) {
    return table;
  }
  Complex<R>* t = table->view().data();
  for (index_t k = 0; k < m; ++k) {
    t[k] = RootOf<R>(k, m);
  }
  return table;
}

/**
 * @brief Makes the plan of length `n` in `space`.
 * @tparam R float or double.
 * @param[in] n The length, in [1, kLargestLength].
 * @param[in] space The space of the data.
 * @return The plan, or the failure of an allocation, a copy or the host
 *   transform of the Bluestein kernel.
 * @ingroup imce_foundation
 */
template <RealScalar R>
[[nodiscard]] Result<LinePlan<R>> MakePlan(index_t n,
                                           MemorySpace space) noexcept;

/**
 * @brief The Bluestein part of TransformLines(): every line of length
 *   `plan.n` as a convolution of length `plan.m` (see the file).
 * @tparam R float or double.
 * @param[in] space The space.
 * @param[in,out] work The data, `plan.n * stride * outer` elements.
 * @param[in] plan The plan, with its chirp and kernels.
 * @param[in] stride The stride.
 * @param[in] outer The blocks.
 * @param[in] backward Whether the transform is backward.
 * @return OK, or the first failure.
 * @ingroup imce_foundation
 */
template <RealScalar R>
[[nodiscard]] Status BluesteinLines(MemorySpace space, Complex<R>* work,
                                    const LinePlan<R>& plan, index_t stride,
                                    index_t outer, bool backward) noexcept {
  const index_t n = plan.n;
  // Bluestein: a(j) = x(j) c(j) padded to M, convolved with b, times c.
  const index_t big = plan.m;
  const index_t total = big * stride * outer;
  Result<Array<Complex<R>, 1>> a = Make<Complex<R>>(space, total);
  if (!a.ok()) {
    return a.status();
  }
  Result<Array<Complex<R>, 1>> scratch = Make<Complex<R>>(space, total);
  if (!scratch.ok()) {
    return scratch.status();
  }
  Complex<R>* pa = a->view().data();
  const Complex<R>* chirp = plan.chirp.view().data();
  const Complex<R>* kernel =
      backward ? plan.kernel_back.view().data() : plan.kernel.view().data();
  const index_t block = n * stride;
  const index_t big_block = big * stride;
  Status status = Status::Ok();
  {
    const Launched filled =
        ParallelFor(space, total, {}, [=] IMCE_HOST_DEVICE(index_t i) {
          const index_t o = i / big_block;
          const index_t rest = i % big_block;
          const index_t q = rest % stride;
          const index_t j = rest / stride;
          if (j < n) {
            const Complex<R> c = backward ? Conj(chirp[j]) : chirp[j];
            pa[i] = work[(o * block) + q + (stride * j)] * c;
          } else {
            pa[i] = Complex<R>();
          }
        });
    Keep(status, filled.status());
  }
  if (status.ok()) {
    Keep(status, Stockham<R>(space, pa, scratch->view().data(), plan, stride,
                             outer, false));
  }
  const R scale = R{1} / static_cast<R>(big);
  if (status.ok()) {
    const Launched multiplied =
        ParallelFor(space, total, {}, [=] IMCE_HOST_DEVICE(index_t i) {
          // The 1/M of the inverse transform, applied here (M is a power
          // of two, so the scaling is exact) to keep intermediates small.
          const index_t j = (i % big_block) / stride;
          pa[i] = pa[i] * kernel[j] * scale;
        });
    Keep(status, multiplied.status());
  }
  if (status.ok()) {
    Keep(status, Stockham<R>(space, pa, scratch->view().data(), plan, stride,
                             outer, true));
  }
  if (status.ok()) {
    const Launched finished = ParallelFor(
        space, n * stride * outer, {}, [=] IMCE_HOST_DEVICE(index_t i) {
          const index_t o = i / block;
          const index_t rest = i % block;
          const index_t q = rest % stride;
          const index_t k = rest / stride;
          const Complex<R> c = backward ? Conj(chirp[k]) : chirp[k];
          work[i] = pa[(o * big_block) + q + (stride * k)] * c;
        });
    Keep(status, finished.status());
  }
  Keep(status, Fence(space));
  return status;
}

/**
 * @brief Transforms every line of length `plan.n` along a dimension of
 *   stride `stride` in `outer` blocks of `work` (Stockham, or Bluestein
 *   through scratch of its own).
 * @tparam R float or double.
 * @param[in] space The space.
 * @param[in,out] work The data, `plan.n * stride * outer` elements.
 * @param[in] plan The plan of the length.
 * @param[in] stride The stride.
 * @param[in] outer The blocks.
 * @param[in] backward Whether the transform is backward.
 * @return OK, or the first failure.
 * @ingroup imce_foundation
 */
template <RealScalar R>
[[nodiscard]] Status TransformLines(MemorySpace space, Complex<R>* work,
                                    const LinePlan<R>& plan, index_t stride,
                                    index_t outer, bool backward) noexcept {
  const index_t n = plan.n;
  if (n == 1) {
    return Status::Ok();
  }
  if (!plan.bluestein) {
    Result<Array<Complex<R>, 1>> scratch =
        Make<Complex<R>>(space, n * stride * outer);
    if (!scratch.ok()) {
      return scratch.status();
    }
    Status done = Stockham<R>(space, work, scratch->view().data(), plan, stride,
                              outer, backward);
    Keep(done, Fence(space));
    return done;
  }
  return BluesteinLines<R>(space, work, plan, stride, outer, backward);
}

/**
 * @brief Adds Bluestein's chirp and the transforms of its kernel (made on
 *   the host) to a plan of length `n`, in `space`.
 * @tparam R float or double.
 * @param[in,out] plan The plan, its `m` and `factors` set.
 * @param[in] n The length.
 * @param[in] space The space of the data.
 * @return OK, or the failure of an allocation, a copy or a transform.
 * @ingroup imce_foundation
 */
template <RealScalar R>
[[nodiscard]] Status AddBluestein(LinePlan<R>& plan, index_t n,
                                  MemorySpace space) noexcept {
  // Chirp c_j = exp(-i pi j^2 / n) = root (j^2 mod 2n) of 2n.
  Result<Array<Complex<R>, 1>> chirp = Make<Complex<R>>(MemorySpace::kHost, n);
  if (!chirp.ok()) {
    return chirp.status();
  }
  Complex<R>* c = chirp->view().data();
  for (index_t j = 0; j < n; ++j) {
    c[j] = RootOf<R>(SquareModulo(j, 2 * n), 2 * n);
  }
  // b_l = conj(c_l), b_{M-l} = conj(c_l); its forward transform, and
  // that of conj(b) for the backward direction, on the host.
  LinePlan<R> host;
  host.n = plan.m;
  host.m = plan.m;
  host.factors = plan.factors;
  Result<Array<Complex<R>, 1>> host_roots = RootTable<R>(plan.m);
  if (!host_roots.ok()) {
    return host_roots.status();
  }
  host.roots = std::move(host_roots).value();
  Result<Array<Complex<R>, 1>> kernel =
      Make<Complex<R>>(MemorySpace::kHost, plan.m);
  Result<Array<Complex<R>, 1>> kernel_back =
      Make<Complex<R>>(MemorySpace::kHost, plan.m);
  if (!kernel.ok()) {
    return kernel.status();
  }
  if (!kernel_back.ok()) {
    return kernel_back.status();
  }
  Complex<R>* b = kernel->view().data();
  Complex<R>* bb = kernel_back->view().data();
  for (index_t l = 0; l < n; ++l) {
    b[l] = Conj(c[l]);
    bb[l] = c[l];
    if (l > 0) {
      b[plan.m - l] = Conj(c[l]);
      bb[plan.m - l] = c[l];
    }
  }
  Status forward = TransformLines<R>(MemorySpace::kHost, b, host, 1, 1, false);
  if (!forward.ok()) {
    return forward;
  }
  Status back = TransformLines<R>(MemorySpace::kHost, bb, host, 1, 1, false);
  if (!back.ok()) {
    return back;
  }
  Result<Array<Complex<R>, 1>> chirp_moved =
      ToSpaceOf(std::move(*chirp), space);
  Result<Array<Complex<R>, 1>> kernel_moved =
      ToSpaceOf(std::move(*kernel), space);
  Result<Array<Complex<R>, 1>> back_moved =
      ToSpaceOf(std::move(*kernel_back), space);
  if (!chirp_moved.ok()) {
    return chirp_moved.status();
  }
  if (!kernel_moved.ok()) {
    return kernel_moved.status();
  }
  if (!back_moved.ok()) {
    return back_moved.status();
  }
  plan.chirp = std::move(chirp_moved).value();
  plan.kernel = std::move(kernel_moved).value();
  plan.kernel_back = std::move(back_moved).value();
  return Status::Ok();
}

template <RealScalar R>
Result<LinePlan<R>> MakePlan(index_t n, MemorySpace space) noexcept {
  LinePlan<R> plan;
  plan.n = n;
  plan.factors = Factor(n);
  plan.m = n;
  plan.bluestein = plan.factors.bluestein;
  if (plan.bluestein) {
    index_t big = 1;
    while (big < (2 * n) - 1) {
      big *= 2;
    }
    plan.m = big;
    plan.factors = Factor(big);
  }
  Result<Array<Complex<R>, 1>> roots = RootTable<R>(plan.m);
  if (!roots.ok()) {
    return roots.status();
  }
  if (plan.bluestein) {
    Status added = AddBluestein<R>(plan, n, space);
    if (!added.ok()) {
      return added;
    }
  }
  Result<Array<Complex<R>, 1>> moved = ToSpaceOf(std::move(*roots), space);
  if (!moved.ok()) {
    return moved.status();
  }
  plan.roots = std::move(moved).value();
  return plan;
}

/**
 * @brief The checks every transform makes on extents: each in
 *   [0, kLargestLength] and their product within index_t.
 * @tparam Rank The rank.
 * @param[in] extents The extents.
 * @return OK, or ErrorCode::kOverflow.
 * @ingroup imce_foundation
 */
template <rank_t Rank>
[[nodiscard]] Status CheckLengths(const Extents<Rank>& extents) noexcept {
  index_t total = 1;
  for (rank_t d = 0; d < Rank; ++d) {
    const index_t n = extents.extent(d);
    if (n > kLargestLength) {
      return Status(ErrorCode::kOverflow,
                    "a transform length must not exceed 2^40");
    }
    const Result<index_t> product = CheckedMultiply<index_t>(total, n);
    if (!product.ok()) {
      return product.status();
    }
    total = *product;
  }
  // Bluestein and the trigonometric transforms use up to 8 times the
  // elements in one dimension; refuse when that cannot be indexed.
  if (total > (index_t{1} << 59)) {
    return Status(ErrorCode::kOverflow,
                  "the work arrays of this transform do not fit index_t");
  }
  return Status::Ok();
}

/**
 * @brief The product of the extents before dimension `d` and after it.
 * @tparam Rank The rank.
 * @param[in] extents The extents.
 * @param[in] d The dimension.
 * @param[out] inner The product before `d`.
 * @param[out] outer The product after `d`.
 * @ingroup imce_foundation
 */
template <rank_t Rank>
inline void Around(const Extents<Rank>& extents, rank_t d, index_t& inner,
                   index_t& outer) noexcept {
  inner = 1;
  outer = 1;
  for (rank_t e = 0; e < Rank; ++e) {
    if (e < d) {
      inner *= extents.extent(e);
    } else if (e > d) {
      outer *= extents.extent(e);
    }
  }
}

/**
 * @brief Transforms every dimension of a contiguous complex work array
 *   with the extents `extents` (first index fastest).
 * @tparam R float or double.
 * @tparam Rank The rank.
 * @param[in] provider The provider of the line transforms (fft_provider.h);
 *   FftProvider::kImce uses the Stockham and Bluestein code here.
 * @param[in] space The space.
 * @param[in,out] work The data.
 * @param[in] extents The extents, each at least 1.
 * @param[in] backward Whether the transforms are backward.
 * @return OK, or the first failure.
 * @ingroup imce_foundation
 */
template <RealScalar R, rank_t Rank>
[[nodiscard]] Status TransformAll(FftProvider provider, MemorySpace space,
                                  Complex<R>* work,
                                  const Extents<Rank>& extents,
                                  bool backward) noexcept {
  for (rank_t d = 0; d < Rank; ++d) {
    const index_t n = extents.extent(d);
    if (n == 1) {
      continue;
    }
    index_t inner = 1;
    index_t outer = 1;
    Around(extents, d, inner, outer);
    bool served = false;
    Status by = internal_fft_provider::Lines(provider, space, work, n, inner,
                                             outer, backward, &served);
    if (!by.ok()) {
      return by;
    }
    if (served) {
      continue;
    }
    Result<LinePlan<R>> plan = MakePlan<R>(n, space);
    if (!plan.ok()) {
      return plan.status();
    }
    Status done = TransformLines<R>(space, work, *plan, inner, outer, backward);
    if (!done.ok()) {
      return done;
    }
  }
  return Status::Ok();
}

/**
 * @brief Whether the device is wanted but refused: a device space without
 *   a device, or a translation unit the device compiler did not compile.
 * @param[in] space The space of the operands.
 * @return OK, or ErrorCode::kUnavailable.
 * @ingroup imce_foundation
 */
[[nodiscard]] inline Status CheckDevice(MemorySpace space) noexcept {
  if (space == MemorySpace::kHost) {
    return Status::Ok();
  }
  if (!DeviceAvailable()) {
    return Status(ErrorCode::kUnavailable, "no device is available");
  }
#ifndef __CUDACC__
  return Status(ErrorCode::kUnavailable,
                "device transforms need a translation unit compiled by the "
                "device compiler");
#else
  return Status::Ok();
#endif
}

}  // namespace internal_fft
#ifdef __CUDACC__
}  // namespace device_compiled
#else
}  // namespace host_compiled
#endif
}  // namespace imce

#endif  // IMCE_FOUNDATION_FFT_FFT_INTERNAL_H_
