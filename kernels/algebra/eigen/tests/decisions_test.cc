// SPDX-License-Identifier: Apache-2.0
// The convergence decision, the order of tied and conjugate eigenvalues and
// the Ritz vectors of small projected matrices (CTX-K-EIGEN), on fixtures
// whose answers follow by hand:
// - A = [[2, 1], [1, 2]] from x = e_1 with no iteration: lambda = 2,
//   A x - lambda x = (0, 1), so rho = 1 and ||x||_2 = 1 exactly; the pair
//   converges exactly when 1 <= max(tau_a, 2 tau_r);
// - a block of Ritz pairs some of which converge: the count of the report
//   against the count decided here;
// - ties: diag(1, -1) nearest 0 (-1 first, increasing real part), the
//   rotation [[0, -1], [1, 0]] nearest 0 (+i first), +-i beside 0 by
//   largest real part (the conjugates adjacent) and 1 +- 3i, 1 +- 2i by
//   largest real part (larger |Im| first);
// - A = [[a, a], [0, 3a]] (eigenvalues a and 3a, eigenvectors (1, 0) and
//   (1, 2)/sqrt(5)) at a = 2^-54, 1/4 and 2^40: the smallest is a with the
//   vector e_1, whatever the scale;
// - the lower triangular A = [[2, 0, 0], [1, 0, 0], [0, 1, 1]], which
//   Arnoldi from e_1 reproduces exactly (basis e_1, e_2, e_3): the
//   eigenvalue 0 has the vector (0, 1, -1)/sqrt(2), whose Ritz vector needs
//   the row exchange of the LU factorisation of H;
// - conjugate groups in Arnoldi: two identical rotation blocks (+-i twice,
//   each pair adjacent), the second member of a pair assessed by its own
//   operator applications (rotation beside 0 from e_1, no restart: 3
//   Arnoldi steps and 2 applications per member), and a pair whose Ritz
//   value and assessed eigenvalue have imaginary parts of opposite sign
//   under shift-invert (the returned member is the one whose assessed
//   eigenvalue has the positive imaginary part); the grouping by adjacency
//   and the sort of groups as units directly, on exact ties.
// - the real sign rule as the rounded double comparison on I_2 from
//   (r, -1): r on each side of 1023/1024 and at it, where
//   fl((1 - 2^-10) M) lands on the smaller element.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <concepts>
#include <cstddef>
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
class Decisions : public ::testing::Test {};
TYPED_TEST_SUITE(Decisions, ScalarTypes);

template <class T>
constexpr double TauR() {
  return std::same_as<T, float> ? 1e-3 : 1e-10;
}

Matrix TwoByTwo() {
  Matrix a(2);
  a(0, 0) = 2.0;
  a(0, 1) = 1.0;
  a(1, 0) = 1.0;
  a(1, 1) = 2.0;
  return a;
}

// Power iteration with no iteration from e_1 on [[2, 1], [1, 2]].
template <class T>
Call<T> FromE1(const Dense<T>& op, double tau_r, double tau_a) {
  const Array<T, 1> e1 = VectorOf<T>({1.0, 0.0});
  const ReadOnlyArrayView<T, 1> view = e1.view();
  EigenOptions<T> o;
  o.method = EigenMethod::kPower;
  o.which = EigenWhich::kLargestMagnitude;
  o.start = &view;
  o.max_iterations = 0;
  o.relative_tolerance = tau_r;
  o.absolute_tolerance = tau_a;
  return Solve<T>(op.op, o, false);
}

