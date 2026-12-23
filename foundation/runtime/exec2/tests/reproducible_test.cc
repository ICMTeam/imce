// SPDX-License-Identifier: Apache-2.0
// Tests of reproducible reductions and of the bound between contexts
// (CTX-F-EXEC-2 A2). The terms are 1024 x 1031 pseudo-random doubles
// m 2^e (|m| < 2^30, e in [-20, 20]) and floats (|m| < 2^20, e in
// [-10, 10]), whose sums round. The expected values are independent of the
// code under test:
//   - the exact sum, accumulated in a 128-bit integer in units of 2^-20
//     (doubles) or 2^-10 (floats);
//   - the bits of the reproducible order as documented in execute.h,
//     computed by ReferencePattern() below, written from that description;
//   - sequential scans for MinReducer, MaxReducer, ArgMinReducer, ArgMaxReducer
//   and a user join.
// In every context that runs in this build (serial, automatic, OpenMP with
// 1 to 4 and 7 threads, the device's default stream and a stream of its
// own), a reproducible sum has the bits of ReferencePattern(), on every
// one of several runs (20 on the device) and for ranges of rank 1, 2 and 3
// over the same terms; every sum, reproducible or not, is within
// gamma_{n-1} sum |x_i| of the exact sum; the other reducers equal the
// scans exactly.
#include <gtest/gtest.h>

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "exec2_test_support.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/annotations.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/exec2/context.h"
#include "imce/foundation/runtime/exec2/execute.h"
#include "imce/foundation/runtime/exec2/range.h"
#include "imce/foundation/runtime/exec2/reducers.h"
#include "imce/foundation/runtime/memory_space.h"

namespace {

using imce::ArgMaxReducer;
using imce::ArgMinReducer;
using imce::Buffer;
using imce::Determinism;
using imce::ExecutionContext;
using imce::HostBackend;
using imce::index_t;
using imce::Located;
using imce::MaxReducer;
using imce::MemorySpace;
using imce::MinReducer;
using imce::Range;
using imce::Result;
using imce::Stream;
using imce::SumReducer;
using imce::View;
using imce::internal_exec2_test::Filled;
using imce::internal_exec2_test::kDeviceBuild;
using imce::internal_exec2_test::kOpenMPBuild;

__extension__ using Int128 = __int128;

// 1024 x 1031 = 1055744 terms: 515 full chunks of 2048 and one of 1024; as
// 32 x 32 x 1031 for rank 3.
constexpr index_t kRows = 1024;
constexpr index_t kColumns = 1031;
constexpr index_t kN = kRows * kColumns;

// splitmix64 (Steele, Lea and Flood 2014), a fixed pseudo-random sequence.
class SplitMix {
 public:
  explicit SplitMix(std::uint64_t seed) : state_(seed) {}
  std::uint64_t Next() {
    state_ += 0x9E3779B97F4A7C15ULL;
    std::uint64_t z = state_;
    z = (z ^ (z >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27U)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31U);
  }

