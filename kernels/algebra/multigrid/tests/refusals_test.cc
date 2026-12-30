// SPDX-License-Identifier: Apache-2.0
// The refusals of multigrid (CTX-K-MULTIGRID), each by its own call: the
// status code, and after each refusal the complete state unchanged (every
// field of the report, the vectors and the matrix values bit for bit);
// and the edges of every range accepted.
#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas_options.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "imce/kernels/algebra/algebraic_multigrid.h"
#include "imce/kernels/algebra/multigrid.h"
#include "multigrid_test_support.h"

namespace imce {
namespace {

using multigrid_test::BitsOf;
using multigrid_test::Csr;
using multigrid_test::CsrBits;
using multigrid_test::HostVector;
using multigrid_test::ModelProblem;

template <class T>
class RefusalsTest : public ::testing::Test {};
using Scalars = ::testing::Types<float, double>;
TYPED_TEST_SUITE(RefusalsTest, Scalars);

constexpr index_t kSide = 15;
constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kTiny = std::numeric_limits<double>::denorm_min();
constexpr double kBelow = 0x1p-501;  // below the domain
constexpr double kAbove = 0x1p501;   // above the domain
constexpr double kEdge = 0x1p-500;   // the lower domain edge

template <class T>
ArrayView<T, 1> Labelled(T* data, index_t n, MemorySpace space) {
  return *MakeArrayView(View<T>(data, n, space),
                        *MakeLayout(*MakeExtents(n), LayoutLeft{}));
}

// A report every field of which a refusal must leave as it is.
MultigridReport Sentinel() {
  MultigridReport r;
  r.failure = MultigridFailure::kCoarseningStalled;
  r.level = 7;
  r.row = 8;
  r.levels = 9;
  r.unknowns = 10;
  r.entries = 11;
  r.transfer_entries = 12;
  r.grid_complexity = 13.0;
  r.operator_complexity = 14.0;
  return r;
}

void ExpectSentinel(const MultigridReport& r) {
  const MultigridReport s = Sentinel();
  EXPECT_EQ(r.failure, s.failure);
  EXPECT_EQ(r.level, s.level);
  EXPECT_EQ(r.row, s.row);
  EXPECT_EQ(r.levels, s.levels);
  EXPECT_EQ(r.unknowns, s.unknowns);
  EXPECT_EQ(r.entries, s.entries);
  EXPECT_EQ(r.transfer_entries, s.transfer_entries);
  EXPECT_EQ(r.grid_complexity, s.grid_complexity);
  EXPECT_EQ(r.operator_complexity, s.operator_complexity);
}

template <class T>
CsrMatrix<T> Problem() {
  return Csr<T>(kSide, kSide, ModelProblem(1, kSide, false));
}

// Both setups (geometric on the 1D grid of 15 points, and each algebraic
// one) with these options refuse with `code`, leaving the report and the
// matrix unchanged.
template <class T>
void ExpectSetupRefused(const MultigridOptions& o,
                        const AlgebraicMultigridOptions& ao, ErrorCode code,
                        bool geometric) {
  const CsrMatrix<T> a = Problem<T>();
  const CsrBits before = BitsOf(a);
  MultigridReport r = Sentinel();
  if (geometric) {
    const Result<Multigrid<T>> m =
        MakeGeometricMultigrid<T>(a, MultigridGrid{1, {kSide, 1, 1}}, o, &r);
    EXPECT_EQ(m.status().code(), code);
    ExpectSentinel(r);
    EXPECT_EQ(BitsOf(a), before);
  }
  const Result<Multigrid<T>> m = MakeAlgebraicMultigrid<T>(a, ao, o, &r);
  EXPECT_EQ(m.status().code(), code);
  ExpectSentinel(r);
  EXPECT_EQ(BitsOf(a), before);
}

template <class T>
void ExpectSetupAccepted(const MultigridOptions& o,
                         const AlgebraicMultigridOptions& ao) {
  const CsrMatrix<T> a = Problem<T>();
  EXPECT_TRUE(
      MakeGeometricMultigrid<T>(a, MultigridGrid{1, {kSide, 1, 1}}, o, nullptr)
          .ok());
  const Result<Multigrid<T>> m = MakeAlgebraicMultigrid<T>(a, ao, o, nullptr);
  EXPECT_TRUE(m.ok()) << m.status().message();
}

TYPED_TEST(RefusalsTest, HierarchyOptions) {
  using T = TypeParam;
  const AlgebraicMultigridOptions ao;
  const auto refused = [&](const MultigridOptions& o) {
    ExpectSetupRefused<T>(o, ao, ErrorCode::kInvalidArgument, true);
  };
  MultigridOptions o;
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  o.smoother = static_cast<MultigridSmoother>(7);
  refused(o);
  for (const double w : {0.0, -0.0, -1.0, 1.5, std::nextafter(1.0, 2.0), kNan,
                         kInf, -kInf, kTiny, kBelow}) {
    o = MultigridOptions{};
    o.jacobi_weight = w;
    refused(o);
  }
  for (const auto& [pre, post] :
       std::vector<std::pair<std::int64_t, std::int64_t>>{
           {-1, 1}, {1, -1}, {65, 1}, {1, 65}, {0, 0}}) {
    o = MultigridOptions{};
    o.pre_smoothing = pre;
    o.post_smoothing = post;
    refused(o);
  }
  for (const std::int64_t l : {0, -1, 33}) {
    o = MultigridOptions{};
    o.max_levels = l;
    refused(o);
  }
  for (const index_t c : {0, -1, 4097}) {
    o = MultigridOptions{};
    o.max_coarse_order = c;
    refused(o);
  }
  // The edges.
  for (const double w : {kEdge, 1.0}) {
    o = MultigridOptions{};
    o.smoother = MultigridSmoother::kJacobi;
    o.jacobi_weight = w;
    ExpectSetupAccepted<T>(o, ao);
  }
  for (const auto& [pre, post] :
       std::vector<std::pair<std::int64_t, std::int64_t>>{
           {64, 0}, {0, 64}, {0, 1}, {1, 0}}) {
    o = MultigridOptions{};
    o.pre_smoothing = pre;
    o.post_smoothing = post;
    ExpectSetupAccepted<T>(o, ao);
  }
  for (const std::int64_t l : {1, 32}) {
    o = MultigridOptions{};
    o.max_levels = l;
    ExpectSetupAccepted<T>(o, ao);
  }
  for (const index_t c : {1, 4096}) {
    o = MultigridOptions{};
    o.max_coarse_order = c;
    ExpectSetupAccepted<T>(o, ao);
  }
  EXPECT_EQ(kMaxMultigridLevels, 32);
  EXPECT_EQ(kMaxMultigridSteps, 64);
}

TYPED_TEST(RefusalsTest, AlgebraicOptions) {
  using T = TypeParam;
  const MultigridOptions o;
  const auto refused = [&](const AlgebraicMultigridOptions& ao) {
    ExpectSetupRefused<T>(o, ao, ErrorCode::kInvalidArgument, false);
  };
  AlgebraicMultigridOptions ao;
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  ao.coarsening = static_cast<AlgebraicCoarsening>(9);
  refused(ao);
  for (const double s :
       {-1.0, -kEdge, std::nextafter(1.0, 2.0), kNan, kInf, kTiny, kBelow}) {
    ao = AlgebraicMultigridOptions{};
    ao.aggregation_strength = s;
    refused(ao);
    ao = AlgebraicMultigridOptions{};
    ao.classical_strength = s;
    refused(ao);
  }
  for (const double w : {0.0, -0.0, -1.0, 2.0, kNan, kInf, kTiny, kBelow}) {
    ao = AlgebraicMultigridOptions{};
    ao.prolongation_weight = w;
    refused(ao);
  }
  for (const double r :
       {0.0, -0.0, -0.5, std::nextafter(1.0, 2.0), kNan, kInf, kTiny, kBelow}) {
    ao = AlgebraicMultigridOptions{};
    ao.stall_ratio = r;
    refused(ao);
  }
  // The edges.
  const CsrMatrix<T> a = Problem<T>();
  const auto accepted = [&](const AlgebraicMultigridOptions& x) {
    const Result<Multigrid<T>> m = MakeAlgebraicMultigrid<T>(a, x, o, nullptr);
    EXPECT_TRUE(m.ok()) << m.status().message();
  };
  for (const AlgebraicCoarsening c : {AlgebraicCoarsening::kSmoothedAggregation,
                                      AlgebraicCoarsening::kClassical}) {
    for (const double s : {0.0, -0.0, kEdge, 0.25}) {
      ao = AlgebraicMultigridOptions{};
      ao.coarsening = c;
      ao.aggregation_strength = s;
      ao.classical_strength = s;
      accepted(ao);
    }
  }
  for (const double w : {kEdge, std::nextafter(2.0, 0.0)}) {
    ao = AlgebraicMultigridOptions{};
    ao.prolongation_weight = w;
    accepted(ao);
  }
  ao = AlgebraicMultigridOptions{};
  ao.stall_ratio = 1.0;
  accepted(ao);
  // A strength of 1 is accepted (this fixture stops at one level; the
  // coarsening at the thresholds is tested in amg_test.cc).
  ao = AlgebraicMultigridOptions{};
  ao.coarsening = AlgebraicCoarsening::kClassical;
  ao.classical_strength = 1.0;
  accepted(ao);
  // The smallest stall ratio refuses any coarsening as stalled, by name.
  ao = AlgebraicMultigridOptions{};
  ao.stall_ratio = kEdge;
  MultigridOptions deep;
  deep.max_coarse_order = 1;
  MultigridReport r;
  EXPECT_EQ(MakeAlgebraicMultigrid<T>(a, ao, deep, &r).status().code(),
            ErrorCode::kNumerical);
  EXPECT_EQ(r.failure, MultigridFailure::kCoarseningStalled);
}

TYPED_TEST(RefusalsTest, MatrixAndGrid) {
  using T = TypeParam;
  const MultigridOptions o;
  const AlgebraicMultigridOptions ao;
  // Not square.
  const CsrMatrix<T> wide = Csr<T>(2, 3, {{0, 0, 1.0}, {1, 1, 1.0}});
  const CsrBits wide_bits = BitsOf(wide);
  MultigridReport r = Sentinel();
  EXPECT_EQ(MakeGeometricMultigrid<T>(wide, MultigridGrid{1, {2, 1, 1}}, o, &r)
                .status()
                .code(),
            ErrorCode::kShape);
  ExpectSentinel(r);
  EXPECT_EQ(BitsOf(wide), wide_bits);
  EXPECT_EQ(MakeAlgebraicMultigrid<T>(wide, ao, o, &r).status().code(),
            ErrorCode::kShape);
  ExpectSentinel(r);
  EXPECT_EQ(BitsOf(wide), wide_bits);
  // Grids.
  const CsrMatrix<T> a = Problem<T>();
  const CsrBits before = BitsOf(a);
  const auto grid = [&](const MultigridGrid& g, ErrorCode code) {
    MultigridReport x = Sentinel();
    EXPECT_EQ(MakeGeometricMultigrid<T>(a, g, o, &x).status().code(), code)
        << g.dimension << " " << g.points[0];
    ExpectSentinel(x);
    EXPECT_EQ(BitsOf(a), before);
  };
  grid(MultigridGrid{0, {15, 1, 1}}, ErrorCode::kInvalidArgument);
  grid(MultigridGrid{-1, {15, 1, 1}}, ErrorCode::kInvalidArgument);
  grid(MultigridGrid{4, {15, 1, 1}}, ErrorCode::kInvalidArgument);
  grid(MultigridGrid{1, {0, 1, 1}}, ErrorCode::kInvalidArgument);
  grid(MultigridGrid{2, {15, 0, 1}}, ErrorCode::kInvalidArgument);
  grid(MultigridGrid{2, {15, -1, 1}}, ErrorCode::kInvalidArgument);
  grid(MultigridGrid{1, {14, 1, 1}}, ErrorCode::kShape);
  grid(MultigridGrid{2, {15, 2, 1}}, ErrorCode::kShape);
  grid(MultigridGrid{3, {std::int64_t{1} << 62, 4, 1}}, ErrorCode::kShape);
  // Directions beyond the dimension are not read; 3 x 5 x 1 is 15.
  EXPECT_TRUE(
      MakeGeometricMultigrid<T>(a, MultigridGrid{1, {15, 0, -3}}, o, nullptr)
          .ok());
  EXPECT_TRUE(
      MakeGeometricMultigrid<T>(a, MultigridGrid{3, {3, 5, 1}}, o, nullptr)
          .ok());
  // An empty matrix gives one level of order 0 (algebraic).
  const CsrMatrix<T> empty;
  Result<Multigrid<T>> m = MakeAlgebraicMultigrid<T>(empty, ao, o, &r);
  ASSERT_TRUE(m.ok());
  EXPECT_EQ(m->levels(), 1);
  EXPECT_EQ(r.levels, 1);
  EXPECT_EQ(r.unknowns, 0);
  EXPECT_EQ(r.grid_complexity, 0.0);
}

// Coarsening down to one unknown (15, 7, 3, 1 on the 1D grid).
MultigridOptions Deep() {
  MultigridOptions o;
  o.max_coarse_order = 1;
  return o;
}

// The fixture of the solve refusals: a hierarchy of four levels, b and x.
template <class T>
struct Solve {
  Solve()
      : a(Problem<T>()),
        m(std::move(MakeGeometricMultigrid<T>(
                        a, MultigridGrid{1, {kSide, 1, 1}}, Deep(), nullptr))
              .value()),
        b(HostVector<T>(multigrid_test::PseudoRandom(kSide, 1))),
        x(HostVector<T>(multigrid_test::PseudoRandom(kSide, 2))) {}