TYPED_TEST(Decisions, TheCriterionIsDecidedExactly) {
  using T = TypeParam;
  const Matrix a = TwoByTwo();
  const Dense<T> op(a);
  struct Case {
    double tau_r;
    double tau_a;
    bool converged;
  };
  const double below_half = std::nextafter(0.5, 0.0);
  const double below_one = std::nextafter(1.0, 0.0);
  for (const Case& c :
       {Case{0.5, 0.0, true}, Case{below_half, 0.0, false},
        Case{0.0, 1.0, true}, Case{0.0, below_one, false},
        Case{below_half, 1.0, true}, Case{below_half, below_one, false}}) {
    SCOPED_TRACE(::testing::Message()
                 << "tau_r " << c.tau_r << " tau_a " << c.tau_a);
    const Call<T> run = FromE1<T>(op, c.tau_r, c.tau_a);
    EXPECT_EQ(run.status.ok(), c.converged) << run.status.message();
    EXPECT_EQ(run.report.outcome, c.converged ? EigenOutcome::kConverged
                                              : EigenOutcome::kNotConverged);
    EXPECT_EQ(run.report.converged, c.converged ? 1 : 0);
    EXPECT_EQ(run.report.iterations, 0);
    EXPECT_EQ(run.out.values.view()(0), 2.0);
    EXPECT_EQ(run.out.residuals.view()(0), 1.0);
    // The vector is the start e_1 (no iteration).
    const long double tol = std::same_as<T, float> ? 1e-6L : 1e-12L;
    EXPECT_LE(
        std::fabs(static_cast<long double>(run.out.vectors.view()(0, 0)) - 1),
        tol);
    EXPECT_LE(std::fabs(static_cast<long double>(run.out.vectors.view()(1, 0))),
              tol);
  }
}

// LOBPCG with no iteration on diag(1, ..., 16) from the eigenvector e_16
// (the rest of the block pseudo-random): the Rayleigh-Ritz pair of 16 is
// exact up to rounding, the other is not, and tau_a between their
// residuals makes exactly one converge.
TYPED_TEST(Decisions, AMixedBlockCountsItsConvergedPairs) {
  using T = TypeParam;
  const index_t n = 16;
  std::vector<double> d;
  d.reserve(Z(n));
  for (index_t i = 0; i < n; ++i) {
    d.push_back(static_cast<double>(i + 1));
  }
  const Matrix a = Diagonal(d);
  const Dense<T> op(a);
  std::vector<double> e(Z(n), 0.0);
  e[Z(n - 1)] = 1.0;
  const Array<T, 1> start = VectorOf<T>(e);
  const ReadOnlyArrayView<T, 1> view = start.view();
  EigenOptions<T> o;
  o.method = EigenMethod::kLobpcg;
  o.which = EigenWhich::kLargestReal;
  o.count = 2;
  o.start = &view;
  o.max_iterations = 0;
  o.relative_tolerance = 0.0;
  o.absolute_tolerance = 0.0;
  const Call<T> probe = Solve<T>(op.op, o, false);
  ASSERT_EQ(probe.report.outcome, EigenOutcome::kNotConverged);
  const double small =
      std::min(probe.out.residuals.view()(0), probe.out.residuals.view()(1));
  const double large =
      std::max(probe.out.residuals.view()(0), probe.out.residuals.view()(1));
  ASSERT_GE(large, 16.0 * small);
  ASSERT_GT(large, 0.0);
  o.absolute_tolerance = small > 0.0 ? std::sqrt(small * large) : large / 4.0;
  const Call<T> run = Solve<T>(op.op, o, false);
  EXPECT_EQ(run.status.code(), ErrorCode::kNumerical);
  EXPECT_EQ(run.report.outcome, EigenOutcome::kNotConverged);
  EXPECT_EQ(run.report.converged, 1);
  EXPECT_TRUE(CheckCall<T>(a, nullptr, run.out, run.status, run.report, 0.0,
                           o.absolute_tolerance));
}

