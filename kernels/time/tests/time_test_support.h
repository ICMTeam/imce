// SPDX-License-Identifier: Apache-2.0
// Helpers of the kernels.time tests: host vectors and matrices, the
// problem of family A (docs/mathematics/benchmarks.md, section A) written
// from its formula, and the scalar relaxation u' = -u/eps.
#ifndef IMCE_KERNELS_TIME_TESTS_TIME_TEST_SUPPORT_H_
#define IMCE_KERNELS_TIME_TESTS_TIME_TEST_SUPPORT_H_

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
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

namespace imce::time_test {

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

// A host matrix of rows x columns, zero.
struct HostMatrix {
  Array<double, 2> array;
  [[nodiscard]] MatrixView view() const { return array.view(); }
};

inline HostMatrix MakeMatrix(extent_t rows, extent_t columns) {
  Result<Array<double, 2>> made =
      CreateArray<double>(MemorySpace::kHost, *MakeExtents(rows, columns));
  EXPECT_TRUE(made.ok());
  const MatrixView view = made->view();
  for (index_t r = 0; r < rows; ++r) {
    for (index_t c = 0; c < columns; ++c) {
      view(r, c) = 0.0;
    }
  }
  return HostMatrix{std::move(made).value()};
}

// Problem A: u' = -(u - cos t)/eps - sin t, u(0) = 2, with the exact
// solution u(t) = cos t + exp(-t/eps), and its Jacobian -1/eps.
struct ProblemA {
  double eps = 1.0;

  [[nodiscard]] static double Exact(double t, double eps) {
    return std::cos(t) + std::exp(-t / eps);
  }
  [[nodiscard]] auto Rhs() const {
    return [eps = eps](double t, const VectorView& u, const VectorView& f) {
      f(0) = (-(u(0) - std::cos(t)) / eps) - std::sin(t);
      return Status::Ok();
    };
  }
  [[nodiscard]] auto Jacobian() const {
    return [eps = eps](double, const VectorView&, const MatrixView& j) {
      j(0, 0) = -1.0 / eps;
      return Status::Ok();
    };
  }
};

// The relaxation u' = -u/eps on every element.
struct Relaxation {
  double eps = 1.0;

  [[nodiscard]] auto Rhs() const {
    return [eps = eps](double, const VectorView& u, const VectorView& f) {
      for (index_t i = 0; i < u.size(); ++i) {
        f(i) = -u(i) / eps;
      }
      return Status::Ok();
    };
  }
  [[nodiscard]] auto Jacobian() const {
    return [eps = eps](double, const VectorView& u, const MatrixView& j) {
      for (index_t c = 0; c < u.size(); ++c) {
        for (index_t r = 0; r < u.size(); ++r) {
          j(r, c) = r == c ? -1.0 / eps : 0.0;
        }
      }
      return Status::Ok();
    };
  }
};

// `v` labelled as device memory (the same host bytes), for the refusals.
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

// A Jacobian that must not be called (explicit methods).
inline auto NoJacobian() {
  return [](double, const VectorView&, const MatrixView&) {
    ADD_FAILURE() << "an explicit method called the Jacobian";
    return Status(ErrorCode::kInternal, "no Jacobian");
  };
}

}  // namespace imce::time_test

#endif  // IMCE_KERNELS_TIME_TESTS_TIME_TEST_SUPPORT_H_
