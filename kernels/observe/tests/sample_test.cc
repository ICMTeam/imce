// SPDX-License-Identifier: Apache-2.0
// kernels.observe SampleLinear: linear data reproduced exactly between
// non-uniform accepted levels, the level values returned exactly, samples
// between their neighbours, the stated rounding bound against an
// interpolant computed here in extended precision, the overflow fallback,
// refusals that leave everything unchanged, non-finite levels, and the
// work charged.
#include "imce/kernels/observe/sample.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <random>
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
#include "imce/kernels/observe/work.h"

namespace imce {
namespace {

constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kMax = std::numeric_limits<double>::max();
constexpr std::uint64_t kMaxCount = std::numeric_limits<std::uint64_t>::max();

// The extended-precision reference needs more digits than a double.
static_assert(std::numeric_limits<long double>::digits >= 64);

// The stated bound of a sample (sample.h): 12 2^-53 max(|u_k|, |u_{k+1}|)
// plus 2^-1073 for roundings to subnormal numbers.
double SampleBound(double left, double right) {
  return (12.0 *
          std::ldexp(std::fmax(std::fabs(left), std::fabs(right)), -53)) +
         std::ldexp(1.0, -1073);
}

ArrayView<double, 1> Vector(std::vector<double>& memory,
                            MemorySpace space = MemorySpace::kHost) {
  const auto size = static_cast<extent_t>(memory.size());
  Result<ArrayView<double, 1>> view =
      MakeArrayView(View<double>(memory.data(), size, space),
                    *MakeLayout(*MakeExtents(size), LayoutLeft{}));
  EXPECT_TRUE(view.ok());
  return *view;
}

// A rows x columns row-major matrix over `memory`.
ArrayView<double, 2> Matrix(std::vector<double>& memory, extent_t rows,
                            extent_t columns,
                            MemorySpace space = MemorySpace::kHost) {
  Result<ArrayView<double, 2>> view = MakeArrayView(
      View<double>(memory.data(), static_cast<extent_t>(memory.size()), space),
      *MakeLayout(*MakeExtents(rows, columns), LayoutRight{}));
  EXPECT_TRUE(view.ok());
  return *view;
}

// Levels with `columns` columns; column `column` holds `values`, the others
// not a number (never read).
std::vector<double> LevelMemory(const std::vector<double>& values,
                                extent_t columns, extent_t column) {
  std::vector<double> memory(values.size() * static_cast<std::size_t>(columns),
                             kNan);
  for (std::size_t k = 0; k < values.size(); ++k) {
    memory[(k * static_cast<std::size_t>(columns)) +
           static_cast<std::size_t>(column)] = values[k];
  }
  return memory;
}

struct Sampled {
  Status status;
  std::vector<double> out;
  ObserveWork work;
};

Sampled Sample(std::vector<double> times, const std::vector<double>& values,
               std::vector<double> at, ObserveWork work = {}) {
  std::vector<double> memory = LevelMemory(values, 3, 2);
  Sampled result;
  result.out.assign(at.size(), -7.0);
  result.work = work;
  result.status = SampleLinear(
      Vector(times), Matrix(memory, static_cast<extent_t>(values.size()), 3), 2,
      Vector(at), Vector(result.out), result.work);
  return result;
}

TEST(SampleLinear, ReproducesLinearDataExactly) {
  // Non-uniform levels whose intervals have power-of-two lengths, and data
  // u = 3 - 5 t: every intermediate result is exact, so every sample is.
  const std::vector<double> times = {0.0, 0.25, 0.5, 1.0, 2.0,
                                     4.0, 4.5,  5.0, 7.0};
  std::vector<double> values;
  values.reserve(times.size());
  for (const double t : times) {
    values.push_back(3.0 - (5.0 * t));
  }
  std::vector<double> at;
  for (int k = 0; k <= 448; ++k) {
    at.push_back(static_cast<double>(k) / 64.0);
  }
  const Sampled sampled = Sample(times, values, at);
  ASSERT_TRUE(sampled.status.ok()) << sampled.status.message();
  for (std::size_t i = 0; i < at.size(); ++i) {
    EXPECT_EQ(sampled.out[i], 3.0 - (5.0 * at[i])) << at[i];
  }
}

TEST(SampleLinear, ReturnsTheLevelValuesAtTheLevels) {
  std::mt19937_64 random(20261216);
  std::uniform_real_distribution<double> step(1e-3, 1.0);
  std::uniform_real_distribution<double> value(-1e3, 1e3);
  std::vector<double> times = {-0.3};
  std::vector<double> values = {value(random)};
  for (int k = 0; k < 40; ++k) {
    times.push_back(times.back() + step(random));
    values.push_back(value(random));
  }
  std::vector<double> at(times.rbegin(), times.rend());
  const Sampled sampled = Sample(times, values, at);
  ASSERT_TRUE(sampled.status.ok());
  for (std::size_t i = 0; i < at.size(); ++i) {
    EXPECT_EQ(std::bit_cast<std::uint64_t>(sampled.out[i]),
              std::bit_cast<std::uint64_t>(values[values.size() - 1 - i]));
  }
  // One level: the only time samples to its value.
  const Sampled one = Sample({2.0}, {-1.5}, {2.0, 2.0});
  ASSERT_TRUE(one.status.ok());
  EXPECT_EQ(one.out, (std::vector<double>{-1.5, -1.5}));
}

// The exact interpolant of the stored data, in extended precision.
long double Reference(const std::vector<double>& times,
                      const std::vector<double>& values, double s,
                      std::size_t& interval) {
  std::size_t k = 0;
  while (k + 1 < times.size() && times[k + 1] <= s) {
    ++k;
  }
  interval = k;
  if (times[k] == s) {
    return values[k];
  }
  const long double w = (static_cast<long double>(s) - times[k]) /
                        (static_cast<long double>(times[k + 1]) - times[k]);
  return values[k] +
         (w * (static_cast<long double>(values[k + 1]) - values[k]));
}

TEST(SampleLinear, IsWithinTheStatedBoundAndBetweenNeighbours) {
  std::mt19937_64 random(7);
  std::uniform_real_distribution<double> step(1e-6, 10.0);
  std::uniform_real_distribution<double> unit(0.0, 1.0);
  std::uniform_int_distribution<int> scale(-300, 300);
  int checked = 0;
  for (int trial = 0; trial < 200; ++trial) {
    std::vector<double> times = {(unit(random) - 0.5) * 100.0};
    std::vector<double> values;
    const int exponent = scale(random);
    for (int k = 0; k < 30; ++k) {
      times.push_back(times.back() + step(random));
    }
    values.reserve(times.size());
    for (std::size_t k = 0; k < times.size(); ++k) {
      values.push_back(std::ldexp(unit(random) - 0.5, exponent));
    }
    // Linear data in some trials: u = a + b t.
    if (trial % 2 == 0) {
      const double a = std::ldexp(unit(random) - 0.5, exponent);
      const double b = std::ldexp(unit(random) - 0.5, exponent);
      for (std::size_t k = 0; k < times.size(); ++k) {
        values[k] = a + (b * times[k]);
      }
    }
    std::vector<double> at;
    at.reserve(100);
    for (int i = 0; i < 100; ++i) {
      at.push_back(times.front() +
                   (unit(random) * (times.back() - times.front())));
    }
    const Sampled sampled = Sample(times, values, at);
    ASSERT_TRUE(sampled.status.ok());
    for (std::size_t i = 0; i < at.size(); ++i) {
      std::size_t k = 0;
      const long double exact = Reference(times, values, at[i], k);
      const double left = values[k];
      const double right = values[std::min(k + 1, values.size() - 1)];
      const double bound = SampleBound(left, right);
      EXPECT_LE(std::fabs(static_cast<long double>(sampled.out[i]) - exact),
                static_cast<long double>(bound));
      EXPECT_GE(sampled.out[i], std::fmin(left, right));
      EXPECT_LE(sampled.out[i], std::fmax(left, right));
      ++checked;
    }
  }
  EXPECT_EQ(checked, 20000);
}

TEST(SampleLinear, DoesNotOverflowBetweenExtremeValues) {
  // u_{k+1} - u_k overflows: the convex form is used and stays finite.
  const Sampled sampled =
      Sample({0.0, 1.0}, {-kMax, kMax}, {0.0, 0.25, 0.5, 0.75, 1.0});
  ASSERT_TRUE(sampled.status.ok());
  const double bound = SampleBound(-kMax, kMax);
  const std::vector<double> exact = {-kMax, -0.5 * kMax, 0.0, 0.5 * kMax, kMax};
  for (std::size_t i = 0; i < exact.size(); ++i) {
    EXPECT_TRUE(std::isfinite(sampled.out[i]));
    EXPECT_LE(std::fabs(sampled.out[i] - exact[i]), bound) << i;
  }
  EXPECT_EQ(sampled.out[0], -kMax);
  EXPECT_EQ(sampled.out[2], 0.0);
  EXPECT_EQ(sampled.out[4], kMax);
}

TEST(SampleLinear, IsWithinTheBoundForSubnormalValues) {
  // Halfway between 0 and the least subnormal the exact value 2^-1075 is
  // not a double: the sample is 0 (ties to even), 2^-1075 away, beyond a
  // relative bound and within the absolute term.
  const double least = std::ldexp(1.0, -1074);
  const Sampled sampled = Sample({0.0, 1.0}, {0.0, least}, {0.5, 0.25, 0.75});
  ASSERT_TRUE(sampled.status.ok());
  EXPECT_EQ(sampled.out[0], 0.0);
  const std::vector<double> exact = {0.5, 0.25, 0.75};
  for (std::size_t i = 0; i < exact.size(); ++i) {
    // In long double, where 2^-1075 and its multiples are exact.
    const long double reference =
        static_cast<long double>(exact[i]) * static_cast<long double>(least);
    EXPECT_LE(std::fabs(static_cast<long double>(sampled.out[i]) - reference),
              static_cast<long double>(SampleBound(0.0, least)));
    EXPECT_GE(sampled.out[i], 0.0);
    EXPECT_LE(sampled.out[i], least);
  }
}

TEST(SampleLinear, StaysBetweenNeighboursWhenTheWeightRoundsToOne) {
  // s = 1 - 2^-53 between the levels -1 and 1: s - t_k = 2 - 2^-53 rounds
  // to 2, so w rounds to 1, and u_k + fl(u_{k+1} - u_k) = 1 - 1 = 0 lies
  // below both values; the sample is limited to the nearer one, 2^-60.
  const double tiny = std::ldexp(1.0, -60);
  const Sampled sampled =
      Sample({-1.0, 1.0}, {1.0, tiny}, {std::nextafter(1.0, 0.0)});
  ASSERT_TRUE(sampled.status.ok());
  EXPECT_EQ(sampled.out[0], tiny);
}

TEST(SampleLinear, ChargesTheWork) {
  ObserveWork work;
  work.values_read = 10;
  work.samples = 20;
  work.calls = 3;
  work.failed_calls = 1;
  const Sampled sampled =
      Sample({0.0, 1.0, 2.0}, {1.0, 2.0, 0.0}, {0.5, 1.5, 2.0, 0.0}, work);
  ASSERT_TRUE(sampled.status.ok());
  EXPECT_EQ(sampled.out, (std::vector<double>{1.5, 1.0, 0.0, 1.0}));
  EXPECT_EQ(sampled.work.values_read, 13U);
  EXPECT_EQ(sampled.work.samples, 24U);
  EXPECT_EQ(sampled.work.calls, 4U);
  EXPECT_EQ(sampled.work.failed_calls, 1U);
}

TEST(SampleLinear, ANonFiniteLevelValueFailsWithoutWriting) {
  // The whole column is read wherever the bad value is: 3 values charged.
  for (const std::vector<double>& values :
       {std::vector<double>{kNan, 1.0, 0.0},
        std::vector<double>{1.0, kInf, 0.0},
        std::vector<double>{1.0, 0.0, -kInf}}) {
    const Sampled sampled = Sample({0.0, 1.0, 2.0}, values, {0.5});
    EXPECT_EQ(sampled.status.code(), ErrorCode::kNumerical);
    EXPECT_EQ(sampled.out, (std::vector<double>{-7.0}));
    EXPECT_EQ(sampled.work.values_read, 3U);
    EXPECT_EQ(sampled.work.samples, 0U);
    EXPECT_EQ(sampled.work.calls, 0U);
    EXPECT_EQ(sampled.work.failed_calls, 1U);
  }
}

void ExpectRefused(const Sampled& sampled, ErrorCode code,
                   const ObserveWork& before = {}) {
  EXPECT_EQ(sampled.status.code(), code) << sampled.status.message();
  for (const double value : sampled.out) {
    EXPECT_EQ(value, -7.0);
  }
  EXPECT_EQ(sampled.work.values_read, before.values_read);
  EXPECT_EQ(sampled.work.samples, before.samples);
  EXPECT_EQ(sampled.work.calls, before.calls);
  EXPECT_EQ(sampled.work.failed_calls, before.failed_calls);
}

TEST(SampleLinear, RefusesBadTimesAndSamples) {
  const std::vector<double> two = {1.0, 2.0};
  ExpectRefused(Sample({}, {}, {0.0}), ErrorCode::kShape);
  ExpectRefused(Sample({0.0, 0.0}, two, {0.0}), ErrorCode::kInvalidArgument);
  ExpectRefused(Sample({1.0, 0.0}, two, {0.5}), ErrorCode::kInvalidArgument);
  ExpectRefused(Sample({0.0, kNan}, two, {0.0}), ErrorCode::kInvalidArgument);
  ExpectRefused(Sample({-kInf, 0.0}, two, {0.0}), ErrorCode::kInvalidArgument);
  ExpectRefused(Sample({-kMax, kMax}, two, {0.0}), ErrorCode::kInvalidArgument);
  ExpectRefused(Sample({0.0, 1.0}, two, {-0.5}), ErrorCode::kInvalidArgument);
  ExpectRefused(Sample({0.0, 1.0}, two, {std::nextafter(1.0, 2.0)}),
                ErrorCode::kInvalidArgument);
  ExpectRefused(Sample({0.0, 1.0}, two, {kNan}), ErrorCode::kInvalidArgument);
  ObserveWork full;
  full.samples = kMaxCount;
  ExpectRefused(Sample({0.0, 1.0}, two, {0.5}, full), ErrorCode::kOverflow,
                full);
  ObserveWork read;
  read.values_read = kMaxCount - 1;
  ExpectRefused(Sample({0.0, 1.0}, two, {0.5}, read), ErrorCode::kOverflow,
                read);
}

TEST(SampleLinear, RefusesBadArrays) {
  std::vector<double> times = {0.0, 1.0};
  std::vector<double> memory = LevelMemory({1.0, 2.0}, 2, 0);
  std::vector<double> at = {0.5};
  std::vector<double> out = {-7.0};
  ObserveWork work;
  const auto levels = Matrix(memory, 2, 2);
  // Wrong row count, component and output length.
  std::vector<double> three = {0.0, 1.0, 2.0};
  EXPECT_EQ(
      SampleLinear(Vector(three), levels, 0, Vector(at), Vector(out), work)
          .code(),
      ErrorCode::kShape);
  EXPECT_EQ(
      SampleLinear(Vector(times), levels, 2, Vector(at), Vector(out), work)
          .code(),
      ErrorCode::kIndex);
  EXPECT_EQ(
      SampleLinear(Vector(times), levels, -1, Vector(at), Vector(out), work)
          .code(),
      ErrorCode::kIndex);
  std::vector<double> two_out = {-7.0, -7.0};
  EXPECT_EQ(
      SampleLinear(Vector(times), levels, 0, Vector(at), Vector(two_out), work)
          .code(),
      ErrorCode::kShape);
  // Device memory.
  EXPECT_EQ(SampleLinear(Vector(times, MemorySpace::kDevice), levels, 0,
                         Vector(at), Vector(out), work)
                .code(),
            ErrorCode::kMemoryAccess);
  EXPECT_EQ(
      SampleLinear(Vector(times), Matrix(memory, 2, 2, MemorySpace::kDevice), 0,
                   Vector(at), Vector(out), work)
          .code(),
      ErrorCode::kMemoryAccess);
  EXPECT_EQ(SampleLinear(Vector(times), levels, 0, Vector(at),
                         Vector(out, MemorySpace::kDevice), work)
                .code(),
            ErrorCode::kMemoryAccess);
  // Output sharing memory with an input.
  EXPECT_EQ(SampleLinear(Vector(times), levels, 0, Vector(at), Vector(at), work)
                .code(),
            ErrorCode::kInvalidArgument);
  std::vector<double> aliased = {0.0, 1.0};
  const ArrayView<double, 1> both = Vector(aliased);
  std::vector<double> sample_at = {0.0, 0.5};
  EXPECT_EQ(SampleLinear(both, levels, 0, Vector(sample_at), both, work).code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(times, (std::vector<double>{0.0, 1.0}));
  EXPECT_EQ(out, (std::vector<double>{-7.0}));
  EXPECT_EQ(work.values_read, 0U);
  EXPECT_EQ(work.calls, 0U);
  EXPECT_EQ(work.failed_calls, 0U);
}

}  // namespace
}  // namespace imce