TYPED_TEST(Decisions, NearestShiftTiesFollowTheOrder) {
  using T = TypeParam;
  // diag(1, -1), sigma = 0: |1 - 0| = |-1 - 0|, increasing real part.
  {
    const Matrix a = Diagonal({1.0, -1.0});
    const Dense<T> op(a);
    EigenOptions<T> o;
    o.method = EigenMethod::kLanczos;
    o.which = EigenWhich::kNearestShift;
    o.shift = 0.0;
    o.relative_tolerance = TauR<T>();
    const Call<T> run = Solve<T>(op.op, o, false);
    ASSERT_TRUE(run.status.ok()) << run.status.message();
    EXPECT_TRUE(CheckAll<T>(a, nullptr, run.out, {Cx(-1.0L, 0.0L)}, o.which,
                            0.0, TauR<T>(), 0.0, 1.0L));
  }
  // The rotation, sigma = 0: +i before -i.
  {
    const Matrix a = BlockDiagonal({Block{0.0, 1.0}});
    const Dense<T> op(a);
    for (EigenWhich which :
         {EigenWhich::kNearestShift, EigenWhich::kLargestReal}) {
      EigenOptions<T> o;
      o.method = EigenMethod::kArnoldi;
      o.problem = EigenProblem::kNonsymmetric;
      o.which = which;
      o.relative_tolerance = TauR<T>();
      const Call<T> run = Solve<T>(op.op, o, true);
      ASSERT_TRUE(run.status.ok()) << run.status.message();
      EXPECT_TRUE(CheckAll<T>(a, nullptr, run.out, {Cx(0.0L, 1.0L)}, which, 0.0,
                              TauR<T>(), 0.0, 1.0L));
    }
  }
}

// The second member of a conjugate pair is the exact conjugate of the
// first (value and vector), and pairs come out in the order of eigen.h.
template <class T>
::testing::AssertionResult Conjugates(const Outputs<T>& out) {
  for (index_t j = 0; j + 1 < out.k(); ++j) {
    if (out.lambda(j).imag() > 0.0L) {
      if (out.lambda(j + 1) != std::conj(out.lambda(j))) {
        return ::testing::AssertionFailure()
               << "pair " << j + 1 << " is not the conjugate";
      }
      const std::vector<Cx> x = out.vector(j);
      const std::vector<Cx> y = out.vector(j + 1);
      for (std::size_t i = 0; i < x.size(); ++i) {
        if (y[i] != std::conj(x[i])) {
          return ::testing::AssertionFailure()
                 << "vector " << j + 1 << " is not the conjugate";
        }
      }
      ++j;
    }
  }
  return ::testing::AssertionSuccess();
}

TYPED_TEST(Decisions, ConjugatePairsStayTogether) {
  using T = TypeParam;
  // +-i beside 0 (order 3) from e_1: the Krylov space of e_1 is that of
  // the rotation, the replacement vector is e_3 exactly, so H = A and the
  // real parts tie exactly at 0; by largest real part +i, -i, 0.
  {
    const Matrix a = BlockDiagonal({Block{0.0, 1.0}, Block{0.0, 0.0}});
    const Dense<T> op(a);
    const Array<T, 1> e1 = VectorOf<T>({1.0, 0.0, 0.0});
    const ReadOnlyArrayView<T, 1> view = e1.view();
    for (index_t count : {index_t{2}, index_t{3}}) {
      SCOPED_TRACE(::testing::Message() << "count " << count);
      EigenOptions<T> o;
      o.method = EigenMethod::kArnoldi;
      o.problem = EigenProblem::kNonsymmetric;
      o.which = EigenWhich::kLargestReal;
      o.count = count;
      o.start = &view;
      o.relative_tolerance = TauR<T>();
      o.absolute_tolerance = 1e-6;
      const Call<T> run = Solve<T>(op.op, o, true);
      ASSERT_TRUE(run.status.ok()) << run.status.message();
      const std::vector<Cx> wanted{Cx(0.0L, 1.0L), Cx(0.0L, -1.0L),
                                   Cx(0.0L, 0.0L)};
      EXPECT_TRUE(
          CheckAll<T>(a, nullptr, run.out,
                      std::vector<Cx>(wanted.begin(), wanted.begin() + count),
                      o.which, 0.0, TauR<T>(), 1e-6, 1.0L));
      EXPECT_TRUE(Conjugates<T>(run.out));
    }
  }
  // 1 +- 3i and 1 +- 2i (equal real parts), then -1 - i/8.
  {
    std::vector<Block> blocks{{1.0, 2.0}, {1.0, 3.0}};
    for (int i = 0; i < 6; ++i) {
      blocks.push_back(Block{-1.0 - (static_cast<double>(i) / 8.0), 0.0});
    }
    const Matrix a = BlockDiagonal(blocks);
    const Dense<T> op(a);
    EigenOptions<T> o;
    o.method = EigenMethod::kArnoldi;
    o.problem = EigenProblem::kNonsymmetric;
    o.which = EigenWhich::kLargestReal;
    o.count = 4;
    o.relative_tolerance = TauR<T>();
    const Call<T> run = Solve<T>(op.op, o, true);
    ASSERT_TRUE(run.status.ok()) << run.status.message();
    // The computed real parts tie only up to rounding, so the two pairs
    // may come in either order: each pair is checked against its exact
    // value, the conjugates adjacent, the order that of the returned
    // values.
    const bool three_first = std::fabs(run.out.lambda(0).imag()) > 2.5L;
    const std::vector<Cx> wanted =
        three_first ? std::vector<Cx>{Cx(1.0L, 3.0L), Cx(1.0L, -3.0L),
                                      Cx(1.0L, 2.0L), Cx(1.0L, -2.0L)}
                    : std::vector<Cx>{Cx(1.0L, 2.0L), Cx(1.0L, -2.0L),
                                      Cx(1.0L, 3.0L), Cx(1.0L, -3.0L)};
    EXPECT_TRUE(CheckAll<T>(a, nullptr, run.out, wanted, o.which, 0.0,
                            TauR<T>(), 0.0, 1.0L));
    EXPECT_TRUE(Conjugates<T>(run.out));
  }
}

