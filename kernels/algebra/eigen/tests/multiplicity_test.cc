// SPDX-License-Identifier: Apache-2.0
// Multiple and clustered eigenvalues, restarts, invariant subspaces and
// start vectors (CTX-K-EIGEN). Each feature is exercised by a case that
// fails without it: the deflation check finds the copies of a triple
// eigenvalue that one start vector cannot see (and they are missing with
// the check off); restarts are needed for convergence (max_iterations = 0
// does not converge); a start vector spanning an invariant subspace of
// dimension 2 still yields three pairs (the process continues with a new
// vector).
#include <gtest/gtest.h>

#include <bit>
#include <cmath>
#include <concepts>
#include <cstdint>
#include <vector>

#include "eigen_test_support.h"
#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas_options.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/algebra/eigen.h"
#include "imce/kernels/algebra/matrix_operators.h"

namespace imce::internal_eigen_test {
namespace {

template <class T>
class Multiplicity : public ::testing::Test {};
TYPED_TEST_SUITE(Multiplicity, ScalarTypes);

// The bit pattern of a float or double.
template <class U>
auto Bits(U x) {
  if constexpr (sizeof(U) == 4) {
    return std::bit_cast<std::uint32_t>(x);
  } else {
    return std::bit_cast<std::uint64_t>(x);
  }
}

template <class T>
constexpr index_t Order() {
  return std::same_as<T, float> ? 32 : 64;
}

template <class T>
constexpr double TauR() {
  return std::same_as<T, float> ? 1e-3 : 1e-10;
}

template <class T>
long double OrthogonalityBound(index_t n) {
  return 16.0L * static_cast<long double>(n) * Unit<T>();
}

template <class T>
void ExpectConverged(const Call<T>& run, index_t k) {
  EXPECT_TRUE(run.status.ok()) << run.status.message();
  EXPECT_EQ(run.report.outcome, EigenOutcome::kConverged);
  EXPECT_EQ(run.report.converged, k);
}

// 5 (three times, at 2, 9 and 17), 4, 3 (twice), then distinct values
// -1 + i / n.
std::vector<double> Triple(index_t n) {
  std::vector<double> d;
  d.reserve(Z(n));
  for (index_t i = 0; i < n; ++i) {
    d.push_back(-1.0 + (static_cast<double>(i) / static_cast<double>(n)));
  }
  d[2] = 5.0;
  d[9] = 5.0;
  d[17] = 5.0;
  d[4] = 4.0;
  d[6] = 3.0;
  d[20] = 3.0;
  return d;
}

// diag(Triple) and a start vector with exact zeros at the copies 9 and 17:
// A v and the orthogonalisations keep those elements exactly 0, so no
// Krylov space of this start holds another copy of 5, and only the
// deflation check (from new start vectors) can find them.
TYPED_TEST(Multiplicity, DeflationCheckFindsEveryCopy) {
  using T = TypeParam;
  const index_t n = Order<T>();
  const std::vector<double> d = Triple(n);
  const Matrix a = Diagonal(d);
  const Dense<T> op(a);
  std::vector<double> start(Z(n), 1.0);
  start[9] = 0.0;
  start[17] = 0.0;
  const Array<T, 1> sv = VectorOf<T>(start);
  const ReadOnlyArrayView<T, 1> sview = sv.view();
  const std::vector<Cx> wanted =
      Wanted(Real(std::vector<long double>(d.begin(), d.end())),
             EigenWhich::kLargestReal, 0.0L, 4);
  ASSERT_EQ(wanted[2], Cx(5.0L, 0.0L));
  EigenOptions<T> o;
  o.method = EigenMethod::kLanczos;
  o.which = EigenWhich::kLargestReal;
  o.count = 4;
  o.start = &sview;
  o.relative_tolerance = TauR<T>();
  const Call<T> run = Solve<T>(op.op, o, false);
  ExpectConverged(run, 4);
  EXPECT_TRUE(CheckAll<T>(a, nullptr, run.out, wanted, o.which, 0.0, TauR<T>(),
                          0.0, 1.0L));
  EXPECT_LE(Orthogonality<T>(nullptr, run.out), OrthogonalityBound<T>(n));
  // Two replacements and the check that ends them.
  EXPECT_EQ(run.report.deflation_checks, 3);
  // Without the check the start vector sees one copy of 5.
  o.deflation_check = false;
  const Call<T> plain = Solve<T>(op.op, o, false);
  EXPECT_TRUE(plain.status.ok()) << plain.status.message();
  EXPECT_EQ(plain.report.deflation_checks, 0);
  index_t fives = 0;
  for (index_t j = 0; j < 4; ++j) {
    fives += std::fabs(plain.out.values.view()(j) - 5.0) < 0.5 ? 1 : 0;
  }
  EXPECT_EQ(fives, 1);
  for (index_t j = 0; j < 4; ++j) {
    EXPECT_TRUE(CheckPair<T>(a, nullptr, plain.out, j, TauR<T>(), 0.0));
  }
}

TYPED_TEST(Multiplicity, LobpcgFindsEveryCopy) {
  using T = TypeParam;
  const index_t n = Order<T>();
  const std::vector<double> d = Triple(n);
  const Matrix a = Rotated(d, false);
  const Dense<T> op(a);
  EigenOptions<T> o;
  o.method = EigenMethod::kLobpcg;
  o.which = EigenWhich::kLargestReal;
  o.count = 4;
  o.relative_tolerance = TauR<T>();
  const Call<T> run = Solve<T>(op.op, o, false);
  ExpectConverged(run, 4);
  EXPECT_TRUE(
      CheckAll<T>(a, nullptr, run.out,
                  Wanted(Real(std::vector<long double>(d.begin(), d.end())),
                         o.which, 0.0L, 4),
                  o.which, 0.0, TauR<T>(), 0.0, 1.0L));
  EXPECT_LE(Orthogonality<T>(nullptr, run.out), OrthogonalityBound<T>(n));
}

TYPED_TEST(Multiplicity, ClusteredEigenvalues) {
  using T = TypeParam;
  const index_t n = Order<T>();
  std::vector<double> d;
  d.reserve(Z(n));
  for (index_t i = 0; i < n; ++i) {
    d.push_back(static_cast<double>(i % 5) / 8.0);
  }
  // Separations 2^-20 (double) and 2^-12 (float, so that Q diag(d) Q is
  // exact in float).
  const double gap = std::same_as<T, float> ? 0x1p-12 : 0x1p-20;
  d[1] = 3.0;
  d[8] = 3.0 + gap;
  d[15] = 3.0 + (2.0 * gap);
  const Matrix a = Rotated(d, std::same_as<T, float>);
  const Dense<T> op(a);
  const std::vector<long double> spectrum(d.begin(), d.end());
  for (EigenMethod method : {EigenMethod::kLanczos, EigenMethod::kLobpcg}) {
    EigenOptions<T> o;
    o.method = method;
    o.which = EigenWhich::kLargestReal;
    o.count = 3;
    o.relative_tolerance = TauR<T>();
    const Call<T> run = Solve<T>(op.op, o, false);
    ExpectConverged(run, 3);
    EXPECT_TRUE(CheckAll<T>(a, nullptr, run.out,
                            Wanted(Real(spectrum), o.which, 0.0L, 3), o.which,
                            0.0, TauR<T>(), 0.0, 1.0L));
    EXPECT_LE(Orthogonality<T>(nullptr, run.out), OrthogonalityBound<T>(n));
  }
  EigenOptions<T> o;
  o.method = EigenMethod::kLanczos;
  o.which = EigenWhich::kNearestShift;
  o.shift = 3.25;
  o.count = 3;
  o.relative_tolerance = TauR<T>();
  const Call<T> run = Solve<T>(op.op, o, false);
  ExpectConverged(run, 3);
  EXPECT_TRUE(CheckAll<T>(
      a, nullptr, run.out,
      Wanted(Real(spectrum), o.which, static_cast<long double>(o.shift), 3),
      o.which, o.shift, TauR<T>(), 0.0, 1.0L));
}

TYPED_TEST(Multiplicity, RestartsAreNeeded) {
  using T = TypeParam;
  const index_t n = Order<T>();
  const Matrix lap = Laplacian(n);
  const Dense<T> lop(lap);
  for (std::int64_t limit : {std::int64_t{1000}, std::int64_t{0}}) {
    EigenOptions<T> o;
    o.method = EigenMethod::kLanczos;
    o.which = EigenWhich::kLargestReal;
    o.count = 4;
    o.subspace = 6;
    o.max_iterations = limit;
    o.relative_tolerance = TauR<T>();
    const Call<T> run = Solve<T>(lop.op, o, false);
    if (limit > 0) {
      ExpectConverged(run, 4);
      EXPECT_GT(run.report.restarts, 0);
      EXPECT_TRUE(CheckAll<T>(
          lap, nullptr, run.out,
          Wanted(Real(LaplacianSpectrum(n, 1.0L)), o.which, 0.0L, 4), o.which,
          0.0, TauR<T>(), 0.0, 1.0L));
    } else {
      EXPECT_EQ(run.status.code(), ErrorCode::kNumerical);
      EXPECT_EQ(run.report.outcome, EigenOutcome::kNotConverged);
      EXPECT_EQ(run.report.restarts, 0);
      EXPECT_LT(run.report.converged, 4);
      EXPECT_TRUE(CheckCall<T>(lap, nullptr, run.out, run.status, run.report,
                               TauR<T>(), 0.0));
    }
  }
  std::vector<Block> blocks{{2.0, 3.0}, {7.0, 0.0}, {-6.0, 0.0}};
  blocks.reserve(Z(n));
  for (index_t i = 0; i < n - 4; ++i) {
    blocks.push_back(Block{(static_cast<double>(i % 9) / 4.0) - 1.0, 0.0});
  }
  const Matrix sim = Similar(BlockDiagonal(blocks));
  const Dense<T> sop(sim);
  for (std::int64_t limit : {std::int64_t{1000}, std::int64_t{0}}) {
    EigenOptions<T> o;
    o.method = EigenMethod::kArnoldi;
    o.problem = EigenProblem::kNonsymmetric;
    o.which = EigenWhich::kLargestMagnitude;
    o.count = 2;
    o.subspace = 4;
    o.max_iterations = limit;
    o.relative_tolerance = TauR<T>();
    const Call<T> run = Solve<T>(sop.op, o, true);
    if (limit > 0) {
      ExpectConverged(run, 2);
      EXPECT_GT(run.report.restarts, 0);
      EXPECT_TRUE(CheckAll<T>(sim, nullptr, run.out,
                              {Cx(7.0L, 0.0L), Cx(-6.0L, 0.0L)}, o.which, 0.0,
                              TauR<T>(), 0.0, SimilarKappa(n)));
    } else {
      EXPECT_EQ(run.report.outcome, EigenOutcome::kNotConverged);
      EXPECT_LT(run.report.converged, 2);
      EXPECT_TRUE(CheckCall<T>(sim, nullptr, run.out, run.status, run.report,
                               TauR<T>(), 0.0));
    }
  }
}

TYPED_TEST(Multiplicity, AnInvariantStartSubspaceIsNotAnEnd) {
  using T = TypeParam;
  const index_t n = Order<T>();
  std::vector<double> d;
  d.reserve(Z(n));
  for (index_t i = 0; i < n; ++i) {
    d.push_back(static_cast<double>(i + 1));
  }
  const Matrix a = Diagonal(d);
  const Dense<T> op(a);
  std::vector<double> start(Z(n), 0.0);
  start[Z(n - 1)] = 1.0;
  start[Z(n - 2)] = 1.0;
  const Array<T, 1> sv = VectorOf<T>(start);
  const ReadOnlyArrayView<T, 1> sview = sv.view();
  const std::vector<long double> spectrum(d.begin(), d.end());
  for (EigenMethod method : {EigenMethod::kLanczos, EigenMethod::kArnoldi}) {
    EigenOptions<T> o;
    o.method = method;
    o.problem = method == EigenMethod::kArnoldi ? EigenProblem::kNonsymmetric
                                                : EigenProblem::kSymmetric;
    o.which = EigenWhich::kLargestReal;
    o.count = 3;
    o.start = &sview;
    o.relative_tolerance = TauR<T>();
    const bool complex = method == EigenMethod::kArnoldi;
    SCOPED_TRACE(::testing::Message() << "method " << static_cast<int>(method));
    const Call<T> run = Solve<T>(op.op, o, complex);
    ExpectConverged(run, 3);
    EXPECT_TRUE(CheckAll<T>(a, nullptr, run.out,
                            Wanted(Real(spectrum), o.which, 0.0L, 3), o.which,
                            0.0, TauR<T>(), 0.0, 1.0L));
  }
}

TYPED_TEST(Multiplicity, StartVectorsAndDeterminism) {
  using T = TypeParam;
  const index_t n = Order<T>();
  std::vector<double> d;
  d.reserve(Z(n));
  for (index_t i = 0; i < n; ++i) {
    d.push_back(static_cast<double>(i % 6));
  }
  d[3] = 9.0;
  const Matrix a = Diagonal(d);
  const Dense<T> op(a);
  // Power iteration from the exact eigenvector e_3 converges at once.
  std::vector<double> e(Z(n), 0.0);
  e[3] = 1.0;
  const Array<T, 1> ev = VectorOf<T>(e);
  const ReadOnlyArrayView<T, 1> eview = ev.view();
  EigenOptions<T> o;
  o.method = EigenMethod::kPower;
  o.which = EigenWhich::kLargestMagnitude;
  o.start = &eview;
  o.relative_tolerance = TauR<T>();
  const Call<T> run = Solve<T>(op.op, o, false);
  ExpectConverged(run, 1);
  EXPECT_EQ(run.report.iterations, 0);
  EXPECT_EQ(run.out.values.view()(0), 9.0);
  EXPECT_EQ(run.out.residuals.view()(0), 0.0);
  for (index_t i = 0; i < n; ++i) {
    EXPECT_EQ(run.out.vectors.view()(i, 0), i == 3 ? T{1} : T{0}) << i;
    EXPECT_FALSE(std::signbit(run.out.vectors.view()(i, 0))) << i;
  }
  // Two identical calls give identical results, bit for bit.
  for (EigenMethod method :
       {EigenMethod::kPower, EigenMethod::kLanczos, EigenMethod::kLobpcg}) {
    EigenOptions<T> p;
    p.method = method;
    p.which = method == EigenMethod::kPower ? EigenWhich::kLargestMagnitude
                                            : EigenWhich::kLargestReal;
    p.relative_tolerance = TauR<T>();
    const Call<T> first = Solve<T>(op.op, p, false);
    const Call<T> second = Solve<T>(op.op, p, false);
    ASSERT_TRUE(first.status.ok());
    ASSERT_TRUE(second.status.ok());
    EXPECT_TRUE(CheckAll<T>(a, nullptr, first.out, {Cx(9.0L, 0.0L)}, p.which,
                            0.0, TauR<T>(), 0.0, 1.0L));
    // Bit for bit: the bit patterns of every output.
    EXPECT_EQ(Bits(first.out.values.view()(0)),
              Bits(second.out.values.view()(0)));
    EXPECT_EQ(Bits(first.out.residuals.view()(0)),
              Bits(second.out.residuals.view()(0)));
    for (index_t i = 0; i < n; ++i) {
      EXPECT_EQ(Bits(first.out.vectors.view()(i, 0)),
                Bits(second.out.vectors.view()(i, 0)))
          << i;
    }
    EXPECT_EQ(first.report.iterations, second.report.iterations);
  }
}

// A = diag(0, 1), B = diag(2^60, 1) from e_1: B^{-1} A e_1 = 0 ends the
// Krylov space at once, and every pseudo-random replacement keeps less
// than the invariance threshold of its B-norm (the B-norm of e_1 is
// 2^30); the coordinate vector e_2 completes the basis, so both pairs
// (1, e_2) and (0, 2^-30 e_1) are found exactly.
TYPED_TEST(Multiplicity, ABadlyScaledBStillCompletesTheBasis) {
  using T = TypeParam;
  const Matrix a = Diagonal({0.0, 1.0});
  const Matrix b = Diagonal({0x1p60, 1.0});
  const Dense<T> da(a);
  const Dense<T> db(b);
  const Array<T, 1> e1 = VectorOf<T>({1.0, 0.0});
  const ReadOnlyArrayView<T, 1> view = e1.view();
  EigenOptions<T> o;
  o.method = EigenMethod::kLanczos;
  o.which = EigenWhich::kLargestReal;
  o.count = 2;
  o.b = &db.op;
  o.start = &view;
  o.relative_tolerance = TauR<T>();
  const Call<T> run = Solve<T>(da.op, o, false);
  ASSERT_TRUE(run.status.ok()) << run.status.message();
  EXPECT_EQ(run.report.converged, 2);
  EXPECT_TRUE(CheckAll<T>(a, &b, run.out, {Cx(1.0L, 0.0L), Cx(0.0L, 0.0L)},
                          o.which, 0.0, TauR<T>(), 0.0, 1.0L));
  EXPECT_EQ(run.out.vectors.view()(0, 0), T{0});
  EXPECT_EQ(run.out.vectors.view()(1, 0), T{1});
  EXPECT_EQ(run.out.vectors.view()(0, 1), static_cast<T>(0x1p-30));
  EXPECT_EQ(run.out.vectors.view()(1, 1), T{0});
}

// B x = (s, s + eps x_2), s = x_1 + x_2 (B = [[1, 1], [1, 1 + eps]],
// symmetric positive definite, eps = 2^-400), A = 0, from e_1 (double):
// B^{-1} A e_1 = 0 ends the Krylov space. A replacement w keeps
// sqrt(eps) |w_2| / sqrt((w_1 + w_2)^2 + eps w_2^2) of its B-norm after
// B-orthogonalisation against e_1: for e_1 nothing, for e_2 2^-200, for
// the pseudo-random vectors less than n u = 2^-52 unless |w_1 + w_2| <
// 2^-148 |w_2|. So the basis cannot be completed: the one pair found is
// (0, e_1) with rho = 0 exactly, and the second slot is empty (NaN,
// imaginary parts 0). (In float no eps of the numeric domain, at least
// 2^-60, keeps every pseudo-random vector below n u = 2^-23.)
struct Nearly {
  double eps;
  Status operator()(Transpose /*t*/, const ReadOnlyArrayView<double, 1>& x,
                    const ArrayView<double, 1>& y) const noexcept {
    const double s = x(0) + x(1);
    y(0) = s;
    y(1) = s + (eps * x(1));
    return Status::Ok();
  }
};

TEST(MultiplicityIncomplete, AnIncompleteBasisLeavesItsSlotsEmpty) {
  const Matrix a = Diagonal({0.0, 0.0});
  const Dense<double> da(a);
  const auto b =
      *MakeCallbackOperator<double>(2, 2, MemorySpace::kHost, Nearly{0x1p-400});
  const Array<double, 1> e1 = VectorOf<double>({1.0, 0.0});
  const ReadOnlyArrayView<double, 1> view = e1.view();
  EigenOptions<double> o;
  o.method = EigenMethod::kLanczos;
  o.which = EigenWhich::kLargestReal;
  o.count = 2;
  o.b = &b;
  o.start = &view;
  o.relative_tolerance = 1e-10;
  const Call<double> run = Solve<double>(da.op, o, true);
  EXPECT_EQ(run.status.code(), ErrorCode::kNumerical);
  EXPECT_EQ(run.report.outcome, EigenOutcome::kNotConverged);
  EXPECT_EQ(run.report.converged, 1);
  EXPECT_EQ(run.out.values.view()(0), 0.0);
  EXPECT_EQ(run.out.residuals.view()(0), 0.0);
  EXPECT_EQ(run.out.vectors.view()(0, 0), 1.0);
  EXPECT_EQ(run.out.vectors.view()(1, 0), 0.0);
  EXPECT_TRUE(std::isnan(run.out.values.view()(1)));
  EXPECT_TRUE(std::isnan(run.out.residuals.view()(1)));
  for (index_t j = 0; j < 2; ++j) {
    EXPECT_EQ(run.out.values_imag.view()(j), 0.0) << j;
  }
  for (index_t i = 0; i < 2; ++i) {
    EXPECT_TRUE(std::isnan(run.out.vectors.view()(i, 1))) << i;
    EXPECT_EQ(run.out.vectors_imag.view()(i, 0), 0.0) << i;
    EXPECT_EQ(run.out.vectors_imag.view()(i, 1), 0.0) << i;
  }
}

}  // namespace
}  // namespace imce::internal_eigen_test
