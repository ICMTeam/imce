// SPDX-License-Identifier: Apache-2.0
// SolveNewton: convergence to roots known exactly in closed form, the
// quadratic decrease of the error measured against them, the work charged
// for every evaluation, solve and iteration, the failures (which leave x
// bit for bit unchanged and are charged), and the refusals before any work
// (which leave x, the report and the work unchanged).
#include "imce/kernels/algebra/newton.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numbers>
#include <string_view>
#include <utility>
#include <vector>

#include "algebra_test_support.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas1.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/algebra/dense.h"
#include "imce/kernels/algebra/work.h"

namespace imce {
namespace {

using algebra_test::AsDevice;
using algebra_test::MakeVector;
using algebra_test::RelativeError;
using algebra_test::SameBits;
using algebra_test::SameWork;
using algebra_test::Values;

NewtonWorkspace Workspace(extent_t n, std::int64_t capacity = 50) {
  Result<NewtonWorkspace> made = CreateNewtonWorkspace(n, capacity);
  EXPECT_TRUE(made.ok());
  return std::move(made).value();
}

// F(x) = x^2 - 2, J = 2x; the root from x0 > 0 is sqrt(2). Every iterate
// the residual is evaluated at is recorded.
struct SquareRootOfTwo {
  std::vector<double>* iterates;
  Status operator()(const VectorView& x, const VectorView& f) const {
    iterates->push_back(x(0));
    f(0) = (x(0) * x(0)) - 2.0;
    return Status::Ok();
  }
};
Status SquareRootJacobian(const VectorView& x, const MatrixView& j) {
  j(0, 0) = 2.0 * x(0);
  return Status::Ok();
}

// The largest |e_{k+1}| / |e_k|^2 over the steps whose error e_k lies in
// [low, high] (above rounding, below the start), and how many such steps.
struct Quadratic {
  double largest_ratio = 0.0;
  int steps = 0;
};
Quadratic MeasureQuadratic(const std::vector<double>& errors, double low,
                           double high) {
  Quadratic q;
  for (std::size_t k = 0; k + 1 < errors.size(); ++k) {
    if (errors[k] >= low && errors[k] <= high) {
      q.largest_ratio =
          std::max(q.largest_ratio, errors[k + 1] / (errors[k] * errors[k]));
      ++q.steps;
    }
  }
  return q;
}

TEST(SolveNewton, ConvergesQuadraticallyToTheSquareRootOfTwo) {
  std::vector<double> iterates;
  algebra_test::HostVector x = MakeVector({1.0});
  NewtonWorkspace workspace = Workspace(1);
  NewtonReport report;
  AlgebraWork work;
  NewtonOptions options;
  options.absolute_tolerance = 1e-15;
  ASSERT_TRUE(SolveNewton(SquareRootOfTwo{&iterates}, SquareRootJacobian,
                          x.view(), options, workspace, report, work)
                  .ok());
  const double root = std::numbers::sqrt2;
  EXPECT_LE(RelativeError(Values(x.view()), {root}), 1e-15);
  EXPECT_TRUE(report.converged);
  EXPECT_LE(report.residual_norm, 1e-15);
  EXPECT_EQ(report.initial_residual_norm, 1.0);
  // e_{k+1} = e_k^2 / (2 x_k) exactly in real arithmetic, and x_k >= 1
  // (x_0 = 1, then x_k >= sqrt(2)): the ratio is at most 1/2, reached at
  // the first step; 0.51 allows the rounding of the iterates.
  std::vector<double> errors;
  errors.reserve(iterates.size());
  for (const double xk : iterates) {
    errors.push_back(std::fabs(xk - root));
  }
  const Quadratic q = MeasureQuadratic(errors, 1e-7, 0.5);
  EXPECT_GE(q.steps, 3);
  EXPECT_LE(q.largest_ratio, 0.51);
  // The history holds |F| at each evaluated iterate.
  ASSERT_EQ(static_cast<std::int64_t>(iterates.size()), report.iterations + 1);
  for (std::int64_t k = 0; k <= report.iterations; ++k) {
    const double xk = iterates[static_cast<std::size_t>(k)];
    EXPECT_EQ(workspace.residual_norms()(k), std::fabs((xk * xk) - 2.0));
  }
}

// F(x, y) = (x^2 + y^2 - 4, x y - 1). With s = x + y and d = x - y,
// s^2 = 6 and d^2 = 2, so the root near (2, 0.5) is
// x = (sqrt(6) + sqrt(2)) / 2, y = (sqrt(6) - sqrt(2)) / 2.
TEST(SolveNewton, ConvergesQuadraticallyOnACircleAndAHyperbola) {
  std::vector<std::vector<double>> iterates;
  const auto residual = [&](const VectorView& v, const VectorView& f) {
    iterates.push_back(Values(v));
    f(0) = (v(0) * v(0)) + (v(1) * v(1)) - 4.0;
    f(1) = (v(0) * v(1)) - 1.0;
    return Status::Ok();
  };
  const auto jacobian = [](const VectorView& v, const MatrixView& j) {
    j(0, 0) = 2.0 * v(0);
    j(0, 1) = 2.0 * v(1);
    j(1, 0) = v(1);
    j(1, 1) = v(0);
    return Status::Ok();
  };
  algebra_test::HostVector x = MakeVector({2.0, 0.5});
  NewtonWorkspace workspace = Workspace(2);
  NewtonReport report;
  AlgebraWork work;
  NewtonOptions options;
  options.absolute_tolerance = 1e-14;
  ASSERT_TRUE(SolveNewton(residual, jacobian, x.view(), options, workspace,
                          report, work)
                  .ok());
  const std::vector<double> root = {
      (std::sqrt(6.0) + std::numbers::sqrt2) / 2.0,
      (std::sqrt(6.0) - std::numbers::sqrt2) / 2.0};
  EXPECT_LE(RelativeError(Values(x.view()), root), 1e-15);
  std::vector<double> errors;
  errors.reserve(iterates.size());
  for (const auto& v : iterates) {
    errors.push_back(
        std::max(std::fabs(v[0] - root[0]), std::fabs(v[1] - root[1])));
  }
  // The ratios are about 0.32, 0.50 and 0.67 for the three steps from
  // e_0 = 0.068 down to e_2 = 1.1e-6 (computed separately in double); 2 is
  // a margin that still fails for linear convergence, whose ratio
  // e_{k+1} / e_k^2 grows without bound as e_k falls.
  const Quadratic q = MeasureQuadratic(errors, 1e-7, 0.1);
  EXPECT_GE(q.steps, 3);
  EXPECT_LE(q.largest_ratio, 2.0);
}

// F(x) = (x0 + x1 + x2 - 6, x0 x1 x2 - 6, x0^2 + x1^2 + x2^2 - 14), whose
// roots are the permutations of (1, 2, 3); from (0.8, 2.1, 3.3) Newton
// reaches (1, 2, 3).
TEST(SolveNewton, SolvesASystemOfThree) {
  int residual_calls = 0;
  int jacobian_calls = 0;
  const auto residual = [&](const VectorView& v, const VectorView& f) {
    ++residual_calls;
    f(0) = v(0) + v(1) + v(2) - 6.0;
    f(1) = (v(0) * v(1) * v(2)) - 6.0;
    f(2) = (v(0) * v(0)) + (v(1) * v(1)) + (v(2) * v(2)) - 14.0;
    return Status::Ok();
  };
  const auto jacobian = [&](const VectorView& v, const MatrixView& j) {
    ++jacobian_calls;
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
  };
  algebra_test::HostVector x = MakeVector({0.8, 2.1, 3.3});
  NewtonWorkspace workspace = Workspace(3);
  NewtonReport report;
  AlgebraWork work;
  ASSERT_TRUE(SolveNewton(residual, jacobian, x.view(), NewtonOptions(),
                          workspace, report, work)
                  .ok());
  EXPECT_LE(RelativeError(Values(x.view()), {1.0, 2.0, 3.0}), 1e-12);
  // Every Jacobian is followed by a successful solve and step, and every
  // iterate's residual is evaluated once: the counts follow from the
  // callbacks' own counts.
  EXPECT_GE(jacobian_calls, 3);
  EXPECT_EQ(residual_calls, jacobian_calls + 1);
  EXPECT_EQ(work.residual_evaluations, residual_calls);
  EXPECT_EQ(work.jacobian_evaluations, jacobian_calls);
  EXPECT_EQ(work.linear_solves, jacobian_calls);
  EXPECT_EQ(work.linear_unknowns, 3 * jacobian_calls);
  EXPECT_EQ(work.newton_iterations, jacobian_calls);
  EXPECT_EQ(report.iterations, jacobian_calls);
  EXPECT_EQ(work.nonlinear_solves, 1);
  EXPECT_EQ(work.failed_nonlinear_solves, 0);
}

TEST(SolveNewton, ChargesEveryEvaluationSolveAndIteration) {
  // The callbacks count their own calls; x^2 - 2 from 1 with the default
  // tolerance 1e-12 takes five iterations (1, 1.5, 1.41667, 1.4142157,
  // 1.41421356237469, then |F| = 4.4e-16), computed separately in double.
  int residual_calls = 0;
  int jacobian_calls = 0;
  const auto residual = [&](const VectorView& v, const VectorView& f) {
    ++residual_calls;
    f(0) = (v(0) * v(0)) - 2.0;
    return Status::Ok();
  };
  const auto jacobian = [&](const VectorView& v, const MatrixView& j) {
    ++jacobian_calls;
    j(0, 0) = 2.0 * v(0);
    return Status::Ok();
  };
  algebra_test::HostVector x = MakeVector({1.0});
  NewtonWorkspace workspace = Workspace(1);
  NewtonReport report;
  AlgebraWork work;
  ASSERT_TRUE(SolveNewton(residual, jacobian, x.view(), NewtonOptions(),
                          workspace, report, work)
                  .ok());
  EXPECT_EQ(residual_calls, 6);
  EXPECT_EQ(jacobian_calls, 5);
  EXPECT_EQ(report.iterations, 5);
  EXPECT_EQ(work.residual_evaluations, 6);
  EXPECT_EQ(work.jacobian_evaluations, 5);
  EXPECT_EQ(work.linear_solves, 5);
  EXPECT_EQ(work.linear_unknowns, 5);
  EXPECT_EQ(work.newton_iterations, 5);
  EXPECT_EQ(work.nonlinear_solves, 1);
  EXPECT_EQ(work.failed_nonlinear_solves, 0);
  // A second solve adds to the same counts; from the root it takes no
  // iteration and evaluates the residual once.
  ASSERT_TRUE(SolveNewton(residual, jacobian, x.view(), NewtonOptions(),
                          workspace, report, work)
                  .ok());
  EXPECT_EQ(residual_calls, 7);
  EXPECT_EQ(jacobian_calls, 5);
  EXPECT_EQ(report.iterations, 0);
  EXPECT_TRUE(report.converged);
  EXPECT_EQ(work.residual_evaluations, 7);
  EXPECT_EQ(work.jacobian_evaluations, 5);
  EXPECT_EQ(work.linear_solves, 5);
  EXPECT_EQ(work.linear_unknowns, 5);
  EXPECT_EQ(work.newton_iterations, 5);
  EXPECT_EQ(work.nonlinear_solves, 2);
  EXPECT_EQ(work.failed_nonlinear_solves, 0);
}

TEST(SolveNewton, ARelativeToleranceStopsAtTheFirstIterateBelowIt) {
  std::vector<double> iterates;
  algebra_test::HostVector x = MakeVector({10.0});
  NewtonWorkspace workspace = Workspace(1);
  NewtonReport report;
  AlgebraWork work;
  NewtonOptions options;
  options.absolute_tolerance = 0.0;
  options.relative_tolerance = 1e-6;
  ASSERT_TRUE(SolveNewton(SquareRootOfTwo{&iterates}, SquareRootJacobian,
                          x.view(), options, workspace, report, work)
                  .ok());
  const double tolerance = 1e-6 * 98.0;  // |F(10)| = 98
  EXPECT_EQ(report.initial_residual_norm, 98.0);
  EXPECT_LE(report.residual_norm, tolerance);
  ASSERT_GE(report.iterations, 1);
  EXPECT_GT(workspace.residual_norms()(report.iterations - 1), tolerance);
  EXPECT_EQ(x.view()(0), iterates.back());
}

TEST(SolveNewton, AnEmptySystemConvergesAtOnce) {
  algebra_test::HostVector x = MakeVector({});
  NewtonWorkspace workspace = Workspace(0);
  NewtonReport report;
  AlgebraWork work;
  int calls = 0;
  ASSERT_TRUE(SolveNewton(
                  [&](const VectorView&, const VectorView&) {
                    ++calls;
                    return Status::Ok();
                  },
                  [](const VectorView&, const MatrixView&) {
                    return Status(ErrorCode::kInternal, "not called");
                  },
                  x.view(), NewtonOptions(), workspace, report, work)
                  .ok());
  EXPECT_EQ(calls, 1);
  EXPECT_TRUE(report.converged);
  EXPECT_EQ(report.iterations, 0);
  EXPECT_EQ(report.residual_norm, 0.0);
}

// A failure after the checks: the code, x bit for bit unchanged, the
// report and the work as given.
struct Failure {
  ErrorCode code;
  std::int64_t iterations;
  AlgebraWork work;
  const char* message = nullptr;  // when set, the Status's message
};

template <typename Residual, typename Jacobian>
void ExpectFailure(Residual residual, Jacobian jacobian,
                   const std::vector<double>& x0, const NewtonOptions& options,
                   const Failure& expected) {
  algebra_test::HostVector x = MakeVector(x0);
  NewtonWorkspace workspace = Workspace(static_cast<extent_t>(x0.size()));
  NewtonReport report;
  report.converged = true;
  AlgebraWork work;
  const Status status = SolveNewton(residual, jacobian, x.view(), options,
                                    workspace, report, work);
  EXPECT_EQ(status.code(), expected.code) << status.message();
  if (expected.message != nullptr) {
    EXPECT_EQ(status.message(), expected.message);
  }
  EXPECT_TRUE(SameBits(Values(x.view()), x0));
  EXPECT_FALSE(report.converged);
  EXPECT_EQ(report.iterations, expected.iterations);
  EXPECT_TRUE(SameWork(work, expected.work))
      << "residuals " << work.residual_evaluations << ", Jacobians "
      << work.jacobian_evaluations << ", linear solves " << work.linear_solves
      << ", iterations " << work.newton_iterations;
}

AlgebraWork Charged(std::int64_t residuals, std::int64_t jacobians,
                    std::int64_t solves, std::int64_t unknowns,
                    std::int64_t iterations) {
  AlgebraWork work;
  work.residual_evaluations = residuals;
  work.jacobian_evaluations = jacobians;
  work.linear_solves = solves;
  work.linear_unknowns = unknowns;
  work.newton_iterations = iterations;
  work.nonlinear_solves = 1;
  work.failed_nonlinear_solves = 1;
  return work;
}

TEST(SolveNewton, NoRootIsAFailureThatLeavesXUnchanged) {
  // x^2 + 1 has no real root: 20 iterations, then kNumerical.
  NewtonOptions options;
  options.max_iterations = 20;
  ExpectFailure(
      [](const VectorView& v, const VectorView& f) {
        f(0) = (v(0) * v(0)) + 1.0;
        return Status::Ok();
      },
      SquareRootJacobian, {0.5}, options,
      {ErrorCode::kNumerical, 20, Charged(21, 20, 20, 20, 20)});
}

TEST(SolveNewton, NoIterationAllowedIsAFailureAwayFromARoot) {
  NewtonOptions options;
  options.max_iterations = 0;
  std::vector<double> iterates;
  ExpectFailure(SquareRootOfTwo{&iterates}, SquareRootJacobian, {1.0}, options,
                {ErrorCode::kNumerical, 0, Charged(1, 0, 0, 0, 0)});
}

TEST(SolveNewton, ASingularJacobianIsAFailure) {
  // J(0) = 0 for x^2 - 2: the first linear solve fails.
  std::vector<double> iterates;
  ExpectFailure(SquareRootOfTwo{&iterates}, SquareRootJacobian, {0.0},
                NewtonOptions(),
                {ErrorCode::kNumerical, 0, Charged(1, 1, 1, 1, 0)});
}

TEST(SolveNewton, AResidualThatIsNotFiniteIsAFailure) {
  // F is finite at x0 = 1 and NaN at the first iterate (x = 2).
  ExpectFailure(
      [](const VectorView& v, const VectorView& f) {
        f(0) = v(0) == 1.0 ? -1.0 : std::numeric_limits<double>::quiet_NaN();
        return Status::Ok();
      },
      [](const VectorView&, const MatrixView& j) {
        j(0, 0) = 1.0;
        return Status::Ok();
      },
      {1.0}, NewtonOptions(),
      {ErrorCode::kNumerical, 1, Charged(2, 1, 1, 1, 1)});
}

TEST(SolveNewton, ADivergingIterationIsAFailure) {
  // atan(x) from x0 = 2 (beyond about 1.39): the full steps grow, with
  // alternating signs, until x^2 overflows and the Jacobian
  // 1 / (1 + x^2) is exactly 0, a zero pivot of the last linear solve (in
  // double: at the tenth Jacobian, x near -7e168). The expected counts
  // follow from the callbacks' own counts: the last Jacobian's solve fails,
  // so every other one gave a step.
  int residual_calls = 0;
  int jacobian_calls = 0;
  algebra_test::HostVector x = MakeVector({2.0});
  NewtonWorkspace workspace = Workspace(1, 200);
  NewtonReport report;
  AlgebraWork work;
  NewtonOptions options;
  options.max_iterations = 200;
  const Status status = SolveNewton(
      [&](const VectorView& v, const VectorView& f) {
        ++residual_calls;
        f(0) = std::atan(v(0));
        return Status::Ok();
      },
      [&](const VectorView& v, const MatrixView& j) {
        ++jacobian_calls;
        j(0, 0) = 1.0 / (1.0 + (v(0) * v(0)));
        return Status::Ok();
      },
      x.view(), options, workspace, report, work);
  EXPECT_EQ(status.code(), ErrorCode::kNumerical);
  EXPECT_NE(status.message().find("zero pivot"), std::string_view::npos)
      << status.message();
  EXPECT_EQ(x.view()(0), 2.0);
  EXPECT_FALSE(report.converged);
  EXPECT_GE(jacobian_calls, 5);
  EXPECT_EQ(residual_calls, jacobian_calls);
  EXPECT_EQ(work.residual_evaluations, residual_calls);
  EXPECT_EQ(work.jacobian_evaluations, jacobian_calls);
  EXPECT_EQ(work.linear_solves, jacobian_calls);
  EXPECT_EQ(work.linear_unknowns, jacobian_calls);
  EXPECT_EQ(work.newton_iterations, jacobian_calls - 1);
  EXPECT_EQ(report.iterations, jacobian_calls - 1);
  EXPECT_EQ(work.nonlinear_solves, 1);
  EXPECT_EQ(work.failed_nonlinear_solves, 1);
}

TEST(SolveNewton, AnIterateThatOverflowsIsAFailure) {
  // F(x) = 1e308 / x, J = -F / x: from x0 = 1e308, F = 1 and the finite
  // step 1e308 takes the iterate to 2e308, past the largest double, where
  // F would be 0.
  ExpectFailure(
      [](const VectorView& v, const VectorView& f) {
        f(0) = 1e308 / v(0);
        return Status::Ok();
      },
      [](const VectorView& v, const MatrixView& j) {
        j(0, 0) = -(1e308 / v(0)) / v(0);
        return Status::Ok();
      },
      {1e308}, NewtonOptions(),
      {ErrorCode::kNumerical, 1, Charged(1, 1, 1, 1, 1)});
}

TEST(SolveNewton, AnInitialGuessThatIsNotFiniteIsAFailure) {
  for (const double bad : {std::numeric_limits<double>::infinity(),
                           std::numeric_limits<double>::quiet_NaN()}) {
    std::vector<double> iterates;
    ExpectFailure(SquareRootOfTwo{&iterates}, SquareRootJacobian, {1.0, bad},
                  NewtonOptions(),
                  {ErrorCode::kNumerical, 0, Charged(0, 0, 0, 0, 0)});
    EXPECT_TRUE(iterates.empty());
  }
}

TEST(SolveNewton, AFailedCallbackIsReturned) {
  // The residual fails at the third evaluation (after two iterations).
  int calls = 0;
  ExpectFailure(
      [&](const VectorView& v, const VectorView& f) {
        if (++calls == 3) {
          return Status(ErrorCode::kProvider, "residual failed");
        }
        f(0) = (v(0) * v(0)) - 2.0;
        return Status::Ok();
      },
      SquareRootJacobian, {1.0}, NewtonOptions(),
      {ErrorCode::kProvider, 2, Charged(3, 2, 2, 2, 2), "residual failed"});
  // The Jacobian fails at once.
  std::vector<double> iterates;
  ExpectFailure(
      SquareRootOfTwo{&iterates},
      [](const VectorView&, const MatrixView&) {
        return Status(ErrorCode::kConfiguration, "no Jacobian");
      },
      {1.0}, NewtonOptions(),
      {ErrorCode::kConfiguration, 0, Charged(1, 1, 0, 0, 0), "no Jacobian"});
}

// A refusal before any work: the code, and x, the report and the work all
// unchanged.
// `memory` is the host view of the memory behind `x` (x itself when it is
// in host memory).
void ExpectRefused(const VectorView& x, const NewtonOptions& options,
                   const NewtonWorkspace& workspace, ErrorCode code,
                   const VectorView& memory) {
  const std::vector<double> before = Values(memory);
  NewtonReport report;
  report.iterations = 77;
  report.initial_residual_norm = 4.0;
  report.residual_norm = 3.0;
  report.converged = true;
  AlgebraWork work;
  work.nonlinear_solves = 5;
  const AlgebraWork work_before = work;
  int calls = 0;
  const Status status = SolveNewton(
      [&](const VectorView&, const VectorView&) {
        ++calls;
        return Status::Ok();
      },
      [&](const VectorView&, const MatrixView&) {
        ++calls;
        return Status::Ok();
      },
      x, options, workspace, report, work);
  EXPECT_EQ(status.code(), code) << status.message();
  EXPECT_EQ(calls, 0);
  EXPECT_EQ(report.iterations, 77);
  EXPECT_EQ(report.initial_residual_norm, 4.0);
  EXPECT_EQ(report.residual_norm, 3.0);
  EXPECT_TRUE(report.converged);
  EXPECT_TRUE(SameWork(work, work_before));
  EXPECT_TRUE(SameBits(Values(memory), before));
}

void ExpectRefused(const VectorView& x, const NewtonOptions& options,
                   const NewtonWorkspace& workspace, ErrorCode code) {
  ExpectRefused(x, options, workspace, code, x);
}

TEST(SolveNewton, RefusesBadArguments) {
  NewtonWorkspace workspace = Workspace(2, 10);
  algebra_test::HostVector two = MakeVector({1.0, 2.0});
  algebra_test::HostVector three = MakeVector({1.0, 2.0, 3.0});
  ExpectRefused(three.view(), NewtonOptions{1e-12, 0.0, 10}, workspace,
                ErrorCode::kShape);
  ExpectRefused(AsDevice(two.view()), NewtonOptions{1e-12, 0.0, 10}, workspace,
                ErrorCode::kMemoryAccess, two.view());
  const double inf = std::numeric_limits<double>::infinity();
  const double nan = std::numeric_limits<double>::quiet_NaN();
  for (const double bad : {-1e-12, inf, nan}) {
    ExpectRefused(two.view(), NewtonOptions{bad, 0.0, 10}, workspace,
                  ErrorCode::kInvalidArgument);
    ExpectRefused(two.view(), NewtonOptions{1e-12, bad, 10}, workspace,
                  ErrorCode::kInvalidArgument);
  }
  ExpectRefused(two.view(), NewtonOptions{1e-12, 0.0, -1}, workspace,
                ErrorCode::kInvalidArgument);
  ExpectRefused(two.view(), NewtonOptions{1e-12, 0.0, 11}, workspace,
                ErrorCode::kInvalidArgument);
  // x that is the workspace's own iterate, step or Jacobian memory.
  ExpectRefused(workspace.iterate(), NewtonOptions{1e-12, 0.0, 10}, workspace,
                ErrorCode::kInvalidArgument);
  ExpectRefused(workspace.step(), NewtonOptions{1e-12, 0.0, 10}, workspace,
                ErrorCode::kInvalidArgument);
  const View<double> corner(workspace.jacobian().data() + 2, 2,
                            MemorySpace::kHost);
  Result<VectorView> in_jacobian =
      MakeArrayView(corner, *MakeLayout(*MakeExtents(2), LayoutLeft{}));
  ASSERT_TRUE(in_jacobian.ok());
  ExpectRefused(*in_jacobian, NewtonOptions{1e-12, 0.0, 10}, workspace,
                ErrorCode::kInvalidArgument);
}

TEST(SolveNewton, RefusesAWorkspaceWithoutMemory) {
  algebra_test::HostVector empty = MakeVector({});
  const NewtonWorkspace unmade;
  ExpectRefused(empty.view(), NewtonOptions{1e-12, 0.0, 0}, unmade,
                ErrorCode::kInvalidArgument);
  NewtonWorkspace made = Workspace(2, 10);
  const NewtonWorkspace taken = std::move(made);
  EXPECT_EQ(taken.unknowns(), 2);
  // The moved-from state is what is tested; clang-tidy's static analyzer
  // reports any use of a moved-from object, so it does not see this part.
#ifndef __clang_analyzer__
  // NOLINTNEXTLINE(bugprone-use-after-move)
  ExpectRefused(empty.view(), NewtonOptions{1e-12, 0.0, 0}, made,
                ErrorCode::kInvalidArgument);
#endif
}

// x over memory of the report or the work: refused before any work, with
// a limit the workspace allows (so that only the overlap can refuse it),
// no callback called and every field of the report and the work
// unchanged.
void ExpectOverlapRefused(double* memory, NewtonReport& report,
                          AlgebraWork& work) {
  const NewtonWorkspace workspace = Workspace(1, 10);
  const View<double> elements(memory, 1, MemorySpace::kHost);
  Result<VectorView> x =
      MakeArrayView(elements, *MakeLayout(*MakeExtents(1), LayoutLeft{}));
  ASSERT_TRUE(x.ok());
  const NewtonReport report_before = report;
  const AlgebraWork work_before = work;
  int calls = 0;
  const Status status = SolveNewton(
      [&](const VectorView&, const VectorView&) {
        ++calls;
        return Status::Ok();
      },
      [&](const VectorView&, const MatrixView&) {
        ++calls;
        return Status::Ok();
      },
      *x, NewtonOptions{1e-12, 0.0, 10}, workspace, report, work);
  EXPECT_EQ(status.code(), ErrorCode::kInvalidArgument);
  EXPECT_NE(status.message().find("report or the work"), std::string_view::npos)
      << status.message();
  EXPECT_EQ(calls, 0);
  EXPECT_EQ(report.iterations, report_before.iterations);
  EXPECT_TRUE(SameBits(
      {report.initial_residual_norm, report.residual_norm},
      {report_before.initial_residual_norm, report_before.residual_norm}));
  EXPECT_EQ(report.converged, report_before.converged);
  EXPECT_TRUE(SameWork(work, work_before));
}

TEST(SolveNewton, RefusesXOverTheReportOrTheWork) {
  NewtonReport report;
  report.iterations = 3;
  report.initial_residual_norm = 4.0;
  report.residual_norm = 1.0;
  AlgebraWork work;
  work.linear_solves = 2;
  ExpectOverlapRefused(&report.residual_norm, report, work);
  ExpectOverlapRefused(&report.initial_residual_norm, report, work);
  // The bytes of the first count of the work.
  ExpectOverlapRefused(reinterpret_cast<double*>(&work.residual_evaluations),
                       report, work);
}

TEST(NewtonWorkspace, RefusesNegativeSizesAndAnOverflowingCapacity) {
  EXPECT_EQ(CreateNewtonWorkspace(-1, 5).status().code(), ErrorCode::kShape);
  EXPECT_EQ(CreateNewtonWorkspace(2, -1).status().code(), ErrorCode::kShape);
  EXPECT_EQ(CreateNewtonWorkspace(2, std::numeric_limits<std::int64_t>::max())
                .status()
                .code(),
            ErrorCode::kOverflow);
  Result<NewtonWorkspace> made = CreateNewtonWorkspace(3, 4);
  ASSERT_TRUE(made.ok());
  EXPECT_EQ(made->unknowns(), 3);
  EXPECT_EQ(made->capacity(), 4);
  EXPECT_EQ(made->residual_norms().size(), 5);
  EXPECT_EQ(made->jacobian().extent(0), 3);
  EXPECT_EQ(made->jacobian().extent(1), 3);
}

}  // namespace
}  // namespace imce