  // Runs the refused call and checks the report, b, x, every array in
  // `extra`, the matrix and every matrix of the hierarchy unchanged, bit
  // for bit.
  template <class Call>
  void Expect(Call call, ErrorCode code,
              const std::vector<const Array<T, 1>*>& extra = {}) {
    MultigridSolveReport r;
    r.outcome = MultigridOutcome::kMaxCycles;
    r.cycles = 5;
    r.threshold = 6.0;
    r.residual_norms = {7.0, 8.0};
    r.visits[0] = 9;
    const std::vector<std::uint64_t> b0 = BitsOf(b);
    const std::vector<std::uint64_t> x0 = BitsOf(x);
    std::vector<std::vector<std::uint64_t>> e0;
    e0.reserve(extra.size());
    for (const Array<T, 1>* e : extra) {
      e0.push_back(BitsOf(*e));
    }
    const CsrBits a0 = BitsOf(a);
    const std::vector<CsrBits> m0 = BitsOf(m);
    EXPECT_EQ(call(r).code(), code);
    EXPECT_EQ(r.outcome, MultigridOutcome::kMaxCycles);
    EXPECT_EQ(r.cycles, 5);
    EXPECT_EQ(r.threshold, 6.0);
    EXPECT_EQ(r.residual_norms, (std::vector<double>{7.0, 8.0}));
    EXPECT_EQ(r.visits[0], 9);
    for (std::size_t k = 1; k < r.visits.size(); ++k) {
      EXPECT_EQ(r.visits[k], 0);
    }
    EXPECT_EQ(BitsOf(b), b0);
    EXPECT_EQ(BitsOf(x), x0);
    for (std::size_t k = 0; k < extra.size(); ++k) {
      EXPECT_EQ(BitsOf(*extra[k]), e0[k]);
    }
    EXPECT_EQ(BitsOf(a), a0);
    EXPECT_EQ(BitsOf(m), m0);
  }

