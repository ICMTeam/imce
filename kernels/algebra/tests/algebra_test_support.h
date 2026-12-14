// SPDX-License-Identifier: Apache-2.0
// Helpers of the kernels.algebra tests: host vectors and matrices made from
// values, views of host memory labelled as device memory (for the refusals,
// which never touch it), and the relative error of a vector.
#ifndef IMCE_KERNELS_ALGEBRA_TESTS_ALGEBRA_TEST_SUPPORT_H_
#define IMCE_KERNELS_ALGEBRA_TESTS_ALGEBRA_TEST_SUPPORT_H_

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <utility>
#include <vector>

#include "imce/foundation/array/array.h"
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
#include "imce/kernels/algebra/newton.h"
#include "imce/kernels/algebra/work.h"

namespace imce::algebra_test {

// A host vector holding `values`.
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

// A host matrix of `rows` (each of the same length), stored column by
// column (LayoutLeft) or row by row (LayoutRight).
struct HostMatrix {
  Array<double, 2> array;
  [[nodiscard]] MatrixView view() const { return array.view(); }
};

template <typename Kind = LayoutLeft>
HostMatrix MakeMatrix(const std::vector<std::vector<double>>& rows,
                      Kind kind = {}) {
  const auto m = static_cast<extent_t>(rows.size());
  const auto n = static_cast<extent_t>(rows.empty() ? 0 : rows[0].size());
  Result<Array<double, 2>> made =
      CreateArray<double>(MemorySpace::kHost, *MakeExtents(m, n), kind);
  EXPECT_TRUE(made.ok());
  const MatrixView view = made->view();
  for (index_t i = 0; i < m; ++i) {
    for (index_t j = 0; j < n; ++j) {
      view(i, j) =
          rows[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)];
    }
  }
  return HostMatrix{std::move(made).value()};
}

inline std::vector<std::vector<double>> Rows(const MatrixView& a) {
  std::vector<std::vector<double>> rows;
  for (index_t i = 0; i < a.extent(0); ++i) {
    rows.emplace_back();
    for (index_t j = 0; j < a.extent(1); ++j) {
      rows.back().push_back(a(i, j));
    }
  }
  return rows;
}

// A view of the memory of `v` that says it is in device memory.
inline VectorView AsDevice(const VectorView& v) {
  const View<double> memory(v.data(), v.layout().required_span(),
                            MemorySpace::kDevice);
  Result<VectorView> view = MakeArrayView(memory, v.layout());
  EXPECT_TRUE(view.ok());
  return *view;
}

inline MatrixView AsDevice(const MatrixView& a) {
  const View<double> memory(a.data(), a.layout().required_span(),
                            MemorySpace::kDevice);
  Result<MatrixView> view = MakeArrayView(memory, a.layout());
  EXPECT_TRUE(view.ok());
  return *view;
}

// max |got - reference| / max |reference| (|got - reference| alone when
// the reference is 0); infinity when an element of `got` is not finite.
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

// Whether two vectors hold the same bits (NaN payloads included).
inline bool SameBits(const std::vector<double>& a,
                     const std::vector<double>& b) {
  return a.size() == b.size() &&
         (a.empty() ||
          std::memcmp(a.data(), b.data(), a.size() * sizeof(double)) == 0);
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

}  // namespace imce::algebra_test

#endif  // IMCE_KERNELS_ALGEBRA_TESTS_ALGEBRA_TEST_SUPPORT_H_
