// SPDX-License-Identifier: Apache-2.0
// The refusals of foundation/linalg/factor (CTX-F-FACTOR): the provider
// selection; for every routine a matrix not stored by columns, extents that
// do not agree, an input element that is not finite, a written operand that
// shares memory with another, options outside their enumerators, pivots
// that do not describe a factor, operands in different spaces and device
// operands the build cannot serve. Each refused call has exactly one reason
// to be refused (its other operands are valid, distinct and finite), and
// the whole storage of every operand of the test (padding included) is
// compared bytewise with a copy taken immediately before that call.
#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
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

// ------------------------------------------------------------- operands

// A diagonally dominant matrix with distinct values; `shift` makes the
// matrices of a test differ (diagonal 4 + i + shift, padding -5 - shift).
template <class T>
Mat<T> Good(index_t rows, index_t cols, int shift) {
  Mat<T> a(rows, cols, 1, T{-5} - static_cast<T>(shift));
  for (index_t j = 0; j < cols; ++j) {
    for (index_t i = 0; i < rows; ++i) {
      a(i, j) = i == j ? T{4} + static_cast<T>(i + shift)
                       : T{1} / static_cast<T>(i + j + 2);
    }
  }
  return a;
}

// A vector of n elements base, base + 1, ...
template <class T>
Vec<T> Values(index_t n, int base) {
  Vec<T> v(n);
  for (index_t k = 0; k < n; ++k) {
    v[k] = static_cast<T>(base + k);
  }
  return v;
}

// Pivots k at k: valid for LuSolve() and LdltSolve().
Vec<index_t> Pivots(index_t n) {
  Vec<index_t> p(n);
  for (index_t k = 0; k < n; ++k) {
    p[k] = k;
  }
  return p;
}

