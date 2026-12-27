// SPDX-License-Identifier: Apache-2.0
// Helpers shared by the tests of kernels.mesh.geometry: the documented
// tolerance and threshold written out here (and checked against the header),
// conversion of reference-case arrays to points, and comparisons.
#ifndef IMCE_KERNELS_MESH_GEOMETRY_TESTS_GEOMETRY_TEST_SUPPORT_H_
#define IMCE_KERNELS_MESH_GEOMETRY_TESTS_GEOMETRY_TEST_SUPPORT_H_

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/kernels/mesh/shapes.h"

namespace imce::geometry_test {

// The contract of acceptance A2, written from the acceptance text and the
// header's documentation, not taken from the code.
inline constexpr double kTau = 0x1p-24;
inline constexpr double kTheta = 0x1p-16;
inline constexpr double kMax = 0x1p150;
inline constexpr double kMin = 0x1p-150;
// The documented rounding bound of a computed level of a well-shaped shape,
// rho S with rho = 2^-30 (shapes.h, "Predicates").
inline constexpr double kRho = 0x1p-30;
static_assert(kTau == kGeometryTolerance);
static_assert(kTheta == kGeometryShapeThreshold);
static_assert(kMax == kGeometryMaxMagnitude);
static_assert(kMin == kGeometryMinMagnitude);

// Numbers outside the domain, each refused by every function that takes a
// number: NaN, both infinities, just beyond both ends, the smallest
// subnormal and the largest double.
inline constexpr std::array<double, 9> kOutside = {
    std::numeric_limits<double>::quiet_NaN(),
    std::numeric_limits<double>::infinity(),
    -std::numeric_limits<double>::infinity(),
    0x1p151,
    -0x1p151,
    0x1p-151,
    -0x1p-151,
    std::numeric_limits<double>::denorm_min(),
    std::numeric_limits<double>::max()};

// The value of a result the test expects to be OK.
template <typename T>
T Get(const Result<T>& r) {
  EXPECT_TRUE(r.ok()) << r.status().message();
  return r.ok() ? *r : T{};
}

// The code of a result the test expects to fail.
template <typename T>
ErrorCode Code(const Result<T>& r) {
  return r.ok() ? ErrorCode::kOk : r.status().code();
}

template <std::size_t D>
GeometryPoint<D> P(const double (&a)[3]) {
  GeometryPoint<D> p{};
  for (std::size_t k = 0; k < D; ++k) {
    p[k] = a[k];
  }
  return p;
}

template <std::size_t D>
double MaxAbs(const GeometryPoint<D>& p) {
  double m = 0.0;
  for (const double c : p) {
    m = std::max(m, std::fabs(c));
  }
  return m;
}

// |a - b|_inf <= tol, reported with the case index.
template <std::size_t N>
void ExpectNear(const std::array<double, N>& a, const double* b, double tol,
                const char* what, std::size_t index) {
  for (std::size_t k = 0; k < N; ++k) {
    EXPECT_LE(std::fabs(a[k] - b[k]), tol)
        << what << " case " << index << " component " << k << ": " << a[k]
        << " vs " << b[k];
  }
}

}  // namespace imce::geometry_test

#endif  // IMCE_KERNELS_MESH_GEOMETRY_TESTS_GEOMETRY_TEST_SUPPORT_H_
