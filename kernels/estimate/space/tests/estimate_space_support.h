// SPDX-License-Identifier: Apache-2.0
// Helpers of the kernels.estimate.space tests: host vectors and the exact
// value of an upward-rounded result.
#ifndef IMCE_KERNELS_ESTIMATE_SPACE_TESTS_ESTIMATE_SPACE_SUPPORT_H_
#define IMCE_KERNELS_ESTIMATE_SPACE_TESTS_ESTIMATE_SPACE_SUPPORT_H_

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/estimate/spatial_work.h"
#include "imce/kernels/quadrature/rule.h"

namespace imce::estimate_space_test {

// A rank-1 view of `memory` (a vector the test owns), labelled `space`.
inline ArrayView<double, 1> ViewOf(std::vector<double>& memory,
                                   MemorySpace space = MemorySpace::kHost) {
  const auto size = static_cast<extent_t>(memory.size());
  const View<double> elements(memory.data(), size, space);
  Result<ArrayView<double, 1>> view =
      MakeArrayView(elements, *MakeLayout(*MakeExtents(size), LayoutLeft{}));
  EXPECT_TRUE(view.ok());
  return *view;
}

// The value of an optional the test expects to be present (NaN, and a
// failure, when it is not).
inline double Value(const std::optional<double>& value) {
  EXPECT_TRUE(value.has_value());
  return value.value_or(std::nan(""));
}

// Each upward-rounded operation adds at most two units in the last place
// (one for rounding to nearest, one for the step up); the estimators chain
// at most eight, so a result is within this relative distance above its
// exact value.
constexpr double kUpwardSlack = 32.0 * 0x1p-52;

// Expects `computed` at least `exact` and at most kUpwardSlack above it.
inline void ExpectRoundedUp(double computed, long double exact) {
  EXPECT_GE(static_cast<long double>(computed), exact);
  EXPECT_LE(static_cast<long double>(computed),
            exact * (1.0L + static_cast<long double>(kUpwardSlack)))
      << "computed " << computed << " exact " << static_cast<double>(exact);
}

// The two-point flux system of the scheme of kernels.space on N uniform
// cells of [0, 1], written here from its documented formulas
// (elliptic.h): the conductance k_i = 1 / int_cell 1/a and the load
// F_i = int_{m_{i-1}}^{m_i} f, each half cell by the Gauss-Legendre rule of
// `points` points. The solver assembles the same system in its own code;
// the two differ only by the rounding of the sums.
struct TwoPointSystem {
  std::vector<double> conductances;
  std::vector<double> loads;  // N + 1 values; the end ones are 0
};

template <class A, class F>
TwoPointSystem AssembleTwoPoint(extent_t cells, const A& coefficient,
                                const F& source, int points = 4) {
  const Result<QuadratureRule> rule = MakeGaussLegendreRule(points);
  EXPECT_TRUE(rule.ok());
  const auto integrate = [&rule](const auto& f, double from, double to) {
    const double half = 0.5 * (to - from);
    double sum = 0.0;
    for (int j = 0; j < rule->points(); ++j) {
      sum += rule->weight(j) * f(from + half + (half * rule->node(j)));
    }
    return half * sum;
  };
  const auto n = static_cast<std::size_t>(cells);
  const double h = 1.0 / static_cast<double>(cells);
  TwoPointSystem system{std::vector<double>(n), std::vector<double>(n + 1)};
  for (std::size_t i = 0; i < n; ++i) {
    const double left = static_cast<double>(i) * h;
    system.conductances[i] =
        1.0 / integrate([&](double x) { return 1.0 / coefficient(x); }, left,
                        left + h);
  }
  for (std::size_t i = 1; i < n; ++i) {
    const double node = static_cast<double>(i) * h;
    system.loads[i] = integrate(source, node - (0.5 * h), node) +
                      integrate(source, node, node + (0.5 * h));
  }
  return system;
}

// Work counters that are all non-zero and distinct, for checking that a
// refusal leaves every counter unchanged.
inline SpatialEstimateWork SeededWork() {
  SpatialEstimateWork work;
  work.observations = 11;
  work.observed_values = 12;
  work.assessments = 13;
  work.unavailable = 14;
  work.residuals = 15;
  work.algebraic_bounds = 16;
  work.model_error_bounds = 17;
  return work;
}

// Expects every counter of `work` equal to that of `before`.
inline void ExpectSameWork(const SpatialEstimateWork& work,
                           const SpatialEstimateWork& before) {
  EXPECT_EQ(work.observations, before.observations);
  EXPECT_EQ(work.observed_values, before.observed_values);
  EXPECT_EQ(work.assessments, before.assessments);
  EXPECT_EQ(work.unavailable, before.unavailable);
  EXPECT_EQ(work.residuals, before.residuals);
  EXPECT_EQ(work.algebraic_bounds, before.algebraic_bounds);
  EXPECT_EQ(work.model_error_bounds, before.model_error_bounds);
}

}  // namespace imce::estimate_space_test

#endif  // IMCE_KERNELS_ESTIMATE_SPACE_TESTS_ESTIMATE_SPACE_SUPPORT_H_
