// SPDX-License-Identifier: Apache-2.0
// Device-resident PCG, GMRES and BiCGSTAB agree with the host
// (CTX-K-KRYLOV A2), for float and double.
//
// In a CUDA build this file is compiled by nvcc (tests/cuda/device_test.cu,
// IMCE_KRYLOV_REQUIRE_DEVICE) and requires the device: the matrices of
// krylov_test_support.h (n = 64) and the Jacobi preconditioner are
// SparseOperator objects in device memory, b and x are device arrays, and
// every vector operation and inner product of the solve runs on the device.
// Each case is solved once with everything in host memory and once with
// everything in device memory, from x = 0 with the relative criterion
// (tau_r = 1e-10 double, 1e-4 float):
// - PCG on kSpd with no preconditioner and with Jacobi on the left;
// - GMRES(20) on kNonsymmetric with no preconditioner and with Jacobi on
//   the right;
// - BiCGSTAB on kNonsymmetric with no preconditioner and with Jacobi on
//   the left.
// The stated bound: both solves converge, each reports the threshold
// theta = tau_r ||b||_2 the test computes (CheckThreshold), each solution
// passes CheckSolution() with that theta (its residual R meets it up to
// the rounding of its evaluation, and its error is at most
// ||A^{-1}|| R), and the two
// solutions differ by at most
//   ||x_device - x_host||_2 <= bound(A^{-1}) (R_device + R_host)(1 + 2^-40),
// with the closed-form bound of ||A^{-1}||_2 of krylov_test_support.h (the
// device sums in another order, so the iterates differ by rounding).
//
// In any other build the device is refused: a solve whose operator and
// vectors are in device memory returns kUnavailable without calling the
// operator.
#include <gtest/gtest.h>

#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas_options.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/algebra/krylov.h"
#include "imce/kernels/algebra/matrix_operators.h"
#include "krylov_test_support.h"