// Pivots with the given values.
Vec<index_t> PivotsOf(const std::vector<index_t>& values) {
  Vec<index_t> p(static_cast<index_t>(values.size()));
  for (std::size_t k = 0; k < values.size(); ++k) {
    p[static_cast<index_t>(k)] = values[k];
  }
  return p;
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
  const auto size =
      static_cast<index_t>(a.data().size() * sizeof(T) / sizeof(index_t));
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

// ------------------------------------------------------------ snapshots

// The whole storage of an operand (every element, padding included).
struct Storage {
  const char* name;
  const void* data;
  std::size_t bytes;
};

template <class Operand>
Storage Of(const char* name, Operand& operand) {
  const auto& d = operand.data();
  return {name, d.data(), d.size() * sizeof(d[0])};
}

std::vector<std::uint8_t> BytesOf(const Storage& s) {
  std::vector<std::uint8_t> bytes(s.bytes);
  std::memcpy(bytes.data(), s.data, s.bytes);
  return bytes;
}

Status StatusOf(Status status) { return status; }

template <class T>
Status StatusOf(const Result<T>& result) {
  return result.status();
}

// Copies every operand, makes the call, expects `code` and every operand
// bytewise unchanged (NaN compared as bits).
template <class Call>
void ExpectRefused(const char* what, ErrorCode code,
                   const std::vector<Storage>& operands, const Call& call) {
  std::vector<std::vector<std::uint8_t>> before;
  before.reserve(operands.size());
  for (const Storage& s : operands) {
    before.push_back(BytesOf(s));
  }
  const auto result = call();
  const Status status = StatusOf(result);
  EXPECT_EQ(status.code(), code) << what << ": " << status.message();
  for (std::size_t k = 0; k < operands.size(); ++k) {
    EXPECT_TRUE(BytesOf(operands[k]) == before[k])
        << what << ": " << operands[k].name << " was written";
  }
}

// The operands of a call on a 3 x 3 matrix, distinct from each other.
template <class T>
struct Square {
  Mat<T> a = Good<T>(3, 3, 0);
  Mat<T> b = Good<T>(3, 2, 1);
  Mat<T> u = Good<T>(3, 3, 2);
  Mat<T> vt = Good<T>(3, 3, 3);
  Mat<T> inv = Good<T>(3, 3, 4);
  Vec<T> v = Values<T>(3, 10);
  Vec<T> w = Values<T>(3, 20);
  Vec<index_t> p = Pivots(3);

  std::vector<Storage> All() {
    return {Of("a", a),     Of("b", b), Of("u", u), Of("vt", vt),
            Of("inv", inv), Of("v", v), Of("w", w), Of("p", p)};
  }
};

// ------------------------------------------------------ provider selection

TEST(FactorProviders, SelectionRefusesWhatTheBuildCannotServe) {
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  const auto bad_provider = static_cast<FactorProvider>(9);
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  const auto bad_space = static_cast<MemorySpace>(9);
  EXPECT_TRUE(FactorProviderBuilt(FactorProvider::kImce));
  EXPECT_EQ(FactorProviderBuilt(FactorProvider::kLapack), kLapackBuild);
  EXPECT_EQ(FactorProviderBuilt(FactorProvider::kCusolver), kCusolverBuild);
  EXPECT_FALSE(FactorProviderBuilt(bad_provider));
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
      {bad_space, FactorProvider::kImce},
      {MemorySpace::kHost, bad_provider},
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
  EXPECT_EQ(device_before,
            kCusolverBuild ? FactorProvider::kCusolver : FactorProvider::kImce);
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

TYPED_TEST(FactorChecks, InputMatricesNotStoredByColumnsAreRefused) {
  using T = TypeParam;
  Square<T> s;
  const std::vector<Storage> all = s.All();
  const auto refused = [&](const char* what, const auto& call) {
    ExpectRefused(what, ErrorCode::kInvalidArgument, all, call);
  };
  const auto row = s.a.RowMajorView();
  refused("lu", [&] { return LuFactor<T>(row, s.p.View()); });
  refused("cholesky", [&] { return CholeskyFactor<T>(row); });
  refused("cholesky solve", [&] { return CholeskySolve<T>(row, s.b.View()); });
  refused("ldlt", [&] { return LdltFactor<T>(row, s.p.View()); });
  refused("ldlt solve",
          [&] { return LdltSolve<T>(row, s.p.View(), s.b.View()); });
  refused("qr", [&] { return QrFactor<T>(row, s.v.View()); });
  refused("pivoted qr",
          [&] { return QrPivotedFactor<T>(row, s.p.View(), s.v.View()); });
  refused("apply q", [&] {
    return QrApplyQ<T>(QrOperation::kQ, row, s.v.View(), s.b.View());
  });
  refused("least squares", [&] { return LeastSquares<T>(row, s.b.View()); });
  refused("singular values",
          [&] { return SingularValues<T>(row, s.v.View()); });
  refused("svd",
          [&] { return Svd<T>(row, s.v.View(), s.u.View(), s.vt.View()); });
  refused("symmetric", [&] {
    return SymmetricEigen<T>(EigenVectors::kNo, row, s.v.View());
  });
  refused("general",
          [&] { return GeneralEigenvalues<T>(row, s.v.View(), s.w.View()); });
  refused("determinant", [&] { return Determinant<T>(row, s.p.View()); });
  refused("inverse", [&] { return Inverse<T>(row, s.p.View(), s.inv.View()); });
}

TYPED_TEST(FactorChecks, OtherMatricesNotStoredByColumnsAreRefused) {
  using T = TypeParam;
  Square<T> s;
  const std::vector<Storage> all = s.All();
  const auto refused = [&](const char* what, const auto& call) {
    ExpectRefused(what, ErrorCode::kInvalidArgument, all, call);
  };
  refused("lu solve", [&] {
    return LuSolve<T>(s.a.View(), s.p.View(), s.b.RowMajorView());
  });
  refused("lu solve factor", [&] {
    return LuSolve<T>(s.a.RowMajorView(), s.p.View(), s.b.View());
  });
  refused("cholesky solve b",
          [&] { return CholeskySolve<T>(s.a.View(), s.b.RowMajorView()); });
  refused("ldlt solve b", [&] {
    return LdltSolve<T>(s.a.View(), s.p.View(), s.b.RowMajorView());
  });
  refused("apply q c", [&] {
    return QrApplyQ<T>(QrOperation::kQ, s.a.View(), s.v.View(),
                       s.b.RowMajorView());
  });
  refused("least squares b",
          [&] { return LeastSquares<T>(s.a.View(), s.b.RowMajorView()); });
  refused("svd u", [&] {
    return Svd<T>(s.a.View(), s.v.View(), s.u.RowMajorView(), s.vt.View());
  });
  refused("svd vt", [&] {
    return Svd<T>(s.a.View(), s.v.View(), s.u.View(), s.vt.RowMajorView());
  });
  refused("inverse output", [&] {
    return Inverse<T>(s.a.View(), s.p.View(), s.inv.RowMajorView());
  });
}

// -------------------------------------------------------------- extents

// Operands of disagreeing extents, distinct from each other.
template <class T>
struct Shapes {
  Mat<T> sq = Good<T>(3, 3, 0);
  Mat<T> rect = Good<T>(3, 2, 1);
  Mat<T> b2 = Good<T>(2, 2, 2);
  Mat<T> c2 = Good<T>(2, 2, 3);
  Mat<T> b3 = Good<T>(3, 2, 4);
  Mat<T> c3 = Good<T>(3, 2, 5);
  Mat<T> inv = Good<T>(3, 3, 6);
  Vec<T> v2 = Values<T>(2, 10);
  Vec<T> v3 = Values<T>(3, 20);
  Vec<T> x3 = Values<T>(3, 30);
  Vec<T> v4 = Values<T>(4, 40);
  Vec<index_t> p2 = Pivots(2);
  Vec<index_t> p3 = Pivots(3);

  std::vector<Storage> All() {
    return {Of("sq", sq), Of("rect", rect), Of("b2", b2),   Of("c2", c2),
            Of("b3", b3), Of("c3", c3),     Of("inv", inv), Of("v2", v2),
            Of("v3", v3), Of("x3", x3),     Of("v4", v4),   Of("p2", p2),
            Of("p3", p3)};
  }
};

TYPED_TEST(FactorChecks, ExtentsOfFactorsAndSolvesThatDoNotAgreeAreRefused) {
  using T = TypeParam;
  Shapes<T> s;
  const std::vector<Storage> all = s.All();
  const auto refused = [&](const char* what, const auto& call) {
    ExpectRefused(what, ErrorCode::kShape, all, call);
  };
  refused("lu not square",
          [&] { return LuFactor<T>(s.rect.View(), s.p3.View()); });
  refused("lu pivots", [&] { return LuFactor<T>(s.sq.View(), s.p2.View()); });
  refused("lu solve rhs",
          [&] { return LuSolve<T>(s.sq.View(), s.p3.View(), s.b2.View()); });
  refused("lu solve pivots",
          [&] { return LuSolve<T>(s.sq.View(), s.p2.View(), s.b3.View()); });
  refused("lu solve factor",
          [&] { return LuSolve<T>(s.rect.View(), s.p3.View(), s.b3.View()); });
  refused("cholesky", [&] { return CholeskyFactor<T>(s.rect.View()); });
  refused("cholesky solve",
          [&] { return CholeskySolve<T>(s.sq.View(), s.b2.View()); });
  refused("ldlt", [&] { return LdltFactor<T>(s.sq.View(), s.p2.View()); });
  refused("ldlt solve",
          [&] { return LdltSolve<T>(s.sq.View(), s.p3.View(), s.b2.View()); });
  refused("ldlt solve pivots",
          [&] { return LdltSolve<T>(s.sq.View(), s.p2.View(), s.b3.View()); });
  refused("determinant",
          [&] { return Determinant<T>(s.rect.View(), s.p3.View()); });
  refused("inverse",
          [&] { return Inverse<T>(s.sq.View(), s.p3.View(), s.b3.View()); });
  refused("inverse pivots",
          [&] { return Inverse<T>(s.sq.View(), s.p2.View(), s.inv.View()); });
}

TYPED_TEST(FactorChecks, ExtentsOfQrSvdAndEigenThatDoNotAgreeAreRefused) {
  using T = TypeParam;
  Shapes<T> s;
  const std::vector<Storage> all = s.All();
  const auto refused = [&](const char* what, const auto& call) {
    ExpectRefused(what, ErrorCode::kShape, all, call);
  };
  refused("qr tau", [&] { return QrFactor<T>(s.rect.View(), s.v3.View()); });
  refused("pivoted qr permutation", [&] {
    return QrPivotedFactor<T>(s.rect.View(), s.p3.View(), s.v2.View());
  });
  refused("pivoted qr tau", [&] {
    return QrPivotedFactor<T>(s.rect.View(), s.p2.View(), s.v3.View());
  });
  refused("apply q tau", [&] {
    return QrApplyQ<T>(QrOperation::kQ, s.rect.View(), s.v3.View(),
                       s.b3.View());
  });
  refused("apply q rows", [&] {
    return QrApplyQ<T>(QrOperation::kQ, s.rect.View(), s.v2.View(),
                       s.b2.View());
  });
  refused("least squares rows",
          [&] { return LeastSquares<T>(s.rect.View(), s.b2.View()); });
  refused("singular values",
          [&] { return SingularValues<T>(s.rect.View(), s.v3.View()); });
  refused("svd s", [&] {
    return Svd<T>(s.rect.View(), s.v3.View(), s.b3.View(), s.b2.View());
  });
  refused("svd u", [&] {
    return Svd<T>(s.rect.View(), s.v2.View(), s.b2.View(), s.c2.View());
  });
  refused("svd vt", [&] {
    return Svd<T>(s.rect.View(), s.v2.View(), s.b3.View(), s.c3.View());
  });
  refused("symmetric", [&] {
    return SymmetricEigen<T>(EigenVectors::kNo, s.rect.View(), s.v3.View());
  });
  refused("symmetric w", [&] {
    return SymmetricEigen<T>(EigenVectors::kNo, s.sq.View(), s.v4.View());
  });
  refused("general wi", [&] {
    return GeneralEigenvalues<T>(s.sq.View(), s.v3.View(), s.v2.View());
  });
  refused("general wr", [&] {
    return GeneralEigenvalues<T>(s.sq.View(), s.v2.View(), s.v3.View());
  });
  refused("general square", [&] {
    return GeneralEigenvalues<T>(s.rect.View(), s.v3.View(), s.x3.View());
  });
}

// ------------------------------------------------------- non-finite input

// Every factorisation of a matrix with `bad` in its lower triangle.
template <class T>
void ExpectNonFiniteRefused(T bad) {
  Square<T> s;
  s.a(2, 1) = bad;  // in the lower triangle: read by every routine
  const std::vector<Storage> all = s.All();
  const auto refused = [&](const char* what, const auto& call) {
    ExpectRefused(what, ErrorCode::kInvalidArgument, all, call);
  };
  const auto a = s.a.View();
  refused("lu", [&] { return LuFactor<T>(a, s.p.View()); });
  refused("cholesky", [&] { return CholeskyFactor<T>(a); });
  refused("ldlt", [&] { return LdltFactor<T>(a, s.p.View()); });
  refused("qr", [&] { return QrFactor<T>(a, s.v.View()); });
  refused("pivoted qr",
          [&] { return QrPivotedFactor<T>(a, s.p.View(), s.v.View()); });
  refused("least squares", [&] { return LeastSquares<T>(a, s.b.View()); });
  refused("singular values", [&] { return SingularValues<T>(a, s.v.View()); });
  refused("svd",
          [&] { return Svd<T>(a, s.v.View(), s.u.View(), s.vt.View()); });
  refused("symmetric",
          [&] { return SymmetricEigen<T>(EigenVectors::kYes, a, s.v.View()); });
  refused("general",
          [&] { return GeneralEigenvalues<T>(a, s.v.View(), s.w.View()); });
  refused("determinant", [&] { return Determinant<T>(a, s.p.View()); });
  refused("inverse", [&] { return Inverse<T>(a, s.p.View(), s.inv.View()); });
}

TYPED_TEST(FactorChecks, InputElementsThatAreNotFiniteAreRefused) {
  using T = TypeParam;
  for (const T bad :
       {std::numeric_limits<T>::quiet_NaN(), std::numeric_limits<T>::infinity(),
        -std::numeric_limits<T>::infinity()}) {
    ExpectNonFiniteRefused(bad);
  }
  // The strict upper triangle of a symmetric matrix is not read.
  Mat<T> s = Good<T>(3, 3, 0);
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

TYPED_TEST(FactorChecks, FactorOutputsSharingMemoryAreRefused) {
  using T = TypeParam;
  Square<T> s;
  const std::vector<Storage> all = s.All();
  const auto refused = [&](const char* what, const auto& call) {
    ExpectRefused(what, ErrorCode::kInvalidArgument, all, call);
  };
  const auto a = s.a.View();
  const auto pa = IndicesOver(s.a, 3);
  const auto va = VectorOver(s.a, 3, 1);
  refused("lu pivots over a", [&] { return LuFactor<T>(a, pa); });
  refused("ldlt pivots over a", [&] { return LdltFactor<T>(a, pa); });
  refused("qr tau over a", [&] { return QrFactor<T>(a, va); });
  refused("pivoted qr tau over a",
          [&] { return QrPivotedFactor<T>(a, s.p.View(), va); });
  refused("pivoted qr permutation over a",
          [&] { return QrPivotedFactor<T>(a, pa, s.v.View()); });
  refused("singular values over a", [&] { return SingularValues<T>(a, va); });
  refused("svd s over a",
          [&] { return Svd<T>(a, va, s.u.View(), s.vt.View()); });
  refused("svd u over vt",
          [&] { return Svd<T>(a, s.v.View(), s.u.View(), s.u.View()); });
  refused("svd u over a",
          [&] { return Svd<T>(a, s.v.View(), a, s.vt.View()); });
  refused("svd vt over a",
          [&] { return Svd<T>(a, s.v.View(), s.u.View(), a); });
  refused("symmetric w over a",
          [&] { return SymmetricEigen<T>(EigenVectors::kNo, a, va); });
  refused("general wr over wi",
          [&] { return GeneralEigenvalues<T>(a, s.v.View(), s.v.View()); });
  refused("general wi over a",
          [&] { return GeneralEigenvalues<T>(a, s.w.View(), va); });
  refused("determinant pivots over a", [&] { return Determinant<T>(a, pa); });
  refused("inverse over a", [&] { return Inverse<T>(a, s.p.View(), a); });
  refused("inverse pivots over a",
          [&] { return Inverse<T>(a, pa, s.inv.View()); });
}

TYPED_TEST(FactorChecks, SolveOutputsSharingMemoryAreRefused) {
  using T = TypeParam;
  Square<T> s;
  const std::vector<Storage> all = s.All();
  const auto refused = [&](const char* what, const auto& call) {
    ExpectRefused(what, ErrorCode::kInvalidArgument, all, call);
  };
  const auto a = s.a.View();
  refused("lu solve b over the factor",
          [&] { return LuSolve<T>(a, s.p.View(), a); });
  refused("cholesky solve b over l", [&] { return CholeskySolve<T>(a, a); });
  refused("ldlt solve b over the factor",
          [&] { return LdltSolve<T>(a, s.p.View(), a); });
  refused("apply q c over the factor",
          [&] { return QrApplyQ<T>(QrOperation::kQ, a, s.v.View(), a); });
  refused("apply q c over tau", [&] {
    return QrApplyQ<T>(QrOperation::kQ, a, s.v.View(), MatrixOver(s.v, 3, 1));
  });
  refused("least squares b over a", [&] { return LeastSquares<T>(a, a); });
}

// ---------------------------------------------------- options and pivots

TYPED_TEST(FactorChecks, OptionsOutsideTheirEnumeratorsAreRefused) {
  using T = TypeParam;
  Square<T> s;
  const std::vector<Storage> all = s.All();
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  const auto bad_operation = static_cast<QrOperation>(7);
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  const auto bad_vectors = static_cast<EigenVectors>(7);
  ExpectRefused("qr operation", ErrorCode::kInvalidArgument, all, [&] {
    return QrApplyQ<T>(bad_operation, s.a.View(), s.v.View(), s.b.View());
  });
  ExpectRefused("eigenvectors", ErrorCode::kInvalidArgument, all, [&] {
    return SymmetricEigen<T>(bad_vectors, s.a.View(), s.v.View());
  });
}

TYPED_TEST(FactorChecks, PivotsThatDoNotDescribeAFactorAreRefused) {
  using T = TypeParam;
  Mat<T> f = Good<T>(4, 4, 0);
  Mat<T> b = Good<T>(4, 1, 1);
  const std::vector<std::vector<index_t>> lu_bad = {
      {1, 0, 2, 3},   // below its step
      {0, 1, 4, 3},   // outside the matrix
      {-1, 1, 2, 3},  // negative
      {0, 1, 2, 5},   // outside the matrix at the last step
  };
  for (const auto& bad : lu_bad) {
    Vec<index_t> p = PivotsOf(bad);
    ExpectRefused("lu solve pivots", ErrorCode::kInvalidArgument,
                  {Of("f", f), Of("b", b), Of("p", p)},
                  [&] { return LuSolve<T>(f.View(), p.View(), b.View()); });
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
    Vec<index_t> p = PivotsOf(bad);
    ExpectRefused("ldlt solve pivots", ErrorCode::kInvalidArgument,
                  {Of("f", f), Of("b", b), Of("p", p)},
                  [&] { return LdltSolve<T>(f.View(), p.View(), b.View()); });
  }
}

// ---------------------------------------------------------------- spaces

TYPED_TEST(FactorChecks, OperandsInDifferentSpacesAreRefused) {
  using T = TypeParam;
  Square<T> s;
  const std::vector<Storage> all = s.All();
  const auto refused = [&](const char* what, const auto& call) {
    ExpectRefused(what, ErrorCode::kMemoryAccess, all, call);
  };
  const MemorySpace d = MemorySpace::kDevice;
  const auto a = s.a.View();
  refused("lu", [&] { return LuFactor<T>(a, s.p.View(d)); });
  refused("lu solve", [&] { return LuSolve<T>(a, s.p.View(), s.b.View(d)); });
  refused("cholesky solve", [&] { return CholeskySolve<T>(a, s.b.View(d)); });
  refused("ldlt", [&] { return LdltFactor<T>(a, s.p.View(d)); });
  refused("ldlt solve",
          [&] { return LdltSolve<T>(a, s.p.View(d), s.b.View()); });
  refused("qr", [&] { return QrFactor<T>(a, s.v.View(d)); });
  refused("pivoted qr",
          [&] { return QrPivotedFactor<T>(a, s.p.View(), s.v.View(d)); });
  refused("apply q", [&] {
    return QrApplyQ<T>(QrOperation::kQ, a, s.v.View(d), s.b.View());
  });
  refused("least squares", [&] { return LeastSquares<T>(a, s.b.View(d)); });
  refused("singular values", [&] { return SingularValues<T>(a, s.v.View(d)); });
  refused("svd",
          [&] { return Svd<T>(a, s.v.View(), s.u.View(d), s.vt.View()); });
  refused("symmetric",
          [&] { return SymmetricEigen<T>(EigenVectors::kNo, a, s.v.View(d)); });
  refused("general",
          [&] { return GeneralEigenvalues<T>(a, s.v.View(), s.w.View(d)); });
  refused("determinant", [&] { return Determinant<T>(a, s.p.View(d)); });
  refused("inverse", [&] { return Inverse<T>(a, s.p.View(), s.inv.View(d)); });
}

// The device cases below label host memory with the device: every refusal
// comes before any access.

TYPED_TEST(FactorChecks, DeviceOperandsOfRoutinesCusolverDoesNotServe) {
  using T = TypeParam;
  Square<T> s;
  const std::vector<Storage> all = s.All();
  const ErrorCode code =
      kCusolverBuild ? ErrorCode::kUnsupported : ErrorCode::kUnavailable;
  const auto refused = [&](const char* what, const auto& call) {
    ExpectRefused(what, code, all, call);
  };
  const MemorySpace d = MemorySpace::kDevice;
  const auto a = s.a.View(d);
  refused("ldlt", [&] { return LdltFactor<T>(a, s.p.View(d)); });
  refused("ldlt solve",
          [&] { return LdltSolve<T>(a, s.p.View(d), s.b.View(d)); });
  refused("pivoted qr",
          [&] { return QrPivotedFactor<T>(a, s.p.View(d), s.v.View(d)); });
  refused("least squares", [&] { return LeastSquares<T>(a, s.b.View(d)); });
  refused("general",
          [&] { return GeneralEigenvalues<T>(a, s.v.View(d), s.w.View(d)); });
  refused("determinant", [&] { return Determinant<T>(a, s.p.View(d)); });
  refused("inverse", [&] { return Inverse<T>(a, s.p.View(d), s.inv.View(d)); });
}

TYPED_TEST(FactorChecks, DeviceOperandsTheBuildCannotServeAreRefused) {
  using T = TypeParam;
  Square<T> s;
  Mat<T> wide = Good<T>(2, 3, 5);
  Vec<T> s2 = Values<T>(2, 30);
  Mat<T> u2 = Good<T>(2, 2, 6);
  Mat<T> vt2 = Good<T>(2, 3, 7);
  std::vector<Storage> all = s.All();
  all.insert(all.end(),
             {Of("wide", wide), Of("s2", s2), Of("u2", u2), Of("vt2", vt2)});
  const ErrorCode code =
      kCusolverBuild ? ErrorCode::kUnsupported : ErrorCode::kUnavailable;
  const auto refused = [&](const char* what, const auto& call) {
    ExpectRefused(what, code, all, call);
  };
  const MemorySpace d = MemorySpace::kDevice;
  // Wide matrices: unsupported by cuSOLVER, unavailable without it.
  refused("wide singular values",
          [&] { return SingularValues<T>(wide.View(d), s2.View(d)); });
  refused("wide svd", [&] {
    return Svd<T>(wide.View(d), s2.View(d), u2.View(d), vt2.View(d));
  });
  if (kCusolverBuild) {
    return;  // cuSOLVER serves the routines below
  }
  const auto a = s.a.View(d);
  refused("lu", [&] { return LuFactor<T>(a, s.p.View(d)); });
  refused("lu solve", [&] { return LuSolve<T>(a, s.p.View(d), s.b.View(d)); });
  refused("cholesky", [&] { return CholeskyFactor<T>(a); });
  refused("cholesky solve", [&] { return CholeskySolve<T>(a, s.b.View(d)); });
  refused("qr", [&] { return QrFactor<T>(a, s.v.View(d)); });
  refused("apply q", [&] {
    return QrApplyQ<T>(QrOperation::kQ, a, s.v.View(d), s.b.View(d));
  });
  refused("singular values", [&] { return SingularValues<T>(a, s.v.View(d)); });
  refused("svd",
          [&] { return Svd<T>(a, s.v.View(d), s.u.View(d), s.vt.View(d)); });
  refused("symmetric",
          [&] { return SymmetricEigen<T>(EigenVectors::kNo, a, s.v.View(d)); });
}

}  // namespace
}  // namespace imce::internal_factor_test
