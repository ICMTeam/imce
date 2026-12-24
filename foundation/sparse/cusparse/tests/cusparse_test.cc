// SPDX-License-Identifier: Apache-2.0
// Tests of the refusals and conventions of the cuSPARSE provider
// (CTX-F-FACTOR A3, sparse_cusparse.h): the provider is built exactly
// when configured; the checks of sparse_blas.h come first, with its
// errors, then the layout, the provider and the space; a refusal writes
// nothing; and the cases sparse_blas.h states for alpha = 0, beta = 0,
// beta = 1, a matrix without entries or columns, the unused triangle and
// a unit diagonal give the stated results. The data are small integers,
// so every expected value is exact (written in the test) and every partial
// result is computed exactly by any order of the operations.
#include <gtest/gtest.h>

#include <cstddef>
#include <vector>

#include "cusparse_test_support.h"
#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/array/scalars/complex.h"
#include "imce/foundation/array/scalars/view_operations.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/sparse/sparse_blas.h"
#include "imce/foundation/sparse/sparse_cusparse.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "sparse_test_support.h"

namespace imce::internal_cusparse_test {
namespace {

template <class T>
class CusparseTest : public ::testing::Test {};
TYPED_TEST_SUITE(CusparseTest, internal_sparse_test::ScalarTypes);

// T from a small integer.
template <class T>
T V(int v) {
  return T(static_cast<Real<T>>(v));
}

template <class T>
std::vector<T> Vs(const std::vector<int>& values) {
  std::vector<T> out;
  for (const int v : values) {
    out.push_back(V<T>(v));
  }
  return out;
}

// [[1 2 0] [0 3 1] [4 0 0]]: A [1 2 3] = [5 9 4].
template <class T>
Sparse<T> Small() {
  return {3, 3, {0, 2, 4, 5}, {0, 1, 1, 2, 0}, Vs<T>({1, 2, 3, 1, 4})};
}

template <class T>
Array<T, 1> Vector(MemorySpace space, const std::vector<T>& values) {
  return Placed(HostArray(values), space);
}

template <class T>
void ExpectValues(const Array<T, 1>& array, const std::vector<T>& expected) {
  const std::vector<T> got = internal_sparse_test::FetchArray(array);
  ASSERT_EQ(got.size(), expected.size());
  for (std::size_t i = 0; i < got.size(); ++i) {
    EXPECT_TRUE(Same(got[i], expected[i])) << "element " << i;
  }
}

TYPED_TEST(CusparseTest, ProviderIsBuiltExactlyWhenConfigured) {
  EXPECT_EQ(CusparseProviderBuilt(), kCusparseBuild);
}

TYPED_TEST(CusparseTest, ProductChecksComeFirstAndWriteNothing) {
  using T = TypeParam;
  const MemorySpace host = MemorySpace::kHost;
  const CsrMatrix<T> a = Small<T>().Make(host);
  const std::vector<T> y0 = Vs<T>({7, 8, 9});
  Array<T, 1> x = Vector(host, Vs<T>({1, 2, 3}));
  Array<T, 1> y = Vector(host, y0);
  Array<T, 1> short_x = Vector(host, Vs<T>({1, 2}));
  EXPECT_EQ(CusparseMv(V<T>(1), a, short_x.view(), V<T>(0), y.view()).code(),
            ErrorCode::kShape);
  EXPECT_EQ(CusparseMv(V<T>(1), a, y.view(), V<T>(0), y.view()).code(),
            ErrorCode::kInvalidArgument);  // y overlaps x
  // A strided vector (row 1 of a 2 x 3 array in the left layout).
  Result<Array<T, 2>> rows = CreateArray<T>(host, *MakeExtents(2, 3));
  ASSERT_TRUE(rows.ok());
  Result<ArrayView<T, 1>> strided = Slice(rows->view(), 0, 1);
  ASSERT_TRUE(strided.ok());
  EXPECT_EQ(CusparseMv(V<T>(1), a, *strided, V<T>(0), y.view()).code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(CusparseMv(V<T>(1), a, x.view(), V<T>(0), *strided).code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(CusparseMv(V<T>(1), a, x.view(), V<T>(0), y.view()).code(),
            HostCode());
  ExpectValues(y, y0);
  // CusparseMm: B and C in different orders, then host operands.
  Result<Array<T, 2>> b = CreateArray<T>(host, *MakeExtents(3, 2));
  Result<Array<T, 2>> c_left = CreateArray<T>(host, *MakeExtents(3, 2));
  Result<Array<T, 2>> c_right =
      CreateArray<T>(host, *MakeExtents(3, 2), LayoutRight{});
  Result<Array<T, 2>> c_short = CreateArray<T>(host, *MakeExtents(2, 2));
  ASSERT_TRUE(b.ok() && c_left.ok() && c_right.ok() && c_short.ok());
  EXPECT_EQ(CusparseMm(V<T>(1), a, b->view(), V<T>(0), c_short->view()).code(),
            ErrorCode::kShape);
  EXPECT_EQ(CusparseMm(V<T>(1), a, b->view(), V<T>(0), c_right->view()).code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(CusparseMm(V<T>(1), a, b->view(), V<T>(0), c_left->view()).code(),
            HostCode());
}

TYPED_TEST(CusparseTest, SolveChecksComeFirstAndWriteNothing) {
  using T = TypeParam;
  const MemorySpace host = MemorySpace::kHost;
  const CsrMatrix<T> a = Small<T>().Make(host);
  const Sparse<T> wide{2, 3, {0, 1, 2}, {0, 1}, Vs<T>({1, 1})};
  const CsrMatrix<T> w = wide.Make(host);
  Array<T, 1> b = Vector(host, Vs<T>({1, 2, 3}));
  const std::vector<T> x0 = Vs<T>({7, 8, 9});
  Array<T, 1> x = Vector(host, x0);
  const auto lower = SparseTriangle::kLower;
  const auto non_unit = SparseDiagonal::kNonUnit;
  EXPECT_EQ(CusparseTriangularSolve(static_cast<SparseTriangle>(7), non_unit,
                                    V<T>(1), a, b.view(), x.view())
                .code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(CusparseTriangularSolve(lower, static_cast<SparseDiagonal>(7),
                                    V<T>(1), a, b.view(), x.view())
                .code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(
      CusparseTriangularSolve(lower, non_unit, V<T>(1), w, b.view(), x.view())
          .code(),
      ErrorCode::kShape);
  EXPECT_EQ(
      CusparseTriangularSolve(lower, non_unit, V<T>(1), a, x.view(), x.view())
          .code(),
      ErrorCode::kInvalidArgument);  // x overlaps b
  Result<Array<T, 2>> rows = CreateArray<T>(host, *MakeExtents(2, 3));
  ASSERT_TRUE(rows.ok());
  Result<ArrayView<T, 1>> strided = Slice(rows->view(), 0, 1);
  ASSERT_TRUE(strided.ok());
  EXPECT_EQ(
      CusparseTriangularSolve(lower, non_unit, V<T>(1), a, b.view(), *strided)
          .code(),
      ErrorCode::kInvalidArgument);
  EXPECT_EQ(
      CusparseTriangularSolve(lower, non_unit, V<T>(1), a, b.view(), x.view())
          .code(),
      HostCode());
  ExpectValues(x, x0);
}

TYPED_TEST(CusparseTest, DeviceOperandsAreRefusedOnlyWithoutTheProvider) {
  using T = TypeParam;
  if (!kDeviceBuild) {
    GTEST_SKIP() << "no device in this build";
  }
  const MemorySpace device = MemorySpace::kDevice;
  const CsrMatrix<T> a = Small<T>().Make(device);
  Array<T, 1> x = Vector(device, Vs<T>({1, 2, 3}));
  Array<T, 1> y = Vector(device, Vs<T>({7, 8, 9}));
  Array<T, 1> host_x = Vector(MemorySpace::kHost, Vs<T>({1, 2, 3}));
  EXPECT_EQ(CusparseMv(V<T>(1), a, host_x.view(), V<T>(0), y.view()).code(),
            ErrorCode::kMemoryAccess);
  EXPECT_EQ(CusparseMv(V<T>(1), a, x.view(), V<T>(0), y.view()).code(),
            DeviceCode());
  // A row of the lower triangle without a stored diagonal entry (row 2 of
  // Small) is refused under a non-unit diagonal, after the provider check.
  const std::vector<T> x0 = Vs<T>({7, 8, 9});
  Array<T, 1> out = Vector(device, x0);
  EXPECT_EQ(
      CusparseTriangularSolve(SparseTriangle::kLower, SparseDiagonal::kNonUnit,
                              V<T>(1), a, x.view(), out.view())
          .code(),
      kCusparseBuild ? ErrorCode::kInvalidArgument : ErrorCode::kUnavailable);
  ExpectValues(out, x0);
}

// Runs CusparseMv on device copies and returns y.
template <class T>
std::vector<T> Mv(T alpha, const Sparse<T>& a, const std::vector<T>& x, T beta,
                  const std::vector<T>& y0) {
  return RunMv(Which::kCusparse, alpha, a, x, beta, y0);
}

TYPED_TEST(CusparseTest, MvConventions) {
  using T = TypeParam;
  if (!kProviderRuns) {
    GTEST_SKIP() << "the provider does not run in this build";
  }
  const std::vector<T> nan3(3, Nan<T>());
  const std::vector<T> x = Vs<T>({1, 2, 3});
  // beta = 0: y is not read.
  EXPECT_EQ(Mv(V<T>(1), Small<T>(), x, V<T>(0), nan3), Vs<T>({5, 9, 4}));
  EXPECT_EQ(Mv(V<T>(2), Small<T>(), x, V<T>(-1), Vs<T>({1, 1, 1})),
            Vs<T>({9, 17, 7}));
  // alpha = 0: neither A nor x is read.
  Sparse<T> poisoned = Small<T>();
  poisoned.values.assign(poisoned.values.size(), Nan<T>());
  EXPECT_EQ(Mv(V<T>(0), poisoned, nan3, V<T>(2), x), Vs<T>({2, 4, 6}));
  EXPECT_EQ(Mv(V<T>(0), poisoned, nan3, V<T>(0), nan3), Vs<T>({0, 0, 0}));
  // alpha = 0 and beta = 1: y unchanged, NaN included.
  const std::vector<T> kept = Mv(V<T>(0), poisoned, nan3, V<T>(1), nan3);
  for (const T v : kept) {
    EXPECT_TRUE(AllNan(v));
  }
  // No stored entry, and no column: y = beta y.
  const Sparse<T> empty{3, 3, {0, 0, 0, 0}, {}, {}};
  EXPECT_EQ(Mv(V<T>(1), empty, x, V<T>(3), x), Vs<T>({3, 6, 9}));
  const Sparse<T> no_columns{3, 0, {0, 0, 0, 0}, {}, {}};
  EXPECT_EQ(Mv(V<T>(1), no_columns, {}, V<T>(-2), x), Vs<T>({-2, -4, -6}));
  // No row: nothing to do.
  const Sparse<T> no_rows{0, 3, {0}, {}, {}};
  EXPECT_TRUE(Mv(V<T>(1), no_rows, x, V<T>(0), {}).empty());
}

TYPED_TEST(CusparseTest, MmConventions) {
  using T = TypeParam;
  if (!kProviderRuns) {
    GTEST_SKIP() << "the provider does not run in this build";
  }
  const std::vector<std::vector<T>> b{Vs<T>({1, 2, 3}), Vs<T>({0, -1, 1})};
  const std::vector<std::vector<T>> nan_c(2, std::vector<T>(3, Nan<T>()));
  Sparse<T> poisoned = Small<T>();
  poisoned.values.assign(poisoned.values.size(), Nan<T>());
  for (const bool right : {false, true}) {
    SCOPED_TRACE(right ? "right layout" : "left layout");
    // beta = 0: C is not read. A [0 -1 1] = [-2 -2 0].
    EXPECT_EQ(
        RunMm(Which::kCusparse, V<T>(1), Small<T>(), b, V<T>(0), nan_c, right),
        Vs<T>({5, 9, 4, -2, -2, 0}));
    EXPECT_EQ(
        RunMm(Which::kCusparse, V<T>(1), Small<T>(), b, V<T>(1), b, right),
        Vs<T>({6, 11, 7, -2, -3, 1}));
    // alpha = 0: neither A nor B is read.
    EXPECT_EQ(
        RunMm(Which::kCusparse, V<T>(0), poisoned, nan_c, V<T>(-1), b, right),
        Vs<T>({-1, -2, -3, 0, 1, -1}));
    const Sparse<T> empty{3, 3, {0, 0, 0, 0}, {}, {}};
    EXPECT_EQ(RunMm(Which::kCusparse, V<T>(1), empty, b, V<T>(2), b, right),
              Vs<T>({2, 4, 6, 0, -2, 2}));
  }
}

TYPED_TEST(CusparseTest, SolveUsesOnlyTheGivenTriangleAndDiagonal) {
  using T = TypeParam;
  if (!kProviderRuns) {
    GTEST_SKIP() << "the provider does not run in this build";
  }
  const T nan = Nan<T>();
  // Lower triangle [[2] [1 4] [0 2 8]] with NaN stored above the diagonal:
  // T [1 2 3] = [2 9 28].
  const Sparse<T> lower{3,
                        3,
                        {0, 2, 4, 6},
                        {0, 2, 0, 1, 1, 2},
                        {V<T>(2), nan, V<T>(1), V<T>(4), V<T>(2), V<T>(8)}};
  EXPECT_EQ(RunSolve(Which::kCusparse, true, false, V<T>(1), lower,
                     Vs<T>({2, 9, 28})),
            Vs<T>({1, 2, 3}));
  // alpha = 2: T x = 2 [1 0 2] = [2 0 4] gives x = [1, -1/4, 9/16]
  // (dyadic, exact): 2 / 2, (0 - 1) / 4, (4 - 2 (-1/4)) / 8.
  using R = Real<T>;
  EXPECT_EQ(
      RunSolve(Which::kCusparse, true, false, V<T>(2), lower, Vs<T>({1, 0, 2})),
      (std::vector<T>{T(R{1}), T(R{-0.25}), T(R{0.5625})}));
  // The upper triangle of its transpose, NaN stored below the diagonal:
  // [[2 1 0] [. 4 2] [. . 8]] [3 2 1] = [8 10 8].
  const Sparse<T> upper{3,
                        3,
                        {0, 2, 5, 6},
                        {0, 1, 0, 1, 2, 2},
                        {V<T>(2), V<T>(1), nan, V<T>(4), V<T>(2), V<T>(8)}};
  EXPECT_EQ(RunSolve(Which::kCusparse, false, false, V<T>(1), upper,
                     Vs<T>({8, 10, 8})),
            Vs<T>({3, 2, 1}));
  // A unit diagonal: the stored diagonal (NaN) is not used.
  // [[1] [1 1] [0 2 1]] [1 2 3] = [1 3 7].
  const Sparse<T> unit{
      3, 3, {0, 1, 3, 5}, {0, 0, 1, 1, 2}, {nan, V<T>(1), nan, V<T>(2), nan}};
  EXPECT_EQ(
      RunSolve(Which::kCusparse, true, true, V<T>(1), unit, Vs<T>({1, 3, 7})),
      Vs<T>({1, 2, 3}));
  // A unit diagonal and no stored entry: x = alpha b.
  const Sparse<T> empty{3, 3, {0, 0, 0, 0}, {}, {}};
  EXPECT_EQ(
      RunSolve(Which::kCusparse, true, true, V<T>(2), empty, Vs<T>({1, 2, 3})),
      Vs<T>({2, 4, 6}));
  // Order 0: nothing to do.
  const Sparse<T> none{0, 0, {0}, {}, {}};
  EXPECT_TRUE(
      RunSolve(Which::kCusparse, true, false, V<T>(1), none, {}).empty());
}

}  // namespace
}  // namespace imce::internal_cusparse_test
