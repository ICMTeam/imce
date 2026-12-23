// SPDX-License-Identifier: Apache-2.0
// The test support of foundation/linalg/blas23 (CTX-F-BLAS23): the paths a
// call can take in this build (the host; the device through the IMCE
// implementation; the device through cuBLAS), operands placed in a space
// with every element the routine must not read or write set to NaN, the
// exact Gaussian-integer arithmetic of the references, and the reference
// definitions of the routines on dense logical matrices
// (blas23_reference.h).
//
// A CUDA build of the tests (IMCE_LINALG_REQUIRE_DEVICE, compiled by nvcc)
// requires the device; a build with the cuBLAS provider
// (IMCE_LINALG_REQUIRE_CUBLAS) requires it to be built in. Any other build
// must refuse the device with kUnavailable.
#ifndef IMCE_FOUNDATION_LINALG_BLAS23_TESTS_BLAS23_TEST_SUPPORT_H_
#define IMCE_FOUNDATION_LINALG_BLAS23_TESTS_BLAS23_TEST_SUPPORT_H_

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <sstream>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/array/scalars/complex.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas_options.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/runtime/parallel.h"

namespace imce::internal_blas23_test {

#ifdef IMCE_LINALG_REQUIRE_DEVICE
inline constexpr bool kDeviceBuild = true;
#else
inline constexpr bool kDeviceBuild = false;
#endif

#ifdef IMCE_LINALG_REQUIRE_CUBLAS
inline constexpr bool kCublasBuild = true;
#else
inline constexpr bool kCublasBuild = false;
#endif

// Replaces `launched` with `next` (nvcc reports the discarded result of an
// assignment to a [[nodiscard]] type, as blas23_internal.h's Set states).
inline void Set(Launched& launched, Launched next) {
  static_cast<void>(launched = std::move(next));
}

// ---------------------------------------------------------------- paths

// Where a call runs and, on the device, which provider serves it.
struct Path {
  MemorySpace space;
  BlasProvider provider;

  [[nodiscard]] std::string Name() const {
    if (space == MemorySpace::kHost) {
      return "host";
    }
    return provider == BlasProvider::kCublas ? "device-cublas" : "device-imce";
  }
};

// Every path that must work in this build.
inline std::vector<Path> Paths() {
  std::vector<Path> paths{{MemorySpace::kHost, BlasProvider::kImce}};
  if (kDeviceBuild) {
    paths.push_back({MemorySpace::kDevice, BlasProvider::kImce});
  }
  if (kCublasBuild) {
    paths.push_back({MemorySpace::kDevice, BlasProvider::kCublas});
  }
  return paths;
}

// Selects the provider of `path`; expects it to be built in.
inline void Select(const Path& path) {
  ASSERT_TRUE(SelectBlasProvider(path.provider).ok()) << path.Name();
  ASSERT_EQ(SelectedBlasProvider(), path.provider);
}

// --------------------------------------------------- exact arithmetic

// A Gaussian integer re + i im, the exact value of the test data: the
// inputs are small integers, so every partial result of the routines is an
// integer of magnitude far below 2^24 and is computed exactly in float and
// double by any order of the operations (fused or not).
struct Exact {
  std::int64_t re = 0;
  std::int64_t im = 0;

  friend Exact operator+(Exact a, Exact b) {
    return {a.re + b.re, a.im + b.im};
  }
  friend Exact operator-(Exact a, Exact b) {
    return {a.re - b.re, a.im - b.im};
  }
  friend Exact operator*(Exact a, Exact b) {
    return {(a.re * b.re) - (a.im * b.im), (a.re * b.im) + (a.im * b.re)};
  }
  Exact& operator+=(Exact b) {
    *this = *this + b;
    return *this;
  }
  friend bool operator==(Exact a, Exact b) = default;
};

inline Exact ConjR(Exact a) { return {a.re, -a.im}; }
inline Exact RealR(Exact a) { return {a.re, 0}; }

// A deterministic stream of small integers.
class Draw {
 public:
  explicit Draw(std::uint64_t seed) : state_(seed) {}

  // An integer in [lo, hi].
  int Next(int lo, int hi) {
    state_ = (state_ * 6364136223846793005ULL) + 1442695040888963407ULL;
    const auto span =
        static_cast<std::uint64_t>(static_cast<std::int64_t>(hi) - lo + 1);
    return lo + static_cast<int>((state_ >> 33U) % span);
  }

  // A value for the scalar type T: both parts in [lo, hi] for a complex T,
  // the real part only for a real one.
  template <class T>
  Exact Value(int lo = -3, int hi = 3) {
    const int re = Next(lo, hi);
    const int im = ComplexBlasScalar<T> ? Next(lo, hi) : 0;
    return {re, im};
  }

