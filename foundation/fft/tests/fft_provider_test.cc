// SPDX-License-Identifier: Apache-2.0
// Tests of fft_provider.h (CTX-F-FFT, A1, ADR 0016): the selection of the
// providers of foundation.fft, and the parity of the FFTW provider (host
// calls, IMCE_WITH_FFTW) and the cuFFT provider (device calls,
// IMCE_WITH_CUFFT) with the IMCE implementation. On the same inputs each
// path, selected in turn, is checked against the defining sums evaluated in
// long double (fft_test_support.h, trig_test_support.h) within the test
// tolerance of fft_test.cc and trig_transform_test.cc, 16 u (1 + log2 L)
// per dimension, and the two paths within twice that tolerance of each
// other (relative to the norm of the exact transform: the triangle
// inequality through the exact transform). The line counter of the
// provider shows that the provider computed one line transform per
// transformed dimension of each call and none when the IMCE implementation
// is selected. In a build without a provider its part checks that the
// provider is not built in and cannot be selected, and nothing else.
#include "imce/foundation/fft/fft_provider.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "fft_test_support.h"
#include "imce/foundation/array/array.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/scalars/complex.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/fft/fft.h"
#include "imce/foundation/fft/trig_transform.h"
#include "imce/foundation/runtime/memory_space.h"
#include "trig_test_support.h"