TYPED_TEST(Decisions, ARitzVectorDoesNotDependOnTheScale) {
  using T = TypeParam;
  for (double scale : {0x1p-54, 0.25, 0x1p40}) {
    SCOPED_TRACE(::testing::Message() << "a " << scale);
    Matrix a(2);
    a(0, 0) = scale;
    a(0, 1) = scale;
    a(1, 1) = 3.0 * scale;
    const Dense<T> op(a);
    const Array<T, 1> e1 = VectorOf<T>({1.0, 0.0});
    const ReadOnlyArrayView<T, 1> view = e1.view();
    EigenOptions<T> o;
    o.method = EigenMethod::kArnoldi;
    o.problem = EigenProblem::kNonsymmetric;
    o.which = EigenWhich::kSmallestReal;
    o.start = &view;
    o.relative_tolerance = TauR<T>();
    const Call<T> run = Solve<T>(op.op, o, true);
    ASSERT_TRUE(run.status.ok()) << run.status.message();
    // kappa_F of the eigenvectors [[1, 1], [0, 2]] is 3.
    EXPECT_TRUE(CheckAll<T>(a, nullptr, run.out, {Cx(scale, 0.0L)}, o.which,
                            0.0, TauR<T>(), 0.0, 3.0L));
    // The vector is e_1 (the eigenvector of 3a is (1, 2)/sqrt(5)).
    const long double tol = std::same_as<T, float> ? 1e-6L : 1e-12L;
    EXPECT_LE(
        std::fabs(static_cast<long double>(run.out.vectors.view()(0, 0)) - 1),
        tol);
    EXPECT_LE(std::fabs(static_cast<long double>(run.out.vectors.view()(1, 0))),
              tol);
  }
}

