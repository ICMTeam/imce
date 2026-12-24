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
  out.reserve(values.size());
  for (const int v : values) {
    out.push_back(V<T>(v));
  }
  return out;
}

// [[1 2 0] [0 3 1] [4 0 0]]: A [1 2 3] = [5 9 4]. Row 2 of its lower
// triangle has no stored diagonal entry.
template <class T>
Sparse<T> Small() {
  return {3, 3, {0, 2, 4, 5}, {0, 1, 1, 2, 0}, Vs<T>({1, 2, 3, 1, 4})};
}

// [[2 0 0] [1 4 0] [0 2 8]]: a lower triangle with every diagonal entry.
template <class T>
Sparse<T> Lower() {
  return {3, 3, {0, 1, 3, 5}, {0, 0, 1, 1, 2}, Vs<T>({2, 1, 4, 2, 8})};
}

template <class T>
Array<T, 1> Vector(MemorySpace space, const std::vector<T>& values) {
  return Placed(HostArray(values), space);
}

// A 2-D array of `rows` x `cols` small integers (distinct), in the left or
// right layout, in `space`.
template <class T>
Array<T, 2> Dense(MemorySpace space, index_t rows, index_t cols, bool right) {
  std::vector<std::vector<T>> columns;
  columns.reserve(static_cast<std::size_t>(cols));
  for (index_t j = 0; j < cols; ++j) {
    std::vector<T> column;
    column.reserve(static_cast<std::size_t>(rows));
    for (index_t i = 0; i < rows; ++i) {
      column.push_back(V<T>(static_cast<int>((10 * j) + i + 1)));
    }
    columns.push_back(column);
  }
  return Placed(HostMatrix(columns, rows, right), space);
}

template <class T, rank_t Rank>
void ExpectSame(const Array<T, Rank>& array, const std::vector<T>& expected) {
  const std::vector<T> got = internal_sparse_test::FetchArray(array);
  ASSERT_EQ(got.size(), expected.size());
  for (std::size_t i = 0; i < got.size(); ++i) {
    EXPECT_TRUE(Same(got[i], expected[i])) << "element " << i;
  }
}

template <class T>
void ExpectValues(const Array<T, 1>& array, const std::vector<T>& expected) {
  ExpectSame(array, expected);
}

// Checks the code of a refused call and that every array it could write
// still holds its snapshot.
template <class T, class Call>
void ExpectRefused(ErrorCode code, Call call, const Array<T, 1>* out1,
                   const Array<T, 2>* out2) {
  const std::vector<T> before1 = out1 != nullptr
                                     ? internal_sparse_test::FetchArray(*out1)
                                     : std::vector<T>{};
  const std::vector<T> before2 = out2 != nullptr
                                     ? internal_sparse_test::FetchArray(*out2)
                                     : std::vector<T>{};
  EXPECT_EQ(call().code(), code);
  if (out1 != nullptr) {
    ExpectSame(*out1, before1);
  }
  if (out2 != nullptr) {
    ExpectSame(*out2, before2);
  }
}

TYPED_TEST(CusparseTest, ProviderIsBuiltExactlyWhenConfigured) {
  EXPECT_EQ(CusparseProviderBuilt(), kCusparseBuild);
}