 private:
  std::uint64_t state_;
};

// Terms m 2^e with |m| < 2^mantissa_bits and e in [-spread, spread], and
// their exact sum in units of 2^-spread.
template <typename T>
struct Terms {
  std::vector<T> values;
  Int128 exact_units = 0;
  // Exact up to the rounding of 2^20 long double additions (relative
  // 2^-44 at most).
  long double absolute_sum = 0.0L;
  int spread = 0;
};

template <typename T>
Terms<T> MakeTerms(std::uint64_t seed, int mantissa_bits, int spread) {
  SplitMix random(seed);
  Terms<T> terms;
  terms.spread = spread;
  terms.values.reserve(static_cast<std::size_t>(kN));
  const std::uint64_t mask = (std::uint64_t{1} << mantissa_bits) - 1;
  for (index_t i = 0; i < kN; ++i) {
    const std::uint64_t bits = random.Next();
    auto m = static_cast<std::int64_t>(bits & mask);
    if (((bits >> 62U) & 1U) != 0) {
      m = -m;
    }
    const int e = static_cast<int>((bits >> 40U) % static_cast<std::uint64_t>(
                                                       (2 * spread) + 1)) -
                  spread;
    terms.values.push_back(
        static_cast<T>(std::ldexp(static_cast<double>(m), e)));
    terms.exact_units += static_cast<Int128>(m) *
                         (Int128{1} << static_cast<unsigned>(e + spread));
    terms.absolute_sum +=
        std::ldexp(static_cast<long double>(m < 0 ? -m : m), e);
  }
  return terms;
}

// The exact sum as long double (relative error at most 2^-63).
template <typename T>
long double ExactSum(const Terms<T>& terms) {
  return std::ldexp(static_cast<long double>(terms.exact_units), -terms.spread);
}

// gamma_{n-1} sum |x_i| (Higham, section 4.2) for unit roundoff u, with
// sum |x_i| raised by 1e-12 relative for the rounding of absolute_sum, plus
// 2^-62 sum |x_i| for the rounding of the long double exact sum.
template <typename T>
long double SumBound(const Terms<T>& terms) {
  const long double u = std::numeric_limits<T>::epsilon() / 2.0L;
  const auto k = static_cast<long double>(kN - 1);
  const long double gamma = (k * u) / (1.0L - (k * u));
  return (gamma * terms.absolute_sum * (1.0L + 1e-12L)) +
         (std::ldexp(terms.absolute_sum, -62));
}

// The reproducible order of execute.h, written from its description: chunks
// of 2048 positions; lane t of a chunk adds the terms at t, t + 256, ...,
// t + 1792 to 0 in order; lanes are added by halving; chunk results by
// pairing, an odd last carried.
template <typename T>
T ReferencePattern(const std::vector<T>& x) {
  const auto n = static_cast<index_t>(x.size());
  std::vector<T> partial;
  for (index_t first = 0; first < n; first += 2048) {
    std::vector<T> lane(256, T{0});
    for (index_t t = 0; t < 256; ++t) {
      for (index_t k = 0; k < 8; ++k) {
        const index_t position = first + t + (256 * k);
        if (position < n) {
          lane[static_cast<std::size_t>(t)] +=
              x[static_cast<std::size_t>(position)];
        }
      }
    }
    for (std::size_t s = 128; s >= 1; s /= 2) {
      for (std::size_t t = 0; t < s; ++t) {
        lane[t] = lane[t] + lane[t + s];
      }
    }
    partial.push_back(lane[0]);
  }
  if (partial.empty()) {
    return T{0};
  }
  while (partial.size() > 1) {
    std::vector<T> next;
    for (std::size_t j = 0; (2 * j) + 1 < partial.size(); ++j) {
      next.push_back(partial[2 * j] + partial[(2 * j) + 1]);
    }
    if (partial.size() % 2 == 1) {
      next.push_back(partial.back());
    }
    partial = std::move(next);
  }
  return partial[0];
}

// Bitwise equality of two floats or two doubles.
inline bool SameBits(float a, float b) {
  return std::bit_cast<std::uint32_t>(a) == std::bit_cast<std::uint32_t>(b);
}
inline bool SameBits(double a, double b) {
  return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b);
}

// The contexts that run in this build, with names.
struct Named {
  std::string name;
  ExecutionContext context;
};

class Contexts {
 public:
  Contexts() {
    list_.push_back({"serial", ExecutionContext::Host(HostBackend::kSerial)});
    list_.push_back({"automatic", ExecutionContext::Host()});
    if (kOpenMPBuild) {
      for (const int threads : {1, 2, 3, 4, 7}) {
        list_.push_back(
            {"openmp" + std::to_string(threads),
             ExecutionContext::Host(HostBackend::kOpenMP, threads)});
      }
      list_.push_back({"openmp", ExecutionContext::Host(HostBackend::kOpenMP)});
    }
    if (kDeviceBuild) {
      list_.push_back({"device", ExecutionContext::Device()});
      Result<Stream> created = imce::CreateStream();
      EXPECT_TRUE(created.ok());
      if (created.ok()) {
        stream_.emplace(std::move(created).value());
        list_.push_back({"stream", ExecutionContext::Device(*stream_)});
      }
    }
  }
  [[nodiscard]] const std::vector<Named>& list() const { return list_; }

 private:
  std::optional<Stream> stream_;
  std::vector<Named> list_;
};

// Runs per context: 20 on the device, 3 on the host.
int RunsIn(const ExecutionContext& context) {
  return context.space() == MemorySpace::kDevice ? 20 : 3;
}

// The sum of `terms` in `context` over ranges of rank 1, 2 and 3.
template <typename T>
std::vector<T> SumsByRank(const ExecutionContext& context, const View<T>& x) {
  std::vector<T> sums;
  const Result<T> one =
      imce::ParallelReduce(context, Range<1>(kN), {x}, SumReducer<T>{},
                           [=] IMCE_HOST_DEVICE(index_t i) { return x[i]; });
  const Result<T> two = imce::ParallelReduce(
      context, Range<2>(kRows, kColumns), {x}, SumReducer<T>{},
      [=] IMCE_HOST_DEVICE(index_t i, index_t j) {
        return x[(i * kColumns) + j];
      });
  const Result<T> three = imce::ParallelReduce(
      context, Range<3>(32, 32, kColumns), {x}, SumReducer<T>{},
      [=] IMCE_HOST_DEVICE(index_t i, index_t j, index_t k) {
        return x[(((i * 32) + j) * kColumns) + k];
      });
  EXPECT_TRUE(one.ok() && two.ok() && three.ok());
  if (one.ok() && two.ok() && three.ok()) {
    sums = {*one, *two, *three};
  }
  return sums;
}

