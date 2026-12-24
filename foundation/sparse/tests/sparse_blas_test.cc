// SPDX-License-Identifier: Apache-2.0
// Tests of sparse_blas.h (CTX-F-SPARSE, A1, and the exact part of A2):
// SparseMv, SparseMm and SparseTriangularSolve in every space of the build,
// and SparseAdd, SparseMultiply, SparseTranspose and
// SparseConjugateTranspose on the host, with their conventions and
// refusals. The data are small Gaussian integers (real integers for the
// real types), so every result is exact in any order of the operations;
// the expected values are the dense definitions of sparse_test_support.h
// evaluated in exact integer arithmetic.
#include "imce/foundation/sparse/sparse_blas.h"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <tuple>
#include <utility>
#include <vector>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/element_wise.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/array/scalars/view_operations.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/device.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "sparse_test_support.h"

namespace imce::internal_sparse_test {
namespace {

template <class T>
class SparseBlasTest : public ::testing::Test {};
TYPED_TEST_SUITE(SparseBlasTest, ScalarTypes);

// NaN in every component.
template <class T>
T Nan() {
  if constexpr (kComplex<T>) {
    using R = decltype(T{}.real());
    return T(std::numeric_limits<R>::quiet_NaN(),
             std::numeric_limits<R>::quiet_NaN());
  } else {
    return std::numeric_limits<T>::quiet_NaN();
  }
}

// Whether every component of `value` is NaN.
template <class T>
bool AllNan(T value) {
  if constexpr (kComplex<T>) {
    return std::isnan(value.real()) && std::isnan(value.imag());
  } else {
    return std::isnan(value);
  }
}

// A vector of `values` in `space`.
template <class T>
Array<T, 1> Vector(MemorySpace space, const std::vector<Exact>& values) {
  std::vector<T> host;
  host.reserve(values.size());
  for (const Exact& e : values) {
    host.push_back(ToScalar<T>(e));
  }
  return Placed(HostArray(host), space);
}

template <class T>
std::vector<Exact> RandomVector(Generator& g, index_t n) {
  std::vector<Exact> v;
  v.reserve(static_cast<std::size_t>(n));
  for (index_t i = 0; i < n; ++i) {
    v.push_back(SmallValue<T>(g));
  }
  return v;
}

// The scalars of the products: (alpha, beta) pairs of the cases.
template <class T>
std::vector<std::pair<Exact, Exact>> Scalars() {
  std::vector<std::pair<Exact, Exact>> s{
      {{2, 0}, {-1, 0}}, {{1, 0}, {0, 0}}, {{-3, 0}, {1, 0}}, {{0, 0}, {3, 0}}};
  if (kComplex<T>) {
    s.push_back({{1, 2}, {3, -1}});
    s.push_back({{0, -1}, {0, 0}});
  }
  return s;
}

// y_ref = alpha A x + beta y.
std::vector<Exact> MvReference(Exact alpha, const Dense& a,
                               const std::vector<Exact>& x, Exact beta,
                               const std::vector<Exact>& y) {
  std::vector<Exact> out(y.size());
  for (index_t i = 0; i < a.rows; ++i) {
    Exact s;
    for (index_t j = 0; j < a.cols; ++j) {
      s += a(i, j) * x[static_cast<std::size_t>(j)];
    }
    out[static_cast<std::size_t>(i)] =
        (alpha * s) + (beta * y[static_cast<std::size_t>(i)]);
  }
  return out;
}

TYPED_TEST(SparseBlasTest, MvMatchesTheDenseProduct) {
  using T = TypeParam;
  Generator g(11);
  const std::vector<std::pair<index_t, index_t>> shapes{
      {1, 1}, {6, 4}, {4, 9}, {23, 23}, {50, 31}, {0, 3}, {3, 0}};
  for (const MemorySpace space : Spaces()) {
    for (const auto& [m, n] : shapes) {
      const std::vector<Entry> entries = RandomEntries<T>(g, m, n, 0.3);
      const Dense dense = DenseOf(m, n, entries);
      Result<CsrMatrix<T>> a = ToSpace(Csr<T>(m, n, entries), space);
      ASSERT_TRUE(a.ok());
      for (const auto& [alpha, beta] : Scalars<T>()) {
        const std::vector<Exact> x = RandomVector<T>(g, n);
        const std::vector<Exact> y0 = RandomVector<T>(g, m);
        Array<T, 1> xd = Vector<T>(space, x);
        Array<T, 1> yd = Vector<T>(space, y0);
        ASSERT_TRUE(SparseMv(ToScalar<T>(alpha), *a, xd.view(),
                             ToScalar<T>(beta), yd.view())
                        .ok());
        ASSERT_TRUE(Fence(space).ok());
        const std::vector<T> y = FetchArray(yd);
        const std::vector<Exact> expected =
            MvReference(alpha, dense, x, beta, y0);
        for (index_t i = 0; i < m; ++i) {
          EXPECT_TRUE(Equals(y[static_cast<std::size_t>(i)],
                             expected[static_cast<std::size_t>(i)]))
              << SpaceName(space) << " " << m << "x" << n << " row " << i
              << ": " << Show(y[static_cast<std::size_t>(i)]) << " vs "
              << Show(expected[static_cast<std::size_t>(i)]);
        }
      }
    }
  }
}

TYPED_TEST(SparseBlasTest, MvConventionsAndStridedViews) {
  using T = TypeParam;
  const std::vector<Entry> entries{
      {0, 0, {1, 0}}, {0, 2, {2, 0}}, {1, 1, {3, 0}}, {2, 0, {4, 0}}};
  for (const MemorySpace space : Spaces()) {
    Result<CsrMatrix<T>> a = ToSpace(Csr<T>(3, 3, entries), space);
    ASSERT_TRUE(a.ok());
    // beta = 0: y is not read (NaN there gives no NaN).
    Array<T, 1> x = Vector<T>(space, {{1, 0}, {2, 0}, {3, 0}});
    Array<T, 1> y = Placed(HostArray(std::vector<T>(3, Nan<T>())), space);
    ASSERT_TRUE(SparseMv(T(1), *a, x.view(), T(0), y.view()).ok());
    std::vector<T> out = FetchArray(y);
    EXPECT_TRUE(Equals(out[0], {7, 0}) && Equals(out[1], {6, 0}) &&
                Equals(out[2], {4, 0}));
    // alpha = 0: neither A nor x is read.
    Array<T, 1> nan_x = Placed(HostArray(std::vector<T>(3, Nan<T>())), space);
    CsrMatrix<T> host_poisoned = Csr<T>(3, 3, entries);
    for (index_t k = 0; k < host_poisoned.entries(); ++k) {
      host_poisoned.values()(k) = Nan<T>();
    }
    Result<CsrMatrix<T>> poisoned = ToSpace(host_poisoned, space);
    ASSERT_TRUE(poisoned.ok());
    Array<T, 1> y2 = Vector<T>(space, {{1, 0}, {2, 0}, {3, 0}});
    ASSERT_TRUE(SparseMv(T(0), *poisoned, nan_x.view(), T(2), y2.view()).ok());
    out = FetchArray(y2);
    EXPECT_TRUE(Equals(out[0], {2, 0}) && Equals(out[1], {4, 0}) &&
                Equals(out[2], {6, 0}));
    // alpha = 0 and beta = 1: y unchanged (A and x not read), finite
    // values and NaN alike.
    Array<T, 1> y3 = Vector<T>(space, {{1, 2}, {-3, 0}, {5, -1}});
    ASSERT_TRUE(SparseMv(T(0), *poisoned, nan_x.view(), T(1), y3.view()).ok());
    out = FetchArray(y3);
    EXPECT_TRUE(Equals(out[0], {1, 2}) && Equals(out[1], {-3, 0}) &&
                Equals(out[2], {5, -1}));
    Array<T, 1> nan_y = Placed(HostArray(std::vector<T>(3, Nan<T>())), space);
    ASSERT_TRUE(
        SparseMv(T(0), *poisoned, nan_x.view(), T(1), nan_y.view()).ok());
    for (const T v : FetchArray(nan_y)) {
      EXPECT_TRUE(AllNan(v));
    }
    // Strided x and y: row 1 of 2 x 3 arrays in the left layout.
    Result<Array<T, 2>> xs_host =
        CreateArray<T>(MemorySpace::kHost, *MakeExtents(2, 3));
    ASSERT_TRUE(xs_host.ok());
    for (index_t j = 0; j < 3; ++j) {
      xs_host->view()(0, j) = Nan<T>();
      xs_host->view()(1, j) = T(static_cast<double>(j + 1));
    }
    Array<T, 2> xs = Placed(*xs_host, space);
    Array<T, 2> ys = Placed(*xs_host, space);
    Result<ArrayView<T, 1>> xv = Slice(xs.view(), 0, 1);
    Result<ArrayView<T, 1>> yv = Slice(ys.view(), 0, 1);
    ASSERT_TRUE(xv.ok() && yv.ok());
    ASSERT_TRUE(SparseMv(T(1), *a, *xv, T(1), *yv).ok());
    ASSERT_TRUE(Fence(space).ok());
    const Array<T, 2> back = Placed(ys, MemorySpace::kHost);
    // y = [1 2 3] + A [1 2 3] = [8 8 7]; row 0 untouched (NaN).
    EXPECT_TRUE(Equals(back.view()(1, 0), {8, 0}) &&
                Equals(back.view()(1, 1), {8, 0}) &&
                Equals(back.view()(1, 2), {7, 0}));
    EXPECT_FALSE(back.view()(0, 0) == back.view()(0, 0));  // still NaN
  }
}

TYPED_TEST(SparseBlasTest, MmMatchesTheDenseProduct) {
  using T = TypeParam;
  Generator g(12);
  const std::vector<std::tuple<index_t, index_t, index_t>> shapes{
      {1, 1, 1}, {7, 5, 3}, {4, 9, 1}, {20, 20, 6},
      {0, 3, 2}, {3, 0, 2}, {3, 4, 0}};
  for (const MemorySpace space : Spaces()) {
    for (const auto& [m, n, p] : shapes) {
      const std::vector<Entry> entries = RandomEntries<T>(g, m, n, 0.35);
      const Dense dense = DenseOf(m, n, entries);
      Result<CsrMatrix<T>> a = ToSpace(Csr<T>(m, n, entries), space);
      ASSERT_TRUE(a.ok());
      for (const bool right : {false, true}) {
        for (const auto& [alpha, beta] : Scalars<T>()) {
          Dense b(n, p);
          Dense c0(m, p);
          for (Exact& e : b.data) {
            e = SmallValue<T>(g);
          }
          for (Exact& e : c0.data) {
            e = SmallValue<T>(g);
          }
          const auto make = [&](const Dense& d) {
            Result<Array<T, 2>> h =
                right ? CreateArray<T>(MemorySpace::kHost,
                                       *MakeExtents(d.rows, d.cols),
                                       LayoutRight{})
                      : CreateArray<T>(MemorySpace::kHost,
                                       *MakeExtents(d.rows, d.cols));
            EXPECT_TRUE(h.ok());
            for (index_t i = 0; i < d.rows; ++i) {
              for (index_t j = 0; j < d.cols; ++j) {
                h->view()(i, j) = ToScalar<T>(d(i, j));
              }
            }
            return Placed(*h, space);
          };
          Array<T, 2> bd = make(b);
          Array<T, 2> cd = make(c0);
          ASSERT_TRUE(SparseMm(ToScalar<T>(alpha), *a, bd.view(),
                               ToScalar<T>(beta), cd.view())
                          .ok());
          ASSERT_TRUE(Fence(space).ok());
          const Array<T, 2> c = Placed(cd, MemorySpace::kHost);
          const Dense ab = Multiply(dense, b);
          for (index_t i = 0; i < m; ++i) {
            for (index_t j = 0; j < p; ++j) {
              const Exact expected = (alpha * ab(i, j)) + (beta * c0(i, j));
              EXPECT_TRUE(Equals(c.view()(i, j), expected))
                  << SpaceName(space) << " " << m << "x" << n << "x" << p
                  << " (" << i << "," << j << ")";
            }
          }
        }
      }
    }
  }
}

TYPED_TEST(SparseBlasTest, MmConventions) {
  using T = TypeParam;
  const std::vector<Entry> entries{
      {0, 0, {1, 0}}, {0, 1, {2, 0}}, {1, 1, {3, 0}}};
  for (const MemorySpace space : Spaces()) {
    Result<CsrMatrix<T>> a = ToSpace(Csr<T>(2, 2, entries), space);
    ASSERT_TRUE(a.ok());
    CsrMatrix<T> host_poisoned = Csr<T>(2, 2, entries);
    for (index_t k = 0; k < host_poisoned.entries(); ++k) {
      host_poisoned.values()(k) = Nan<T>();
    }
    Result<CsrMatrix<T>> poisoned = ToSpace(host_poisoned, space);
    ASSERT_TRUE(poisoned.ok());
    const auto filled = [&](T value) {
      Result<Array<T, 2>> h =
          CreateArray<T>(MemorySpace::kHost, *MakeExtents(2, 2));
      EXPECT_TRUE(h.ok());
      for (index_t i = 0; i < 2; ++i) {
        for (index_t j = 0; j < 2; ++j) {
          h->view()(i, j) = value;
        }
      }
      return Placed(*h, space);
    };
    // beta = 0: C is not read. B = ones, so C = A B = [[3, 3], [3, 3]].
    Array<T, 2> b = filled(T(1));
    Array<T, 2> c = filled(Nan<T>());
    ASSERT_TRUE(SparseMm(T(1), *a, b.view(), T(0), c.view()).ok());
    ASSERT_TRUE(Fence(space).ok());
    Array<T, 2> back = Placed(c, MemorySpace::kHost);
    for (index_t i = 0; i < 2; ++i) {
      for (index_t j = 0; j < 2; ++j) {
        EXPECT_TRUE(Equals(back.view()(i, j), {3, 0})) << i << "," << j;
      }
    }
    // alpha = 0: neither A nor B is read; C = 2 C.
    Array<T, 2> nan_b = filled(Nan<T>());
    Array<T, 2> c2 = filled(T(5));
    ASSERT_TRUE(SparseMm(T(0), *poisoned, nan_b.view(), T(2), c2.view()).ok());
    ASSERT_TRUE(Fence(space).ok());
    back = Placed(c2, MemorySpace::kHost);
    for (index_t i = 0; i < 2; ++i) {
      for (index_t j = 0; j < 2; ++j) {
        EXPECT_TRUE(Equals(back.view()(i, j), {10, 0})) << i << "," << j;
      }
    }
    // alpha = 0 and beta = 1: C unchanged (A and B not read), finite
    // values and NaN alike.
    Array<T, 2> c3 = filled(T(5));
    {
      Array<T, 2> host_c3 = Placed(c3, MemorySpace::kHost);
      host_c3.view()(0, 1) = ToScalar<T>({-2, 1});
      host_c3.view()(1, 0) = ToScalar<T>({7, 0});
      c3 = Placed(host_c3, space);
    }
    ASSERT_TRUE(SparseMm(T(0), *poisoned, nan_b.view(), T(1), c3.view()).ok());
    ASSERT_TRUE(Fence(space).ok());
    back = Placed(c3, MemorySpace::kHost);
    EXPECT_TRUE(Equals(back.view()(0, 0), {5, 0}) &&
                Equals(back.view()(0, 1), {-2, 1}) &&
                Equals(back.view()(1, 0), {7, 0}) &&
                Equals(back.view()(1, 1), {5, 0}));
    Array<T, 2> nan_c = filled(Nan<T>());
    ASSERT_TRUE(
        SparseMm(T(0), *poisoned, nan_b.view(), T(1), nan_c.view()).ok());
    ASSERT_TRUE(Fence(space).ok());
    back = Placed(nan_c, MemorySpace::kHost);
    for (index_t i = 0; i < 2; ++i) {
      for (index_t j = 0; j < 2; ++j) {
        EXPECT_TRUE(AllNan(back.view()(i, j))) << i << "," << j;
      }
    }
  }
}

// A random n x n triangle with an exact solution: the diagonal is in
// {1, -1, 2, -2} (and i, 1 + i for the complex types), whose quotients
// are exact; entries of the other triangle are stored with NaN values,
// which the solve must not read, and with a unit diagonal the stored
// diagonal is NaN too.
template <class T>
std::vector<Entry> Triangle(Generator& g, index_t n, bool lower, bool unit,
                            std::vector<Exact>* diagonal) {
  const std::vector<Exact> choices =
      kComplex<T>
          ? std::vector<Exact>{{1, 0}, {-1, 0}, {2, 0}, {-2, 0}, {0, 1}, {1, 1}}
          : std::vector<Exact>{{1, 0}, {-1, 0}, {2, 0}, {-2, 0}};
  std::vector<Entry> entries;
  diagonal->assign(static_cast<std::size_t>(n), Exact{1, 0});
  for (index_t i = 0; i < n; ++i) {
    for (index_t j = 0; j < n; ++j) {
      const bool inside = lower ? j < i : j > i;
      if (i == j) {
        const Exact d = choices[static_cast<std::size_t>(
            g.Int(0, static_cast<std::int64_t>(choices.size()) - 1))];
        if (!unit) {
          (*diagonal)[static_cast<std::size_t>(i)] = d;
        }
        entries.push_back({i, j, unit ? Exact{999, 999} : d});
      } else if (inside && g.Unit() < 0.3) {
        entries.push_back(
            {i, j, g.Int(0, 4) == 0 ? Exact{} : SmallValue<T>(g)});
      } else if (!inside && g.Unit() < 0.2) {
        entries.push_back({i, j, Exact{999, 999}});  // replaced by NaN
      }
    }
  }
  return entries;
}

// The CSR matrix of `entries` with every value marked 999 + 999i set to
// NaN.
template <class T>
CsrMatrix<T> Poisoned(index_t n, const std::vector<Entry>& entries) {
  CsrMatrix<T> a = Csr<T>(n, n, entries);
  // Written through the data pointer, which is null only for no entries.
  T* const values = a.values().data();
  if (values == nullptr) {
    return a;
  }
  for (std::size_t k = 0; k < static_cast<std::size_t>(a.entries()); ++k) {
    if (entries[k].value == Exact{999, 999}) {
      values[k] = Nan<T>();
    }
  }
  return a;
}

TYPED_TEST(SparseBlasTest, TriangularSolveIsExact) {
  using T = TypeParam;
  Generator g(13);
  for (const MemorySpace space : Spaces()) {
    for (const index_t n :
         {index_t{1}, index_t{2}, index_t{9}, index_t{40}, index_t{0}}) {
      for (const bool lower : {true, false}) {
        for (const bool unit : {false, true}) {
          std::vector<Exact> diagonal;
          const std::vector<Entry> entries =
              Triangle<T>(g, n, lower, unit, &diagonal);
          // x exact, alpha b = T x.
          const std::vector<Exact> x = RandomVector<T>(g, n);
          std::vector<Exact> tx(static_cast<std::size_t>(n));
          for (const Entry& e : entries) {
            const bool inside = lower ? e.col < e.row : e.col > e.row;
            if (inside) {
              tx[static_cast<std::size_t>(e.row)] +=
                  e.value * x[static_cast<std::size_t>(e.col)];
            }
          }
          for (index_t i = 0; i < n; ++i) {
            tx[static_cast<std::size_t>(i)] +=
                diagonal[static_cast<std::size_t>(i)] *
                x[static_cast<std::size_t>(i)];
          }
          // alpha = -1 (and i for complex types): b = T x / alpha.
          const Exact alpha = kComplex<T> ? Exact{0, 1} : Exact{-1, 0};
          std::vector<Exact> b;
          b.reserve(tx.size());
          for (const Exact& v : tx) {
            b.push_back(kComplex<T> ? Exact{v.im, -v.re} : Exact{-v.re, 0});
          }
          Result<CsrMatrix<T>> a = ToSpace(Poisoned<T>(n, entries), space);
          ASSERT_TRUE(a.ok());
          Array<T, 1> bd = Vector<T>(space, b);
          Array<T, 1> xd = Placed(
              HostArray(std::vector<T>(static_cast<std::size_t>(n), Nan<T>())),
              space);
          const Status solved = SparseTriangularSolve(
              lower ? SparseTriangle::kLower : SparseTriangle::kUpper,
              unit ? SparseDiagonal::kUnit : SparseDiagonal::kNonUnit,
              ToScalar<T>(alpha), *a, bd.view(), xd.view());
          ASSERT_TRUE(solved.ok()) << solved.message();
          const std::vector<T> out = FetchArray(xd);
          for (index_t i = 0; i < n; ++i) {
            EXPECT_TRUE(Equals(out[static_cast<std::size_t>(i)],
                               x[static_cast<std::size_t>(i)]))
                << SpaceName(space) << " n " << n << (lower ? " L" : " U")
                << (unit ? " unit" : "") << " row " << i << ": "
                << Show(out[static_cast<std::size_t>(i)]);
          }
        }
      }
    }
  }
}

TYPED_TEST(SparseBlasTest, TriangularSolveRefusals) {
  using T = TypeParam;
  // Row 1 stores no diagonal entry.
  const std::vector<Entry> entries{
      {0, 0, {1, 0}}, {1, 0, {2, 0}}, {2, 1, {1, 0}}, {2, 2, {1, 0}}};
  for (const MemorySpace space : Spaces()) {
    Result<CsrMatrix<T>> a = ToSpace(Csr<T>(3, 3, entries), space);
    ASSERT_TRUE(a.ok());
    Array<T, 1> b = Vector<T>(space, {{1, 0}, {2, 0}, {3, 0}});
    Array<T, 1> x = Vector<T>(space, {{5, 0}, {5, 0}, {5, 0}});
    const auto unchanged = [&] {
      const std::vector<T> out = FetchArray(x);
      return Equals(out[0], {5, 0}) && Equals(out[1], {5, 0}) &&
             Equals(out[2], {5, 0});
    };
    // A refusal with `code` that leaves x unchanged.
    const auto refused = [&](const Status& status, ErrorCode code) {
      EXPECT_EQ(status.code(), code);
      EXPECT_TRUE(unchanged());
    };
    EXPECT_EQ(
        SparseTriangularSolve(SparseTriangle::kLower, SparseDiagonal::kNonUnit,
                              T(1), *a, b.view(), x.view())
            .code(),
        ErrorCode::kInvalidArgument);
    EXPECT_TRUE(unchanged());
    // With a unit diagonal the missing entry does not matter:
    // x = [1, 2 - 2, 3 - 0] = [1, 0, 3].
    ASSERT_TRUE(SparseTriangularSolve(SparseTriangle::kLower,
                                      SparseDiagonal::kUnit, T(1), *a, b.view(),
                                      x.view())
                    .ok());
    std::vector<T> out = FetchArray(x);
    EXPECT_TRUE(Equals(out[0], {1, 0}) && Equals(out[1], {0, 0}) &&
                Equals(out[2], {3, 0}));
    x = Vector<T>(space, {{5, 0}, {5, 0}, {5, 0}});
    // The upper triangle of this matrix is its diagonal: row 1 lacks it.
    refused(
        SparseTriangularSolve(SparseTriangle::kUpper, SparseDiagonal::kNonUnit,
                              T(1), *a, b.view(), x.view()),
        ErrorCode::kInvalidArgument);
    // Options outside their enumerators, which the solve refuses.
    // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
    refused(SparseTriangularSolve(static_cast<SparseTriangle>(5),
                                  SparseDiagonal::kUnit, T(1), *a, b.view(),
                                  x.view()),
            ErrorCode::kInvalidArgument);
    // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
    refused(SparseTriangularSolve(SparseTriangle::kLower,
                                  static_cast<SparseDiagonal>(5), T(1), *a,
                                  b.view(), x.view()),
            ErrorCode::kInvalidArgument);
    // Not square; vectors of the wrong length.
    Result<CsrMatrix<T>> wide = ToSpace(Csr<T>(3, 4, {{0, 0, {1, 0}}}), space);
    ASSERT_TRUE(wide.ok());
    refused(SparseTriangularSolve(SparseTriangle::kLower, SparseDiagonal::kUnit,
                                  T(1), *wide, b.view(), x.view()),
            ErrorCode::kShape);
    Array<T, 1> short_b = Vector<T>(space, {{0, 0}, {0, 0}});
    refused(SparseTriangularSolve(SparseTriangle::kLower, SparseDiagonal::kUnit,
                                  T(1), *a, short_b.view(), x.view()),
            ErrorCode::kShape);
    Array<T, 1> short_x = Vector<T>(space, {{6, 0}, {7, 0}});
    EXPECT_EQ(
        SparseTriangularSolve(SparseTriangle::kLower, SparseDiagonal::kUnit,
                              T(1), *a, b.view(), short_x.view())
            .code(),
        ErrorCode::kShape);
    const std::vector<T> short_after = FetchArray(short_x);
    EXPECT_TRUE(Equals(short_after[0], {6, 0}) &&
                Equals(short_after[1], {7, 0}));
    // x sharing memory with b.
    refused(SparseTriangularSolve(SparseTriangle::kLower, SparseDiagonal::kUnit,
                                  T(1), *a, x.view(), x.view()),
            ErrorCode::kInvalidArgument);
  }
}

TYPED_TEST(SparseBlasTest, ProductRefusals) {
  using T = TypeParam;
  for (const MemorySpace space : Spaces()) {
    Result<CsrMatrix<T>> a =
        ToSpace(Csr<T>(2, 3, {{0, 0, {1, 0}}, {1, 2, {2, 0}}}), space);
    ASSERT_TRUE(a.ok());
    Array<T, 1> x = Vector<T>(space, {{1, 0}, {1, 0}, {1, 0}});
    Array<T, 1> y = Vector<T>(space, {{4, 0}, {4, 0}});
    const auto y_unchanged = [&] {
      const std::vector<T> out = FetchArray(y);
      return Equals(out[0], {4, 0}) && Equals(out[1], {4, 0});
    };
    // Extents.
    EXPECT_EQ(SparseMv(T(1), *a, y.view(), T(0), y.view()).code(),
              ErrorCode::kShape);
    EXPECT_TRUE(y_unchanged());
    EXPECT_EQ(SparseMv(T(1), *a, x.view(), T(0), x.view()).code(),
              ErrorCode::kShape);
    const std::vector<T> x_after = FetchArray(x);
    EXPECT_TRUE(Equals(x_after[0], {1, 0}) && Equals(x_after[1], {1, 0}) &&
                Equals(x_after[2], {1, 0}));
    // y sharing memory with x, and with the values of A.
    Array<T, 1> both = Vector<T>(space, {{1, 0}, {1, 0}, {1, 0}, {1, 0}});
    const std::array<index_t, 1> first{0};
    const std::array<index_t, 1> third{2};
    Result<ArrayView<T, 1>> head = Subview(both.view(), first, *MakeExtents(3));
    Result<ArrayView<T, 1>> tail = Subview(both.view(), third, *MakeExtents(2));
    ASSERT_TRUE(head.ok() && tail.ok());
    EXPECT_EQ(SparseMv(T(1), *a, *head, T(0), *tail).code(),
              ErrorCode::kInvalidArgument);
    const std::vector<T> both_after = FetchArray(both);
    for (const T& value : both_after) {
      EXPECT_TRUE(Equals(value, {1, 0}));
    }
    EXPECT_EQ(SparseMv(T(1), *a, x.view(), T(0), a->values()).code(),
              ErrorCode::kInvalidArgument);
    const std::vector<Entry> a_entries =
        EntriesOf(*ToSpace(*a, MemorySpace::kHost));
    ASSERT_EQ(a_entries.size(), 2U);
    EXPECT_EQ(a_entries[0].value, Exact(1));
    EXPECT_EQ(a_entries[1].value, Exact(2));
    // SparseMm: extents and overlap.
    Result<Array<T, 2>> b = CreateArray<T>(space, *MakeExtents(3, 2));
    Result<Array<T, 2>> c = CreateArray<T>(space, *MakeExtents(2, 2));
    Result<Array<T, 2>> c3 = CreateArray<T>(space, *MakeExtents(2, 3));
    ASSERT_TRUE(b.ok() && c.ok() && c3.ok());
    ASSERT_TRUE(Fill(b->view(), T(1)).ok());
    ASSERT_TRUE(Fill(c3->view(), T(5)).ok());
    EXPECT_TRUE(SparseMm(T(1), *a, b->view(), T(0), c->view()).ok());
    const std::vector<T> c_before = FetchArray(*c);
    const auto c_unchanged = [&] {
      const std::vector<T> out = FetchArray(*c);
      return out == c_before;
    };
    const auto c3_unchanged = [&] {
      bool same = true;
      for (const T& value : FetchArray(*c3)) {
        same = same && Equals(value, {5, 0});
      }
      return same;
    };
    EXPECT_EQ(SparseMm(T(1), *a, b->view(), T(0), c3->view()).code(),
              ErrorCode::kShape);
    EXPECT_TRUE(c3_unchanged());
    EXPECT_EQ(SparseMm(T(1), *a, c->view(), T(0), c->view()).code(),
              ErrorCode::kShape);
    EXPECT_TRUE(c_unchanged());
    Result<Array<T, 2>> square = CreateArray<T>(space, *MakeExtents(3, 3));
    ASSERT_TRUE(square.ok());
    ASSERT_TRUE(Fill(square->view(), T(9)).ok());
    Result<CsrMatrix<T>> sq = ToSpace(Csr<T>(3, 3, {{0, 0, {1, 0}}}), space);
    ASSERT_TRUE(sq.ok());
    EXPECT_EQ(SparseMm(T(1), *sq, square->view(), T(0), square->view()).code(),
              ErrorCode::kInvalidArgument);
    for (const T& value : FetchArray(*square)) {
      EXPECT_TRUE(Equals(value, {9, 0}));
    }
    ASSERT_TRUE(Fence(space).ok());
    if (space == MemorySpace::kDevice) {
      // Operands in different spaces.
      Array<T, 1> host_x =
          Vector<T>(MemorySpace::kHost, {{1, 0}, {1, 0}, {1, 0}});
      EXPECT_EQ(SparseMv(T(1), *a, host_x.view(), T(0), y.view()).code(),
                ErrorCode::kMemoryAccess);
      EXPECT_TRUE(y_unchanged());
      Result<Array<T, 2>> host_mm =
          CreateArray<T>(MemorySpace::kHost, *MakeExtents(3, 2));
      ASSERT_TRUE(host_mm.ok());
      EXPECT_EQ(SparseMm(T(1), *a, host_mm->view(), T(0), c->view()).code(),
                ErrorCode::kMemoryAccess);
      EXPECT_TRUE(c_unchanged());
      EXPECT_EQ(
          SparseTriangularSolve(SparseTriangle::kLower, SparseDiagonal::kUnit,
                                T(1), *sq, x.view(), host_x.view())
              .code(),
          ErrorCode::kMemoryAccess);
      const std::vector<T> host_x_after = FetchArray(host_x);
      EXPECT_TRUE(Equals(host_x_after[0], {1, 0}) &&
                  Equals(host_x_after[1], {1, 0}) &&
                  Equals(host_x_after[2], {1, 0}));
      // The routines that run on the host only.
      EXPECT_EQ(SparseAdd(T(1), *a, T(1), *a).status().code(),
                ErrorCode::kMemoryAccess);
      EXPECT_EQ(SparseMultiply(*sq, *sq).status().code(),
                ErrorCode::kMemoryAccess);
      EXPECT_EQ(SparseTranspose(*a).status().code(), ErrorCode::kMemoryAccess);
      EXPECT_EQ(SparseConjugateTranspose(*a).status().code(),
                ErrorCode::kMemoryAccess);
      EXPECT_TRUE(y_unchanged());
    }
  }
}

// The expected entries of alpha A + beta B: union of the structures.
std::vector<Entry> AddReference(Exact alpha, const std::vector<Entry>& a,
                                Exact beta, const std::vector<Entry>& b,
                                bool drop) {
  std::map<std::pair<index_t, index_t>, Exact> sum;
  for (const Entry& e : a) {
    sum[{e.row, e.col}] += alpha * e.value;
  }
  for (const Entry& e : b) {
    sum[{e.row, e.col}] += beta * e.value;
  }
  std::vector<Entry> out;
  for (const auto& [key, value] : sum) {
    if (!(drop && value.zero())) {
      out.push_back({key.first, key.second, value});
    }
  }
  return out;
}

TYPED_TEST(SparseBlasTest, AddMatchesTheUnionOfStructures) {
  using T = TypeParam;
  Generator g(14);
  for (const auto& [m, n] : std::vector<std::pair<index_t, index_t>>{
           {1, 1}, {5, 7}, {12, 12}, {30, 9}, {0, 2}, {2, 0}}) {
    for (const auto& [alpha, beta] : Scalars<T>()) {
      for (const bool drop : {false, true}) {
        const std::vector<Entry> ea = RandomEntries<T>(g, m, n, 0.3);
        const std::vector<Entry> eb = RandomEntries<T>(g, m, n, 0.3);
        const CsrMatrix<T> a = Csr<T>(m, n, ea);
        const CsrMatrix<T> b = Csr<T>(m, n, eb);
        Result<CsrMatrix<T>> c =
            SparseAdd(ToScalar<T>(alpha), a, ToScalar<T>(beta), b,
                      drop ? ExplicitZeros::kDrop : ExplicitZeros::kKeep);
        ASSERT_TRUE(c.ok());
        EXPECT_EQ(c->rows(), m);
        EXPECT_EQ(c->cols(), n);
        EXPECT_EQ(EntriesOf(*c), AddReference(alpha, ea, beta, eb, drop));
      }
    }
  }
  // Cancellation: A + (-A) keeps every entry as an explicit zero, or none.
  const std::vector<Entry> ea{{0, 1, {3, 0}}, {1, 0, {-2, 0}}};
  const CsrMatrix<T> a = Csr<T>(2, 2, ea);
  Result<CsrMatrix<T>> zero = SparseAdd(T(1), a, T(-1), a);
  ASSERT_TRUE(zero.ok());
  EXPECT_EQ(zero->entries(), 2);
  Result<CsrMatrix<T>> none =
      SparseAdd(T(1), a, T(-1), a, ExplicitZeros::kDrop);
  ASSERT_TRUE(none.ok());
  EXPECT_EQ(none->entries(), 0);
  EXPECT_EQ(SparseAdd(T(1), a, T(1), Csr<T>(2, 3, {})).status().code(),
            ErrorCode::kShape);
  // A policy outside its enumerators, which SparseAdd refuses.
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  const auto bad_zeros = static_cast<ExplicitZeros>(4);
  EXPECT_EQ(SparseAdd(T(1), a, T(1), a, bad_zeros).status().code(),
            ErrorCode::kInvalidArgument);
}

// The expected entries of A B: (i, j) whenever some a_il and b_lj are both
// stored, with the exact sum.
std::vector<Entry> MultiplyReference(const std::vector<Entry>& a,
                                     const std::vector<Entry>& b, bool drop) {
  std::map<std::pair<index_t, index_t>, Exact> product;
  for (const Entry& x : a) {
    for (const Entry& y : b) {
      if (x.col == y.row) {
        product[{x.row, y.col}] += x.value * y.value;
      }
    }
  }
  std::vector<Entry> out;
  for (const auto& [key, value] : product) {
    if (!(drop && value.zero())) {
      out.push_back({key.first, key.second, value});
    }
  }
  return out;
}

TYPED_TEST(SparseBlasTest, MultiplyMatchesTheStructuralProduct) {
  using T = TypeParam;
  Generator g(15);
  for (const auto& [m, k, n] :
       std::vector<std::tuple<index_t, index_t, index_t>>{{1, 1, 1},
                                                          {6, 4, 5},
                                                          {10, 10, 10},
                                                          {25, 7, 13},
                                                          {0, 3, 2},
                                                          {3, 0, 2},
                                                          {3, 2, 0}}) {
    for (const bool drop : {false, true}) {
      const std::vector<Entry> ea = RandomEntries<T>(g, m, k, 0.3);
      const std::vector<Entry> eb = RandomEntries<T>(g, k, n, 0.3);
      Result<CsrMatrix<T>> c =
          SparseMultiply(Csr<T>(m, k, ea), Csr<T>(k, n, eb),
                         drop ? ExplicitZeros::kDrop : ExplicitZeros::kKeep);
      ASSERT_TRUE(c.ok());
      EXPECT_EQ(c->rows(), m);
      EXPECT_EQ(c->cols(), n);
      EXPECT_EQ(EntriesOf(*c), MultiplyReference(ea, eb, drop))
          << m << "x" << k << "x" << n;
      // The dense product agrees too.
      EXPECT_EQ(DenseOf(m, n, EntriesOf(*c)),
                Multiply(DenseOf(m, k, ea), DenseOf(k, n, eb)));
    }
  }
  // [1 1] [1; -1] = [0]: an explicit zero, or nothing.
  const CsrMatrix<T> row = Csr<T>(1, 2, {{0, 0, {1, 0}}, {0, 1, {1, 0}}});
  const CsrMatrix<T> col = Csr<T>(2, 1, {{0, 0, {1, 0}}, {1, 0, {-1, 0}}});
  Result<CsrMatrix<T>> kept = SparseMultiply(row, col);
  ASSERT_TRUE(kept.ok());
  EXPECT_EQ(EntriesOf(*kept), (std::vector<Entry>{{0, 0, {0, 0}}}));
  Result<CsrMatrix<T>> dropped = SparseMultiply(row, col, ExplicitZeros::kDrop);
  ASSERT_TRUE(dropped.ok());
  EXPECT_EQ(dropped->entries(), 0);
  EXPECT_EQ(SparseMultiply(row, row).status().code(), ErrorCode::kShape);
  // A policy outside its enumerators, which SparseMultiply refuses.
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  const auto bad_zeros = static_cast<ExplicitZeros>(4);
  EXPECT_EQ(SparseMultiply(row, col, bad_zeros).status().code(),
            ErrorCode::kInvalidArgument);
}

TYPED_TEST(SparseBlasTest, TransposeAndConjugateTranspose) {
  using T = TypeParam;
  Generator g(16);
  for (const auto& [m, n] : std::vector<std::pair<index_t, index_t>>{
           {1, 1}, {4, 7}, {9, 3}, {15, 15}, {0, 3}, {3, 0}}) {
    const std::vector<Entry> entries = RandomEntries<T>(g, m, n, 0.4);
    const CsrMatrix<T> a = Csr<T>(m, n, entries);
    for (const bool conjugate : {false, true}) {
      Result<CsrMatrix<T>> t =
          conjugate ? SparseConjugateTranspose(a) : SparseTranspose(a);
      ASSERT_TRUE(t.ok());
      EXPECT_EQ(t->rows(), n);
      EXPECT_EQ(t->cols(), m);
      // The stored entries (explicit zeros included), exchanged and sorted.
      std::map<std::pair<index_t, index_t>, Exact> expected;
      for (const Entry& e : entries) {
        expected[{e.col, e.row}] = conjugate ? Conj(e.value) : e.value;
      }
      std::vector<Entry> list;
      list.reserve(expected.size());
      for (const auto& [key, value] : expected) {
        list.push_back({key.first, key.second, value});
      }
      EXPECT_EQ(EntriesOf(*t), list);
      EXPECT_EQ(DenseOf(n, m, EntriesOf(*t)),
                Transposed(DenseOf(m, n, entries), conjugate));
    }
  }
}

}  // namespace
}  // namespace imce::internal_sparse_test
