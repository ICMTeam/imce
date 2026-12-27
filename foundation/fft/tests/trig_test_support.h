// SPDX-License-Identifier: Apache-2.0
// The independent references of the trigonometric transforms for the
// foundation.fft tests (CTX-F-FFT): the defining sums of the table of
// trig_transform.h (those of FFTW's REDFT and RODFT kinds) evaluated in
// long double from the rounded inputs, each angle formed from an exact
// integer residue (fft_test_support.h, Root()), never through the code
// under test. Shared by trig_transform_test.cc and fft_provider_test.cc.
#ifndef IMCE_FOUNDATION_FFT_TESTS_TRIG_TEST_SUPPORT_H_
#define IMCE_FOUNDATION_FFT_TESTS_TRIG_TEST_SUPPORT_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "fft_test_support.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/fft/trig_transform.h"

namespace imce::internal_fft_test {

inline const std::vector<TrigKind>& Kinds() {
  static const std::vector<TrigKind> kinds{
      TrigKind::kDct1, TrigKind::kDct2, TrigKind::kDct3, TrigKind::kDct4,
      TrigKind::kDst1, TrigKind::kDst2, TrigKind::kDst3, TrigKind::kDst4};
  return kinds;
}

inline std::string Name(TrigKind kind) {
  static const char* const names[] = {"DCT-I", "DCT-II", "DCT-III", "DCT-IV",
                                      "DST-I", "DST-II", "DST-III", "DST-IV"};
  return names[static_cast<int>(kind)];
}

// cos(2 pi r / d) and sin(2 pi r / d) in long double.
inline long double Cos(std::int64_t r, std::int64_t d) { return Root(r, d).re; }
inline long double Sin(std::int64_t r, std::int64_t d) {
  return -Root(r, d).im;
}

// The one-dimensional transform of `kind` by the table of
// trig_transform.h.
inline std::vector<long double> Reference1(TrigKind kind,
                                           const std::vector<long double>& x) {
  const auto n = static_cast<std::int64_t>(x.size());
  std::vector<long double> y(x.size());
  for (std::int64_t k = 0; k < n; ++k) {
    long double s = 0;
    for (std::int64_t j = 0; j < n; ++j) {
      const long double v = x[static_cast<std::size_t>(j)];
      switch (kind) {
        case TrigKind::kDct1:
          if (j == 0) {
            s += v;
          } else if (j == n - 1) {
            s += v * ((k % 2 == 0) ? 1 : -1);
          } else {
            s += 2 * v * Cos(j * k, 2 * (n - 1));
          }
          break;
        case TrigKind::kDct2:
          s += 2 * v * Cos(((2 * j) + 1) * k, 4 * n);
          break;
        case TrigKind::kDct3:
          s += (j == 0) ? v : 2 * v * Cos(j * ((2 * k) + 1), 4 * n);
          break;
        case TrigKind::kDct4:
          s += 2 * v * Cos(((2 * j) + 1) * ((2 * k) + 1), 8 * n);
          break;
        case TrigKind::kDst1:
          s += 2 * v * Sin((j + 1) * (k + 1), 2 * (n + 1));
          break;
        case TrigKind::kDst2:
          s += 2 * v * Sin(((2 * j) + 1) * (k + 1), 4 * n);
          break;
        case TrigKind::kDst3:
          s += (j == n - 1) ? v * ((k % 2 == 0) ? 1 : -1)
                            : 2 * v * Sin((j + 1) * ((2 * k) + 1), 4 * n);
          break;
        case TrigKind::kDst4:
          s += 2 * v * Sin(((2 * j) + 1) * ((2 * k) + 1), 8 * n);
          break;
      }
    }
    y[static_cast<std::size_t>(k)] = s;
  }
  return y;
}

// The separable transform of a shape (first index fastest).
inline std::vector<Wide> Reference(TrigKind kind,
                                   const std::vector<long double>& x,
                                   const Shape& s, int dims) {
  std::vector<long double> data = x;
  index_t inner = 1;
  for (int d = 0; d < dims; ++d) {
    const index_t n = s[d];
    const index_t outer = Count(s) / (n * inner);
    for (index_t o = 0; o < outer; ++o) {
      for (index_t q = 0; q < inner; ++q) {
        std::vector<long double> line(static_cast<std::size_t>(n));
        for (index_t j = 0; j < n; ++j) {
          line[static_cast<std::size_t>(j)] =
              data[static_cast<std::size_t>((o * n * inner) + q + (inner * j))];
        }
        const std::vector<long double> t = Reference1(kind, line);
        for (index_t k = 0; k < n; ++k) {
          data[static_cast<std::size_t>((o * n * inner) + q + (inner * k))] =
              t[static_cast<std::size_t>(k)];
        }
      }
    }
    inner *= n;
  }
  std::vector<Wide> w(data.size());
  for (std::size_t i = 0; i < data.size(); ++i) {
    w[i] = {data[i], 0};
  }
  return w;
}

template <class R>
std::vector<R> RealData(const Shape& s, std::uint64_t seed) {
  Values v(seed);
  std::vector<R> x(static_cast<std::size_t>(Count(s)));
  for (R& value : x) {
    value = static_cast<R>(v.Next());
  }
  return x;
}

}  // namespace imce::internal_fft_test

#endif  // IMCE_FOUNDATION_FFT_TESTS_TRIG_TEST_SUPPORT_H_