  CsrMatrix<T> a;
  Multigrid<T> m;
  Array<T, 1> b;
  Array<T, 1> x;
};

TYPED_TEST(RefusalsTest, SolveOptions) {
  using T = TypeParam;
  Solve<T> s;
  const auto solve = [&](const MultigridSolveOptions& o) {
    s.Expect(
        [&](MultigridSolveReport& r) {
          return SolveMultigrid<T>(s.m, s.b.view(), s.x.view(), o, r);
        },
        ErrorCode::kInvalidArgument);
  };
  MultigridSolveOptions o;
  o.cycle = static_cast<MultigridCycle>(3);
  solve(o);
  for (const double t : {-1.0, -kEdge, kNan, kInf, kTiny, kBelow, kAbove}) {
    o = MultigridSolveOptions{};
    o.relative_tolerance = t;
    solve(o);
    o = MultigridSolveOptions{};
    o.absolute_tolerance = t;
    solve(o);
  }
  for (const std::int64_t c : {std::int64_t{-1}, kMaxMultigridCycles + 1}) {
    o = MultigridSolveOptions{};
    o.max_cycles = c;
    solve(o);
  }
  const auto fmg = [&](const FullMultigridOptions& f) {
    s.Expect(
        [&](MultigridSolveReport& r) {
          return SolveFullMultigrid<T>(s.m, s.b.view(), s.x.view(), f, r);
        },
        ErrorCode::kInvalidArgument);
  };
  FullMultigridOptions f;
  f.cycle = static_cast<MultigridCycle>(5);
  fmg(f);
  for (const std::int64_t c : {0, -1, 65}) {
    f = FullMultigridOptions{};
    f.cycles_per_level = c;
    fmg(f);
  }
  // The edges.
  for (const double t : {0.0, -0.0, kEdge, kAbove / 2}) {
    MultigridSolveOptions e;
    e.relative_tolerance = t;
    e.absolute_tolerance = t;
    MultigridSolveReport r;
    const Status st = SolveMultigrid<T>(s.m, s.b.view(), s.x.view(), e, r);
    EXPECT_NE(st.code(), ErrorCode::kInvalidArgument);
  }
  for (const std::int64_t c : {std::int64_t{0}, kMaxMultigridCycles}) {
    MultigridSolveOptions e;
    e.max_cycles = c;
    MultigridSolveReport r;
    const Status st = SolveMultigrid<T>(s.m, s.b.view(), s.x.view(), e, r);
    EXPECT_NE(st.code(), ErrorCode::kInvalidArgument);
  }
  for (const std::int64_t c : {1, 64}) {
    FullMultigridOptions e;
    e.cycles_per_level = c;
    MultigridSolveReport r;
    EXPECT_TRUE(SolveFullMultigrid<T>(s.m, s.b.view(), s.x.view(), e, r).ok());
  }
  EXPECT_EQ(kMaxMultigridCycles, 1000000);
}

TYPED_TEST(RefusalsTest, SolveVectors) {
  using T = TypeParam;
  Solve<T> s;
  const auto both = [&](const Multigrid<T>& m, const ReadOnlyArrayView<T, 1>& b,
                        const ArrayView<T, 1>& x, ErrorCode code,
                        const std::vector<const Array<T, 1>*>& extra = {}) {
    s.Expect(
        [&](MultigridSolveReport& r) {
          return SolveMultigrid<T>(m, b, x, MultigridSolveOptions{}, r);
        },
        code, extra);
    s.Expect(
        [&](MultigridSolveReport& r) {
          return SolveFullMultigrid<T>(m, b, x, FullMultigridOptions{}, r);
        },
        code, extra);
  };
  // A hierarchy without levels.
  const Multigrid<T> none;
  EXPECT_EQ(none.levels(), 0);
  both(none, s.b.view(), s.x.view(), ErrorCode::kInvalidArgument);
  // Other extents.
  Array<T, 1> shorter = HostVector<T>(std::vector<double>(kSide - 1, 0.0));
  both(s.m, shorter.view(), s.x.view(), ErrorCode::kShape, {&shorter});
  both(s.m, s.b.view(), shorter.view(), ErrorCode::kShape, {&shorter});
  // Device-labelled views of the host arrays.
  const ArrayView<T, 1> db =
      Labelled<T>(s.b.view().data(), kSide, MemorySpace::kDevice);
  const ArrayView<T, 1> dx =
      Labelled<T>(s.x.view().data(), kSide, MemorySpace::kDevice);
  both(s.m, db, s.x.view(), ErrorCode::kMemoryAccess);
  both(s.m, s.b.view(), dx, ErrorCode::kMemoryAccess);
  // b and x in the same memory.
  both(s.m, s.x.view(), s.x.view(), ErrorCode::kInvalidArgument);
}

// b or x in the memory of the report: the residual norms (double) or, on
// a problem of order 1, the threshold; each solve refuses before writing,
// and the report, the other vector and the hierarchy stay as they were.
TEST(RefusalsReportTest, VectorsInTheReport) {
  const CsrMatrix<double> a = Problem<double>();
  Result<Multigrid<double>> m = MakeGeometricMultigrid<double>(
      a, MultigridGrid{1, {kSide, 1, 1}}, MultigridOptions{}, nullptr);
  ASSERT_TRUE(m.ok());
  const CsrMatrix<double> one = Csr<double>(1, 1, {{0, 0, 2.0}});
  Result<Multigrid<double>> m1 =
      MakeAlgebraicMultigrid<double>(one, {}, MultigridOptions{}, nullptr);
  ASSERT_TRUE(m1.ok());
  Array<double, 1> v =
      HostVector<double>(multigrid_test::PseudoRandom(kSide, 4));
  Array<double, 1> v1 = HostVector<double>({3.0});
  const std::vector<CsrBits> h0 = BitsOf(*m);
  const std::vector<CsrBits> h1 = BitsOf(*m1);
  const auto check = [&](bool small, bool as_b) {
    for (int solve = 0; solve < 2; ++solve) {
      MultigridSolveReport r;
      r.outcome = MultigridOutcome::kMaxCycles;
      r.cycles = 5;
      r.threshold = 6.0;
      r.residual_norms = multigrid_test::PseudoRandom(kSide, 7);
      for (std::size_t k = 0; k < r.visits.size(); ++k) {
        r.visits[k] = static_cast<std::int64_t>(k) + 3;
      }
      const MultigridSolveReport r0 = r;
      Array<double, 1>& other = small ? v1 : v;
      const std::vector<std::uint64_t> other0 = BitsOf(other);
      const index_t n = small ? 1 : kSide;
      double* inside = small ? &r.threshold : r.residual_norms.data();
      const ArrayView<double, 1> in =
          Labelled<double>(inside, n, MemorySpace::kHost);
      const ReadOnlyArrayView<double, 1> b =
          as_b ? ReadOnlyArrayView<double, 1>(in)
               : ReadOnlyArrayView<double, 1>(other.view());
      const ArrayView<double, 1> x = as_b ? other.view() : in;
      const Multigrid<double>& h = small ? *m1 : *m;
      const Status st =
          solve == 0
              ? SolveMultigrid<double>(h, b, x, MultigridSolveOptions{}, r)
              : SolveFullMultigrid<double>(h, b, x, FullMultigridOptions{}, r);
      EXPECT_EQ(st.code(), ErrorCode::kInvalidArgument)
          << small << as_b << solve;
      EXPECT_EQ(r.outcome, r0.outcome);
      EXPECT_EQ(r.cycles, r0.cycles);
      EXPECT_EQ(BitsOf(r.threshold), BitsOf(r0.threshold));
      ASSERT_EQ(r.residual_norms.size(), r0.residual_norms.size());
      for (std::size_t k = 0; k < r.residual_norms.size(); ++k) {
        EXPECT_EQ(BitsOf(r.residual_norms[k]), BitsOf(r0.residual_norms[k]));
      }
      EXPECT_EQ(r.visits, r0.visits);
      EXPECT_EQ(BitsOf(other), other0);
      EXPECT_EQ(BitsOf(*m), h0);
      EXPECT_EQ(BitsOf(*m1), h1);
    }
  };
  for (const bool small : {false, true}) {
    for (const bool as_b : {false, true}) {
      check(small, as_b);
    }
  }
}

// b or x in the hierarchy's storage (the values of A_0, P_0 or R_0) is
// refused by both solves, and an output of the preconditioner there by
// Apply() and Diagonal(), all leaving the hierarchy unchanged.
TYPED_TEST(RefusalsTest, VectorsInTheHierarchy) {
  using T = TypeParam;
  Solve<T> s;
  ASSERT_GE(s.m.levels(), 2);
  for (const CsrMatrix<T>* c :
       {&s.m.matrix(0), &s.m.prolongation(0), &s.m.restriction(0)}) {
    ASSERT_GE(c->entries(), kSide);
    const ArrayView<T, 1> in =
        Labelled<T>(c->values().data(), kSide, MemorySpace::kHost);
    for (int solve = 0; solve < 2; ++solve) {
      s.Expect(
          [&](MultigridSolveReport& r) {
            return solve == 0
                       ? SolveMultigrid<T>(s.m, s.b.view(), in,
                                           MultigridSolveOptions{}, r)
                       : SolveFullMultigrid<T>(s.m, s.b.view(), in,
                                               FullMultigridOptions{}, r);
          },
          ErrorCode::kInvalidArgument);
      s.Expect(
          [&](MultigridSolveReport& r) {
            return solve == 0
                       ? SolveMultigrid<T>(s.m, in, s.x.view(),
                                           MultigridSolveOptions{}, r)
                       : SolveFullMultigrid<T>(s.m, in, s.x.view(),
                                               FullMultigridOptions{}, r);
          },
          ErrorCode::kInvalidArgument);
    }
    for (const MultigridCycle cycle :
         {MultigridCycle::kV, MultigridCycle::kW, MultigridCycle::kF}) {
      Result<MultigridPreconditioner<T>> pc =
          MakeMultigridPreconditioner<T>(s.m, cycle);
      ASSERT_TRUE(pc.ok());
      const std::vector<CsrBits> h0 = BitsOf(s.m);
      const std::vector<std::uint64_t> b0 = BitsOf(s.b);
      EXPECT_TRUE(pc->SharesMemoryWith(in));
      EXPECT_FALSE(pc->SharesMemoryWith(s.x.view()));
      EXPECT_EQ(pc->Apply(Transpose::kNo, T{1}, s.b.view(), T{0}, in).code(),
                ErrorCode::kInvalidArgument);
      EXPECT_EQ(BitsOf(s.m), h0);
      EXPECT_EQ(BitsOf(s.b), b0);
      EXPECT_EQ(pc->Diagonal(in).code(), ErrorCode::kInvalidArgument);
      EXPECT_EQ(BitsOf(s.m), h0);
      EXPECT_EQ(BitsOf(s.b), b0);
    }
  }
}

TYPED_TEST(RefusalsTest, Preconditioner) {
  using T = TypeParam;
  Solve<T> s;
  const Multigrid<T> none;
  EXPECT_EQ(
      MakeMultigridPreconditioner<T>(none, MultigridCycle::kV).status().code(),
      ErrorCode::kInvalidArgument);
  const std::vector<CsrBits> h0 = BitsOf(s.m);
  EXPECT_EQ(MakeMultigridPreconditioner<T>(s.m, static_cast<MultigridCycle>(3))
                .status()
                .code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(BitsOf(s.m), h0);
  for (const MultigridCycle c :
       {MultigridCycle::kV, MultigridCycle::kW, MultigridCycle::kF}) {
    EXPECT_TRUE(MakeMultigridPreconditioner<T>(s.m, c).ok());
  }
}

}  // namespace
}  // namespace imce
