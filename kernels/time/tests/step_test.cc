// SPDX-License-Identifier: Apache-2.0
// One step and uniform integration (CTX-K-TIME-ODE): the values of one
// step against closed forms written here (time_test_support.h), the
// Heun-Euler local error indicator, the work charged, the refusals
// (nothing evaluated, charged or written: u, the host memory behind a
// device-labelled u, every level, every counter of the work), failure
// atomicity (u unchanged, the failed step counted), and the caller
// contract that callbacks do not throw.
#include "imce/kernels/time/step.h"

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <random>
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
#include "imce/kernels/algebra/work.h"
#include "imce/kernels/time/integrate.h"
#include "imce/kernels/time/method.h"
#include "time_test_support.h"

namespace imce {
namespace {

using time_test::AsDevice;
using time_test::ExpectedFactor;
using time_test::MakeMatrix;
using time_test::MakeVector;
using time_test::NoJacobian;
using time_test::NoMethod;
using time_test::NoWork;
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

OdeStepOptions Tolerances(double absolute, double relative) {
  OdeStepOptions options = Options(1.0);
  options.newton.absolute_tolerance = absolute;
  options.newton.relative_tolerance = relative;
  return options;
}

// The address of a double inside an object, for the aliasing refusals: it
// is compared, never dereferenced.
double* DoublesAt(void* object) {
  // Only the address is used (the refusal comes before any access).
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
  return reinterpret_cast<double*>(object);
}

// A right-hand side that counts its calls and refuses from call `fail_at`
// on (0: never), or returns a non-finite f from call `nan_at` on.
struct Scripted {
  double eps = 1.0;
  int fail_at = 0;
  int nan_at = 0;
  int* calls = nullptr;
  time_test::Record<double>* times = nullptr;