TYPED_TEST(Decisions, TheRitzVectorNeedsTheRowExchange) {
  using T = TypeParam;
  Matrix a(3);
  a(0, 0) = 2.0;
  a(1, 0) = 1.0;
  a(2, 1) = 1.0;
  a(2, 2) = 1.0;
  const Dense<T> op(a);
  const Array<T, 1> e1 = VectorOf<T>({1.0, 0.0, 0.0});
  const ReadOnlyArrayView<T, 1> view = e1.view();
  EigenOptions<T> o;
  o.method = EigenMethod::kArnoldi;
  o.problem = EigenProblem::kNonsymmetric;
  o.which = EigenWhich::kSmallestReal;
  o.start = &view;
  o.max_iterations = 0;
  o.absolute_tolerance = std::same_as<T, float> ? 1e-5 : 1e-12;
  const Call<T> run = Solve<T>(op.op, o, true);
  ASSERT_TRUE(run.status.ok()) << run.status.message();
  EXPECT_EQ(run.report.restarts, 0);
  // The pair and its vector (0, 1, -1)/sqrt(2) directly.
  EXPECT_TRUE(CheckPair<T>(a, nullptr, run.out, 0, 0.0, o.absolute_tolerance));
  const long double h = std::sqrt(0.5L);
  const long double tol = std::same_as<T, float> ? 1e-4L : 1e-10L;
  EXPECT_LE(std::abs(run.out.lambda(0)), tol);
  EXPECT_LE(std::fabs(static_cast<long double>(run.out.vectors.view()(0, 0))),
            tol);
  EXPECT_LE(
      std::fabs(static_cast<long double>(run.out.vectors.view()(1, 0)) - h),
      tol);
  EXPECT_LE(
      std::fabs(static_cast<long double>(run.out.vectors.view()(2, 0)) + h),
      tol);
}

// +-i twice and -1, -2 by largest real part: the repeated pair comes as
// two adjacent conjugate pairs, +i first in each.
TYPED_TEST(Decisions, RepeatedConjugatePairsStayTogether) {
  using T = TypeParam;
  const Matrix a = BlockDiagonal(
      {Block{0.0, 1.0}, Block{0.0, 1.0}, Block{-1.0, 0.0}, Block{-2.0, 0.0}});
  const Dense<T> op(a);
  EigenOptions<T> o;
  o.method = EigenMethod::kArnoldi;
  o.problem = EigenProblem::kNonsymmetric;
  o.which = EigenWhich::kLargestReal;
  o.count = 4;
  o.relative_tolerance = TauR<T>();
  const Call<T> run = Solve<T>(op.op, o, true);
  ASSERT_TRUE(run.status.ok()) << run.status.message();
  EXPECT_TRUE(CheckAll<T>(
      a, nullptr, run.out,
      {Cx(0.0L, 1.0L), Cx(0.0L, -1.0L), Cx(0.0L, 1.0L), Cx(0.0L, -1.0L)},
      o.which, 0.0, TauR<T>(), 0.0, 1.0L));
  EXPECT_TRUE(Conjugates<T>(run.out));
}

// Counts the applications of a dense operator and fails from call
// `fail_at` on (0: never).
template <class T>
struct Counted {
  const Dense<T>* inner = nullptr;
  std::int64_t* calls = nullptr;
  std::int64_t fail_at = 0;

  Status operator()(Transpose t, const ReadOnlyArrayView<T, 1>& x,
                    const ArrayView<T, 1>& y) const noexcept {
    ++*calls;
    if (fail_at > 0 && *calls >= fail_at) {
      return Status(ErrorCode::kProvider, "counted failure");
    }
    return inner->op.Apply(t, T{1}, x, T{0}, y);
  }
};

// +-i beside 0 from e_1 with no restart: Arnoldi applies A three times;
// both members of the pair are assessed, each with A applied to the real
// and the imaginary part of its vector, so A is applied 3 + 2 + 2 times,
// as an operator counting its calls observes and the report says; a
// failure of the sixth call (the second member's assessment) is returned.
TYPED_TEST(Decisions, TheSecondMemberIsAssessed) {
  using T = TypeParam;
  const Matrix a = BlockDiagonal({Block{0.0, 1.0}, Block{0.0, 0.0}});
  const Dense<T> dense(a);
  std::int64_t calls = 0;
  const auto op = *MakeCallbackOperator<T>(3, 3, MemorySpace::kHost,
                                           Counted<T>{&dense, &calls, 0});
  const Array<T, 1> e1 = VectorOf<T>({1.0, 0.0, 0.0});
  const ReadOnlyArrayView<T, 1> view = e1.view();
  EigenOptions<T> o;
  o.method = EigenMethod::kArnoldi;
  o.problem = EigenProblem::kNonsymmetric;
  o.which = EigenWhich::kLargestReal;
  o.count = 2;
  o.start = &view;
  o.max_iterations = 0;
  o.relative_tolerance = TauR<T>();
  o.absolute_tolerance = 1e-6;
  const Call<T> run = Solve<T>(op, o, true);
  ASSERT_TRUE(run.status.ok()) << run.status.message();
  EXPECT_EQ(calls, 7);
  EXPECT_EQ(run.report.operator_applications, 7);
  EXPECT_TRUE(CheckAll<T>(a, nullptr, run.out,
                          {Cx(0.0L, 1.0L), Cx(0.0L, -1.0L)}, o.which, 0.0,
                          TauR<T>(), 1e-6, 1.0L));
  EXPECT_TRUE(Conjugates<T>(run.out));
  std::int64_t failing_calls = 0;
  const auto failing = *MakeCallbackOperator<T>(
      3, 3, MemorySpace::kHost, Counted<T>{&dense, &failing_calls, 6});
  const Call<T> failed = Solve<T>(failing, o, true);
  EXPECT_EQ(failed.status.code(), ErrorCode::kProvider);
  EXPECT_EQ(failed.status.message(), "counted failure");
  EXPECT_EQ(failing_calls, 6);
}

