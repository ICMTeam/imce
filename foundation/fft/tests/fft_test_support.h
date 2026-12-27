// SPDX-License-Identifier: Apache-2.0
// Shared helpers of the foundation.fft tests (CTX-F-FFT): the spaces of
// the build, arrays made from and read back into host vectors, pseudo-
// random data, and the independent references: the defining sums of the
// transforms (fft.h, trig_transform.h) evaluated directly in long double
// (64-bit significand) with angles 2 pi r / d formed from the exact
// integer residue r, never through the code under test.
//
// A CUDA build of the tests (IMCE_FFT_REQUIRE_DEVICE, compiled by nvcc)
// requires the device. Any other build must refuse the device with
// kUnavailable.
#ifndef IMCE_FOUNDATION_FFT_TESTS_FFT_TEST_SUPPORT_H_
#define IMCE_FOUNDATION_FFT_TESTS_FFT_TEST_SUPPORT_H_

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <type_traits>
#include <vector>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/scalars/complex.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/memory_space.h"

namespace imce::internal_fft_test {

#ifdef IMCE_FFT_REQUIRE_DEVICE
inline constexpr bool kDeviceBuild = true;
#else
inline constexpr bool kDeviceBuild = false;
#endif

// Every space that must work in this build.
inline std::vector<MemorySpace> Spaces() {
  std::vector<MemorySpace> spaces{MemorySpace::kHost};
  if (kDeviceBuild) {
    spaces.push_back(MemorySpace::kDevice);
  }
  return spaces;
}

inline std::string SpaceName(MemorySpace space) {
  return space == MemorySpace::kHost ? "host" : "device";
}

// The unit roundoff of R.
template <class R>
constexpr long double kUnit =
    std::is_same_v<R, float> ? 5.9604644775390625e-8L    // 2^-24
                             : 1.1102230246251565e-16L;  // 2^-53

// A complex number in long double.
struct Wide {
  long double re = 0;
  long double im = 0;
  friend Wide operator+(Wide a, Wide b) { return {a.re + b.re, a.im + b.im}; }
  friend Wide operator-(Wide a, Wide b) { return {a.re - b.re, a.im - b.im}; }
  friend Wide operator*(Wide a, Wide b) {
    return {(a.re * b.re) - (a.im * b.im), (a.re * b.im) + (a.im * b.re)};
  }
};

// e^{-2 pi i r / d} in long double for an exact residue r (any integer).
inline Wide Root(std::int64_t r, std::int64_t d) {
  std::int64_t m = r % d;
  if (m < 0) {
    m += d;
  }
  constexpr long double kTwoPi =
      6.283185307179586476925286766559005768394338798750211642L;
  const long double a =
      kTwoPi * static_cast<long double>(m) / static_cast<long double>(d);
  return {std::cos(a), -std::sin(a)};
}

// Extents of rank 1 to 3 as a vector of three (unused ones 1).
using Shape = std::array<index_t, 3>;

inline index_t Count(const Shape& s) { return s[0] * s[1] * s[2]; }

// The forward (sign -1) or backward (+1) DFT of x, of shape s, first index
// fastest, by the defining sum.
inline std::vector<Wide> ReferenceDft(const std::vector<Wide>& x,
                                      const Shape& s, bool backward) {
  // Separable: transform each dimension by the direct sum.
  std::vector<Wide> data = x;
  index_t inner = 1;
  for (int d = 0; d < 3; ++d) {
    const index_t n = s[d];
    const index_t outer = Count(s) / (n * inner);
    std::vector<Wide> next(data.size());
    for (index_t o = 0; o < outer; ++o) {
      for (index_t q = 0; q < inner; ++q) {
        for (index_t k = 0; k < n; ++k) {
          Wide sum;
          for (index_t j = 0; j < n; ++j) {
            Wide w = Root((j * k) % n, n);
            if (backward) {
              w.im = -w.im;
            }
            sum = sum + (data[(o * n * inner) + q + (inner * j)] * w);
          }
          next[(o * n * inner) + q + (inner * k)] = sum;
        }
      }
    }
    data = next;
    inner *= n;
  }
  return data;
}

// The real part of the backward DFT of the Hermitian extension Y of a
// half-spectrum z of the real shape s (fft.h): Y_k = z_k for k0 <= n0/2,
// conj(z_{-k mod n}) otherwise.
inline std::vector<Wide> ReferenceInverseReal(const std::vector<Wide>& z,
                                              const Shape& s) {
  const index_t h0 = (s[0] / 2) + 1;
  std::vector<Wide> y(static_cast<std::size_t>(Count(s)));
  for (index_t i = 0; i < Count(s); ++i) {
    const index_t k0 = i % s[0];
    const index_t k1 = (i / s[0]) % s[1];
    const index_t k2 = i / (s[0] * s[1]);
    if (k0 < h0) {
      y[static_cast<std::size_t>(i)] =
          z[static_cast<std::size_t>(k0 + (h0 * (k1 + (s[1] * k2))))];
    } else {
      const index_t m0 = s[0] - k0;
      const index_t m1 = (s[1] - k1) % s[1];
      const index_t m2 = (s[2] - k2) % s[2];
      const Wide w =
          z[static_cast<std::size_t>(m0 + (h0 * (m1 + (s[1] * m2))))];
      y[static_cast<std::size_t>(i)] = {w.re, -w.im};
    }
  }
  std::vector<Wide> x = ReferenceDft(y, s, true);
  for (Wide& w : x) {
    w.im = 0;
  }
  return x;
}

// A deterministic pseudo-random value in [-1, 1) with 20 significant bits
// (exact in float and double).
class Values {
 public:
  explicit Values(std::uint64_t seed) : state_(seed) {}
  long double Next() {
    state_ = (state_ * 6364136223846793005ULL) + 1442695040888963407ULL;
    const auto top = static_cast<std::int64_t>(state_ >> 44);  // 20 bits
    return (static_cast<long double>(top) / 524288.0L) - 1.0L;
  }