TYPED_TEST(CusparseTest, MvChecksComeFirstAndWriteNothing) {
  using T = TypeParam;
  const MemorySpace host = MemorySpace::kHost;
  const CsrMatrix<T> a = Small<T>().Make(host);
  Array<T, 1> x = Vector(host, Vs<T>({1, 2, 3}));
  Array<T, 1> y = Vector(host, Vs<T>({7, 8, 9}));
  Array<T, 1> short_x = Vector(host, Vs<T>({1, 2}));
  ExpectRefused<T>(
      ErrorCode::kShape,
      [&] { return CusparseMv(V<T>(1), a, short_x.view(), V<T>(0), y.view()); },
      &y, nullptr);
  ExpectRefused<T>(
      ErrorCode::kInvalidArgument,  // y overlaps x
      [&] { return CusparseMv(V<T>(1), a, y.view(), V<T>(0), y.view()); }, &y,
      nullptr);
  // Strided vectors: row 1 of 2 x 3 arrays in the left layout.
  Array<T, 2> xs = Dense<T>(host, 2, 3, false);
  Array<T, 2> ys = Dense<T>(host, 2, 3, false);
  Result<ArrayView<T, 1>> x_strided = Slice(xs.view(), 0, 1);
  Result<ArrayView<T, 1>> y_strided = Slice(ys.view(), 0, 1);
  ASSERT_TRUE(x_strided.ok() && y_strided.ok());
  ExpectRefused<T>(
      ErrorCode::kInvalidArgument,
      [&] { return CusparseMv(V<T>(1), a, *x_strided, V<T>(0), y.view()); }, &y,
      nullptr);
  ExpectRefused<T>(
      ErrorCode::kInvalidArgument,
      [&] { return CusparseMv(V<T>(1), a, x.view(), V<T>(0), *y_strided); },
      nullptr, &ys);
  ExpectRefused<T>(
      HostCode(),
      [&] { return CusparseMv(V<T>(1), a, x.view(), V<T>(0), y.view()); }, &y,
      nullptr);
}

TYPED_TEST(CusparseTest, MmChecksComeFirstAndWriteNothing) {
  using T = TypeParam;
  const MemorySpace host = MemorySpace::kHost;
  const CsrMatrix<T> a = Small<T>().Make(host);
  Array<T, 2> b = Dense<T>(host, 3, 2, false);
  Array<T, 2> c_left = Dense<T>(host, 3, 2, false);
  Array<T, 2> c_right = Dense<T>(host, 3, 2, true);
  Array<T, 2> c_short = Dense<T>(host, 2, 2, false);
  ExpectRefused<T>(
      ErrorCode::kShape,
      [&] { return CusparseMm(V<T>(1), a, b.view(), V<T>(0), c_short.view()); },
      nullptr, &c_short);
  ExpectRefused<T>(
      ErrorCode::kInvalidArgument,  // B column-major, C row-major
      [&] { return CusparseMm(V<T>(1), a, b.view(), V<T>(0), c_right.view()); },
      nullptr, &c_right);
  ExpectRefused<T>(
      ErrorCode::kInvalidArgument,  // C overlaps B
      [&] { return CusparseMm(V<T>(1), a, b.view(), V<T>(0), b.view()); },
      nullptr, &b);
  ExpectRefused<T>(
      HostCode(),
      [&] { return CusparseMm(V<T>(1), a, b.view(), V<T>(0), c_left.view()); },
      nullptr, &c_left);
  // Singleton dimensions: B 1 x 1 and C 2 x 1 both row-major have strides
  // (1, 1), and both admit either order; the call passes the layout check.
  const Sparse<T> column{2, 1, {0, 1, 2}, {0, 0}, Vs<T>({1, 2})};
  const CsrMatrix<T> col = column.Make(host);
  Array<T, 2> b11 = Dense<T>(host, 1, 1, true);
  Array<T, 2> c21 = Dense<T>(host, 2, 1, true);
  ExpectRefused<T>(
      HostCode(),
      [&] { return CusparseMm(V<T>(1), col, b11.view(), V<T>(0), c21.view()); },
      nullptr, &c21);
}

