// SPDX-License-Identifier: Apache-2.0
// Symmetric standard problems (CTX-K-EIGEN): Lanczos, LOBPCG, power and
// inverse iteration against spectra known in closed form (the 1D
// Laplacian, diagonal matrices rotated by an exact Householder reflection),
// with the checks of eigen_test_support.h on every returned pair and, for a
// symmetric standard problem, each eigenvalue within R_j of the j-th wanted
// exact eigenvalue (some eigenvalue lies within ||A x - lambda x||_2 of
// lambda for a unit x; the order of the wanted ones makes it that one).
#include <gtest/gtest.h>

#include <cmath>
#include <concepts>
#include <utility>
#include <vector>

#include "eigen_test_support.h"
#include "imce/foundation/core/types.h"
#include "imce/kernels/algebra/eigen.h"
#include "imce/kernels/algebra/krylov.h"

namespace imce::internal_eigen_test {
namespace {

template <class T>
class Symmetric : public ::testing::Test {};
TYPED_TEST_SUITE(Symmetric, ScalarTypes);

template <class T>
constexpr index_t Order() {
  return std::same_as<T, float> ? 32 : 100;
}

template <class T>
constexpr double TauR() {
  return std::same_as<T, float> ? 1e-3 : 1e-10;
}

// Shift and invert: the inner solves (relative tolerance 1e-4 in float,
// 1e-12 in double) bound the residual a pair can reach, relative to
// |lambda| of the small eigenvalues found, so the criterion is looser there.
template <class T>
constexpr double TauShifted() {
  return std::same_as<T, float> ? 1e-2 : 1e-8;
}

// The orthogonality bound of the claim: max |x_i^T B x_j - delta_ij| <= 16
// n u over the returned vectors of a symmetric problem.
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

TYPED_TEST(Symmetric, LanczosFindsTheEndsOfTheLaplacian) {
  using T = TypeParam;
  const index_t n = Order<T>();
  const Matrix a = Laplacian(n);
  const Dense<T> op(a);
  for (EigenWhich which : {EigenWhich::kLargestReal, EigenWhich::kSmallestReal,
                           EigenWhich::kLargestMagnitude}) {
    EigenOptions<T> o;
    o.method = EigenMethod::kLanczos;
    o.which = which;
    o.count = 4;
    o.relative_tolerance = TauR<T>();
    const Call<T> run = Solve<T>(op.op, o, false);
    ExpectConverged(run, 4);
    const std::vector<Cx> wanted =
        Wanted(Real(LaplacianSpectrum(n, 1.0L)), which, 0.0L, 4);
    EXPECT_TRUE(CheckAll<T>(a, nullptr, run.out, wanted, which, 0.0, TauR<T>(),
                            0.0, 1.0L));
    EXPECT_LE(Orthogonality<T>(nullptr, run.out), OrthogonalityBound<T>(n));
    EXPECT_GE(run.report.deflation_checks, 1);
  }
}

TYPED_TEST(Symmetric, LanczosShiftAndInvertFindsTheNearest) {
  using T = TypeParam;
  const index_t n = Order<T>();
  const Matrix a = Laplacian(n);
  const Dense<T> op(a);
  for (const auto& [sigma, count] :
       std::vector<std::pair<double, index_t>>{{0.0, 4}, {1.3, 3}}) {
    SCOPED_TRACE(::testing::Message() << "sigma " << sigma);
    EigenOptions<T> o;
    o.method = EigenMethod::kLanczos;
    o.which = EigenWhich::kNearestShift;
    o.shift = sigma;
    o.count = count;
    o.relative_tolerance = TauShifted<T>();
    const Call<T> run = Solve<T>(op.op, o, false);
    ExpectConverged(run, count);
    const std::vector<Cx> wanted =
        Wanted(Real(LaplacianSpectrum(n, 1.0L)), EigenWhich::kNearestShift,
               static_cast<long double>(sigma), count);
    EXPECT_TRUE(CheckAll<T>(a, nullptr, run.out, wanted,
                            EigenWhich::kNearestShift, sigma, TauShifted<T>(),
                            0.0, 1.0L));
    EXPECT_LE(Orthogonality<T>(nullptr, run.out), OrthogonalityBound<T>(n));
    EXPECT_GT(run.report.inner_solves, 0);
    EXPECT_EQ(run.report.inner_outcome, KrylovOutcome::kConverged);
  }
}

TYPED_TEST(Symmetric, LanczosOnARotatedDiagonalByMagnitude) {
  using T = TypeParam;
  const index_t n = std::same_as<T, float> ? 32 : 64;
  std::vector<double> d;
  d.reserve(Z(n));
  for (index_t i = 0; i < n; ++i) {
    d.push_back(static_cast<double>((i % 11) - 5) / 2.0);
  }
  d[3] = -9.0;
  d[7] = 8.0;
  d[12] = -7.5;
  const Matrix a = Rotated(d);
  const Dense<T> op(a);
  EigenOptions<T> o;
  o.method = EigenMethod::kLanczos;
  o.which = EigenWhich::kLargestMagnitude;
  o.count = 3;
  o.relative_tolerance = TauR<T>();
  const Call<T> run = Solve<T>(op.op, o, false);
  ExpectConverged(run, 3);
  std::vector<long double> spectrum(d.begin(), d.end());
  const std::vector<Cx> wanted =
      Wanted(Real(spectrum), EigenWhich::kLargestMagnitude, 0.0L, 3);
  EXPECT_EQ(wanted[0], Cx(-9.0L, 0.0L));
  EXPECT_TRUE(CheckAll<T>(a, nullptr, run.out, wanted,
                          EigenWhich::kLargestMagnitude, 0.0, TauR<T>(), 0.0,
                          1.0L));
}

TYPED_TEST(Symmetric, LobpcgFindsTheEndsWithAndWithoutPreconditioner) {
  using T = TypeParam;
  const index_t n = std::same_as<T, float> ? 32 : 64;
  const Matrix a = Laplacian(n);
  const Dense<T> op(a);
  std::vector<double> t;
  t.reserve(Z(n));
  for (index_t i = 0; i < n; ++i) {
    t.push_back(std::ldexp(1.0, -1 - static_cast<int>(i % 3)));
  }
  const Matrix tm = Diagonal(t);
  const Dense<T> top(tm);
  for (EigenWhich which :
       {EigenWhich::kSmallestReal, EigenWhich::kLargestReal}) {
    for (bool preconditioned : {false, true}) {
      EigenOptions<T> o;
      o.method = EigenMethod::kLobpcg;
      o.which = which;
      o.count = 3;
      o.relative_tolerance = TauR<T>();
      o.preconditioner = preconditioned ? &top.op : nullptr;
      const Call<T> run = Solve<T>(op.op, o, false);
      ExpectConverged(run, 3);
      const std::vector<Cx> wanted =
          Wanted(Real(LaplacianSpectrum(n, 1.0L)), which, 0.0L, 3);
      EXPECT_TRUE(CheckAll<T>(a, nullptr, run.out, wanted, which, 0.0,
                              TauR<T>(), 0.0, 1.0L));
      EXPECT_LE(Orthogonality<T>(nullptr, run.out), OrthogonalityBound<T>(n));
      EXPECT_EQ(run.report.preconditioner_applications > 0, preconditioned);
    }
  }
}

TYPED_TEST(Symmetric, PowerIterationFindsTheDominantPair) {
  using T = TypeParam;
  const index_t n = std::same_as<T, float> ? 32 : 64;
  for (double dominant : {10.0, -10.0}) {
    std::vector<double> d;
    d.reserve(Z(n));
    for (index_t i = 0; i < n; ++i) {
      d.push_back(static_cast<double>((i % 9) - 4));
    }
    d[5] = dominant;
    d[9] = 6.0;
    const Matrix a = Rotated(d);
    const Dense<T> op(a);
    EigenOptions<T> o;
    o.method = EigenMethod::kPower;
    o.which = EigenWhich::kLargestMagnitude;
    o.relative_tolerance = TauR<T>();
    const Call<T> run = Solve<T>(op.op, o, false);
    ExpectConverged(run, 1);
    EXPECT_TRUE(CheckAll<T>(a, nullptr, run.out, {Cx(dominant, 0.0L)},
                            EigenWhich::kLargestMagnitude, 0.0, TauR<T>(), 0.0,
                            1.0L));
    // The vector is +-Q e_5 (sign fixed), within R / gap of it.
    const std::vector<long double> e = RotatedVector(n, 5);
    long double dot = 0.0L;
    for (index_t i = 0; i < n; ++i) {
      dot += e[Z(i)] * run.out.vector(0)[Z(i)].real();
    }
    EXPECT_NEAR(static_cast<double>(std::fabs(dot)), 1.0, 1e-2);
    EXPECT_GT(run.report.iterations, 0);
  }
}

TYPED_TEST(Symmetric, InverseIterationFindsTheEigenvalueNearestTheShift) {
  using T = TypeParam;
  const index_t n = Order<T>();
  const Matrix a = Laplacian(n);
  const Dense<T> op(a);
  const std::vector<long double> s = LaplacianSpectrum(n, 1.0L);
  const index_t target = n / 6;
  const double sigma = static_cast<double>(
      s[Z(target)] + (0.2L * (s[Z(target + 1)] - s[Z(target)])));
  EigenOptions<T> o;
  o.method = EigenMethod::kInverse;
  o.which = EigenWhich::kNearestShift;
  o.shift = sigma;
  o.relative_tolerance = TauShifted<T>();
  const Call<T> run = Solve<T>(op.op, o, false);
  ExpectConverged(run, 1);
  EXPECT_TRUE(CheckAll<T>(a, nullptr, run.out, {Cx(s[Z(target)], 0.0L)},
                          EigenWhich::kNearestShift, sigma, TauShifted<T>(),
                          0.0, 1.0L));
  EXPECT_GT(run.report.inner_solves, 0);
}

}  // namespace
}  // namespace imce::internal_eigen_test
