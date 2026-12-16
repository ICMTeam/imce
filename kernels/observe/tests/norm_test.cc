// SPDX-License-Identifier: Apache-2.0
// kernels.observe norms, distances, mesh norms and integrals: exact small
// cases, extended-precision and exact-integer references computed here,
// mesh norms of sin(2 pi x) and the midpoint integral of x^2 against their
// closed forms, the pointwise distance (not the difference of the peaks),
// no intermediate overflow or underflow, refusals, non-finite values and
// the work charged.
#include "imce/kernels/observe/norm.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numbers>
#include <random>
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
        const double bound = static_cast<double>(n + 2) * std::ldexp(1.0, -53);
        EXPECT_LE(std::fabs(Ok(Norm(kind, x)) - exact),
                  static_cast<long double>(bound) * exact)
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
      halfroot2 * std::ldexp(4.0L, -53));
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
                std::ldexp(103.0L, -53) * exact);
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
    const long double allowance = (n + 3.0L + 16.0L) * std::ldexp(1.0L, -53);
    EXPECT_LE(std::fabs(Ok(OnMesh(NormKind::kOne, mesh, v)) - one),
              allowance * one);
    EXPECT_LE(std::fabs(Ok(OnMesh(NormKind::kTwo, mesh, v)) - two),
              allowance * two);
    EXPECT_LE(std::fabs(Ok(OnMesh(NormKind::kMax, mesh, v)) - max),
              16.0L * std::ldexp(1.0L, -53));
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
              std::ldexp(8.0L, -53) * exact)
        << cells;
  }
}

TEST(MeshIntegral, CompensatesCancellation) {
  const UniformMesh mesh = Mesh(0.0, 1.0, 3);
  // A plain sum gives 0.
  EXPECT_EQ(Ok(Integral(mesh, {1e16, 1.0, -1e16})), mesh.width());
  // Exact references from integers: v_i = k_i 2^s_i, summed exactly as
  // 128-bit integers in units of 2^-40.
  __extension__ using Int128 = __int128;
  std::mt19937_64 random(3);
  std::uniform_int_distribution<std::int64_t> mantissa(-(1 << 20), 1 << 20);
  std::uniform_int_distribution<int> shift(-40, 40);
  const UniformMesh wide = Mesh(0.0, 7.0, 1000);
  for (int trial = 0; trial < 100; ++trial) {
    std::vector<double> v;
    Int128 exact_sum = 0;
    long double magnitude = 0.0L;
    for (int i = 0; i < 1000; ++i) {
      const std::int64_t k = mantissa(random);
      const int s = shift(random);
      v.push_back(std::ldexp(static_cast<double>(k), s));
      exact_sum += static_cast<Int128>(k) << (s + 40);
      magnitude += std::fabs(static_cast<long double>(v.back()));
    }
    const long double h = wide.width();
    const long double exact =
        h * std::ldexp(static_cast<long double>(exact_sum), -40);
    const long double bound = (std::ldexp(1.0L, -52) * std::fabs(exact)) +
                              (1e6L * std::ldexp(1.0L, -105) * h * magnitude) +
                              (std::ldexp(1.0L, -63) * std::fabs(exact));
    EXPECT_LE(std::fabs(Ok(Integral(wide, v)) - exact), bound);
  }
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

}  // namespace
}  // namespace imce
