// SPDX-License-Identifier: Apache-2.0
// Tests that host work of execution model 2 runs on OpenMP threads as the
// context asks (CTX-F-EXEC-2 A1 and A2). In a build with IMCE_WITH_OPENMP
// (IMCE_EXEC2_REQUIRE_OPENMP), with OpenMP's dynamic adjustment of team sizes
// switched off, the loop body records the team size (omp_get_num_threads)
// and the thread numbers (omp_get_thread_num) it runs on, inside
// ParallelFor, a reproducible and an unordered ParallelReduce: a context
// with 1, 2, 3, 4 or 7 threads runs on a team of exactly that size, every
// thread of which takes part; one with OpenMP's default, and an automatic
// one, on omp_get_max_threads() threads; a serial one on the calling thread
// alone (std::this_thread::get_id() of every call is the caller's).
// The results are checked against closed forms. In any other build, OpenMP
// contexts are refused with kUnavailable.
#include <gtest/gtest.h>

#include <atomic>
#include <cstdint>
#include <thread>
#include <vector>

#include "exec2_test_support.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/annotations.h"
#include "imce/foundation/runtime/exec2/context.h"
#include "imce/foundation/runtime/exec2/execute.h"
#include "imce/foundation/runtime/exec2/range.h"
#include "imce/foundation/runtime/exec2/reducers.h"

#ifdef IMCE_EXEC2_REQUIRE_OPENMP
#include <omp.h>
#endif

namespace {

using imce::Determinism;
using imce::ErrorCode;
using imce::ExecutionContext;
using imce::HostBackend;
using imce::index_t;
using imce::Range;
using imce::Result;
using imce::SumReducer;

#ifdef IMCE_EXEC2_REQUIRE_OPENMP

// What the loop body saw: the largest team size and which thread numbers
// ran it.
struct Team {
  int size = 0;
  int overflow = 0;  // a thread number beyond the 256 recorded
  int foreign = 0;   // a call on a thread other than the caller's
  std::vector<int> threads = std::vector<int>(256, 0);
  std::thread::id caller = std::this_thread::get_id();

