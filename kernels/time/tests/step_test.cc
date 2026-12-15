// SPDX-License-Identifier: Apache-2.0
// One step and uniform integration (CTX-K-TIME-ODE): the values of one
// step against closed forms, the Heun-Euler local error indicator, the
// work charged, the refusals (nothing evaluated, charged or written), and
// failure atomicity (u unchanged, the failed step counted).
#include "imce/kernels/time/step.h"

#include <cmath>
#include <cstdint>
#include <limits>
#include <string_view>
#include <utility>
#include <vector>

#include "gtest/gtest.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas1.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/algebra/dense.h"
#include "imce/kernels/time/integrate.h"
#include "imce/kernels/time/method.h"
#include "time_test_support.h"

namespace imce {
namespace {

using time_test::AsDevice;
using time_test::MakeMatrix;
using time_test::MakeVector;
using time_test::NoJacobian;
using time_test::ProblemA;
using time_test::Relaxation;

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kNan = std::numeric_limits<double>::quiet_NaN();

TimeWorkspace Workspace(extent_t n) {
  Result<TimeWorkspace> made = CreateTimeWorkspace(n, 50);
  EXPECT_TRUE(made.ok());
  return std::move(made).value();
}

OdeStepOptions Options(double eps) {
  OdeStepOptions options;
  options.relaxation_time = eps;
  return options;
}

bool NoWork(const TimeWork& work) {
  return work.rhs_evaluations == 0 && work.jacobian_evaluations == 0 &&
         work.steps == 0 && work.rejected_steps == 0 &&
         work.failed_steps == 0 && work.algebra.residual_evaluations == 0 &&
         work.algebra.jacobian_evaluations == 0 &&
         work.algebra.linear_solves == 0 && work.algebra.newton_iterations == 0;
}

// A right-hand side that counts its calls and refuses from call `fail_at`
// on (0: never), or returns a non-finite f from call `nan_at` on.
struct Scripted {
  double eps = 1.0;
  int fail_at = 0;
  int nan_at = 0;
  int* calls = nullptr;
  std::vector<double>* times = nullptr;

