// SPDX-License-Identifier: Apache-2.0
// SolveNewtonKrylov on F(u) = A u + u^3 - b (A = tridiag(-1, 4, -1),
// n = 64) whose root u* is exact by construction: analytic and
// finite-difference products both reach u* within the bound that
// monotonicity gives; the difference product against the analytic one;
// left and right preconditioning (applied, counted, fewer Krylov
// iterations than none on badly scaled rows); the forcing terms (the
// linear residual of every step within eta_k ||F_k||, eta_k recomputed
// from the recorded norms, and Eisenstat-Walker's formula derived by
// hand); the line search where full steps diverge; every outcome by name
// with what x holds; and results at the scales 2^-100 and 2^100 equal to
// those scales times the result at scale 1, bit for bit.
#include "imce/kernels/algebra/newton_krylov.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas1.h"
#include "imce/foundation/linalg/blas_options.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/algebra/matrix_operators.h"
#include "imce/kernels/algebra/nonlinear.h"
#include "imce/kernels/algebra/work.h"
#include "nonlinear_test_support.h"

namespace imce {
namespace {

using nonlinear_test::MakeVector;
using nonlinear_test::SameBits;
using nonlinear_test::Values;

constexpr index_t kN = 64;

// u*_i = ((i mod 5) - 2) / 4: its cubes and A u* are exact in double, so b
// is exact and u* is the root of F. F is strongly monotone,
// (F(u) - F(v))^T (u - v) >= lambda_min(A) |u - v|^2 with
// lambda_min(A) >= 4 - 2 = 2, so |u - u*|_2 <= |F(u)|_2 / 2.
double Exact(index_t i) { return static_cast<double>((i % 5) - 2) / 4.0; }

std::vector<double> ExactRoot() {
  std::vector<double> u;
  u.reserve(static_cast<std::size_t>(kN));
  for (index_t i = 0; i < kN; ++i) {
    u.push_back(Exact(i));
  }
  return u;
}

double ApplyA(const VectorView& u, index_t i) {
  double sum = 4.0 * u(i);
  if (i > 0) {
    sum -= u(i - 1);
  }
  if (i + 1 < u.size()) {
    sum -= u(i + 1);
  }
  return sum;
}

// D F with row weights d_i (1 for the plain problem), at scale s:
// F_s(x) = D (A (x / s) + (x / s)^3 - b), root s u*.
struct Problem {
  std::vector<double> b;
  std::vector<double> d;
  double s = 1.0;
  explicit Problem(bool weighted = false, double scale = 1.0) : s(scale) {
    const std::vector<double> u = ExactRoot();
    b.reserve(static_cast<std::size_t>(kN));
    d.reserve(static_cast<std::size_t>(kN));
    for (index_t i = 0; i < kN; ++i) {
      const auto k = static_cast<std::size_t>(i);
      const double e = Exact(i);
      // (A u*)_i = 4 u*_i - u*_{i-1} - u*_{i+1}, exact in double.
      double au = 4.0 * u[k];
      if (i > 0) {
        au -= u[k - 1];
      }
      if (i + 1 < kN) {
        au -= u[k + 1];
      }
      b.push_back(au + (e * e * e));
      d.push_back(weighted ? std::ldexp(1.0, static_cast<int>(i % 9) * 2)
                           : 1.0);
    }
  }
  Status operator()(const VectorView& x, const VectorView& f) const {
    // The solvers pass n = kN host vectors; the check also tells the static
    // analyzer that the views hold memory.
    if (x.data() == nullptr || f.data() == nullptr) {
      return Status(ErrorCode::kInvalidArgument, "empty vector");
    }
    for (index_t i = 0; i < kN; ++i) {
      const auto k = static_cast<std::size_t>(i);
      double sum = 4.0 * (x(i) / s);
      if (i > 0) {
        sum -= x(i - 1) / s;
      }
      if (i + 1 < kN) {
        sum -= x(i + 1) / s;
      }
      const double y = x(i) / s;
      f(i) = d[k] * (sum + (y * y * y) - b[k]);
    }
    return Status::Ok();
  }
};

// The analytic product J v = D (A v + 3 u^2 v) at scale 1.
struct Product {
  const Problem* p;
  Status operator()(const VectorView& x, const VectorView& v,
                    const VectorView& jv) const {
    for (index_t i = 0; i < kN; ++i) {
      jv(i) = p->d[static_cast<std::size_t>(i)] *
              (ApplyA(v, i) + (3.0 * x(i) * x(i) * v(i)));
    }
    return Status::Ok();
  }
};

// The analytic product, counting its applications.
struct CountingProduct {
  Product product;
  std::int64_t* applications;
  Status operator()(const VectorView& x, const VectorView& v,
                    const VectorView& jv) const {
    ++*applications;
    return product(x, v, jv);
  }
};

// |x / s - u*|_2, summed in long double; infinity when an element of x is
// not finite, so that no bound accepts it.
double Error2(const VectorView& x, double s = 1.0) {
  long double sum = 0.0L;
  for (index_t i = 0; i < x.size(); ++i) {
    if (!std::isfinite(x(i))) {
      return std::numeric_limits<double>::infinity();
    }
    const long double e =
        static_cast<long double>(x(i) / s) - static_cast<long double>(Exact(i));
    sum += e * e;
  }
  return static_cast<double>(std::sqrt(sum));
}

NewtonKrylovOptions Defaults() {
  NewtonKrylovOptions options;
  options.criteria.max_iterations = 100;
  return options;
}

TEST(SolveNewtonKrylov, AnalyticAndDifferenceProductsReachTheExactRoot) {
  const Problem problem;
  for (const bool analytic : {true, false}) {
    for (const NewtonKrylovGlobalization g :
         {NewtonKrylovGlobalization::kNone,
          NewtonKrylovGlobalization::kLineSearch}) {
      nonlinear_test::HostVector x = MakeVector(std::vector<double>(kN, 0.0));
      NonlinearReport report;
      AlgebraWork work;
      NewtonKrylovOptions options = Defaults();
      options.globalization = g;
      std::int64_t products = 0;
      const Status status =
          analytic ? SolveNewtonKrylov(
                         problem, CountingProduct{Product{&problem}, &products},
                         x.view(), options, report, work)
                   : SolveNewtonKrylov(problem, FiniteDifferenceProduct{},
                                       x.view(), options, report, work);
      ASSERT_TRUE(status.ok()) << status.message();
      EXPECT_EQ(report.outcome, NonlinearOutcome::kConvergedResidual);
      // |F|_inf <= 1e-12, so |F|_2 <= 8e-12 and |u - u*|_2 <= 4e-12.
      EXPECT_LE(report.residual_norm, 1e-12);
      EXPECT_LE(Error2(x.view()), 4e-12);
      EXPECT_GE(report.linear_iterations, report.iterations);
      // Every residual evaluation is counted, those of the products too:
      // with the analytic product, one per iterate and per trial point.
      // One Krylov solve per step; the reported Jacobian products are
      // those the product function observed (each difference product of a
      // non-zero vector costs one evaluation).
      EXPECT_EQ(report.linear_solves, report.iterations);
      EXPECT_GE(report.jacobian_products, report.linear_iterations);
      EXPECT_EQ(report.preconditioner_applications, 0);
      if (analytic) {
        EXPECT_EQ(report.residual_evaluations,
                  1 + report.iterations + report.rejected_steps);
        EXPECT_EQ(report.jacobian_products, products);
      } else {
        EXPECT_GT(report.residual_evaluations,
                  1 + report.iterations + report.rejected_steps);
        EXPECT_LE(report.residual_evaluations, 1 + report.iterations +
                                                   report.rejected_steps +
                                                   report.jacobian_products);
      }
      EXPECT_EQ(work.residual_evaluations, report.residual_evaluations);
      EXPECT_EQ(work.newton_iterations, report.iterations);
      EXPECT_EQ(work.linear_solves, 0);
      EXPECT_EQ(work.jacobian_evaluations, 0);
      EXPECT_EQ(work.nonlinear_solves, 1);
      EXPECT_EQ(work.failed_nonlinear_solves, 0);
    }
  }
}

TEST(SolveNewtonKrylov, TheDifferenceProductMatchesTheAnalyticOne) {
  // At x = u* + 0.1 and v_i = 1 + (i mod 3): the forward difference of
  // this cubic F differs from J v by h 3 x v^2 + h^2 v^3 with
  // h = 2^-26 |x|_2 / |v|_2 (about 3e-9 here), plus the rounding of F
  // (a few u |F|) divided by h: below 1e-6 in every element.
  const Problem problem;
  std::vector<double> x0 = ExactRoot();
  for (double& e : x0) {
    e += 0.1;
  }
  nonlinear_test::HostVector x = MakeVector(x0);
  nonlinear_test::HostVector f = MakeVector(std::vector<double>(kN, 0.0));
  ASSERT_TRUE(problem(x.view(), f.view()).ok());
  internal_nonlinear::KrylovScratch scratch;
  for (Array<double, 1>* a : {&scratch.v, &scratch.trial, &scratch.f_shift}) {
    *a = std::move(internal_nonlinear::HostVector(kN)).value();
  }
  NonlinearReport report;
  AlgebraWork work;
  Status failure;
  Problem residual = problem;
  FiniteDifferenceProduct tag;
  const VectorView xv = x.view();
  const VectorView fv = f.view();
  const internal_nonlinear::ProductFunction<Problem, FiniteDifferenceProduct>
      function{&residual, &tag,    &xv,   &fv,     &scratch,
               0.0,       &report, &work, &failure};
  std::vector<double> v0;
  v0.reserve(static_cast<std::size_t>(kN));
  for (index_t i = 0; i < kN; ++i) {
    v0.push_back(1.0 + static_cast<double>(i % 3));
  }
  nonlinear_test::HostVector v = MakeVector(v0);
  nonlinear_test::HostVector out = MakeVector(std::vector<double>(kN, 0.0));
  nonlinear_test::HostVector exact = MakeVector(std::vector<double>(kN, 0.0));
  ASSERT_TRUE(function(Transpose::kNo, v.view(), out.view()).ok());
  ASSERT_TRUE(Product{&problem}(x.view(), v.view(), exact.view()).ok());
  for (index_t i = 0; i < kN; ++i) {
    EXPECT_NEAR(out.view()(i), exact.view()(i), 1e-6) << i;
  }
  EXPECT_EQ(report.residual_evaluations, 1);
  EXPECT_EQ(work.residual_evaluations, 1);
  // J 0 = 0 without an evaluation; a transposed product is unavailable.
  nonlinear_test::HostVector zero = MakeVector(std::vector<double>(kN, 0.0));
  ASSERT_TRUE(function(Transpose::kNo, zero.view(), out.view()).ok());
  EXPECT_EQ(nonlinear_test::RelativeError(Values(out.view()),
                                          std::vector<double>(kN, 0.0)),
            0.0);
  EXPECT_EQ(report.residual_evaluations, 1);
  EXPECT_EQ(function(Transpose::kTranspose, v.view(), out.view()).code(),
            ErrorCode::kUnavailable);
}

// A diagonal preconditioner z_i = r_i / (4 d_i) that counts its
// applications.
struct Jacobi {
  const Problem* p;
  std::int64_t* applications;
  Status operator()(Transpose /*op*/, const ReadOnlyArrayView<double, 1>& r,
                    const ArrayView<double, 1>& z) const noexcept {
    ++*applications;
    for (index_t i = 0; i < kN; ++i) {
      z(i) = r(i) / (4.0 * p->d[static_cast<std::size_t>(i)]);
    }
    return Status::Ok();
  }
};

TEST(SolveNewtonKrylov, PreconditionersAreAppliedAndHelp) {
  // Rows weighted by 4^(i mod 9) (up to 65536): GMRES(10) without a
  // preconditioner needs more Krylov iterations in all than with the
  // diagonal one on either side.
  const Problem problem(/*weighted=*/true);
  std::int64_t plain_iterations = 0;
  for (int side = 0; side < 3; ++side) {
    std::int64_t applications = 0;
    Result<CallbackOperator<double, Jacobi, NoDiagonal>> m =
        MakeCallbackOperator<double>(kN, kN, MemorySpace::kHost,
                                     Jacobi{&problem, &applications});
    ASSERT_TRUE(m.ok());
    nonlinear_test::HostVector x = MakeVector(std::vector<double>(kN, 0.0));
    NonlinearReport report;
    AlgebraWork work;
    NewtonKrylovOptions options = Defaults();
    options.restart = 10;
    // An absolute 1e-12 lies below the rounding of the weighted rows.
    options.criteria.absolute_tolerance = 0.0;
    options.criteria.relative_tolerance = 1e-10;
    options.left = side == 1 ? &*m : nullptr;
    options.right = side == 2 ? &*m : nullptr;
    const Status status = SolveNewtonKrylov(problem, Product{&problem},
                                            x.view(), options, report, work);
    ASSERT_TRUE(status.ok())
        << "side " << side << ": " << status.message() << ", outcome "
        << static_cast<int>(report.outcome) << ", iterations "
        << report.iterations << ", linear " << report.linear_iterations;
    // |D F|_inf <= theta with d_i >= 1: |F|_2 <= 8 theta, and
    // |u - u*|_2 <= 4 theta.
    EXPECT_LE(Error2(x.view()), 4.0 * report.threshold);
    EXPECT_LE(report.threshold, 1e-10 * 65536.0 * 7.0);
    // The reported preconditioner applications are those the
    // preconditioner observed.
    EXPECT_EQ(report.preconditioner_applications, applications);
    EXPECT_EQ(report.linear_solves, report.iterations);
    if (side == 0) {
      plain_iterations = report.linear_iterations;
      EXPECT_EQ(applications, 0);
    } else {
      EXPECT_GT(applications, 0);
      EXPECT_LT(report.linear_iterations, plain_iterations) << side;
    }
  }
}

// The linear residual of each step, |F_k + J_k s_k|_2 with s_k = x_{k+1} -
// x_k, evaluated by the test in long double with the analytic J, against
// eta_k |F_k|_2 (full steps, so s_k is the Krylov step up to the rounding
// of x_{k+1}, at most u |x_{k+1}| per element).
std::vector<double> LinearResiduals(const std::vector<std::vector<double>>& xs,
                                    const Problem& problem,
                                    std::vector<double>* f_norms) {
  std::vector<double> residuals;
  for (std::size_t k = 0; k + 1 < xs.size(); ++k) {
    nonlinear_test::HostVector x = MakeVector(xs[k]);
    nonlinear_test::HostVector f = MakeVector(std::vector<double>(kN, 0.0));
    EXPECT_TRUE(problem(x.view(), f.view()).ok());
    long double r2 = 0.0L;
    long double f2 = 0.0L;
    for (index_t i = 0; i < kN; ++i) {
      const auto k_i = static_cast<std::size_t>(i);
      const long double s_i = static_cast<long double>(xs[k + 1][k_i]) -
                              static_cast<long double>(xs[k][k_i]);
      long double a_s = 4.0L * s_i;
      if (i > 0) {
        a_s -= static_cast<long double>(xs[k + 1][k_i - 1]) - xs[k][k_i - 1];
      }
      if (i + 1 < kN) {
        a_s -= static_cast<long double>(xs[k + 1][k_i + 1]) - xs[k][k_i + 1];
      }
      const long double xi = xs[k][k_i];
      const long double r = f.view()(i) + a_s + (3.0L * xi * xi * s_i);
      r2 += r * r;
      f2 += static_cast<long double>(f.view()(i)) * f.view()(i);
    }
    residuals.push_back(static_cast<double>(std::sqrt(r2)));
    f_norms->push_back(static_cast<double>(std::sqrt(f2)));
  }
  return residuals;
}

TEST(SolveNewtonKrylov, EveryStepMeetsItsForcingTerm) {
  const Problem problem;
  for (const ForcingTerm forcing :
       {ForcingTerm::kConstant, ForcingTerm::kEisenstatWalker}) {
    std::vector<std::vector<double>> xs;
    const auto recording = [&](const VectorView& x, const VectorView& f) {
      xs.push_back(Values(x));
      return problem(x, f);
    };
    nonlinear_test::HostVector x = MakeVector(std::vector<double>(kN, 1.0));
    NonlinearReport report;
    AlgebraWork work;
    NewtonKrylovOptions options = Defaults();
    options.globalization = NewtonKrylovGlobalization::kNone;
    options.forcing = forcing;
    options.initial_forcing = 0.1;
    ASSERT_TRUE(SolveNewtonKrylov(recording, Product{&problem}, x.view(),
                                  options, report, work)
                    .ok());
    // With the analytic product the residual is evaluated once per
    // iterate, so xs holds x_0, x_1, ...
    ASSERT_EQ(static_cast<std::int64_t>(xs.size()), report.iterations + 1);
    std::vector<double> f_norms;
    const std::vector<double> residuals =
        LinearResiduals(xs, problem, &f_norms);
    double eta = 0.1;
    for (std::size_t k = 0; k < residuals.size(); ++k) {
      if (forcing == ForcingTerm::kEisenstatWalker && k > 0) {
        // eta_k = 0.9 (|F_k| / |F_{k-1}|)^2, at least 0.9 eta_{k-1}^2
        // when that exceeds 0.1, in [2^-52, 0.9].
        const double ratio = f_norms[k] / f_norms[k - 1];
        double next = 0.9 * ratio * ratio;
        if (0.9 * eta * eta > 0.1) {
          next = std::max(next, 0.9 * eta * eta);
        }
        eta = std::clamp(next, 0x1p-52, 0.9);
      }
      // Slack, at every step: the rounding of the iterates (u |x_{k+1}| per
      // element, times |J| <= 6 + 3 |x|^2: below 1e-14 in the 2-norm) and
      // of the Krylov solver's own residual and norms (relative, below
      // 1e-6).
      EXPECT_LE(residuals[k], (eta * f_norms[k] * (1.0 + 1e-6)) + 1e-12)
          << "step " << k << ", eta " << eta;
    }
  }
}

TEST(NewtonKrylovInternals, EisenstatWalkerTermsDerivedByHand) {
  // 0.9 * 0.1^2 = 0.009; the safeguard 0.9 * 0.5^2 = 0.225 > 0.1 wins.
  EXPECT_NEAR(internal_nonlinear::NextForcing(0.5, 0.1, 0.9), 0.225, 1e-16);
  // 0.9 * 0.3^2 = 0.081 <= 0.1: no safeguard.
  EXPECT_NEAR(internal_nonlinear::NextForcing(0.3, 0.1, 0.9), 0.009, 1e-17);
  // 0.9 * 1^2 = 0.9, limited by eta_max.
  EXPECT_EQ(internal_nonlinear::NextForcing(0.3, 1.0, 0.9), 0.9);
  EXPECT_EQ(internal_nonlinear::NextForcing(0.3, 1.0, 0.5), 0.5);
  // 0.9e-20 is raised to 2^-52.
  EXPECT_EQ(internal_nonlinear::NextForcing(0.001, 1e-10, 0.9), 0x1p-52);
}

// eta_0 = eta_max = 2^-52, the smallest accepted: every term is 2^-52 and
// the solve takes many steps. F(x) = x^2 from 1 (J = 2x): each Newton step
// halves x, so |F| <= 1e-12 first at x = 2^-20, after 20 steps; GMRES on
// the 1 by 1 system solves it exactly in one iteration.
TEST(SolveNewtonKrylov, TheForcingTermsMayBeAtTheirLowerBound) {
  for (const ForcingTerm forcing :
       {ForcingTerm::kConstant, ForcingTerm::kEisenstatWalker}) {
    nonlinear_test::HostVector x = MakeVector({1.0});
    NonlinearReport report;
    AlgebraWork work;
    NewtonKrylovOptions options = Defaults();
    options.forcing = forcing;
    options.initial_forcing = 0x1p-52;
    options.max_forcing = 0x1p-52;
    std::vector<double> points;
    const Status status = SolveNewtonKrylov(
        [&points](const VectorView& v, const VectorView& f) {
          points.push_back(v(0));
          f(0) = v(0) * v(0);
          return Status::Ok();
        },
        [](const VectorView& v, const VectorView& d, const VectorView& jd) {
          jd(0) = 2.0 * v(0) * d(0);
          return Status::Ok();
        },
        x.view(), options, report, work);
    ASSERT_TRUE(status.ok()) << status.message();
    EXPECT_EQ(report.outcome, NonlinearOutcome::kConvergedResidual);
    EXPECT_EQ(report.iterations, 20);
    EXPECT_EQ(x.view()(0), 0x1p-20);
    EXPECT_EQ(report.linear_solves, 20);
    // The residual is evaluated at x_0, ..., x_20 only (each full step
    // accepted): x_k = 2^-k exactly.
    ASSERT_EQ(points.size(), 21U);
    for (std::size_t k = 0; k < points.size(); ++k) {
      EXPECT_EQ(points[k], std::ldexp(1.0, -static_cast<int>(k))) << k;
    }
  }
}

TEST(SolveNewtonKrylov, TheEisenstatWalkerTermsSaveKrylovIterations) {
  // Against a constant eta = 1e-10 (oversolving): fewer Krylov iterations
  // in all, the same root.
  const Problem problem;
  std::int64_t iterations[2] = {0, 0};
  for (int i = 0; i < 2; ++i) {
    nonlinear_test::HostVector x = MakeVector(std::vector<double>(kN, 1.0));
    NonlinearReport report;
    AlgebraWork work;
    NewtonKrylovOptions options = Defaults();
    options.forcing =
        i == 0 ? ForcingTerm::kConstant : ForcingTerm::kEisenstatWalker;
    options.initial_forcing = i == 0 ? 1e-10 : 0.5;
    ASSERT_TRUE(SolveNewtonKrylov(problem, Product{&problem}, x.view(), options,
                                  report, work)
                    .ok());
    EXPECT_LE(Error2(x.view()), 4e-12);
    iterations[i] = report.linear_iterations;
  }
  EXPECT_LT(iterations[1], iterations[0]);
}

// F_i = atan(x_i): full Newton-Krylov steps diverge from (2, -2, 3, 1.5)
// (the scalar case of nonlinear_newton_test.cc); the line search converges
// to 0.
TEST(SolveNewtonKrylov, ALineSearchConvergesWhereFullStepsDiverge) {
  const auto residual = [](const VectorView& x, const VectorView& f) {
    for (index_t i = 0; i < x.size(); ++i) {
      f(i) = std::atan(x(i));
    }
    return Status::Ok();
  };
  const auto product = [](const VectorView& x, const VectorView& v,
                          const VectorView& jv) {
    for (index_t i = 0; i < x.size(); ++i) {
      jv(i) = v(i) / (1.0 + (x(i) * x(i)));
    }
    return Status::Ok();
  };
  for (const NewtonKrylovGlobalization g :
       {NewtonKrylovGlobalization::kNone,
        NewtonKrylovGlobalization::kLineSearch}) {
    nonlinear_test::HostVector x = MakeVector({2.0, -2.0, 3.0, 1.5});
    NonlinearReport report;
    AlgebraWork work;
    NewtonKrylovOptions options = Defaults();
    options.globalization = g;
    options.forcing = ForcingTerm::kConstant;
    options.initial_forcing = 1e-12;
    const Status status =
        SolveNewtonKrylov(residual, product, x.view(), options, report, work);
    if (g == NewtonKrylovGlobalization::kNone) {
      EXPECT_EQ(status.code(), ErrorCode::kNumerical);
    } else {
      ASSERT_TRUE(status.ok()) << status.message();
      for (index_t i = 0; i < 4; ++i) {
        EXPECT_LE(std::fabs(x.view()(i)), 1e-12 * (1.0 + 1e-15));
      }
      EXPECT_GE(report.rejected_steps, 1);
    }
  }
}

TEST(SolveNewtonKrylov, AnInexactLinearSolveStillGivesAStep) {
  // One Krylov iteration per step never meets eta, but each GMRES(1) step
  // reduces the linear residual (J is positive definite), so the steps are
  // used.
  const Problem problem;
  nonlinear_test::HostVector x = MakeVector(std::vector<double>(kN, 0.0));
  NonlinearReport report;
  AlgebraWork work;
  NewtonKrylovOptions options = Defaults();
  options.max_linear_iterations = 1;
  options.criteria.max_iterations = 2000;
  ASSERT_TRUE(SolveNewtonKrylov(problem, Product{&problem}, x.view(), options,
                                report, work)
                  .ok());
  EXPECT_GE(report.inexact_linear_solves, 1);
  EXPECT_EQ(report.linear_iterations, report.iterations);
  EXPECT_LE(Error2(x.view()), 4e-12);
}

TEST(SolveNewtonKrylov, EveryFailureByName) {
  const Problem problem;
  {
    // Iteration limit: two steps, x = x_2.
    nonlinear_test::HostVector x = MakeVector(std::vector<double>(kN, 0.0));
    NonlinearReport report;
    AlgebraWork work;
    NewtonKrylovOptions options = Defaults();
    options.criteria.max_iterations = 2;
    std::vector<std::vector<double>> xs;
    EXPECT_EQ(SolveNewtonKrylov(
                  [&](const VectorView& v, const VectorView& f) {
                    xs.push_back(Values(v));
                    return problem(v, f);
                  },
                  Product{&problem}, x.view(), options, report, work)
                  .code(),
              ErrorCode::kNumerical);
    EXPECT_EQ(report.outcome, NonlinearOutcome::kIterationLimit);
    EXPECT_EQ(report.iterations, 2);
    EXPECT_TRUE(SameBits(Values(x.view()), xs.back()));
    EXPECT_EQ(work.failed_nonlinear_solves, 1);
  }
  const auto one = [](const VectorView&, const VectorView& f) {
    f(0) = 1.0;
    return Status::Ok();
  };
  for (const NewtonKrylovGlobalization g :
       {NewtonKrylovGlobalization::kNone,
        NewtonKrylovGlobalization::kLineSearch}) {
    // Stagnation: F = 1 with the product 2^100 v; the step -2^-100 leaves
    // x = 1 unchanged.
    nonlinear_test::HostVector x = MakeVector({1.0});
    NonlinearReport report;
    AlgebraWork work;
    NewtonKrylovOptions options = Defaults();
    options.globalization = g;
    EXPECT_EQ(
        SolveNewtonKrylov(
            one,
            [](const VectorView&, const VectorView& v, const VectorView& jv) {
              jv(0) = 0x1p100 * v(0);
              return Status::Ok();
            },
            x.view(), options, report, work)
            .code(),
        ErrorCode::kNumerical);
    EXPECT_EQ(report.outcome, NonlinearOutcome::kStagnation);
    EXPECT_EQ(x.view()(0), 1.0);
  }
  {
    // Line-search failure: F = x - 1 from 3 with the product -v; every
    // trial moves away from the root (max_rejections 2: three rejections).
    nonlinear_test::HostVector x = MakeVector({3.0});
    NonlinearReport report;
    AlgebraWork work;
    NewtonKrylovOptions options = Defaults();
    options.max_rejections = 2;
    EXPECT_EQ(
        SolveNewtonKrylov(
            [](const VectorView& v, const VectorView& f) {
              f(0) = v(0) - 1.0;
              return Status::Ok();
            },
            [](const VectorView&, const VectorView& v, const VectorView& jv) {
              jv(0) = -v(0);
              return Status::Ok();
            },
            x.view(), options, report, work)
            .code(),
        ErrorCode::kNumerical);
    EXPECT_EQ(report.outcome, NonlinearOutcome::kLineSearchFailure);
    EXPECT_EQ(report.rejected_steps, 3);
    EXPECT_EQ(x.view()(0), 3.0);
  }
  {
    // Linear-solve failure: a product that writes NaN breaks the Krylov
    // solve down.
    nonlinear_test::HostVector x = MakeVector({3.0});
    NonlinearReport report;
    AlgebraWork work;
    EXPECT_EQ(
        SolveNewtonKrylov(
            one,
            [](const VectorView&, const VectorView&, const VectorView& jv) {
              jv(0) = std::numeric_limits<double>::quiet_NaN();
              return Status::Ok();
            },
            x.view(), Defaults(), report, work)
            .code(),
        ErrorCode::kNumerical);
    EXPECT_EQ(report.outcome, NonlinearOutcome::kLinearSolveFailure);
    EXPECT_EQ(x.view()(0), 3.0);
  }
  {
    // Not finite: F = x - 1 below 10 and NaN from 10 on, product v / 11,
    // so the full step from 0 goes to 11.
    nonlinear_test::HostVector x = MakeVector({0.0});
    NonlinearReport report;
    AlgebraWork work;
    NewtonKrylovOptions options = Defaults();
    options.globalization = NewtonKrylovGlobalization::kNone;
    EXPECT_EQ(
        SolveNewtonKrylov(
            [](const VectorView& v, const VectorView& f) {
              f(0) = v(0) < 10.0 ? v(0) - 1.0
                                 : std::numeric_limits<double>::quiet_NaN();
              return Status::Ok();
            },
            [](const VectorView&, const VectorView& v, const VectorView& jv) {
              jv(0) = v(0) / 11.0;
              return Status::Ok();
            },
            x.view(), options, report, work)
            .code(),
        ErrorCode::kNumerical);
    EXPECT_EQ(report.outcome, NonlinearOutcome::kNotFinite);
    EXPECT_EQ(x.view()(0), 0.0);
    EXPECT_EQ(report.residual_norm, 1.0);
  }
  {
    // A failing product, at the first iterate after x_0 = 0: its Status,
    // and x the last accepted iterate x_1; every product counted, the
    // failed one included, and two Krylov solves started.
    std::vector<std::vector<double>> xs;
    std::int64_t products = 0;
    nonlinear_test::HostVector x = MakeVector(std::vector<double>(kN, 0.0));
    NonlinearReport report;
    AlgebraWork work;
    const Status status = SolveNewtonKrylov(
        [&](const VectorView& v, const VectorView& f) {
          xs.push_back(Values(v));
          return problem(v, f);
        },
        [&](const VectorView& v, const VectorView& in, const VectorView& jv) {
          ++products;
          if (!SameBits(Values(v), std::vector<double>(kN, 0.0))) {
            return Status(ErrorCode::kProvider, "product failed");
          }
          return Product{&problem}(v, in, jv);
        },
        x.view(), Defaults(), report, work);
    EXPECT_EQ(status.code(), ErrorCode::kProvider);
    EXPECT_EQ(status.message(), "product failed");
    EXPECT_EQ(report.outcome, NonlinearOutcome::kCallbackFailure);
    EXPECT_EQ(report.iterations, 1);
    EXPECT_EQ(report.jacobian_products, products);
    EXPECT_GE(products, 2);
    EXPECT_EQ(report.linear_solves, 2);
    ASSERT_GE(xs.size(), 2U);
    EXPECT_TRUE(SameBits(Values(x.view()), xs.back()));
    EXPECT_FALSE(SameBits(xs.back(), std::vector<double>(kN, 0.0)));
  }
  {
    // A failing residual inside a difference product.
    int calls = 0;
    nonlinear_test::HostVector x = MakeVector(std::vector<double>(kN, 0.0));
    NonlinearReport report;
    AlgebraWork work;
    EXPECT_EQ(SolveNewtonKrylov(
                  [&](const VectorView& v, const VectorView& f) {
                    if (++calls == 2) {
                      return Status(ErrorCode::kProvider, "difference failed");
                    }
                    return problem(v, f);
                  },
                  FiniteDifferenceProduct{}, x.view(), Defaults(), report, work)
                  .code(),
              ErrorCode::kProvider);
    EXPECT_EQ(report.outcome, NonlinearOutcome::kCallbackFailure);
    EXPECT_TRUE(SameBits(Values(x.view()), std::vector<double>(kN, 0.0)));
  }
  // A failing preconditioner on either side, at its first application,
  // with a numerical or another code: its Status unchanged,
  // kCallbackFailure, x = x_0 and one Krylov solve started.
  for (const ErrorCode code :
       {ErrorCode::kNumerical, ErrorCode::kConfiguration}) {
    for (const bool left : {true, false}) {
      std::int64_t applications = 0;
      std::int64_t products = 0;
      const auto failing = [code, &applications](
                               Transpose /*op*/,
                               const ReadOnlyArrayView<double, 1>& /*r*/,
                               const ArrayView<double, 1>& /*z*/) noexcept {
        ++applications;
        return Status(code, "preconditioner failed");
      };
      auto m =
          MakeCallbackOperator<double>(kN, kN, MemorySpace::kHost, failing);
      ASSERT_TRUE(m.ok());
      nonlinear_test::HostVector x = MakeVector(std::vector<double>(kN, 0.0));
      NonlinearReport report;
      AlgebraWork work;
      NewtonKrylovOptions options = Defaults();
      (left ? options.left : options.right) = &*m;
      const Status status = SolveNewtonKrylov(
          problem, CountingProduct{Product{&problem}, &products}, x.view(),
          options, report, work);
      EXPECT_EQ(status.code(), code);
      EXPECT_EQ(status.message(), "preconditioner failed");
      EXPECT_EQ(report.outcome, NonlinearOutcome::kCallbackFailure);
      EXPECT_EQ(applications, 1);
      // The failed application is counted, and so is every product.
      EXPECT_EQ(report.preconditioner_applications, applications);
      EXPECT_EQ(report.jacobian_products, products);
      EXPECT_EQ(report.linear_solves, 1);
      EXPECT_EQ(report.iterations, 0);
      EXPECT_TRUE(SameBits(Values(x.view()), std::vector<double>(kN, 0.0)));
      EXPECT_EQ(work.failed_nonlinear_solves, 1);
    }
  }
}

// With the difference product (h scales with |x|) and the relative
// criterion every operation scales by the power of two s exactly, so the
// result at s = 2^-100 and 2^100 (Krylov's unscaled inner products of
// vectors of size s^-1 stay in range there) is s times that at s = 1, bit
// for bit, with the same counts.
TEST(SolveNewtonKrylov, ResultsScaleExactlyWithTheUnknown) {
  for (const NewtonKrylovGlobalization g :
       {NewtonKrylovGlobalization::kNone,
        NewtonKrylovGlobalization::kLineSearch}) {
    std::vector<double> unit;
    NonlinearReport unit_report;
    for (const double s : {1.0, 0x1p-100, 0x1p100}) {
      const Problem problem(false, s);
      nonlinear_test::HostVector x = MakeVector(std::vector<double>(kN, s));
      NonlinearReport report;
      AlgebraWork work;
      NewtonKrylovOptions options = Defaults();
      options.globalization = g;
      options.criteria.absolute_tolerance = 0.0;
      options.criteria.relative_tolerance = 1e-13;
      ASSERT_TRUE(SolveNewtonKrylov(problem, FiniteDifferenceProduct{},
                                    x.view(), options, report, work)
                      .ok());
      std::vector<double> scaled = Values(x.view());
      for (double& e : scaled) {
        e /= s;
      }
      if (s == 1.0) {
        unit = scaled;
        unit_report = report;
      } else {
        EXPECT_TRUE(SameBits(scaled, unit));
        EXPECT_EQ(report.outcome, unit_report.outcome);
        EXPECT_EQ(report.iterations, unit_report.iterations);
        EXPECT_EQ(report.linear_iterations, unit_report.linear_iterations);
        EXPECT_EQ(report.residual_evaluations,
                  unit_report.residual_evaluations);
        EXPECT_TRUE(SameBits(report.residual_norm, unit_report.residual_norm));
      }
    }
    // |F(x_0)|_inf = |A 1 + 1 - b|_inf <= 4 + 2.625 (|b_i| <= 4 / 2 + 1 / 4
    // + 1 / 4 + 1 / 8); so |F|_2 <= 8 * 6.625e-13 and |u - u*|_2 <= 2.65e-12.
    nonlinear_test::HostVector x = MakeVector(unit);
    EXPECT_LE(Error2(x.view()), 2.65e-12);
  }
}

}  // namespace
}  // namespace imce
