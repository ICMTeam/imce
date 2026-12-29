// SPDX-License-Identifier: Apache-2.0
// Helpers of the kernels.algebra nonlinear tests: host vectors made from
// values, views of host memory labelled as device memory (for refusals,
// which never touch it), bit-for-bit comparisons of vectors, reports and
// work, and errors measured against references.
#ifndef IMCE_KERNELS_ALGEBRA_NONLINEAR_TESTS_NONLINEAR_TEST_SUPPORT_H_
#define IMCE_KERNELS_ALGEBRA_NONLINEAR_TESTS_NONLINEAR_TEST_SUPPORT_H_

#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <utility>
#include <vector>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas1.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/algebra/nonlinear.h"
#include "imce/kernels/algebra/work.h"

namespace imce::nonlinear_test {

// A host vector holding values.
struct HostVector {
  Array<double, 1> array;
  [[nodiscard]] VectorView view() const { return array.view(); }
};

inline HostVector MakeVector(const std::vector<double>& values) {
  Result<Array<double, 1>> made = CreateArray<double>(
      MemorySpace::kHost, *MakeExtents(static_cast<extent_t>(values.size())));
  EXPECT_TRUE(made.ok());
  const VectorView view = made->view();
  for (std::size_t i = 0; i < values.size(); ++i) {
    view(static_cast<index_t>(i)) = values[i];
  }
  return HostVector{std::move(made).value()};
}

inline std::vector<double> Values(const VectorView& v) {
  std::vector<double> values;
  values.reserve(static_cast<std::size_t>(v.size()));
  for (index_t i = 0; i < v.size(); ++i) {
    values.push_back(v(i));
  }
  return values;
}

// A view of the memory of v that says it is in device memory.
inline VectorView AsDevice(const VectorView& v) {
  const View<double> memory(v.data(), v.layout().required_span(),
                            MemorySpace::kDevice);
  Result<VectorView> view = MakeArrayView(memory, v.layout());
  EXPECT_TRUE(view.ok());
  return *view;
}

// Whether two vectors hold the same bits (NaN payloads included).
inline bool SameBits(const std::vector<double>& a,
                     const std::vector<double>& b) {
  return a.size() == b.size() &&
         (a.empty() ||
          std::memcmp(a.data(), b.data(), a.size() * sizeof(double)) == 0);
}

inline bool SameBits(double a, double b) {
  return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b);
}

// max |got - reference| / max |reference| (the difference alone for a zero
// reference); infinity when an element of got is not finite.
inline double RelativeError(const std::vector<double>& got,
                            const std::vector<double>& reference) {
  EXPECT_EQ(got.size(), reference.size());
  double difference = 0.0;
  double scale = 0.0;
  for (std::size_t i = 0; i < got.size() && i < reference.size(); ++i) {
    if (!std::isfinite(got[i])) {
      return std::numeric_limits<double>::infinity();
    }
    difference = std::max(difference, std::fabs(got[i] - reference[i]));
    scale = std::max(scale, std::fabs(reference[i]));
  }
  return scale == 0.0 ? difference : difference / scale;
}

inline bool SameWork(const AlgebraWork& a, const AlgebraWork& b) {
  return a.residual_evaluations == b.residual_evaluations &&
         a.jacobian_evaluations == b.jacobian_evaluations &&
         a.linear_solves == b.linear_solves &&
         a.linear_unknowns == b.linear_unknowns &&
         a.newton_iterations == b.newton_iterations &&
         a.nonlinear_solves == b.nonlinear_solves &&
         a.failed_nonlinear_solves == b.failed_nonlinear_solves;
}

// Every field of two reports, doubles compared bit for bit.
inline bool SameReport(const NonlinearReport& a, const NonlinearReport& b) {
  return a.outcome == b.outcome && a.iterations == b.iterations &&
         a.residual_evaluations == b.residual_evaluations &&
         a.jacobian_evaluations == b.jacobian_evaluations &&
         a.rejected_steps == b.rejected_steps &&
         a.linear_solves == b.linear_solves &&
         a.linear_iterations == b.linear_iterations &&
         a.jacobian_products == b.jacobian_products &&
         a.preconditioner_applications == b.preconditioner_applications &&
         a.inexact_linear_solves == b.inexact_linear_solves &&
         SameBits(a.threshold, b.threshold) &&
         SameBits(a.initial_residual_norm, b.initial_residual_norm) &&
         SameBits(a.residual_norm, b.residual_norm) &&
         SameBits(a.step_norm, b.step_norm);
}

// A report whose every field differs from a fresh one, to observe that a
// refusal writes nothing.
inline NonlinearReport MarkedReport() {
  NonlinearReport report;
  report.outcome = NonlinearOutcome::kStagnation;
  report.iterations = 7;
  report.residual_evaluations = 11;
  report.jacobian_evaluations = 13;
  report.rejected_steps = 17;
  report.linear_solves = 29;
  report.linear_iterations = 19;
  report.jacobian_products = 31;
  report.preconditioner_applications = 37;
  report.inexact_linear_solves = 23;
  report.threshold = 0.25;
  report.initial_residual_norm = 0.5;
  report.residual_norm = 0.125;
  report.step_norm = 2.0;
  return report;
}

inline AlgebraWork MarkedWork() {
  AlgebraWork work;
  work.residual_evaluations = 3;
  work.jacobian_evaluations = 5;
  work.linear_solves = 7;
  work.linear_unknowns = 9;
  work.newton_iterations = 11;
  work.nonlinear_solves = 13;
  work.failed_nonlinear_solves = 15;
  return work;
}

}  // namespace imce::nonlinear_test

#endif  // IMCE_KERNELS_ALGEBRA_NONLINEAR_TESTS_NONLINEAR_TEST_SUPPORT_H_