namespace imce {
namespace {

using internal_krylov_test::CheckSolution;
using internal_krylov_test::CheckThreshold;
using internal_krylov_test::Fetch;
using internal_krylov_test::InverseBound;
using internal_krylov_test::Jacobi;
using internal_krylov_test::Kind;
using internal_krylov_test::MethodName;
using internal_krylov_test::OperatorOf;
using internal_krylov_test::Problem;
using internal_krylov_test::ResidualOf;
using internal_krylov_test::RightHandSide;
using internal_krylov_test::Solution;
using internal_krylov_test::Sparse;
using internal_krylov_test::Vector;

constexpr index_t kOrder = 64;

template <class T>
class KrylovDevice : public ::testing::Test {};
TYPED_TEST_SUITE(KrylovDevice, internal_krylov_test::ScalarTypes);

template <class T>
double Relative() {
  return std::same_as<T, float> ? 1e-4 : 1e-10;
}

struct DeviceCase {
  KrylovMethod method;
  Kind kind;
  int side;  // 0 none, 1 Jacobi left, 2 Jacobi right
};

// Solves the case in `space`; returns x, and the report through `report`.
template <class T>
std::vector<double> SolveIn(const DeviceCase& c, MemorySpace space,
                            KrylovReport& report) {
  const Sparse a = Problem(c.kind, kOrder);
  const std::vector<double> b = RightHandSide(a, Solution(kOrder));
  const SparseOperator<T> op = OperatorOf<T>(a, space);
  const SparseOperator<T> jacobi = OperatorOf<T>(Jacobi(a), space);
  Array<T, 1> bv = Vector<T>(b, space);
  Array<T, 1> x = Vector<T>(std::vector<double>(kOrder, 0.0), space);
  KrylovOptions<T> options;
  options.method = c.method;
  options.relative_tolerance = Relative<T>();
  options.restart = 20;
  options.max_iterations = 5000;
  if (c.side == 1) {
    options.left = &jacobi;
  } else if (c.side == 2) {
    options.right = &jacobi;
  }
  const Status status =
      SolveKrylov<T>(op, bv.view(), x.view(), options, report);
  EXPECT_TRUE(status.ok()) << status.message();
  return Fetch(x);
}

TYPED_TEST(KrylovDevice, AgreesWithTheHost) {
  using T = TypeParam;
  if (!internal_krylov_test::kDeviceBuild) {
    // The device is refused: an operator and vectors labelled device
    // memory (never dereferenced), and no application.
    std::int64_t calls = 0;
    auto device = MakeCallbackOperator<T>(
        kOrder, kOrder, MemorySpace::kDevice,
        [&calls](Transpose, const ReadOnlyArrayView<T, 1>&,
                 const ArrayView<T, 1>&) noexcept {
          ++calls;
          return Status::Ok();
        });
    ASSERT_TRUE(device.ok());
    std::vector<T> memory(2 * kOrder, T{1});
    const Layout<1> layout = *MakeLayout(*MakeExtents(kOrder), LayoutLeft{});
    const ArrayView<T, 1> b = *MakeArrayView(
        View<T>(memory.data(), kOrder, MemorySpace::kDevice), layout);
    const ArrayView<T, 1> x = *MakeArrayView(
        View<T>(memory.data() + kOrder, kOrder, MemorySpace::kDevice), layout);
    for (KrylovMethod method :
         {KrylovMethod::kPcg, KrylovMethod::kGmres, KrylovMethod::kBicgstab}) {
      KrylovOptions<T> options;
      options.method = method;
      KrylovReport report;
      EXPECT_EQ(SolveKrylov<T>(*device, b, x, options, report).code(),
                ErrorCode::kUnavailable);
    }
    EXPECT_EQ(calls, 0);
    return;
  }
  const std::vector<DeviceCase> cases{
      {KrylovMethod::kPcg, Kind::kSpd, 0},
      {KrylovMethod::kPcg, Kind::kSpd, 1},
      {KrylovMethod::kGmres, Kind::kNonsymmetric, 0},
      {KrylovMethod::kGmres, Kind::kNonsymmetric, 2},
      {KrylovMethod::kBicgstab, Kind::kNonsymmetric, 0},
      {KrylovMethod::kBicgstab, Kind::kNonsymmetric, 1}};
  for (const DeviceCase& c : cases) {
    SCOPED_TRACE(MethodName(c.method) + " side " + std::to_string(c.side));
    const Sparse a = Problem(c.kind, kOrder);
    const std::vector<double> exact = Solution(kOrder);
    const std::vector<double> b = RightHandSide(a, exact);
    KrylovReport host_report;
    KrylovReport device_report;
    const std::vector<double> host =
        SolveIn<T>(c, MemorySpace::kHost, host_report);
    const std::vector<double> device =
        SolveIn<T>(c, MemorySpace::kDevice, device_report);
    EXPECT_EQ(host_report.outcome, KrylovOutcome::kConverged);
    EXPECT_EQ(device_report.outcome, KrylovOutcome::kConverged);
    // theta from the tolerances and b (not from the reports, which are
    // checked against it separately).
    const double tau_r = Relative<T>();
    EXPECT_TRUE(CheckThreshold(host_report.threshold, b, tau_r, 0.0));
    EXPECT_TRUE(CheckThreshold(device_report.threshold, b, tau_r, 0.0));
    EXPECT_TRUE(CheckSolution<T>(a, c.kind, b, host, exact, tau_r, 0.0));
    EXPECT_TRUE(CheckSolution<T>(a, c.kind, b, device, exact, tau_r, 0.0));
    const long double r_host = ResidualOf(a, b, host).r;
    const long double r_device = ResidualOf(a, b, device).r;
    long double dd = 0.0L;
    for (std::size_t i = 0; i < host.size(); ++i) {
      const long double d = static_cast<long double>(device[i]) -
                            static_cast<long double>(host[i]);
      dd += d * d;
    }
    EXPECT_LE(std::sqrt(dd),
              static_cast<long double>(InverseBound(c.kind, kOrder)) *
                  (r_device + r_host) * (1.0L + 0x1p-40L));
  }
}

}  // namespace
}  // namespace imce