template <typename T>
void CheckReproducibleSums(const Terms<T>& terms) {
  const T reference = ReferencePattern(terms.values);
  // The data round: left-to-right addition gives other bits.
  T sequential = T{0};
  for (const T value : terms.values) {
    sequential += value;
  }
  EXPECT_FALSE(SameBits(sequential, reference))
      << "the test data do not distinguish the orders";
  const long double exact = ExactSum(terms);
  const long double bound = SumBound(terms);
  EXPECT_LE(std::fabs(static_cast<long double>(reference) - exact), bound);
  const Contexts contexts;
  for (const Named& named : contexts.list()) {
    SCOPED_TRACE(named.name);
    Buffer<T> data = Filled(named.context.space(), terms.values);
    const View<T> x = data.view();
    for (int run = 0; run < RunsIn(named.context); ++run) {
      const std::vector<T> sums = SumsByRank(named.context, x);
      ASSERT_EQ(sums.size(), 3U);
      for (std::size_t rank = 0; rank < 3; ++rank) {
        EXPECT_TRUE(SameBits(sums[rank], reference))
            << "rank " << (rank + 1) << ", run " << run << ": " << sums[rank]
            << " != " << reference;
      }
    }
  }
}

TEST(Reproducible, DoubleSumsHaveTheDocumentedBitsEverywhere) {
  CheckReproducibleSums(MakeTerms<double>(20261223, 30, 20));
}

TEST(Reproducible, FloatSumsHaveTheDocumentedBitsEverywhere) {
  CheckReproducibleSums(MakeTerms<float>(42, 20, 10));
}

template <typename T>
void CheckBound(const Terms<T>& terms) {
  const long double exact = ExactSum(terms);
  const long double bound = SumBound(terms);
  const Contexts contexts;
  for (const Named& named : contexts.list()) {
    SCOPED_TRACE(named.name);
    Buffer<T> data = Filled(named.context.space(), terms.values);
    const View<T> x = data.view();
    for (const Determinism determinism :
         {Determinism::kReproducible, Determinism::kUnordered}) {
      const Result<T> sum = imce::ParallelReduce(
          named.context.WithDeterminism(determinism), Range<1>(kN), {x},
          SumReducer<T>{}, [=] IMCE_HOST_DEVICE(index_t i) { return x[i]; });
      ASSERT_TRUE(sum.ok());
      EXPECT_LE(std::fabs(static_cast<long double>(*sum) - exact), bound)
          << *sum << " vs " << exact;
    }
  }
}

TEST(Bound, EverySumIsWithinGammaOfTheExactSum) {
  CheckBound(MakeTerms<double>(20261223, 30, 20));
  CheckBound(MakeTerms<float>(42, 20, 10));
}

// The body of SerialUnorderedSumsAddInAscendingOrder (a free function:
// nvcc refuses device lambdas in a private TestBody).
void CheckSerialUnordered() {
  const Terms<double> terms = MakeTerms<double>(7, 30, 20);
  double sequential = 0.0;
  for (const double value : terms.values) {
    sequential += value;
  }
  Buffer<double> data = Filled(MemorySpace::kHost, terms.values);
  const View<double> x = data.view();
  const Result<double> sum =
      imce::ParallelReduce(ExecutionContext::Host(HostBackend::kSerial)
                               .WithDeterminism(Determinism::kUnordered),
                           Range<1>(kN), {x}, SumReducer<double>{},
                           [=] IMCE_HOST_DEVICE(index_t i) { return x[i]; });
  ASSERT_TRUE(sum.ok());
  EXPECT_TRUE(SameBits(*sum, sequential));
}

TEST(Bound, SerialUnorderedSumsAddInAscendingOrder) { CheckSerialUnordered(); }

// The smallest interval holding a set of values.
struct Interval {
  double low;
  double high;
};