// Float Arnoldi from e_1 (the basis e_1, e_2) on [[17/128, -(1023/1024)^2],
// [1, -17/128]], eigenvalues +-i c, c^2 = (1023/1024)^2 - (17/128)^2, the
// eigenvector (17/128 + i c, 1) with moduli in the ratio 1023/1024, just at
// the sign threshold 1 - 2^-10: the rounding of the rotation can move the
// first element below it. The second vector is still the exact conjugate
// of the first, both normalised, with the sign rule and residuals checked.
TEST(DecisionsArnoldi, TheConjugateOfARoundedVectorIsExact) {
  Matrix a(2);
  const double r = 1023.0 / 1024.0;
  a(0, 0) = 17.0 / 128.0;
  a(0, 1) = -(r * r);
  a(1, 0) = 1.0;
  a(1, 1) = -17.0 / 128.0;
  const Dense<float> op(a);
  const Array<float, 1> e1 = VectorOf<float>({1.0, 0.0});
  const ReadOnlyArrayView<float, 1> view = e1.view();
  EigenOptions<float> o;
  o.method = EigenMethod::kArnoldi;
  o.problem = EigenProblem::kNonsymmetric;
  o.which = EigenWhich::kLargestMagnitude;
  o.count = 2;
  o.start = &view;
  o.max_iterations = 0;
  o.relative_tolerance = 1e-3;
  const Call<float> run = Solve<float>(op.op, o, true);
  ASSERT_TRUE(run.status.ok()) << run.status.message();
  EXPECT_TRUE(
      CheckCall<float>(a, nullptr, run.out, run.status, run.report, 1e-3, 0.0));
  EXPECT_TRUE(Conjugates<float>(run.out));
  EXPECT_GT(run.out.lambda(0).imag(), 0.0L);
}