TYPED_TEST(CusparseTest, SolveChecksComeFirstAndWriteNothing) {
  using T = TypeParam;
  const MemorySpace host = MemorySpace::kHost;
  const CsrMatrix<T> t = Lower<T>().Make(host);
  const CsrMatrix<T> missing = Small<T>().Make(host);
  const Sparse<T> wide{2, 3, {0, 1, 2}, {0, 1}, Vs<T>({1, 1})};
  const CsrMatrix<T> w = wide.Make(host);
  Array<T, 1> b = Vector(host, Vs<T>({1, 2, 3}));
  Array<T, 1> x = Vector(host, Vs<T>({7, 8, 9}));
  const auto lower = SparseTriangle::kLower;
  const auto non_unit = SparseDiagonal::kNonUnit;
  const auto solve = [&](SparseTriangle tr, SparseDiagonal dg,
                         const CsrMatrix<T>& m, const ArrayView<T, 1>& rhs,
                         const ArrayView<T, 1>& out) {
    return [=, &m] {
      return CusparseTriangularSolve(tr, dg, V<T>(1), m, rhs, out);
    };
  };
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  const auto bad_triangle = static_cast<SparseTriangle>(7);
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  const auto bad_diagonal = static_cast<SparseDiagonal>(7);
  ExpectRefused<T>(ErrorCode::kInvalidArgument,
                   solve(bad_triangle, non_unit, t, b.view(), x.view()), &x,
                   nullptr);
  ExpectRefused<T>(ErrorCode::kInvalidArgument,
                   solve(lower, bad_diagonal, t, b.view(), x.view()), &x,
                   nullptr);
  ExpectRefused<T>(ErrorCode::kShape,
                   solve(lower, non_unit, w, b.view(), x.view()), &x, nullptr);
  ExpectRefused<T>(ErrorCode::kInvalidArgument,  // x overlaps b
                   solve(lower, non_unit, t, x.view(), x.view()), &x, nullptr);
  // A row without a stored diagonal entry, refused as in sparse_blas.h
  // before the layout, the provider and the space.
  ExpectRefused<T>(ErrorCode::kInvalidArgument,
                   solve(lower, non_unit, missing, b.view(), x.view()), &x,
                   nullptr);
  Array<T, 2> rows = Dense<T>(host, 2, 3, false);
  Result<ArrayView<T, 1>> strided = Slice(rows.view(), 0, 1);
  ASSERT_TRUE(strided.ok());
  ExpectRefused<T>(ErrorCode::kInvalidArgument,
                   solve(lower, non_unit, t, b.view(), *strided), nullptr,
                   &rows);
  ExpectRefused<T>(HostCode(), solve(lower, non_unit, t, b.view(), x.view()),
                   &x, nullptr);
}

