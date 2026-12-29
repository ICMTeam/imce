// SPDX-License-Identifier: Apache-2.0
// The refusals of the preconditioners (CTX-K-PRECOND), for float and
// double. Each refusal is checked by its own call, after which the status
// code, the complete report (a sentinel) and the matrix values (bit
// patterns) are compared:
// - every factory of a CSR matrix: a matrix that is not square (kShape);
// - MakeBlockJacobi: block orders 0, -1 and kMaxBlockJacobiSize + 1
//   (kInvalidArgument); 1 and kMaxBlockJacobiSize accepted;
// - MakeSsor: omega 0, -0, 2, 5/2, -1, NaN, +-infinity, the smallest
//   subnormal, and below and above the numeric domain (2^-501, 2^501 for
//   double; 2^-61, 2^61 for float) (kInvalidArgument); the domain's lower
//   edge (2^-500 or 2^-60), 1 and the largest value below 2 accepted;
// - MakeIlut: drop tolerances -1, -2^-500 (or -2^-60), NaN, +-infinity,
//   the smallest subnormal, 2^-501 and 2^501 (2^-61 and 2^61), and a fill
//   of -1 (kInvalidArgument); tolerances 0, -0, the domain's edges and a
//   fill of 0 and of the largest int64 accepted;
// - MakeChebyshev: an operator in device memory (kMemoryAccess), one that
//   is not square (kShape); lambda_min 0, -0, -1, NaN, +-infinity, outside
//   the domain; lambda_max equal to and below lambda_min, NaN, infinity,
//   outside the domain; degrees 0, -1 and kMaxChebyshevDegree + 1
//   (kInvalidArgument); the domain's edges as bounds and degrees 1 and
//   kMaxChebyshevDegree accepted; a failure of the operator returned
//   unchanged by Apply() with y unchanged;
// - Apply() of every preconditioner with Transpose::kTranspose and
//   Transpose::kConjugateTranspose and alpha != 0: kInvalidArgument with y
//   unchanged (bit patterns); with alpha = 0 the base class's convention
//   y = beta y holds without the preconditioner;
// - the limits written as numbers: kMaxBlockJacobiSize = 4096 and
//   kMaxChebyshevDegree = 1024.
// A matrix outside host memory cannot be made in a build without a device
// (MakeCsr() takes host arrays), so the kMemoryAccess refusal of the CSR
// factories is not exercised by these tests.
#include <gtest/gtest.h>

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <type_traits>
#include <vector>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas_options.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "imce/kernels/algebra/approximate_inverse.h"
#include "imce/kernels/algebra/chebyshev.h"
#include "imce/kernels/algebra/incomplete_factorization.h"
#include "imce/kernels/algebra/linear_operator.h"
#include "imce/kernels/algebra/matrix_operators.h"
#include "imce/kernels/algebra/precondition.h"
#include "precondition_test_support.h"