// Power iteration with no iteration on I_2 from (r, -1) in double: the
// sign rule for a real vector is the rounded double comparison
// |x_i| >= fl(M * (1 - 2^-10)). With r = 1023/1024 + 2^-20 the first
// element is above the threshold (kept positive: x = (r, -1) / sqrt(1 +
// r^2)); with r = 1023/1024 - 2^-20 it is below (the vector negated:
// x = (-r, 1) / sqrt(1 + r^2)); both margins are about 2^32 roundings wide.
// With r = 1023/1024 normalisation gives x = (X, -N) 2^-53 with the
// integers X = 6365939505151013 and N = 6372162319916557 (review 5), so
// m = N 2^-53 = |x_2| is the largest modulus: 1023 N - 1024 X = 499, so
// (1023/1024) N = X + 499/1024 lies in [2^52, 2^53), where the double
// spacing is 1, and rounds to X; that is, fl((1023/1024) m) = X 2^-53 =
// |x_1| < (1023/1024) m. The first element meets t although it is below
// (1 - 2^-10) m, and is kept positive: x = (r, -1) / sqrt(1 + r^2).
// Each returned component is compared with that expected vector, evaluated
// in long double from r, within 2^-50.
TEST(DecisionsSign, TheRealRuleIsTheRoundedComparison) {
  Matrix a(2);
  a(0, 0) = 1.0;
  a(1, 1) = 1.0;
  const Dense<double> op(a);
  struct Case {
    double r;
    bool first;  // the first element is the one at t
  };
  const double ratio = 1023.0 / 1024.0;
  for (const Case& c : {Case{ratio + 0x1p-20, true},
                        Case{ratio - 0x1p-20, false}, Case{ratio, true}}) {
    SCOPED_TRACE(::testing::Message() << "r " << c.r);
    const Array<double, 1> start = VectorOf<double>({c.r, -1.0});
    const ReadOnlyArrayView<double, 1> view = start.view();
    EigenOptions<double> o;
    o.method = EigenMethod::kPower;
    o.which = EigenWhich::kLargestMagnitude;
    o.start = &view;
    o.max_iterations = 0;
    o.relative_tolerance = 1e-10;
    const Call<double> run = Solve<double>(op.op, o, false);
    ASSERT_TRUE(run.status.ok()) << run.status.message();
    EXPECT_TRUE(CheckCall<double>(a, nullptr, run.out, run.status, run.report,
                                  1e-10, 0.0));
    const double x0 = run.out.vectors.view()(0, 0);
    const double x1 = run.out.vectors.view()(1, 0);
    if (c.r == ratio) {
      // The boundary fixture, decided from the integers.
      const auto big_x =
          static_cast<std::int64_t>(std::ldexp(std::fabs(x0), 53));
      const auto big_n =
          static_cast<std::int64_t>(std::ldexp(std::fabs(x1), 53));
      ASSERT_EQ(big_x, 6365939505151013);
      ASSERT_EQ(big_n, 6372162319916557);
      const std::int64_t d = (1023 * big_n) - (1024 * big_x);
      ASSERT_EQ(d, 499);
      ASSERT_GE(big_x, std::int64_t{1} << 52);
    }
    // The expected vector, oriented by the case, from r alone.
    const long double r = c.r;
    const long double norm = std::sqrt(1.0L + (r * r));
    const long double orient = c.first ? 1.0L : -1.0L;
    EXPECT_LE(std::fabs(static_cast<long double>(x0) - (orient * r / norm)),
              0x1p-50L);
    EXPECT_LE(std::fabs(static_cast<long double>(x1) + (orient / norm)),
              0x1p-50L);
    EXPECT_EQ(x0 > 0.0, c.first);
    EXPECT_EQ(x1 > 0.0, !c.first);
  }
}

// Shift-invert Arnoldi nearest 0 with a basis of 3 from e_1 and no
// restart on a matrix of order 4: the member of the Ritz pair of A^{-1}
// whose mapped value 1/theta has the positive imaginary part has a
// Rayleigh quotient with the negative one, so ordering by the mapped
// values alone would return it for the one slot; the member returned is
// the one whose assessed eigenvalue has the positive imaginary part.
TEST(DecisionsArnoldi, TheAssessedSignOrdersAPair) {
  Matrix a(4);
  const double rows[4][4] = {{10.0, 1.0, 10.0, -5.0},
                             {-1.0, 0.0, 0.0, 0.0},
                             {0.0, 0.0, 0.0, 1.0},
                             {1.0, 0.0, 1.0, -0.5}};
  for (index_t i = 0; i < 4; ++i) {
    for (index_t j = 0; j < 4; ++j) {
      a(i, j) = rows[i][j];
    }
  }
  const Dense<double> op(a);
  const Array<double, 1> e1 = VectorOf<double>({1.0, 0.0, 0.0, 0.0});
  const ReadOnlyArrayView<double, 1> view = e1.view();
  EigenOptions<double> o;
  o.method = EigenMethod::kArnoldi;
  o.problem = EigenProblem::kNonsymmetric;
  o.which = EigenWhich::kNearestShift;
  o.shift = 0.0;
  o.count = 1;
  o.subspace = 3;
  o.start = &view;
  o.max_iterations = 0;
  o.relative_tolerance = 0.0;
  o.absolute_tolerance = 100.0;
  const Call<double> run = Solve<double>(op.op, o, true);
  ASSERT_TRUE(run.status.ok()) << run.status.message();
  EXPECT_TRUE(CheckCall<double>(a, nullptr, run.out, run.status, run.report,
                                0.0, 100.0));
  EXPECT_GT(run.out.lambda(0).imag(), 0.0L);
}