 private:
  std::uint64_t state_;
};

// Euclidean norms and the relative error ||a - b|| / ||b||.
inline long double Norm(const std::vector<Wide>& a) {
  long double s = 0;
  for (const Wide& w : a) {
    s += (w.re * w.re) + (w.im * w.im);
  }
  return std::sqrt(s);
}

inline long double RelativeError(const std::vector<Wide>& computed,
                                 const std::vector<Wide>& exact) {
  std::vector<Wide> d(exact.size());
  for (std::size_t i = 0; i < exact.size(); ++i) {
    d[i] = computed[i] - exact[i];
  }
  const long double scale = Norm(exact);
  return scale == 0 ? Norm(d) : Norm(d) / scale;
}

// The tolerance the tests check on the relative 2-norm error of a
// transform of length n per dimension (largest over the dimensions):
// 16 u (1 + log2 L), L the Stockham length (n, or the power of two of
// Bluestein, at least 2n - 1, for a prime factor above 31), summed over
// the dimensions. A trigonometric transform uses L = 2n + 2.
template <class R>
long double Tolerance(const Shape& s, int dims, index_t factor = 1) {
  long double t = 0;
  for (int d = 0; d < dims; ++d) {
    index_t n = (s[d] * factor) + (factor > 1 ? 2 : 0);
    index_t rest = n;
    for (index_t p = 2; p <= 31; ++p) {
      while (rest % p == 0) {
        rest /= p;
      }
    }
    index_t length = n;
    if (rest > 1) {
      length = 1;
      while (length < (2 * n) - 1) {
        length *= 2;
      }
    }
    t += 16 * kUnit<R> * (1 + std::log2(static_cast<long double>(length)));
  }
  return t;
}

// An array of `values` (first index fastest) in `space`.
template <class T, rank_t Rank>
Array<T, Rank> MakeArray(MemorySpace space, const Extents<Rank>& extents,
                         const std::vector<T>& values) {
  Result<Array<T, Rank>> host = CreateArray<T>(MemorySpace::kHost, extents);
  EXPECT_TRUE(host.ok());
  for (index_t i = 0; i < host->size(); ++i) {
    host->view().AtLinear(i) = values[static_cast<std::size_t>(i)];
  }
  if (space == MemorySpace::kHost) {
    return std::move(host).value();
  }
  Result<Array<T, Rank>> device = CreateArray<T>(space, extents);
  EXPECT_TRUE(device.ok());
  EXPECT_TRUE(Copy(*host, *device).ok());
  return std::move(device).value();
}

// The elements of `array` (first index fastest), read on the host.
template <class T, rank_t Rank>
std::vector<T> Read(const Array<T, Rank>& array) {
  Result<Array<T, Rank>> host =
      CreateArray<T>(MemorySpace::kHost, array.extents());
  EXPECT_TRUE(host.ok());
  EXPECT_TRUE(Copy(array, *host).ok());
  std::vector<T> out(static_cast<std::size_t>(host->size()));
  for (index_t i = 0; i < host->size(); ++i) {
    out[static_cast<std::size_t>(i)] = host->view().AtLinear(i);
  }
  return out;
}

template <class R>
std::vector<Wide> Widen(const std::vector<Complex<R>>& v) {
  std::vector<Wide> w(v.size());
  for (std::size_t i = 0; i < v.size(); ++i) {
    w[i] = {static_cast<long double>(v[i].real()),
            static_cast<long double>(v[i].imag())};
  }
  return w;
}

template <class R>
std::vector<Wide> WidenReal(const std::vector<R>& v) {
  std::vector<Wide> w(v.size());
  for (std::size_t i = 0; i < v.size(); ++i) {
    w[i] = {static_cast<long double>(v[i]), 0};
  }
  return w;
}

// Extents of rank `Rank` from the first entries of a shape.
template <rank_t Rank>
Extents<Rank> ExtentsOf(const Shape& s) {
  if constexpr (Rank == 1) {
    return *MakeExtents(s[0]);
  } else if constexpr (Rank == 2) {
    return *MakeExtents(s[0], s[1]);
  } else {
    return *MakeExtents(s[0], s[1], s[2]);
  }
}

}  // namespace imce::internal_fft_test

#endif  // IMCE_FOUNDATION_FFT_TESTS_FFT_TEST_SUPPORT_H_
