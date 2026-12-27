// SPDX-License-Identifier: Apache-2.0
// Tests of fft.h (CTX-F-FFT, A1): Fft, RealFft and InverseRealFft of rank
// 1 to 3 for float and double, in every space of the build. Expected values
// come from the defining sums evaluated in long double from the rounded
// inputs (fft_test_support.h) and from exact transforms: a unit impulse
// has the constant 1 as transform, exactly. The checks are relative 2-norm
// errors against the stated test tolerance 16 u (1 + log2 L) per
// dimension (fft_test_support.h, Tolerance()).
#include "imce/foundation/fft/fft.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <type_traits>
#include <vector>

#include "fft_test_support.h"
#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/array/scalars/complex.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/device.h"
#include "imce/foundation/runtime/memory_space.h"

namespace imce::internal_fft_test {
namespace {

template <class R>
class FftTest : public ::testing::Test {};
using RealTypes = ::testing::Types<float, double>;
TYPED_TEST_SUITE(FftTest, RealTypes);

// Pseudo-random complex data of the shape.
template <class R>
std::vector<Complex<R>> Data(const Shape& s, std::uint64_t seed) {
  Values v(seed);
  std::vector<Complex<R>> x(static_cast<std::size_t>(Count(s)));
  for (Complex<R>& z : x) {
    const auto re = static_cast<R>(v.Next());
    const auto im = static_cast<R>(v.Next());
    z = Complex<R>(re, im);
  }
  return x;
}

// Runs Fft of rank Rank on x in `space` and returns the result on the host.
template <class R, rank_t Rank>
std::vector<Complex<R>> RunFft(MemorySpace space, const Shape& s,
                               const std::vector<Complex<R>>& x,
                               FftDirection direction) {
  const Extents<Rank> e = ExtentsOf<Rank>(s);
  Array<Complex<R>, Rank> in = MakeArray<Complex<R>, Rank>(space, e, x);
  Result<Array<Complex<R>, Rank>> out = CreateArray<Complex<R>>(space, e);
  EXPECT_TRUE(out.ok());
  const Status status = Fft<R, Rank>(direction, in.view(), out->view());
  EXPECT_TRUE(status.ok()) << status.message();
  return Read(*out);
}

// Checks Fft against the defining sum for one shape.
template <class R, rank_t Rank>
void CheckShape(const Shape& s, std::uint64_t seed) {
  const std::vector<Complex<R>> x = Data<R>(s, seed);
  for (const bool backward : {false, true}) {
    const std::vector<Wide> exact = ReferenceDft(Widen(x), s, backward);
    for (const MemorySpace space : Spaces()) {
      const std::vector<Complex<R>> got = RunFft<R, Rank>(
          space, s, x,
          backward ? FftDirection::kBackward : FftDirection::kForward);
      const long double error = RelativeError(Widen(got), exact);
      EXPECT_LE(error, Tolerance<R>(s, Rank))
          << SpaceName(space) << " shape " << s[0] << "x" << s[1] << "x" << s[2]
          << (backward ? " backward" : " forward");
    }
  }
}

// Every length from 1 to 64, then Stockham lengths with large radices and
// powers, and Bluestein lengths (a prime factor above 31).
const std::vector<index_t>& Lengths() {
  static const std::vector<index_t> lengths = [] {
    std::vector<index_t> l;
    for (index_t n = 1; n <= 64; ++n) {
      l.push_back(n);
    }
    for (const index_t n : {67, 74, 97, 100, 127, 128, 243, 257, 331, 625, 720,
                            961, 1009, 1024, 1029}) {
      l.push_back(n);
    }
    return l;
  }();
  return lengths;
}

TYPED_TEST(FftTest, OneDimensionMatchesTheDefiningSum) {
  using R = TypeParam;
  for (const index_t n : Lengths()) {
    CheckShape<R, 1>({n, 1, 1}, 17 + static_cast<std::uint64_t>(n));
  }
}

TYPED_TEST(FftTest, TwoAndThreeDimensionsMatchTheDefiningSum) {
  using R = TypeParam;
  for (const Shape& s : {Shape{8, 6, 1}, Shape{5, 37, 1}, Shape{1, 7, 1},
                         Shape{12, 1, 1}, Shape{64, 3, 1}}) {
    CheckShape<R, 2>(s, 5);
  }
  for (const Shape& s : {Shape{4, 6, 10}, Shape{3, 5, 7}, Shape{2, 41, 3},
                         Shape{1, 1, 9}, Shape{16, 1, 4}}) {
    CheckShape<R, 3>(s, 9);
  }
}

// Whether every prime factor of n is at most 31 (a Stockham length).
bool Stockham(index_t n) {
  for (index_t p = 2; p <= 31; ++p) {
    while (n % p == 0) {
      n /= p;
    }
  }
  return n == 1;
}

// A Stockham transform of an impulse at 0 is exactly 1: every stage keeps
// an impulse in each subproblem, sums a nonzero value with exact zeros and
// multiplies it by the root of exponent 0, the exact table entry 1.
// (Bluestein's lengths round: their check is the defining sum.)
TYPED_TEST(FftTest, AnImpulseHasTheConstantTransformExactly) {
  using R = TypeParam;
  for (const index_t n : Lengths()) {
    if (!Stockham(n)) {
      continue;
    }
    std::vector<Complex<R>> x(static_cast<std::size_t>(n));
    x[0] = Complex<R>(R{1});
    for (const MemorySpace space : Spaces()) {
      for (const FftDirection direction :
           {FftDirection::kForward, FftDirection::kBackward}) {
        const std::vector<Complex<R>> got =
            RunFft<R, 1>(space, {n, 1, 1}, x, direction);
        for (std::size_t k = 0; k < got.size(); ++k) {
          if (got[k] != Complex<R>(R{1})) {
            ADD_FAILURE() << SpaceName(space) << " n " << n << " k " << k << " "
                          << got[k].real() << " " << got[k].imag();
            break;
          }
        }
      }
    }
  }
  // In 3D: the impulse at the origin.
  const Shape s{4, 6, 31};
  std::vector<Complex<R>> x(static_cast<std::size_t>(Count(s)));
  x[0] = Complex<R>(R{1});
  for (const MemorySpace space : Spaces()) {
    for (const Complex<R>& z :
         RunFft<R, 3>(space, s, x, FftDirection::kForward)) {
      ASSERT_EQ(z, Complex<R>(R{1})) << SpaceName(space);
    }
  }
}

TYPED_TEST(FftTest, AFourierModeTransformsToOneSpike) {
  using R = TypeParam;
  // x_j = exp(2 pi i m j / n): X_k = n for k = m, else 0 (exact
  // transform; the input itself is rounded, so within the tolerance).
  for (const index_t n : {12, 31, 37, 64, 97, 1000}) {
    const index_t m = n / 3;
    std::vector<Complex<R>> x(static_cast<std::size_t>(n));
    for (index_t j = 0; j < n; ++j) {
      const Wide w = Root(-(m * j), n);
      x[static_cast<std::size_t>(j)] =
          Complex<R>(static_cast<R>(w.re), static_cast<R>(w.im));
    }
    std::vector<Wide> exact(static_cast<std::size_t>(n));
    exact[static_cast<std::size_t>(m)] = {static_cast<long double>(n), 0};
    for (const MemorySpace space : Spaces()) {
      const std::vector<Complex<R>> got =
          RunFft<R, 1>(space, {n, 1, 1}, x, FftDirection::kForward);
      // The rounding of the input adds u sqrt(n) ||x|| = u ||X||.
      EXPECT_LE(RelativeError(Widen(got), exact),
                Tolerance<R>({n, 1, 1}, 1) + kUnit<R>)
          << SpaceName(space) << " n " << n;
    }
  }
}

TYPED_TEST(FftTest, BackwardOfForwardReturnsTheInputTimesTheCount) {
  using R = TypeParam;
  for (const Shape& s :
       {Shape{30, 1, 1}, Shape{101, 1, 1}, Shape{6, 35, 1}, Shape{7, 4, 33}}) {
    const std::vector<Complex<R>> x = Data<R>(s, 23);
    for (const MemorySpace space : Spaces()) {
      const Extents<3> e = ExtentsOf<3>(s);
      Array<Complex<R>, 3> a = MakeArray<Complex<R>, 3>(space, e, x);
      ASSERT_TRUE((Fft<R, 3>(FftDirection::kForward, a.view(), a.view()).ok()));
      ASSERT_TRUE(
          (Fft<R, 3>(FftDirection::kBackward, a.view(), a.view()).ok()));
      std::vector<Wide> scaled = Widen(Read(a));
      for (Wide& w : scaled) {
        w.re /= static_cast<long double>(Count(s));
        w.im /= static_cast<long double>(Count(s));
      }
      EXPECT_LE(RelativeError(scaled, Widen(x)), 2 * Tolerance<R>(s, 3))
          << SpaceName(space);
    }
  }
}

TYPED_TEST(FftTest, AnyLayoutAndSharedMemoryGiveTheSameResult) {
  using R = TypeParam;
  const Shape s{6, 10, 1};
  const std::vector<Complex<R>> x = Data<R>(s, 31);
  for (const MemorySpace space : Spaces()) {
    const std::vector<Complex<R>> left =
        RunFft<R, 2>(space, s, x, FftDirection::kForward);
    // The baseline itself against the defining sum.
    EXPECT_LE(RelativeError(Widen(left), ReferenceDft(Widen(x), s, false)),
              Tolerance<R>(s, 2))
        << SpaceName(space);
    // Right-layout output, then the transform of a subview of a larger
    // array written into the right-layout array.
    const Extents<2> e = ExtentsOf<2>(s);
    Array<Complex<R>, 2> in = MakeArray<Complex<R>, 2>(space, e, x);
    Result<Array<Complex<R>, 2>> right =
        CreateArray<Complex<R>>(space, e, LayoutRight{});
    ASSERT_TRUE(right.ok());
    ASSERT_TRUE(
        (Fft<R, 2>(FftDirection::kForward, in.view(), right->view()).ok()));
    // Read the right-layout array on the host by coordinates.
    Result<Array<Complex<R>, 2>> host =
        CreateArray<Complex<R>>(MemorySpace::kHost, e, LayoutRight{});
    ASSERT_TRUE(host.ok());
    ASSERT_TRUE(Copy(*right, *host).ok());
    for (index_t j = 0; j < s[1]; ++j) {
      for (index_t i = 0; i < s[0]; ++i) {
        ASSERT_EQ(host->view()(i, j),
                  left[static_cast<std::size_t>(i + (s[0] * j))])
            << SpaceName(space);
      }
    }
    // A subview (rows 2..7 of a 9 x 10 array) as the input.
    std::vector<Complex<R>> big(90);
    for (index_t j = 0; j < 10; ++j) {
      for (index_t i = 0; i < 6; ++i) {
        big[static_cast<std::size_t>(i + 2 + (9 * j))] =
            x[static_cast<std::size_t>(i + (6 * j))];
      }
    }
    Array<Complex<R>, 2> whole =
        MakeArray<Complex<R>, 2>(space, *MakeExtents(9, 10), big);
    const std::array<index_t, 2> offsets{2, 0};
    const std::array<index_t, 2> extents{6, 10};
    Result<ArrayView<Complex<R>, 2>> part =
        Subview(whole.view(), std::span<const index_t, 2>(offsets),
                *MakeExtents(extents[0], extents[1]));
    ASSERT_TRUE(part.ok()) << part.status().message();
    Result<Array<Complex<R>, 2>> out = CreateArray<Complex<R>>(space, e);
    ASSERT_TRUE(out.ok());
    ASSERT_TRUE((Fft<R, 2>(FftDirection::kForward, *part, out->view()).ok()));
    EXPECT_EQ(Read(*out), left) << SpaceName(space);
    // In place: the input view is the output view.
    ASSERT_TRUE((Fft<R, 2>(FftDirection::kForward, in.view(), in.view()).ok()));
    EXPECT_EQ(Read(in), left) << SpaceName(space);
  }
}

// RealFft against the first half of the defining sum, and InverseRealFft
// of the rounded exact half-spectrum against the defining sum of that
// rounded half-spectrum.
template <class R, rank_t Rank>
void CheckReal(const Shape& s, std::uint64_t seed) {
  Values v(seed);
  std::vector<R> x(static_cast<std::size_t>(Count(s)));
  for (R& value : x) {
    value = static_cast<R>(v.Next());
  }
  const std::vector<Wide> full = ReferenceDft(WidenReal(x), s, false);
  const Shape h{(s[0] / 2) + 1, s[1], s[2]};
  std::vector<Wide> half_exact(static_cast<std::size_t>(Count(h)));
  std::vector<Complex<R>> half_rounded(half_exact.size());
  for (index_t k = 0; k < Count(h); ++k) {
    const index_t k0 = k % h[0];
    const index_t rest = k / h[0];
    const Wide w = full[static_cast<std::size_t>(k0 + (s[0] * rest))];
    half_exact[static_cast<std::size_t>(k)] = w;
    half_rounded[static_cast<std::size_t>(k)] =
        Complex<R>(static_cast<R>(w.re), static_cast<R>(w.im));
  }
  for (const MemorySpace space : Spaces()) {
    Array<R, Rank> in = MakeArray<R, Rank>(space, ExtentsOf<Rank>(s), x);
    Result<Array<Complex<R>, Rank>> out =
        CreateArray<Complex<R>>(space, ExtentsOf<Rank>(h));
    ASSERT_TRUE(out.ok());
    const Status status = RealFft<R, Rank>(in.view(), out->view());
    ASSERT_TRUE(status.ok()) << status.message();
    EXPECT_LE(RelativeError(Widen(Read(*out)), half_exact),
              Tolerance<R>(s, Rank))
        << "RealFft " << SpaceName(space) << " " << s[0] << "x" << s[1] << "x"
        << s[2];
    // Inverse: the defining sum of the rounded half-spectrum.
    Array<Complex<R>, Rank> spectrum =
        MakeArray<Complex<R>, Rank>(space, ExtentsOf<Rank>(h), half_rounded);
    Result<Array<R, Rank>> back = CreateArray<R>(space, ExtentsOf<Rank>(s));
    ASSERT_TRUE(back.ok());
    const Status inverse =
        InverseRealFft<R, Rank>(spectrum.view(), back->view());
    ASSERT_TRUE(inverse.ok()) << inverse.message();
    EXPECT_LE(RelativeError(WidenReal(Read(*back)),
                            ReferenceInverseReal(Widen(half_rounded), s)),
              Tolerance<R>(s, Rank))
        << "InverseRealFft " << SpaceName(space) << " " << s[0] << "x" << s[1]
        << "x" << s[2];
  }
}

TYPED_TEST(FftTest, RealTransformsMatchTheDefiningSum) {
  using R = TypeParam;
  for (const index_t n : {1, 2, 3, 4, 8, 15, 16, 37, 64, 97, 100}) {
    CheckReal<R, 1>({n, 1, 1}, 41 + static_cast<std::uint64_t>(n));
  }
  CheckReal<R, 2>({8, 6, 1}, 43);
  CheckReal<R, 2>({7, 33, 1}, 47);
  CheckReal<R, 3>({6, 4, 5}, 53);
  CheckReal<R, 3>({5, 3, 38}, 59);
}

// InverseRealFft of a half-spectrum `z` of the real shape `s` in `space`.
template <class R, rank_t Rank>
std::vector<R> RunInverseReal(MemorySpace space, const Shape& s,
                              const std::vector<Complex<R>>& z) {
  const Shape h{(s[0] / 2) + 1, s[1], s[2]};
  Array<Complex<R>, Rank> in =
      MakeArray<Complex<R>, Rank>(space, ExtentsOf<Rank>(h), z);
  Result<Array<R, Rank>> out = CreateArray<R>(space, ExtentsOf<Rank>(s));
  EXPECT_TRUE(out.ok());
  const Status status = InverseRealFft<R, Rank>(in.view(), out->view());
  EXPECT_TRUE(status.ok()) << status.message();
  return Read(*out);
}

// Half-spectra that are not Hermitian in the self-conjugate planes (k0 = 0
// and, for even n0, k0 = n0/2): the result is the defining sum of their
// Hermitian extension's real part (fft_test_support.h).
TYPED_TEST(FftTest, InverseRealOfAnyHalfSpectrumMatchesTheDefiningSum) {
  using R = TypeParam;
  const auto check = [](auto rank, const Shape& s, std::uint64_t seed) {
    constexpr rank_t kRank = decltype(rank)::value;
    const Shape h{(s[0] / 2) + 1, s[1], s[2]};
    const std::vector<Complex<R>> z = Data<R>(h, seed);
    const std::vector<Wide> exact = ReferenceInverseReal(Widen(z), s);
    for (const MemorySpace space : Spaces()) {
      EXPECT_LE(RelativeError(WidenReal(RunInverseReal<R, kRank>(space, s, z)),
                              exact),
                Tolerance<R>(s, kRank))
          << SpaceName(space) << " " << s[0] << "x" << s[1] << "x" << s[2];
    }
  };
  for (const index_t n : {1, 2, 9, 10, 37, 74}) {
    check(std::integral_constant<rank_t, 1>{}, {n, 1, 1},
          61 + static_cast<std::uint64_t>(n));
  }
  check(std::integral_constant<rank_t, 2>{}, {1, 3, 1}, 67);
  check(std::integral_constant<rank_t, 2>{}, {6, 5, 1}, 71);
  check(std::integral_constant<rank_t, 3>{}, {4, 3, 6}, 73);
  check(std::integral_constant<rank_t, 3>{}, {74, 2, 3}, 79);
}

// The bit patterns of real values.
template <class R>
auto Bits(const std::vector<R>& values) {
  using U = std::conditional_t<sizeof(R) == 4, std::uint32_t, std::uint64_t>;
  std::vector<U> bits(values.size());
  std::ranges::transform(values, bits.begin(),
                         [](R v) { return std::bit_cast<U>(v); });
  return bits;
}

// Imaginary parts of Z(0) and Z(n0/2), which a Hermitian spectrum lacks,
// do not change the result at all: the same length-10 spectrum with and
// without them gives the same bits.
TYPED_TEST(FftTest, InverseRealIgnoresImaginaryPartsAHermitianSpectrumLacks) {
  using R = TypeParam;
  const index_t n = 10;
  std::vector<Complex<R>> z(6);
  for (index_t k = 0; k < 6; ++k) {
    z[static_cast<std::size_t>(k)] =
        Complex<R>(static_cast<R>(k + 1), static_cast<R>(k % 3));
  }
  std::vector<Complex<R>> changed = z;
  changed[0] = Complex<R>(z[0].real(), R{5});
  changed[5] = Complex<R>(z[5].real(), R{-3});
  z[0] = Complex<R>(z[0].real(), R{0});
  z[5] = Complex<R>(z[5].real(), R{0});
  for (const MemorySpace space : Spaces()) {
    const std::vector<R> plain = RunInverseReal<R, 1>(space, {n, 1, 1}, z);
    const std::vector<R> other =
        RunInverseReal<R, 1>(space, {n, 1, 1}, changed);
    EXPECT_EQ(plain, other) << SpaceName(space);
    // The same bits (value equality does not tell -0 from +0).
    EXPECT_EQ(Bits(plain), Bits(other)) << SpaceName(space);
  }
}

// Parts a Hermitian spectrum cannot have, of magnitude 2^59, do not enter
// the arithmetic: Z(0) = 1 + i 2^59 gives the constant 1, Z(n/2) = 1 +
// i 2^59 gives (-1)^j (each plane alone; n = 10, a Stockham length, and
// n = 74, an even Bluestein length), and the 1 x 3 half-spectrum
// (1, 2^59, -2^59), whose Hermitian part is (1, 0, 0), gives (1, 1, 1).
// The expected values are exact.
TYPED_TEST(FftTest, InverseRealDropsTheNonHermitianPartsBeforeTransforming) {
  using R = TypeParam;
  const R big = std::ldexp(R{1}, 59);
  for (const index_t n : {10, 74}) {
    for (const index_t plane : {index_t{0}, n / 2}) {
      std::vector<Complex<R>> z(static_cast<std::size_t>((n / 2) + 1));
      z[static_cast<std::size_t>(plane)] = Complex<R>(R{1}, big);
      std::vector<Wide> exact(static_cast<std::size_t>(n));
      for (index_t j = 0; j < n; ++j) {
        exact[static_cast<std::size_t>(j)] = {
            (plane == 0 || j % 2 == 0) ? 1.0L : -1.0L, 0};
      }
      for (const MemorySpace space : Spaces()) {
        EXPECT_LE(
            RelativeError(WidenReal(RunInverseReal<R, 1>(space, {n, 1, 1}, z)),
                          exact),
            Tolerance<R>({n, 1, 1}, 1))
            << SpaceName(space) << " n " << n << " plane " << plane;
      }
    }
  }
  const std::vector<Complex<R>> z{Complex<R>(R{1}), Complex<R>(big),
                                  Complex<R>(-big)};
  const std::vector<Wide> ones(3, Wide{1, 0});
  for (const MemorySpace space : Spaces()) {
    EXPECT_LE(RelativeError(
                  WidenReal(RunInverseReal<R, 2>(space, {1, 3, 1}, z)), ones),
              Tolerance<R>({1, 3, 1}, 2))
        << SpaceName(space);
  }
}

TYPED_TEST(FftTest, EmptyArraysAreAccepted) {
  using R = TypeParam;
  for (const MemorySpace space : Spaces()) {
    Result<Array<Complex<R>, 2>> a =
        CreateArray<Complex<R>>(space, *MakeExtents(0, 5));
    ASSERT_TRUE(a.ok());
    EXPECT_TRUE((Fft<R, 2>(FftDirection::kForward, a->view(), a->view()).ok()));
    Result<Array<R, 2>> r = CreateArray<R>(space, *MakeExtents(4, 0));
    Result<Array<Complex<R>, 2>> c =
        CreateArray<Complex<R>>(space, *MakeExtents(3, 0));
    ASSERT_TRUE(r.ok());
    ASSERT_TRUE(c.ok());
    EXPECT_TRUE((RealFft<R, 2>(r->view(), c->view()).ok()));
    EXPECT_TRUE((InverseRealFft<R, 2>(c->view(), r->view()).ok()));
  }
}

// ------------------------------------------------------------- refusals

// A view of `count` elements at `data` labelled with `space`, without
// allocation (the routines refuse before they access it).
template <class T, rank_t Rank>
ArrayView<T, Rank> Labelled(T* data, index_t count, MemorySpace space,
                            const Extents<Rank>& e) {
  Result<ArrayView<T, Rank>> v =
      MakeArrayView(View<T>(data, count, space), *MakeLayout(e, LayoutLeft{}));
  EXPECT_TRUE(v.ok());
  return *v;
}

// Whether every value still is the sentinel.
template <class T>
bool Untouched(const std::vector<T>& values, T sentinel) {
  return std::ranges::all_of(values, [&](const T& v) { return v == sentinel; });
}

// Buffers for the refusal tests: complex and real inputs of 1, outputs of
// the sentinel 7, each large enough for every view made over it.
template <class R>
struct Operands {
  std::vector<Complex<R>> cin = std::vector<Complex<R>>(16, Complex<R>(R{1}));
  std::vector<Complex<R>> cout = std::vector<Complex<R>>(16, Complex<R>(R{7}));
  std::vector<R> rin = std::vector<R>(16, R{1});
  std::vector<R> rout = std::vector<R>(16, R{7});
  [[nodiscard]] bool OutputsUntouched() const {
    return Untouched(cout, Complex<R>(R{7})) && Untouched(rout, R{7});
  }
};

// Expects `status` to be the refusal `code` and, checked right after the
// call, the outputs of `o` unchanged.
template <class R>
void ExpectRefused(const Status& status, ErrorCode code, const Operands<R>& o,
                   const char* what) {
  EXPECT_EQ(status.code(), code) << what << ": " << status.message();
  EXPECT_TRUE(o.OutputsUntouched()) << what;
}

TYPED_TEST(FftTest, RefusesADirectionOutsideItsEnumerators) {
  using R = TypeParam;
  Operands<R> o;
  const Extents<1> e = *MakeExtents(4);
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  const auto bad = static_cast<FftDirection>(2);
  ExpectRefused(Fft<R, 1>(bad, Labelled(o.cin.data(), 4, MemorySpace::kHost, e),
                          Labelled(o.cout.data(), 4, MemorySpace::kHost, e)),
                ErrorCode::kInvalidArgument, o, "Fft");
}

TYPED_TEST(FftTest, RefusesExtentsThatDoNotAgree) {
  using R = TypeParam;
  Operands<R> o;
  const MemorySpace h = MemorySpace::kHost;
  ExpectRefused(Fft<R, 2>(FftDirection::kForward,
                          Labelled(o.cin.data(), 12, h, *MakeExtents(3, 4)),
                          Labelled(o.cout.data(), 12, h, *MakeExtents(4, 3))),
                ErrorCode::kShape, o, "Fft");
  // The half-spectrum of 6 x 2 is 4 x 2, not 3 x 2 or 4 x 3.
  ExpectRefused(
      RealFft<R, 2>(Labelled(o.rin.data(), 12, h, *MakeExtents(6, 2)),
                    Labelled(o.cout.data(), 6, h, *MakeExtents(3, 2))),
      ErrorCode::kShape, o, "RealFft, first extent");
  ExpectRefused(
      RealFft<R, 2>(Labelled(o.rin.data(), 12, h, *MakeExtents(6, 2)),
                    Labelled(o.cout.data(), 12, h, *MakeExtents(4, 3))),
      ErrorCode::kShape, o, "RealFft, second extent");
  // The half of 5 is 3: a 4 x 2 half-spectrum is refused for 5 x 2.
  ExpectRefused(
      InverseRealFft<R, 2>(Labelled(o.cin.data(), 8, h, *MakeExtents(4, 2)),
                           Labelled(o.rout.data(), 10, h, *MakeExtents(5, 2))),
      ErrorCode::kShape, o, "InverseRealFft, first extent");
  ExpectRefused(
      InverseRealFft<R, 2>(Labelled(o.cin.data(), 6, h, *MakeExtents(3, 2)),
                           Labelled(o.rout.data(), 15, h, *MakeExtents(5, 3))),
      ErrorCode::kShape, o, "InverseRealFft, second extent");
}

TYPED_TEST(FftTest, RefusesARealFirstExtentOfZero) {
  using R = TypeParam;
  Operands<R> o;
  const MemorySpace h = MemorySpace::kHost;
  // n0 = 0 would give a half-spectrum of extent 1: refused, not written.
  ExpectRefused(
      RealFft<R, 2>(Labelled(o.rin.data(), 0, h, *MakeExtents(0, 3)),
                    Labelled(o.cout.data(), 3, h, *MakeExtents(1, 3))),
      ErrorCode::kShape, o, "RealFft");
  ExpectRefused(
      InverseRealFft<R, 2>(Labelled(o.cin.data(), 3, h, *MakeExtents(1, 3)),
                           Labelled(o.rout.data(), 0, h, *MakeExtents(0, 3))),
      ErrorCode::kShape, o, "InverseRealFft");
}

TYPED_TEST(FftTest, RefusesOperandsInDifferentSpaces) {
  using R = TypeParam;
  Operands<R> o;
  const MemorySpace h = MemorySpace::kHost;
  const MemorySpace d = MemorySpace::kDevice;
  // The outputs are labelled device (host memory, never accessed).
  const Extents<1> e = *MakeExtents(4);
  const Extents<1> half = *MakeExtents(3);
  ExpectRefused(
      Fft<R, 1>(FftDirection::kForward, Labelled(o.cin.data(), 4, h, e),
                Labelled(o.cout.data(), 4, d, e)),
      ErrorCode::kMemoryAccess, o, "Fft");
  ExpectRefused(RealFft<R, 1>(Labelled(o.rin.data(), 4, h, e),
                              Labelled(o.cout.data(), 3, d, half)),
                ErrorCode::kMemoryAccess, o, "RealFft");
  ExpectRefused(InverseRealFft<R, 1>(Labelled(o.cin.data(), 3, h, half),
                                     Labelled(o.rout.data(), 4, d, e)),
                ErrorCode::kMemoryAccess, o, "InverseRealFft");
}

TYPED_TEST(FftTest, RefusesAnExtentAbove2To40) {
  using R = TypeParam;
  Operands<R> o;
  const MemorySpace h = MemorySpace::kHost;
  // Arrays without elements (the other extent is 0).
  const index_t big = index_t{1} << 41;
  const Extents<2> e = *MakeExtents(big, 0);
  const Extents<2> half = *MakeExtents((big / 2) + 1, 0);
  ExpectRefused(
      Fft<R, 2>(FftDirection::kForward, Labelled(o.cin.data(), 0, h, e),
                Labelled(o.cout.data(), 0, h, e)),
      ErrorCode::kOverflow, o, "Fft");
  ExpectRefused(RealFft<R, 2>(Labelled(o.rin.data(), 0, h, e),
                              Labelled(o.cout.data(), 0, h, half)),
                ErrorCode::kOverflow, o, "RealFft");
  ExpectRefused(InverseRealFft<R, 2>(Labelled(o.cin.data(), 0, h, half),
                                     Labelled(o.rout.data(), 0, h, e)),
                ErrorCode::kOverflow, o, "InverseRealFft");
}

TYPED_TEST(FftTest, RefusesMoreThan2To59Elements) {
  using R = TypeParam;
  Operands<R> o;
  const MemorySpace h = MemorySpace::kHost;
  // 2^30 x 2^30 elements: the views claim memory they do not have, and the
  // routines refuse before any access.
  const index_t n = index_t{1} << 30;
  const index_t count = index_t{1} << 60;
  const Extents<2> e = *MakeExtents(n, n);
  const Extents<2> half = *MakeExtents((n / 2) + 1, n);
  ExpectRefused(
      Fft<R, 2>(FftDirection::kForward, Labelled(o.cin.data(), count, h, e),
                Labelled(o.cout.data(), count, h, e)),
      ErrorCode::kOverflow, o, "Fft");
  ExpectRefused(RealFft<R, 2>(Labelled(o.rin.data(), count, h, e),
                              Labelled(o.cout.data(), count, h, half)),
                ErrorCode::kOverflow, o, "RealFft");
  ExpectRefused(InverseRealFft<R, 2>(Labelled(o.cin.data(), count, h, half),
                                     Labelled(o.rout.data(), count, h, e)),
                ErrorCode::kOverflow, o, "InverseRealFft");
}

TYPED_TEST(FftTest, RefusesTheDeviceWhereItIsUnavailable) {
  using R = TypeParam;
  if (kDeviceBuild) {
    // The CUDA build requires the device, so nothing is refused there; the
    // refusal of a host-compiled translation unit is shown by
    // imce.foundation.fft.mixed.cuda.
    EXPECT_TRUE(DeviceAvailable());
    return;
  }
  Operands<R> o;
  const MemorySpace d = MemorySpace::kDevice;
  const Extents<1> e = *MakeExtents(4);
  const Extents<1> half = *MakeExtents(3);
  ExpectRefused(
      Fft<R, 1>(FftDirection::kForward, Labelled(o.cin.data(), 4, d, e),
                Labelled(o.cout.data(), 4, d, e)),
      ErrorCode::kUnavailable, o, "Fft");
  ExpectRefused(RealFft<R, 1>(Labelled(o.rin.data(), 4, d, e),
                              Labelled(o.cout.data(), 3, d, half)),
                ErrorCode::kUnavailable, o, "RealFft");
  ExpectRefused(InverseRealFft<R, 1>(Labelled(o.cin.data(), 3, d, half),
                                     Labelled(o.rout.data(), 4, d, e)),
                ErrorCode::kUnavailable, o, "InverseRealFft");
}

}  // namespace
}  // namespace imce::internal_fft_test