// Conjugate groups from the eigenvalues as GeneralEigenvalues() returns
// them: +-i twice (an exact tie) is two pairs, not +i, +i, -i, -i; a real
// value and a pair; a positive imaginary part without its conjugate next.
TEST(DecisionsGroups, PairsAreFoundByAdjacency) {
  using internal_eigen::ConjugateGroups;
  EXPECT_EQ(ConjugateGroups({0.0, 0.0, 0.0, 0.0}, {1.0, -1.0, 1.0, -1.0}),
            (std::vector<index_t>{2, 2}));
  EXPECT_EQ(ConjugateGroups({3.0, 1.0, 1.0}, {0.0, 2.0, -2.0}),
            (std::vector<index_t>{1, 2}));
  EXPECT_EQ(ConjugateGroups({1.0, 1.0}, {1.0, -0.5}),
            (std::vector<index_t>{1, 1}));
  EXPECT_EQ(ConjugateGroups({1.0, 2.0}, {1.0, -1.0}),
            (std::vector<index_t>{1, 1}));
}

// Runs sort as units by their first item: two identical pairs +i, -i stay
// +i, -i, +i, -i (sorting the items would give +i, +i, -i, -i), and a
// pair moves past a single value as a whole.
TEST(DecisionsGroups, RunsSortAsUnits) {
  const auto before = [](const Cx& x, const Cx& y) {
    return Before(EigenWhich::kLargestReal, 0.0L, x, y);
  };
  std::vector<Cx> items{Cx(0.0L, 1.0L), Cx(0.0L, -1.0L), Cx(0.0L, 1.0L),
                        Cx(0.0L, -1.0L)};
  internal_eigen::SortRuns(items, {2, 2}, before);
  EXPECT_EQ(items, (std::vector<Cx>{Cx(0.0L, 1.0L), Cx(0.0L, -1.0L),
                                    Cx(0.0L, 1.0L), Cx(0.0L, -1.0L)}));
  std::vector<Cx> mixed{Cx(-1.0L, 0.0L), Cx(2.0L, 1.0L), Cx(2.0L, -1.0L)};
  internal_eigen::SortRuns(mixed, {1, 2}, before);
  EXPECT_EQ(mixed, (std::vector<Cx>{Cx(2.0L, 1.0L), Cx(2.0L, -1.0L),
                                    Cx(-1.0L, 0.0L)}));
}

// The LU solve of the Ritz vectors on M = [[2, 0, 0], [1, 0, 1], [0, 1, 1]]
// (stored by columns), whose second step exchanges rows 2 and 3 after the
// first step stored the multiplier 1/2 in row 2: M y = (2, 2, 3) has the
// solution (1, 2, 1) exactly; applying the exchange between the forward
// eliminations instead gives (1, 0, 2).
TEST(DecisionsLu, TheRowExchangesComeBeforeTheForwardSubstitution) {
  using C = std::complex<double>;
  std::vector<C> lu{C(2.0), C(1.0), C(0.0), C(0.0), C(0.0),
                    C(1.0), C(0.0), C(1.0), C(1.0)};
  std::vector<index_t> piv(3);
  internal_eigen::LuFactor(lu, 3, piv, 0x1p-60);
  EXPECT_EQ(piv, (std::vector<index_t>{0, 2, 2}));
  std::vector<C> y{C(2.0), C(2.0), C(3.0)};
  internal_eigen::LuSolve(lu, 3, piv, y);
  EXPECT_EQ(y, (std::vector<C>{C(1.0), C(2.0), C(1.0)}));
}

}  // namespace
}  // namespace imce::internal_eigen_test