namespace imce {
namespace {

using precondition_test::Csr;
using precondition_test::FixtureMatrix;
using precondition_test::HostVector;

template <class T>
class Refusals : public ::testing::Test {};
using Scalars = ::testing::Types<float, double>;
TYPED_TEST_SUITE(Refusals, Scalars);

PreconditionerReport Sentinel() {
  return PreconditionerReport{PreconditionerFailure::kRankDeficient, 41, 42};
}

void ExpectSentinel(const PreconditionerReport& r, const std::string& what) {
  EXPECT_EQ(r.failure, PreconditionerFailure::kRankDeficient) << what;
  EXPECT_EQ(r.row, 41) << what;
  EXPECT_EQ(r.entries, 42) << what;
}

template <class T>
std::vector<std::uint64_t> BitsOf(const ArrayView<T, 1>& v) {
  std::vector<std::uint64_t> out;
  for (index_t i = 0; i < v.extent(0); ++i) {
    if constexpr (sizeof(T) == 4) {
      out.push_back(std::bit_cast<std::uint32_t>(v(i)));
    } else {
      out.push_back(std::bit_cast<std::uint64_t>(v(i)));
    }
  }
  return out;
}

// Checks one refused factory call: its code, the report and the matrix.
template <class T, class R>
void ExpectRefused(const R& made, ErrorCode code,
                   const PreconditionerReport& report, const CsrMatrix<T>& a,
                   const std::vector<std::uint64_t>& before,
                   const std::string& what) {
  ASSERT_FALSE(made.ok()) << what;
  EXPECT_EQ(made.status().code(), code) << what;
  ExpectSentinel(report, what);
  EXPECT_EQ(BitsOf<T>(a.values()), before) << what;
}

template <class T>
T Pow2(int e) {
  return std::ldexp(T{1}, e);
}

template <class T>
int DomainExponent() {
  return std::is_same_v<T, double> ? 500 : 60;
}

// Scalars outside the numeric domain (and NaN, infinities, subnormal).
template <class T>
std::vector<T> OutsideDomain() {
  const int e = DomainExponent<T>();
  return {std::numeric_limits<T>::quiet_NaN(),
          std::numeric_limits<T>::infinity(),
          -std::numeric_limits<T>::infinity(),
          std::numeric_limits<T>::denorm_min(),
          Pow2<T>(-e - 1),
          Pow2<T>(e + 1)};
}

TYPED_TEST(Refusals, Limits) {
  EXPECT_EQ(kMaxBlockJacobiSize, 4096);
  EXPECT_EQ(kMaxChebyshevDegree, 1024);
}

TYPED_TEST(Refusals, NotSquare) {
  using T = TypeParam;
  const CsrMatrix<T> a = Csr<T>(2, 3, {{0, 0, 1.0}, {1, 1, 1.0}, {1, 2, 1.0}});
  const std::vector<std::uint64_t> before = BitsOf<T>(a.values());
  PreconditionerReport r = Sentinel();
  ExpectRefused<T>(MakeJacobi<T>(a, &r), ErrorCode::kShape, r, a, before,
                   "jacobi");
  r = Sentinel();
  ExpectRefused<T>(MakeBlockJacobi<T>(a, BlockJacobiOptions{}, &r),
                   ErrorCode::kShape, r, a, before, "block");
  r = Sentinel();
  ExpectRefused<T>(MakeSsor<T>(a, SsorOptions<T>{}, &r), ErrorCode::kShape, r,
                   a, before, "ssor");
  r = Sentinel();
  ExpectRefused<T>(MakeIlu0<T>(a, &r), ErrorCode::kShape, r, a, before, "ilu0");
  r = Sentinel();
  ExpectRefused<T>(MakeIlut<T>(a, IlutOptions<T>{}, &r), ErrorCode::kShape, r,
                   a, before, "ilut");
  r = Sentinel();
  ExpectRefused<T>(MakeIc0<T>(a, &r), ErrorCode::kShape, r, a, before, "ic0");
  r = Sentinel();
  ExpectRefused<T>(MakeSparseApproximateInverse<T>(a, &r), ErrorCode::kShape, r,
                   a, before, "spai");
}

TYPED_TEST(Refusals, BlockOrder) {
  using T = TypeParam;
  const CsrMatrix<T> a = FixtureMatrix<T>("F3");
  const std::vector<std::uint64_t> before = BitsOf<T>(a.values());
  for (const std::int64_t s :
       {std::int64_t{0}, std::int64_t{-1}, kMaxBlockJacobiSize + 1}) {
    PreconditionerReport r = Sentinel();
    ExpectRefused<T>(MakeBlockJacobi<T>(a, BlockJacobiOptions{s}, &r),
                     ErrorCode::kInvalidArgument, r, a, before,
                     "block order " + std::to_string(s));
  }
  for (const std::int64_t s : {std::int64_t{1}, kMaxBlockJacobiSize}) {
    EXPECT_TRUE(MakeBlockJacobi<T>(a, BlockJacobiOptions{s}).ok()) << s;
  }
}

TYPED_TEST(Refusals, SsorOmega) {
  using T = TypeParam;
  const CsrMatrix<T> a = FixtureMatrix<T>("F2");
  const std::vector<std::uint64_t> before = BitsOf<T>(a.values());
  std::vector<T> refused = OutsideDomain<T>();
  for (const T w : {T{0}, -T{0}, T{2}, T{2.5}, T{-1}}) {
    refused.push_back(w);
  }
  for (const T w : refused) {
    PreconditionerReport r = Sentinel();
    ExpectRefused<T>(MakeSsor<T>(a, SsorOptions<T>{w}, &r),
                     ErrorCode::kInvalidArgument, r, a, before,
                     "omega " + std::to_string(w));
  }
  for (const T w :
       {Pow2<T>(-DomainExponent<T>()), T{1}, std::nextafter(T{2}, T{0})}) {
    EXPECT_TRUE(MakeSsor<T>(a, SsorOptions<T>{w}).ok()) << w;
  }
}

TYPED_TEST(Refusals, IlutOptions) {
  using T = TypeParam;
  const CsrMatrix<T> a = FixtureMatrix<T>("F1");
  const std::vector<std::uint64_t> before = BitsOf<T>(a.values());
  const int e = DomainExponent<T>();
  std::vector<T> refused = OutsideDomain<T>();
  refused.push_back(T{-1});
  refused.push_back(-Pow2<T>(-e));
  for (const T tau : refused) {
    PreconditionerReport r = Sentinel();
    ExpectRefused<T>(MakeIlut<T>(a, IlutOptions<T>{tau, 2}, &r),
                     ErrorCode::kInvalidArgument, r, a, before,
                     "tau " + std::to_string(tau));
  }
  PreconditionerReport r = Sentinel();
  ExpectRefused<T>(MakeIlut<T>(a, IlutOptions<T>{T{0}, -1}, &r),
                   ErrorCode::kInvalidArgument, r, a, before, "fill -1");
  for (const T tau : {T{0}, -T{0}, Pow2<T>(-e), Pow2<T>(e)}) {
    EXPECT_TRUE(MakeIlut<T>(a, IlutOptions<T>{tau, 2}).ok()) << tau;
  }
  for (const std::int64_t p :
       {std::int64_t{0}, std::numeric_limits<std::int64_t>::max()}) {
    EXPECT_TRUE(MakeIlut<T>(a, IlutOptions<T>{T{0}, p}).ok()) << p;
  }
}

// A matrix-free operator: the identity, or a failure of kind kProvider.
template <class T>
struct Function {
  bool fail = false;
  Status operator()(Transpose /*op*/, const ReadOnlyArrayView<T, 1>& x,
                    const ArrayView<T, 1>& y) const noexcept {
    if (fail) {
      return Status(ErrorCode::kProvider, "the operator failed");
    }
    for (index_t i = 0; i < x.extent(0); ++i) {
      y(i) = x(i);
    }
    return Status::Ok();
  }
};

template <class T>
auto Callback(index_t rows, index_t cols, MemorySpace space, bool fail) {
  auto made = MakeCallbackOperator<T>(rows, cols, space, Function<T>{fail});
  EXPECT_TRUE(made.ok());
  return std::move(made).value();
}

TYPED_TEST(Refusals, ChebyshevOptions) {
  using T = TypeParam;
  const int e = DomainExponent<T>();
  const auto host = Callback<T>(3, 3, MemorySpace::kHost, false);
  const auto device = Callback<T>(3, 3, MemorySpace::kDevice, false);
  const auto wide = Callback<T>(3, 4, MemorySpace::kHost, false);
  const ChebyshevOptions<T> good{T{1}, T{2}, 3};
  EXPECT_EQ(MakeChebyshev<T>(device, good).status().code(),
            ErrorCode::kMemoryAccess);
  EXPECT_EQ(MakeChebyshev<T>(wide, good).status().code(), ErrorCode::kShape);
  std::vector<T> low = OutsideDomain<T>();
  for (const T v : {T{0}, -T{0}, T{-1}}) {
    low.push_back(v);
  }
  for (const T v : low) {
    EXPECT_EQ(
        MakeChebyshev<T>(host, ChebyshevOptions<T>{v, T{2}, 3}).status().code(),
        ErrorCode::kInvalidArgument)
        << "lambda_min " << v;
  }
  std::vector<T> high = OutsideDomain<T>();
  for (const T v : {T{1}, T{0.5}}) {
    high.push_back(v);
  }
  for (const T v : high) {
    EXPECT_EQ(
        MakeChebyshev<T>(host, ChebyshevOptions<T>{T{1}, v, 3}).status().code(),
        ErrorCode::kInvalidArgument)
        << "lambda_max " << v;
  }
  for (const std::int64_t k :
       {std::int64_t{0}, std::int64_t{-1}, kMaxChebyshevDegree + 1}) {
    EXPECT_EQ(MakeChebyshev<T>(host, ChebyshevOptions<T>{T{1}, T{2}, k})
                  .status()
                  .code(),
              ErrorCode::kInvalidArgument)
        << "degree " << k;
  }
  EXPECT_TRUE(
      MakeChebyshev<T>(host, ChebyshevOptions<T>{Pow2<T>(-e), Pow2<T>(e), 1})
          .ok());
  EXPECT_TRUE(MakeChebyshev<T>(
                  host, ChebyshevOptions<T>{T{1}, T{2}, kMaxChebyshevDegree})
                  .ok());
}

TYPED_TEST(Refusals, ChebyshevOperatorFailure) {
  using T = TypeParam;
  const auto failing = Callback<T>(3, 3, MemorySpace::kHost, true);
  auto made = MakeChebyshev<T>(failing, ChebyshevOptions<T>{T{1}, T{2}, 2});
  ASSERT_TRUE(made.ok());
  const Array<T, 1> x = HostVector<T>({1.0, 2.0, 3.0});
  const Array<T, 1> y = HostVector<T>({7.0, 8.0, 9.0});
  const std::vector<std::uint64_t> before = BitsOf<T>(y.view());
  const Status applied =
      made->Apply(Transpose::kNo, T{1}, x.view(), T{0}, y.view());
  EXPECT_EQ(applied.code(), ErrorCode::kProvider);
  EXPECT_EQ(applied.message(), "the operator failed");
  EXPECT_EQ(BitsOf<T>(y.view()), before);
  // Degree 1 never applies the operator.
  auto first = MakeChebyshev<T>(failing, ChebyshevOptions<T>{T{1}, T{2}, 1});
  ASSERT_TRUE(first.ok());
  EXPECT_TRUE(
      first->Apply(Transpose::kNo, T{1}, x.view(), T{0}, y.view()).ok());
}

template <class T>
void ExpectNoTranspose(const LinearOperator<T>& m, const std::string& what) {
  const index_t n = m.rows();
  const Array<T, 1> x =
      HostVector<T>(std::vector<double>(static_cast<std::size_t>(n), 1.0));
  const Array<T, 1> y =
      HostVector<T>(std::vector<double>(static_cast<std::size_t>(n), 3.0));
  const std::vector<std::uint64_t> before = BitsOf<T>(y.view());
  for (const Transpose t :
       {Transpose::kTranspose, Transpose::kConjugateTranspose}) {
    EXPECT_EQ(m.Apply(t, T{1}, x.view(), T{0}, y.view()).code(),
              ErrorCode::kInvalidArgument)
        << what;
    EXPECT_EQ(BitsOf<T>(y.view()), before) << what;
  }
  EXPECT_TRUE(
      m.Apply(Transpose::kTranspose, T{0}, x.view(), T{2}, y.view()).ok())
      << what;
  for (index_t i = 0; i < n; ++i) {
    EXPECT_EQ(y.view()(i), T{6}) << what;
  }
}

TYPED_TEST(Refusals, NoTranspose) {
  using T = TypeParam;
  const CsrMatrix<T> a = FixtureMatrix<T>("F2");
  auto op = MakeSparseOperator<T>(a);
  ASSERT_TRUE(op.ok());
  auto jacobi = MakeJacobi<T>(a);
  auto block = MakeBlockJacobi<T>(a, BlockJacobiOptions{2});
  auto ssor = MakeSsor<T>(a, SsorOptions<T>{});
  auto ilu0 = MakeIlu0<T>(a);
  auto ilut = MakeIlut<T>(a, IlutOptions<T>{});
  auto ic0 = MakeIc0<T>(a);
  auto chebyshev = MakeChebyshev<T>(*op, ChebyshevOptions<T>{T{2}, T{6}, 3});
  auto spai = MakeSparseApproximateInverse<T>(a);
  ASSERT_TRUE(jacobi.ok() && block.ok() && ssor.ok() && ilu0.ok() &&
              ilut.ok() && ic0.ok() && chebyshev.ok() && spai.ok());
  ExpectNoTranspose<T>(*jacobi, "jacobi");
  ExpectNoTranspose<T>(*block, "block");
  ExpectNoTranspose<T>(*ssor, "ssor");
  ExpectNoTranspose<T>(*ilu0, "ilu0");
  ExpectNoTranspose<T>(*ilut, "ilut");
  ExpectNoTranspose<T>(*ic0, "ic0");
  ExpectNoTranspose<T>(*chebyshev, "chebyshev");
  ExpectNoTranspose<T>(*spai, "spai");
}

}  // namespace
}  // namespace imce
