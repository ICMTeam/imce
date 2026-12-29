// SPDX-License-Identifier: Apache-2.0
// Agreement of SolveNonlinearNewton (full steps, maximum norm) with the
// existing SolveNewton of kernels.algebra (newton.h, called and not changed)
// on the inputs of the existing tests (kernels/algebra/tests/newton_test.cc):
// every problem, initial guess and option set there, each also with the
// relative criterion alone (absolute tolerance 0, relative tolerances
// 1e-6 and 1e-12). Both solvers are run on fresh copies of the same
// callbacks, which record every point at which the residual is evaluated.
//
// Agreement means: the same Status code (and, for a failed callback, the
// same Status); the same sequence of evaluated points and residual values,
// bit for bit; the same AlgebraWork, every count; the same iterations;
// and on success the same root, initial and final residual norms bit for
// bit. On failure the existing code leaves x at x0 while the new one
// leaves the last accepted iterate (nonlinear.h): that is checked too, as
// the last evaluated point whose residual is finite (x0 when none was
// evaluated).
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas1.h"
#include "imce/kernels/algebra/dense.h"
#include "imce/kernels/algebra/newton.h"
#include "imce/kernels/algebra/nonlinear.h"
#include "imce/kernels/algebra/nonlinear_newton.h"
#include "imce/kernels/algebra/work.h"
#include "nonlinear_test_support.h"