// The body of OtherReducersEqualTheScansInEveryContext.
void CheckOtherReducers() {
  const Terms<double> terms = MakeTerms<double>(99, 30, 20);
  // Scans: the first position of the smallest and of the largest value.
  index_t argmin = 0;
  index_t argmax = 0;
  std::int64_t integer_sum = 0;
  for (index_t i = 0; i < kN; ++i) {
    const double value = terms.values[static_cast<std::size_t>(i)];
    if (value < terms.values[static_cast<std::size_t>(argmin)]) {
      argmin = i;
    }
    if (value > terms.values[static_cast<std::size_t>(argmax)]) {
      argmax = i;
    }
    integer_sum += (i % 1000) - 500;
  }
  const double minimum = terms.values[static_cast<std::size_t>(argmin)];
  const double maximum = terms.values[static_cast<std::size_t>(argmax)];
  const auto hull =
      imce::MakeJoin(Interval{std::numeric_limits<double>::infinity(),
                              -std::numeric_limits<double>::infinity()},
                     [] IMCE_HOST_DEVICE(Interval a, Interval b) {
                       return Interval{a.low < b.low ? a.low : b.low,
                                       a.high > b.high ? a.high : b.high};
                     });
  const Contexts contexts;
  for (const Named& named : contexts.list()) {
    for (const Determinism determinism :
         {Determinism::kReproducible, Determinism::kUnordered}) {
      SCOPED_TRACE(named.name + (determinism == Determinism::kReproducible
                                     ? " reproducible"
                                     : " unordered"));
      const ExecutionContext context =
          named.context.WithDeterminism(determinism);
      Buffer<double> data = Filled(context.space(), terms.values);
      const View<double> x = data.view();
      auto term = [=] IMCE_HOST_DEVICE(index_t i) { return x[i]; };
      const Range<1> range(kN);
      const Result<double> min =
          imce::ParallelReduce(context, range, {x}, MinReducer<double>{}, term);
      const Result<double> max =
          imce::ParallelReduce(context, range, {x}, MaxReducer<double>{}, term);
      const Result<Located<double>> located_min = imce::ParallelReduce(
          context, range, {x}, ArgMinReducer<double>{}, term);
      const Result<Located<double>> located_max = imce::ParallelReduce(
          context, range, {x}, ArgMaxReducer<double>{}, term);
      const Result<Interval> interval = imce::ParallelReduce(
          context, range, {x}, hull,
          [=] IMCE_HOST_DEVICE(index_t i) { return Interval{x[i], x[i]}; });
      const Result<std::int64_t> integers = imce::ParallelReduce(
          context, range, {}, SumReducer<std::int64_t>{},
          [] IMCE_HOST_DEVICE(index_t i) {
            return static_cast<std::int64_t>((i % 1000) - 500);
          });
      ASSERT_TRUE(min.ok() && max.ok() && located_min.ok() &&
                  located_max.ok() && interval.ok() && integers.ok());
      EXPECT_EQ(*min, minimum);
      EXPECT_EQ(*max, maximum);
      EXPECT_EQ(located_min->value, minimum);
      EXPECT_EQ(located_min->position, argmin);
      EXPECT_EQ(located_max->value, maximum);
      EXPECT_EQ(located_max->position, argmax);
      EXPECT_EQ(interval->low, minimum);
      EXPECT_EQ(interval->high, maximum);
      EXPECT_EQ(*integers, integer_sum);
    }
  }
}

TEST(Exact, OtherReducersEqualTheScansInEveryContext) { CheckOtherReducers(); }

// At the edge of the bound's domain for float, n = 2^24 ((n - 1) u < 1):
// 1 followed by 2^24 - 1 terms 2^-24, whose exact sum 2 - 2^-24 is computed
// by hand. Every sum in every context, reproducible and unordered, is within
// gamma_{n-1} sum |x_i| of it, and every reproducible one has the bits of
// ReferencePattern() (8192 chunks).
void CheckEdgeOfTheDomain() {
  constexpr index_t kEdge = index_t{1} << 24;
  std::vector<float> values(static_cast<std::size_t>(kEdge),
                            std::ldexp(1.0F, -24));
  values[0] = 1.0F;
  const long double exact = 2.0L - std::ldexp(1.0L, -24);
  const long double u = std::numeric_limits<float>::epsilon() / 2.0L;
  const auto k = static_cast<long double>(kEdge - 1);
  ASSERT_LT(k * u, 1.0L);
  const long double bound = ((k * u) / (1.0L - (k * u))) * exact;
  const float reference = ReferencePattern(values);
  const Contexts contexts;
  for (const Named& named : contexts.list()) {
    SCOPED_TRACE(named.name);
    Buffer<float> data = Filled(named.context.space(), values);
    const View<float> x = data.view();
    for (const Determinism determinism :
         {Determinism::kReproducible, Determinism::kUnordered}) {
      const Result<float> sum = imce::ParallelReduce(
          named.context.WithDeterminism(determinism), Range<1>(kEdge), {x},
          SumReducer<float>{},
          [=] IMCE_HOST_DEVICE(index_t i) { return x[i]; });
      ASSERT_TRUE(sum.ok());
      EXPECT_LE(std::fabs(static_cast<long double>(*sum) - exact), bound);
      if (determinism == Determinism::kReproducible) {
        EXPECT_TRUE(SameBits(*sum, reference)) << *sum << " != " << reference;
      }
    }
  }
}

TEST(Bound, HoldsAtTheEdgeOfItsDomainForFloat) { CheckEdgeOfTheDomain(); }

}  // namespace
