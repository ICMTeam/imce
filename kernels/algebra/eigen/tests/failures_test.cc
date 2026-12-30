// SPDX-License-Identifier: Apache-2.0
// Outcomes other than convergence, failures of operators, and the counts of
// the report (CTX-K-EIGEN): a limit reached returns the most wanted pairs
// with their residuals (kNotConverged); a shift at an eigenvalue makes the
// inner solve fail (kInnerSolve, its Krylov outcome named) while a shift
// 2^-40 (double) or 2^-10 (float) away converges; B = -I is reported
// (kIndefinite); an operator writing NaN is reported (kNotFinite); an
// operator's failure is returned unchanged; and the report counts exactly
// the applications that counting operators observe.
#include <gtest/gtest.h>

#include <concepts>
#include <cstdint>
#include <limits>
#include <vector>

#include "eigen_test_support.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas_options.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/algebra/eigen.h"
#include "imce/kernels/algebra/krylov.h"
#include "imce/kernels/algebra/matrix_operators.h"

namespace imce::internal_eigen_test {
namespace {

template <class T>
class Failures : public ::testing::Test {};
TYPED_TEST_SUITE(Failures, ScalarTypes);

template <class T>
constexpr double TauR() {
  return std::same_as<T, float> ? 1e-3 : 1e-10;
}

// Applies an exact matrix, counting its calls, optionally writing NaN or
// failing.
template <class T>
struct Counted {
  const Dense<T>* inner = nullptr;
  std::int64_t* calls = nullptr;
  int mode = 0;  // 0 apply, 1 NaN, 2 fail

