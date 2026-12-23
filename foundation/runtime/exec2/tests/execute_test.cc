// SPDX-License-Identifier: Apache-2.0
// Tests of ParallelFor and ParallelReduce over an ExecutionContext and a
// Range of rank 1 to 3 (CTX-F-EXEC-2 A1): each test runs in every kind of
// context (serial, automatic, OpenMP with 1, 3 and the default number of
// threads, the device's default stream and a stream of its own). A context
// that does not run in this build (OpenMP without IMCE_WITH_OPENMP, the
// device in a CPU-only build) must be refused with kUnavailable. Expected
// values are exact and come from the construction of the data: closed-form
// integer sums, planted minima and maxima, and sequential scans written in
// the test.
#include "imce/foundation/runtime/exec2/execute.h"

#include <gtest/gtest.h>

#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

#include "exec2_test_support.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/annotations.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/exec2/context.h"
#include "imce/foundation/runtime/exec2/range.h"
#include "imce/foundation/runtime/exec2/reducers.h"
#include "imce/foundation/runtime/memory_space.h"

namespace {

using imce::ArgMaxReducer;
using imce::ArgMinReducer;
using imce::Buffer;
using imce::ErrorCode;
using imce::ExecutionContext;
using imce::HostBackend;
using imce::index_t;
using imce::Located;
using imce::MaxReducer;
using imce::MemorySpace;
using imce::MinReducer;
using imce::MultiIndex;
using imce::Range;
using imce::Result;
using imce::SumReducer;
using imce::View;
using imce::internal_exec2_test::AllKinds;
using imce::internal_exec2_test::Filled;
using imce::internal_exec2_test::InContext;
using imce::internal_exec2_test::ParamName;
using imce::internal_exec2_test::Read;

// Adds 1 to `*count`, atomically, and returns the count before: only the
// first visitor of an index writes its code, so that a repeated visit, which
// the count reveals, cannot race on the code.
IMCE_HOST_DEVICE inline double CountVisit(double* count) {
#ifdef __CUDA_ARCH__
  return atomicAdd(count, 1.0);
#else
  return std::atomic_ref<double>(*count).fetch_add(1.0);
#endif
}

// A code of (i, j, k), exact in double for the ranges below.
IMCE_HOST_DEVICE inline double Code(index_t i, index_t j, index_t k) {
  return static_cast<double>((10000 * i) + (100 * j) + k);
}

TEST_P(InContext, WorkIsRefusedWhereTheContextDoesNotRun) {
  if (runs()) {
    return;
  }
  EXPECT_EQ(imce::ParallelFor(context(), Range<1>(1), {},
                              [] IMCE_HOST_DEVICE(index_t) {})
                .code(),
            ErrorCode::kUnavailable);
  EXPECT_EQ(
      imce::ParallelReduce(context(), Range<1>(1), {}, SumReducer<double>{},
                           [] IMCE_HOST_DEVICE(index_t) { return 1.0; })
          .status()
          .code(),
      ErrorCode::kUnavailable);
}

TEST_P(InContext, ParallelForVisitsEveryIndexOfRankOneOnce) {
  if (!runs()) {
    return;
  }
  // [-3, 1000): 1003 indices, not a multiple of a device block.
  const Range<1> range(MultiIndex<1>{{-3}}, MultiIndex<1>{{1000}});
  constexpr index_t kSize = 1003;
  Buffer<double> out = Filled(space(), std::vector<double>(kSize, 0.0));
  Buffer<double> visits = Filled(space(), std::vector<double>(kSize, 0.0));
  const View<double> o = out.view();
  const View<double> v = visits.view();
  ASSERT_TRUE(imce::ParallelFor(context(), range, {o, v},
                                [=] IMCE_HOST_DEVICE(index_t i) {
                                  if (CountVisit(&v[i + 3]) == 0.0) {
                                    o[i + 3] = Code(i, 0, 0);
                                  }
                                })
                  .ok());
  ASSERT_TRUE(imce::Fence(context()).ok());
  const std::vector<double> codes = Read(out);
  const std::vector<double> counts = Read(visits);
  for (index_t i = -3; i < 1000; ++i) {
    const auto at = static_cast<std::size_t>(i + 3);
    EXPECT_EQ(counts[at], 1.0) << "i = " << i;
    EXPECT_EQ(codes[at], Code(i, 0, 0)) << "i = " << i;
  }
}

TEST_P(InContext, ParallelForVisitsEveryIndexOfRankTwoOnce) {
  if (!runs()) {
    return;
  }
  // [0, 37) x [0, 41).
  const Range<2> range(37, 41);
  constexpr index_t kSize = index_t{37} * 41;
  Buffer<double> out = Filled(space(), std::vector<double>(kSize, 0.0));
  Buffer<double> visits = Filled(space(), std::vector<double>(kSize, 0.0));
  const View<double> o = out.view();
  const View<double> v = visits.view();
  ASSERT_TRUE(imce::ParallelFor(context(), range, {o, v},
                                [=] IMCE_HOST_DEVICE(index_t i, index_t j) {
                                  if (CountVisit(&v[(i * 41) + j]) == 0.0) {
                                    o[(i * 41) + j] = Code(i, j, 0);
                                  }
                                })
                  .ok());
  ASSERT_TRUE(imce::Fence(context()).ok());
  const std::vector<double> codes = Read(out);
  const std::vector<double> counts = Read(visits);
  for (index_t i = 0; i < 37; ++i) {
    for (index_t j = 0; j < 41; ++j) {
      const auto at = static_cast<std::size_t>((i * 41) + j);
      EXPECT_EQ(counts[at], 1.0) << i << ", " << j;
      EXPECT_EQ(codes[at], Code(i, j, 0)) << i << ", " << j;
    }
  }
}

TEST_P(InContext, ParallelForVisitsEveryIndexOfRankThreeOnce) {
  if (!runs()) {
    return;
  }
  // [2, 7) x [-1, 4) x [3, 9): extents 5, 5 and 6.
  const Range<3> range(MultiIndex<3>{{2, -1, 3}}, MultiIndex<3>{{7, 4, 9}});
  constexpr index_t kSize = index_t{5} * 5 * 6;
  Buffer<double> out = Filled(space(), std::vector<double>(kSize, 0.0));
  Buffer<double> visits = Filled(space(), std::vector<double>(kSize, 0.0));
  const View<double> o = out.view();
  const View<double> v = visits.view();
  ASSERT_TRUE(
      imce::ParallelFor(context(), range, {o, v},
                        [=] IMCE_HOST_DEVICE(index_t i, index_t j, index_t k) {
                          const index_t at =
                              ((((i - 2) * 5) + (j + 1)) * 6) + (k - 3);
                          if (CountVisit(&v[at]) == 0.0) {
                            o[at] = Code(i, j, k);
                          }
                        })
          .ok());
  ASSERT_TRUE(imce::Fence(context()).ok());
  const std::vector<double> codes = Read(out);
  const std::vector<double> counts = Read(visits);
  for (index_t i = 2; i < 7; ++i) {
    for (index_t j = -1; j < 4; ++j) {
      for (index_t k = 3; k < 9; ++k) {
        const auto at =
            static_cast<std::size_t>(((((i - 2) * 5) + (j + 1)) * 6) + (k - 3));
        EXPECT_EQ(counts[at], 1.0) << i << ", " << j << ", " << k;
        EXPECT_EQ(codes[at], Code(i, j, k)) << i << ", " << j << ", " << k;
      }
    }
  }
}

// Ranges with no index: 4 x 0 x 5, and 2^40 x 2^40 x 0 with the zero extent
// in each dimension (the product of the other two overflows index_t).
std::vector<Range<3>> EmptyRanges() {
  const index_t big = index_t{1} << 40;
  return {Range<3>(4, 0, 5), Range<3>(0, big, big), Range<3>(big, 0, big),
          Range<3>(big, big, 0)};
}

TEST_P(InContext, AnEmptyRangeRunsNothing) {
  if (!runs()) {
    return;
  }
  Buffer<double> visits = Filled(space(), std::vector<double>(1, 0.0));
  const View<double> v = visits.view();
  for (const Range<3>& empty : EmptyRanges()) {
    ASSERT_TRUE(
        imce::ParallelFor(context(), empty, {v},
                          [=] IMCE_HOST_DEVICE(index_t, index_t, index_t) {
                            static_cast<void>(CountVisit(v.data()));
                          })
            .ok());
  }
  ASSERT_TRUE(imce::Fence(context()).ok());
  EXPECT_EQ(Read(visits)[0], 0.0);
}

TEST_P(InContext, EmptyRangesGiveTheIdentities) {
  if (!runs()) {
    return;
  }
  constexpr double kInf = std::numeric_limits<double>::infinity();
  auto one = [] IMCE_HOST_DEVICE(index_t, index_t, index_t) { return 1.0; };
  // A user join with its own identity: bitwise and, identity all ones.
  const auto all = imce::MakeJoin(
      ~std::uint64_t{0},
      [] IMCE_HOST_DEVICE(std::uint64_t a, std::uint64_t b) { return a & b; });
  for (const Range<3>& empty : EmptyRanges()) {
    const Result<double> sum =
        imce::ParallelReduce(context(), empty, {}, SumReducer<double>{}, one);
    const Result<double> minimum =
        imce::ParallelReduce(context(), empty, {}, MinReducer<double>{}, one);
    const Result<double> maximum =
        imce::ParallelReduce(context(), empty, {}, MaxReducer<double>{}, one);
    const Result<Located<double>> argmin = imce::ParallelReduce(
        context(), empty, {}, ArgMinReducer<double>{}, one);
    const Result<Located<double>> argmax = imce::ParallelReduce(
        context(), empty, {}, ArgMaxReducer<double>{}, one);
    const Result<int> int_min = imce::ParallelReduce(
        context(), empty, {}, MinReducer<int>{},
        [] IMCE_HOST_DEVICE(index_t, index_t, index_t) { return 1; });
    const Result<int> int_max = imce::ParallelReduce(
        context(), empty, {}, MaxReducer<int>{},
        [] IMCE_HOST_DEVICE(index_t, index_t, index_t) { return 1; });
    const Result<std::uint64_t> joined =
        imce::ParallelReduce(context(), empty, {}, all,
                             [] IMCE_HOST_DEVICE(index_t, index_t, index_t) {
                               return std::uint64_t{1};
                             });
    ASSERT_TRUE(sum.ok() && minimum.ok() && maximum.ok() && argmin.ok() &&
                argmax.ok() && int_min.ok() && int_max.ok() && joined.ok());
    EXPECT_EQ(*sum, 0.0);
    EXPECT_EQ(*minimum, kInf);
    EXPECT_EQ(*maximum, -kInf);
    EXPECT_EQ(argmin->value, kInf);
    EXPECT_EQ(argmin->position, -1);
    EXPECT_EQ(argmax->value, -kInf);
    EXPECT_EQ(argmax->position, -1);
    EXPECT_EQ(*int_min, std::numeric_limits<int>::max());
    EXPECT_EQ(*int_max, std::numeric_limits<int>::lowest());
    EXPECT_EQ(*joined, ~std::uint64_t{0});
  }
}

TEST_P(InContext, IntegerSumOverRankThreeIsExact) {
  if (!runs()) {
    return;
  }
  // [-2, 5) x [0, 6) x [1, 9): the sum of 10000 i + 100 j + k is
  // 10000 (sum i) nj nk + 100 (sum j) ni nk + (sum k) ni nj.
  const Range<3> range(MultiIndex<3>{{-2, 0, 1}}, MultiIndex<3>{{5, 6, 9}});
  const std::int64_t sum_i = -2 - 1 + 0 + 1 + 2 + 3 + 4;
  const std::int64_t sum_j = 0 + 1 + 2 + 3 + 4 + 5;
  const std::int64_t sum_k = 1 + 2 + 3 + 4 + 5 + 6 + 7 + 8;
  const std::int64_t expected =
      (10000 * sum_i * 6 * 8) + (100 * sum_j * 7 * 8) + (sum_k * 7 * 6);
  const Result<std::int64_t> sum = imce::ParallelReduce(
      context(), range, {}, SumReducer<std::int64_t>{},
      [] IMCE_HOST_DEVICE(index_t i, index_t j, index_t k) {
        return static_cast<std::int64_t>((10000 * i) + (100 * j) + k);
      });
  ASSERT_TRUE(sum.ok()) << sum.status().message();
  EXPECT_EQ(*sum, expected);
}

TEST_P(InContext, DoubleAndFloatSumsOfIntegersAreExact) {
  if (!runs()) {
    return;
  }
  // 0 + 1 + ... + 99999 = 4999950000, exact in double; several chunks.
  constexpr index_t kN = 100000;
  std::vector<double> values(kN);
  for (index_t i = 0; i < kN; ++i) {
    values[static_cast<std::size_t>(i)] = static_cast<double>(i);
  }
  Buffer<double> data = Filled(space(), values);
  const View<double> x = data.view();
  const Result<double> sum =
      imce::ParallelReduce(context(), Range<1>(kN), {x}, SumReducer<double>{},
                           [=] IMCE_HOST_DEVICE(index_t i) { return x[i]; });
  ASSERT_TRUE(sum.ok()) << sum.status().message();
  EXPECT_EQ(*sum, 4999950000.0);
  // Over [0, 64) x [0, 50), (i + j) mod 4 as float: every partial sum is an
  // integer below 2^24, so exact; the expected value is a scan.
  float expected = 0.0F;
  for (index_t i = 0; i < 64; ++i) {
    for (index_t j = 0; j < 50; ++j) {
      expected += static_cast<float>((i + j) % 4);
    }
  }
  const Result<float> single =
      imce::ParallelReduce(context(), Range<2>(64, 50), {}, SumReducer<float>{},
                           [] IMCE_HOST_DEVICE(index_t i, index_t j) {
                             return static_cast<float>((i + j) % 4);
                           });
  ASSERT_TRUE(single.ok()) << single.status().message();
  EXPECT_EQ(*single, expected);
}

// 10000 values: (7919 i) mod 10007, a permutation of distinct integers,
// with the minimum -7 planted at positions 3001 and 9000 and the maximum
// 20000 at 5 and 7777.
std::vector<double> PlantedData() {
  std::vector<double> values(10000);
  for (std::size_t i = 0; i < values.size(); ++i) {
    values[i] = static_cast<double>((7919 * i) % 10007);
  }
  values[3001] = -7.0;
  values[9000] = -7.0;
  values[5] = 20000.0;
  values[7777] = 20000.0;
  return values;
}

TEST_P(InContext, MinMaxArgMinArgMaxFindThePlantedValues) {
  if (!runs()) {
    return;
  }
  Buffer<double> data = Filled(space(), PlantedData());
  const View<double> x = data.view();
  auto term = [=] IMCE_HOST_DEVICE(index_t i) { return x[i]; };
  const Range<1> range(10000);
  const Result<double> minimum =
      imce::ParallelReduce(context(), range, {x}, MinReducer<double>{}, term);
  const Result<double> maximum =
      imce::ParallelReduce(context(), range, {x}, MaxReducer<double>{}, term);
  const Result<Located<double>> argmin = imce::ParallelReduce(
      context(), range, {x}, ArgMinReducer<double>{}, term);
  const Result<Located<double>> argmax = imce::ParallelReduce(
      context(), range, {x}, ArgMaxReducer<double>{}, term);
  ASSERT_TRUE(minimum.ok() && maximum.ok() && argmin.ok() && argmax.ok());
  EXPECT_EQ(*minimum, -7.0);
  EXPECT_EQ(*maximum, 20000.0);
  // Of equal values, the smallest position.
  EXPECT_EQ(argmin->value, -7.0);
  EXPECT_EQ(argmin->position, 3001);
  EXPECT_EQ(argmax->value, 20000.0);
  EXPECT_EQ(argmax->position, 5);
  // The same data as 100 x 100: positions are row-major.
  const Range<2> square(100, 100);
  const Result<Located<double>> argmin2 = imce::ParallelReduce(
      context(), square, {x}, ArgMinReducer<double>{},
      [=] IMCE_HOST_DEVICE(index_t i, index_t j) { return x[(i * 100) + j]; });
  ASSERT_TRUE(argmin2.ok());
  EXPECT_EQ(argmin2->position, 3001);
  const MultiIndex<2> at = square.Unravel(argmin2->position);
  EXPECT_EQ(at[0], 30);
  EXPECT_EQ(at[1], 1);
  const Result<Located<double>> argmax2 = imce::ParallelReduce(
      context(), square, {x}, ArgMaxReducer<double>{},
      [=] IMCE_HOST_DEVICE(index_t i, index_t j) { return x[(i * 100) + j]; });
  ASSERT_TRUE(argmax2.ok());
  EXPECT_EQ(argmax2->value, 20000.0);
  EXPECT_EQ(argmax2->position, 5);
  const MultiIndex<2> top = square.Unravel(argmax2->position);
  EXPECT_EQ(top[0], 0);
  EXPECT_EQ(top[1], 5);
  // Integers: (7919 i) mod 10007 itself, against a scan of the same
  // values (the first position of the largest).
  int scan_min = std::numeric_limits<int>::max();
  int scan_max = std::numeric_limits<int>::lowest();
  index_t scan_argmax = -1;
  for (index_t i = 0; i < 10000; ++i) {
    const auto value = static_cast<int>((7919 * i) % 10007);
    scan_min = value < scan_min ? value : scan_min;
    if (value > scan_max) {
      scan_max = value;
      scan_argmax = i;
    }
  }
  const Result<int> int_min = imce::ParallelReduce(
      context(), range, {}, MinReducer<int>{}, [] IMCE_HOST_DEVICE(index_t i) {
        return static_cast<int>((7919 * i) % 10007);
      });
  const Result<Located<int>> int_argmax =
      imce::ParallelReduce(context(), range, {}, ArgMaxReducer<int>{},
                           [] IMCE_HOST_DEVICE(index_t i) {
                             return static_cast<int>((7919 * i) % 10007);
                           });
  ASSERT_TRUE(int_min.ok() && int_argmax.ok());
  EXPECT_EQ(*int_min, scan_min);
  EXPECT_EQ(int_argmax->value, scan_max);
  EXPECT_EQ(int_argmax->position, scan_argmax);
}

// 5000 values 5, with -1 (or 9) planted at positions 1, 256 and 3000. In
// the reproducible order, lane 0 of the first chunk holds position 256 and
// lane 1 position 1, and the halving joins lane 0 (the larger position) on
// the left; position 3000 is in the second chunk.
std::vector<double> Tied(double planted) {
  std::vector<double> values(5000, 5.0);
  values[1] = planted;
  values[256] = planted;
  values[3000] = planted;
  return values;
}

TEST_P(InContext, TiesGoToTheSmallestPositionWhateverTheJoinOrder) {
  if (!runs()) {
    return;
  }
  const Range<1> range(5000);
  Buffer<double> low = Filled(space(), Tied(-1.0));
  const View<double> l = low.view();
  const Result<Located<double>> argmin =
      imce::ParallelReduce(context(), range, {l}, ArgMinReducer<double>{},
                           [=] IMCE_HOST_DEVICE(index_t i) { return l[i]; });
  Buffer<double> high = Filled(space(), Tied(9.0));
  const View<double> h = high.view();
  const Result<Located<double>> argmax =
      imce::ParallelReduce(context(), range, {h}, ArgMaxReducer<double>{},
                           [=] IMCE_HOST_DEVICE(index_t i) { return h[i]; });
  ASSERT_TRUE(argmin.ok() && argmax.ok());
  EXPECT_EQ(argmin->value, -1.0);
  EXPECT_EQ(argmin->position, 1);
  EXPECT_EQ(argmax->value, 9.0);
  EXPECT_EQ(argmax->position, 1);
}

TEST_P(InContext, SignedZerosAndNaNsAreOrdered) {
  if (!runs()) {
    return;
  }
  // +0 everywhere but -0 at 4000: MinReducer is -0 at 4000, MaxReducer +0 at 0.
  std::vector<double> zeros(5000, 0.0);
  zeros[4000] = -0.0;
  Buffer<double> z = Filled(space(), zeros);
  const View<double> zv = z.view();
  auto zero_term = [=] IMCE_HOST_DEVICE(index_t i) { return zv[i]; };
  const Range<1> range(5000);
  const Result<double> zmin = imce::ParallelReduce(
      context(), range, {zv}, MinReducer<double>{}, zero_term);
  const Result<double> zmax = imce::ParallelReduce(
      context(), range, {zv}, MaxReducer<double>{}, zero_term);
  const Result<Located<double>> zargmin = imce::ParallelReduce(
      context(), range, {zv}, ArgMinReducer<double>{}, zero_term);
  const Result<Located<double>> zargmax = imce::ParallelReduce(
      context(), range, {zv}, ArgMaxReducer<double>{}, zero_term);
  ASSERT_TRUE(zmin.ok() && zmax.ok() && zargmin.ok() && zargmax.ok());
  EXPECT_EQ(*zmin, 0.0);
  EXPECT_TRUE(std::signbit(*zmin));
  EXPECT_EQ(*zmax, 0.0);
  EXPECT_FALSE(std::signbit(*zmax));
  EXPECT_EQ(zargmin->position, 4000);
  EXPECT_EQ(zargmax->position, 0);
  // -0 at 0, +0 after it: Max is +0 at 1, Min -0 at 0.
  std::vector<double> first(5000, 0.0);
  first[0] = -0.0;
  Buffer<double> f = Filled(space(), first);
  const View<double> fv = f.view();
  auto first_term = [=] IMCE_HOST_DEVICE(index_t i) { return fv[i]; };
  const Result<double> fmin = imce::ParallelReduce(
      context(), range, {fv}, MinReducer<double>{}, first_term);
  const Result<double> fmax = imce::ParallelReduce(
      context(), range, {fv}, MaxReducer<double>{}, first_term);
  const Result<Located<double>> fargmin = imce::ParallelReduce(
      context(), range, {fv}, ArgMinReducer<double>{}, first_term);
  const Result<Located<double>> fargmax = imce::ParallelReduce(
      context(), range, {fv}, ArgMaxReducer<double>{}, first_term);
  ASSERT_TRUE(fmin.ok() && fmax.ok() && fargmin.ok() && fargmax.ok());
  EXPECT_TRUE(std::signbit(*fmin));
  EXPECT_FALSE(std::signbit(*fmax));
  EXPECT_EQ(fargmin->position, 0);
  EXPECT_TRUE(std::signbit(fargmin->value));
  EXPECT_EQ(fargmax->position, 1);
  EXPECT_FALSE(std::signbit(fargmax->value));
  // NaN at 2500 and 3000 among values 1: every reducer gives NaN, the
  // located ones at 2500.
  std::vector<double> mixed(5000, 1.0);
  mixed[2500] = std::numeric_limits<double>::quiet_NaN();
  mixed[3000] = std::numeric_limits<double>::quiet_NaN();
  Buffer<double> m = Filled(space(), mixed);
  const View<double> mv = m.view();
  auto mixed_term = [=] IMCE_HOST_DEVICE(index_t i) { return mv[i]; };
  const Result<double> nmin = imce::ParallelReduce(
      context(), range, {mv}, MinReducer<double>{}, mixed_term);
  const Result<double> nmax = imce::ParallelReduce(
      context(), range, {mv}, MaxReducer<double>{}, mixed_term);
  const Result<Located<double>> nargmin = imce::ParallelReduce(
      context(), range, {mv}, ArgMinReducer<double>{}, mixed_term);
  const Result<Located<double>> nargmax = imce::ParallelReduce(
      context(), range, {mv}, ArgMaxReducer<double>{}, mixed_term);
  ASSERT_TRUE(nmin.ok() && nmax.ok() && nargmin.ok() && nargmax.ok());
  EXPECT_TRUE(std::isnan(*nmin));
  EXPECT_TRUE(std::isnan(*nmax));
  EXPECT_TRUE(std::isnan(nargmin->value));
  EXPECT_EQ(nargmin->position, 2500);
  EXPECT_TRUE(std::isnan(nargmax->value));
  EXPECT_EQ(nargmax->position, 2500);
}

// The smallest interval holding a set of values.
struct Interval {
  double low;
  double high;
};

TEST_P(InContext, UserDefinedJoinsCombineTheTerms) {
  if (!runs()) {
    return;
  }
  Buffer<double> data = Filled(space(), PlantedData());
  const View<double> x = data.view();
  const auto hull =
      imce::MakeJoin(Interval{std::numeric_limits<double>::infinity(),
                              -std::numeric_limits<double>::infinity()},
                     [] IMCE_HOST_DEVICE(Interval a, Interval b) {
                       return Interval{a.low < b.low ? a.low : b.low,
                                       a.high > b.high ? a.high : b.high};
                     });
  const Result<Interval> interval = imce::ParallelReduce(
      context(), Range<1>(10000), {x}, hull,
      [=] IMCE_HOST_DEVICE(index_t i) { return Interval{x[i], x[i]}; });
  ASSERT_TRUE(interval.ok()) << interval.status().message();
  EXPECT_EQ(interval->low, -7.0);
  EXPECT_EQ(interval->high, 20000.0);
  // Bitwise or of 1 << (i mod 64): all 64 bits over 1000 terms, the low 10
  // over 10.
  const auto bits = imce::MakeJoin(
      std::uint64_t{0},
      [] IMCE_HOST_DEVICE(std::uint64_t a, std::uint64_t b) { return a | b; });
  auto bit = [] IMCE_HOST_DEVICE(index_t i) {
    return std::uint64_t{1} << static_cast<unsigned>(i % 64);
  };
  const Result<std::uint64_t> all =
      imce::ParallelReduce(context(), Range<1>(1000), {}, bits, bit);
  const Result<std::uint64_t> low =
      imce::ParallelReduce(context(), Range<1>(10), {}, bits, bit);
  ASSERT_TRUE(all.ok() && low.ok());
  EXPECT_EQ(*all, ~std::uint64_t{0});
  EXPECT_EQ(*low, std::uint64_t{0x3FF});
}

TEST_P(InContext, InvalidRangesAreRefused) {
  if (!runs()) {
    return;
  }
  auto nothing = [] IMCE_HOST_DEVICE(index_t, index_t) {};
  auto one = [] IMCE_HOST_DEVICE(index_t, index_t) { return 1.0; };
  const Range<2> reversed(MultiIndex<2>{{0, 5}}, MultiIndex<2>{{3, 4}});
  EXPECT_EQ(imce::ParallelFor(context(), reversed, {}, nothing).code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(
      imce::ParallelReduce(context(), reversed, {}, SumReducer<double>{}, one)
          .status()
          .code(),
      ErrorCode::kInvalidArgument);
  const index_t big = index_t{1} << 40;
  const Range<2> huge(big, big);
  EXPECT_EQ(imce::ParallelFor(context(), huge, {}, nothing).code(),
            ErrorCode::kOverflow);
  EXPECT_EQ(imce::ParallelReduce(context(), huge, {}, SumReducer<double>{}, one)
                .status()
                .code(),
            ErrorCode::kOverflow);
}

TEST_P(InContext, ViewsOfAnotherSpaceAreRefused) {
  if (!runs()) {
    return;
  }
  // Host memory labelled with the other space; it is never accessed.
  double cell = 0.0;
  const MemorySpace other =
      space() == MemorySpace::kHost ? MemorySpace::kDevice : MemorySpace::kHost;
  const View<double> foreign(&cell, 1, other);
  EXPECT_EQ(imce::ParallelFor(context(), Range<1>(1), {foreign},
                              [] IMCE_HOST_DEVICE(index_t) {})
                .code(),
            ErrorCode::kMemoryAccess);
  EXPECT_EQ(imce::ParallelReduce(context(), Range<1>(1), {foreign},
                                 SumReducer<double>{},
                                 [] IMCE_HOST_DEVICE(index_t) { return 0.0; })
                .status()
                .code(),
            ErrorCode::kMemoryAccess);
}

INSTANTIATE_TEST_SUITE_P(Contexts, InContext, ::testing::ValuesIn(AllKinds()),
                         ParamName);

// The code with which a trivial ParallelFor in `context` returns (a free
// function: nvcc refuses device lambdas in a private TestBody).
ErrorCode ForCode(const ExecutionContext& context) {
  return imce::ParallelFor(context, Range<1>(1), {},
                           [] IMCE_HOST_DEVICE(index_t) {})
      .code();
}

// The code with which a trivial ParallelReduce in `context` returns.
ErrorCode ReduceCode(const ExecutionContext& context) {
  return imce::ParallelReduce(context, Range<1>(1), {}, SumReducer<double>{},
                              [] IMCE_HOST_DEVICE(index_t) { return 0.0; })
      .status()
      .code();
}

TEST(Contexts, NegativeThreadCountsAreRefused) {
  for (const HostBackend backend :
       {HostBackend::kAutomatic, HostBackend::kSerial, HostBackend::kOpenMP}) {
    const ExecutionContext context = ExecutionContext::Host(backend, -1);
    EXPECT_EQ(ForCode(context), ErrorCode::kInvalidArgument);
    EXPECT_EQ(ReduceCode(context), ErrorCode::kInvalidArgument);
  }
}

TEST(Contexts, DevicesOtherThanZeroAreRefused) {
  for (const int device : {1, 2}) {
    const ExecutionContext context = ExecutionContext::Device(device);
    EXPECT_EQ(ForCode(context), ErrorCode::kUnavailable);
    EXPECT_EQ(ReduceCode(context), ErrorCode::kUnavailable);
  }
  EXPECT_EQ(ForCode(ExecutionContext::Device(-1)), ErrorCode::kInvalidArgument);
  EXPECT_EQ(ReduceCode(ExecutionContext::Device(-1)),
            ErrorCode::kInvalidArgument);
}

}  // namespace