  Status operator()(double t, const VectorView& u, const VectorView& f) const {
    ++*calls;
    if (times != nullptr) {
      times->push_back(t);
    }
    if (fail_at > 0 && *calls >= fail_at) {
      return Status(ErrorCode::kNumerical, "scripted failure");
    }
    for (index_t i = 0; i < u.size(); ++i) {
      f(i) = (nan_at > 0 && *calls >= nan_at) ? kInf : -u(i) / eps;
    }
    return Status::Ok();
  }
};

TEST(StepOde, OneStepMatchesTheClosedForms) {
  const double eps = 0.5;
  const double dt = 0.3;
  const double r = dt / eps;
  const double u0[] = {1.25, -3.0, 0.0};
  TimeWorkspace workspace = Workspace(3);
  for (const OdeMethod method :
       {OdeMethod::kForwardEuler, OdeMethod::kBackwardEuler,
        OdeMethod::kHeunEuler21}) {
    time_test::HostVector u = MakeVector({u0[0], u0[1], u0[2]});
    TimeWork work;
    double indicator = -1.0;
    const Relaxation relaxation{eps};
    ASSERT_TRUE(StepOde(method, relaxation.Rhs(), relaxation.Jacobian(), 0.7,
                        dt, u.view(), Options(eps), workspace, &indicator, work)
                    .ok());
    for (index_t i = 0; i < 3; ++i) {
      const double expected = u0[i] * AmplificationFactor(method, r);
      EXPECT_NEAR(u.view()(i), expected, 1.0e-15 * std::fabs(u0[i]))
          << DescribeOdeMethod(method).id << " " << i;
    }
    EXPECT_EQ(work.steps, 1);
    EXPECT_EQ(work.failed_steps, 0);
    EXPECT_EQ(work.rejected_steps, 0);
    switch (method) {
      case OdeMethod::kForwardEuler:
        EXPECT_EQ(work.rhs_evaluations, 1);
        EXPECT_EQ(work.jacobian_evaluations, 0);
        EXPECT_TRUE(std::isnan(indicator));
        break;
      case OdeMethod::kHeunEuler21:
        EXPECT_EQ(work.rhs_evaluations, 2);
        EXPECT_EQ(work.jacobian_evaluations, 0);
        // Heun minus the Euler predictor: (r^2/2) u, largest element.
        EXPECT_NEAR(indicator, 0.5 * r * r * 3.0, 1.0e-15 * 3.0);
        break;
      case OdeMethod::kBackwardEuler:
        // The Newton solve of the stage, charged to both counters.
        EXPECT_GE(work.rhs_evaluations, 2);
        EXPECT_GE(work.jacobian_evaluations, 1);
        EXPECT_EQ(work.rhs_evaluations, work.algebra.residual_evaluations);
        EXPECT_EQ(work.jacobian_evaluations, work.algebra.jacobian_evaluations);
        EXPECT_GE(work.algebra.linear_solves, 1);
        EXPECT_TRUE(std::isnan(indicator));
        break;
    }
  }
}

TEST(StepOde, BackwardEulerSolvesANonlinearStage) {
  // u' = -u^2: v = u - dt v^2, so v = (-1 + sqrt(1 + 4 dt u)) / (2 dt).
  const auto rhs = [](double, const VectorView& u, const VectorView& f) {
    f(0) = -u(0) * u(0);
    return Status::Ok();
  };
  const auto jacobian = [](double, const VectorView& u, const MatrixView& j) {
    j(0, 0) = -2.0 * u(0);
    return Status::Ok();
  };
  TimeWorkspace workspace = Workspace(1);
  for (const double dt : {0.01, 0.5, 4.0}) {
    for (const double u0 : {1.0, 3.0}) {
      time_test::HostVector u = MakeVector({u0});
      TimeWork work;
      ASSERT_TRUE(StepOde(OdeMethod::kBackwardEuler, rhs, jacobian, 0.0, dt,
                          u.view(), Options(kInf), workspace, nullptr, work)
                      .ok());
      const double expected =
          (-1.0 + std::sqrt(1.0 + (4.0 * dt * u0))) / (2.0 * dt);
      EXPECT_NEAR(u.view()(0), expected, 1.0e-12) << dt << " " << u0;
      EXPECT_GE(work.algebra.newton_iterations, 2) << dt << " " << u0;
    }
  }
}

TEST(StepOde, RefusesBeforeAnyEvaluation) {
  TimeWorkspace workspace = Workspace(2);
  const TimeWorkspace empty;
  time_test::HostVector two = MakeVector({1.0, 2.0});
  time_test::HostVector three = MakeVector({1.0, 2.0, 3.0});
  struct Case {
    const char* what;
    double t;
    double step;
    const TimeWorkspace* workspace;
    OdeStepOptions options;
    VectorView u;
    ErrorCode code;
    OdeMethod method;
  };
  OdeStepOptions bad_newton = Options(1.0);
  bad_newton.newton.max_iterations = 51;
  OdeStepOptions negative_newton = Options(1.0);
  negative_newton.newton.max_iterations = -1;
  const double big = std::numeric_limits<double>::max();
  const Case cases[] = {
      {"empty workspace", 0.0, 0.1, &empty, Options(1.0), two.view(),
       ErrorCode::kInvalidArgument, OdeMethod::kForwardEuler},
      {"shape", 0.0, 0.1, &workspace, Options(1.0), three.view(),
       ErrorCode::kShape, OdeMethod::kForwardEuler},
      {"device", 0.0, 0.1, &workspace, Options(1.0), AsDevice(two.view()),
       ErrorCode::kMemoryAccess, OdeMethod::kForwardEuler},
      {"u is the trial state", 0.0, 0.1, &workspace, Options(1.0),
       workspace.trial(), ErrorCode::kInvalidArgument,
       OdeMethod::kForwardEuler},
      {"u is the integration state", 0.0, 0.1, &workspace, Options(1.0),
       workspace.state(), ErrorCode::kInvalidArgument, OdeMethod::kHeunEuler21},
      {"u is the Newton iterate", 0.0, 0.1, &workspace, Options(1.0),
       workspace.newton().iterate(), ErrorCode::kInvalidArgument,
       OdeMethod::kBackwardEuler},
      {"t NaN", kNan, 0.1, &workspace, Options(1.0), two.view(),
       ErrorCode::kInvalidArgument, OdeMethod::kForwardEuler},
      {"t inf", kInf, 0.1, &workspace, Options(1.0), two.view(),
       ErrorCode::kInvalidArgument, OdeMethod::kForwardEuler},
      {"step 0", 0.0, 0.0, &workspace, Options(1.0), two.view(),
       ErrorCode::kInvalidArgument, OdeMethod::kBackwardEuler},
      {"step negative", 0.0, -0.1, &workspace, Options(1.0), two.view(),
       ErrorCode::kInvalidArgument, OdeMethod::kBackwardEuler},
      {"step NaN", 0.0, kNan, &workspace, Options(1.0), two.view(),
       ErrorCode::kInvalidArgument, OdeMethod::kBackwardEuler},
      {"t + step overflows", big, big, &workspace, Options(kInf), two.view(),
       ErrorCode::kInvalidArgument, OdeMethod::kBackwardEuler},
      {"eps 0", 0.0, 0.1, &workspace, Options(0.0), two.view(),
       ErrorCode::kInvalidArgument, OdeMethod::kBackwardEuler},
      {"eps NaN", 0.0, 0.1, &workspace, Options(kNan), two.view(),
       ErrorCode::kInvalidArgument, OdeMethod::kBackwardEuler},
      {"eps unset", 0.0, 0.1, &workspace, OdeStepOptions(), two.view(),
       ErrorCode::kInvalidArgument, OdeMethod::kBackwardEuler},
      {"unstable", 0.0, 0.2, &workspace, Options(0.1), two.view(),
       ErrorCode::kInvalidArgument, OdeMethod::kHeunEuler21},
      {"Newton beyond capacity", 0.0, 0.1, &workspace, bad_newton, two.view(),
       ErrorCode::kInvalidArgument, OdeMethod::kBackwardEuler},
      {"Newton negative", 0.0, 0.1, &workspace, negative_newton, two.view(),
       ErrorCode::kInvalidArgument, OdeMethod::kBackwardEuler},
  };

  for (const Case& c : cases) {
    // Restore the state, which for the aliasing cases is workspace memory.
    for (index_t i = 0; i < c.u.size() && c.u.space() == MemorySpace::kHost;
         ++i) {
      c.u(i) = 1.0 + static_cast<double>(i);
    }
    int calls = 0;
    TimeWork work;
    double indicator = -1.0;
    const Status status =
        StepOde(c.method, Scripted{1.0, 0, 0, &calls, nullptr}, NoJacobian(),
                c.t, c.step, c.u, c.options, *c.workspace, &indicator, work);
    EXPECT_EQ(status.code(), c.code) << c.what;
    EXPECT_EQ(calls, 0) << c.what;
    EXPECT_TRUE(NoWork(work)) << c.what;
    EXPECT_EQ(indicator, -1.0) << c.what;
    for (index_t i = 0; i < c.u.size() && c.u.space() == MemorySpace::kHost;
         ++i) {
      EXPECT_EQ(c.u(i), 1.0 + static_cast<double>(i)) << c.what;
    }
  }
}

TEST(StepOde, AFailedStepLeavesTheStateUnchanged) {
  TimeWorkspace workspace = Workspace(2);
  const Relaxation relaxation{1.0};
  struct Case {
    const char* what;
    OdeMethod method;
    int fail_at;
    int nan_at;
    ErrorCode code;
  };
  const Case cases[] = {
      {"forward Euler refused f", OdeMethod::kForwardEuler, 1, 0,
       ErrorCode::kNumerical},
      {"Heun refused second stage", OdeMethod::kHeunEuler21, 2, 0,
       ErrorCode::kNumerical},
      {"forward Euler infinite f", OdeMethod::kForwardEuler, 0, 1,
       ErrorCode::kNumerical},
      {"Heun infinite second stage", OdeMethod::kHeunEuler21, 0, 2,
       ErrorCode::kNumerical},
  };
  for (const Case& c : cases) {
    time_test::HostVector u = MakeVector({1.0, -2.0});
    int calls = 0;
    TimeWork work;
    double indicator = -1.0;
    const Status status =
        StepOde(c.method, Scripted{1.0, c.fail_at, c.nan_at, &calls, nullptr},
                NoJacobian(), 0.0, 0.1, u.view(), Options(1.0), workspace,
                &indicator, work);
    EXPECT_EQ(status.code(), c.code) << c.what;
    EXPECT_EQ(u.view()(0), 1.0) << c.what;
    EXPECT_EQ(u.view()(1), -2.0) << c.what;
    EXPECT_EQ(work.steps, 0) << c.what;
    EXPECT_EQ(work.failed_steps, 1) << c.what;
    EXPECT_EQ(work.rhs_evaluations, calls) << c.what;
    EXPECT_EQ(indicator, -1.0) << c.what;
  }
  // Backward Euler: the Newton solve fails within zero iterations, and a
  // refused Jacobian fails it.
  OdeStepOptions no_iterations = Options(1.0);
  no_iterations.newton.max_iterations = 0;
  time_test::HostVector u = MakeVector({1.0, -2.0});
  TimeWork work;
  EXPECT_FALSE(StepOde(OdeMethod::kBackwardEuler, relaxation.Rhs(),
                       relaxation.Jacobian(), 0.0, 0.1, u.view(), no_iterations,
                       workspace, nullptr, work)
                   .ok());
  EXPECT_EQ(u.view()(0), 1.0);
  EXPECT_EQ(u.view()(1), -2.0);
  EXPECT_EQ(work.steps, 0);
  EXPECT_EQ(work.failed_steps, 1);
  const auto refused = [](double, const VectorView&, const MatrixView&) {
    return Status(ErrorCode::kNumerical, "refused Jacobian");
  };
  work = TimeWork();
  EXPECT_EQ(StepOde(OdeMethod::kBackwardEuler, relaxation.Rhs(), refused, 0.0,
                    0.1, u.view(), Options(1.0), workspace, nullptr, work)
                .code(),
            ErrorCode::kNumerical);
  EXPECT_EQ(u.view()(0), 1.0);
  EXPECT_EQ(u.view()(1), -2.0);
  EXPECT_EQ(work.failed_steps, 1);
  EXPECT_EQ(work.jacobian_evaluations, 1);
}

TEST(IntegrateUniform, StepsAtTheStatedTimesAndKeepsTheLevels) {
  const double t0 = 0.3;
  const double t1 = 1.7;
  const std::int64_t n = 7;
  const double eps = 0.5;
  TimeWorkspace workspace = Workspace(1);
  time_test::HostVector u = MakeVector({1.5});
  time_test::HostMatrix levels = MakeMatrix(n + 1, 1);
  const MatrixView levels_view = levels.view();
  int calls = 0;
  std::vector<double> times;
  TimeWork work;
  ASSERT_TRUE(IntegrateUniform(OdeMethod::kHeunEuler21,
                               Scripted{eps, 0, 0, &calls, &times},
                               NoJacobian(), t0, t1, n, u.view(), Options(eps),
                               workspace, &levels_view, work)
                  .ok());
  const double dt = (t1 - t0) / static_cast<double>(n);
  ASSERT_EQ(times.size(), 2U * n);
  for (std::int64_t i = 0; i < n; ++i) {
    const double t =
        t0 + ((static_cast<double>(i) / static_cast<double>(n)) * (t1 - t0));
    EXPECT_EQ(times[2 * i], t) << i;
    EXPECT_EQ(times[(2 * i) + 1], t + dt) << i;
  }
  EXPECT_EQ(work.steps, n);
  EXPECT_EQ(work.rhs_evaluations, 2 * n);
  const double factor = AmplificationFactor(OdeMethod::kHeunEuler21, dt / eps);
  double expected = 1.5;
  for (std::int64_t i = 0; i <= n; ++i) {
    EXPECT_NEAR(levels_view(i, 0), expected, 1.0e-14) << i;
    expected *= factor;
  }
  EXPECT_EQ(u.view()(0), levels_view(n, 0));
}

TEST(IntegrateUniform, AFailureLeavesTheStateAndLaterLevels) {
  const std::int64_t n = 5;
  TimeWorkspace workspace = Workspace(1);
  time_test::HostVector u = MakeVector({2.0});
  time_test::HostMatrix levels = MakeMatrix(n + 1, 1);
  const MatrixView levels_view = levels.view();
  for (std::int64_t i = 0; i <= n; ++i) {
    levels_view(i, 0) = -7.0;
  }
  int calls = 0;
  TimeWork work;
  // The third step's evaluation fails.
  EXPECT_EQ(IntegrateUniform(OdeMethod::kForwardEuler,
                             Scripted{1.0, 3, 0, &calls, nullptr}, NoJacobian(),
                             0.0, 1.0, n, u.view(), Options(1.0), workspace,
                             &levels_view, work)
                .code(),
            ErrorCode::kNumerical);
  EXPECT_EQ(u.view()(0), 2.0);
  EXPECT_EQ(work.steps, 2);
  EXPECT_EQ(work.failed_steps, 1);
  EXPECT_EQ(levels_view(0, 0), 2.0);
  const double dt = 1.0 / static_cast<double>(n);
  const double first = 2.0 + (dt * -2.0);
  EXPECT_EQ(levels_view(1, 0), first);
  EXPECT_EQ(levels_view(2, 0), first + (dt * -first));
  for (std::int64_t i = 3; i <= n; ++i) {
    EXPECT_EQ(levels_view(i, 0), -7.0) << i;
  }
}

TEST(IntegrateUniform, RefusesBeforeAnyEvaluation) {
  TimeWorkspace workspace = Workspace(2);
  time_test::HostVector u = MakeVector({1.0, 2.0});
  time_test::HostMatrix good = MakeMatrix(4, 2);
  time_test::HostMatrix rows = MakeMatrix(3, 2);
  time_test::HostMatrix columns = MakeMatrix(4, 1);
  const MatrixView good_view = good.view();
  const MatrixView rows_view = rows.view();
  const MatrixView columns_view = columns.view();
  const MatrixView device_view = AsDevice(good.view());
  // u inside levels.
  const View<double> inside(good_view.data(), 2, MemorySpace::kHost);
  Result<VectorView> u_in_levels = MakeArrayView(inside, u.view().layout());
  ASSERT_TRUE(u_in_levels.ok());
  struct Case {
    const char* what;
    double t0;
    double t1;
    std::int64_t steps;
    VectorView u;
    const MatrixView* levels;
    ErrorCode code;
  };
  const double tiny = std::numeric_limits<double>::denorm_min();
  const double big = std::numeric_limits<double>::max();
  const Case cases[] = {
      {"steps 0", 0.0, 1.0, 0, u.view(), nullptr, ErrorCode::kInvalidArgument},
      {"t0 = t1", 1.0, 1.0, 3, u.view(), nullptr, ErrorCode::kInvalidArgument},
      {"t0 > t1", 1.0, 0.0, 3, u.view(), nullptr, ErrorCode::kInvalidArgument},
      {"t1 inf", 0.0, kInf, 3, u.view(), nullptr, ErrorCode::kInvalidArgument},
      {"span overflows", -big, big, 3, u.view(), nullptr,
       ErrorCode::kInvalidArgument},
      {"step underflows", 0.0, tiny, 2, u.view(), nullptr,
       ErrorCode::kInvalidArgument},
      {"unstable", 0.0, 1.0, 3, u.view(), nullptr, ErrorCode::kInvalidArgument},
      {"levels rows", 0.0, 1.0, 3, u.view(), &rows_view, ErrorCode::kShape},
      {"levels columns", 0.0, 1.0, 3, u.view(), &columns_view,
       ErrorCode::kShape},
      {"levels device", 0.0, 1.0, 3, u.view(), &device_view,
       ErrorCode::kMemoryAccess},
      {"u inside levels", 0.0, 1.0, 3, *u_in_levels, &good_view,
       ErrorCode::kInvalidArgument},
  };
  for (const Case& c : cases) {
    c.u(0) = 1.0;
    c.u(1) = 2.0;
    good_view(3, 1) = -5.0;
    int calls = 0;
    TimeWork work;
    // dt = 1/3: unstable for eps = 0.1, stable for eps = 0.2.
    const double eps = std::string_view(c.what) == "unstable" ? 0.1 : 0.2;
    const Status status = IntegrateUniform(
        OdeMethod::kForwardEuler, Scripted{eps, 0, 0, &calls, nullptr},
        NoJacobian(), c.t0, c.t1, c.steps, c.u, Options(eps), workspace,
        c.levels, work);
    EXPECT_EQ(status.code(), c.code) << c.what;
    EXPECT_EQ(calls, 0) << c.what;
    EXPECT_TRUE(NoWork(work)) << c.what;
    EXPECT_EQ(c.u(0), 1.0) << c.what;
    EXPECT_EQ(c.u(1), 2.0) << c.what;
    EXPECT_EQ(good_view(3, 1), -5.0) << c.what;
  }
  // An empty workspace.
  const ProblemA a{1.0};
  TimeWork work;
  const TimeWorkspace empty;
  EXPECT_EQ(
      IntegrateUniform(OdeMethod::kBackwardEuler, a.Rhs(), a.Jacobian(), 0.0,
                       1.0, 3, u.view(), Options(1.0), empty, nullptr, work)
          .code(),
      ErrorCode::kInvalidArgument);
  EXPECT_TRUE(NoWork(work));
}

}  // namespace
}  // namespace imce
