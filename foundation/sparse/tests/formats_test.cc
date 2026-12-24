// SPDX-License-Identifier: Apache-2.0
// Tests of sparse_formats.h (CTX-F-SPARSE, A1): the factories of the COO,
// CSR and CSC formats accept valid structure and refuse each kind of
// invalid structure with its error code, keeping the caller's arrays; the
// accessors give the stored arrays; ToSpace copies a matrix between the
// spaces; default-constructed and moved-from matrices are 0 by 0. The
// expected values are stated by hand.
#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "sparse_test_support.h"

namespace imce::internal_sparse_test {
namespace {

template <class T>
class FormatsTest : public ::testing::Test {};
TYPED_TEST_SUITE(FormatsTest, ScalarTypes);

// The 3 x 4 matrix
//   [ 1 0 2 0 ]
//   [ 0 0 0 0 ]
//   [ 0 3 0 4 ]
// in CSR: offsets {0, 2, 2, 4}, columns {0, 2, 1, 3}, values {1, 2, 3, 4}.
struct CsrArrays {
  std::vector<index_t> offsets{0, 2, 2, 4};
  std::vector<index_t> cols{0, 2, 1, 3};
  std::vector<std::int64_t> values{1, 2, 3, 4};
};

template <class T>
std::vector<T> Values(const std::vector<std::int64_t>& v) {
  std::vector<T> out;
  out.reserve(v.size());
  for (const std::int64_t x : v) {
    out.push_back(ToScalar<T>({x, kComplex<T> ? -x : 0}));
  }
  return out;
}

// MakeCsr on `a` as `rows` x `cols`; returns the status and checks that a
// refusal leaves the arrays with the caller.
template <class T>
Status TryCsr(index_t rows, index_t cols, const CsrArrays& a) {
  Array<index_t, 1> o = HostArray(a.offsets);
  Array<index_t, 1> c = HostArray(a.cols);
  Array<T, 1> v = HostArray(Values<T>(a.values));
  Result<CsrMatrix<T>> made = MakeCsr<T>(rows, cols, o, c, v);
  if (!made.ok()) {
    EXPECT_EQ(o.size(), static_cast<index_t>(a.offsets.size()));
    EXPECT_EQ(c.size(), static_cast<index_t>(a.cols.size()));
    EXPECT_EQ(v.size(), static_cast<index_t>(a.values.size()));
    return made.status();
  }
  return Status::Ok();
}

TYPED_TEST(FormatsTest, CsrKeepsValidStructure) {
  using T = TypeParam;
  const CsrArrays a;
  Array<index_t, 1> o = HostArray(a.offsets);
  Array<index_t, 1> c = HostArray(a.cols);
  Array<T, 1> v = HostArray(Values<T>(a.values));
  Result<CsrMatrix<T>> made = MakeCsr<T>(3, 4, o, c, v);
  ASSERT_TRUE(made.ok()) << made.status().message();
  EXPECT_EQ(made->rows(), 3);
  EXPECT_EQ(made->cols(), 4);
  EXPECT_EQ(made->entries(), 4);
  EXPECT_EQ(made->space(), MemorySpace::kHost);
  EXPECT_EQ(Fetch(made->row_offsets()), a.offsets);
  EXPECT_EQ(Fetch(made->col_indices()), a.cols);
  const std::vector<T> values = Fetch(made->values());
  ASSERT_EQ(values.size(), 4U);
  for (std::size_t k = 0; k < 4; ++k) {
    EXPECT_TRUE(
        Equals(values[k], Exact{a.values[k], kComplex<T> ? -a.values[k] : 0}));
  }
  const std::vector<Entry> expected{{0, 0, {1, kComplex<T> ? -1 : 0}},
                                    {0, 2, {2, kComplex<T> ? -2 : 0}},
                                    {2, 1, {3, kComplex<T> ? -3 : 0}},
                                    {2, 3, {4, kComplex<T> ? -4 : 0}}};
  EXPECT_EQ(EntriesOf(*made), expected);
  // The values are writable through values(); the structure is not.
  made->values()(1) = ToScalar<T>({7, 0});
  EXPECT_TRUE(Equals(Fetch(made->values())[1], Exact{7, 0}));
}

TYPED_TEST(FormatsTest, CsrAcceptsEmptyRowsZeroExtentsAndExplicitZeros) {
  using T = TypeParam;
  EXPECT_TRUE(TryCsr<T>(0, 0, {{0}, {}, {}}).ok());
  EXPECT_TRUE(TryCsr<T>(0, 5, {{0}, {}, {}}).ok());
  EXPECT_TRUE(TryCsr<T>(3, 0, {{0, 0, 0, 0}, {}, {}}).ok());
  EXPECT_TRUE(TryCsr<T>(2, 2, {{0, 1, 2}, {1, 0}, {0, 0}}).ok());
}

TYPED_TEST(FormatsTest, CsrRefusesInvalidStructure) {
  using T = TypeParam;
  const CsrArrays good;
  EXPECT_EQ(TryCsr<T>(-1, 4, good).code(), ErrorCode::kInvalidArgument);
  EXPECT_EQ(TryCsr<T>(3, -4, good).code(), ErrorCode::kInvalidArgument);
  // Offsets of the wrong length.
  EXPECT_EQ(TryCsr<T>(4, 4, good).code(), ErrorCode::kShape);
  EXPECT_EQ(TryCsr<T>(2, 4, good).code(), ErrorCode::kShape);
  // Indices and values of different lengths.
  CsrArrays bad = good;
  bad.values.push_back(5);
  EXPECT_EQ(TryCsr<T>(3, 4, bad).code(), ErrorCode::kShape);
  // Offsets that do not start at 0, decrease or miss the entry count.
  bad = good;
  bad.offsets = {1, 2, 2, 4};
  EXPECT_EQ(TryCsr<T>(3, 4, bad).code(), ErrorCode::kInvalidArgument);
  bad.offsets = {0, 3, 2, 4};
  EXPECT_EQ(TryCsr<T>(3, 4, bad).code(), ErrorCode::kInvalidArgument);
  bad.offsets = {0, 2, 2, 3};
  EXPECT_EQ(TryCsr<T>(3, 4, bad).code(), ErrorCode::kInvalidArgument);
  bad.offsets = {0, 5, 2, 4};  // beyond the entries, then back
  EXPECT_EQ(TryCsr<T>(3, 4, bad).code(), ErrorCode::kInvalidArgument);
  // Indices outside the matrix.
  bad = good;
  bad.cols = {0, 4, 1, 3};
  EXPECT_EQ(TryCsr<T>(3, 4, bad).code(), ErrorCode::kInvalidArgument);
  bad.cols = {-1, 2, 1, 3};
  EXPECT_EQ(TryCsr<T>(3, 4, bad).code(), ErrorCode::kInvalidArgument);
  // Indices of a row that are unsorted or repeated.
  bad.cols = {2, 0, 1, 3};
  EXPECT_EQ(TryCsr<T>(3, 4, bad).code(), ErrorCode::kInvalidArgument);
  bad.cols = {2, 2, 1, 3};
  EXPECT_EQ(TryCsr<T>(3, 4, bad).code(), ErrorCode::kInvalidArgument);
  // Across rows the columns may go down.
  bad.cols = {2, 3, 0, 1};
  EXPECT_TRUE(TryCsr<T>(3, 4, bad).ok());
}

TYPED_TEST(FormatsTest, CscKeepsValidStructureAndRefusesInvalid) {
  using T = TypeParam;
  // The same 3 x 4 matrix in CSC: offsets {0, 1, 2, 3, 4}, rows
  // {0, 2, 0, 2}, values {1, 3, 2, 4}.
  Array<index_t, 1> o = HostArray(std::vector<index_t>{0, 1, 2, 3, 4});
  Array<index_t, 1> r = HostArray(std::vector<index_t>{0, 2, 0, 2});
  Array<T, 1> v = HostArray(Values<T>({1, 3, 2, 4}));
  Result<CscMatrix<T>> made = MakeCsc<T>(3, 4, o, r, v);
  ASSERT_TRUE(made.ok()) << made.status().message();
  EXPECT_EQ(made->rows(), 3);
  EXPECT_EQ(made->cols(), 4);
  EXPECT_EQ(made->entries(), 4);
  EXPECT_EQ(Fetch(made->col_offsets()), (std::vector<index_t>{0, 1, 2, 3, 4}));
  EXPECT_EQ(Fetch(made->row_indices()), (std::vector<index_t>{0, 2, 0, 2}));
  const std::int64_t sign = kComplex<T> ? -1 : 0;
  const std::vector<Entry> expected{{0, 0, {1, sign}},
                                    {2, 1, {3, 3 * sign}},
                                    {0, 2, {2, 2 * sign}},
                                    {2, 3, {4, 4 * sign}}};
  EXPECT_EQ(EntriesOf(*made), expected);
  // A row index of 3 lies outside 3 rows; offsets need cols + 1 elements;
  // repeated rows in a column are refused.
  const auto attempt = [](const std::vector<index_t>& offsets,
                          const std::vector<index_t>& rows, index_t m,
                          index_t n) {
    Array<index_t, 1> oo = HostArray(offsets);
    Array<index_t, 1> rr = HostArray(rows);
    Array<T, 1> vv =
        HostArray(std::vector<T>(rows.size(), ToScalar<T>({1, 0})));
    return MakeCsc<T>(m, n, oo, rr, vv).status().code();
  };
  EXPECT_EQ(attempt({0, 1, 2, 3, 4}, {0, 3, 0, 2}, 3, 4),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(attempt({0, 1, 2, 3, 4}, {0, 2, 0, 2}, 4, 3), ErrorCode::kShape);
  EXPECT_EQ(attempt({0, 2, 2, 3, 4}, {1, 1, 0, 2}, 3, 4),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(attempt({0, 2, 2, 3, 4}, {1, 0, 0, 2}, 3, 4),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(attempt({0, 2, 2, 3, 4}, {0, 1, 0, 2}, 3, 4), ErrorCode::kOk);
}

TYPED_TEST(FormatsTest, CooAllowsAnyOrderAndDuplicatesAndRefusesOutside) {
  using T = TypeParam;
  const auto attempt = [](const std::vector<index_t>& rows,
                          const std::vector<index_t>& cols, std::size_t values,
                          index_t m, index_t n) {
    Array<index_t, 1> r = HostArray(rows);
    Array<index_t, 1> c = HostArray(cols);
    Array<T, 1> v = HostArray(std::vector<T>(values, ToScalar<T>({1, 0})));
    Result<CooMatrix<T>> made = MakeCoo<T>(m, n, r, c, v);
    if (!made.ok()) {
      EXPECT_EQ(r.size(), static_cast<index_t>(rows.size()));
      EXPECT_EQ(v.size(), static_cast<index_t>(values));
    }
    return made.status().code();
  };
  // Unordered, with the duplicate (1, 0).
  EXPECT_EQ(attempt({2, 1, 0, 1}, {3, 0, 1, 0}, 4, 3, 4), ErrorCode::kOk);
  EXPECT_EQ(attempt({}, {}, 0, 0, 0), ErrorCode::kOk);
  EXPECT_EQ(attempt({3}, {0}, 1, 3, 4), ErrorCode::kInvalidArgument);
  EXPECT_EQ(attempt({0}, {4}, 1, 3, 4), ErrorCode::kInvalidArgument);
  EXPECT_EQ(attempt({-1}, {0}, 1, 3, 4), ErrorCode::kInvalidArgument);
  EXPECT_EQ(attempt({0}, {-1}, 1, 3, 4), ErrorCode::kInvalidArgument);
  EXPECT_EQ(attempt({0}, {0}, 1, -3, 4), ErrorCode::kInvalidArgument);
  EXPECT_EQ(attempt({0, 1}, {0}, 2, 3, 4), ErrorCode::kShape);
  EXPECT_EQ(attempt({0}, {0}, 2, 3, 4), ErrorCode::kShape);

  Array<index_t, 1> r = HostArray(std::vector<index_t>{2, 1, 0, 1});
  Array<index_t, 1> c = HostArray(std::vector<index_t>{3, 0, 1, 0});
  Array<T, 1> v = HostArray(Values<T>({5, 6, 7, 8}));
  Result<CooMatrix<T>> made = MakeCoo<T>(3, 4, r, c, v);
  ASSERT_TRUE(made.ok());
  EXPECT_EQ(made->rows(), 3);
  EXPECT_EQ(made->cols(), 4);
  EXPECT_EQ(made->entries(), 4);
  EXPECT_EQ(Fetch(made->row_indices()), (std::vector<index_t>{2, 1, 0, 1}));
  EXPECT_EQ(Fetch(made->col_indices()), (std::vector<index_t>{3, 0, 1, 0}));
}

TYPED_TEST(FormatsTest, FactoriesRefuseOneArrayForBothIndexArguments) {
  using T = TypeParam;
  // Valid as offsets and as indices of a 1 x 3 matrix with two entries,
  // were it passed once: {0, 2} validated twice would leave no indices.
  Array<index_t, 1> p = HostArray(std::vector<index_t>{0, 2});
  Array<T, 1> v = HostArray(Values<T>({1, 2}));
  EXPECT_EQ(MakeCsr<T>(1, 3, p, p, v).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(MakeCsc<T>(3, 1, p, p, v).status().code(),
            ErrorCode::kInvalidArgument);
  Array<index_t, 1> q = HostArray(std::vector<index_t>{0});
  Array<T, 1> w = HostArray(Values<T>({1}));
  EXPECT_EQ(MakeCoo<T>(1, 1, q, q, w).status().code(),
            ErrorCode::kInvalidArgument);
  // Every array stays with the caller.
  EXPECT_EQ(Fetch(p.view()), (std::vector<index_t>{0, 2}));
  EXPECT_EQ(v.size(), 2);
  EXPECT_EQ(Fetch(q.view()), (std::vector<index_t>{0}));
  EXPECT_EQ(w.size(), 1);
}

TYPED_TEST(FormatsTest, FactoriesRefuseDeviceArrays) {
  using T = TypeParam;
  Result<Array<index_t, 1>> device =
      CreateArray<index_t>(MemorySpace::kDevice, *MakeExtents(4));
  if (!kDeviceBuild) {
    // Without the device no device array exists to pass.
    EXPECT_EQ(device.status().code(), ErrorCode::kUnavailable);
    return;
  }
  ASSERT_TRUE(device.ok());
  Array<index_t, 1> cols = HostArray(std::vector<index_t>{0, 2, 1, 3});
  Array<T, 1> values = HostArray(Values<T>({1, 2, 3, 4}));
  EXPECT_EQ(MakeCsr<T>(3, 4, *device, cols, values).status().code(),
            ErrorCode::kMemoryAccess);
  EXPECT_EQ(MakeCsc<T>(4, 3, *device, cols, values).status().code(),
            ErrorCode::kMemoryAccess);
  Array<index_t, 1> rows = HostArray(std::vector<index_t>{0, 0, 2, 2});
  EXPECT_EQ(MakeCoo<T>(3, 4, rows, *device, values).status().code(),
            ErrorCode::kMemoryAccess);
  EXPECT_EQ(device->size(), 4);
}

TYPED_TEST(FormatsTest, ToSpaceCopiesEveryFormat) {
  using T = TypeParam;
  const std::vector<Entry> entries{
      {0, 0, {1, 0}}, {0, 2, {2, 1}}, {2, 1, {3, -1}}, {2, 3, {4, 2}}};
  std::vector<Entry> expected = entries;
  if (!kComplex<T>) {
    for (Entry& e : expected) {
      e.value.im = 0;
    }
  }
  const CsrMatrix<T> host = Csr<T>(3, 4, entries);
  for (const MemorySpace space : {MemorySpace::kHost, MemorySpace::kDevice}) {
    Result<CsrMatrix<T>> placed = ToSpace(host, space);
    if (space == MemorySpace::kDevice && !kDeviceBuild) {
      EXPECT_EQ(placed.status().code(), ErrorCode::kUnavailable);
      continue;
    }
    ASSERT_TRUE(placed.ok()) << placed.status().message();
    EXPECT_EQ(placed->space(), space);
    EXPECT_EQ(placed->rows(), 3);
    EXPECT_EQ(placed->cols(), 4);
    EXPECT_EQ(placed->entries(), 4);
    EXPECT_EQ(EntriesOf(*placed), expected);  // copied back to the host

    Array<index_t, 1> o = HostArray(std::vector<index_t>{0, 1, 2, 3, 4});
    Array<index_t, 1> r = HostArray(std::vector<index_t>{0, 2, 0, 2});
    Array<T, 1> v = HostArray(Values<T>({1, 3, 2, 4}));
    Result<CscMatrix<T>> csc = MakeCsc<T>(3, 4, o, r, v);
    ASSERT_TRUE(csc.ok());
    Result<CscMatrix<T>> csc_placed = ToSpace(*csc, space);
    ASSERT_TRUE(csc_placed.ok());
    EXPECT_EQ(csc_placed->space(), space);
    const std::int64_t s = kComplex<T> ? -1 : 0;  // Values<T> sets im = -re
    EXPECT_EQ(EntriesOf(*csc_placed), (std::vector<Entry>{{0, 0, {1, s}},
                                                          {2, 1, {3, 3 * s}},
                                                          {0, 2, {2, 2 * s}},
                                                          {2, 3, {4, 4 * s}}}));

    Array<index_t, 1> cr = HostArray(std::vector<index_t>{2, 1, 1});
    Array<index_t, 1> cc = HostArray(std::vector<index_t>{3, 0, 0});
    Array<T, 1> cv = HostArray(Values<T>({5, 6, 7}));
    Result<CooMatrix<T>> coo = MakeCoo<T>(3, 4, cr, cc, cv);
    ASSERT_TRUE(coo.ok());
    Result<CooMatrix<T>> coo_placed = ToSpace(*coo, space);
    ASSERT_TRUE(coo_placed.ok());
    EXPECT_EQ(coo_placed->space(), space);
    EXPECT_EQ(coo_placed->rows(), 3);
    EXPECT_EQ(coo_placed->cols(), 4);
    // The stored entries in their order, the duplicate (1, 0) included.
    EXPECT_EQ(EntriesOf(*coo_placed),
              (std::vector<Entry>{
                  {2, 3, {5, 5 * s}}, {1, 0, {6, 6 * s}}, {1, 0, {7, 7 * s}}}));
  }
}

TYPED_TEST(FormatsTest, DefaultAndMovedFromMatricesAreEmpty) {
  using T = TypeParam;
  const CsrMatrix<T> empty;
  EXPECT_EQ(empty.rows(), 0);
  EXPECT_EQ(empty.cols(), 0);
  EXPECT_EQ(empty.entries(), 0);
  EXPECT_EQ(empty.space(), MemorySpace::kHost);
  EXPECT_EQ(empty.row_offsets().size(), 0);
  const CscMatrix<T> empty_csc;
  EXPECT_EQ(empty_csc.rows(), 0);
  EXPECT_EQ(empty_csc.col_offsets().size(), 0);
  const CooMatrix<T> empty_coo;
  EXPECT_EQ(empty_coo.entries(), 0);

  CsrMatrix<T> a = Csr<T>(2, 3, {{0, 1, {1, 0}}, {1, 2, {2, 0}}});
  CsrMatrix<T> b = std::move(a);
  EXPECT_EQ(b.rows(), 2);
  EXPECT_EQ(b.entries(), 2);
  // The moved-from state is documented: 0 by 0 without arrays.
  // NOLINTNEXTLINE(bugprone-use-after-move,clang-analyzer-cplusplus.Move)
  const std::vector<index_t> state{a.rows(), a.cols(), a.entries(),
                                   a.row_offsets().size()};
  EXPECT_EQ(state, (std::vector<index_t>{0, 0, 0, 0}));
  Result<CsrMatrix<T>> copied = ToSpace(empty, MemorySpace::kHost);
  ASSERT_TRUE(copied.ok());
  EXPECT_EQ(copied->rows(), 0);
}

}  // namespace
}  // namespace imce::internal_sparse_test