namespace imce {
namespace {

using nonlinear_test::AsDevice;
using nonlinear_test::MakeVector;
using nonlinear_test::SameBits;
using nonlinear_test::SameWork;
using nonlinear_test::Values;

using ResidualFn = std::function<Status(const VectorView&, const VectorView&)>;
using JacobianFn = std::function<Status(const VectorView&, const MatrixView&)>;

// Every evaluation of the residual: the point, and the value when the
// callback succeeded.
struct Trace {
  std::vector<std::vector<double>> points;
  std::vector<std::vector<double>> values;
};

ResidualFn Recording(ResidualFn residual, Trace* trace) {
  return [residual = std::move(residual), trace](const VectorView& x,
                                                 const VectorView& f) {
    trace->points.push_back(Values(x));
    const Status status = residual(x, f);
    trace->values.push_back(status.ok() ? Values(f) : std::vector<double>());
    return status;
  };
}

// One input of the existing tests: fresh callbacks (a callback may keep a
// count), the initial guess and the options.
struct Input {
  std::string name;
  std::function<ResidualFn()> residual;
  std::function<JacobianFn()> jacobian;
  std::vector<double> x0;
  NewtonOptions options;
};

bool AllFinite(const std::vector<double>& v) {
  return std::all_of(v.begin(), v.end(),
                     [](double e) { return std::isfinite(e); });
}

void ExpectAgreement(const Input& input) {
  SCOPED_TRACE(input.name);
  const auto n = static_cast<extent_t>(input.x0.size());
  // The existing solver.
  Trace old_trace;
  nonlinear_test::HostVector old_x = MakeVector(input.x0);
  Result<NewtonWorkspace> workspace = CreateNewtonWorkspace(
      n, std::max<std::int64_t>(input.options.max_iterations, 1));
  ASSERT_TRUE(workspace.ok());
  NewtonReport old_report;
  AlgebraWork old_work;
  const Status old_status = SolveNewton(
      Recording(input.residual(), &old_trace), input.jacobian(), old_x.view(),
      input.options, *workspace, old_report, old_work);
  // The new solver with full steps and the same criterion.
  Trace new_trace;
  nonlinear_test::HostVector new_x = MakeVector(input.x0);
  NonlinearNewtonOptions options;
  options.criteria.absolute_tolerance = input.options.absolute_tolerance;
  options.criteria.relative_tolerance = input.options.relative_tolerance;
  options.criteria.max_iterations = input.options.max_iterations;
  options.criteria.norm = NonlinearNorm::kMax;
  options.globalization = NewtonGlobalization::kNone;
  NonlinearReport new_report;
  AlgebraWork new_work;
  const Status new_status = SolveNonlinearNewton(
      Recording(input.residual(), &new_trace), input.jacobian(), new_x.view(),
      options, new_report, new_work);

  EXPECT_EQ(new_status.code(), old_status.code()) << new_status.message();
  ASSERT_EQ(new_trace.points.size(), old_trace.points.size());
  for (std::size_t k = 0; k < old_trace.points.size(); ++k) {
    EXPECT_TRUE(SameBits(new_trace.points[k], old_trace.points[k])) << k;
    EXPECT_TRUE(SameBits(new_trace.values[k], old_trace.values[k])) << k;
  }
  EXPECT_TRUE(SameWork(new_work, old_work))
      << "residuals " << new_work.residual_evaluations << " / "
      << old_work.residual_evaluations << ", Jacobians "
      << new_work.jacobian_evaluations << " / " << old_work.jacobian_evaluations
      << ", solves " << new_work.linear_solves << " / "
      << old_work.linear_solves << ", iterations " << new_work.newton_iterations
      << " / " << old_work.newton_iterations;
  EXPECT_EQ(new_report.iterations, old_report.iterations);
  if (old_status.ok()) {
    EXPECT_TRUE(old_report.converged);
    EXPECT_EQ(new_report.outcome, NonlinearOutcome::kConvergedResidual);
    EXPECT_TRUE(SameBits(Values(new_x.view()), Values(old_x.view())));
    EXPECT_TRUE(SameBits(new_report.residual_norm, old_report.residual_norm));
    EXPECT_TRUE(SameBits(new_report.initial_residual_norm,
                         old_report.initial_residual_norm));
  } else {
    EXPECT_FALSE(old_report.converged);
    EXPECT_NE(new_report.outcome, NonlinearOutcome::kConvergedResidual);
    EXPECT_NE(new_report.outcome, NonlinearOutcome::kConvergedStep);
    if (old_status.code() != ErrorCode::kNumerical) {
      // A failed callback: its Status is returned unchanged by both.
      EXPECT_EQ(new_status.message(), old_status.message());
      EXPECT_EQ(new_report.outcome, NonlinearOutcome::kCallbackFailure);
    }
    // The existing code leaves x at x0.
    EXPECT_TRUE(SameBits(Values(old_x.view()), input.x0));
    // The new code leaves the last accepted iterate: the last evaluated
    // point whose residual is finite, or x0.
    std::vector<double> expected = input.x0;
    for (std::size_t k = 0; k < new_trace.points.size(); ++k) {
      if (!new_trace.values[k].empty() && AllFinite(new_trace.values[k])) {
        expected = new_trace.points[k];
      }
    }
    EXPECT_TRUE(SameBits(Values(new_x.view()), expected));
  }
}

// The callbacks of kernels/algebra/tests/newton_test.cc.
ResidualFn SquareRootOfTwo() {
  return [](const VectorView& x, const VectorView& f) {
    f(0) = (x(0) * x(0)) - 2.0;
    return Status::Ok();
  };
}
JacobianFn SquareRootJacobian() {
  return [](const VectorView& x, const MatrixView& j) {
    j(0, 0) = 2.0 * x(0);
    return Status::Ok();
  };
}

// The overflow and divergence inputs of the existing tests.
void AppendDivergentInputs(std::vector<Input>& inputs) {
  NewtonOptions defaults;
  NewtonOptions long_run;
  long_run.max_iterations = 200;
  inputs.push_back(
      {"ADivergingIterationIsAFailure",
       [] {
         return ResidualFn([](const VectorView& v, const VectorView& f) {
           f(0) = std::atan(v(0));
           return Status::Ok();
         });
       },
       [] {
         return JacobianFn([](const VectorView& v, const MatrixView& j) {
           j(0, 0) = 1.0 / (1.0 + (v(0) * v(0)));
           return Status::Ok();
         });
       },
       {2.0},
       long_run});
  inputs.push_back(
      {"AnIterateThatOverflowsIsAFailure",
       [] {
         return ResidualFn([](const VectorView& v, const VectorView& f) {
           f(0) = 1e308 / v(0);
           return Status::Ok();
         });
       },
       [] {
         return JacobianFn([](const VectorView& v, const MatrixView& j) {
           j(0, 0) = -(1e308 / v(0)) / v(0);
           return Status::Ok();
         });
       },
       {1e308},
       defaults});
  for (const double bad : {std::numeric_limits<double>::infinity(),
                           std::numeric_limits<double>::quiet_NaN()}) {
    inputs.push_back({"AnInitialGuessThatIsNotFiniteIsAFailure",
                      SquareRootOfTwo,
                      SquareRootJacobian,
                      {1.0, bad},
                      defaults});
  }
  inputs.push_back(
      {"AFailedCallbackIsReturned (residual)",
       [] {
         auto calls = std::make_shared<int>(0);
         return ResidualFn([calls](const VectorView& v, const VectorView& f) {
           if (++*calls == 3) {
             return Status(ErrorCode::kProvider, "residual failed");
           }
           f(0) = (v(0) * v(0)) - 2.0;
           return Status::Ok();
         });
       },
       SquareRootJacobian,
       {1.0},
       defaults});
  inputs.push_back(
      {"AFailedCallbackIsReturned (Jacobian)",
       SquareRootOfTwo,
       [] {
         return JacobianFn([](const VectorView&, const MatrixView&) {
           return Status(ErrorCode::kConfiguration, "no Jacobian");
         });
       },
       {1.0},
       defaults});
}

// The inputs of the existing tests from the relative criterion on.
void AppendLaterInputs(std::vector<Input>& inputs) {
  NewtonOptions defaults;
  NewtonOptions relative;
  relative.absolute_tolerance = 0.0;
  relative.relative_tolerance = 1e-6;
  inputs.push_back({"ARelativeToleranceStopsAtTheFirstIterateBelowIt",
                    SquareRootOfTwo,
                    SquareRootJacobian,
                    {10.0},
                    relative});
  inputs.push_back(
      {"AnEmptySystemConvergesAtOnce",
       [] {
         return ResidualFn(
             [](const VectorView&, const VectorView&) { return Status::Ok(); });
       },
       [] {
         return JacobianFn([](const VectorView&, const MatrixView&) {
           return Status(ErrorCode::kInternal, "not called");
         });
       },
       {},
       defaults});
  NewtonOptions twenty;
  twenty.max_iterations = 20;
  inputs.push_back({"NoRootIsAFailureThatLeavesXUnchanged",
                    [] {
                      return ResidualFn(
                          [](const VectorView& v, const VectorView& f) {
                            f(0) = (v(0) * v(0)) + 1.0;
                            return Status::Ok();
                          });
                    },
                    SquareRootJacobian,
                    {0.5},
                    twenty});
  NewtonOptions none;
  none.max_iterations = 0;
  inputs.push_back({"NoIterationAllowedIsAFailureAwayFromARoot",
                    SquareRootOfTwo,
                    SquareRootJacobian,
                    {1.0},
                    none});
  inputs.push_back({"ASingularJacobianIsAFailure",
                    SquareRootOfTwo,
                    SquareRootJacobian,
                    {0.0},
                    defaults});
  inputs.push_back(
      {"AResidualThatIsNotFiniteIsAFailure",
       [] {
         return ResidualFn([](const VectorView& v, const VectorView& f) {
           f(0) = v(0) == 1.0 ? -1.0 : std::numeric_limits<double>::quiet_NaN();
           return Status::Ok();
         });
       },
       [] {
         return JacobianFn([](const VectorView&, const MatrixView& j) {
           j(0, 0) = 1.0;
           return Status::Ok();
         });
       },
       {1.0},
       defaults});
  AppendDivergentInputs(inputs);
}

std::vector<Input> ExistingInputs() {
  std::vector<Input> inputs;
  NewtonOptions defaults;
  NewtonOptions tight;
  tight.absolute_tolerance = 1e-15;
  inputs.push_back({"ConvergesQuadraticallyToTheSquareRootOfTwo",
                    SquareRootOfTwo,
                    SquareRootJacobian,
                    {1.0},
                    tight});
  NewtonOptions circle_options;
  circle_options.absolute_tolerance = 1e-14;
  inputs.push_back(
      {"ConvergesQuadraticallyOnACircleAndAHyperbola",
       [] {
         return ResidualFn([](const VectorView& v, const VectorView& f) {
           f(0) = (v(0) * v(0)) + (v(1) * v(1)) - 4.0;
           f(1) = (v(0) * v(1)) - 1.0;
           return Status::Ok();
         });
       },
       [] {
         return JacobianFn([](const VectorView& v, const MatrixView& j) {
           j(0, 0) = 2.0 * v(0);
           j(0, 1) = 2.0 * v(1);
           j(1, 0) = v(1);
           j(1, 1) = v(0);
           return Status::Ok();
         });
       },
       {2.0, 0.5},
       circle_options});
  inputs.push_back(
      {"SolvesASystemOfThree",
       [] {
         return ResidualFn([](const VectorView& v, const VectorView& f) {
           f(0) = v(0) + v(1) + v(2) - 6.0;
           f(1) = (v(0) * v(1) * v(2)) - 6.0;
           f(2) = (v(0) * v(0)) + (v(1) * v(1)) + (v(2) * v(2)) - 14.0;
           return Status::Ok();
         });
       },
       [] {
         return JacobianFn([](const VectorView& v, const MatrixView& j) {
           j(0, 0) = 1.0;
           j(0, 1) = 1.0;
           j(0, 2) = 1.0;
           j(1, 0) = v(1) * v(2);
           j(1, 1) = v(0) * v(2);
           j(1, 2) = v(0) * v(1);
           j(2, 0) = 2.0 * v(0);
           j(2, 1) = 2.0 * v(1);
           j(2, 2) = 2.0 * v(2);
           return Status::Ok();
         });
       },
       {0.8, 2.1, 3.3},
       defaults});
  // ChargesEveryEvaluationSolveAndIteration: x^2 - 2 from 1 with the
  // defaults, then again from the root it reached.
  inputs.push_back({"ChargesEveryEvaluationSolveAndIteration",
                    SquareRootOfTwo,
                    SquareRootJacobian,
                    {1.0},
                    defaults});
  {
    // The root of the first solve, computed by the existing solver.
    nonlinear_test::HostVector x = MakeVector({1.0});
    Result<NewtonWorkspace> workspace = CreateNewtonWorkspace(1, 50);
    NewtonReport report;
    AlgebraWork work;
    EXPECT_TRUE(SolveNewton(SquareRootOfTwo(), SquareRootJacobian(), x.view(),
                            defaults, *workspace, report, work)
                    .ok());
    inputs.push_back({"ChargesEveryEvaluationSolveAndIteration (second)",
                      SquareRootOfTwo, SquareRootJacobian, Values(x.view()),
                      defaults});
  }
  AppendLaterInputs(inputs);
  return inputs;
}

TEST(ExistingNewton, AgreesOnTheInputsOfItsTests) {
  for (const Input& input : ExistingInputs()) {
    ExpectAgreement(input);
  }
}

TEST(ExistingNewton, AgreesOnTheseInputsWithTheRelativeCriterion) {
  for (const double relative : {1e-6, 1e-12}) {
    for (Input input : ExistingInputs()) {
      input.name += " (relative " + std::to_string(relative) + ")";
      input.options.absolute_tolerance = 0.0;
      input.options.relative_tolerance = relative;
      ExpectAgreement(input);
    }
  }
}

// The refusals both solvers share, before any work: the same code, and
// neither calls a callback or changes x.
TEST(ExistingNewton, RefusesAsTheExistingCodeDoes) {
  struct Refusal {
    double absolute;
    double relative;
    std::int64_t max_iterations;
    bool device;
    ErrorCode code;
  };
  const double inf = std::numeric_limits<double>::infinity();
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const Refusal refusals[] = {
      {-1.0, 0.0, 50, false, ErrorCode::kInvalidArgument},
      {0.0, -1.0, 50, false, ErrorCode::kInvalidArgument},
      {inf, 0.0, 50, false, ErrorCode::kInvalidArgument},
      {0.0, nan, 50, false, ErrorCode::kInvalidArgument},
      {1e-12, 0.0, -1, false, ErrorCode::kInvalidArgument},
      {1e-12, 0.0, 50, true, ErrorCode::kMemoryAccess},
  };
  for (const Refusal& r : refusals) {
    int calls = 0;
    const auto residual = [&](const VectorView&, const VectorView&) {
      ++calls;
      return Status::Ok();
    };
    const auto jacobian = [&](const VectorView&, const MatrixView&) {
      ++calls;
      return Status::Ok();
    };
    nonlinear_test::HostVector old_x = MakeVector({1.0, 2.0});
    nonlinear_test::HostVector new_x = MakeVector({1.0, 2.0});
    Result<NewtonWorkspace> workspace = CreateNewtonWorkspace(2, 50);
    NewtonOptions old_options;
    old_options.absolute_tolerance = r.absolute;
    old_options.relative_tolerance = r.relative;
    old_options.max_iterations = r.max_iterations;
    NewtonReport old_report;
    AlgebraWork old_work;
    const Status old_status = SolveNewton(
        residual, jacobian, r.device ? AsDevice(old_x.view()) : old_x.view(),
        old_options, *workspace, old_report, old_work);
    NonlinearNewtonOptions new_options;
    new_options.criteria.absolute_tolerance = r.absolute;
    new_options.criteria.relative_tolerance = r.relative;
    new_options.criteria.max_iterations = r.max_iterations;
    NonlinearReport new_report = nonlinear_test::MarkedReport();
    AlgebraWork new_work = nonlinear_test::MarkedWork();
    const Status new_status = SolveNonlinearNewton(
        residual, jacobian, r.device ? AsDevice(new_x.view()) : new_x.view(),
        new_options, new_report, new_work);
    EXPECT_EQ(old_status.code(), r.code);
    EXPECT_EQ(new_status.code(), r.code) << new_status.message();
    EXPECT_EQ(calls, 0);
    EXPECT_TRUE(SameBits(Values(new_x.view()), {1.0, 2.0}));
    EXPECT_TRUE(
        nonlinear_test::SameReport(new_report, nonlinear_test::MarkedReport()));
    EXPECT_TRUE(SameWork(new_work, nonlinear_test::MarkedWork()));
  }
}

}  // namespace
}  // namespace imce
