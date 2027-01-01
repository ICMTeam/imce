// SPDX-License-Identifier: Apache-2.0
// kernels.observe norms, distances, mesh norms and integrals: exact small
// cases, extended-precision and exact-integer references computed here,
// mesh norms of sin(2 pi x) and the midpoint integral of x^2 against their
// closed forms, the pointwise distance (not the difference of the peaks),
// no intermediate overflow or underflow, refusals, non-finite values and
// the work charged.
#include "imce/kernels/observe/norm.h"

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numbers>
#include <random>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "gtest/gtest.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/mesh/tensor_grid.h"
#include "imce/kernels/mesh/uniform_mesh.h"
#include "imce/kernels/observe/work.h"

namespace imce {
namespace {

constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kMax = std::numeric_limits<double>::max();
constexpr std::uint64_t kMaxCount = std::numeric_limits<std::uint64_t>::max();
constexpr NormKind kKinds[] = {NormKind::kMax, NormKind::kOne, NormKind::kTwo};

// The extended-precision references need more digits than a double.
static_assert(std::numeric_limits<long double>::digits >= 64);

// The unit roundoff of a double, 2^-53, in which the stated bounds of
// norm.h are given.
constexpr long double kUnit = 0x1p-53L;
// The stated relative bounds of norm.h for n values: (n + 2) u for a vector
// norm, (n + 3) u for a distance or a mesh norm.
long double VectorBound(std::size_t n) { return (n + 2.0L) * kUnit; }
long double DistanceBound(std::size_t n) { return (n + 3.0L) * kUnit; }
// The rounding of the inputs computed by the tests themselves: a centre
// (two roundings) and its sine (libm, within 2 ulp) shift a value by less
// than 16 u of the largest value, here 1.
constexpr long double kInputRounding = 16.0L * kUnit;
// A long double reference (64-bit significand) of non-negative parts rounded
// at most three times: within 3 2^-64 < 2^-62, relatively.
constexpr long double kReferenceRounding = 0x1p-62L;

ArrayView<double, 1> Vector(std::vector<double>& memory,
                            MemorySpace space = MemorySpace::kHost) {
  const auto size = static_cast<extent_t>(memory.size());
  Result<ArrayView<double, 1>> view =
      MakeArrayView(View<double>(memory.data(), size, space),
                    *MakeLayout(*MakeExtents(size), LayoutLeft{}));
  EXPECT_TRUE(view.ok());
  return *view;
}

UniformMesh Mesh(double lower, double upper, extent_t cells,
                 MeshBoundary boundary = MeshBoundary::kBounded) {
  Result<UniformMesh> mesh = MakeUniformMesh(lower, upper, cells, boundary);
  EXPECT_TRUE(mesh.ok());
  return *mesh;
}

struct Computed {
  Status status;
  double value = -7.0;
  ObserveWork work;
};

Computed Norm(NormKind kind, std::vector<double> x, ObserveWork work = {}) {
  Computed result;
  result.work = work;
  result.status = VectorNorm(kind, Vector(x), result.value, result.work);
  return result;
}

Computed Distance(NormKind kind, std::vector<double> a, std::vector<double> b,
                  ObserveWork work = {}) {
  Computed result;
  result.work = work;
  result.status =
      DistanceNorm(kind, Vector(a), Vector(b), result.value, result.work);
  return result;
}

Computed OnMesh(NormKind kind, const UniformMesh& mesh, std::vector<double> v) {
  Computed result;
  result.status = MeshNorm(kind, mesh, Vector(v), result.value, result.work);
  return result;
}

Computed Integral(const UniformMesh& mesh, std::vector<double> v) {
  Computed result;
  result.status = MeshIntegral(mesh, Vector(v), result.value, result.work);
  return result;
}

double Ok(const Computed& computed) {
  EXPECT_TRUE(computed.status.ok()) << computed.status.message();
  return computed.value;
}

TEST(VectorNorm, HasTheValuesOfItsDefinition) {
  EXPECT_EQ(Ok(Norm(NormKind::kMax, {3.0, -4.0})), 4.0);
  EXPECT_EQ(Ok(Norm(NormKind::kOne, {3.0, -4.0})), 7.0);
  EXPECT_EQ(Ok(Norm(NormKind::kTwo, {3.0, -4.0})), 5.0);
  for (const NormKind kind : kKinds) {
    EXPECT_EQ(Ok(Norm(kind, {})), 0.0);
    EXPECT_EQ(Ok(Norm(kind, {-0.0, 0.0})), 0.0);
    EXPECT_EQ(Ok(Norm(kind, {std::ldexp(1.0, -1074)})), std::ldexp(1.0, -1074));
  }
}

// Sum |x| and sqrt(sum x^2) in extended precision.
long double ReferenceNorm(NormKind kind, const std::vector<double>& x) {
  long double sum = 0.0L;
  for (const double value : x) {
    sum += kind == NormKind::kOne ? std::fabs(static_cast<long double>(value))
                                  : static_cast<long double>(value) * value;
  }
  return kind == NormKind::kOne ? sum : std::sqrt(sum);
}

TEST(VectorNorm, IsWithinTheStatedBoundOfAnExtendedReference) {
  std::mt19937_64 random(11);
  std::uniform_real_distribution<double> unit(-1.0, 1.0);
  std::uniform_int_distribution<int> exponent(-500, 500);
  std::uniform_int_distribution<int> spread(0, 40);
  for (const std::size_t n : {1U, 2U, 10U, 1000U}) {
    for (int trial = 0; trial < 50; ++trial) {
      const int base = exponent(random);
      std::vector<double> x;
      x.reserve(n);
      for (std::size_t i = 0; i < n; ++i) {
        x.push_back(std::ldexp(unit(random), base - spread(random)));
      }
      for (const NormKind kind : {NormKind::kOne, NormKind::kTwo}) {
        const long double exact = ReferenceNorm(kind, x);
        EXPECT_LE(std::fabs(Ok(Norm(kind, x)) - exact), VectorBound(n) * exact)
            << n;
      }
    }
  }
}

TEST(VectorNorm, NoIntermediateOverflowsOrUnderflows) {
  // Plain sums of squares (and the one-norm sum) would overflow here.
  EXPECT_EQ(Ok(Norm(NormKind::kOne, {0.5 * kMax, 0.5 * kMax})), kMax);
  const long double halfroot2 =
      std::numbers::sqrt2_v<long double> * static_cast<long double>(0.5 * kMax);
  EXPECT_LE(
      std::fabs(Ok(Norm(NormKind::kTwo, {0.5 * kMax, 0.5 * kMax})) - halfroot2),
      VectorBound(2) * halfroot2);
  // ... and underflow to zero here.
  EXPECT_EQ(Ok(Norm(NormKind::kTwo,
                    {std::ldexp(3.0, -1000), std::ldexp(-4.0, -1000)})),
            std::ldexp(5.0, -1000));
  // A norm past the largest double is a failure, not infinity.
  for (const NormKind kind : {NormKind::kOne, NormKind::kTwo}) {
    const Computed big = Norm(kind, {kMax, kMax});
    EXPECT_EQ(big.status.code(), ErrorCode::kNumerical);
    EXPECT_EQ(big.value, -7.0);
    EXPECT_EQ(big.work.values_read, 2U);
    EXPECT_EQ(big.work.failed_calls, 1U);
    EXPECT_EQ(big.work.calls, 0U);
  }
}

TEST(VectorNorm, AtTheOverflowBoundaryReturnsAValueWithinTheBound) {
  // The exact one-norm of DBL_MAX and four times 2^969 is 2^1024, just past
  // the largest double; each addition rounds the small values away and the
  // computed norm DBL_MAX is finite and within the stated bound of it
  // (norm.h: only a computed result that is not finite is a failure).
  const double small = std::ldexp(1.0, 969);
  const Computed norm =
      Norm(NormKind::kOne, {kMax, small, small, small, small});
  const long double exact = std::ldexp(1.0L, 1024);
  EXPECT_EQ(Ok(norm), kMax);
  EXPECT_LE(exact - static_cast<long double>(kMax), VectorBound(5) * exact);
}

TEST(DistanceNorm, IsPointwiseNotTheDifferenceOfThePeaks) {
  // Both observations peak at 2; their pointwise distance is not 0.
  const std::vector<double> a = {2.0, 1.5, 0.25};
  const std::vector<double> b = {2.0, 0.5, 1.0};
  EXPECT_EQ(Ok(Distance(NormKind::kMax, a, b)), 1.0);
  EXPECT_EQ(Ok(Distance(NormKind::kOne, a, b)), 1.75);
  EXPECT_EQ(Ok(Distance(NormKind::kTwo, a, b)), 1.25);
  for (const NormKind kind : kKinds) {
    EXPECT_EQ(Ok(Distance(kind, a, a)), 0.0);
    EXPECT_EQ(Ok(Distance(kind, {}, {})), 0.0);
  }
  // A difference that overflows is a failure; so is a value not finite.
  for (const NormKind kind : kKinds) {
    for (const auto& [x, y] : {std::pair{kMax, -kMax}, std::pair{1.0, kNan},
                               std::pair{kInf, kInf}}) {
      const Computed bad = Distance(kind, {0.0, x}, {0.0, y});
      EXPECT_EQ(bad.status.code(), ErrorCode::kNumerical);
      EXPECT_EQ(bad.value, -7.0);
      EXPECT_EQ(bad.work.values_read, 4U);
      EXPECT_EQ(bad.work.failed_calls, 1U);
    }
  }
}

TEST(DistanceNorm, IsWithinTheStatedBound) {
  std::mt19937_64 random(5);
  std::uniform_real_distribution<double> unit(-1.0, 1.0);
  for (int trial = 0; trial < 100; ++trial) {
    std::vector<double> a;
    std::vector<double> b;
    for (int i = 0; i < 100; ++i) {
      a.push_back(unit(random));
      b.push_back(a.back() + std::ldexp(unit(random), -20));
    }
    for (const NormKind kind : {NormKind::kOne, NormKind::kTwo}) {
      long double sum = 0.0L;
      for (std::size_t i = 0; i < a.size(); ++i) {
        const long double d = static_cast<long double>(a[i]) - b[i];
        sum += kind == NormKind::kOne ? std::fabs(d) : d * d;
      }
      const long double exact = kind == NormKind::kOne ? sum : std::sqrt(sum);
      EXPECT_LE(std::fabs(Ok(Distance(kind, a, b)) - exact),
                DistanceBound(a.size()) * exact);
    }
  }
}

TEST(MeshNorm, MatchesTheClosedFormsForSine) {
  // Centre values of sin(2 pi x) on the periodic [0, 1] in N cells (N a
  // multiple of 4): ||v||_{h,2} = 1/sqrt 2, ||v||_{h,1} = 2 / (N sin(pi/N))
  // and ||v||_{h,inf} = cos(pi/N), from the discrete orthogonality and sums
  // of sines.
  for (const extent_t cells : {4, 8, 64, 1000}) {
    const UniformMesh mesh = Mesh(0.0, 1.0, cells, MeshBoundary::kPeriodic);
    std::vector<double> v;
    v.reserve(static_cast<std::size_t>(cells));
    for (index_t i = 0; i < cells; ++i) {
      v.push_back(std::sin(2.0 * std::numbers::pi * mesh.Centre(i)));
    }
    const long double n = cells;
    const long double pi = std::numbers::pi_v<long double>;
    const long double one = 2.0L / (n * std::sin(pi / n));
    const long double two = std::sqrt(0.5L);
    const long double max = std::cos(pi / n);
    // The stated bound plus the rounding of the centres and sines.
    const long double allowance = DistanceBound(v.size()) + kInputRounding;
    EXPECT_LE(std::fabs(Ok(OnMesh(NormKind::kOne, mesh, v)) - one),
              allowance * one);
    EXPECT_LE(std::fabs(Ok(OnMesh(NormKind::kTwo, mesh, v)) - two),
              allowance * two);
    EXPECT_LE(std::fabs(Ok(OnMesh(NormKind::kMax, mesh, v)) - max),
              kInputRounding);
  }
}

TEST(MeshNorm, NoIntermediateOverflows) {
  // h = 2^-1000 over 1024 cells of value 2^1023: h N v fits, N v does not.
  const UniformMesh mesh = Mesh(0.0, std::ldexp(1.0, -990), 1024);
  ASSERT_EQ(mesh.width(), std::ldexp(1.0, -1000));
  const std::vector<double> v(1024, std::ldexp(1.0, 1023));
  EXPECT_EQ(Ok(OnMesh(NormKind::kOne, mesh, v)), std::ldexp(1.0, 33));
  EXPECT_EQ(Ok(OnMesh(NormKind::kTwo, mesh, v)), std::ldexp(1.0, 1023 - 495));
  EXPECT_EQ(Ok(OnMesh(NormKind::kMax, mesh, v)), std::ldexp(1.0, 1023));
  EXPECT_EQ(Ok(Integral(mesh, v)), std::ldexp(1.0, 33));
}

// The integral's stated bound (norm.h): 2^-52 |I| + N^2 2^-105 h sum |v_i|
// + 2^-1075, for the exact I and h sum |v_i| given.
long double IntegralBound(std::size_t cells, long double exact,
                          long double weighted_magnitude) {
  const auto n = static_cast<long double>(cells);
  return (std::ldexp(1.0L, -52) * std::fabs(exact)) +
         (n * n * std::ldexp(1.0L, -105) * weighted_magnitude) +
         std::ldexp(1.0L, -1075);
}

// An exact sum of terms k 2^p (|k| < 2^21, 0 <= p < 96) in three signed
// 64-bit digits of base 2^32; each digit stays below 2^63 for fewer than
// 2^10 terms.
class ExactSum {
 public:
  void Add(std::int64_t k, int p) {
    digits_[static_cast<std::size_t>(p / 32)] +=
        k * (std::int64_t{1} << (p % 32));
  }
  // The sum as a long double: the digits are normalised to a sign and
  // magnitude digits, the lower two in [0, 2^32), so the conversion adds
  // non-negative exact parts with two roundings (the caller's product with
  // h is the third; kReferenceRounding).
  [[nodiscard]] long double Value() const {
    std::int64_t d0 = digits_[0];
    std::int64_t d1 = digits_[1];
    std::int64_t d2 = digits_[2];
    constexpr std::int64_t kBase = std::int64_t{1} << 32;
    const auto carry = [&](std::int64_t& low, std::int64_t& high) {
      const std::int64_t c = (low >= 0 ? low : low - (kBase - 1)) / kBase;
      low -= c * kBase;
      high += c;
    };
    carry(d0, d1);
    carry(d1, d2);
    long double sign = 1.0L;
    if (d2 < 0) {
      // Negate d2 2^64 + d1 2^32 + d0 with d0, d1 in [0, 2^32).
      sign = -1.0L;
      d0 = -d0;
      d1 = -d1;
      d2 = -d2;
      carry(d0, d1);
      carry(d1, d2);
    }
    const long double upper = std::ldexp(static_cast<long double>(d2), 64) +
                              std::ldexp(static_cast<long double>(d1), 32);
    return sign * (upper + static_cast<long double>(d0));
  }

