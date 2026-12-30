// SPDX-License-Identifier: Apache-2.0
// Helpers of the kernels.optimize tests: host vectors made from values,
// views labelled as device memory (for refusals, which never touch them),
// bit-for-bit comparisons of vectors and reports, and the test problems
// with their derivatives written out by hand (the tests evaluate them
// themselves to check optimality, independently of the minimisers).
#ifndef IMCE_KERNELS_OPTIMIZE_TESTS_OPTIMIZE_TEST_SUPPORT_H_
#define IMCE_KERNELS_OPTIMIZE_TESTS_OPTIMIZE_TEST_SUPPORT_H_

#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <utility>
#include <vector>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/optimize/optimize.h"

namespace imce::optimize_test {

using Vector = ArrayView<double, 1>;
using Matrix = ArrayView<double, 2>;

// A host vector holding values.
struct HostVector {
  Array<double, 1> array;
  [[nodiscard]] Vector view() const { return array.view(); }
};

inline HostVector MakeVector(const std::vector<double>& values) {
  Result<Array<double, 1>> made = CreateArray<double>(
      MemorySpace::kHost, *MakeExtents(static_cast<extent_t>(values.size())));
  EXPECT_TRUE(made.ok());
  const Vector view = made->view();
  for (std::size_t i = 0; i < values.size(); ++i) {
    view(static_cast<index_t>(i)) = values[i];
  }
  return HostVector{std::move(made).value()};
}

inline std::vector<double> Values(const Vector& v) {
  std::vector<double> values;
  values.reserve(static_cast<std::size_t>(v.size()));
  for (index_t i = 0; i < v.size(); ++i) {
    values.push_back(v(i));
  }
  return values;
}

// A view of the memory of v that says it is in device memory.
inline Vector AsDevice(const Vector& v) {
  const View<double> memory(v.data(), v.layout().required_span(),
                            MemorySpace::kDevice);
  Result<Vector> view = MakeArrayView(memory, v.layout());
  EXPECT_TRUE(view.ok());
  return *view;
}

// A view of n doubles at `data` (host memory).
inline Vector ViewAt(double* data, extent_t n) {
  const View<double> memory(data, n, MemorySpace::kHost);
  Result<Vector> view = MakeArrayView(memory, *MakeLayout(*MakeExtents(n)));
  EXPECT_TRUE(view.ok());
  return *view;
}

inline bool SameBits(double a, double b) {
  return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b);
}

inline bool SameBits(const std::vector<double>& a,
                     const std::vector<double>& b) {
  return a.size() == b.size() &&
         (a.empty() ||
          std::memcmp(a.data(), b.data(), a.size() * sizeof(double)) == 0);
}

// Field-by-field comparison of two reports (doubles bit for bit).
inline void ExpectSameReport(const OptimizeReport& a, const OptimizeReport& b) {
  EXPECT_EQ(a.outcome, b.outcome);
  EXPECT_EQ(a.iterations, b.iterations);
  EXPECT_EQ(a.inner_iterations, b.inner_iterations);
  EXPECT_EQ(a.objective_evaluations, b.objective_evaluations);
  EXPECT_EQ(a.derivative_evaluations, b.derivative_evaluations);
  EXPECT_EQ(a.constraint_evaluations, b.constraint_evaluations);
  EXPECT_EQ(a.constraint_jacobian_evaluations,
            b.constraint_jacobian_evaluations);
  EXPECT_EQ(a.rejected_steps, b.rejected_steps);
  EXPECT_EQ(a.skipped_updates, b.skipped_updates);
  EXPECT_EQ(a.restarts, b.restarts);
  EXPECT_EQ(a.hessian_shifts, b.hessian_shifts);
  EXPECT_EQ(a.shrinks, b.shrinks);
  EXPECT_TRUE(SameBits(a.objective, b.objective));
  EXPECT_TRUE(SameBits(a.initial_optimality, b.initial_optimality));
  EXPECT_TRUE(SameBits(a.optimality, b.optimality));
  EXPECT_TRUE(SameBits(a.threshold, b.threshold));
  EXPECT_TRUE(SameBits(a.constraint_violation, b.constraint_violation));
  EXPECT_TRUE(SameBits(a.penalty, b.penalty));
}

// A report whose every field differs from a fresh one, to show that a
// refusal leaves it alone.
inline OptimizeReport SentinelReport() {
  OptimizeReport r;
  r.outcome = OptimizeOutcome::kPenaltyLimit;
  r.iterations = 11;
  r.inner_iterations = 12;
  r.objective_evaluations = 13;
  r.derivative_evaluations = 14;
  r.constraint_evaluations = 15;
  r.constraint_jacobian_evaluations = 16;
  r.rejected_steps = 17;
  r.skipped_updates = 18;
  r.restarts = 19;
  r.hessian_shifts = 20;
  r.shrinks = 21;
  r.objective = 22.5;
  r.initial_optimality = 23.5;
  r.optimality = 24.5;
  r.threshold = 25.5;
  r.constraint_violation = 26.5;
  r.penalty = 27.5;
  return r;
}

inline double MaxNorm(const std::vector<double>& v) {
  double m = 0.0;
  for (const double e : v) {
    if (!std::isfinite(e)) {
      return std::nan("");
    }
    m = std::max(m, std::fabs(e));
  }
  return m;
}

