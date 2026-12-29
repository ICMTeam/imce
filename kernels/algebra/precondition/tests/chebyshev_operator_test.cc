// SPDX-License-Identifier: Apache-2.0
// The Chebyshev preconditioner and the operator it applies (CTX-K-PRECOND),
// for float and double:
// - memory: with degree 2 over a dense operator viewing diag(1, 2) (by
//   columns in a 4-element array), Apply() with y and Diagonal() with d
//   on the matrix's first column are refused (kInvalidArgument), and so is
//   a Krylov solve whose x lies there with the preconditioner on the left
//   (the operator A of that solve being another, unrelated matrix); the
//   matrix memory is bit for bit unchanged after each;
// - scale: with degree 2 over A = 2 (2^e B + 0 B) + 0 B, B = 2^-e I
//   (e = 500 for double, 60 for float; every coefficient in the numeric
//   domain, A = 2 I), applying A with the scalar -1 needs the nested
//   scalar -2^(e+1); CheckScale() refuses it (kInvalidArgument), Apply()
//   returns kInvalidArgument with y unchanged, and so does the composite
//   I + M with y unchanged; with degree 1 (no application of A) all three
//   succeed.
#include <gtest/gtest.h>

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <vector>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas_options.h"
#include "imce/kernels/algebra/chebyshev.h"
#include "imce/kernels/algebra/composite_operators.h"
#include "imce/kernels/algebra/krylov.h"
#include "imce/kernels/algebra/matrix_operators.h"
#include "precondition_test_support.h"

namespace imce {
namespace {

using precondition_test::HostVector;

template <class T>
class ChebyshevOperator : public ::testing::Test {};
using Scalars = ::testing::Types<float, double>;
TYPED_TEST_SUITE(ChebyshevOperator, Scalars);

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

// A dense n x n view by columns of the first n * n elements of `memory`.
template <class T>
ArrayView<T, 2> Square(const Array<T, 1>& memory, index_t n) {
  Result<Layout<2>> by_columns = MakeLayout(*MakeExtents(n, n), LayoutLeft{});
  EXPECT_TRUE(by_columns.ok());
  Result<ArrayView<T, 2>> view =
      MakeArrayView(memory.view().elements(), *by_columns);
  EXPECT_TRUE(view.ok());
  return *view;
}

// Elements [start, start + n) of `memory`.
template <class T>
ArrayView<T, 1> Part(const Array<T, 1>& memory, index_t start, index_t n) {
  const std::array<index_t, 1> at{start};
  Result<ArrayView<T, 1>> part = Subview(memory.view(), at, *MakeExtents(n));
  EXPECT_TRUE(part.ok());
  return *part;
}

TYPED_TEST(ChebyshevOperator, RefusesOutputsOverItsOperatorsMemory) {
  using T = TypeParam;
  const Array<T, 1> memory = HostVector<T>({1.0, 0.0, 0.0, 2.0});
  Result<DenseOperator<T>> a = MakeDenseOperator<T>(Square<T>(memory, 2));
  ASSERT_TRUE(a.ok());
  Result<ChebyshevPreconditioner<T>> m =
      MakeChebyshev<T>(*a, ChebyshevOptions<T>{T{1}, T{2}, 2});
  ASSERT_TRUE(m.ok());
  const std::vector<std::uint64_t> before = BitsOf<T>(memory.view());
  const ArrayView<T, 1> column = Part<T>(memory, 0, 2);
  const Array<T, 1> x = HostVector<T>({1.0, 1.0});
  EXPECT_TRUE(m->SharesMemoryWith(column));
  EXPECT_EQ(m->Apply(Transpose::kNo, T{1}, x.view(), T{0}, column).code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(BitsOf<T>(memory.view()), before);
  EXPECT_EQ(m->Diagonal(column).code(), ErrorCode::kInvalidArgument);
  EXPECT_EQ(BitsOf<T>(memory.view()), before);
  // A Krylov solve of another system whose x lies in that memory.
  const Array<T, 1> other = HostVector<T>({3.0, 0.0, 0.0, 3.0});
  Result<DenseOperator<T>> b = MakeDenseOperator<T>(Square<T>(other, 2));
  ASSERT_TRUE(b.ok());
  KrylovOptions<T> options;
  options.method = KrylovMethod::kGmres;
  options.left = &*m;
  KrylovReport report;
  EXPECT_EQ(SolveKrylov<T>(*b, x.view(), column, options, report).code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(BitsOf<T>(memory.view()), before);
  // Elsewhere the same calls succeed.
  const Array<T, 1> y = HostVector<T>({0.0, 0.0});
  EXPECT_FALSE(m->SharesMemoryWith(y.view()));
  EXPECT_TRUE(m->Apply(Transpose::kNo, T{1}, x.view(), T{0}, y.view()).ok());
}

template <class T>
int Exponent() {
  return sizeof(T) == 8 ? 500 : 60;
}

TYPED_TEST(ChebyshevOperator, ChecksTheScaleItAppliesItsOperatorWith) {
  using T = TypeParam;
  const int e = Exponent<T>();
  const T small = std::ldexp(T{1}, -e);
  const Array<T, 1> memory = HostVector<T>({small, 0.0, 0.0, small});
  Result<DenseOperator<T>> b = MakeDenseOperator<T>(Square<T>(memory, 2));
  ASSERT_TRUE(b.ok());
  Result<SumOperator<T>> inner =
      MakeSumOperator<T>(std::ldexp(T{1}, e), *b, T{0}, *b);
  ASSERT_TRUE(inner.ok());
  Result<SumOperator<T>> a = MakeSumOperator<T>(T{2}, *inner, T{0}, *b);
  ASSERT_TRUE(a.ok());
  const Array<T, 1> identity_memory = HostVector<T>({1.0, 0.0, 0.0, 1.0});
  Result<DenseOperator<T>> identity =
      MakeDenseOperator<T>(Square<T>(identity_memory, 2));
  ASSERT_TRUE(identity.ok());
  const Array<T, 1> x = HostVector<T>({1.0, 2.0});
  for (const std::int64_t degree : {std::int64_t{2}, std::int64_t{1}}) {
    Result<ChebyshevPreconditioner<T>> m =
        MakeChebyshev<T>(*a, ChebyshevOptions<T>{T{1}, T{4}, degree});
    ASSERT_TRUE(m.ok());
    Result<SumOperator<T>> sum = MakeSumOperator<T>(T{1}, *identity, T{1}, *m);
    ASSERT_TRUE(sum.ok());
    const Array<T, 1> y = HostVector<T>({5.0, 6.0});
    const std::vector<std::uint64_t> before = BitsOf<T>(y.view());
    const ErrorCode want =
        degree == 2 ? ErrorCode::kInvalidArgument : ErrorCode::kOk;
    EXPECT_EQ(m->CheckScale(Transpose::kNo, T{1}).code(), want) << degree;
    EXPECT_EQ(m->Apply(Transpose::kNo, T{1}, x.view(), T{0}, y.view()).code(),
              want)
        << degree;
    if (degree == 2) {
      EXPECT_EQ(BitsOf<T>(y.view()), before);
    }
    const Array<T, 1> z = HostVector<T>({5.0, 6.0});
    EXPECT_EQ(sum->Apply(Transpose::kNo, T{1}, x.view(), T{0}, z.view()).code(),
              want)
        << degree;
    if (degree == 2) {
      EXPECT_EQ(BitsOf<T>(z.view()), before);
    }
  }
}

}  // namespace
}  // namespace imce
