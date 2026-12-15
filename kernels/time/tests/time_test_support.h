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
#include "imce/kernels/algebra/work.h"
#include "imce/kernels/time/method.h"
#include "imce/kernels/time/step.h"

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
    return [eps = eps](double t, const VectorView& u,
                       const VectorView& f) noexcept {
      f(0) = (-(u(0) - std::cos(t)) / eps) - std::sin(t);
      return Status::Ok();
    };
  }
  [[nodiscard]] auto Jacobian() const {
    return
        [eps = eps](double, const VectorView&, const MatrixView& j) noexcept {
          j(0, 0) = -1.0 / eps;
          return Status::Ok();
        };
  }
};

// The relaxation u' = -u/eps on every element.
struct Relaxation {
  double eps = 1.0;

  [[nodiscard]] auto Rhs() const {
    return
        [eps = eps](double, const VectorView& u, const VectorView& f) noexcept {
          for (index_t i = 0; i < u.size(); ++i) {
            f(i) = -u(i) / eps;
          }
          return Status::Ok();
        };
  }
  [[nodiscard]] auto Jacobian() const {
    return
        [eps = eps](double, const VectorView& u, const MatrixView& j) noexcept {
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

// The amplification factor of one step on u' = -u/eps, r = dt/eps, as
// docs/mathematics/benchmarks.md (section A) states it; written here so
// that no expected value comes from the code under test.
inline double ExpectedFactor(OdeMethod method, double r) {
  switch (method) {
    case OdeMethod::kForwardEuler:
      return 1.0 - r;
    case OdeMethod::kBackwardEuler:
      return 1.0 / (1.0 + r);
    case OdeMethod::kHeunEuler21:
      return 1.0 - r + (0.5 * r * r);
  }
  ADD_FAILURE() << "unknown method";
  return std::nan("");
}

// The stability predicate as stated: an explicit method needs
// dt < 2 eps, backward Euler takes every dt > 0.
inline bool ExpectedStable(OdeMethod method, double step, double eps) {
  return method == OdeMethod::kBackwardEuler || step < 2.0 * eps;
}

// Every counter of the work, the algebra's included, is zero.
inline bool NoWork(const TimeWork& work) {
  const AlgebraWork& a = work.algebra;
  return work.rhs_evaluations == 0 && work.jacobian_evaluations == 0 &&
         work.steps == 0 && work.rejected_steps == 0 &&
         work.failed_steps == 0 && a.residual_evaluations == 0 &&
         a.jacobian_evaluations == 0 && a.linear_solves == 0 &&
         a.linear_unknowns == 0 && a.newton_iterations == 0 &&
         a.nonlinear_solves == 0 && a.failed_nonlinear_solves == 0;
}

// A record of fixed capacity that a noexcept callback can append to
// without allocating; Items() gives what was added.
template <typename T>
struct Record {
  std::vector<T> items;
  std::size_t count = 0;
  bool overflowed = false;

  explicit Record(std::size_t capacity) : items(capacity) {}
  void Add(const T& item) noexcept {
    if (count < items.size()) {
      items[count] = item;
      ++count;
    } else {
      overflowed = true;
    }
  }
  [[nodiscard]] std::vector<T> Items() const {
    EXPECT_FALSE(overflowed);
    return {items.begin(), items.begin() + static_cast<std::ptrdiff_t>(count)};
  }
};

// A value of OdeMethod that names no method, as a caller could pass.
inline OdeMethod NoMethod() {
  // Out of range on purpose: the refusal of such a value is under test.
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  return static_cast<OdeMethod>(3);
}

// A Jacobian that must not be called (explicit methods).
inline auto NoJacobian() {
  return [](double, const VectorView&, const MatrixView&) noexcept {
    ADD_FAILURE() << "an explicit method called the Jacobian";
    return Status(ErrorCode::kInternal, "no Jacobian");
  };
}

}  // namespace imce::time_test

#endif  // IMCE_KERNELS_TIME_TESTS_TIME_TEST_SUPPORT_H_