 private:
  std::uint64_t state_;
};

// ------------------------------------------------------------- scalars

template <class T>
T FromExact(Exact e) {
  if constexpr (ComplexBlasScalar<T>) {
    using R = typename T::value_type;
    return T(static_cast<R>(e.re), static_cast<R>(e.im));
  } else {
    return static_cast<T>(e.re);
  }
}

template <class T>
T NotANumber() {
  if constexpr (ComplexBlasScalar<T>) {
    using R = typename T::value_type;
    return T(std::numeric_limits<R>::quiet_NaN(),
             std::numeric_limits<R>::quiet_NaN());
  } else {
    return std::numeric_limits<T>::quiet_NaN();
  }
}

template <class R>
bool SamePart(R a, R b) {
  return a == b || (std::isnan(a) && std::isnan(b));
}

// Equal, or both NaN (part by part for a complex T).
template <class T>
bool Same(const T& a, const T& b) {
  if constexpr (ComplexBlasScalar<T>) {
    return SamePart(a.real(), b.real()) && SamePart(a.imag(), b.imag());
  } else {
    return SamePart(a, b);
  }
}

template <class T>
std::string Show(const T& value) {
  std::ostringstream out;
  out.precision(17);
  if constexpr (ComplexBlasScalar<T>) {
    out << "(" << value.real() << "," << value.imag() << ")";
  } else {
    out << value;
  }
  return out.str();
}

// ------------------------------------------------------------ operands

// An operand in a space: the array holding it and its view.
template <class T, rank_t Rank>
struct Placed {
  Array<T, 1> array;
  ArrayView<T, Rank> view;
};

// Places the host image `image` of an operand in `space` and makes the view
// with `extents` and `strides` on it.
template <class T, rank_t Rank>
Placed<T, Rank> Place(MemorySpace space, const std::vector<T>& image,
                      const Extents<Rank>& extents,
                      const std::array<stride_t, Rank>& strides) {
  const auto size = static_cast<extent_t>(image.size());
  Result<Array<T, 1>> host =
      CreateArray<T>(MemorySpace::kHost, *MakeExtents(size));
  EXPECT_TRUE(host.ok());
  for (extent_t k = 0; k < size; ++k) {
    host->view().elements()[k] = image[static_cast<std::size_t>(k)];
  }
  Result<Array<T, 1>> placed = CreateArray<T>(space, *MakeExtents(size));
  EXPECT_TRUE(placed.ok());
  EXPECT_TRUE(Copy(*host, *placed).ok());
  Result<Layout<Rank>> layout =
      MakeLayout(extents, LayoutStride<Rank>{strides});
  EXPECT_TRUE(layout.ok()) << layout.status().message();
  Result<ArrayView<T, Rank>> view =
      MakeArrayView(placed->view().elements(), *layout);
  EXPECT_TRUE(view.ok()) << view.status().message();
  return Placed<T, Rank>{std::move(placed).value(), *view};
}

// The host image of the whole array behind `placed`, read after the work
// in its space has completed.
template <class T, rank_t Rank>
std::vector<T> Stored(const Placed<T, Rank>& placed) {
  EXPECT_TRUE(Fence(placed.array.space()).ok());
  Result<Array<T, 1>> host =
      CreateArray<T>(MemorySpace::kHost, placed.array.extents());
  EXPECT_TRUE(host.ok());
  EXPECT_TRUE(Copy(placed.array, *host).ok());
  const auto elements = host->view().elements();
  return {elements.data(), elements.data() + elements.size()};
}

// Expects `got` and `expected` equal element by element (NaN matching NaN).
template <class T>
void ExpectSame(const std::vector<T>& got, const std::vector<T>& expected,
                const std::string& label) {
  ASSERT_EQ(got.size(), expected.size()) << label;
  int reported = 0;
  for (std::size_t k = 0; k < got.size(); ++k) {
    if (!Same(got[k], expected[k]) && reported < 5) {
      ++reported;
      ADD_FAILURE() << label << ": element " << k << " is " << Show(got[k])
                    << ", expected " << Show(expected[k]);
    }
  }
}

// A matrix operand: an image of `ld` x `cols` elements (at least one), NaN
// except the entries set, and the extents rows x cols stored by columns.
template <class T>
struct MatrixImage {
  index_t rows = 0;
  index_t cols = 0;
  index_t ld = 1;
  std::vector<T> image;

  MatrixImage(index_t r, index_t c, index_t padding)
      : rows(r),
        cols(c),
        ld(r + padding > 0 ? r + padding : 1),
        image(static_cast<std::size_t>(ld * (c > 0 ? c : 1)), NotANumber<T>()) {
  }

  T& operator()(index_t i, index_t j) {
    return image[static_cast<std::size_t>(i + (j * ld))];
  }

  [[nodiscard]] Placed<T, 2> Put(MemorySpace space) const {
    return Place<T, 2>(space, image, *MakeExtents(rows, cols), {1, ld});
  }
};

// A vector operand of n elements `inc` apart, NaN between them.
template <class T>
struct VectorImage {
  index_t size = 0;
  index_t inc = 1;
  std::vector<T> image;

  VectorImage(index_t n, index_t increment)
      : size(n),
        inc(increment),
        image(static_cast<std::size_t>(n > 0 ? ((n - 1) * increment) + 1 : 1),
              NotANumber<T>()) {}

  T& operator[](index_t i) { return image[static_cast<std::size_t>(i * inc)]; }

  [[nodiscard]] Placed<T, 1> Put(MemorySpace space) const {
    return Place<T, 1>(space, image, *MakeExtents(size), {inc});
  }
};

}  // namespace imce::internal_blas23_test

#endif  // IMCE_FOUNDATION_LINALG_BLAS23_TESTS_BLAS23_TEST_SUPPORT_H_