namespace imce::internal_fft_test {
namespace {

#ifdef IMCE_FFT_REQUIRE_FFTW
constexpr bool kFftwBuild = true;
#else
constexpr bool kFftwBuild = false;
#endif
#ifdef IMCE_FFT_REQUIRE_CUFFT
constexpr bool kCufftBuild = true;
#else
constexpr bool kCufftBuild = false;
#endif

// A provider and a space outside their enumerators.
// NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
constexpr auto kBadProvider = static_cast<FftProvider>(7);
// NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
constexpr auto kBadSpace = static_cast<MemorySpace>(7);

// The provider of each space and whether this build has it.
FftProvider ProviderOf(MemorySpace space) {
  return space == MemorySpace::kHost ? FftProvider::kFftw : FftProvider::kCufft;
}

bool Built(MemorySpace space) {
  return space == MemorySpace::kHost ? kFftwBuild : kCufftBuild;
}

FftProvider DefaultOf(MemorySpace space) {
  return Built(space) ? ProviderOf(space) : FftProvider::kImce;
}

std::string ProviderName(FftProvider p) {
  switch (p) {
    case FftProvider::kImce:
      return "imce";
    case FftProvider::kFftw:
      return "fftw";
    case FftProvider::kCufft:
      return "cufft";
  }
  return "?";
}

// Every test restores the default selection of both spaces.
class FftProviderTest : public ::testing::Test {
 protected:
  void TearDown() override {
    for (const MemorySpace space : {MemorySpace::kHost, MemorySpace::kDevice}) {
      EXPECT_TRUE(SelectFftProvider(space, DefaultOf(space)).ok());
    }
  }
};

template <class R>
class FftProviderParityTest : public FftProviderTest {};
using RealTypes = ::testing::Types<float, double>;
TYPED_TEST_SUITE(FftProviderParityTest, RealTypes);

// Declared first: no test has changed the selection yet.
TEST_F(FftProviderTest, TheDefaultIsTheProviderOfEachSpaceWhenBuiltIn) {
  EXPECT_EQ(SelectedFftProvider(MemorySpace::kHost),
            kFftwBuild ? FftProvider::kFftw : FftProvider::kImce);
  EXPECT_EQ(SelectedFftProvider(MemorySpace::kDevice),
            kCufftBuild ? FftProvider::kCufft : FftProvider::kImce);
}

TEST_F(FftProviderTest, ProvidersAreBuiltInExactlyAsTheBuildRequires) {
  EXPECT_TRUE(FftProviderBuilt(FftProvider::kImce));
  EXPECT_EQ(FftProviderBuilt(FftProvider::kFftw), kFftwBuild);
  EXPECT_EQ(FftProviderBuilt(FftProvider::kCufft), kCufftBuild);
  EXPECT_FALSE(FftProviderBuilt(kBadProvider));
  EXPECT_EQ(FftProviderLineCount(FftProvider::kImce), 0U);
  EXPECT_EQ(FftProviderLineCount(kBadProvider), 0U);
  EXPECT_EQ(SelectedFftProvider(kBadSpace), FftProvider::kImce);
}

TEST_F(FftProviderTest, SelectsTheImceImplementationForEitherSpace) {
  for (const MemorySpace space : {MemorySpace::kHost, MemorySpace::kDevice}) {
    EXPECT_TRUE(SelectFftProvider(space, FftProvider::kImce).ok());
    EXPECT_EQ(SelectedFftProvider(space), FftProvider::kImce);
  }
}

// The selections of both spaces.
struct Selection {
  FftProvider host;
  FftProvider device;
};

std::string Describe(const Selection& s) {
  return "from host " + ProviderName(s.host) + ", device " +
         ProviderName(s.device);
}

// Checks that both spaces have the selections `s`, right after `what`.
void ExpectSelection(const Selection& s, const std::string& what) {
  EXPECT_EQ(SelectedFftProvider(MemorySpace::kHost), s.host) << what;
  EXPECT_EQ(SelectedFftProvider(MemorySpace::kDevice), s.device) << what;
}

// The selections the refusals start from: the defaults and, for each space
// whose provider is built in, the IMCE implementation there (the selection
// other than the default), in one space and in both.
std::vector<Selection> Starts() {
  const FftProvider host = DefaultOf(MemorySpace::kHost);
  const FftProvider device = DefaultOf(MemorySpace::kDevice);
  std::vector<Selection> starts{{host, device}};
  if (kFftwBuild) {
    starts.push_back({FftProvider::kImce, device});
  }
  if (kCufftBuild) {
    starts.push_back({host, FftProvider::kImce});
  }
  if (kFftwBuild && kCufftBuild) {
    starts.push_back({FftProvider::kImce, FftProvider::kImce});
  }
  return starts;
}

void SelectBoth(const Selection& s) {
  ASSERT_TRUE(SelectFftProvider(MemorySpace::kHost, s.host).ok());
  ASSERT_TRUE(SelectFftProvider(MemorySpace::kDevice, s.device).ok());
  ExpectSelection(s, "start " + Describe(s));
}

TEST_F(FftProviderTest, SelectsABuiltProviderAndRefusesAnotherWithUnavailable) {
  for (const Selection& start : Starts()) {
    for (const MemorySpace space : {MemorySpace::kHost, MemorySpace::kDevice}) {
      SelectBoth(start);
      const Status status = SelectFftProvider(space, ProviderOf(space));
      const std::string what = ProviderName(ProviderOf(space)) + " for the " +
                               SpaceName(space) + " " + Describe(start);
      if (Built(space)) {
        EXPECT_TRUE(status.ok()) << status.message() << " " << what;
        Selection after = start;
        (space == MemorySpace::kHost ? after.host : after.device) =
            ProviderOf(space);
        ExpectSelection(after, what);
      } else {
        EXPECT_EQ(status.code(), ErrorCode::kUnavailable) << what;
        ExpectSelection(start, what);
      }
    }
  }
}

TEST_F(FftProviderTest, RefusesAProviderOutsideTheEnumerators) {
  for (const Selection& start : Starts()) {
    for (const MemorySpace space : {MemorySpace::kHost, MemorySpace::kDevice}) {
      SelectBoth(start);
      EXPECT_EQ(SelectFftProvider(space, kBadProvider).code(),
                ErrorCode::kInvalidArgument);
      ExpectSelection(start, "provider 7 for the " + SpaceName(space) + " " +
                                 Describe(start));
    }
  }
}

TEST_F(FftProviderTest, RefusesASpaceOutsideTheEnumerators) {
  for (const Selection& start : Starts()) {
    for (const FftProvider provider :
         {FftProvider::kImce, FftProvider::kFftw, FftProvider::kCufft}) {
      SelectBoth(start);
      EXPECT_EQ(SelectFftProvider(kBadSpace, provider).code(),
                ErrorCode::kInvalidArgument);
      ExpectSelection(
          start, ProviderName(provider) + " for space 7 " + Describe(start));
    }
  }
}

TEST_F(FftProviderTest, RefusesAProviderThatDoesNotServeTheSpace) {
  for (const Selection& start : Starts()) {
    SelectBoth(start);
    EXPECT_EQ(SelectFftProvider(MemorySpace::kHost, FftProvider::kCufft).code(),
              ErrorCode::kInvalidArgument);
    ExpectSelection(start, "cufft for the host " + Describe(start));
    SelectBoth(start);
    EXPECT_EQ(
        SelectFftProvider(MemorySpace::kDevice, FftProvider::kFftw).code(),
        ErrorCode::kInvalidArgument);
    ExpectSelection(start, "fftw for the device " + Describe(start));
  }
}

// Pseudo-random complex and real data of a shape.
template <class R>
std::vector<Complex<R>> ComplexData(const Shape& s, std::uint64_t seed) {
  Values v(seed);
  std::vector<Complex<R>> x(static_cast<std::size_t>(Count(s)));
  for (Complex<R>& z : x) {
    const auto re = static_cast<R>(v.Next());
    const auto im = static_cast<R>(v.Next());
    z = Complex<R>(re, im);
  }
  return x;
}

// The number of dimensions of extent above 1 among the first `rank`.
index_t Transformed(const Shape& s, int rank) {
  index_t n = 0;
  for (int d = 0; d < rank; ++d) {
    n += s[static_cast<std::size_t>(d)] > 1 ? 1 : 0;
  }
  return n;
}

// The relative distance of two results, scaled by the exact norm.
long double Apart(const std::vector<Wide>& a, const std::vector<Wide>& b,
                  const std::vector<Wide>& exact) {
  std::vector<Wide> d(a.size());
  for (std::size_t i = 0; i < a.size(); ++i) {
    d[i] = a[i] - b[i];
  }
  const long double scale = Norm(exact);
  return scale == 0 ? Norm(d) : Norm(d) / scale;
}

// Runs `call` with `provider` selected for `space`, checks the provider's
// line count grew by `lines` (0 for the IMCE implementation) and returns
// the widened result.
template <class Call>
std::vector<Wide> With(MemorySpace space, FftProvider provider,
                       std::uint64_t lines, const Call& call) {
  EXPECT_TRUE(SelectFftProvider(space, provider).ok());
  const std::uint64_t before = FftProviderLineCount(ProviderOf(space));
  std::vector<Wide> got = call();
  const std::uint64_t after = FftProviderLineCount(ProviderOf(space));
  EXPECT_EQ(after - before, provider == FftProvider::kImce ? 0 : lines)
      << ProviderName(provider) << " " << SpaceName(space);
  return got;
}

// Checks both paths against `exact` within `tolerance` and each other
// within twice it; in a build without the provider of the space, only that
// it is not built in.
template <class Call>
void Compare(MemorySpace space, std::uint64_t lines,
             const std::vector<Wide>& exact, long double tolerance,
             const std::string& what, const Call& call) {
  if (!Built(space)) {
    EXPECT_FALSE(FftProviderBuilt(ProviderOf(space)));
    return;
  }
  const std::vector<Wide> imce = With(space, FftProvider::kImce, lines, call);
  const std::vector<Wide> provider =
      With(space, ProviderOf(space), lines, call);
  EXPECT_LE(RelativeError(imce, exact), tolerance)
      << "imce " << what << " " << SpaceName(space);
  EXPECT_LE(RelativeError(provider, exact), tolerance)
      << ProviderName(ProviderOf(space)) << " " << what << " "
      << SpaceName(space);
  EXPECT_LE(Apart(provider, imce, exact), 2 * tolerance)
      << "parity " << what << " " << SpaceName(space);
}

std::string ShapeName(const Shape& s) {
  return std::to_string(s[0]) + "x" + std::to_string(s[1]) + "x" +
         std::to_string(s[2]);
}

template <class R, rank_t Rank>
void CheckFft(const Shape& s, std::uint64_t seed) {
  const std::vector<Complex<R>> x = ComplexData<R>(s, seed);
  const Extents<Rank> e = ExtentsOf<Rank>(s);
  for (const bool backward : {false, true}) {
    const std::vector<Wide> exact = ReferenceDft(Widen(x), s, backward);
    for (const MemorySpace space : Spaces()) {
      Compare(space, static_cast<std::uint64_t>(Transformed(s, Rank)), exact,
              Tolerance<R>(s, Rank),
              std::string("Fft ") + (backward ? "backward " : "forward ") +
                  ShapeName(s),
              [&] {
                Array<Complex<R>, Rank> in =
                    MakeArray<Complex<R>, Rank>(space, e, x);
                Result<Array<Complex<R>, Rank>> out =
                    CreateArray<Complex<R>>(space, e);
                EXPECT_TRUE(out.ok());
                const Status status = Fft<R, Rank>(
                    backward ? FftDirection::kBackward : FftDirection::kForward,
                    in.view(), out->view());
                EXPECT_TRUE(status.ok()) << status.message();
                return Widen(Read(*out));
              });
    }
  }
}

template <class R, rank_t Rank>
void CheckReal(const Shape& s, std::uint64_t seed) {
  Values v(seed);
  std::vector<R> x(static_cast<std::size_t>(Count(s)));
  for (R& value : x) {
    value = static_cast<R>(v.Next());
  }
  const Shape h{(s[0] / 2) + 1, s[1], s[2]};
  // The half-spectrum of the defining sum of the real input.
  const std::vector<Wide> full = ReferenceDft(WidenReal(x), s, false);
  std::vector<Wide> half(static_cast<std::size_t>(Count(h)));
  for (index_t i = 0; i < Count(h); ++i) {
    const index_t k0 = i % h[0];
    const index_t rest = i / h[0];
    half[static_cast<std::size_t>(i)] =
        full[static_cast<std::size_t>(k0 + (s[0] * rest))];
  }
  for (const MemorySpace space : Spaces()) {
    Compare(space, static_cast<std::uint64_t>(Transformed(s, Rank)), half,
            Tolerance<R>(s, Rank), "RealFft " + ShapeName(s), [&] {
              Array<R, Rank> in =
                  MakeArray<R, Rank>(space, ExtentsOf<Rank>(s), x);
              Result<Array<Complex<R>, Rank>> out =
                  CreateArray<Complex<R>>(space, ExtentsOf<Rank>(h));
              EXPECT_TRUE(out.ok());
              const Status status = RealFft<R, Rank>(in.view(), out->view());
              EXPECT_TRUE(status.ok()) << status.message();
              return Widen(Read(*out));
            });
  }
  // A pseudo-random half-spectrum, not Hermitian in the self-conjugate
  // planes.
  const std::vector<Complex<R>> z = ComplexData<R>(h, seed + 1000);
  const std::vector<Wide> exact = ReferenceInverseReal(Widen(z), s);
  for (const MemorySpace space : Spaces()) {
    Compare(space, static_cast<std::uint64_t>(Transformed(s, Rank)), exact,
            Tolerance<R>(s, Rank), "InverseRealFft " + ShapeName(s), [&] {
              Array<Complex<R>, Rank> in =
                  MakeArray<Complex<R>, Rank>(space, ExtentsOf<Rank>(h), z);
              Result<Array<R, Rank>> out =
                  CreateArray<R>(space, ExtentsOf<Rank>(s));
              EXPECT_TRUE(out.ok());
              const Status status =
                  InverseRealFft<R, Rank>(in.view(), out->view());
              EXPECT_TRUE(status.ok()) << status.message();
              return WidenReal(Read(*out));
            });
  }
}

template <class R, rank_t Rank>
void CheckTrig(TrigKind kind, const Shape& s, std::uint64_t seed) {
  const std::vector<R> x = RealData<R>(s, seed);
  const std::vector<long double> wide(x.begin(), x.end());
  const std::vector<Wide> exact = Reference(kind, wide, s, Rank);
  for (const MemorySpace space : Spaces()) {
    // Every dimension is transformed by a complex transform of length at
    // least 2.
    Compare(space, static_cast<std::uint64_t>(Rank), exact,
            Tolerance<R>(s, Rank, 2), Name(kind) + " " + ShapeName(s), [&] {
              Array<R, Rank> in =
                  MakeArray<R, Rank>(space, ExtentsOf<Rank>(s), x);
              Result<Array<R, Rank>> out =
                  CreateArray<R>(space, ExtentsOf<Rank>(s));
              EXPECT_TRUE(out.ok());
              const Status status =
                  TrigTransform<R, Rank>(kind, in.view(), out->view());
              EXPECT_TRUE(status.ok()) << status.message();
              return WidenReal(Read(*out));
            });
  }
}

TYPED_TEST(FftProviderParityTest, FftAgreesWithTheDefiningSumOnBothPaths) {
  using R = TypeParam;
  // Powers of two, mixed radices, radix 31, Bluestein lengths (prime
  // factors 97, 257 and 1009).
  for (const index_t n :
       {2, 3, 7, 16, 31, 60, 64, 97, 100, 257, 720, 1009, 1024}) {
    CheckFft<R, 1>({n, 1, 1}, 101 + static_cast<std::uint64_t>(n));
  }
  CheckFft<R, 2>({6, 5, 1}, 103);
  CheckFft<R, 2>({37, 4, 1}, 107);
  CheckFft<R, 2>({1, 9, 1}, 109);
  CheckFft<R, 3>({4, 3, 7}, 113);
  CheckFft<R, 3>({5, 1, 33}, 127);
}

TYPED_TEST(FftProviderParityTest, RealTransformsAgreeWithTheDefiningSums) {
  using R = TypeParam;
  for (const index_t n : {1, 2, 9, 16, 37, 100}) {
    CheckReal<R, 1>({n, 1, 1}, 131 + static_cast<std::uint64_t>(n));
  }
  CheckReal<R, 2>({6, 5, 1}, 137);
  CheckReal<R, 3>({4, 3, 6}, 139);
}

TYPED_TEST(FftProviderParityTest, TrigTransformsAgreeWithTheDefiningSums) {
  using R = TypeParam;
  for (const TrigKind kind : Kinds()) {
    for (const index_t n : {2, 5, 16, 37, 64, 97}) {
      CheckTrig<R, 1>(kind, {n, 1, 1}, 149 + static_cast<std::uint64_t>(n));
    }
    CheckTrig<R, 2>(kind, {6, 5, 1}, 151);
    CheckTrig<R, 3>(kind, {4, 3, 7}, 157);
  }
}

}  // namespace
}  // namespace imce::internal_fft_test