  Status operator()(Transpose t, const ReadOnlyArrayView<T, 1>& x,
                    const ArrayView<T, 1>& y) const noexcept {
    ++*calls;
    if (mode == 2) {
      return Status(ErrorCode::kProvider, "the callback failed");
    }
    Status applied = inner->op.Apply(t, T{1}, x, T{0}, y);
    if (mode == 1) {
      y(0) = std::numeric_limits<T>::quiet_NaN();
    }
    return applied;
  }
};

template <class T>
auto MakeCounted(
    const Dense<T>& d,
    std::int64_t* calls,  // NOLINT(readability-non-const-parameter)
    int mode) {
  return *MakeCallbackOperator<T>(d.op.rows(), d.op.cols(), MemorySpace::kHost,
                                  Counted<T>{&d, calls, mode});
}

std::vector<double> Ladder(index_t n) {
  std::vector<double> d;
  d.reserve(Z(n));
  for (index_t i = 0; i < n; ++i) {
    d.push_back(static_cast<double>(i + 1));
  }
  return d;
}

TYPED_TEST(Failures, ALimitReturnsTheBestPairsWithTheirResiduals) {
  using T = TypeParam;
  const index_t n = 32;
  // Dominant eigenvalues 3 and -3 of equal magnitude: power iteration
  // cannot converge.
  std::vector<double> d(Z(n), 0.5);
  d[2] = 3.0;
  d[5] = -3.0;
  const Matrix a = Rotated(d);
  const Dense<T> op(a);
  EigenOptions<T> o;
  o.method = EigenMethod::kPower;
  o.which = EigenWhich::kLargestMagnitude;
  o.max_iterations = 40;
  o.relative_tolerance = TauR<T>();
  const Call<T> run = Solve<T>(op.op, o, false);
  EXPECT_EQ(run.status.code(), ErrorCode::kNumerical);
  EXPECT_EQ(run.report.outcome, EigenOutcome::kNotConverged);
  EXPECT_EQ(run.report.converged, 0);
  EXPECT_EQ(run.report.iterations, 40);
  Checked c;
  EXPECT_TRUE(CheckPair<T>(a, nullptr, run.out, 0, TauR<T>(), 0.0, &c, false));
  EXPECT_GT(run.out.residuals.view()(0), 0.0);
  // LOBPCG with no iteration returns the Rayleigh-Ritz pairs of the start.
  EigenOptions<T> l;
  l.method = EigenMethod::kLobpcg;
  l.which = EigenWhich::kSmallestReal;
  l.count = 2;
  l.max_iterations = 0;
  l.relative_tolerance = TauR<T>();
  const Matrix lap = Laplacian(n);
  const Dense<T> lop(lap);
  const Call<T> lrun = Solve<T>(lop.op, l, false);
  EXPECT_EQ(lrun.report.outcome, EigenOutcome::kNotConverged);
  EXPECT_EQ(lrun.report.iterations, 0);
  for (index_t j = 0; j < 2; ++j) {
    EXPECT_TRUE(CheckPair<T>(lap, nullptr, lrun.out, j, TauR<T>(), 0.0, nullptr,
                             false));
  }
}

TYPED_TEST(Failures, AShiftAtAnEigenvalueFailsTheInnerSolve) {
  using T = TypeParam;
  const index_t n = 32;
  const Matrix a = Diagonal(Ladder(n));
  const Dense<T> op(a);
  for (EigenMethod method :
       {EigenMethod::kInverse, EigenMethod::kLanczos, EigenMethod::kArnoldi}) {
    EigenOptions<T> o;
    o.method = method;
    o.problem = method == EigenMethod::kArnoldi ? EigenProblem::kNonsymmetric
                                                : EigenProblem::kSymmetric;
    o.which = EigenWhich::kNearestShift;
    o.shift = 3.0;
    o.inner_max_iterations = 200;
    const Call<T> run = Solve<T>(op.op, o, method == EigenMethod::kArnoldi);
    EXPECT_EQ(run.status.code(), ErrorCode::kNumerical);
    EXPECT_EQ(run.report.outcome, EigenOutcome::kInnerSolve);
    EXPECT_NE(run.report.inner_outcome, KrylovOutcome::kConverged);
    EXPECT_NE(run.report.inner_outcome, KrylovOutcome::kNotRun);
    EXPECT_GT(run.report.inner_solves, 0);
  }
  // A shift next to the eigenvalue converges to it.
  const double near =
      3.0 * (1.0 + (std::same_as<T, float> ? 0x1p-10 : 0x1p-40));
  EigenOptions<T> o;
  o.method = EigenMethod::kInverse;
  o.which = EigenWhich::kNearestShift;
  o.shift = near;
  o.relative_tolerance = TauR<T>();
  const Call<T> run = Solve<T>(op.op, o, false);
  EXPECT_TRUE(run.status.ok()) << run.status.message();
  EXPECT_TRUE(CheckAll<T>(a, nullptr, run.out, {Cx(3.0L, 0.0L)}, o.which, near,
                          TauR<T>(), 0.0, 1.0L));
}

TYPED_TEST(Failures, AnIndefiniteBIsReported) {
  using T = TypeParam;
  const index_t n = 16;
  const Matrix a = Laplacian(n);
  const Dense<T> op(a);
  const Matrix b = Diagonal(std::vector<double>(Z(n), -1.0));
  const Dense<T> bop(b);
  for (EigenMethod method : {EigenMethod::kPower, EigenMethod::kInverse,
                             EigenMethod::kLanczos, EigenMethod::kLobpcg}) {
    EigenOptions<T> o;
    o.method = method;
    o.which = WhichFor(method, EigenWhich::kSmallestReal);
    o.b = &bop.op;
    const Call<T> run = Solve<T>(op.op, o, false);
    EXPECT_EQ(run.status.code(), ErrorCode::kNumerical);
    EXPECT_EQ(run.report.outcome, EigenOutcome::kIndefinite);
  }
}

TYPED_TEST(Failures, NotFiniteAndFailedOperators) {
  using T = TypeParam;
  const index_t n = 16;
  const Matrix a = Laplacian(n);
  const Dense<T> dense(a);
  for (EigenMethod method :
       {EigenMethod::kPower, EigenMethod::kInverse, EigenMethod::kLanczos,
        EigenMethod::kArnoldi, EigenMethod::kLobpcg}) {
    for (int mode : {1, 2}) {
      std::int64_t calls = 0;
      const auto op = MakeCounted<T>(dense, &calls, mode);
      EigenOptions<T> o;
      o.method = method;
      o.problem = method == EigenMethod::kArnoldi ? EigenProblem::kNonsymmetric
                                                  : EigenProblem::kSymmetric;
      o.which = WhichFor(method, EigenWhich::kSmallestReal);
      o.shift = 0.5;
      const Call<T> run = Solve<T>(op, o, method == EigenMethod::kArnoldi);
      SCOPED_TRACE(::testing::Message() << "method " << static_cast<int>(method)
                                        << " mode " << mode);
      if (mode == 2) {
        EXPECT_EQ(run.status.code(), ErrorCode::kProvider);
        EXPECT_EQ(run.status.message(), "the callback failed");
      } else {
        EXPECT_EQ(run.status.code(), ErrorCode::kNumerical);
        const bool inner = method == EigenMethod::kInverse;
        EXPECT_TRUE(run.report.outcome == EigenOutcome::kNotFinite ||
                    (inner && run.report.outcome == EigenOutcome::kInnerSolve))
            << static_cast<int>(run.report.outcome);
      }
      EXPECT_GT(calls, 0);
    }
  }
}

TYPED_TEST(Failures, TheReportCountsEveryApplication) {
  using T = TypeParam;
  const index_t n = 24;
  const Matrix a = Laplacian(n, 6.0);
  const Matrix b = Mass(n);
  const Matrix t = Diagonal(std::vector<double>(Z(n), 0.125));
  const Dense<T> da(a);
  const Dense<T> db(b);
  const Dense<T> dt(t);
  struct Case {
    EigenMethod method;
    EigenWhich which;
    bool generalised;
    bool preconditioned;
  };
  for (const Case& c :
       {Case{EigenMethod::kPower, EigenWhich::kLargestMagnitude, false, false},
        Case{EigenMethod::kPower, EigenWhich::kLargestMagnitude, true, false},
        Case{EigenMethod::kInverse, EigenWhich::kNearestShift, true, false},
        Case{EigenMethod::kLanczos, EigenWhich::kLargestReal, true, false},
        Case{EigenMethod::kLanczos, EigenWhich::kNearestShift, true, false},
        Case{EigenMethod::kArnoldi, EigenWhich::kLargestReal, false, false},
        Case{EigenMethod::kLobpcg, EigenWhich::kSmallestReal, true, true}}) {
    std::int64_t na = 0;
    std::int64_t nb = 0;
    std::int64_t nt = 0;
    const auto ca = MakeCounted<T>(da, &na, 0);
    const auto cb = MakeCounted<T>(db, &nb, 0);
    const auto ct = MakeCounted<T>(dt, &nt, 0);
    EigenOptions<T> o;
    o.method = c.method;
    o.problem = c.method == EigenMethod::kArnoldi ? EigenProblem::kNonsymmetric
                                                  : EigenProblem::kSymmetric;
    o.which = c.which;
    o.shift = 1.0;
    o.count =
        c.method == EigenMethod::kPower || c.method == EigenMethod::kInverse
            ? 1
            : 2;
    o.b = c.generalised ? &cb : nullptr;
    o.preconditioner = c.preconditioned ? &ct : nullptr;
    o.max_iterations = 30;
    const Call<T> run = Solve<T>(ca, o, c.method == EigenMethod::kArnoldi);
    SCOPED_TRACE(::testing::Message()
                 << "method " << static_cast<int>(c.method));
    EXPECT_TRUE(run.status.ok() ||
                run.report.outcome == EigenOutcome::kNotConverged)
        << run.status.message();
    EXPECT_EQ(run.report.operator_applications, na);
    EXPECT_EQ(run.report.b_applications, nb);
    EXPECT_EQ(run.report.preconditioner_applications, nt);
    EXPECT_GT(na, 0);
    EXPECT_EQ(nb > 0, c.generalised);
    EXPECT_EQ(nt > 0, c.preconditioned);
  }
}

}  // namespace
}  // namespace imce::internal_eigen_test