  // Called by the body on the thread that runs it.
  void See() {
    if (std::this_thread::get_id() != caller) {
      std::atomic_ref<int>(foreign).store(1);
    }
    const int number = omp_get_thread_num();
    if (number < 0 || number >= static_cast<int>(threads.size())) {
      std::atomic_ref<int>(overflow).store(1);
      return;
    }
    std::atomic_ref<int>(threads[static_cast<std::size_t>(number)]).store(1);
    std::atomic_ref<int> largest(size);
    int seen = largest.load();
    const int now = omp_get_num_threads();
    while (now > seen && !largest.compare_exchange_weak(seen, now)) {
    }
  }
  // The number of distinct threads that ran the body.
  int Distinct() const {
    int count = 0;
    for (const int seen : threads) {
      count += seen;
    }
    return count;
  }
  // Whether exactly the threads 0, ..., n - 1 ran the body.
  bool Exactly(int n) const {
    if (overflow != 0) {
      return false;
    }
    for (int t = 0; t < static_cast<int>(threads.size()); ++t) {
      if ((threads[static_cast<std::size_t>(t)] == 1) != (t < n)) {
        return false;
      }
    }
    return true;
  }
};

// Runs a ParallelFor over 30 x 40 x 50 in `context` and returns what its
// body saw.
Team ForTeam(const ExecutionContext& context) {
  Team team;
  const bool ok =
      imce::ParallelFor(context, Range<3>(30, 40, 50), {},
                        [&team](index_t, index_t, index_t) { team.See(); })
          .ok();
  EXPECT_TRUE(ok);
  return team;
}

// Sums 0, 1, ..., n - 1 (n = 8 chunks of 2048, at least one per thread
// of the explicit teams below) in `context` with
// `determinism`, checks the closed form and returns what the body saw.
Team ReduceTeam(const ExecutionContext& context, Determinism determinism) {
  Team team;
  constexpr index_t kN = 8 * 2048;
  const Result<std::int64_t> sum =
      imce::ParallelReduce(context.WithDeterminism(determinism), Range<1>(kN),
                           {}, SumReducer<std::int64_t>{}, [&team](index_t i) {
                             team.See();
                             return static_cast<std::int64_t>(i);
                           });
  EXPECT_TRUE(sum.ok());
  if (sum.ok()) {
    EXPECT_EQ(*sum, (kN * (kN - 1)) / 2);
  }
  return team;
}

class OpenMP : public ::testing::Test {
 protected:
  void SetUp() override { omp_set_dynamic(0); }
};

TEST_F(OpenMP, AnExplicitThreadCountGivesATeamOfThatSize) {
  for (const int threads : {1, 2, 3, 4, 7}) {
    SCOPED_TRACE(threads);
    const ExecutionContext context =
        ExecutionContext::Host(HostBackend::kOpenMP, threads);
    for (const Team& team :
         {ForTeam(context), ReduceTeam(context, Determinism::kReproducible),
          ReduceTeam(context, Determinism::kUnordered)}) {
      EXPECT_EQ(team.size, threads);
      EXPECT_TRUE(team.Exactly(threads)) << team.Distinct() << " threads";
    }
  }
}

TEST_F(OpenMP, TheDefaultTeamIsOpenMPsAndAutomaticUsesIt) {
  const int threads = omp_get_max_threads();
  for (const ExecutionContext& context :
       {ExecutionContext::Host(HostBackend::kOpenMP),
        ExecutionContext::Host()}) {
    for (const Team& team :
         {ForTeam(context), ReduceTeam(context, Determinism::kReproducible),
          ReduceTeam(context, Determinism::kUnordered)}) {
      EXPECT_EQ(team.size, threads);
      // Every thread of the team takes part when there are at least as
      // many chunks as threads; with more threads, at least 8 do.
      EXPECT_GE(team.Distinct(), threads < 8 ? threads : 8);
    }
  }
}

TEST_F(OpenMP, ASerialContextRunsOnTheCallingThreadAlone) {
  const ExecutionContext context = ExecutionContext::Host(HostBackend::kSerial);
  for (const Team& team :
       {ForTeam(context), ReduceTeam(context, Determinism::kReproducible),
        ReduceTeam(context, Determinism::kUnordered)}) {
    EXPECT_EQ(team.size, 1);
    EXPECT_TRUE(team.Exactly(1));
    EXPECT_EQ(team.foreign, 0) << "the body ran on another thread";
  }
}

#else

// The code with which a ParallelFor and a ParallelReduce in an OpenMP
// context return (free functions: nvcc refuses device lambdas in a private
// TestBody).
ErrorCode ForCode(const ExecutionContext& context) {
  return imce::ParallelFor(context, Range<1>(4), {},
                           [] IMCE_HOST_DEVICE(index_t) {})
      .code();
}

ErrorCode ReduceCode(const ExecutionContext& context) {
  return imce::ParallelReduce(context, Range<1>(4), {}, SumReducer<double>{},
                              [] IMCE_HOST_DEVICE(index_t) { return 1.0; })
      .status()
      .code();
}

TEST(OpenMP, OpenMPContextsAreRefusedWithoutOpenMP) {
  for (const int threads : {0, 1, 3}) {
    const ExecutionContext context =
        ExecutionContext::Host(HostBackend::kOpenMP, threads);
    EXPECT_EQ(ForCode(context), ErrorCode::kUnavailable);
    EXPECT_EQ(ReduceCode(context), ErrorCode::kUnavailable);
  }
  EXPECT_EQ(imce::ResolveHostBackend(HostBackend::kAutomatic),
            HostBackend::kSerial);
}

#endif

}  // namespace