 private:
  std::int64_t digits_[3] = {0, 0, 0};
};

// The integral's stated bound (2^-52 |I|, no cancellation here) plus the
// rounding of the squared centres (three roundings each, 3 u relative)
// and of the long double reference: within 8 u relative.
constexpr long double kMidpointAllowance = 8.0L * kUnit;

TEST(MeshIntegral, IsTheMidpointRuleForCentreValues) {
  // h sum c_i^2 on [0, 1] is exactly 1/3 - h^2/12 for the midpoint rule.
  for (const extent_t cells : {1, 3, 10, 1000}) {
    const UniformMesh mesh = Mesh(0.0, 1.0, cells);
    std::vector<double> v;
    v.reserve(static_cast<std::size_t>(cells));
    for (index_t i = 0; i < cells; ++i) {
      v.push_back(mesh.Centre(i) * mesh.Centre(i));
    }
    const long double h = 1.0L / cells;
    const long double exact = (1.0L / 3.0L) - (h * h / 12.0L);
    EXPECT_LE(std::fabs(Ok(Integral(mesh, v)) - exact),
              kMidpointAllowance * exact)
        << cells;
  }
}

TEST(MeshIntegral, CompensatesCancellation) {
  const UniformMesh mesh = Mesh(0.0, 1.0, 3);
  // A plain sum gives 0.
  EXPECT_EQ(Ok(Integral(mesh, {1e16, 1.0, -1e16})), mesh.width());
  // Exact references from integers: v_i = k_i 2^s_i, summed exactly in
  // units of 2^-40 (ExactSum).
  std::mt19937_64 random(3);
  std::uniform_int_distribution<std::int64_t> mantissa(-(1 << 20), 1 << 20);
  std::uniform_int_distribution<int> shift(-40, 40);
  const UniformMesh wide = Mesh(0.0, 7.0, 1000);
  for (int trial = 0; trial < 100; ++trial) {
    std::vector<double> v;
    v.reserve(1000);
    ExactSum exact_sum;
    long double magnitude = 0.0L;
    for (int i = 0; i < 1000; ++i) {
      const std::int64_t k = mantissa(random);
      const int s = shift(random);
      v.push_back(std::ldexp(static_cast<double>(k), s));
      exact_sum.Add(k, s + 40);
      magnitude += std::fabs(static_cast<long double>(v.back()));
    }
    const long double h = wide.width();
    const long double exact = h * std::ldexp(exact_sum.Value(), -40);
    const long double bound = IntegralBound(1000, exact, h * magnitude) +
                              (kReferenceRounding * std::fabs(exact));
    EXPECT_LE(std::fabs(Ok(Integral(wide, v)) - exact), bound);
  }
}

TEST(MeshIntegral, KeepsAResidualOfCancellingExtremes) {
  // h = 1: 2^1023 - 2^1023 + 2^-51 is 2^-51 exactly; scaling the values by
  // 2^-1024 would lose 2^-51.
  const UniformMesh mesh = Mesh(0.0, 3.0, 3);
  ASSERT_EQ(mesh.width(), 1.0);
  const double big = std::ldexp(1.0, 1023);
  EXPECT_EQ(Ok(Integral(mesh, {big, -big, std::ldexp(1.0, -51)})),
            std::ldexp(1.0, -51));
  // With 4 N max |v| past the largest double the values are scaled by 2^-4,
  // so a residual below 2^-1070 is lost; the result stays within the
  // stated bound, whose second term is large for such values.
  const long double residual = std::ldexp(1.0L, -1074);
  EXPECT_LE(std::fabs(Ok(Integral(mesh, {big, std::ldexp(1.0, -1074), -big})) -
                      residual),
            IntegralBound(3, residual, 2.0L * big));
  // A tiny sum and a huge width: h = 2^1023 (one cell of [0, 2^1023]) and
  // the least subnormal integrate to 2^-51 exactly.
  const UniformMesh huge = Mesh(0.0, std::ldexp(1.0, 1023), 1);
  EXPECT_EQ(Ok(Integral(huge, {std::ldexp(1.0, -1074)})), std::ldexp(1.0, -51));
  // No scaling below the stated threshold: N = 4 (b = 3) and values below
  // 2^1019 keep a residual of 2^-1074 exactly.
  const UniformMesh four = Mesh(0.0, 4.0, 4);
  const double below = std::nextafter(std::ldexp(1.0, 1019), 0.0);
  EXPECT_EQ(Ok(Integral(four, {below, std::ldexp(1.0, -1074), -below, 0.0})),
            std::ldexp(1.0, -1074));
  // A subnormal result: 0.75 times the least subnormal, within the
  // absolute term of the bound.
  const UniformMesh one = Mesh(0.0, 0.75, 1);
  const long double least = std::ldexp(1.0L, -1074);
  const long double exact = 0.75L * least;
  EXPECT_LE(std::fabs(Ok(Integral(one, {std::ldexp(1.0, -1074)})) - exact),
            IntegralBound(1, exact, exact));
}

TEST(MeshNorm, RefusesAndChargesNothing) {
  const UniformMesh mesh = Mesh(0.0, 1.0, 2);
  // A value outside the enumeration, as a corrupted or future input would be.
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  const auto bad = static_cast<NormKind>(3);
  EXPECT_EQ(OnMesh(bad, mesh, {1.0, 2.0}).status.code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(Norm(bad, {1.0}).status.code(), ErrorCode::kInvalidArgument);
  EXPECT_EQ(Distance(bad, {1.0}, {1.0}).status.code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(OnMesh(NormKind::kOne, mesh, {1.0}).status.code(),
            ErrorCode::kShape);
  EXPECT_EQ(Integral(mesh, {1.0, 2.0, 3.0}).status.code(), ErrorCode::kShape);
  EXPECT_EQ(Distance(NormKind::kOne, {1.0}, {1.0, 2.0}).status.code(),
            ErrorCode::kShape);
  std::vector<double> x = {1.0, 2.0};
  double value = -7.0;
  ObserveWork work;
  EXPECT_EQ(
      VectorNorm(NormKind::kOne, Vector(x, MemorySpace::kDevice), value, work)
          .code(),
      ErrorCode::kMemoryAccess);
  EXPECT_EQ(DistanceNorm(NormKind::kOne, Vector(x),
                         Vector(x, MemorySpace::kDevice), value, work)
                .code(),
            ErrorCode::kMemoryAccess);
  EXPECT_EQ(
      MeshIntegral(mesh, Vector(x, MemorySpace::kDevice), value, work).code(),
      ErrorCode::kMemoryAccess);
  EXPECT_EQ(value, -7.0);
  EXPECT_EQ(work.values_read, 0U);
  EXPECT_EQ(work.calls, 0U);
  EXPECT_EQ(work.failed_calls, 0U);
  ObserveWork full;
  full.values_read = kMaxCount - 1;
  const Computed refused = Norm(NormKind::kTwo, {1.0, 2.0}, full);
  EXPECT_EQ(refused.status.code(), ErrorCode::kOverflow);
  EXPECT_EQ(refused.value, -7.0);
  EXPECT_EQ(refused.work.values_read, kMaxCount - 1);
  ObserveWork calls;
  calls.calls = kMaxCount;
  EXPECT_EQ(Norm(NormKind::kMax, {1.0}, calls).status.code(),
            ErrorCode::kOverflow);
}

TEST(MeshNorm, ANonFiniteValueFailsAndIsCharged) {
  const UniformMesh mesh = Mesh(0.0, 1.0, 3);
  for (const double bad : {kNan, kInf, -kInf}) {
    for (const NormKind kind : kKinds) {
      const Computed failed = OnMesh(kind, mesh, {1.0, bad, 2.0});
      EXPECT_EQ(failed.status.code(), ErrorCode::kNumerical);
      EXPECT_EQ(failed.value, -7.0);
      EXPECT_EQ(failed.work.values_read, 3U);
      EXPECT_EQ(failed.work.failed_calls, 1U);
      EXPECT_EQ(failed.work.calls, 0U);
    }
    const Computed failed = Integral(mesh, {bad, 1.0, 2.0});
    EXPECT_EQ(failed.status.code(), ErrorCode::kNumerical);
    EXPECT_EQ(failed.work.values_read, 3U);
  }
}

TEST(VectorNorm, ChargesTheWork) {
  ObserveWork work;
  work.values_read = 5;
  work.calls = 2;
  const Computed norm = Norm(NormKind::kTwo, {1.0, 2.0, 2.0}, work);
  EXPECT_EQ(Ok(norm), 3.0);
  EXPECT_EQ(norm.work.values_read, 8U);
  EXPECT_EQ(norm.work.calls, 3U);
  EXPECT_EQ(norm.work.samples, 0U);
  const Computed distance = Distance(NormKind::kMax, {1.0, 2.0}, {0.0, 0.0});
  EXPECT_EQ(Ok(distance), 2.0);
  EXPECT_EQ(distance.work.values_read, 4U);
  EXPECT_EQ(distance.work.calls, 1U);
}

// --- The GridAxis overloads (M1 layer end, callers-only migration). ---

// The meshes of the UniformMesh tests above whose ends lie in the numeric
// domain of the axes (zero or of magnitude in [2^-500, 2^500]; the meshes
// with the ends 2^-990 and 2^1023 are replaced by the domain's extremes),
// with values of mixed signs on every cell; each overload of the GridAxis must
// return the same bits and charge the same work as the UniformMesh overload.
// Every counter of the work two calls charged.
void ExpectSameWork(const ObserveWork& now, const ObserveWork& old) {
  EXPECT_EQ(now.values_read, old.values_read);
  EXPECT_EQ(now.samples, old.samples);
  EXPECT_EQ(now.calls, old.calls);
  EXPECT_EQ(now.failed_calls, old.failed_calls);
}

TEST(MeshNormOnAGridAxis, GivesTheBitsOfTheUniformMeshOverload) {
  struct Case {
    double lower;
    double upper;
    extent_t cells;
    MeshBoundary boundary;
    double scale;
  };
  const std::vector<Case> cases = {
      {0.0, 1.0, 4, MeshBoundary::kPeriodic, 1.0},
      {0.0, 1.0, 8, MeshBoundary::kPeriodic, 1.0},
      {0.0, 1.0, 16, MeshBoundary::kPeriodic, 1.0},
      {0.0, 1.0, 64, MeshBoundary::kPeriodic, 1.0},
      {0.0, 1.0, 1000, MeshBoundary::kPeriodic, 1.0},
      {0.0, 1.0, 1, MeshBoundary::kBounded, 1.0},
      {0.0, 1.0, 2, MeshBoundary::kBounded, 1.0},
      {0.0, 1.0, 10, MeshBoundary::kBounded, 1.0},
      {0.0, 1.0, 1000, MeshBoundary::kBounded, 1.0},
      {0.0, 1.0, 7, MeshBoundary::kBounded, 1.0},
      {0.0, 1.0, 3, MeshBoundary::kBounded, 1.0},
      {0.0, 7.0, 1000, MeshBoundary::kBounded, 1e-300},
      {0.0, 3.0, 3, MeshBoundary::kBounded, 1.0},
      {0.0, std::ldexp(1.0, 500), 1, MeshBoundary::kBounded, 1.0},
      {0.0, std::ldexp(1.0, -500), 1024, MeshBoundary::kBounded, 1e300},
      {0.0, 4.0, 4, MeshBoundary::kBounded, 1.0},
      {0.0, 0.75, 1, MeshBoundary::kBounded, 1.0},
      {-0.3, 0.7, 10, MeshBoundary::kBounded, 1.0}};
  std::mt19937_64 random(20270101);
  std::uniform_real_distribution<double> unit(-1.0, 1.0);
  for (const Case& c : cases) {
    const UniformMesh mesh = Mesh(c.lower, c.upper, c.cells, c.boundary);
    Result<GridAxis> from_mesh = MakeAxis(mesh);
    Result<GridAxis> uniform =
        MakeUniformAxis(c.lower, c.upper, c.cells, c.boundary);
    ASSERT_TRUE(from_mesh.ok());
    ASSERT_TRUE(uniform.ok());
    std::vector<double> v(static_cast<std::size_t>(c.cells));
    for (double& x : v) {
      x = c.scale * unit(random);
    }
    for (const GridAxis* axis : {&*from_mesh, &*uniform}) {
      for (const NormKind kind : kKinds) {
        const Computed old = OnMesh(kind, mesh, v);
        Computed now;
        now.status = MeshNorm(kind, *axis, Vector(v), now.value, now.work);
        ASSERT_TRUE(old.status.ok()) << old.status.message();
        ASSERT_TRUE(now.status.ok()) << now.status.message();
        EXPECT_EQ(std::bit_cast<std::uint64_t>(now.value),
                  std::bit_cast<std::uint64_t>(old.value))
            << c.cells;
        ExpectSameWork(now.work, old.work);
      }
      const Computed old = Integral(mesh, v);
      Computed now;
      now.status = MeshIntegral(*axis, Vector(v), now.value, now.work);
      ASSERT_TRUE(old.status.ok()) << old.status.message();
      ASSERT_TRUE(now.status.ok()) << now.status.message();
      EXPECT_EQ(std::bit_cast<std::uint64_t>(now.value),
                std::bit_cast<std::uint64_t>(old.value))
          << c.cells;
      ExpectSameWork(now.work, old.work);
    }
  }
}

TEST(MeshNormOnAGridAxis, RefusesAndChargesNothing) {
  Result<GridAxis> axis = MakeUniformAxis(0.0, 1.0, 2);
  ASSERT_TRUE(axis.ok());
  const std::vector<double> nodes = {0.0, 0.25, 1.0};
  Result<GridAxis> graded = MakeAxis(std::span<const double>(nodes));
  ASSERT_TRUE(graded.ok());
  // A value outside the enumeration, as a corrupted or future input would be.
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  const auto bad = static_cast<NormKind>(3);
  std::vector<double> x = {1.0, 2.0};
  std::vector<double> three = {1.0, 2.0, 3.0};
  double value = -7.0;
  // Nonzero counters, and counters one value short of the limit: every
  // refusal leaves the value and all four counters of both as they were,
  // checked after each call.
  ObserveWork work;
  work.values_read = 1;
  work.samples = 2;
  work.calls = 3;
  work.failed_calls = 4;
  const ObserveWork before = work;
  ObserveWork full;
  full.values_read = kMaxCount - 1;
  const ObserveWork full_before = full;
  const GridAxis empty;
  const auto expect = [&](const Status& status, ErrorCode code,
                          std::string_view message) {
    EXPECT_EQ(status.code(), code) << message;
    EXPECT_EQ(status.message(), message);
    EXPECT_EQ(value, -7.0) << message;
    ExpectSameWork(work, before);
    ExpectSameWork(full, full_before);
  };
  expect(MeshNorm(bad, *axis, Vector(x), value, work),
         ErrorCode::kInvalidArgument, "the kind names no norm");
  expect(MeshNorm(NormKind::kOne, empty, Vector(x), value, work),
         ErrorCode::kInvalidArgument, "the axis has no cells");
  expect(MeshIntegral(empty, Vector(x), value, work),
         ErrorCode::kInvalidArgument, "the axis has no cells");
  expect(MeshNorm(NormKind::kTwo, *graded, Vector(x), value, work),
         ErrorCode::kInvalidArgument, "the axis is not uniform");
  expect(MeshIntegral(*graded, Vector(x), value, work),
         ErrorCode::kInvalidArgument, "the axis is not uniform");
  expect(MeshNorm(NormKind::kMax, *axis, Vector(three), value, work),
         ErrorCode::kShape, "there is one value per cell");
  expect(MeshIntegral(*axis, Vector(three), value, work), ErrorCode::kShape,
         "there is one value per cell");
  expect(MeshNorm(NormKind::kOne, *axis, Vector(x, MemorySpace::kDevice), value,
                  work),
         ErrorCode::kMemoryAccess, "the values must be in host memory");
  expect(MeshIntegral(*axis, Vector(x, MemorySpace::kDevice), value, work),
         ErrorCode::kMemoryAccess, "the values must be in host memory");
  expect(MeshNorm(NormKind::kTwo, *axis, Vector(x), value, full),
         ErrorCode::kOverflow, "the work counts would overflow");
  expect(MeshIntegral(*axis, Vector(x), value, full), ErrorCode::kOverflow,
         "the work counts would overflow");
  EXPECT_EQ(value, -7.0);
  EXPECT_EQ(full.values_read, kMaxCount - 1);
  EXPECT_EQ(full.samples, 0U);
  EXPECT_EQ(full.calls, 0U);
  EXPECT_EQ(full.failed_calls, 0U);
}

TEST(MeshNormOnAGridAxis, ANonFiniteValueFailsAndIsCharged) {
  Result<GridAxis> axis = MakeUniformAxis(0.0, 1.0, 3);
  ASSERT_TRUE(axis.ok());
  for (const double bad : {kNan, kInf, -kInf}) {
    std::vector<double> v = {1.0, bad, 2.0};
    for (const NormKind kind : kKinds) {
      double value = -7.0;
      ObserveWork work;
      EXPECT_EQ(MeshNorm(kind, *axis, Vector(v), value, work).code(),
                ErrorCode::kNumerical);
      EXPECT_EQ(value, -7.0);
      EXPECT_EQ(work.values_read, 3U);
      EXPECT_EQ(work.samples, 0U);
      EXPECT_EQ(work.failed_calls, 1U);
      EXPECT_EQ(work.calls, 0U);
    }
    double value = -7.0;
    ObserveWork work;
    EXPECT_EQ(MeshIntegral(*axis, Vector(v), value, work).code(),
              ErrorCode::kNumerical);
    EXPECT_EQ(value, -7.0);
    EXPECT_EQ(work.values_read, 3U);
    EXPECT_EQ(work.samples, 0U);
    EXPECT_EQ(work.failed_calls, 1U);
    EXPECT_EQ(work.calls, 0U);
  }
}

}  // namespace
}  // namespace imce
