// SPDX-License-Identifier: Apache-2.0
// Generalised symmetric problems A x = lambda B x, B symmetric positive
// definite (CTX-K-EIGEN): Lanczos (on B^{-1} A with inner PCG solves, and
// shift and invert), LOBPCG, power and inverse iteration against spectra
// known in closed form: the pencil (6 Laplacian, Mass) with eigenvalues
// 6 (1 - c_k) / (2 + c_k), and the pencil (Q diag(d) Q, Q diag(b) Q) with
// eigenvalues d_i / b_i. For a B-normalised x some eigenvalue lies within
// ||A x - lambda B x||_{B^{-1}} <= R / sqrt(lambda_min(B)) of lambda, the
// accuracy factor of these checks.
#include <gtest/gtest.h>

#include <cmath>
#include <concepts>
#include <vector>

#include "eigen_test_support.h"
#include "imce/foundation/core/types.h"
#include "imce/kernels/algebra/eigen.h"

namespace imce::internal_eigen_test {
namespace {

template <class T>
class Generalised : public ::testing::Test {};
TYPED_TEST_SUITE(Generalised, ScalarTypes);

template <class T>
constexpr index_t Order() {
  return std::same_as<T, float> ? 32 : 64;
}

template <class T>
constexpr double TauR() {
  return std::same_as<T, float> ? 1e-3 : 1e-9;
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

// The pencil (6 Laplacian, Mass) of order n.
struct Pencil {
  Matrix a;
  Matrix b;
  explicit Pencil(index_t n) : a(Laplacian(n, 6.0)), b(Mass(n)) {}
};

TYPED_TEST(Generalised, LanczosOnThePencil) {
  using T = TypeParam;
  const index_t n = Order<T>();
  const Pencil p(n);
  const Dense<T> a(p.a);
  const Dense<T> b(p.b);
  const long double factor = 1.0L / std::sqrt(MassMinimum(n));
  // The small eigenvalues are found to a looser criterion relative to
  // their |lambda|: the inner solves bound the residual they can reach.
  const double loose = std::same_as<T, float> ? 1e-2 : 1e-8;
  struct Case {
    EigenWhich which;
    double sigma;
    index_t count;
    double tau;
  };
  for (const Case& c : {Case{EigenWhich::kLargestReal, 0.0, 3, TauR<T>()},
                        Case{EigenWhich::kSmallestReal, 0.0, 2, loose},
                        Case{EigenWhich::kNearestShift, 0.0, 3, loose},
                        Case{EigenWhich::kNearestShift, 2.0, 2, TauR<T>()}}) {
    SCOPED_TRACE(::testing::Message() << "which " << static_cast<int>(c.which)
                                      << " sigma " << c.sigma);
    EigenOptions<T> o;
    o.method = EigenMethod::kLanczos;
    o.which = c.which;
    o.shift = c.sigma;
    o.count = c.count;
    o.b = &b.op;
    o.relative_tolerance = c.tau;
    const Call<T> run = Solve<T>(a.op, o, false);
    ExpectConverged(run, c.count);
    const std::vector<Cx> wanted =
        Wanted(Real(PencilSpectrum(n)), c.which,
               static_cast<long double>(c.sigma), c.count);
    EXPECT_TRUE(CheckAll<T>(p.a, &p.b, run.out, wanted, c.which, c.sigma, c.tau,
                            0.0, factor));
    EXPECT_LE(Orthogonality<T>(&p.b, run.out), OrthogonalityBound<T>(n));
    EXPECT_GT(run.report.inner_solves, 0);
    EXPECT_GT(run.report.b_applications, 0);
  }
}

TYPED_TEST(Generalised, LobpcgOnThePencil) {
  using T = TypeParam;
  const index_t n = Order<T>();
  const Pencil p(n);
  const Dense<T> a(p.a);
  const Dense<T> b(p.b);
  const long double factor = 1.0L / std::sqrt(MassMinimum(n));
  for (EigenWhich which :
       {EigenWhich::kSmallestReal, EigenWhich::kLargestReal}) {
    EigenOptions<T> o;
    o.method = EigenMethod::kLobpcg;
    o.which = which;
    o.count = 3;
    o.b = &b.op;
    o.relative_tolerance = TauR<T>();
    const Call<T> run = Solve<T>(a.op, o, false);
    ExpectConverged(run, 3);
    const std::vector<Cx> wanted =
        Wanted(Real(PencilSpectrum(n)), which, 0.0L, 3);
    EXPECT_TRUE(CheckAll<T>(p.a, &p.b, run.out, wanted, which, 0.0, TauR<T>(),
                            0.0, factor));
    EXPECT_LE(Orthogonality<T>(&p.b, run.out), OrthogonalityBound<T>(n));
    EXPECT_EQ(run.report.inner_solves, 0);
  }
}

// (Q diag(d) Q, Q diag(b) Q) with b_i in {1, 2, 3, 4} and d_i = b_i v_i:
// eigenvalues v_i, v = 12 and 7 at two places, small integers elsewhere.
struct RotatedPencil {
  Matrix a;
  Matrix b;
  std::vector<long double> spectrum;
  explicit RotatedPencil(index_t n) {
    std::vector<double> d;
    std::vector<double> e;
    for (index_t i = 0; i < n; ++i) {
      const double bi = 1.0 + static_cast<double>(i % 4);
      double v = static_cast<double>((i % 5) - 2);
      if (i == 6) {
        v = 12.0;
      } else if (i == 11) {
        v = 7.0;
      }
      e.push_back(bi);
      d.push_back(bi * v);
      spectrum.push_back(v);
    }
    a = Rotated(d);
    b = Rotated(e);
  }
};

TYPED_TEST(Generalised, PowerAndInverseIterationOnARotatedPencil) {
  using T = TypeParam;
  const index_t n = Order<T>();
  const RotatedPencil p(n);
  const Dense<T> a(p.a);
  const Dense<T> b(p.b);
  {
    EigenOptions<T> o;
    o.method = EigenMethod::kPower;
    o.which = EigenWhich::kLargestMagnitude;
    o.b = &b.op;
    o.relative_tolerance = TauR<T>();
    const Call<T> run = Solve<T>(a.op, o, false);
    ExpectConverged(run, 1);
    EXPECT_TRUE(CheckAll<T>(p.a, &p.b, run.out, {Cx(12.0L, 0.0L)},
                            EigenWhich::kLargestMagnitude, 0.0, TauR<T>(), 0.0,
                            1.0L));
    EXPECT_GT(run.report.inner_solves, 0);
  }
  {
    EigenOptions<T> o;
    o.method = EigenMethod::kInverse;
    o.which = EigenWhich::kNearestShift;
    o.shift = 6.25;
    o.b = &b.op;
    o.relative_tolerance = TauR<T>();
    const Call<T> run = Solve<T>(a.op, o, false);
    ExpectConverged(run, 1);
    EXPECT_TRUE(CheckAll<T>(p.a, &p.b, run.out, {Cx(7.0L, 0.0L)},
                            EigenWhich::kNearestShift, 6.25, TauR<T>(), 0.0,
                            1.0L));
  }
}

TYPED_TEST(Generalised, InverseIterationOnThePencil) {
  using T = TypeParam;
  const index_t n = Order<T>();
  const Pencil p(n);
  const Dense<T> a(p.a);
  const Dense<T> b(p.b);
  const std::vector<long double> s = PencilSpectrum(n);
  const index_t target = n / 4;
  const double sigma = static_cast<double>(
      s[Z(target)] + (0.25L * (s[Z(target + 1)] - s[Z(target)])));
  EigenOptions<T> o;
  o.method = EigenMethod::kInverse;
  o.which = EigenWhich::kNearestShift;
  o.shift = sigma;
  o.b = &b.op;
  o.relative_tolerance = TauR<T>();
  const Call<T> run = Solve<T>(a.op, o, false);
  ExpectConverged(run, 1);
  EXPECT_TRUE(CheckAll<T>(p.a, &p.b, run.out, {Cx(s[Z(target)], 0.0L)},
                          EigenWhich::kNearestShift, sigma, TauR<T>(), 0.0,
                          1.0L / std::sqrt(MassMinimum(n))));
}

}  // namespace
}  // namespace imce::internal_eigen_test
