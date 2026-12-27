// SPDX-License-Identifier: Apache-2.0
// Tests of matrix_operators.h (CTX-K-LINOP): the dense, banded, sparse and
// callback operators, on the host and (in the CUDA build) the device,
// against exact integer references (operator_test_support.h).
#include "imce/kernels/algebra/matrix_operators.h"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <string>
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
#include "imce/foundation/linalg/blas2.h"
#include "imce/foundation/linalg/blas_options.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/device.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "imce/kernels/algebra/linear_operator.h"
#include "operator_test_support.h"

namespace imce {
namespace {

using internal_operator_test::BandArray;
using internal_operator_test::BandPart;
using internal_operator_test::CheckOperator;
using internal_operator_test::CsrOf;
using internal_operator_test::DenseArray;
using internal_operator_test::Exact;
using internal_operator_test::Fetch;
using internal_operator_test::Generator;
using internal_operator_test::kDeviceBuild;
using internal_operator_test::RandomExact;
using internal_operator_test::ScalarTypes;
using internal_operator_test::Shapes;
using internal_operator_test::Spaces;
using internal_operator_test::Vector;
using internal_operator_test::VectorOf;

template <class T>
class MatrixOperatorsTest : public ::testing::Test {};
TYPED_TEST_SUITE(MatrixOperatorsTest, ScalarTypes);

TYPED_TEST(MatrixOperatorsTest, DeviceIsPresentExactlyInTheCudaBuild) {
  Result<Buffer<double>> buffer = CreateBuffer<double>(MemorySpace::kDevice, 1);
  if (kDeviceBuild) {
    EXPECT_TRUE(buffer.ok()) << buffer.status().message();
  } else {
    ASSERT_FALSE(buffer.ok());
    EXPECT_EQ(buffer.status().code(), ErrorCode::kUnavailable);
  }
}

TYPED_TEST(MatrixOperatorsTest, DenseAppliesAndReadsItsDiagonal) {
  using T = TypeParam;
  for (const MemorySpace space : Spaces()) {
    // The same cases in every space.
    Generator g(11);
    for (const auto& [m, n] : Shapes()) {
      const Exact a = RandomExact(m, n, g);
      Array<T, 2> storage = DenseArray<T>(a, space);
      Result<DenseOperator<T>> op = MakeDenseOperator<T>(storage.view());
      ASSERT_TRUE(op.ok()) << op.status().message();
      CheckOperator<T>(*op, a, space, g,
                       "dense " + std::to_string(m) + "x" + std::to_string(n));
    }
  }
}

TYPED_TEST(MatrixOperatorsTest, DenseOfASubviewWithALeadingDimension) {
  // A 3 x 2 part of a 5 x 4 matrix stored by columns: leading dimension 5.
  using T = TypeParam;
  for (const MemorySpace space : Spaces()) {
    // The same cases in every space.
    Generator g(12);
    const Exact whole = RandomExact(5, 4, g);
    Exact part(3, 2);
    for (index_t i = 0; i < 3; ++i) {
      for (index_t j = 0; j < 2; ++j) {
        part(i, j) = whole(i + 1, j + 2);
      }
    }
    Array<T, 2> storage = DenseArray<T>(whole, space);
    const std::array<index_t, 2> offsets{1, 2};
    Result<ArrayView<T, 2>> view =
        Subview(storage.view(), offsets, *MakeExtents(3, 2));
    ASSERT_TRUE(view.ok());
    Result<DenseOperator<T>> op = MakeDenseOperator<T>(*view);
    ASSERT_TRUE(op.ok()) << op.status().message();
    CheckOperator<T>(*op, part, space, g, "dense part");
  }
}

TYPED_TEST(MatrixOperatorsTest, BandedAppliesWithoutReadingOutsideTheBand) {
  using T = TypeParam;
  const std::vector<std::pair<index_t, index_t>> bands{{0, 0}, {1, 1}, {2, 0},
                                                       {0, 3}, {1, 2}, {6, 6}};
  for (const MemorySpace space : Spaces()) {
    // The same cases in every space.
    Generator g(21);
    for (const auto& [m, n] : Shapes()) {
      for (const auto& [kl, ku] : bands) {
        for (const index_t extra : {0, 2}) {
          const Exact a = BandPart(RandomExact(m, n, g), kl, ku);
          Array<T, 2> storage = BandArray<T>(a, kl, ku, extra, space);
          Result<BandedOperator<T>> op =
              MakeBandedOperator<T>(m, kl, ku, storage.view());
          ASSERT_TRUE(op.ok()) << op.status().message();
          EXPECT_EQ(op->lower(), kl);
          EXPECT_EQ(op->upper(), ku);
          CheckOperator<T>(*op, a, space, g,
                           "banded " + std::to_string(m) + "x" +
                               std::to_string(n) + " kl " + std::to_string(kl) +
                               " ku " + std::to_string(ku) + " extra " +
                               std::to_string(extra));
        }
      }
    }
  }
}

TYPED_TEST(MatrixOperatorsTest, SparseAppliesBothWaysAndReadsItsDiagonal) {
  using T = TypeParam;
  for (const MemorySpace space : Spaces()) {
    // The same cases in every space.
    Generator g(31);
    for (const auto& [m, n] : Shapes()) {
      for (const bool explicit_zeros : {false, true}) {
        // Half the elements zero: empty rows and a missing diagonal occur.
        const Exact a = RandomExact(m, n, g, 50);
        Result<SparseOperator<T>> op =
            MakeSparseOperator<T>(CsrOf<T>(a, explicit_zeros, space));
        ASSERT_TRUE(op.ok()) << op.status().message();
        CheckOperator<T>(*op, a, space, g,
                         "sparse " + std::to_string(m) + "x" +
                             std::to_string(n) +
                             (explicit_zeros ? " with explicit zeros" : ""));
      }
    }
  }
}

TYPED_TEST(MatrixOperatorsTest, SparseDiagonalIsZeroWhereARowStoresNone) {
  using T = TypeParam;
  for (const MemorySpace space : Spaces()) {
    Exact a(3, 3);
    a(0, 1) = 2;  // row 0 stores no diagonal element
    a(1, 1) = -3;
    a(2, 0) = 4;  // row 2 stores none either
    Result<SparseOperator<T>> op =
        MakeSparseOperator<T>(CsrOf<T>(a, false, space));
    ASSERT_TRUE(op.ok());
    Array<T, 1> d = Vector<T>({T{7}, T{7}, T{7}}, space);
    ASSERT_TRUE(op->Diagonal(d.view()).ok());
    EXPECT_EQ(Fetch(d), (std::vector<T>{T{0}, T{-3}, T{0}}));
  }
}

// An apply function on a dense matrix through Gemv(), counting its calls
// and recording the Transpose it is given.
template <class T>
struct GemvCallback {
  ReadOnlyArrayView<T, 2> a;
  MemorySpace space = MemorySpace::kHost;
  int* calls = nullptr;
  Transpose* last = nullptr;

