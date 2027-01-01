// SPDX-License-Identifier: Apache-2.0
// Non-symmetric problems (CTX-K-EIGEN): implicitly restarted Arnoldi, power
// and inverse iteration against spectra known exactly: A = S D S^{-1} with
// S unit upper bidiagonal and D block diagonal with real eigenvalues and
// conjugate pairs (accuracy factor kappa_F(S), Bauer-Fike), the companion
// matrix of (x - 1)(x - 2)...(x - 8) (accuracy factor kappa_F of the
// Vandermonde matrix of its roots), and a Jordan block J_3(5) beside a
// diagonal part (|lambda - 5| <= (3 R)^{1/3} once R < 1/3, from
// ||(J - lambda I)^{-1}||_2 <= sum_{k<3} |delta|^{-(k+1)}).
#include <gtest/gtest.h>

#include <cmath>
#include <complex>
#include <concepts>
#include <cstddef>
#include <vector>

#include "eigen_test_support.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/kernels/algebra/eigen.h"
#include "imce/kernels/algebra/krylov.h"

namespace imce::internal_eigen_test {
namespace {

template <class T>
class Nonsymmetric : public ::testing::Test {};
TYPED_TEST_SUITE(Nonsymmetric, ScalarTypes);

template <class T>
constexpr double TauR() {
  return std::same_as<T, float> ? 1e-3 : 1e-9;
}

template <class T>
void ExpectConverged(const Call<T>& run, index_t k) {
  EXPECT_TRUE(run.status.ok()) << run.status.message();
  EXPECT_EQ(run.report.outcome, EigenOutcome::kConverged);
  EXPECT_EQ(run.report.converged, k);
}

// D: 2 +- 3i, 7, -6, -1 +- 4i, then the reals (i - 13) / 16, i = 0..n-7.
struct Similarity {
  Matrix a;
  std::vector<Cx> spectrum;
  long double kappa = 0.0L;
  explicit Similarity(index_t n) {
    std::vector<Block> blocks{{2.0, 3.0}, {7.0, 0.0}, {-6.0, 0.0}, {-1.0, 4.0}};
    spectrum = {Cx(2.0L, 3.0L),  Cx(2.0L, -3.0L), Cx(7.0L, 0.0L),
                Cx(-6.0L, 0.0L), Cx(-1.0L, 4.0L), Cx(-1.0L, -4.0L)};
    for (index_t i = 0; i + 6 < n; ++i) {
      const double v = static_cast<double>(i - 13) / 16.0;
      blocks.push_back(Block{v, 0.0});
      spectrum.emplace_back(v, 0.0L);
    }
    a = Similar(BlockDiagonal(blocks));
    kappa = SimilarKappa(n);
  }
};

// The conjugate partner of a complex pair j is pair j + 1, its exact
// conjugate (value and vector), when both are returned.
template <class T>
::testing::AssertionResult CheckConjugates(const Outputs<T>& out) {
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

TYPED_TEST(Nonsymmetric, ArnoldiFindsRealValuesAndConjugatePairs) {
  using T = TypeParam;
  const index_t n = 32;
  const Similarity s(n);
  const Dense<T> op(s.a);
  struct Case {
    EigenWhich which;
    double sigma;
    index_t count;
  };
  for (const Case& c : {Case{EigenWhich::kLargestMagnitude, 0.0, 4},
                        Case{EigenWhich::kLargestMagnitude, 0.0, 3},
                        Case{EigenWhich::kLargestReal, 0.0, 3},
                        Case{EigenWhich::kSmallestReal, 0.0, 2},
                        Case{EigenWhich::kNearestShift, 0.7, 3}}) {
    EigenOptions<T> o;
    o.method = EigenMethod::kArnoldi;
    o.problem = EigenProblem::kNonsymmetric;
    o.which = c.which;
    o.shift = c.sigma;
    o.count = c.count;
    o.relative_tolerance = TauR<T>();
    // In float the default inner tolerance 1e-4 is at the residual floor
    // of A - 0.7 I: with fused multiply-adds (x86-64-v3) an inner GMRES
    // stagnates there. 1e-3 leaves a margin of ten.
    if (std::same_as<T, float> && c.which == EigenWhich::kNearestShift) {
      o.inner_tolerance = 1e-3;
    }
    const Call<T> run = Solve<T>(op.op, o, true);
    ExpectConverged(run, c.count);
    const std::vector<Cx> wanted =
        Wanted(s.spectrum, c.which, static_cast<long double>(c.sigma), c.count);
    EXPECT_TRUE(CheckAll<T>(s.a, nullptr, run.out, wanted, c.which, c.sigma,
                            TauR<T>(), 0.0, s.kappa));
    EXPECT_TRUE(CheckConjugates<T>(run.out));
  }
}

// The default inner tolerance (1e-4 in float, 1e-12 in double) on the
// shift-and-invert case above: double converges to the three wanted pairs;
// in float the default sits at the residual floor of A - 0.7 I, so the call
// either converges to the wanted pairs or ends with kInnerSolve naming an
// inner outcome other than converged (with fused multiply-adds an inner
// GMRES stagnates there). It never returns OK with a pair that is not
// wanted (each value within 1/32 of its wanted eigenvalue) or whose
// reported residual misses its criterion (CheckCall).
TYPED_TEST(Nonsymmetric, DefaultInnerToleranceConvergesOrReportsTheInnerSolve) {
  using T = TypeParam;
  const index_t n = 32;
  const Similarity s(n);
  const Dense<T> op(s.a);
  EigenOptions<T> o;
  o.method = EigenMethod::kArnoldi;
  o.problem = EigenProblem::kNonsymmetric;
  o.which = EigenWhich::kNearestShift;
  o.shift = 0.7;
  o.count = 3;
  o.relative_tolerance = TauR<T>();
  EXPECT_EQ(o.inner_tolerance, (std::same_as<T, float> ? 1e-4 : 1e-12));
  const Call<T> run = Solve<T>(op.op, o, true);
  EXPECT_GT(run.report.inner_solves, 0);
  if (!std::same_as<T, float> || run.status.ok()) {
    ExpectConverged(run, 3);
    const std::vector<Cx> wanted = Wanted(s.spectrum, EigenWhich::kNearestShift,
                                          static_cast<long double>(0.7), 3);
    EXPECT_TRUE(CheckAll<T>(s.a, nullptr, run.out, wanted,
                            EigenWhich::kNearestShift, 0.7, TauR<T>(), 0.0,
                            s.kappa));
    EXPECT_TRUE(CheckConjugates<T>(run.out));
    // Each reported residual meets its criterion, decided independently.
    EXPECT_TRUE(CheckCall<T>(s.a, nullptr, run.out, run.status, run.report,
                             TauR<T>(), 0.0));
    // Each wanted eigenvalue (11/16, 12/16, 10/16) is at least 1/16 from
    // every other eigenvalue, so the open discs of radius 1/32 around them
    // are disjoint: each returned value lies strictly within 1/32 of its own.
    ASSERT_EQ(wanted.size(), 3U);
    for (index_t j = 0; j < 3; ++j) {
      EXPECT_LT(
          std::abs(run.out.lambda(j) - wanted[static_cast<std::size_t>(j)]),
          1.0L / 32.0L)
          << "pair " << j;
    }
  } else {
    EXPECT_EQ(run.status.code(), ErrorCode::kNumerical);
    EXPECT_EQ(run.status.message(), "an inner solve failed");
    EXPECT_EQ(run.report.outcome, EigenOutcome::kInnerSolve);
    EXPECT_NE(run.report.inner_outcome, KrylovOutcome::kConverged);
    EXPECT_NE(run.report.inner_outcome, KrylovOutcome::kNotRun);
  }
}

TYPED_TEST(Nonsymmetric, PowerAndInverseIteration) {
  using T = TypeParam;
  const index_t n = 32;
  const Similarity s(n);
  const Dense<T> op(s.a);
  {
    EigenOptions<T> o;
    o.method = EigenMethod::kPower;
    o.problem = EigenProblem::kNonsymmetric;
    o.which = EigenWhich::kLargestMagnitude;
    o.relative_tolerance = TauR<T>();
    const Call<T> run = Solve<T>(op.op, o, true);
    ExpectConverged(run, 1);
    EXPECT_TRUE(CheckAll<T>(s.a, nullptr, run.out, {Cx(7.0L, 0.0L)},
                            EigenWhich::kLargestMagnitude, 0.0, TauR<T>(), 0.0,
                            s.kappa));
    EXPECT_EQ(run.out.values_imag.view()(0), 0.0);
  }
  {
    EigenOptions<T> o;
    o.method = EigenMethod::kInverse;
    o.problem = EigenProblem::kNonsymmetric;
    o.which = EigenWhich::kNearestShift;
    o.shift = -5.5;
    o.relative_tolerance = TauR<T>();
    const Call<T> run = Solve<T>(op.op, o, true);
    ExpectConverged(run, 1);
    EXPECT_TRUE(CheckAll<T>(s.a, nullptr, run.out, {Cx(-6.0L, 0.0L)},
                            EigenWhich::kNearestShift, -5.5, TauR<T>(), 0.0,
                            s.kappa));
  }
}

TEST(NonsymmetricCompanion, ArnoldiAndPowerOnACompanionMatrix) {
  using T = double;
  const std::vector<double> roots{1, 2, 3, 4, 5, 6, 7, 8};
  const Matrix a = Companion(roots);
  const Dense<T> op(a);
  const long double kappa = CompanionKappa(roots);
  std::vector<Cx> spectrum;
  spectrum.reserve(roots.size());
  for (double r : roots) {
    spectrum.emplace_back(r, 0.0L);
  }
  {
    EigenOptions<T> o;
    o.method = EigenMethod::kArnoldi;
    o.problem = EigenProblem::kNonsymmetric;
    o.which = EigenWhich::kLargestMagnitude;
    o.count = 2;
    o.relative_tolerance = 1e-10;
    const Call<T> run = Solve<T>(op.op, o, true);
    ExpectConverged(run, 2);
    EXPECT_TRUE(CheckAll<T>(a, nullptr, run.out,
                            Wanted(spectrum, o.which, 0.0L, 2), o.which, 0.0,
                            1e-10, 0.0, kappa));
  }
  {
    EigenOptions<T> o;
    o.method = EigenMethod::kPower;
    o.problem = EigenProblem::kNonsymmetric;
    o.which = EigenWhich::kLargestMagnitude;
    o.relative_tolerance = 1e-10;
    o.max_iterations = 5000;
    const Call<T> run = Solve<T>(op.op, o, true);
    ExpectConverged(run, 1);
    EXPECT_TRUE(CheckAll<T>(a, nullptr, run.out, {Cx(8.0L, 0.0L)}, o.which, 0.0,
                            1e-10, 0.0, kappa));
  }
}

TYPED_TEST(Nonsymmetric, ArnoldiOnAJordanBlock) {
  using T = TypeParam;
  const index_t n = 20;
  Matrix a(n);
  for (index_t i = 0; i < 3; ++i) {
    a(i, i) = 5.0;
    if (i + 1 < 3) {
      a(i, i + 1) = 1.0;
    }
  }
  for (index_t i = 3; i < n; ++i) {
    a(i, i) = static_cast<double>((i % 5) - 2);
  }
  const Dense<T> op(a);
  for (EigenWhich which :
       {EigenWhich::kLargestMagnitude, EigenWhich::kLargestReal}) {
    EigenOptions<T> o;
    o.method = EigenMethod::kArnoldi;
    o.problem = EigenProblem::kNonsymmetric;
    o.which = which;
    o.count = 1;
    o.relative_tolerance = TauR<T>();
    const Call<T> run = Solve<T>(op.op, o, true);
    ExpectConverged(run, 1);
    Checked c;
    EXPECT_TRUE(CheckPair<T>(a, nullptr, run.out, 0, TauR<T>(), 0.0, &c));
    EXPECT_LT(c.r, 1.0L / 3.0L);
    EXPECT_LE(std::abs(run.out.lambda(0) - Cx(5.0L, 0.0L)),
              std::cbrt(3.0L * c.r) * (1.0L + 0x1p-30L));
  }
}

// A x = lambda B x with B = diag(b), b_i in {1, 2, 4}, and A = B S D S^{-1}
// (the Similarity fixture): B^{-1} A = S D S^{-1}, so the eigenvalues are
// those of D. For a pair with B-normalised x and R = ||A x - lambda B x||_2,
// lambda is an eigenvalue of B^{-1} A + E with ||E||_2 = ||B^{-1} r|| /
// ||x||_2 <= R sqrt(b_max) / b_min (x^T B x = 1 gives ||x||_2 >=
// 1 / sqrt(b_max)), so by Bauer-Fike some eigenvalue lies within
// kappa_F(S) * 2 R of lambda.
struct GeneralisedSimilarity {
  Matrix a;
  Matrix b;
  std::vector<Cx> spectrum;
  long double factor = 0.0L;
  explicit GeneralisedSimilarity(index_t n) {
    const Similarity s(n);
    std::vector<double> d;
    d.reserve(Z(n));
    for (index_t i = 0; i < n; ++i) {
      d.push_back(static_cast<double>(1 << (i % 3)));
    }
    b = Diagonal(d);
    a = Product(b, s.a);
    spectrum = s.spectrum;
    factor = s.kappa * 2.0L;
  }
};

TYPED_TEST(Nonsymmetric, GeneralisedArnoldiPowerAndInverse) {
  using T = TypeParam;
  const index_t n = 32;
  const GeneralisedSimilarity g(n);
  const Dense<T> a(g.a);
  const Dense<T> b(g.b);
  struct Case {
    EigenMethod method;
    EigenWhich which;
    double sigma;
    index_t count;
  };
  for (const Case& c :
       {Case{EigenMethod::kArnoldi, EigenWhich::kLargestMagnitude, 0.0, 3},
        Case{EigenMethod::kArnoldi, EigenWhich::kLargestReal, 0.0, 3},
        Case{EigenMethod::kArnoldi, EigenWhich::kNearestShift, 3.0, 3},
        Case{EigenMethod::kPower, EigenWhich::kLargestMagnitude, 0.0, 1},
        Case{EigenMethod::kInverse, EigenWhich::kNearestShift, -5.5, 1}}) {
    SCOPED_TRACE(::testing::Message()
                 << "method " << static_cast<int>(c.method) << " which "
                 << static_cast<int>(c.which));
    EigenOptions<T> o;
    o.method = c.method;
    o.problem = EigenProblem::kNonsymmetric;
    o.which = c.which;
    o.shift = c.sigma;
    o.count = c.count;
    o.b = &b.op;
    o.relative_tolerance = TauR<T>();
    const Call<T> run = Solve<T>(a.op, o, true);
    ExpectConverged(run, c.count);
    const std::vector<Cx> wanted =
        Wanted(g.spectrum, c.which, static_cast<long double>(c.sigma), c.count);
    EXPECT_TRUE(CheckAll<T>(g.a, &g.b, run.out, wanted, c.which, c.sigma,
                            TauR<T>(), 0.0, g.factor));
    EXPECT_TRUE(CheckConjugates<T>(run.out));
    EXPECT_GT(run.report.b_applications, 0);
    EXPECT_GT(run.report.inner_solves, 0);
  }
}

}  // namespace
}  // namespace imce::internal_eigen_test