TYPED_TEST(CusparseTest, DeviceOperandsAreRefusedOnlyWithoutTheProvider) {
  using T = TypeParam;
  if (!kDeviceBuild) {
    GTEST_SKIP() << "no device in this build";
  }
  const MemorySpace device = MemorySpace::kDevice;
  const CsrMatrix<T> a = Small<T>().Make(device);
  const CsrMatrix<T> t = Lower<T>().Make(device);
  Array<T, 1> x = Vector(device, Vs<T>({1, 2, 3}));
  Array<T, 1> y = Vector(device, Vs<T>({7, 8, 9}));
  Array<T, 1> host_x = Vector(MemorySpace::kHost, Vs<T>({1, 2, 3}));
  Array<T, 2> b = Dense<T>(device, 3, 2, false);
  Array<T, 2> c = Dense<T>(device, 3, 2, false);
  ExpectRefused<T>(
      ErrorCode::kMemoryAccess,
      [&] { return CusparseMv(V<T>(1), a, host_x.view(), V<T>(0), y.view()); },
      &y, nullptr);
  // The missing diagonal of Small is refused with every build's device.
  ExpectRefused<T>(
      ErrorCode::kInvalidArgument,
      [&] {
        return CusparseTriangularSolve(SparseTriangle::kLower,
                                       SparseDiagonal::kNonUnit, V<T>(1), a,
                                       x.view(), y.view());
      },
      &y, nullptr);
  if (kCusparseBuild) {
    return;  // the accepted calls are tested below
  }
  ExpectRefused<T>(
      ErrorCode::kUnavailable,
      [&] { return CusparseMv(V<T>(1), a, x.view(), V<T>(0), y.view()); }, &y,
      nullptr);
  ExpectRefused<T>(
      ErrorCode::kUnavailable,
      [&] { return CusparseMm(V<T>(1), a, b.view(), V<T>(0), c.view()); },
      nullptr, &c);
  ExpectRefused<T>(
      ErrorCode::kUnavailable,
      [&] {
        return CusparseTriangularSolve(SparseTriangle::kLower,
                                       SparseDiagonal::kNonUnit, V<T>(1), t,
                                       x.view(), y.view());
      },
      &y, nullptr);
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
    // alpha = 0 and beta = 1: C unchanged, NaN included.
    for (const T v : RunMm(Which::kCusparse, V<T>(0), poisoned, nan_c, V<T>(1),
                           nan_c, right)) {
      EXPECT_TRUE(AllNan(v));
    }
    // No column (B has no rows): C = beta C.
    const Sparse<T> no_columns{3, 0, {0, 0, 0, 0}, {}, {}};
    const std::vector<std::vector<T>> b0(2);
    EXPECT_EQ(
        RunMm(Which::kCusparse, V<T>(1), no_columns, b0, V<T>(-1), b, right),
        Vs<T>({-1, -2, -3, 0, 1, -1}));
  }
  // Singleton dimensions in the right layout: A = [1; 2], B = [3].
  const Sparse<T> column{2, 1, {0, 1, 2}, {0, 0}, Vs<T>({1, 2})};
  EXPECT_EQ(RunMm(Which::kCusparse, V<T>(1), column, {Vs<T>({3})}, V<T>(0),
                  {Vs<T>({0, 0})}, true),
            Vs<T>({3, 6}));
  // A common order other than B's raw strides (review 2, finding 15): B 2 x 1
  // stored by rows has strides (1, 1), so column-major is chosen and B's
  // leading dimension must be 2: diag(1, 2) [3; 4] = [3; 8]. B is allocated
  // on the device in the right layout (Placed would keep a left one, whose
  // mapping is the same), and its strides are asserted before the call.
  {
    const Sparse<T> diagonal{2, 2, {0, 1, 2}, {0, 1}, Vs<T>({1, 2})};
    const CsrMatrix<T> matrix = diagonal.Make(MemorySpace::kDevice);
    const Array<T, 2> bh = HostMatrix<T>({Vs<T>({3, 4})}, 2, true);
    Result<Array<T, 2>> bd =
        CreateArray<T>(MemorySpace::kDevice, *MakeExtents(2, 1), LayoutRight{});
    ASSERT_TRUE(bd.ok());
    ASSERT_TRUE(Copy(bh, *bd).ok());
    ASSERT_EQ(bd->view().layout().stride(0), 1);
    ASSERT_EQ(bd->view().layout().stride(1), 1);
    Array<T, 2> cd =
        Placed(HostMatrix<T>({Vs<T>({0, 0})}, 2, true), MemorySpace::kDevice);
    const Status s =
        CusparseMm(V<T>(1), matrix, bd->view(), V<T>(0), cd.view());
    ASSERT_TRUE(s.ok()) << s.message();
    EXPECT_EQ(internal_sparse_test::FetchArray(cd), Vs<T>({3, 8}));
  }
  // B 1 x 3 stored by columns (strides (1, 1)) with C 2 x 3 stored by rows:
  // row-major is chosen and B's leading dimension must be 3:
  // [1; 2] [3 4 5] = [[3 4 5] [6 8 10]] (fetched column by column).
  {
    const CsrMatrix<T> matrix = column.Make(MemorySpace::kDevice);
    const Array<T, 2> bd =
        Placed(HostMatrix<T>({Vs<T>({3}), Vs<T>({4}), Vs<T>({5})}, 1, false),
               MemorySpace::kDevice);
    Array<T, 2> cd = Placed(
        HostMatrix<T>({Vs<T>({0, 0}), Vs<T>({0, 0}), Vs<T>({0, 0})}, 2, true),
        MemorySpace::kDevice);
    ASSERT_EQ(bd.view().layout().stride(0), 1);
    ASSERT_EQ(bd.view().layout().stride(1), 1);
    ASSERT_EQ(cd.view().layout().stride(0), 3);
    ASSERT_EQ(cd.view().layout().stride(1), 1);
    const Status s = CusparseMm(V<T>(1), matrix, bd.view(), V<T>(0), cd.view());
    ASSERT_TRUE(s.ok()) << s.message();
    EXPECT_EQ(internal_sparse_test::FetchArray(cd), Vs<T>({3, 6, 4, 8, 5, 10}));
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
