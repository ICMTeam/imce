// SPDX-License-Identifier: Apache-2.0
// Tests of the refusals of the operator interface (CTX-K-LINOP): each
// check of Apply(), Diagonal() and the factories, one test per refusal,
// with the output unchanged; the numeric domain of the scalar parameters
// (linear_operator.h) at and beyond its ends.
#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <limits>
#include <type_traits>
#include <utility>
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
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "imce/kernels/algebra/composite_operators.h"
#include "imce/kernels/algebra/linear_operator.h"
#include "imce/kernels/algebra/matrix_operators.h"
#include "operator_test_support.h"

namespace imce {
namespace {

using internal_operator_test::DenseArray;
using internal_operator_test::Exact;
using internal_operator_test::Fetch;
using internal_operator_test::Generator;
using internal_operator_test::Matrix;
using internal_operator_test::RandomExact;
using internal_operator_test::ScalarTypes;
using internal_operator_test::Vector;

template <class T>
class RefusalsTest : public ::testing::Test {
 protected:
  // The exponent of the domain's ends: 500 for double, 60 for float.
  static constexpr int kEnd = std::is_same_v<T, double> ? 500 : 60;
  static T Pow2(int e) { return std::ldexp(T{1}, e); }

  // A 3 x 2 dense host operator.
  RefusalsTest()
      : storage_(
            DenseArray<T>(RandomExact(3, 2, generator_), MemorySpace::kHost)),
        op_(*MakeDenseOperator<T>(storage_.view())) {}

