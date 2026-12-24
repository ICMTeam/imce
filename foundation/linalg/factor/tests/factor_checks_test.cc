// SPDX-License-Identifier: Apache-2.0
// The refusals of foundation/linalg/factor (CTX-F-FACTOR): the provider
// selection; for every routine a matrix not stored by columns, extents that
// do not agree, an input element that is not finite, a written operand that
// shares memory with another, options outside their enumerators, pivots
// that do not describe a factor, operands in different spaces and device
// operands the build cannot serve. After each refusal every operand is
// compared with a copy taken before the call.
#include <gtest/gtest.h>

#include <cstddef>
#include <cstring>
#include <limits>
#include <vector>

#include "factor_test_support.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/dense_factor.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"

namespace imce::internal_factor_test {
namespace {

template <class T>
class FactorChecks : public ::testing::Test {
 protected:
  void SetUp() override { SelectHost(FactorProvider::kImce); }
};

using Types = ::testing::Types<float, double>;
TYPED_TEST_SUITE(FactorChecks, Types);

// Bytes equal (NaN compared as bits).
template <class T>
bool Same(const std::vector<T>& a, const std::vector<T>& b) {
  return a.size() == b.size() &&
         std::memcmp(a.data(), b.data(), a.size() * sizeof(T)) == 0;
}

// A diagonally dominant matrix with distinct values (padding -5).
template <class T>
Mat<T> Good(index_t rows, index_t cols) {
  Mat<T> a(rows, cols, 1, T{-5});
  for (index_t j = 0; j < cols; ++j) {
    for (index_t i = 0; i < rows; ++i) {
      a(i, j) = i == j ? T{4} + static_cast<T>(i)
                       : T{1} / static_cast<T>(i + j + 2);
    }
  }
  return a;
}

// A rank-1 index view over the storage of a matrix of T (for the overlap
// refusals, which come before any access).
template <class T>
ArrayView<index_t, 1> IndicesOver(Mat<T>& a, index_t n) {
  Result<Extents<1>> extents = MakeExtents(n);
  Result<Layout<1>> layout = MakeLayout(*extents);
  // Only the addresses are compared before the refusal.
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
  auto* data = reinterpret_cast<index_t*>(a.data().data());
  const auto size = static_cast<index_t>(a.data().size() * sizeof(T) /
                                         sizeof(index_t));
  Result<ArrayView<index_t, 1>> view = MakeArrayView(
      imce::View<index_t>(data, size, MemorySpace::kHost), *layout);
  EXPECT_TRUE(view.ok());
  return *view;
}

// A rank-1 view of T over the storage of a matrix, from `offset`.
template <class T>
ArrayView<T, 1> VectorOver(Mat<T>& a, index_t n, index_t offset) {
  Result<Extents<1>> extents = MakeExtents(n);
  Result<Layout<1>> layout = MakeLayout(*extents);
  Result<ArrayView<T, 1>> view = MakeArrayView(
      imce::View<T>(a.data().data() + offset,
                    static_cast<index_t>(a.data().size()) - offset,
                    MemorySpace::kHost),
      *layout);
  EXPECT_TRUE(view.ok());
  return *view;
}

// A matrix view over the storage of a vector.
template <class T>
ArrayView<T, 2> MatrixOver(Vec<T>& v, index_t rows, index_t cols) {
  Result<Extents<2>> extents = MakeExtents(rows, cols);
  Result<Layout<2>> layout = MakeLayout(*extents);
  Result<ArrayView<T, 2>> view = MakeArrayView(
      imce::View<T>(v.data().data(), static_cast<index_t>(v.data().size()),
                    MemorySpace::kHost),
      *layout);
  EXPECT_TRUE(view.ok());
  return *view;
}

struct Case {
  const char* name;
  Status status;
};

void ExpectAll(const std::vector<Case>& cases, ErrorCode code) {
  for (const Case& c : cases) {
    EXPECT_EQ(c.status.code(), code) << c.name << ": " << c.status.message();
  }
}

// ------------------------------------------------------ provider selection

TEST(FactorProviders, SelectionRefusesWhatTheBuildCannotServe) {
  EXPECT_TRUE(FactorProviderBuilt(FactorProvider::kImce));
  EXPECT_EQ(FactorProviderBuilt(FactorProvider::kLapack), kLapackBuild);
  EXPECT_EQ(FactorProviderBuilt(FactorProvider::kCusolver), kCusolverBuild);
  EXPECT_FALSE(FactorProviderBuilt(static_cast<FactorProvider>(9)));
  EXPECT_EQ(SelectedFactorProvider(MemorySpace::kHost),
            kLapackBuild ? FactorProvider::kLapack : FactorProvider::kImce)
      << "the default: the provider when it is built in";
  ASSERT_TRUE(
      SelectFactorProvider(MemorySpace::kHost, FactorProvider::kImce).ok());
  const struct {
    MemorySpace space;
    FactorProvider provider;
  } bad[] = {
      {MemorySpace::kHost, FactorProvider::kCusolver},
      {MemorySpace::kDevice, FactorProvider::kLapack},
      {static_cast<MemorySpace>(9), FactorProvider::kImce},
      {MemorySpace::kHost, static_cast<FactorProvider>(9)},
  };
  for (const auto& b : bad) {
    EXPECT_EQ(SelectFactorProvider(b.space, b.provider).code(),
              ErrorCode::kInvalidArgument);
    EXPECT_EQ(SelectedFactorProvider(MemorySpace::kHost),
              FactorProvider::kImce);
  }
  const Status lapack =
      SelectFactorProvider(MemorySpace::kHost, FactorProvider::kLapack);
  if (kLapackBuild) {
    EXPECT_TRUE(lapack.ok());
    EXPECT_EQ(SelectedFactorProvider(MemorySpace::kHost),
              FactorProvider::kLapack);
  } else {
    EXPECT_EQ(lapack.code(), ErrorCode::kUnavailable);
    EXPECT_EQ(SelectedFactorProvider(MemorySpace::kHost),
              FactorProvider::kImce);
  }
  const FactorProvider device_before =
      SelectedFactorProvider(MemorySpace::kDevice);
  EXPECT_EQ(device_before, kCusolverBuild ? FactorProvider::kCusolver
                                          : FactorProvider::kImce);
  const Status cusolver =
      SelectFactorProvider(MemorySpace::kDevice, FactorProvider::kCusolver);
  EXPECT_EQ(cusolver.ok(), kCusolverBuild);
  if (!kCusolverBuild) {
    EXPECT_EQ(cusolver.code(), ErrorCode::kUnavailable);
  }
  EXPECT_EQ(SelectedFactorProvider(MemorySpace::kDevice), device_before);
  ASSERT_TRUE(
      SelectFactorProvider(MemorySpace::kHost, FactorProvider::kImce).ok());
}

// ------------------------------------------------------------- layouts

TYPED_TEST(FactorChecks, MatricesNotStoredByColumnsAreRefused) {
  using T = TypeParam;
  Mat<T> a = Good<T>(3, 3);
  Mat<T> b = Good<T>(3, 2);
  Mat<T> c = Good<T>(3, 3);
  Vec<T> v(3);
  Vec<T> w(3);
  Vec<index_t> p(3);
  const std::vector<T> a0 = a.data();
  const std::vector<T> b0 = b.data();
  const std::vector<T> c0 = c.data();
  const auto row = a.RowMajorView();
  const auto rowb = b.RowMajorView();
  ExpectAll(
      {
          {"lu", LuFactor<T>(row, p.View())},
          {"lu solve", LuSolve<T>(c.View(), p.View(), rowb)},
          {"cholesky", CholeskyFactor<T>(row)},
          {"cholesky solve", CholeskySolve<T>(row, b.View())},
          {"ldlt", LdltFactor<T>(row, p.View())},
          {"ldlt solve", LdltSolve<T>(row, p.View(), b.View())},
          {"qr", QrFactor<T>(row, v.View())},
          {"pivoted qr", QrPivotedFactor<T>(row, p.View(), v.View())},
          {"apply q", QrApplyQ<T>(QrOperation::kQ, row, v.View(), b.View())},
          {"least squares", LeastSquares<T>(row, b.View())},
          {"singular values", SingularValues<T>(row, v.View())},
          {"svd", Svd<T>(row, v.View(), c.View(), c.View())},
          {"symmetric", SymmetricEigen<T>(EigenVectors::kNo, row, v.View())},
          {"general", GeneralEigenvalues<T>(row, v.View(), w.View())},
          {"determinant", Determinant<T>(row, p.View()).status()},
          {"inverse", Inverse<T>(row, p.View(), c.View())},
      },
      ErrorCode::kInvalidArgument);
  EXPECT_TRUE(Same(a.data(), a0));
  EXPECT_TRUE(Same(b.data(), b0));
  EXPECT_TRUE(Same(c.data(), c0));
}

// -------------------------------------------------------------- extents

TYPED_TEST(FactorChecks, ExtentsThatDoNotAgreeAreRefused) {
  using T = TypeParam;
  Mat<T> sq = Good<T>(3, 3);
  Mat<T> rect = Good<T>(3, 2);
  Mat<T> b2 = Good<T>(2, 2);
  Mat<T> b3 = Good<T>(3, 2);
  Vec<T> v2(2);
  Vec<T> v3(3);
  Vec<T> v4(4);
  Vec<index_t> p2(2);
  Vec<index_t> p3(3);
  const std::vector<T> sq0 = sq.data();
  const std::vector<T> rect0 = rect.data();
  const std::vector<T> b20 = b2.data();
  const std::vector<T> b30 = b3.data();
  ExpectAll(
      {
          {"lu not square", LuFactor<T>(rect.View(), p3.View())},
          {"lu pivots", LuFactor<T>(sq.View(), p2.View())},
          {"lu solve rhs", LuSolve<T>(sq.View(), p3.View(), b2.View())},
          {"lu solve pivots", LuSolve<T>(sq.View(), p2.View(), b3.View())},
          {"lu solve factor", LuSolve<T>(rect.View(), p3.View(), b3.View())},
          {"cholesky", CholeskyFactor<T>(rect.View())},
          {"cholesky solve", CholeskySolve<T>(sq.View(), b2.View())},
          {"ldlt", LdltFactor<T>(sq.View(), p2.View())},
          {"ldlt solve", LdltSolve<T>(sq.View(), p3.View(), b2.View())},
          {"qr tau", QrFactor<T>(rect.View(), v3.View())},
          {"pivoted qr permutation",
           QrPivotedFactor<T>(rect.View(), p3.View(), v2.View())},
          {"pivoted qr tau",
           QrPivotedFactor<T>(rect.View(), p2.View(), v3.View())},
          {"apply q tau",
           QrApplyQ<T>(QrOperation::kQ, rect.View(), v3.View(), b3.View())},
          {"apply q rows",
           QrApplyQ<T>(QrOperation::kQ, rect.View(), v2.View(), b2.View())},
          {"least squares rows", LeastSquares<T>(rect.View(), b2.View())},
          {"singular values", SingularValues<T>(rect.View(), v3.View())},
          {"svd s", Svd<T>(rect.View(), v3.View(), b3.View(), b2.View())},
          {"svd u", Svd<T>(rect.View(), v2.View(), b2.View(), b2.View())},
          {"svd vt", Svd<T>(rect.View(), v2.View(), b3.View(), b3.View())},
          {"symmetric",
           SymmetricEigen<T>(EigenVectors::kNo, rect.View(), v3.View())},
          {"symmetric w",
           SymmetricEigen<T>(EigenVectors::kNo, sq.View(), v4.View())},
          {"general", GeneralEigenvalues<T>(sq.View(), v3.View(), v2.View())},
          {"general square",
           GeneralEigenvalues<T>(rect.View(), v3.View(), v3.View())},
          {"determinant", Determinant<T>(rect.View(), p3.View()).status()},
          {"inverse", Inverse<T>(sq.View(), p3.View(), b3.View())},
      },
      ErrorCode::kShape);
  EXPECT_TRUE(Same(sq.data(), sq0));
  EXPECT_TRUE(Same(rect.data(), rect0));
  EXPECT_TRUE(Same(b2.data(), b20));
  EXPECT_TRUE(Same(b3.data(), b30));
}

// ------------------------------------------------------- non-finite input

TYPED_TEST(FactorChecks, InputElementsThatAreNotFiniteAreRefused) {
  using T = TypeParam;
  for (const T bad : {std::numeric_limits<T>::quiet_NaN(),
                      std::numeric_limits<T>::infinity(),
                      -std::numeric_limits<T>::infinity()}) {
    Mat<T> a = Good<T>(3, 3);
    a(2, 1) = bad;  // in the lower triangle: read by every routine
    Mat<T> b = Good<T>(3, 3);
    Vec<T> v(3, 1, T{7});
    Vec<T> w(3, 1, T{7});
    Vec<index_t> p(3, 1, -3);
    const std::vector<T> a0 = a.data();
    const std::vector<T> b0 = b.data();
    const std::vector<T> v0 = v.data();
    const std::vector<index_t> p0 = p.data();
    ExpectAll(
        {
            {"lu", LuFactor<T>(a.View(), p.View())},
            {"cholesky", CholeskyFactor<T>(a.View())},
            {"ldlt", LdltFactor<T>(a.View(), p.View())},
            {"qr", QrFactor<T>(a.View(), v.View())},
            {"pivoted qr", QrPivotedFactor<T>(a.View(), p.View(), v.View())},
            {"least squares", LeastSquares<T>(a.View(), b.View())},
            {"singular values", SingularValues<T>(a.View(), v.View())},
            {"svd", Svd<T>(a.View(), v.View(), b.View(), b.View())},
            {"symmetric",
             SymmetricEigen<T>(EigenVectors::kYes, a.View(), v.View())},
            {"general", GeneralEigenvalues<T>(a.View(), v.View(), w.View())},
            {"determinant", Determinant<T>(a.View(), p.View()).status()},
            {"inverse", Inverse<T>(a.View(), p.View(), b.View())},
        },
        ErrorCode::kInvalidArgument);
    EXPECT_TRUE(Same(a.data(), a0));
    EXPECT_TRUE(Same(b.data(), b0));
    EXPECT_TRUE(Same(v.data(), v0));
    EXPECT_TRUE(Same(w.data(), v0));
    EXPECT_EQ(p.data(), p0);
  }
  // The strict upper triangle of a symmetric matrix is not read.
  Mat<T> s = Good<T>(3, 3);
  for (index_t j = 0; j < 3; ++j) {
    for (index_t i = j; i < 3; ++i) {
      s(i, j) = i == j ? T{4} : T{1};
    }
  }
  s(0, 2) = std::numeric_limits<T>::quiet_NaN();
  Mat<T> s2 = s;
  Mat<T> s3 = s;
  Vec<index_t> p(3);
  Vec<T> w(3);
  EXPECT_TRUE(CholeskyFactor<T>(s.View()).ok());
  EXPECT_TRUE(LdltFactor<T>(s2.View(), p.View()).ok());
  EXPECT_TRUE(SymmetricEigen<T>(EigenVectors::kNo, s3.View(), w.View()).ok());
}

// --------------------------------------------------------------- overlap

TYPED_TEST(FactorChecks, WrittenOperandsSharingMemoryAreRefused) {
  using T = TypeParam;
  Mat<T> a = Good<T>(3, 3);
  Mat<T> b = Good<T>(3, 2);
  Mat<T> c = Good<T>(3, 3);
  Vec<T> v(3);
  Vec<T> w(3);
  Vec<index_t> p(3);
  for (index_t k = 0; k < 3; ++k) {
    p[k] = k;  // valid LU and LDLT pivots
  }
  const std::vector<T> a0 = a.data();
  const std::vector<T> b0 = b.data();
  const std::vector<T> c0 = c.data();
  const std::vector<T> v0 = v.data();
  const std::vector<index_t> p0 = p.data();
  const auto pa = IndicesOver(a, 3);
  const auto va = VectorOver(a, 3, 1);
  ExpectAll(
      {
          {"lu pivots over a", LuFactor<T>(a.View(), pa)},
          {"lu solve b over the factor",
           LuSolve<T>(a.View(), p.View(), a.View())},
          {"cholesky solve b over l", CholeskySolve<T>(a.View(), a.View())},
          {"ldlt pivots over a", LdltFactor<T>(a.View(), pa)},
          {"ldlt solve b over the factor",
           LdltSolve<T>(a.View(), p.View(), a.View())},
          {"qr tau over a", QrFactor<T>(a.View(), va)},
          {"pivoted qr tau over a",
           QrPivotedFactor<T>(a.View(), p.View(), va)},
          {"pivoted qr permutation over a",
           QrPivotedFactor<T>(a.View(), pa, v.View())},
          {"apply q c over the factor",
           QrApplyQ<T>(QrOperation::kQ, a.View(), v.View(), a.View())},
          {"apply q c over tau",
           QrApplyQ<T>(QrOperation::kQ, c.View(), v.View(),
                       MatrixOver(v, 3, 1))},
          {"least squares b over a", LeastSquares<T>(a.View(), a.View())},
          {"singular values over a", SingularValues<T>(a.View(), va)},
          {"svd s over a", Svd<T>(a.View(), va, c.View(), c.View())},
          {"svd u over vt", Svd<T>(a.View(), v.View(), c.View(), c.View())},
          {"symmetric w over a",
           SymmetricEigen<T>(EigenVectors::kNo, a.View(), va)},
          {"general wr over wi",
           GeneralEigenvalues<T>(a.View(), v.View(), v.View())},
          {"general wi over a", GeneralEigenvalues<T>(a.View(), w.View(), va)},
          {"determinant pivots over a",
           Determinant<T>(a.View(), pa).status()},
          {"inverse over a", Inverse<T>(a.View(), p.View(), a.View())},
      },
      ErrorCode::kInvalidArgument);
  EXPECT_TRUE(Same(a.data(), a0));
  EXPECT_TRUE(Same(b.data(), b0));
  EXPECT_TRUE(Same(c.data(), c0));
  EXPECT_TRUE(Same(v.data(), v0));
  EXPECT_EQ(p.data(), p0);
}

// ---------------------------------------------------- options and pivots

TYPED_TEST(FactorChecks, OptionsOutsideTheirEnumeratorsAreRefused) {
  using T = TypeParam;
  Mat<T> a = Good<T>(3, 3);
  Mat<T> c = Good<T>(3, 2);
  Vec<T> v(3);
  const std::vector<T> a0 = a.data();
  const std::vector<T> c0 = c.data();
  ExpectAll({{"qr operation", QrApplyQ<T>(static_cast<QrOperation>(7),
                                          a.View(), v.View(), c.View())},
             {"eigenvectors", SymmetricEigen<T>(static_cast<EigenVectors>(7),
                                                a.View(), v.View())}},
            ErrorCode::kInvalidArgument);
  EXPECT_TRUE(Same(a.data(), a0));
  EXPECT_TRUE(Same(c.data(), c0));
}

TYPED_TEST(FactorChecks, PivotsThatDoNotDescribeAFactorAreRefused) {
  using T = TypeParam;
  Mat<T> f = Good<T>(4, 4);
  Mat<T> b = Good<T>(4, 1);
  const std::vector<T> b0 = b.data();
  const std::vector<std::vector<index_t>> lu_bad = {
      {1, 0, 2, 3},   // below its step
      {0, 1, 4, 3},   // outside the matrix
      {-1, 1, 2, 3},  // negative
      {0, 1, 2, 5},   // outside the matrix at the last step
  };
  for (const auto& bad : lu_bad) {
    Vec<index_t> p(4);
    for (index_t k = 0; k < 4; ++k) {
      p[k] = bad[static_cast<std::size_t>(k)];
    }
    EXPECT_EQ(LuSolve<T>(f.View(), p.View(), b.View()).code(),
              ErrorCode::kInvalidArgument);
  }
  const std::vector<std::vector<index_t>> ldlt_bad = {
      {-2, 1, 2, 3},   // a 2 x 2 block without its pair
      {-2, -3, 2, 3},  // a pair that disagrees
      {0, 1, 2, -4},   // a block starting at the last row
      {-1, -1, 2, 3},  // the second row interchanged with row 0
      {-6, -6, 2, 3},  // outside the matrix
      {0, 0, 2, 3},    // a 1 x 1 pivot before its row
      {0, 1, 2, 4},    // a 1 x 1 pivot outside the matrix
  };
  for (const auto& bad : ldlt_bad) {
    Vec<index_t> p(4);
    for (index_t k = 0; k < 4; ++k) {
      p[k] = bad[static_cast<std::size_t>(k)];
    }
    EXPECT_EQ(LdltSolve<T>(f.View(), p.View(), b.View()).code(),
              ErrorCode::kInvalidArgument);
  }
  EXPECT_TRUE(Same(b.data(), b0));
}

// ---------------------------------------------------------------- spaces

TYPED_TEST(FactorChecks, OperandsInDifferentSpacesAreRefused) {
  using T = TypeParam;
  Mat<T> a = Good<T>(3, 3);
  Mat<T> b = Good<T>(3, 3);
  Vec<T> v(3);
  Vec<T> w(3);
  Vec<index_t> p(3);
  const std::vector<T> a0 = a.data();
  const std::vector<T> b0 = b.data();
  const MemorySpace d = MemorySpace::kDevice;
  ExpectAll(
      {
          {"lu", LuFactor<T>(a.View(), p.View(d))},
          {"lu solve", LuSolve<T>(a.View(), p.View(), b.View(d))},
          {"cholesky solve", CholeskySolve<T>(a.View(), b.View(d))},
          {"ldlt", LdltFactor<T>(a.View(), p.View(d))},
          {"ldlt solve", LdltSolve<T>(a.View(), p.View(d), b.View())},
          {"qr", QrFactor<T>(a.View(), v.View(d))},
          {"pivoted qr", QrPivotedFactor<T>(a.View(), p.View(), v.View(d))},
          {"apply q",
           QrApplyQ<T>(QrOperation::kQ, a.View(), v.View(d), b.View())},
          {"least squares", LeastSquares<T>(a.View(), b.View(d))},
          {"singular values", SingularValues<T>(a.View(), v.View(d))},
          {"svd", Svd<T>(a.View(), v.View(), b.View(d), b.View())},
          {"symmetric",
           SymmetricEigen<T>(EigenVectors::kNo, a.View(), v.View(d))},
          {"general", GeneralEigenvalues<T>(a.View(), v.View(), w.View(d))},
          {"determinant", Determinant<T>(a.View(), p.View(d)).status()},
          {"inverse", Inverse<T>(a.View(), p.View(), b.View(d))},
      },
      ErrorCode::kMemoryAccess);
  EXPECT_TRUE(Same(a.data(), a0));
  EXPECT_TRUE(Same(b.data(), b0));
}

TYPED_TEST(FactorChecks, DeviceOperandsTheBuildCannotServeAreRefused) {
  using T = TypeParam;
  Mat<T> a = Good<T>(3, 3);
  Mat<T> b = Good<T>(3, 3);
  Vec<T> v(3);
  Vec<T> w(3);
  Vec<index_t> p(3);
  const std::vector<T> a0 = a.data();
  const std::vector<T> b0 = b.data();
  const MemorySpace d = MemorySpace::kDevice;
  // Host memory labelled with the device: every refusal comes before any
  // access. With cuSOLVER only the routines it does not serve are called.
  ExpectAll(
      {
          {"ldlt", LdltFactor<T>(a.View(d), p.View(d))},
          {"ldlt solve", LdltSolve<T>(a.View(d), p.View(d), b.View(d))},
          {"pivoted qr",
           QrPivotedFactor<T>(a.View(d), p.View(d), v.View(d))},
          {"least squares", LeastSquares<T>(a.View(d), b.View(d))},
          {"general", GeneralEigenvalues<T>(a.View(d), v.View(d), w.View(d))},
          {"determinant", Determinant<T>(a.View(d), p.View(d)).status()},
          {"inverse", Inverse<T>(a.View(d), p.View(d), b.View(d))},
      },
      kCusolverBuild ? ErrorCode::kUnsupported : ErrorCode::kUnavailable);
  Mat<T> wide = Good<T>(2, 3);
  Vec<T> s2(2);
  Mat<T> u2 = Good<T>(2, 2);
  Mat<T> vt2 = Good<T>(2, 3);
  Mat<T> u3 = Good<T>(3, 3);
  if (kCusolverBuild) {
    ExpectAll({{"wide singular values",
                SingularValues<T>(wide.View(d), s2.View(d))},
               {"wide svd", Svd<T>(wide.View(d), s2.View(d), u2.View(d),
                                   vt2.View(d))}},
              ErrorCode::kUnsupported);
  } else {
    ExpectAll(
        {
            {"lu", LuFactor<T>(a.View(d), p.View(d))},
            {"lu solve", LuSolve<T>(a.View(d), p.View(d), b.View(d))},
            {"cholesky", CholeskyFactor<T>(a.View(d))},
            {"cholesky solve", CholeskySolve<T>(a.View(d), b.View(d))},
            {"qr", QrFactor<T>(a.View(d), v.View(d))},
            {"apply q",
             QrApplyQ<T>(QrOperation::kQ, a.View(d), v.View(d), b.View(d))},
            {"singular values", SingularValues<T>(a.View(d), v.View(d))},
            {"svd", Svd<T>(a.View(d), v.View(d), b.View(d), u3.View(d))},
            {"symmetric",
             SymmetricEigen<T>(EigenVectors::kNo, a.View(d), v.View(d))},
            {"wide singular values",
             SingularValues<T>(wide.View(d), s2.View(d))},
        },
        ErrorCode::kUnavailable);
  }
  EXPECT_TRUE(Same(a.data(), a0));
  EXPECT_TRUE(Same(b.data(), b0));
}

}  // namespace
}  // namespace imce::internal_factor_test
