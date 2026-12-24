// SPDX-License-Identifier: Apache-2.0
// Tests of sparse_conversions.h (CTX-F-SPARSE, A1): every conversion
// between COO, CSR and CSC and between CSR and a dense matrix, with the
// duplicate and explicit-zero policies. The expected values are stated by
// hand for a small example, and for random matrices they are computed in
// the test from the entry lists (grouped and sorted with std::map), not by
// the code under test.
#include <gtest/gtest.h>

#include <cmath>
#include <limits>
#include <map>
#include <type_traits>
#include <utility>
#include <vector>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/element_wise.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/array/scalars/complex.h"
#include "imce/foundation/array/scalars/view_operations.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/sparse/sparse_conversions.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "sparse_test_support.h"

namespace imce::internal_sparse_test {
namespace {

template <class T>
class ConversionsTest : public ::testing::Test {};
TYPED_TEST_SUITE(ConversionsTest, ScalarTypes);

// A host COO matrix of the given entries, in the given order.
template <class T>
CooMatrix<T> Coo(index_t m, index_t n, const std::vector<Entry>& entries) {
  std::vector<index_t> rows;
  std::vector<index_t> cols;
  std::vector<T> values;
  for (const Entry& e : entries) {
    rows.push_back(e.row);
    cols.push_back(e.col);
    values.push_back(ToScalar<T>(e.value));
  }
  Array<index_t, 1> r = HostArray(rows);
  Array<index_t, 1> c = HostArray(cols);
  Array<T, 1> v = HostArray(values);
  Result<CooMatrix<T>> made = MakeCoo<T>(m, n, r, c, v);
  EXPECT_TRUE(made.ok()) << made.status().message();
  return std::move(made).value();
}

// The entries a conversion from COO must give: duplicates summed (exactly,
// as Gaussian integers), zeros kept or dropped, sorted by (row, column) or
// by (column, row).
inline std::vector<Entry> Expected(const std::vector<Entry>& coo, bool by_rows,
                                   bool drop_zeros) {
  std::map<std::pair<index_t, index_t>, Exact> grouped;
  for (const Entry& e : coo) {
    const auto key =
        by_rows ? std::make_pair(e.row, e.col) : std::make_pair(e.col, e.row);
    grouped[key] += e.value;
  }
  std::vector<Entry> out;
  for (const auto& [key, value] : grouped) {
    if (drop_zeros && value.zero()) {
      continue;
    }
    out.push_back(by_rows ? Entry{key.first, key.second, value}
                          : Entry{key.second, key.first, value});
  }
  return out;
}

// The hand example: a 3 x 4 COO matrix, unordered, with the duplicate
// (1, 0) stored twice (6 + 8 = 14) and an explicit zero at (0, 3).
std::vector<Entry> HandCoo() {
  return {{2, 3, {5, 1}}, {1, 0, {6, 0}}, {0, 1, {7, -2}},
          {1, 0, {8, 3}}, {0, 3, {0, 0}}, {2, 0, {-1, 1}}};
}

template <class T>
std::vector<Entry> Real(std::vector<Entry> entries) {
  if (!kComplex<T>) {
    for (Entry& e : entries) {
      e.value.im = 0;
    }
  }
  return entries;
}

TYPED_TEST(ConversionsTest, HandExampleFromCoo) {
  using T = TypeParam;
  const CooMatrix<T> coo = Coo<T>(3, 4, HandCoo());
  Result<CsrMatrix<T>> csr = ToCsr(coo);
  ASSERT_TRUE(csr.ok()) << csr.status().message();
  EXPECT_EQ(Fetch(csr->row_offsets()), (std::vector<index_t>{0, 2, 3, 5}));
  EXPECT_EQ(Fetch(csr->col_indices()), (std::vector<index_t>{1, 3, 0, 0, 3}));
  EXPECT_EQ(EntriesOf(*csr), Real<T>({{0, 1, {7, -2}},
                                      {0, 3, {0, 0}},
                                      {1, 0, {14, 3}},
                                      {2, 0, {-1, 1}},
                                      {2, 3, {5, 1}}}));
  Result<CscMatrix<T>> csc = ToCsc(coo);
  ASSERT_TRUE(csc.ok());
  EXPECT_EQ(Fetch(csc->col_offsets()), (std::vector<index_t>{0, 2, 3, 3, 5}));
  EXPECT_EQ(Fetch(csc->row_indices()), (std::vector<index_t>{1, 2, 0, 0, 2}));
  EXPECT_EQ(EntriesOf(*csc), Real<T>({{1, 0, {14, 3}},
                                      {2, 0, {-1, 1}},
                                      {0, 1, {7, -2}},
                                      {0, 3, {0, 0}},
                                      {2, 3, {5, 1}}}));
  // The operand is unchanged.
  EXPECT_EQ(EntriesOf(coo), Real<T>(HandCoo()));
}

TYPED_TEST(ConversionsTest, DuplicatePolicy) {
  using T = TypeParam;
  const CooMatrix<T> coo = Coo<T>(3, 4, HandCoo());
  EXPECT_EQ(ToCsr(coo, DuplicatePolicy::kRefuse).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(ToCsc(coo, DuplicatePolicy::kRefuse).status().code(),
            ErrorCode::kInvalidArgument);
  // Without the duplicate the refusing policy converts.
  std::vector<Entry> single = HandCoo();
  single.erase(single.begin() + 3);
  const CooMatrix<T> unique = Coo<T>(3, 4, single);
  Result<CsrMatrix<T>> csr = ToCsr(unique, DuplicatePolicy::kRefuse);
  ASSERT_TRUE(csr.ok());
  EXPECT_EQ(EntriesOf(*csr), Expected(Real<T>(single), true, false));
  // Policies outside their enumerators, which the conversions refuse.
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  const auto bad_duplicates = static_cast<DuplicatePolicy>(7);
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  const auto bad_zeros = static_cast<ExplicitZeros>(9);
  EXPECT_EQ(ToCsr(coo, bad_duplicates).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(ToCsc(coo, DuplicatePolicy::kSum, bad_zeros).status().code(),
            ErrorCode::kInvalidArgument);
}

TYPED_TEST(ConversionsTest, DuplicatesAreSummedInStoredOrder) {
  using T = TypeParam;
  // big + 1 rounds to big in T, so the stored order big, 1, -big sums to
  // exactly 0, while big, -big, 1 (or any order adding 1 last) gives 1.
  using R = std::conditional_t<std::is_same_v<T, float> ||
                                   std::is_same_v<T, Complex<float>>,
                               float, double>;
  const R big = std::ldexp(R{1}, std::numeric_limits<R>::digits + 1);
  ASSERT_EQ(big + R{1}, big);
  std::vector<index_t> rows{1, 0, 1, 2, 1};
  std::vector<index_t> cols{2, 0, 2, 1, 2};
  std::vector<T> values{T(big), T(R{3}), T(R{1}), T(R{4}), T(-big)};
  Array<index_t, 1> r = HostArray(rows);
  Array<index_t, 1> c = HostArray(cols);
  Array<T, 1> v = HostArray(values);
  Result<CooMatrix<T>> coo = MakeCoo<T>(3, 3, r, c, v);
  ASSERT_TRUE(coo.ok());
  Result<CsrMatrix<T>> csr = ToCsr(*coo);
  ASSERT_TRUE(csr.ok());
  const std::vector<T> out = Fetch(csr->values());
  ASSERT_EQ(out.size(), 3U);  // (0, 0), (1, 2), (2, 1)
  EXPECT_TRUE(out[1] == T(R{0})) << Show(out[1]);
  Result<CscMatrix<T>> csc = ToCsc(*coo);
  ASSERT_TRUE(csc.ok());
  const std::vector<T> by_columns = Fetch(csc->values());
  ASSERT_EQ(by_columns.size(), 3U);  // (0, 0), (2, 1), (1, 2)
  EXPECT_TRUE(by_columns[2] == T(R{0})) << Show(by_columns[2]);
  // Dropping zeros removes the cancelled entry.
  Result<CsrMatrix<T>> dropped =
      ToCsr(*coo, DuplicatePolicy::kSum, ExplicitZeros::kDrop);
  ASSERT_TRUE(dropped.ok());
  EXPECT_EQ(Fetch(dropped->col_indices()), (std::vector<index_t>{0, 1}));
}

TYPED_TEST(ConversionsTest, ExplicitZeroPolicy) {
  using T = TypeParam;
  // (0, 3) stores 0; (1, 1) stores 2 and -2, which cancel; (2, 2) stores
  // -0, which is zero; (2, 0) stores 1.
  std::vector<Entry> entries{
      {0, 3, {0, 0}}, {1, 1, {2, 0}}, {2, 0, {1, 0}}, {1, 1, {-2, 0}}};
  CooMatrix<T> coo = Coo<T>(3, 4, entries);
  Array<index_t, 1> r = HostArray(std::vector<index_t>{0, 1, 2, 1, 2});
  Array<index_t, 1> c = HostArray(std::vector<index_t>{3, 1, 0, 1, 2});
  Array<T, 1> v =
      HostArray(std::vector<T>{T{}, ToScalar<T>({2, 0}), ToScalar<T>({1, 0}),
                               ToScalar<T>({-2, 0}), -T{}});
  Result<CooMatrix<T>> with_negative_zero = MakeCoo<T>(3, 4, r, c, v);
  ASSERT_TRUE(with_negative_zero.ok());
  Result<CsrMatrix<T>> kept = ToCsr(*with_negative_zero);
  ASSERT_TRUE(kept.ok());
  EXPECT_EQ(Fetch(kept->row_offsets()), (std::vector<index_t>{0, 1, 2, 4}));
  EXPECT_EQ(Fetch(kept->col_indices()), (std::vector<index_t>{3, 1, 0, 2}));
  Result<CsrMatrix<T>> dropped =
      ToCsr(*with_negative_zero, DuplicatePolicy::kSum, ExplicitZeros::kDrop);
  ASSERT_TRUE(dropped.ok());
  EXPECT_EQ(Fetch(dropped->row_offsets()), (std::vector<index_t>{0, 0, 0, 1}));
  EXPECT_EQ(Fetch(dropped->col_indices()), (std::vector<index_t>{0}));
  Result<CscMatrix<T>> csc_dropped =
      ToCsc(coo, DuplicatePolicy::kSum, ExplicitZeros::kDrop);
  ASSERT_TRUE(csc_dropped.ok());
  EXPECT_EQ(EntriesOf(*csc_dropped), (std::vector<Entry>{{2, 0, {1, 0}}}));
  // A NaN is not zero.
  Array<index_t, 1> nr = HostArray(std::vector<index_t>{0});
  Array<index_t, 1> nc = HostArray(std::vector<index_t>{0});
  Array<T, 1> nv = HostArray(std::vector<T>{T(std::nan(""))});
  Result<CooMatrix<T>> nan = MakeCoo<T>(1, 1, nr, nc, nv);
  ASSERT_TRUE(nan.ok());
  Result<CsrMatrix<T>> nan_csr =
      ToCsr(*nan, DuplicatePolicy::kSum, ExplicitZeros::kDrop);
  ASSERT_TRUE(nan_csr.ok());
  EXPECT_EQ(nan_csr->entries(), 1);
}

TYPED_TEST(ConversionsTest, RandomMatricesThroughEveryConversion) {
  using T = TypeParam;
  Generator g(20261224);
  const std::vector<std::pair<index_t, index_t>> shapes{
      {1, 1}, {5, 3}, {3, 7}, {17, 17}, {40, 25}, {0, 4}, {4, 0}};
  for (const auto& [m, n] : shapes) {
    for (const bool drop : {false, true}) {
      // A COO list with duplicates and explicit zeros, in random order.
      std::vector<Entry> coo_entries;
      const index_t count = ((m * n) / 2) + 3;
      for (index_t k = 0; k < count && m > 0 && n > 0; ++k) {
        const index_t i = g.Int(0, m - 1);
        const index_t j = g.Int(0, n - 1);
        const Exact v = g.Int(0, 5) == 0 ? Exact{} : SmallValue<T>(g);
        coo_entries.push_back({i, j, v});
      }
      const ExplicitZeros zeros =
          drop ? ExplicitZeros::kDrop : ExplicitZeros::kKeep;
      const CooMatrix<T> coo = Coo<T>(m, n, coo_entries);
      const std::vector<Entry> row_major = Expected(coo_entries, true, drop);
      const std::vector<Entry> col_major = Expected(coo_entries, false, drop);

      Result<CsrMatrix<T>> csr = ToCsr(coo, DuplicatePolicy::kSum, zeros);
      ASSERT_TRUE(csr.ok());
      EXPECT_EQ(csr->rows(), m);
      EXPECT_EQ(csr->cols(), n);
      EXPECT_EQ(EntriesOf(*csr), row_major) << m << "x" << n;
      Result<CscMatrix<T>> csc = ToCsc(coo, DuplicatePolicy::kSum, zeros);
      ASSERT_TRUE(csc.ok());
      EXPECT_EQ(EntriesOf(*csc), col_major) << m << "x" << n;

      // Between CSR and CSC, and to COO: the same stored entries.
      Result<CscMatrix<T>> csc_of_csr = ToCsc(*csr);
      ASSERT_TRUE(csc_of_csr.ok());
      EXPECT_EQ(csc_of_csr->rows(), m);
      EXPECT_EQ(csc_of_csr->cols(), n);
      EXPECT_EQ(EntriesOf(*csc_of_csr), col_major);
      Result<CsrMatrix<T>> csr_of_csc = ToCsr(*csc);
      ASSERT_TRUE(csr_of_csc.ok());
      EXPECT_EQ(EntriesOf(*csr_of_csc), row_major);
      Result<CooMatrix<T>> coo_of_csr = ToCoo(*csr);
      ASSERT_TRUE(coo_of_csr.ok());
      EXPECT_EQ(coo_of_csr->rows(), m);
      EXPECT_EQ(coo_of_csr->cols(), n);
      EXPECT_EQ(EntriesOf(*coo_of_csr), row_major);
      Result<CooMatrix<T>> coo_of_csc = ToCoo(*csc);
      ASSERT_TRUE(coo_of_csc.ok());
      EXPECT_EQ(EntriesOf(*coo_of_csc), col_major);
    }
  }
}

TYPED_TEST(ConversionsTest, DenseConversions) {
  using T = TypeParam;
  Generator g(7);
  const index_t m = 6;
  const index_t n = 5;
  const std::vector<Entry> entries = RandomEntries<T>(g, m, n, 0.4);
  const Dense dense = DenseOf(m, n, entries);
  for (const bool right : {false, true}) {
    Result<Array<T, 2>> array =
        right ? CreateArray<T>(MemorySpace::kHost, *MakeExtents(m, n),
                               LayoutRight{})
              : CreateArray<T>(MemorySpace::kHost, *MakeExtents(m, n));
    ASSERT_TRUE(array.ok());
    for (index_t i = 0; i < m; ++i) {
      for (index_t j = 0; j < n; ++j) {
        array->view()(i, j) = ToScalar<T>(dense(i, j));
      }
    }
    Result<CsrMatrix<T>> csr = CsrFromDense<T>(array->view());
    ASSERT_TRUE(csr.ok());
    // Exactly the nonzero elements, by row then column.
    std::vector<Entry> nonzero;
    for (index_t i = 0; i < m; ++i) {
      for (index_t j = 0; j < n; ++j) {
        if (!dense(i, j).zero()) {
          nonzero.push_back({i, j, dense(i, j)});
        }
      }
    }
    EXPECT_EQ(EntriesOf(*csr), nonzero);
    // Back to dense, over a view filled with 9s first.
    Result<Array<T, 2>> back =
        right ? CreateArray<T>(MemorySpace::kHost, *MakeExtents(m, n),
                               LayoutRight{})
              : CreateArray<T>(MemorySpace::kHost, *MakeExtents(m, n));
    ASSERT_TRUE(back.ok());
    for (index_t i = 0; i < m; ++i) {
      for (index_t j = 0; j < n; ++j) {
        back->view()(i, j) = ToScalar<T>({9, 0});
      }
    }
    const CsrMatrix<T> with_zeros = Csr<T>(m, n, entries);
    ASSERT_TRUE(ToDense(with_zeros, back->view()).ok());
    for (index_t i = 0; i < m; ++i) {
      for (index_t j = 0; j < n; ++j) {
        EXPECT_TRUE(Equals(back->view()(i, j), dense(i, j))) << i << "," << j;
      }
    }
  }
  Result<Array<T, 2>> wrong =
      CreateArray<T>(MemorySpace::kHost, *MakeExtents(m, n + 1));
  ASSERT_TRUE(wrong.ok());
  for (index_t i = 0; i < m; ++i) {
    for (index_t j = 0; j <= n; ++j) {
      wrong->view()(i, j) = T(3);
    }
  }
  EXPECT_EQ(ToDense(Csr<T>(m, n, entries), wrong->view()).code(),
            ErrorCode::kShape);
  for (index_t i = 0; i < m; ++i) {
    for (index_t j = 0; j <= n; ++j) {
      EXPECT_TRUE(Equals(wrong->view()(i, j), {3, 0})) << i << "," << j;
    }
  }
}

TYPED_TEST(ConversionsTest, OffsetsThatDoNotFitIndexAreRefused) {
  using T = TypeParam;
  // A matrix of one row and the largest index_t columns has valid
  // structure, but its CSC offsets (columns + 1) do not fit index_t.
  const index_t huge = std::numeric_limits<index_t>::max();
  const CooMatrix<T> coo = Coo<T>(1, huge, {});
  Result<CsrMatrix<T>> csr = ToCsr(coo);
  ASSERT_TRUE(csr.ok()) << csr.status().message();
  EXPECT_EQ(csr->rows(), 1);
  EXPECT_EQ(csr->cols(), huge);
  EXPECT_EQ(ToCsc(coo).status().code(), ErrorCode::kOverflow);
  EXPECT_EQ(ToCsc(*csr).status().code(), ErrorCode::kOverflow);
  Result<CooMatrix<T>> back = ToCoo(*csr);
  ASSERT_TRUE(back.ok());
  EXPECT_EQ(back->cols(), huge);
}

TYPED_TEST(ConversionsTest, ToDenseRefusesAnOverlappingOutput) {
  using T = TypeParam;
  // A full 1 x 1 matrix storing 7; its values viewed as the 1 x 1 output.
  CsrMatrix<T> a = Csr<T>(1, 1, {{0, 0, {7, 0}}});
  Result<ArrayView<T, 2>> output = Reshape(a.values(), *MakeExtents(1, 1));
  ASSERT_TRUE(output.ok());
  EXPECT_EQ(ToDense(a, *output).code(), ErrorCode::kInvalidArgument);
  EXPECT_EQ(EntriesOf(a), (std::vector<Entry>{{0, 0, {7, 0}}}));
  // A refused shape leaves the output unchanged.
  Result<Array<T, 2>> wrong =
      CreateArray<T>(MemorySpace::kHost, *MakeExtents(2, 1));
  ASSERT_TRUE(wrong.ok());
  wrong->view()(0, 0) = ToScalar<T>({5, 0});
  wrong->view()(1, 0) = ToScalar<T>({6, 0});
  EXPECT_EQ(ToDense(a, wrong->view()).code(), ErrorCode::kShape);
  EXPECT_TRUE(Equals(wrong->view()(0, 0), {5, 0}) &&
              Equals(wrong->view()(1, 0), {6, 0}));
}

TYPED_TEST(ConversionsTest, EmptyMatricesConvert) {
  using T = TypeParam;
  const CsrMatrix<T> csr;
  const CscMatrix<T> csc;
  const CooMatrix<T> coo;
  EXPECT_TRUE(ToCsc(csr).ok());
  EXPECT_TRUE(ToCsr(csc).ok());
  EXPECT_TRUE(ToCoo(csr).ok());
  EXPECT_TRUE(ToCoo(csc).ok());
  Result<CsrMatrix<T>> from_coo = ToCsr(coo);
  ASSERT_TRUE(from_coo.ok());
  EXPECT_EQ(from_coo->rows(), 0);
  EXPECT_EQ(Fetch(from_coo->row_offsets()), (std::vector<index_t>{0}));
  EXPECT_TRUE(ToCsc(coo).ok());
}

TYPED_TEST(ConversionsTest, DeviceMatricesAreRefused) {
  using T = TypeParam;
  if (!kDeviceBuild) {
    // No device matrix can be made; ToSpace refuses (formats_test).
    EXPECT_EQ(ToSpace(CsrMatrix<T>(), MemorySpace::kDevice).status().code(),
              ErrorCode::kUnavailable);
    return;
  }
  const CsrMatrix<T> host = Csr<T>(2, 2, {{0, 0, {1, 0}}, {1, 1, {2, 0}}});
  Result<CsrMatrix<T>> csr = ToSpace(host, MemorySpace::kDevice);
  ASSERT_TRUE(csr.ok());
  EXPECT_EQ(ToCsc(*csr).status().code(), ErrorCode::kMemoryAccess);
  EXPECT_EQ(ToCoo(*csr).status().code(), ErrorCode::kMemoryAccess);
  Result<CscMatrix<T>> csc_host = ToCsc(host);
  ASSERT_TRUE(csc_host.ok());
  Result<CscMatrix<T>> csc = ToSpace(*csc_host, MemorySpace::kDevice);
  ASSERT_TRUE(csc.ok());
  EXPECT_EQ(ToCsr(*csc).status().code(), ErrorCode::kMemoryAccess);
  EXPECT_EQ(ToCoo(*csc).status().code(), ErrorCode::kMemoryAccess);
  Result<CooMatrix<T>> coo_host = ToCoo(host);
  ASSERT_TRUE(coo_host.ok());
  Result<CooMatrix<T>> coo = ToSpace(*coo_host, MemorySpace::kDevice);
  ASSERT_TRUE(coo.ok());
  EXPECT_EQ(ToCsr(*coo).status().code(), ErrorCode::kMemoryAccess);
  EXPECT_EQ(ToCsc(*coo).status().code(), ErrorCode::kMemoryAccess);
  Result<Array<T, 2>> dense =
      CreateArray<T>(MemorySpace::kDevice, *MakeExtents(2, 2));
  ASSERT_TRUE(dense.ok());
  ASSERT_TRUE(Fill(dense->view(), T(3)).ok());
  EXPECT_EQ(CsrFromDense<T>(dense->view()).status().code(),
            ErrorCode::kMemoryAccess);
  const auto dense_unchanged = [&] {
    for (const T& value : FetchArray(*dense)) {
      EXPECT_TRUE(Equals(value, {3, 0}));
    }
  };
  EXPECT_EQ(ToDense(host, dense->view()).code(), ErrorCode::kMemoryAccess);
  dense_unchanged();
  EXPECT_EQ(ToDense(*csr, dense->view()).code(), ErrorCode::kMemoryAccess);
  dense_unchanged();
}

}  // namespace
}  // namespace imce::internal_sparse_test