  Status operator()(double t, const VectorView& u,
                    const VectorView& f) const noexcept {
    ++*calls;
    if (times != nullptr) {
      times->Add(t);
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

// Fills a matrix with distinct values.
void Fill(const MatrixView& a, double base) {
  for (index_t r = 0; r < a.extent(0); ++r) {
    for (index_t c = 0; c < a.extent(1); ++c) {
      a(r, c) = base + static_cast<double>((10 * r) + c);
    }
  }
}

// Every element of a matrix, row by row.
std::vector<double> Snapshot(const MatrixView& a) {
  std::vector<double> out;
  for (index_t r = 0; r < a.extent(0); ++r) {
    for (index_t c = 0; c < a.extent(1); ++c) {
      out.push_back(a(r, c));
    }
  }
  return out;
}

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
      // A few roundings on values of size |u0|: 1e-15 |u0|.
      const double expected = u0[i] * ExpectedFactor(method, r);
      EXPECT_NEAR(u.view()(i), expected, 1.0e-15 * std::fabs(u0[i]))
          << static_cast<int>(method) << " " << i;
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
        // Heun minus the Euler predictor is (r^2/2) u; its largest element
        // has |u| = 3 (a few roundings on values of size 3).
        EXPECT_NEAR(indicator, 0.5 * r * r * 3.0, 1.0e-15 * 3.0);
        break;
      case OdeMethod::kBackwardEuler:
        // The Newton solve of the stage, charged to both counters.
        EXPECT_GE(work.rhs_evaluations, 2);
        EXPECT_GE(work.jacobian_evaluations, 1);
        EXPECT_EQ(work.rhs_evaluations, work.algebra.residual_evaluations);
        EXPECT_EQ(work.jacobian_evaluations, work.algebra.jacobian_evaluations);
        EXPECT_GE(work.algebra.linear_solves, 1);
        EXPECT_EQ(work.algebra.nonlinear_solves, 1);
        EXPECT_TRUE(std::isnan(indicator));
        break;
    }
  }
}

TEST(StepOde, BackwardEulerSolvesANonlinearStage) {
  // u' = -u^2: v = u - dt v^2, so v = (-1 + sqrt(1 + 4 dt u)) / (2 dt).
  const auto rhs = [](double, const VectorView& u,
                      const VectorView& f) noexcept {
    f(0) = -u(0) * u(0);
    return Status::Ok();
  };
  const auto jacobian = [](double, const VectorView& u,
                           const MatrixView& j) noexcept {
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
      // The Newton tolerance is 1e-12 on the residual, whose derivative
      // 1 + 2 dt v is at least 1.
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
  const VectorView host_two = two.view();
  struct Case {
    const char* what;
    double t;
    double step;
    const TimeWorkspace* workspace;
    OdeStepOptions options;
    VectorView u;
    ErrorCode code;
    OdeMethod method;
    // The host memory behind u when u is labelled as device memory.
    const VectorView* memory = nullptr;
  };
  OdeStepOptions bad_newton = Options(1.0);
  bad_newton.newton.max_iterations = 51;
  OdeStepOptions negative_newton = Options(1.0);
  negative_newton.newton.max_iterations = -1;
  const double big = std::numeric_limits<double>::max();
  const OdeMethod fe = OdeMethod::kForwardEuler;
  const OdeMethod be = OdeMethod::kBackwardEuler;
  const OdeMethod heun = OdeMethod::kHeunEuler21;
  const ErrorCode invalid = ErrorCode::kInvalidArgument;
  const Case cases[] = {
      {"empty workspace", 0.0, 0.1, &empty, Options(1.0), two.view(), invalid,
       fe},
      {"shape", 0.0, 0.1, &workspace, Options(1.0), three.view(),
       ErrorCode::kShape, fe},
      {"device", 0.0, 0.1, &workspace, Options(1.0), AsDevice(two.view()),
       ErrorCode::kMemoryAccess, fe, &host_two},
      {"unknown method", 0.0, 0.1, &workspace, Options(1.0), two.view(),
       invalid, NoMethod()},
      {"u is the trial state", 0.0, 0.1, &workspace, Options(1.0),
       workspace.trial(), invalid, fe},
      {"u is the integration state", 0.0, 0.1, &workspace, Options(1.0),
       workspace.state(), invalid, heun},
      {"u is the Newton iterate", 0.0, 0.1, &workspace, Options(1.0),
       workspace.newton().iterate(), invalid, be},
      {"t NaN", kNan, 0.1, &workspace, Options(1.0), two.view(), invalid, fe},
      {"t inf", kInf, 0.1, &workspace, Options(1.0), two.view(), invalid, fe},
      {"step 0", 0.0, 0.0, &workspace, Options(1.0), two.view(), invalid, be},
      {"step negative", 0.0, -0.1, &workspace, Options(1.0), two.view(),
       invalid, be},
      {"step NaN", 0.0, kNan, &workspace, Options(1.0), two.view(), invalid,
       be},
      {"t + step overflows", big, big, &workspace, Options(kInf), two.view(),
       invalid, be},
      {"eps 0", 0.0, 0.1, &workspace, Options(0.0), two.view(), invalid, be},
      {"eps NaN", 0.0, 0.1, &workspace, Options(kNan), two.view(), invalid, be},
      {"eps unset", 0.0, 0.1, &workspace, OdeStepOptions(), two.view(), invalid,
       be},
      {"unstable", 0.0, 0.2, &workspace, Options(0.1), two.view(), invalid,
       heun},
      {"Newton beyond capacity", 0.0, 0.1, &workspace, bad_newton, two.view(),
       invalid, be},
      {"Newton negative", 0.0, 0.1, &workspace, negative_newton, two.view(),
       invalid, be},
      {"absolute tolerance negative", 0.0, 0.1, &workspace,
       Tolerances(-1.0e-12, 0.0), two.view(), invalid, be},
      {"absolute tolerance NaN", 0.0, 0.1, &workspace, Tolerances(kNan, 0.0),
       two.view(), invalid, be},
      {"absolute tolerance inf", 0.0, 0.1, &workspace, Tolerances(kInf, 0.0),
       two.view(), invalid, be},
      {"relative tolerance negative", 0.0, 0.1, &workspace,
       Tolerances(1.0e-12, -1.0), two.view(), invalid, be},
      {"relative tolerance NaN", 0.0, 0.1, &workspace,
       Tolerances(1.0e-12, kNan), two.view(), invalid, be},
  };
  for (const Case& c : cases) {
    // Restore the state, which for the aliasing cases is workspace memory.
    const VectorView memory = c.memory != nullptr ? *c.memory : c.u;
    for (index_t i = 0; i < memory.size(); ++i) {
      memory(i) = 1.0 + static_cast<double>(i);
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
    for (index_t i = 0; i < memory.size(); ++i) {
      EXPECT_EQ(memory(i), 1.0 + static_cast<double>(i)) << c.what;
    }
  }
}

TEST(StepOde, RefusesOutputsThatShareMemory) {
  TimeWorkspace workspace = Workspace(2);
  time_test::HostVector u = MakeVector({1.0, 2.0});
  TimeWork work;
  // The indicator inside u, inside the workspace and inside the work.
  double* const pointers[] = {&u.view()(1), &workspace.stage2()(0),
                              &workspace.newton().residual_norms()(3),
                              DoublesAt(&work.steps)};
  for (double* const pointer : pointers) {
    int calls = 0;
    work = TimeWork();
    EXPECT_EQ(StepOde(OdeMethod::kHeunEuler21,
                      Scripted{1.0, 0, 0, &calls, nullptr}, NoJacobian(), 0.0,
                      0.1, u.view(), Options(1.0), workspace, pointer, work)
                  .code(),
              ErrorCode::kInvalidArgument);
    EXPECT_EQ(calls, 0);
    EXPECT_TRUE(NoWork(work));
    EXPECT_EQ(u.view()(0), 1.0);
    EXPECT_EQ(u.view()(1), 2.0);
  }
  // An indicator elsewhere is set.
  double indicator = -1.0;
  int calls = 0;
  work = TimeWork();
  ASSERT_TRUE(StepOde(OdeMethod::kHeunEuler21,
                      Scripted{1.0, 0, 0, &calls, nullptr}, NoJacobian(), 0.0,
                      0.1, u.view(), Options(1.0), workspace, &indicator, work)
                  .ok());
  EXPECT_GE(indicator, 0.0);
  // u over the bytes of the work (never dereferenced: refused first).
  const View<double> over_work(DoublesAt(&work), 2, MemorySpace::kHost);
  const Result<VectorView> u_in_work =
      MakeArrayView(over_work, u.view().layout());
  ASSERT_TRUE(u_in_work.ok());
  work = TimeWork();
  calls = 0;
  EXPECT_EQ(StepOde(OdeMethod::kForwardEuler,
                    Scripted{1.0, 0, 0, &calls, nullptr}, NoJacobian(), 0.0,
                    0.1, *u_in_work, Options(1.0), workspace, nullptr, work)
                .code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(calls, 0);
  EXPECT_TRUE(NoWork(work));
}

// The callbacks must be nothrow-invocable: one that may throw (not
// declared noexcept) is not an OdeRightHandSide or OdeJacobian, so no step
// or integration accepts it.
struct MayThrowRhs {
  Status operator()(double, const VectorView&, const VectorView&) const;
};
struct NoThrowRhs {
  Status operator()(double, const VectorView&,
                    const VectorView&) const noexcept;
};
struct MayThrowJacobian {
  Status operator()(double, const VectorView&, const MatrixView&) const;
};
struct NoThrowJacobian {
  Status operator()(double, const VectorView&,
                    const MatrixView&) const noexcept;
};
static_assert(!OdeRightHandSide<MayThrowRhs>);
static_assert(OdeRightHandSide<NoThrowRhs>);
static_assert(!OdeJacobian<MayThrowJacobian>);
static_assert(OdeJacobian<NoThrowJacobian>);
static_assert(OdeRightHandSide<Scripted>);
static_assert(!OdeRightHandSide<int>);

// The concepts check the argument types the steps pass: the time as a
// prvalue double. A callback whose prvalue overload is noexcept is
// accepted, and the steps call that overload, never one for an lvalue
// time (which here may throw, and would report a failure).
struct Overloaded {
  int* prvalue_calls = nullptr;
  Status operator()(double&& /*t*/, const VectorView& u,
                    const VectorView& f) const noexcept {
    ++*prvalue_calls;
    for (index_t i = 0; i < u.size(); ++i) {
      f(i) = -u(i);
    }
    return Status::Ok();
  }
  // NOLINTNEXTLINE(readability-convert-member-functions-to-static)
  Status operator()(double& /*t*/, const VectorView& /*u*/,
                    const VectorView& /*f*/) const {
    return Status(ErrorCode::kInternal, "the lvalue overload was called");
  }
};
static_assert(OdeRightHandSide<Overloaded>);

TEST(StepOde, CallsTheCallbackWithAPrvalueTime) {
  TimeWorkspace workspace = Workspace(1);
  int calls = 0;
  for (const OdeMethod method :
       {OdeMethod::kForwardEuler, OdeMethod::kHeunEuler21}) {
    time_test::HostVector u = MakeVector({1.0});
    TimeWork work;
    EXPECT_TRUE(StepOde(method, Overloaded{&calls}, NoJacobian(), 0.0, 0.1,
                        u.view(), Options(1.0), workspace, nullptr, work)
                    .ok());
  }
  time_test::HostVector u = MakeVector({1.0});
  TimeWork work;
  EXPECT_TRUE(IntegrateUniform(OdeMethod::kHeunEuler21, Overloaded{&calls},
                               NoJacobian(), 0.0, 1.0, 4, u.view(),
                               Options(1.0), workspace, nullptr, work)
                  .ok());
  EXPECT_EQ(calls, 1 + 2 + 8);
}

std::uint64_t Bits(double x) { return std::bit_cast<std::uint64_t>(x); }

// One Heun step from t = 0, u = 0 with the slope a at t = 0 and b after:
// the predictor is dt a, and u becomes the increment dt (a + b)/2.
double HeunIncrement(double dt, double a, double b, double* indicator) {
  TimeWorkspace workspace = Workspace(1);
  time_test::HostVector u = MakeVector({0.0});
  TimeWork work;
  const auto slopes = [a, b](double t, const VectorView&,
                             const VectorView& out) noexcept {
    out(0) = (t == 0.0) ? a : b;
    return Status::Ok();
  };
  EXPECT_TRUE(StepOde(OdeMethod::kHeunEuler21, slopes, NoJacobian(), 0.0, dt,
                      u.view(), Options(kInf), workspace, indicator, work)
                  .ok());
  return u.view()(0);
}

TEST(StepOde, HeunRoundsItsIncrementOnce) {
  const double d = std::numeric_limits<double>::denorm_min();
  const double big = std::numeric_limits<double>::max();
  struct Case {
    double dt;
    double a;
    double b;
    double increment;  // dt (a + b)/2 rounded once, worked by hand
    const char* what;
  };
  const Case cases[] = {
      // Slopes 0 and d: their midpoint underflows, the increment does not.
      {std::ldexp(1.0, 1023), 0.0, d, std::ldexp(1.0, -52), "tiny slopes"},
      // A subnormal step: half of it underflows, the increment does not.
      {d, std::ldexp(1.0, 1021), std::ldexp(1.0, 1021), std::ldexp(1.0, -53),
       "subnormal step"},
      // (1 + 2^-52) 2^-500 (1 - 2^-53) 2^-574 / 2 = (1 + 2^-53 - 2^-105) d/2:
      // just above d/2, so d, though the rounded product is d/2 exactly.
      {std::ldexp(1.0 + std::ldexp(1.0, -52), -500), 0.0,
       std::ldexp(1.0 - std::ldexp(1.0, -53), -574), d, "above a tie"},
      {std::ldexp(1.0 + std::ldexp(1.0, -52), -500), 0.0,
       -std::ldexp(1.0 - std::ldexp(1.0, -53), -574), -d,
       "beyond a negative tie"},
      // (1 + 2^-52)(1 - 2^-52) d/2 = (1 - 2^-104) d/2: just below d/2, so 0.
      {std::ldexp(1.0 + std::ldexp(1.0, -52), -500), 0.0,
       std::ldexp(1.0 - std::ldexp(1.0, -52), -574), 0.0, "below a tie"},
      // Exactly d/2: the tie goes to the even 0.
      {std::ldexp(1.0, -500), 0.0, std::ldexp(1.0, -574), 0.0, "a tie"},
      // a + b overflows; dt (a/2 + b/2) does not.
      {0.5, big, big, 0.5 * big, "the sum overflows"},
      {0.25, 1.0, 3.0, 0.5, "plain"},
  };
  for (const Case& c : cases) {
    EXPECT_EQ(Bits(time_test::ExactHalfProduct(c.dt, c.a, c.b)),
              Bits(c.increment))
        << c.what;
    EXPECT_EQ(Bits(internal_time_step::HalfStepTimesSum(c.dt, c.a, c.b)),
              Bits(c.increment))
        << c.what;
    double indicator = -1.0;
    const double increment = HeunIncrement(c.dt, c.a, c.b, &indicator);
    EXPECT_EQ(increment, c.increment) << c.what;
    EXPECT_EQ(std::signbit(increment), std::signbit(c.increment)) << c.what;
    EXPECT_EQ(indicator, std::fabs(c.increment - (c.dt * c.a))) << c.what;
  }
  // Against the integer product for steps and slopes over the whole range,
  // results subnormal and normal.
  std::mt19937_64 random(20261215);
  std::uniform_real_distribution<double> fraction(1.0, 2.0);
  std::uniform_int_distribution<int> exponent(-1074, 1000);
  std::uniform_int_distribution<int> sign(0, 1);
  int subnormal = 0;
  for (int i = 0; i < 20000; ++i) {
    const double dt = std::ldexp(fraction(random), exponent(random) / 2);
    const double a =
        (sign(random) != 0 ? -1.0 : 1.0) *
        std::ldexp(fraction(random), exponent(random) - 1000 + 500);
    const double b =
        (sign(random) != 0 ? -1.0 : 1.0) *
        std::ldexp(fraction(random), exponent(random) - 1000 + 500);
    if (!std::isfinite(dt * a) || !(dt > 0.0)) {
      continue;
    }
    const double expected = time_test::ExactHalfProduct(dt, a, b);
    subnormal += static_cast<int>(std::fpclassify(expected) == FP_SUBNORMAL);
    // Bit for bit, the sign of a zero included.
    ASSERT_EQ(Bits(internal_time_step::HalfStepTimesSum(dt, a, b)),
              Bits(expected))
        << dt << " " << a << " " << b;
    double indicator = -1.0;
    ASSERT_EQ(HeunIncrement(dt, a, b, &indicator), expected)
        << dt << " " << a << " " << b;
  }
  EXPECT_GT(subnormal, 100);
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
  EXPECT_EQ(StepOde(OdeMethod::kBackwardEuler, relaxation.Rhs(),
                    relaxation.Jacobian(), 0.0, 0.1, u.view(), no_iterations,
                    workspace, nullptr, work)
                .code(),
            ErrorCode::kNumerical);
  EXPECT_EQ(u.view()(0), 1.0);
  EXPECT_EQ(u.view()(1), -2.0);
  EXPECT_EQ(work.steps, 0);
  EXPECT_EQ(work.failed_steps, 1);
  EXPECT_EQ(work.algebra.failed_nonlinear_solves, 1);
  const auto refused = [](double, const VectorView&,
                          const MatrixView&) noexcept {
    return Status(ErrorCode::kProvider, "refused Jacobian");
  };
  work = TimeWork();
  EXPECT_EQ(StepOde(OdeMethod::kBackwardEuler, relaxation.Rhs(), refused, 0.0,
                    0.1, u.view(), Options(1.0), workspace, nullptr, work)
                .code(),
            ErrorCode::kProvider);
  EXPECT_EQ(u.view()(0), 1.0);
  EXPECT_EQ(u.view()(1), -2.0);
  EXPECT_EQ(work.failed_steps, 1);
  EXPECT_EQ(work.jacobian_evaluations, 1);
}

// t_i = t0 + (i/N)(t1 - t0), t_N = t1.
double UniformTime(double t0, double t1, std::int64_t n, std::int64_t i) {
  if (i == n) {
    return t1;
  }
  return t0 + ((static_cast<double>(i) / static_cast<double>(n)) * (t1 - t0));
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
  time_test::Record<double> record(64);
  TimeWork work;
  ASSERT_TRUE(IntegrateUniform(OdeMethod::kHeunEuler21,
                               Scripted{eps, 0, 0, &calls, &record},
                               NoJacobian(), t0, t1, n, u.view(), Options(eps),
                               workspace, &levels_view, work)
                  .ok());
  const std::vector<double> times = record.Items();
  ASSERT_EQ(times.size(), 2U * n);
  for (std::int64_t i = 0; i < n; ++i) {
    EXPECT_EQ(times[2 * i], UniformTime(t0, t1, n, i)) << i;
    EXPECT_EQ(times[(2 * i) + 1], UniformTime(t0, t1, n, i + 1)) << i;
  }
  EXPECT_EQ(work.steps, n);
  EXPECT_EQ(work.rhs_evaluations, 2 * n);
  const double dt = (t1 - t0) / static_cast<double>(n);
  const double factor = ExpectedFactor(OdeMethod::kHeunEuler21, dt / eps);
  double expected = 1.5;
  for (std::int64_t i = 0; i <= n; ++i) {
    // Seven steps of a few roundings each on values below 1.5.
    EXPECT_NEAR(levels_view(i, 0), expected, 1.0e-14) << i;
    expected *= factor;
  }
  EXPECT_EQ(u.view()(0), levels_view(n, 0));
}

TEST(IntegrateUniform, TheLastStageIsAtT1Exactly) {
  // t0 + (t1 - t0) rounds below t1 here: 1 + fl(2^53 + 1) = 2^53.
  const double t0 = 1.0;
  const double t1 = std::ldexp(1.0, 53) + 2.0;
  ASSERT_NE(t0 + (t1 - t0), t1);
  TimeWorkspace workspace = Workspace(1);
  time_test::HostVector u = MakeVector({1.0});
  int calls = 0;
  time_test::Record<double> record(64);
  TimeWork work;
  ASSERT_TRUE(IntegrateUniform(OdeMethod::kHeunEuler21,
                               Scripted{kInf, 0, 0, &calls, &record},
                               NoJacobian(), t0, t1, 1, u.view(), Options(kInf),
                               workspace, nullptr, work)
                  .ok());
  const std::vector<double> times = record.Items();
  ASSERT_EQ(times.size(), 2U);
  EXPECT_EQ(times[0], t0);
  EXPECT_EQ(times[1], t1);
}

TEST(IntegrateUniform, ChecksTheTimesItEvaluates) {
  // t0 + dt overflows where t1 = t0 + span does not: the stages are at t0
  // and t1, both finite, so the integration runs.
  const double t0 = std::ldexp(1.5, 971);
  const double t1 = std::numeric_limits<double>::max();
  const double dt = t1 - t0;
  ASSERT_TRUE(std::isfinite(dt));
  ASSERT_FALSE(std::isfinite(t0 + dt));
  TimeWorkspace workspace = Workspace(1);
  time_test::HostVector u = MakeVector({1.0});
  int calls = 0;
  time_test::Record<double> record(8);
  TimeWork work;
  ASSERT_TRUE(IntegrateUniform(OdeMethod::kHeunEuler21,
                               Scripted{kInf, 0, 0, &calls, &record},
                               NoJacobian(), t0, t1, 1, u.view(), Options(kInf),
                               workspace, nullptr, work)
                  .ok());
  EXPECT_EQ(record.Items(), (std::vector<double>{t0, t1}));
  EXPECT_EQ(u.view()(0), 1.0);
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
  time_test::HostMatrix square = MakeMatrix(2, 2);
  const MatrixView good_view = good.view();
  const MatrixView rows_view = rows.view();
  const MatrixView columns_view = columns.view();
  const MatrixView device_view = AsDevice(good.view());
  // u inside levels.
  const View<double> inside(good_view.data(), 2, MemorySpace::kHost);
  const Result<VectorView> u_in_levels =
      MakeArrayView(inside, u.view().layout());
  ASSERT_TRUE(u_in_levels.ok());
  // Levels over the workspace's memory (the Newton Jacobian holds 2 x 2,
  // the residual history 50) and over the work's bytes; never written.
  const auto over = [](double* data, const MatrixView& shape) {
    const View<double> memory(data, shape.layout().required_span(),
                              MemorySpace::kHost);
    const Result<MatrixView> view = MakeArrayView(memory, shape.layout());
    EXPECT_TRUE(view.ok());
    return *view;
  };
  TimeWork work;
  const MatrixView in_jacobian =
      over(workspace.newton().jacobian().data(), square.view());
  const MatrixView in_history =
      over(workspace.newton().residual_norms().data(), good_view);
  const MatrixView in_work = over(DoublesAt(&work), square.view());
  struct Case {
    const char* what;
    double t0;
    double t1;
    std::int64_t steps;
    VectorView u;
    const MatrixView* levels;
    ErrorCode code;
    OdeMethod method = OdeMethod::kForwardEuler;
    // dt = 1/3 is stable for eps = 0.2.
    OdeStepOptions options = Options(0.2);
  };
  const double tiny = std::numeric_limits<double>::denorm_min();
  const double big = std::numeric_limits<double>::max();
  const ErrorCode invalid = ErrorCode::kInvalidArgument;
  const Case cases[] = {
      {"steps 0", 0.0, 1.0, 0, u.view(), nullptr, invalid},
      {"t0 = t1", 1.0, 1.0, 3, u.view(), nullptr, invalid},
      {"t0 > t1", 1.0, 0.0, 3, u.view(), nullptr, invalid},
      {"t1 inf", 0.0, kInf, 3, u.view(), nullptr, invalid},
      {"span overflows", -big, big, 3, u.view(), nullptr, invalid},
      {"step underflows", 0.0, tiny, 2, u.view(), nullptr, invalid},
      {"unstable", 0.0, 1.0, 3, u.view(), nullptr, invalid,
       OdeMethod::kForwardEuler, Options(0.1)},
      {"unknown method", 0.0, 1.0, 3, u.view(), &good_view, invalid,
       NoMethod()},
      {"Newton tolerance", 0.0, 1.0, 3, u.view(), &good_view, invalid,
       OdeMethod::kBackwardEuler, Tolerances(kNan, 0.0)},
      {"levels rows", 0.0, 1.0, 3, u.view(), &rows_view, ErrorCode::kShape},
      {"levels columns", 0.0, 1.0, 3, u.view(), &columns_view,
       ErrorCode::kShape},
      {"steps + 1 overflows", 0.0, 1.0,
       std::numeric_limits<std::int64_t>::max(), u.view(), &good_view,
       ErrorCode::kShape, OdeMethod::kBackwardEuler, Options(1.0)},
      {"levels device", 0.0, 1.0, 3, u.view(), &device_view,
       ErrorCode::kMemoryAccess},
      {"u inside levels", 0.0, 1.0, 3, *u_in_levels, &good_view, invalid},
      {"levels in the Newton Jacobian", 0.0, 1.0, 1, u.view(), &in_jacobian,
       invalid, OdeMethod::kBackwardEuler, Options(1.0)},
      {"levels in the residual history", 0.0, 1.0, 3, u.view(), &in_history,
       invalid},
      {"levels in the work", 0.0, 1.0, 1, u.view(), &in_work, invalid,
       OdeMethod::kBackwardEuler, Options(1.0)},
  };
  // Every supplied matrix but the one over the work's bytes (a write there
  // would change the work, which NoWork() checks).
  const MatrixView matrices[] = {good_view, rows_view, columns_view,
                                 in_jacobian, in_history};
  for (const Case& c : cases) {
    double base = 100.0;
    for (const MatrixView& m : matrices) {
      Fill(m, base);
      base += 100.0;
    }
    // After the fill: in "u inside levels" u is levels memory.
    c.u(0) = 1.0;
    c.u(1) = 2.0;
    std::vector<std::vector<double>> before;
    for (const MatrixView& m : matrices) {
      before.push_back(Snapshot(m));
    }
    int calls = 0;
    work = TimeWork();
    const Status status = IntegrateUniform(
        c.method, Scripted{0.2, 0, 0, &calls, nullptr}, NoJacobian(), c.t0,
        c.t1, c.steps, c.u, c.options, workspace, c.levels, work);
    EXPECT_EQ(status.code(), c.code) << c.what;
    EXPECT_EQ(calls, 0) << c.what;
    EXPECT_TRUE(NoWork(work)) << c.what;
    EXPECT_EQ(c.u(0), 1.0) << c.what;
    EXPECT_EQ(c.u(1), 2.0) << c.what;
    for (std::size_t m = 0; m < before.size(); ++m) {
      EXPECT_EQ(Snapshot(matrices[m]), before[m]) << c.what << " matrix " << m;
    }
  }
  // An empty workspace.
  const ProblemA a{1.0};
  const TimeWorkspace empty;
  work = TimeWork();
  EXPECT_EQ(
      IntegrateUniform(OdeMethod::kBackwardEuler, a.Rhs(), a.Jacobian(), 0.0,
                       1.0, 3, u.view(), Options(1.0), empty, nullptr, work)
          .code(),
      ErrorCode::kInvalidArgument);
  EXPECT_TRUE(NoWork(work));
}

}  // namespace
}  // namespace imce