inline double MaxDifference(const std::vector<double>& a,
                            const std::vector<double>& b) {
  double m = 0.0;
  for (std::size_t i = 0; i < a.size(); ++i) {
    const double d = std::fabs(a[i] - b[i]);
    if (!std::isfinite(d)) {
      return std::nan("");
    }
    m = std::max(m, d);
  }
  return m;
}

// The Status the failing callbacks of the tests return: every field set,
// so that returning it "unchanged" is checked field by field.
inline Status CallbackError(ErrorCode code, std::string_view message) {
  return Status(code, message, "optimize-test", 4242);
}

inline void ExpectSameStatus(const Status& actual, const Status& expected) {
  EXPECT_EQ(actual.code(), expected.code());
  EXPECT_EQ(actual.message(), expected.message());
  EXPECT_EQ(actual.provider(), expected.provider());
  EXPECT_EQ(actual.native_code(), expected.native_code());
}

// The accepted iterates of a run, found independently of a failing run:
// step j is a run limited to j iterations, with the number of calls of one
// callback it made (the calls up to and including the acceptance of x_j)
// and its iterate (and multipliers, if any).
struct Accepted {
  std::int64_t calls = 0;
  std::vector<double> x;
  std::vector<double> lambda;
};

// Steps j = 0, ..., last of `run(j)`.
template <typename Run>
std::vector<Accepted> AcceptedSteps(Run run, std::int64_t last) {
  std::vector<Accepted> steps;
  for (std::int64_t j = 0; j <= last; ++j) {
    steps.push_back(run(j));
  }
  return steps;
}

// The iterations a run whose k-th call of that callback fails completes:
// the largest j whose step made fewer than k calls, or -1 (x_0 not even
// accepted) when there is none.
inline std::int64_t CompletedBefore(const std::vector<Accepted>& steps,
                                    std::int64_t k) {
  std::int64_t completed = -1;
  for (std::size_t j = 0; j < steps.size(); ++j) {
    if (steps[j].calls < k) {
      completed = static_cast<std::int64_t>(j);
    }
  }
  return completed;
}

// ---------------------------------------------------------------------
// Test problems. Each evaluates its value and gradient from the formula,
// counts its calls, and can be told to fail or return NaN at one call.

// The convex quadratic f = 1/2 (x - x*)^T A (x - x*) with
// A = [[4, 1], [1, 3]] and x* = (1/11, 7/11) (as doubles; A x* = (1, 2) in
// exact arithmetic), whose minimiser is x* and minimum 0: f is written
// around x* so that its decreases stay resolvable near x* (optimize.h).
struct Quadratic {
  std::int64_t calls = 0;
  std::int64_t fail_at = -1;  // the call (from 1) that fails, or -1
  std::int64_t nan_at = -1;   // the call (from 1) that returns NaN, or -1

  static void Evaluate(const std::vector<double>& x, double& value,
                       std::vector<double>& g) {
    const double d0 = x[0] - (1.0 / 11.0);
    const double d1 = x[1] - (7.0 / 11.0);
    g = {(4.0 * d0) + d1, d0 + (3.0 * d1)};
    value = 0.5 * (4.0 * d0 * d0 + 2.0 * d0 * d1 + 3.0 * d1 * d1);
  }

  Status operator()(const Vector& x, double& value, const Vector& gradient) {
    ++calls;
    if (calls == fail_at) {
      return CallbackError(ErrorCode::kConfiguration, "the quadratic failed");
    }
    std::vector<double> g;
    Evaluate(Values(x), value, g);
    gradient(0) = g[0];
    gradient(1) = g[1];
    if (calls == nan_at) {
      value = std::nan("");
    }
    return Status::Ok();
  }
};

// The Rosenbrock function f = 100 (y - x^2)^2 + (1 - x)^2, minimiser
// (1, 1), with its Hessian.
struct Rosenbrock {
  std::int64_t calls = 0;
  std::int64_t hessian_calls = 0;
  std::int64_t fail_at = -1;

  static void Evaluate(const std::vector<double>& x, double& value,
                       std::vector<double>& g) {
    const double a = x[1] - (x[0] * x[0]);
    const double b = 1.0 - x[0];
    value = (100.0 * a * a) + (b * b);
    g = {(-400.0 * x[0] * a) - (2.0 * b), 200.0 * a};
  }

  Status operator()(const Vector& x, double& value, const Vector& gradient) {
    ++calls;
    if (calls == fail_at) {
      return CallbackError(ErrorCode::kConfiguration, "rosenbrock failed");
    }
    std::vector<double> g;
    Evaluate(Values(x), value, g);
    gradient(0) = g[0];
    gradient(1) = g[1];
    return Status::Ok();
  }

  Status Hessian(const Vector& x, const Matrix& h) {
    ++hessian_calls;
    h(0, 0) = (1200.0 * x(0) * x(0)) - (400.0 * x(1)) + 2.0;
    h(0, 1) = -400.0 * x(0);
    h(1, 0) = -400.0 * x(0);
    h(1, 1) = 200.0;
    return Status::Ok();
  }
};

inline double RosenbrockGradientNorm(const std::vector<double>& x) {
  double value = 0.0;
  std::vector<double> g;
  Rosenbrock::Evaluate(x, value, g);
  return MaxNorm(g);
}

}  // namespace imce::optimize_test

#endif  // IMCE_KERNELS_OPTIMIZE_TESTS_OPTIMIZE_TEST_SUPPORT_H_
