// SPDX-License-Identifier: Apache-2.0
// The checks of the nonlinear solvers before any work: each refusal of
// SolveFixedPoint, SolveNonlinearNewton (analytic and difference Jacobian),
// SolveNewtonKrylov (analytic and difference product) and SolveBracketed
// with its code, no function called, and x (or root), every field of the
// report and every count of the work unchanged (bit for bit); and the
// edges of every range accepted.
#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas1.h"
#include "imce/foundation/linalg/blas_options.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/algebra/bracketing.h"
#include "imce/kernels/algebra/dense.h"
#include "imce/kernels/algebra/fixed_point.h"
#include "imce/kernels/algebra/krylov.h"
#include "imce/kernels/algebra/linear_operator.h"
#include "imce/kernels/algebra/matrix_operators.h"
#include "imce/kernels/algebra/newton_krylov.h"
#include "imce/kernels/algebra/nonlinear.h"
#include "imce/kernels/algebra/nonlinear_newton.h"
#include "imce/kernels/algebra/work.h"
#include "nonlinear_test_support.h"

namespace imce {
namespace {

using nonlinear_test::AsDevice;
using nonlinear_test::MakeVector;
using nonlinear_test::MarkedReport;
using nonlinear_test::MarkedWork;
using nonlinear_test::SameBits;
using nonlinear_test::SameReport;
using nonlinear_test::SameWork;
using nonlinear_test::Values;

constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kSubnormal = std::numeric_limits<double>::denorm_min();

// Values a tolerance must refuse: outside the domain or negative.
constexpr std::array<double, 8> kBadTolerances = {
    kNan, kInf, -kInf, 0x1p501, 0x1p-501, kSubnormal, -0x1p-500, -1.0};
// The edges a tolerance accepts.
constexpr std::array<double, 4> kGoodTolerances = {0.0, -0.0, 0x1p-500,
                                                   0x1p500};

enum class Solver : std::uint8_t {
  kFixedPoint,
  kNewton,
  kNewtonDifference,
  kKrylov,
  kKrylovDifference
};
constexpr Solver kSolvers[] = {Solver::kFixedPoint, Solver::kNewton,
                               Solver::kNewtonDifference, Solver::kKrylov,
                               Solver::kKrylovDifference};

std::string Name(Solver s) {
  switch (s) {
    case Solver::kFixedPoint:
      return "fixed point";
    case Solver::kNewton:
      return "Newton";
    case Solver::kNewtonDifference:
      return "Newton (differences)";
    case Solver::kKrylov:
      return "Newton-Krylov";
    case Solver::kKrylovDifference:
    default:
      return "Newton-Krylov (differences)";
  }
}

struct Settings {
  FixedPointOptions fixed_point;
  NonlinearNewtonOptions newton;
  NewtonKrylovOptions krylov;
};

// Sets the criteria of every solver.
template <typename Edit>
Settings WithCriteria(Edit edit) {
  Settings s;
  edit(s.fixed_point.criteria);
  edit(s.newton.criteria);
  edit(s.krylov.criteria);
  return s;
}

// Calls a solver with F(x) = x - 1 (G(x) = 1 for the fixed point), whose
// functions count their calls.
Status Call(Solver solver, const VectorView& x, const Settings& settings,
            NonlinearReport& report, AlgebraWork& work, int& calls) {
  const auto residual = [&](const VectorView& v, const VectorView& f) {
    ++calls;
    for (index_t i = 0; i < v.size(); ++i) {
      f(i) = solver == Solver::kFixedPoint ? 1.0 : v(i) - 1.0;
    }
    return Status::Ok();
  };
  const auto jacobian = [&](const VectorView& v, const MatrixView& j) {
    ++calls;
    for (index_t r = 0; r < v.size(); ++r) {
      for (index_t c = 0; c < v.size(); ++c) {
        j(r, c) = r == c ? 1.0 : 0.0;
      }
    }
    return Status::Ok();
  };
  const auto product = [&](const VectorView&, const VectorView& v,
                           const VectorView& jv) {
    ++calls;
    for (index_t i = 0; i < v.size(); ++i) {
      jv(i) = v(i);
    }
    return Status::Ok();
  };
  switch (solver) {
    case Solver::kFixedPoint:
      return SolveFixedPoint(residual, x, settings.fixed_point, report, work);
    case Solver::kNewton:
      return SolveNonlinearNewton(residual, jacobian, x, settings.newton,
                                  report, work);
    case Solver::kNewtonDifference:
      return SolveNonlinearNewton(residual, FiniteDifferenceJacobian{}, x,
                                  settings.newton, report, work);
    case Solver::kKrylov:
      return SolveNewtonKrylov(residual, product, x, settings.krylov, report,
                               work);
    case Solver::kKrylovDifference:
    default:
      return SolveNewtonKrylov(residual, FiniteDifferenceProduct{}, x,
                               settings.krylov, report, work);
  }
}

// A refusal: the code, no call, x (seen through `memory`, the host view of
// its elements), the report and the work unchanged.
void ExpectRefused(Solver solver, const Settings& settings, ErrorCode code,
                   const VectorView& x, const VectorView& memory) {
  SCOPED_TRACE(Name(solver));
  const std::vector<double> before = Values(memory);
  NonlinearReport report = MarkedReport();
  AlgebraWork work = MarkedWork();
  int calls = 0;
  const Status status = Call(solver, x, settings, report, work, calls);
  EXPECT_EQ(status.code(), code) << status.message();
  EXPECT_EQ(calls, 0);
  EXPECT_TRUE(SameBits(Values(memory), before));
  EXPECT_TRUE(SameReport(report, MarkedReport()));
  EXPECT_TRUE(SameWork(work, MarkedWork()));
}

void ExpectRefused(Solver solver, const Settings& settings, ErrorCode code) {
  nonlinear_test::HostVector x = MakeVector({3.0, -2.0});
  ExpectRefused(solver, settings, code, x.view(), x.view());
}

void ExpectAccepted(Solver solver, const Settings& settings) {
  SCOPED_TRACE(Name(solver));
  nonlinear_test::HostVector x = MakeVector({1.0, 1.0});
  NonlinearReport report;
  AlgebraWork work;
  int calls = 0;
  const Status status = Call(solver, x.view(), settings, report, work, calls);
  EXPECT_TRUE(status.ok()) << status.message();
  EXPECT_GE(calls, 1);
}

TEST(NonlinearRefusals, ToleranceOutsideTheDomain) {
  for (const Solver solver : kSolvers) {
    for (const double bad : kBadTolerances) {
      SCOPED_TRACE(bad);
      ExpectRefused(solver, WithCriteria([&](NonlinearCriteria& c) {
                      c.absolute_tolerance = bad;
                    }),
                    ErrorCode::kInvalidArgument);
      ExpectRefused(solver, WithCriteria([&](NonlinearCriteria& c) {
                      c.relative_tolerance = bad;
                    }),
                    ErrorCode::kInvalidArgument);
      ExpectRefused(solver, WithCriteria([&](NonlinearCriteria& c) {
                      c.step_absolute_tolerance = bad;
                    }),
                    ErrorCode::kInvalidArgument);
      ExpectRefused(solver, WithCriteria([&](NonlinearCriteria& c) {
                      c.step_relative_tolerance = bad;
                    }),
                    ErrorCode::kInvalidArgument);
    }
    for (const double good : kGoodTolerances) {
      SCOPED_TRACE(good);
      ExpectAccepted(solver, WithCriteria([&](NonlinearCriteria& c) {
                       c.absolute_tolerance = good;
                       c.relative_tolerance = good;
                       c.step_absolute_tolerance = good;
                       c.step_relative_tolerance = good;
                     }));
    }
  }
}

TEST(NonlinearRefusals, NormOutsideItsEnumerators) {
  for (const Solver solver : kSolvers) {
    ExpectRefused(solver, WithCriteria([](NonlinearCriteria& c) {
                    // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
                    c.norm = static_cast<NonlinearNorm>(7);
                  }),
                  ErrorCode::kInvalidArgument);
  }
}

TEST(NonlinearRefusals, NegativeIterationLimit) {
  for (const Solver solver : kSolvers) {
    ExpectRefused(solver, WithCriteria([](NonlinearCriteria& c) {
                    c.max_iterations = -1;
                  }),
                  ErrorCode::kInvalidArgument);
    ExpectAccepted(solver, WithCriteria([](NonlinearCriteria& c) {
                     c.max_iterations = 0;
                   }));
  }
}

TEST(NonlinearRefusals, XOutsideHostMemory) {
  for (const Solver solver : kSolvers) {
    nonlinear_test::HostVector x = MakeVector({3.0, -2.0});
    ExpectRefused(solver, Settings(), ErrorCode::kMemoryAccess,
                  AsDevice(x.view()), x.view());
  }
}

// x over one element of the report or of the work.
TEST(NonlinearRefusals, XOverTheReportOrTheWork) {
  for (const Solver solver : kSolvers) {
    SCOPED_TRACE(Name(solver));
    for (int target = 0; target < 2; ++target) {
      NonlinearReport report = MarkedReport();
      AlgebraWork work = MarkedWork();
      double* memory = target == 0
                           ? &report.residual_norm
                           : reinterpret_cast<double*>(&work.linear_solves);
      const View<double> elements(memory, 1, MemorySpace::kHost);
      Result<VectorView> x =
          MakeArrayView(elements, *MakeLayout(*MakeExtents(1), LayoutLeft{}));
      ASSERT_TRUE(x.ok());
      int calls = 0;
      const Status status = Call(solver, *x, Settings(), report, work, calls);
      EXPECT_EQ(status.code(), ErrorCode::kInvalidArgument);
      EXPECT_EQ(calls, 0);
      EXPECT_TRUE(SameReport(report, MarkedReport()));
      EXPECT_TRUE(SameWork(work, MarkedWork()));
    }
  }
}

// x over options.criteria.step_absolute_tolerance (initially 0, so the step
// criterion is disabled): the solvers copy the options on entry, so the
// iterates written into x do not enable it. Without the copy the first step
// (0 to 1) would meet the step criterion |1 - 0| <= 1 at once.
VectorView OverStepTolerance(NonlinearCriteria& criteria) {
  const View<double> elements(&criteria.step_absolute_tolerance, 1,
                              MemorySpace::kHost);
  return *MakeArrayView(elements, *MakeLayout(*MakeExtents(1), LayoutLeft{}));
}

TEST(NonlinearAliasing, OptionsUnderXAreCopied) {
  // Newton on F = (x - 2)^2 from 0: x_k = 2 - 2^(1-k) exactly, |F| = 4^(1-k)
  // <= 1e-12 first at k = 21.
  const auto residual = [](const VectorView& v, const VectorView& f) {
    f(0) = (v(0) - 2.0) * (v(0) - 2.0);
    return Status::Ok();
  };
  const auto jacobian = [](const VectorView& v, const MatrixView& j) {
    j(0, 0) = 2.0 * (v(0) - 2.0);
    return Status::Ok();
  };
  {
    NonlinearNewtonOptions options;
    options.globalization = NewtonGlobalization::kNone;
    const VectorView x = OverStepTolerance(options.criteria);
    NonlinearReport report;
    AlgebraWork work;
    ASSERT_TRUE(
        SolveNonlinearNewton(residual, jacobian, x, options, report, work)
            .ok());
    EXPECT_EQ(report.outcome, NonlinearOutcome::kConvergedResidual);
    EXPECT_EQ(report.iterations, 21);
    EXPECT_EQ(x(0), 2.0 - 0x1p-20);
  }
  {
    // Newton-Krylov on the same F with its analytic product: the residual
    // criterion, |x - 2| <= 1e-6.
    NewtonKrylovOptions options;
    options.globalization = NewtonKrylovGlobalization::kNone;
    options.criteria.max_iterations = 100;
    const VectorView x = OverStepTolerance(options.criteria);
    NonlinearReport report;
    AlgebraWork work;
    ASSERT_TRUE(
        SolveNewtonKrylov(
            residual,
            [](const VectorView& v, const VectorView& d, const VectorView& jd) {
              jd(0) = 2.0 * (v(0) - 2.0) * d(0);
              return Status::Ok();
            },
            x, options, report, work)
            .ok());
    EXPECT_EQ(report.outcome, NonlinearOutcome::kConvergedResidual);
    EXPECT_GT(report.iterations, 1);
    EXPECT_LE(std::fabs(x(0) - 2.0), 1e-6);
  }
  {
    // The fixed point of G(x) = (x + 2) / 2 from 0: x_k = 2 - 2^(1-k),
    // f_k = 2^-k <= 1e-12 first at k = 40.
    FixedPointOptions options;
    options.criteria.max_iterations = 100;
    const VectorView x = OverStepTolerance(options.criteria);
    NonlinearReport report;
    AlgebraWork work;
    ASSERT_TRUE(SolveFixedPoint(
                    [](const VectorView& v, const VectorView& g) {
                      g(0) = (v(0) + 2.0) / 2.0;
                      return Status::Ok();
                    },
                    x, options, report, work)
                    .ok());
    EXPECT_EQ(report.outcome, NonlinearOutcome::kConvergedResidual);
    EXPECT_EQ(report.iterations, 40);
    EXPECT_EQ(x(0), 2.0 - 0x1p-39);
  }
}

TEST(NonlinearRefusals, FixedPointParameters) {
  for (const double bad :
       {0.0, -0.0, -1.0, 2.0 + 0x1p-51, kNan, kInf, 0x1p-501, kSubnormal}) {
    SCOPED_TRACE(bad);
    Settings s;
    s.fixed_point.relaxation = bad;
    ExpectRefused(Solver::kFixedPoint, s, ErrorCode::kInvalidArgument);
  }
  for (const double good : {0x1p-500, 2.0}) {
    Settings s;
    s.fixed_point.relaxation = good;
    ExpectAccepted(Solver::kFixedPoint, s);
  }
  for (const std::int64_t bad : {std::int64_t{-1}, kMaxAndersonDepth + 1}) {
    Settings s;
    s.fixed_point.anderson_depth = bad;
    ExpectRefused(Solver::kFixedPoint, s, ErrorCode::kInvalidArgument);
  }
  for (const std::int64_t good : {std::int64_t{0}, kMaxAndersonDepth}) {
    Settings s;
    s.fixed_point.anderson_depth = good;
    ExpectAccepted(Solver::kFixedPoint, s);
  }
  EXPECT_EQ(kMaxAndersonDepth, 64);
}

// The parameters SolveNonlinearNewton and SolveNewtonKrylov share:
// sufficient decrease, rejections and the typical magnitude.
TEST(NonlinearRefusals, GlobalisationParameters) {
  const Solver newtons[] = {Solver::kNewton, Solver::kNewtonDifference,
                            Solver::kKrylov, Solver::kKrylovDifference};
  for (const Solver solver : newtons) {
    for (const double bad : {0.0, -0.0, -0.25, 0.5 + 0x1p-53, 1.0, kNan, kInf,
                             0x1p-501, kSubnormal}) {
      SCOPED_TRACE(bad);
      Settings s;
      s.newton.sufficient_decrease = bad;
      s.krylov.sufficient_decrease = bad;
      ExpectRefused(solver, s, ErrorCode::kInvalidArgument);
    }
    for (const double good : {0x1p-500, 0.5}) {
      Settings s;
      s.newton.sufficient_decrease = good;
      s.krylov.sufficient_decrease = good;
      ExpectAccepted(solver, s);
    }
    for (const std::int64_t bad :
         {std::int64_t{-1}, kMaxNonlinearRejections + 1}) {
      Settings s;
      s.newton.max_rejections = bad;
      s.krylov.max_rejections = bad;
      ExpectRefused(solver, s, ErrorCode::kInvalidArgument);
    }
    for (const std::int64_t good : {std::int64_t{0}, kMaxNonlinearRejections}) {
      Settings s;
      s.newton.max_rejections = good;
      s.krylov.max_rejections = good;
      ExpectAccepted(solver, s);
    }
    for (const double bad : kBadTolerances) {
      SCOPED_TRACE(bad);
      Settings s;
      s.newton.typical_magnitude = bad;
      s.krylov.typical_magnitude = bad;
      ExpectRefused(solver, s, ErrorCode::kInvalidArgument);
    }
    for (const double good : kGoodTolerances) {
      Settings s;
      s.newton.typical_magnitude = good;
      s.krylov.typical_magnitude = good;
      ExpectAccepted(solver, s);
    }
  }
  EXPECT_EQ(kMaxNonlinearRejections, 1000);
}

TEST(NonlinearRefusals, NewtonParameters) {
  for (const Solver solver : {Solver::kNewton, Solver::kNewtonDifference}) {
    Settings s;
    // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
    s.newton.globalization = static_cast<NewtonGlobalization>(9);
    ExpectRefused(solver, s, ErrorCode::kInvalidArgument);
    for (const double bad : kBadTolerances) {
      SCOPED_TRACE(bad);
      Settings r;
      r.newton.initial_radius = bad;
      ExpectRefused(solver, r, ErrorCode::kInvalidArgument);
    }
    for (const double good : kGoodTolerances) {
      Settings r;
      r.newton.globalization = NewtonGlobalization::kTrustRegion;
      r.newton.initial_radius = good;
      ExpectAccepted(solver, r);
    }
  }
}

TEST(NonlinearRefusals, NewtonKrylovParameters) {
  for (const Solver solver : {Solver::kKrylov, Solver::kKrylovDifference}) {
    for (const KrylovMethod bad :
         {KrylovMethod::kPcg, KrylovMethod::kMinres, KrylovMethod::kSymmlq,
          // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
          static_cast<KrylovMethod>(99)}) {
      Settings s;
      s.krylov.method = bad;
      ExpectRefused(solver, s, ErrorCode::kInvalidArgument);
    }
    for (const KrylovMethod good :
         {KrylovMethod::kGmres, KrylovMethod::kFlexibleGmres,
          KrylovMethod::kBicgstab, KrylovMethod::kBicgstabL, KrylovMethod::kCgs,
          KrylovMethod::kTfqmr}) {
      Settings s;
      s.krylov.method = good;
      ExpectAccepted(solver, s);
    }
    for (const std::int64_t bad :
         {std::int64_t{0}, std::int64_t{-1}, kMaxKrylovRestart + 1}) {
      Settings s;
      s.krylov.restart = bad;
      ExpectRefused(solver, s, ErrorCode::kInvalidArgument);
    }
    for (const std::int64_t good : {std::int64_t{1}, kMaxKrylovRestart}) {
      Settings s;
      s.krylov.restart = good;
      ExpectAccepted(solver, s);
    }
    for (const std::int64_t bad : {std::int64_t{0}, std::int64_t{-1}}) {
      Settings s;
      s.krylov.max_linear_iterations = bad;
      ExpectRefused(solver, s, ErrorCode::kInvalidArgument);
    }
    {
      Settings s;
      s.krylov.max_linear_iterations = 1;
      ExpectAccepted(solver, s);
    }
    {
      Settings s;
      // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
      s.krylov.forcing = static_cast<ForcingTerm>(5);
      ExpectRefused(solver, s, ErrorCode::kInvalidArgument);
      Settings t;
      // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
      t.krylov.globalization = static_cast<NewtonKrylovGlobalization>(7);
      ExpectRefused(solver, t, ErrorCode::kInvalidArgument);
    }
    for (const double bad : {0.0, -0.0, -0.5, 1.0, 1.5, kNan, kInf, 0x1p-53,
                             0x1p-500, 0x1p-501, kSubnormal}) {
      SCOPED_TRACE(bad);
      Settings s;
      s.krylov.initial_forcing = bad;
      ExpectRefused(solver, s, ErrorCode::kInvalidArgument);
      Settings t;
      t.krylov.max_forcing = bad;
      ExpectRefused(solver, t, ErrorCode::kInvalidArgument);
    }
    for (const double good : {0x1p-52, 1.0 - 0x1p-53}) {
      Settings s;
      s.krylov.initial_forcing = good;
      s.krylov.max_forcing = good;
      ExpectAccepted(solver, s);
    }
  }
}

// The identity, counting its applications.
struct Identity {
  int* applications;
  Status operator()(Transpose /*op*/, const ReadOnlyArrayView<double, 1>& r,
                    const ArrayView<double, 1>& z) const noexcept {
    ++*applications;
    for (index_t i = 0; i < z.extent(0); ++i) {
      z(i) = r(i);
    }
    return Status::Ok();
  }
};

TEST(NonlinearRefusals, PreconditionersOfAnotherShapeOrSpace) {
  int applications = 0;
  auto square3 = MakeCallbackOperator<double>(3, 3, MemorySpace::kHost,
                                              Identity{&applications});
  auto wide = MakeCallbackOperator<double>(2, 3, MemorySpace::kHost,
                                           Identity{&applications});
  auto device = MakeCallbackOperator<double>(2, 2, MemorySpace::kDevice,
                                             Identity{&applications});
  auto good = MakeCallbackOperator<double>(2, 2, MemorySpace::kHost,
                                           Identity{&applications});
  ASSERT_TRUE(square3.ok() && wide.ok() && device.ok() && good.ok());
  for (const Solver solver : {Solver::kKrylov, Solver::kKrylovDifference}) {
    for (const bool left : {true, false}) {
      const auto with = [&](const LinearOperator<double>* m) {
        Settings s;
        (left ? s.krylov.left : s.krylov.right) = m;
        return s;
      };
      ExpectRefused(solver, with(&*square3), ErrorCode::kShape);
      ExpectRefused(solver, with(&*wide), ErrorCode::kShape);
      ExpectRefused(solver, with(&*device), ErrorCode::kMemoryAccess);
      // No refusal applies a preconditioner.
      EXPECT_EQ(applications, 0);
      ExpectAccepted(solver, with(&*good));
      applications = 0;
    }
  }
}

// SolveBracketed: a refusal leaves root, the report and the work unchanged
// and does not call f.
void ExpectBracketRefused(double a, double b, const BracketOptions& options) {
  int calls = 0;
  double root = -7.0;
  BracketReport report;
  report.outcome = BracketOutcome::kIterationLimit;
  report.iterations = 3;
  report.evaluations = 5;
  report.lower = 1.0;
  report.upper = 2.0;
  report.best = 1.5;
  report.residual = 0.25;
  AlgebraWork work = MarkedWork();
  const Status status = SolveBracketed(
      [&](double x, double& value) {
        ++calls;
        value = x;
        return Status::Ok();
      },
      a, b, options, root, report, work);
  EXPECT_EQ(status.code(), ErrorCode::kInvalidArgument) << status.message();
  EXPECT_EQ(calls, 0);
  EXPECT_EQ(root, -7.0);
  EXPECT_EQ(report.outcome, BracketOutcome::kIterationLimit);
  EXPECT_EQ(report.iterations, 3);
  EXPECT_EQ(report.evaluations, 5);
  EXPECT_TRUE(SameBits(std::vector<double>{report.lower, report.upper,
                                           report.best, report.residual},
                       std::vector<double>{1.0, 2.0, 1.5, 0.25}));
  EXPECT_TRUE(SameWork(work, MarkedWork()));
}

TEST(BracketRefusals, EveryRefusal) {
  BracketOptions bad_method;
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  bad_method.method = static_cast<BracketMethod>(3);
  ExpectBracketRefused(-1.0, 1.0, bad_method);
  for (const double bad :
       {kNan, kInf, -kInf, 0x1p501, -0x1p501, 0x1p-501, kSubnormal}) {
    SCOPED_TRACE(bad);
    ExpectBracketRefused(bad, 0x1p500, BracketOptions());
    ExpectBracketRefused(-0x1p500, bad, BracketOptions());
  }
  ExpectBracketRefused(1.0, 1.0, BracketOptions());
  ExpectBracketRefused(2.0, 1.0, BracketOptions());
  for (const double bad : kBadTolerances) {
    SCOPED_TRACE(bad);
    BracketOptions a;
    a.absolute_tolerance = bad;
    ExpectBracketRefused(-1.0, 1.0, a);
    BracketOptions r;
    r.relative_tolerance = bad;
    ExpectBracketRefused(-1.0, 1.0, r);
    BracketOptions f;
    f.residual_tolerance = bad;
    ExpectBracketRefused(-1.0, 1.0, f);
  }
  BracketOptions negative;
  negative.max_iterations = -1;
  ExpectBracketRefused(-1.0, 1.0, negative);
  // root inside the report.
  BracketReport report;
  report.best = 9.0;
  AlgebraWork work = MarkedWork();
  int calls = 0;
  const Status status = SolveBracketed(
      [&](double x, double& value) {
        ++calls;
        value = x;
        return Status::Ok();
      },
      -1.0, 1.0, BracketOptions(), report.lower, report, work);
  EXPECT_EQ(status.code(), ErrorCode::kInvalidArgument);
  EXPECT_EQ(calls, 0);
  EXPECT_EQ(report.best, 9.0);
  EXPECT_TRUE(SameWork(work, MarkedWork()));
}

TEST(BracketRefusals, TheEdgesAreAccepted) {
  // a and b at the ends of the domain and at zero, tolerances at their
  // edges, no iteration allowed: f(x) = x has its root at an end or is
  // bracketed.
  const double ends[][2] = {
      {-0x1p500, 0x1p500}, {0.0, 0x1p-500}, {-0x1p-500, -0.0}};
  for (const auto& e : ends) {
    for (const double t : kGoodTolerances) {
      double root = 0.0;
      BracketReport report;
      AlgebraWork work;
      BracketOptions options;
      options.absolute_tolerance = t;
      options.relative_tolerance = t;
      options.residual_tolerance = t;
      options.max_iterations = 0;
      const Status status = SolveBracketed(
          [](double x, double& value) {
            value = x;
            return Status::Ok();
          },
          e[0], e[1], options, root, report, work);
      EXPECT_NE(status.code(), ErrorCode::kInvalidArgument)
          << e[0] << " " << e[1] << " " << t;
      EXPECT_EQ(report.evaluations, 2);
    }
  }
}

}  // namespace
}  // namespace imce