  Generator generator_{61};
  Array<T, 2> storage_;
  DenseOperator<T> op_;
};
TYPED_TEST_SUITE(RefusalsTest, ScalarTypes);

// An apply function that must not be called.
template <class T>
Status NeverCalled(Transpose /*trans*/, const ReadOnlyArrayView<T, 1>& /*x*/,
                   const ArrayView<T, 1>& /*y*/) {
  ADD_FAILURE() << "the apply function was called";
  return Status(ErrorCode::kInternal, "called");
}

// A callback operator of the given shape in the device space; in every
// build its Apply() refuses host vectors before calling anything.
template <class T>
auto DeviceCallback(index_t rows, index_t cols) {
  return *MakeCallbackOperator<T>(rows, cols, MemorySpace::kDevice,
                                  &NeverCalled<T>);
}

// ------------------------------------------------------------ Apply

TYPED_TEST(RefusalsTest, ApplyRefusesATransposeOutsideItsEnumerators) {
  using T = TypeParam;
  Array<T, 1> x = Vector<T>({T{1}, T{2}}, MemorySpace::kHost);
  Array<T, 1> y = Vector<T>({T{7}, T{8}, T{9}}, MemorySpace::kHost);
  // An enumerator outside the enum is the refused argument.
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  const Status s = this->op_.Apply(static_cast<Transpose>(3), T{1}, x.view(),
                                   T{0}, y.view());
  EXPECT_EQ(s.code(), ErrorCode::kInvalidArgument);
  EXPECT_EQ(Fetch(y), (std::vector<T>{T{7}, T{8}, T{9}}));
}

TYPED_TEST(RefusalsTest, ApplyRefusesAlphaOutsideTheDomain) {
  using T = TypeParam;
  const int e = TestFixture::kEnd;
  Array<T, 1> x = Vector<T>({T{1}, T{2}}, MemorySpace::kHost);
  for (const T alpha :
       {std::numeric_limits<T>::quiet_NaN(), std::numeric_limits<T>::infinity(),
        -std::numeric_limits<T>::infinity(), TestFixture::Pow2(e + 1),
        -TestFixture::Pow2(e + 1), TestFixture::Pow2(-e - 1),
        -TestFixture::Pow2(-e - 1), std::numeric_limits<T>::denorm_min()}) {
    Array<T, 1> y = Vector<T>({T{7}, T{8}, T{9}}, MemorySpace::kHost);
    const Status s =
        this->op_.Apply(Transpose::kNo, alpha, x.view(), T{0}, y.view());
    EXPECT_EQ(s.code(), ErrorCode::kInvalidArgument) << alpha;
    EXPECT_EQ(Fetch(y), (std::vector<T>{T{7}, T{8}, T{9}}));
  }
}

TYPED_TEST(RefusalsTest, ApplyRefusesBetaOutsideTheDomain) {
  using T = TypeParam;
  const int e = TestFixture::kEnd;
  Array<T, 1> x = Vector<T>({T{1}, T{2}}, MemorySpace::kHost);
  for (const T beta :
       {std::numeric_limits<T>::quiet_NaN(), std::numeric_limits<T>::infinity(),
        -std::numeric_limits<T>::infinity(), TestFixture::Pow2(e + 1),
        -TestFixture::Pow2(e + 1), TestFixture::Pow2(-e - 1),
        -TestFixture::Pow2(-e - 1), std::numeric_limits<T>::denorm_min()}) {
    Array<T, 1> y = Vector<T>({T{7}, T{8}, T{9}}, MemorySpace::kHost);
    const Status s =
        this->op_.Apply(Transpose::kNo, T{1}, x.view(), beta, y.view());
    EXPECT_EQ(s.code(), ErrorCode::kInvalidArgument) << beta;
    EXPECT_EQ(Fetch(y), (std::vector<T>{T{7}, T{8}, T{9}}));
  }
}

TYPED_TEST(RefusalsTest, DomainEndsAreAccepted) {
  using T = TypeParam;
  const int e = TestFixture::kEnd;
  for (const T v : {T{0}, -T{0}, TestFixture::Pow2(e), -TestFixture::Pow2(e),
                    TestFixture::Pow2(-e), -TestFixture::Pow2(-e), T{1}}) {
    EXPECT_TRUE(InOperatorDomain(v)) << v;
  }
  // 2^e as alpha with zero data: accepted, and the result is exact.
  Array<T, 2> zero = DenseArray<T>(Exact(3, 2), MemorySpace::kHost);
  Result<DenseOperator<T>> op = MakeDenseOperator<T>(zero.view());
  ASSERT_TRUE(op.ok());
  Array<T, 1> x = Vector<T>({T{1}, T{2}}, MemorySpace::kHost);
  Array<T, 1> y = Vector<T>({T{1}, T{2}, T{3}}, MemorySpace::kHost);
  ASSERT_TRUE(op->Apply(Transpose::kNo, TestFixture::Pow2(e), x.view(),
                        TestFixture::Pow2(-e), y.view())
                  .ok());
  EXPECT_EQ(Fetch(y),
            (std::vector<T>{TestFixture::Pow2(-e), 2 * TestFixture::Pow2(-e),
                            3 * TestFixture::Pow2(-e)}));
}

TYPED_TEST(RefusalsTest, ApplyRefusesAnXOfTheWrongExtent) {
  using T = TypeParam;
  Array<T, 1> x = Vector<T>({T{1}, T{2}, T{3}}, MemorySpace::kHost);
  Array<T, 1> y = Vector<T>({T{7}, T{8}, T{9}}, MemorySpace::kHost);
  // 3 elements for A (2 columns).
  EXPECT_EQ(
      this->op_.Apply(Transpose::kNo, T{1}, x.view(), T{0}, y.view()).code(),
      ErrorCode::kShape);
  EXPECT_EQ(Fetch(y), (std::vector<T>{T{7}, T{8}, T{9}}));
}

TYPED_TEST(RefusalsTest, ApplyRefusesAYOfTheWrongExtent) {
  using T = TypeParam;
  Array<T, 1> x = Vector<T>({T{1}, T{2}, T{3}}, MemorySpace::kHost);
  Array<T, 1> y = Vector<T>({T{7}, T{8}, T{9}}, MemorySpace::kHost);
  // A^T x has 2 elements, y has 3.
  EXPECT_EQ(
      this->op_.Apply(Transpose::kTranspose, T{1}, x.view(), T{0}, y.view())
          .code(),
      ErrorCode::kShape);
  EXPECT_EQ(Fetch(y), (std::vector<T>{T{7}, T{8}, T{9}}));
}

TYPED_TEST(RefusalsTest, ApplyRefusesVectorsOutsideTheOperatorsSpace) {
  using T = TypeParam;
  auto device_op = DeviceCallback<T>(3, 2);
  Array<T, 1> x = Vector<T>({T{1}, T{2}}, MemorySpace::kHost);
  Array<T, 1> y = Vector<T>({T{7}, T{8}, T{9}}, MemorySpace::kHost);
  EXPECT_EQ(
      device_op.Apply(Transpose::kNo, T{1}, x.view(), T{0}, y.view()).code(),
      ErrorCode::kMemoryAccess);
  EXPECT_EQ(Fetch(y), (std::vector<T>{T{7}, T{8}, T{9}}));
  if (internal_operator_test::kDeviceBuild) {
    // A host operator and a device x.
    Array<T, 1> dx = Vector<T>({T{1}, T{2}}, MemorySpace::kDevice);
    EXPECT_EQ(
        this->op_.Apply(Transpose::kNo, T{1}, dx.view(), T{0}, y.view()).code(),
        ErrorCode::kMemoryAccess);
    EXPECT_EQ(Fetch(y), (std::vector<T>{T{7}, T{8}, T{9}}));
  }
}

TYPED_TEST(RefusalsTest, ApplyRefusesOverlappingXAndY) {
  using T = TypeParam;
  Array<T, 2> square =
      DenseArray<T>(RandomExact(2, 2, this->generator_), MemorySpace::kHost);
  Result<DenseOperator<T>> op = MakeDenseOperator<T>(square.view());
  ASSERT_TRUE(op.ok());
  Array<T, 1> v = Vector<T>({T{1}, T{2}, T{3}, T{4}}, MemorySpace::kHost);
  const std::array<index_t, 1> at0{0};
  const std::array<index_t, 1> at1{1};
  // Overlapping parts [0, 2) and [1, 3), and the same view twice.
  Result<ArrayView<T, 1>> first = Subview(v.view(), at0, *MakeExtents(2));
  Result<ArrayView<T, 1>> second = Subview(v.view(), at1, *MakeExtents(2));
  ASSERT_TRUE(first.ok() && second.ok());
  EXPECT_EQ(op->Apply(Transpose::kNo, T{1}, *first, T{0}, *second).code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(op->Apply(Transpose::kNo, T{1}, *first, T{0}, *first).code(),
            ErrorCode::kInvalidArgument);
  // Interleaved views (stride 2) share no element but their spans overlap.
  Result<Layout<1>> strided = MakeLayout(*MakeExtents(2), LayoutStride<1>{{2}});
  ASSERT_TRUE(strided.ok());
  Result<ArrayView<T, 1>> even = MakeArrayView(v.view().elements(), *strided);
  Result<ArrayView<T, 1>> odd = Subview(v.view(), at1, *MakeExtents(3));
  ASSERT_TRUE(even.ok() && odd.ok());
  Result<ArrayView<T, 1>> odd2 = MakeArrayView(odd->elements(), *strided);
  ASSERT_TRUE(odd2.ok());
  EXPECT_EQ(op->Apply(Transpose::kNo, T{1}, *even, T{0}, *odd2).code(),
            ErrorCode::kInvalidArgument);
  // The same through a callback operator, whose function does no check of
  // its own (and must not be called).
  Result callback =
      MakeCallbackOperator<T>(2, 2, MemorySpace::kHost, &NeverCalled<T>);
  ASSERT_TRUE(callback.ok());
  EXPECT_EQ(callback->Apply(Transpose::kNo, T{1}, *first, T{0}, *second).code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(callback->Apply(Transpose::kNo, T{1}, *even, T{0}, *odd2).code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(Fetch(v), (std::vector<T>{T{1}, T{2}, T{3}, T{4}}));
}

// ---------------------------------------------------------- Diagonal

TYPED_TEST(RefusalsTest, DiagonalRefusesAWrongExtent) {
  using T = TypeParam;
  Array<T, 1> d = Vector<T>({T{7}, T{8}, T{9}}, MemorySpace::kHost);
  EXPECT_EQ(this->op_.Diagonal(d.view()).code(), ErrorCode::kShape);
  EXPECT_EQ(Fetch(d), (std::vector<T>{T{7}, T{8}, T{9}}));
}

TYPED_TEST(RefusalsTest, DiagonalRefusesAnotherSpace) {
  using T = TypeParam;
  auto device_op = DeviceCallback<T>(3, 2);
  Array<T, 1> d = Vector<T>({T{7}, T{8}}, MemorySpace::kHost);
  EXPECT_EQ(device_op.Diagonal(d.view()).code(), ErrorCode::kMemoryAccess);
  EXPECT_EQ(Fetch(d), (std::vector<T>{T{7}, T{8}}));
}

// --------------------------------------------------------- factories

TYPED_TEST(RefusalsTest, DenseRefusesAMatrixNotStoredByColumns) {
  using T = TypeParam;
  Result<Array<T, 2>> rows =
      CreateArray<T, 2>(MemorySpace::kHost, *MakeExtents(3, 2), LayoutRight{});
  ASSERT_TRUE(rows.ok());
  EXPECT_EQ(MakeDenseOperator<T>(rows->view()).status().code(),
            ErrorCode::kInvalidArgument);
}

TYPED_TEST(RefusalsTest, BandedRefusesNegativeCounts) {
  using T = TypeParam;
  Array<T, 2> ab = Matrix<T>(3, 4, MemorySpace::kHost,
                             [](index_t, index_t) { return T{1}; });
  EXPECT_EQ(MakeBandedOperator<T>(-1, 1, 1, ab.view()).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(MakeBandedOperator<T>(4, -1, 1, ab.view()).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(MakeBandedOperator<T>(4, 1, -1, ab.view()).status().code(),
            ErrorCode::kInvalidArgument);
}

TYPED_TEST(RefusalsTest, BandedRefusesTooFewStorageRows) {
  using T = TypeParam;
  Array<T, 2> ab = Matrix<T>(3, 4, MemorySpace::kHost,
                             [](index_t, index_t) { return T{1}; });
  EXPECT_EQ(MakeBandedOperator<T>(4, 2, 1, ab.view()).status().code(),
            ErrorCode::kShape);
  EXPECT_EQ(MakeBandedOperator<T>(4, 0, std::numeric_limits<index_t>::max(),
                                  ab.view())
                .status()
                .code(),
            ErrorCode::kShape);
  EXPECT_TRUE(MakeBandedOperator<T>(4, 1, 1, ab.view()).ok());
}

TYPED_TEST(RefusalsTest, BandedRefusesStorageNotByColumns) {
  using T = TypeParam;
  Result<Array<T, 2>> rows =
      CreateArray<T, 2>(MemorySpace::kHost, *MakeExtents(3, 4), LayoutRight{});
  ASSERT_TRUE(rows.ok());
  EXPECT_EQ(MakeBandedOperator<T>(4, 1, 1, rows->view()).status().code(),
            ErrorCode::kInvalidArgument);
}

TYPED_TEST(RefusalsTest, CallbackRefusesNegativeExtents) {
  using T = TypeParam;
  EXPECT_EQ(MakeCallbackOperator<T>(-1, 2, MemorySpace::kHost, &NeverCalled<T>)
                .status()
                .code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(MakeCallbackOperator<T>(2, -1, MemorySpace::kHost, &NeverCalled<T>)
                .status()
                .code(),
            ErrorCode::kInvalidArgument);
}

TYPED_TEST(RefusalsTest, CallbackRefusesASpaceOutsideItsEnumerators) {
  using T = TypeParam;
  // An enumerator outside the enum is the refused argument.
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  EXPECT_EQ(MakeCallbackOperator<T>(2, 2, static_cast<MemorySpace>(7),
                                    &NeverCalled<T>)
                .status()
                .code(),
            ErrorCode::kInvalidArgument);
}

TYPED_TEST(RefusalsTest, SumRefusesCoefficientsOutsideTheDomain) {
  using T = TypeParam;
  const T outside = TestFixture::Pow2(TestFixture::kEnd + 1);
  EXPECT_EQ(
      MakeSumOperator<T>(outside, this->op_, T{1}, this->op_).status().code(),
      ErrorCode::kInvalidArgument);
  EXPECT_EQ(MakeSumOperator<T>(T{1}, this->op_,
                               std::numeric_limits<T>::quiet_NaN(), this->op_)
                .status()
                .code(),
            ErrorCode::kInvalidArgument);
}

TYPED_TEST(RefusalsTest, SumRefusesTermsOfDifferentShapes) {
  using T = TypeParam;
  Array<T, 2> other =
      DenseArray<T>(RandomExact(2, 3, this->generator_), MemorySpace::kHost);
  Result<DenseOperator<T>> b = MakeDenseOperator<T>(other.view());
  ASSERT_TRUE(b.ok());
  EXPECT_EQ(MakeSumOperator<T>(T{1}, this->op_, T{1}, *b).status().code(),
            ErrorCode::kShape);
}

TYPED_TEST(RefusalsTest, SumRefusesTermsInDifferentSpaces) {
  using T = TypeParam;
  auto device_op = DeviceCallback<T>(3, 2);
  EXPECT_EQ(
      MakeSumOperator<T>(T{1}, this->op_, T{1}, device_op).status().code(),
      ErrorCode::kMemoryAccess);
}

TYPED_TEST(RefusalsTest, ProductRefusesFactorsThatDoNotCompose) {
  using T = TypeParam;
  EXPECT_EQ(MakeProductOperator<T>(this->op_, this->op_).status().code(),
            ErrorCode::kShape);
}

TYPED_TEST(RefusalsTest, ProductRefusesFactorsInDifferentSpaces) {
  using T = TypeParam;
  auto device_op = DeviceCallback<T>(2, 4);
  EXPECT_EQ(MakeProductOperator<T>(this->op_, device_op).status().code(),
            ErrorCode::kMemoryAccess);
}

TYPED_TEST(RefusalsTest, ShiftRefusesSigmaOutsideTheDomain) {
  using T = TypeParam;
  auto square = DeviceCallback<T>(2, 2);
  EXPECT_EQ(MakeShiftOperator<T>(square, std::numeric_limits<T>::infinity())
                .status()
                .code(),
            ErrorCode::kInvalidArgument);
}

TYPED_TEST(RefusalsTest, ShiftRefusesANonSquareOperator) {
  using T = TypeParam;
  EXPECT_EQ(MakeShiftOperator<T>(this->op_, T{1}).status().code(),
            ErrorCode::kShape);
}

TYPED_TEST(RefusalsTest, BlockRefusesASpaceOutsideItsEnumerators) {
  using T = TypeParam;
  const std::vector<index_t> sizes{3};
  const std::vector<index_t> cols{2};
  const std::vector<const LinearOperator<T>*> blocks{&this->op_};
  // An enumerator outside the enum is the refused argument.
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  const auto outside = static_cast<MemorySpace>(7);
  EXPECT_EQ(MakeBlockOperator<T>(outside, sizes, cols, blocks).status().code(),
            ErrorCode::kInvalidArgument);
}

TYPED_TEST(RefusalsTest, BlockRefusesANegativeExtent) {
  using T = TypeParam;
  const std::vector<index_t> rows{3, -1};
  const std::vector<index_t> cols{2};
  const std::vector<const LinearOperator<T>*> blocks{&this->op_, nullptr};
  EXPECT_EQ(MakeBlockOperator<T>(MemorySpace::kHost, rows, cols, blocks)
                .status()
                .code(),
            ErrorCode::kInvalidArgument);
}

TYPED_TEST(RefusalsTest, BlockRefusesExtentsThatOverflow) {
  using T = TypeParam;
  const index_t big = std::numeric_limits<index_t>::max();
  const std::vector<index_t> rows{3};
  const std::vector<index_t> cols{big, 1};
  const std::vector<const LinearOperator<T>*> blocks{nullptr, nullptr};
  EXPECT_EQ(MakeBlockOperator<T>(MemorySpace::kHost, rows, cols, blocks)
                .status()
                .code(),
            ErrorCode::kOverflow);
}

TYPED_TEST(RefusalsTest, BlockRefusesAWrongNumberOfBlocks) {
  using T = TypeParam;
  const std::vector<index_t> rows{3, 1};
  const std::vector<index_t> cols{2};
  const std::vector<const LinearOperator<T>*> blocks{&this->op_};
  EXPECT_EQ(MakeBlockOperator<T>(MemorySpace::kHost, rows, cols, blocks)
                .status()
                .code(),
            ErrorCode::kShape);
}

TYPED_TEST(RefusalsTest, BlockRefusesABlockOfOtherExtents) {
  using T = TypeParam;
  const std::vector<index_t> rows{2};
  const std::vector<index_t> cols{3};
  const std::vector<const LinearOperator<T>*> blocks{&this->op_};
  EXPECT_EQ(MakeBlockOperator<T>(MemorySpace::kHost, rows, cols, blocks)
                .status()
                .code(),
            ErrorCode::kShape);
}

TYPED_TEST(RefusalsTest, BlockRefusesABlockInAnotherSpace) {
  using T = TypeParam;
  auto device_op = DeviceCallback<T>(3, 2);
  const std::vector<index_t> rows{3};
  const std::vector<index_t> cols{2};
  const std::vector<const LinearOperator<T>*> blocks{&device_op};
  EXPECT_EQ(MakeBlockOperator<T>(MemorySpace::kHost, rows, cols, blocks)
                .status()
                .code(),
            ErrorCode::kMemoryAccess);
}

// ------------------------------------------ scalars a composite forms
//
// The operands are callbacks that must not be called: a refusal after the
// first term had been applied would fail the test.

TYPED_TEST(RefusalsTest, SumRefusesAlphaTimesAOutsideTheDomain) {
  using T = TypeParam;
  const int half = (TestFixture::kEnd / 2) + 1;
  auto first =
      *MakeCallbackOperator<T>(3, 2, MemorySpace::kHost, &NeverCalled<T>);
  auto second =
      *MakeCallbackOperator<T>(3, 2, MemorySpace::kHost, &NeverCalled<T>);
  Result<SumOperator<T>> sum =
      MakeSumOperator<T>(TestFixture::Pow2(half), first, T{1}, second);
  ASSERT_TRUE(sum.ok());
  Array<T, 1> x = Vector<T>({T{1}, T{2}}, MemorySpace::kHost);
  Array<T, 1> y = Vector<T>({T{7}, T{8}, T{9}}, MemorySpace::kHost);
  EXPECT_EQ(sum->Apply(Transpose::kNo, TestFixture::Pow2(half), x.view(), T{1},
                       y.view())
                .code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(Fetch(y), (std::vector<T>{T{7}, T{8}, T{9}}));
}

TYPED_TEST(RefusalsTest, SumRefusesAlphaTimesBOutsideTheDomain) {
  using T = TypeParam;
  const int half = (TestFixture::kEnd / 2) + 1;
  auto first =
      *MakeCallbackOperator<T>(3, 2, MemorySpace::kHost, &NeverCalled<T>);
  auto second =
      *MakeCallbackOperator<T>(3, 2, MemorySpace::kHost, &NeverCalled<T>);
  Result<SumOperator<T>> sum =
      MakeSumOperator<T>(T{1}, first, TestFixture::Pow2(-half), second);
  ASSERT_TRUE(sum.ok());
  Array<T, 1> x = Vector<T>({T{1}, T{2}}, MemorySpace::kHost);
  Array<T, 1> y = Vector<T>({T{7}, T{8}, T{9}}, MemorySpace::kHost);
  EXPECT_EQ(sum->Apply(Transpose::kNo, TestFixture::Pow2(-half), x.view(), T{1},
                       y.view())
                .code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(Fetch(y), (std::vector<T>{T{7}, T{8}, T{9}}));
}

TYPED_TEST(RefusalsTest, ShiftRefusesAlphaTimesSigmaOutsideTheDomain) {
  using T = TypeParam;
  const int half = (TestFixture::kEnd / 2) + 1;
  auto a = *MakeCallbackOperator<T>(2, 2, MemorySpace::kHost, &NeverCalled<T>);
  Result<ShiftOperator<T>> shift =
      MakeShiftOperator<T>(a, TestFixture::Pow2(half));
  ASSERT_TRUE(shift.ok());
  Array<T, 1> x = Vector<T>({T{1}, T{2}}, MemorySpace::kHost);
  Array<T, 1> y = Vector<T>({T{7}, T{8}}, MemorySpace::kHost);
  EXPECT_EQ(shift
                ->Apply(Transpose::kNo, TestFixture::Pow2(half), x.view(), T{1},
                        y.view())
                .code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(Fetch(y), (std::vector<T>{T{7}, T{8}}));
}

// ------------------------------------------------- sparse transpose

TYPED_TEST(RefusalsTest, SparseRefusesATransposeWhoseOffsetsOverflow) {
  // An empty 1 x max CSR matrix: its transpose would need max + 1 offsets.
  using T = TypeParam;
  const index_t max = std::numeric_limits<index_t>::max();
  Array<index_t, 1> offsets = Vector<index_t>({0, 0}, MemorySpace::kHost);
  Array<index_t, 1> indices = Vector<index_t>({}, MemorySpace::kHost);
  Array<T, 1> values = Vector<T>({}, MemorySpace::kHost);
  Result<CsrMatrix<T>> csr = MakeCsr<T>(1, max, offsets, indices, values);
  ASSERT_TRUE(csr.ok()) << csr.status().message();
  Result<SparseOperator<T>> op = MakeSparseOperator<T>(std::move(*csr));
  ASSERT_FALSE(op.ok());
  EXPECT_EQ(op.status().code(), ErrorCode::kOverflow);
  // The matrix is left with the caller.
  EXPECT_EQ(csr->rows(), 1);
  EXPECT_EQ(csr->cols(), max);
  EXPECT_EQ(csr->row_offsets().extent(0), 2);
}

}  // namespace
}  // namespace imce