  Status operator()(Transpose trans, const ReadOnlyArrayView<T, 1>& x,
                    const ArrayView<T, 1>& y) const {
    ++*calls;
    *last = trans;
    Status launched = Gemv<T>(trans, T{1}, a, x, T{0}, y).status();
    Status fenced = Fence(space);
    return launched.ok() ? fenced : launched;
  }
};

TYPED_TEST(MatrixOperatorsTest, CallbackWithoutDiagonalIsProbed) {
  using T = TypeParam;
  for (const MemorySpace space : Spaces()) {
    // The same cases in every space.
    Generator g(41);
    for (const auto& [m, n] : Shapes()) {
      const Exact a = RandomExact(m, n, g);
      Array<T, 2> storage = DenseArray<T>(a, space);
      int calls = 0;
      Transpose last = Transpose::kNo;
      Result op = MakeCallbackOperator<T>(
          m, n, space, GemvCallback<T>{storage.view(), space, &calls, &last});
      ASSERT_TRUE(op.ok()) << op.status().message();
      CheckOperator<T>(
          *op, a, space, g,
          "callback " + std::to_string(m) + "x" + std::to_string(n));
      // Probing the diagonal costs min(m, n) applications.
      calls = 0;
      const index_t k = m < n ? m : n;
      Array<T, 1> d =
          Vector<T>(std::vector<T>(static_cast<std::size_t>(k)), space);
      ASSERT_TRUE(op->Diagonal(d.view()).ok());
      EXPECT_EQ(calls, k);
    }
  }
}

TYPED_TEST(MatrixOperatorsTest, CallbackGetsTransposeForConjugateTranspose) {
  using T = TypeParam;
  for (const MemorySpace space : Spaces()) {
    // The same cases in every space.
    Generator g(42);
    const Exact a = RandomExact(3, 2, g);
    Array<T, 2> storage = DenseArray<T>(a, space);
    int calls = 0;
    Transpose last = Transpose::kNo;
    Result op = MakeCallbackOperator<T>(
        3, 2, space, GemvCallback<T>{storage.view(), space, &calls, &last});
    ASSERT_TRUE(op.ok());
    Array<T, 1> x = Vector<T>({T{1}, T{2}, T{3}}, space);
    Array<T, 1> y = Vector<T>({T{0}, T{0}}, space);
    ASSERT_TRUE(op->Apply(Transpose::kConjugateTranspose, T{1}, x.view(), T{0},
                          y.view())
                    .ok());
    EXPECT_EQ(last, Transpose::kTranspose);
    ASSERT_TRUE(op->Apply(Transpose::kNo, T{1}, y.view(), T{0}, x.view()).ok());
    EXPECT_EQ(last, Transpose::kNo);
    EXPECT_EQ(calls, 2);
  }
}

TYPED_TEST(MatrixOperatorsTest, CallbackWithDiagonalFunction) {
  using T = TypeParam;
  for (const MemorySpace space : Spaces()) {
    // The same cases in every space.
    Generator g(43);
    const Exact a = RandomExact(4, 5, g);
    Array<T, 2> storage = DenseArray<T>(a, space);
    Array<T, 1> diagonal =
        VectorOf<T>(internal_operator_test::ExactDiagonal(a), space);
    int calls = 0;
    int diagonal_calls = 0;
    Transpose last = Transpose::kNo;
    const ReadOnlyArrayView<T, 1> source = diagonal.view();
    Result op = MakeCallbackOperator<T>(
        4, 5, space, GemvCallback<T>{storage.view(), space, &calls, &last},
        [&diagonal_calls, source, space](const ArrayView<T, 1>& d) {
          ++diagonal_calls;
          return internal_operator_test::CopyInto<T>(space, source, d);
        });
    ASSERT_TRUE(op.ok());
    CheckOperator<T>(*op, a, space, g, "callback with diagonal");
    EXPECT_EQ(diagonal_calls, 1);
  }
}

TYPED_TEST(MatrixOperatorsTest, CallbackFailureIsReturnedAndYUnchanged) {
  using T = TypeParam;
  for (const MemorySpace space : Spaces()) {
    Result op = MakeCallbackOperator<T>(
        2, 2, space,
        [](Transpose, const ReadOnlyArrayView<T, 1>&, const ArrayView<T, 1>&) {
          return Status(ErrorCode::kProvider, "apply callback failed");
        },
        [](const ArrayView<T, 1>&) {
          return Status(ErrorCode::kConfiguration, "diagonal callback failed");
        });
    ASSERT_TRUE(op.ok());
    Array<T, 1> x = Vector<T>({T{1}, T{2}}, space);
    Array<T, 1> y = Vector<T>({T{5}, T{-6}}, space);
    const Status applied =
        op->Apply(Transpose::kNo, T{1}, x.view(), T{0}, y.view());
    EXPECT_EQ(applied.code(), ErrorCode::kProvider);
    EXPECT_EQ(applied.message(), "apply callback failed");
    EXPECT_EQ(Fetch(y), (std::vector<T>{T{5}, T{-6}}));
    const Status diagonal = op->Diagonal(y.view());
    EXPECT_EQ(diagonal.code(), ErrorCode::kConfiguration);
    EXPECT_EQ(diagonal.message(), "diagonal callback failed");
    EXPECT_EQ(Fetch(y), (std::vector<T>{T{5}, T{-6}}));
  }
}

TYPED_TEST(MatrixOperatorsTest, FailedProbeLeavesTheDiagonalUnchanged) {
  // A callback without a diagonal function whose second application fails:
  // the first probe has succeeded, yet d is left as it was.
  using T = TypeParam;
  for (const MemorySpace space : Spaces()) {
    Generator g(44);
    const Exact a = RandomExact(3, 3, g);
    Array<T, 2> storage = DenseArray<T>(a, space);
    int calls = 0;
    Transpose last = Transpose::kNo;
    const GemvCallback<T> gemv{storage.view(), space, &calls, &last};
    Result op = MakeCallbackOperator<T>(
        3, 3, space,
        [gemv, &calls](Transpose trans, const ReadOnlyArrayView<T, 1>& x,
                       const ArrayView<T, 1>& y) {
          if (calls == 1) {
            ++calls;
            return Status(ErrorCode::kProvider, "second application failed");
          }
          return gemv(trans, x, y);
        });
    ASSERT_TRUE(op.ok());
    Array<T, 1> d = Vector<T>({T{7}, T{8}, T{9}}, space);
    const Status status = op->Diagonal(d.view());
    EXPECT_EQ(status.code(), ErrorCode::kProvider);
    EXPECT_EQ(status.message(), "second application failed");
    EXPECT_EQ(calls, 2);
    EXPECT_EQ(Fetch(d), (std::vector<T>{T{7}, T{8}, T{9}}));
  }
}

TYPED_TEST(MatrixOperatorsTest, OutputsSharingTheMatrixMemoryAreRefused) {
  // Memory [1 2 3 4 5]: a 2 x 2 dense matrix (by columns) on the first four
  // elements, a 2 x 2 band storage (kl = 0, ku = 1) on the same four; the
  // outputs are the last two elements, which overlap the matrix at 4.
  using T = TypeParam;
  for (const MemorySpace space : Spaces()) {
    Array<T, 1> memory = Vector<T>({T{1}, T{2}, T{3}, T{4}, T{5}}, space);
    Result<Layout<2>> by_columns = MakeLayout(*MakeExtents(2, 2), LayoutLeft{});
    ASSERT_TRUE(by_columns.ok());
    Result<ArrayView<T, 2>> matrix =
        MakeArrayView(memory.view().elements(), *by_columns);
    const std::array<index_t, 1> at3{3};
    Result<ArrayView<T, 1>> tail = Subview(memory.view(), at3, *MakeExtents(2));
    ASSERT_TRUE(matrix.ok() && tail.ok());
    Array<T, 1> x = Vector<T>({T{1}, T{1}}, space);
    Result<DenseOperator<T>> dense = MakeDenseOperator<T>(*matrix);
    Result<BandedOperator<T>> banded = MakeBandedOperator<T>(2, 0, 1, *matrix);
    ASSERT_TRUE(dense.ok() && banded.ok());
    for (const LinearOperator<T>* op :
         {static_cast<const LinearOperator<T>*>(&*dense),
          static_cast<const LinearOperator<T>*>(&*banded)}) {
      EXPECT_EQ(op->Apply(Transpose::kNo, T{1}, x.view(), T{0}, *tail).code(),
                ErrorCode::kInvalidArgument);
      EXPECT_EQ(op->Diagonal(*tail).code(), ErrorCode::kInvalidArgument);
      EXPECT_EQ(Fetch(memory), (std::vector<T>{T{1}, T{2}, T{3}, T{4}, T{5}}));
    }
  }
}

TYPED_TEST(MatrixOperatorsTest, SparseHoldsACopyOfTheMatrix) {
  // A = [3 1; 0 4]. After the operator is made, the caller changes the
  // values of its matrix: the operator still applies A both ways and
  // reads diag(A).
  using T = TypeParam;
  for (const MemorySpace space : Spaces()) {
    Exact a(2, 2);
    a(0, 0) = 3;
    a(0, 1) = 1;
    a(1, 1) = 4;
    const CsrMatrix<T> csr = CsrOf<T>(a, false, space);
    ASSERT_EQ(csr.values().extent(0), 3);
    Result<SparseOperator<T>> op = MakeSparseOperator<T>(csr);
    ASSERT_TRUE(op.ok());
    const ArrayView<T, 1> kept = csr.values();
    Array<T, 1> changed = Vector<T>({T{-5}, T{-6}, T{-7}}, space);
    ASSERT_TRUE(
        internal_operator_test::CopyInto<T>(space, changed.view(), kept).ok());
    Array<T, 1> x = Vector<T>({T{1}, T{2}}, space);
    Array<T, 1> y = Vector<T>({T{0}, T{0}}, space);
    ASSERT_TRUE(op->Apply(Transpose::kNo, T{1}, x.view(), T{0}, y.view()).ok());
    EXPECT_EQ(Fetch(y), (std::vector<T>{T{5}, T{8}}));
    ASSERT_TRUE(
        op->Apply(Transpose::kTranspose, T{1}, x.view(), T{0}, y.view()).ok());
    EXPECT_EQ(Fetch(y), (std::vector<T>{T{3}, T{9}}));
    ASSERT_TRUE(op->Diagonal(y.view()).ok());
    EXPECT_EQ(Fetch(y), (std::vector<T>{T{3}, T{4}}));
  }
}

TYPED_TEST(MatrixOperatorsTest, EmptyInnerExtentScalesY) {
  // A 3 x 0 operator: op(A) x is zero, so y becomes beta y (the Reference
  // BLAS would return y unchanged).
  using T = TypeParam;
  for (const MemorySpace space : Spaces()) {
    Array<T, 2> storage = DenseArray<T>(Exact(3, 0), space);
    Result<DenseOperator<T>> op = MakeDenseOperator<T>(storage.view());
    ASSERT_TRUE(op.ok());
    Array<T, 1> x = Vector<T>({}, space);
    Array<T, 1> y = Vector<T>({T{1}, T{-2}, T{3}}, space);
    ASSERT_TRUE(
        op->Apply(Transpose::kNo, T{5}, x.view(), T{-2}, y.view()).ok());
    EXPECT_EQ(Fetch(y), (std::vector<T>{T{-2}, T{4}, T{-6}}));
  }
}

TYPED_TEST(MatrixOperatorsTest, AlphaZeroBetaOneLeavesNaNInY) {
  using T = TypeParam;
  const T nan = std::numeric_limits<T>::quiet_NaN();
  for (const MemorySpace space : Spaces()) {
    Array<T, 2> storage = DenseArray<T>(Exact(2, 2), space);
    Result<DenseOperator<T>> op = MakeDenseOperator<T>(storage.view());
    ASSERT_TRUE(op.ok());
    Array<T, 1> x = Vector<T>({nan, nan}, space);
    Array<T, 1> y = Vector<T>({nan, T{4}}, space);
    ASSERT_TRUE(op->Apply(Transpose::kNo, T{0}, x.view(), T{1}, y.view()).ok());
    const std::vector<T> out = Fetch(y);
    EXPECT_TRUE(std::isnan(out[0]));
    EXPECT_EQ(out[1], T{4});
  }
}

}  // namespace
}  // namespace imce
