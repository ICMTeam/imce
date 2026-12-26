// SPDX-License-Identifier: Apache-2.0
// Tests of composite_operators.h (CTX-K-LINOP): sums, products, shifts and
// block operators of dense, banded, sparse and callback operators, nested,
// on the host and (in the CUDA build) the device, against exact integer
// references (operator_test_support.h).
#include "imce/kernels/algebra/composite_operators.h"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas_options.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/algebra/linear_operator.h"
#include "imce/kernels/algebra/matrix_operators.h"
#include "operator_test_support.h"

namespace imce {
namespace {

using internal_operator_test::BandArray;
using internal_operator_test::BandPart;
using internal_operator_test::CheckOperator;
using internal_operator_test::Combine;
using internal_operator_test::CsrOf;
using internal_operator_test::DenseArray;
using internal_operator_test::Exact;
using internal_operator_test::Fetch;
using internal_operator_test::Generator;
using internal_operator_test::Multiply;
using internal_operator_test::RandomExact;
using internal_operator_test::ScalarTypes;
using internal_operator_test::Shifted;
using internal_operator_test::Spaces;
using internal_operator_test::Vector;

template <class T>
class CompositeOperatorsTest : public ::testing::Test {};
TYPED_TEST_SUITE(CompositeOperatorsTest, ScalarTypes);

// The rectangular and square shapes of the composites (the empty ones
// included).
const std::vector<std::pair<index_t, index_t>>& CompositeShapes() {
  static const std::vector<std::pair<index_t, index_t>> shapes{
      {0, 0}, {1, 1}, {4, 4}, {5, 3}, {3, 6}, {6, 6}};
  return shapes;
}

TYPED_TEST(CompositeOperatorsTest, SumOfDenseAndSparse) {
  using T = TypeParam;
  Generator g(51);
  const std::vector<std::pair<std::int64_t, std::int64_t>> coefficients{
      {1, 1}, {2, -3}, {0, 1}, {-1, 0}};
  for (const MemorySpace space : Spaces()) {
    for (const auto& [m, n] : CompositeShapes()) {
      for (const auto& [a, b] : coefficients) {
        const Exact x = RandomExact(m, n, g);
        const Exact y = RandomExact(m, n, g, 50);
        Array<T, 2> storage = DenseArray<T>(x, space);
        Result<DenseOperator<T>> dense = MakeDenseOperator<T>(storage.view());
        Result<SparseOperator<T>> sparse =
            MakeSparseOperator<T>(CsrOf<T>(y, false, space));
        ASSERT_TRUE(dense.ok() && sparse.ok());
        Result<SumOperator<T>> sum = MakeSumOperator<T>(
            static_cast<T>(a), *dense, static_cast<T>(b), *sparse);
        ASSERT_TRUE(sum.ok()) << sum.status().message();
        CheckOperator<T>(*sum, Combine(a, x, b, y), space, g,
                         "sum " + std::to_string(m) + "x" + std::to_string(n) +
                             " a " + std::to_string(a) + " b " +
                             std::to_string(b));
      }
    }
  }
}

TYPED_TEST(CompositeOperatorsTest, ProductOfDenseAndBanded) {
  using T = TypeParam;
  Generator g(52);
  // (m, k, n): A is m x k, B is k x n.
  const std::vector<std::array<index_t, 3>> shapes{
      {0, 0, 0}, {2, 0, 3}, {3, 4, 2}, {4, 4, 4}, {1, 5, 6}, {6, 2, 1}};
  for (const MemorySpace space : Spaces()) {
    for (const auto& [m, k, n] : shapes) {
      const Exact a = RandomExact(m, k, g);
      const Exact b = BandPart(RandomExact(k, n, g), 1, 2);
      Array<T, 2> a_storage = DenseArray<T>(a, space);
      Array<T, 2> b_storage = BandArray<T>(b, 1, 2, 0, space);
      Result<DenseOperator<T>> left = MakeDenseOperator<T>(a_storage.view());
      Result<BandedOperator<T>> right =
          MakeBandedOperator<T>(k, 1, 2, b_storage.view());
      ASSERT_TRUE(left.ok() && right.ok());
      Result<ProductOperator<T>> product =
          MakeProductOperator<T>(*left, *right);
      ASSERT_TRUE(product.ok()) << product.status().message();
      CheckOperator<T>(*product, Multiply(a, b), space, g,
                       "product " + std::to_string(m) + "x" +
                           std::to_string(k) + "x" + std::to_string(n));
    }
  }
}

TYPED_TEST(CompositeOperatorsTest, ShiftOfSparse) {
  using T = TypeParam;
  Generator g(53);
  for (const MemorySpace space : Spaces()) {
    for (const index_t n : {0, 1, 4, 7}) {
      for (const std::int64_t sigma : {-3, 0, 2}) {
        const Exact a = RandomExact(n, n, g, 60);
        Result<SparseOperator<T>> sparse =
            MakeSparseOperator<T>(CsrOf<T>(a, false, space));
        ASSERT_TRUE(sparse.ok());
        Result<ShiftOperator<T>> shift =
            MakeShiftOperator<T>(*sparse, static_cast<T>(sigma));
        ASSERT_TRUE(shift.ok()) << shift.status().message();
        CheckOperator<T>(
            *shift, Shifted(a, sigma), space, g,
            "shift " + std::to_string(n) + " sigma " + std::to_string(sigma));
      }
    }
  }
}

// The exact matrix of a block grid.
Exact Assemble(const std::vector<index_t>& rows,
               const std::vector<index_t>& cols,
               const std::vector<const Exact*>& blocks) {
  index_t m = 0;
  index_t n = 0;
  for (const index_t r : rows) {
    m += r;
  }
  for (const index_t c : cols) {
    n += c;
  }
  Exact out(m, n);
  index_t r0 = 0;
  for (std::size_t i = 0; i < rows.size(); ++i) {
    index_t c0 = 0;
    for (std::size_t j = 0; j < cols.size(); ++j) {
      const Exact* block = blocks[(i * cols.size()) + j];
      if (block != nullptr) {
        for (index_t a = 0; a < rows[i]; ++a) {
          for (index_t b = 0; b < cols[j]; ++b) {
            out(r0 + a, c0 + b) = (*block)(a, b);
          }
        }
      }
      c0 += cols[j];
    }
    r0 += rows[i];
  }
  return out;
}

TYPED_TEST(CompositeOperatorsTest, BlockOfMixedOperatorsWithZeroBlocks) {
  // A 2 x 3 grid, rows (3, 2), columns (3, 0, 4): a dense, a missing, a
  // sparse block in the first row; a missing, an empty (2 x 0) banded and a
  // callback block in the second.
  using T = TypeParam;
  Generator g(54);
  for (const MemorySpace space : Spaces()) {
    const std::vector<index_t> rows{3, 2};
    const std::vector<index_t> cols{3, 0, 4};
    const Exact a00 = RandomExact(3, 3, g);
    const Exact a02 = RandomExact(3, 4, g, 50);
    const Exact a11(2, 0);
    const Exact a12 = RandomExact(2, 4, g);
    Array<T, 2> s00 = DenseArray<T>(a00, space);
    Array<T, 2> s11 = BandArray<T>(a11, 0, 0, 0, space);
    Array<T, 2> s12 = DenseArray<T>(a12, space);
    Result<DenseOperator<T>> b00 = MakeDenseOperator<T>(s00.view());
    Result<SparseOperator<T>> b02 =
        MakeSparseOperator<T>(CsrOf<T>(a02, true, space));
    Result<BandedOperator<T>> b11 = MakeBandedOperator<T>(2, 0, 0, s11.view());
    Result<DenseOperator<T>> b12 = MakeDenseOperator<T>(s12.view());
    ASSERT_TRUE(b00.ok() && b02.ok() && b11.ok() && b12.ok());
    const std::vector<const LinearOperator<T>*> blocks{&*b00,   nullptr, &*b02,
                                                       nullptr, &*b11,   &*b12};
    Result<BlockOperator<T>> block =
        MakeBlockOperator<T>(space, rows, cols, blocks);
    ASSERT_TRUE(block.ok()) << block.status().message();
    EXPECT_EQ(block->block_rows(), 2);
    EXPECT_EQ(block->block_cols(), 3);
    CheckOperator<T>(
        *block,
        Assemble(rows, cols, {&a00, nullptr, &a02, nullptr, &a11, &a12}), space,
        g, "block 2x3");
  }
}

TYPED_TEST(CompositeOperatorsTest, SquareBlockGridDiagonal) {
  // Rows and columns (2, 3, 1): the diagonal runs through the diagonal
  // blocks; the (1, 1) block is missing, so its part of the diagonal is 0.
  using T = TypeParam;
  Generator g(55);
  for (const MemorySpace space : Spaces()) {
    const std::vector<index_t> sizes{2, 3, 1};
    std::vector<Exact> exact;
    std::vector<Array<T, 2>> storage;
    std::vector<Result<DenseOperator<T>>> ops;
    exact.reserve(9);
    storage.reserve(9);
    ops.reserve(9);
    std::vector<const LinearOperator<T>*> blocks;
    std::vector<const Exact*> exact_blocks;
    for (std::size_t i = 0; i < 3; ++i) {
      for (std::size_t j = 0; j < 3; ++j) {
        if (i == 1 && j == 1) {
          blocks.push_back(nullptr);
          exact_blocks.push_back(nullptr);
          continue;
        }
        exact.push_back(RandomExact(sizes[i], sizes[j], g));
        storage.push_back(DenseArray<T>(exact.back(), space));
        ops.push_back(MakeDenseOperator<T>(storage.back().view()));
        ASSERT_TRUE(ops.back().ok());
        blocks.push_back(&*ops.back());
        exact_blocks.push_back(&exact.back());
      }
    }
    Result<BlockOperator<T>> block =
        MakeBlockOperator<T>(space, sizes, sizes, blocks);
    ASSERT_TRUE(block.ok()) << block.status().message();
    CheckOperator<T>(*block, Assemble(sizes, sizes, exact_blocks), space, g,
                     "block 3x3");
  }
}

TYPED_TEST(CompositeOperatorsTest, BlockDiagonalOffTheBlocksIsUnavailable) {
  // Rows (1, 2), columns (2, 1): the diagonal element (1, 1) lies in block
  // (1, 0), which starts at row 1 and column 0.
  using T = TypeParam;
  Generator g(56);
  for (const MemorySpace space : Spaces()) {
    const Exact a10 = RandomExact(2, 2, g);
    Array<T, 2> s10 = DenseArray<T>(a10, space);
    Result<DenseOperator<T>> b10 = MakeDenseOperator<T>(s10.view());
    ASSERT_TRUE(b10.ok());
    const std::vector<index_t> rows{1, 2};
    const std::vector<index_t> cols{2, 1};
    const std::vector<const LinearOperator<T>*> blocks{nullptr, nullptr, &*b10,
                                                       nullptr};
    Result<BlockOperator<T>> block =
        MakeBlockOperator<T>(space, rows, cols, blocks);
    ASSERT_TRUE(block.ok());
    Array<T, 1> d = Vector<T>({T{9}, T{9}, T{9}}, space);
    const Status status = block->Diagonal(d.view());
    EXPECT_EQ(status.code(), ErrorCode::kUnavailable);
    EXPECT_EQ(Fetch(d), (std::vector<T>{T{9}, T{9}, T{9}}));
    // Without a block on the diagonal's path, the diagonal is zero.
    const std::vector<const LinearOperator<T>*> none{nullptr, nullptr, nullptr,
                                                     nullptr};
    Result<BlockOperator<T>> zero =
        MakeBlockOperator<T>(space, rows, cols, none);
    ASSERT_TRUE(zero.ok());
    ASSERT_TRUE(zero->Diagonal(d.view()).ok());
    EXPECT_EQ(Fetch(d), (std::vector<T>{T{0}, T{0}, T{0}}));
  }
}

TYPED_TEST(CompositeOperatorsTest, NestedComposition) {
  // [[2 A + B, C D], [0, E + 3 I]] with A, B dense 3 x 3, C callback 3 x 2,
  // D sparse 2 x 4, E banded 4 x 4: compositions of compositions.
  using T = TypeParam;
  Generator g(57);
  for (const MemorySpace space : Spaces()) {
    const Exact a = RandomExact(3, 3, g);
    const Exact b = RandomExact(3, 3, g);
    const Exact c = RandomExact(3, 2, g);
    const Exact d = RandomExact(2, 4, g, 40);
    const Exact e = BandPart(RandomExact(4, 4, g), 1, 1);
    Array<T, 2> sa = DenseArray<T>(a, space);
    Array<T, 2> sb = DenseArray<T>(b, space);
    Array<T, 2> sc = DenseArray<T>(c, space);
    Array<T, 2> se = BandArray<T>(e, 1, 1, 1, space);
    Result<DenseOperator<T>> oa = MakeDenseOperator<T>(sa.view());
    Result<DenseOperator<T>> ob = MakeDenseOperator<T>(sb.view());
    Result<DenseOperator<T>> c_dense = MakeDenseOperator<T>(sc.view());
    ASSERT_TRUE(oa.ok() && ob.ok() && c_dense.ok());
    const DenseOperator<T>* c_ptr = &*c_dense;
    Result oc = MakeCallbackOperator<T>(
        3, 2, space,
        [c_ptr](Transpose trans, const ReadOnlyArrayView<T, 1>& x,
                const ArrayView<T, 1>& y) {
          return c_ptr->Apply(trans, T{1}, x, T{0}, y);
        });
    Result<SparseOperator<T>> od =
        MakeSparseOperator<T>(CsrOf<T>(d, false, space));
    Result<BandedOperator<T>> oe = MakeBandedOperator<T>(4, 1, 1, se.view());
    ASSERT_TRUE(oc.ok() && od.ok() && oe.ok());
    Result<SumOperator<T>> sum = MakeSumOperator<T>(T{2}, *oa, T{1}, *ob);
    Result<ProductOperator<T>> product = MakeProductOperator<T>(*oc, *od);
    Result<ShiftOperator<T>> shift = MakeShiftOperator<T>(*oe, T{3});
    ASSERT_TRUE(sum.ok() && product.ok() && shift.ok());
    const std::vector<index_t> rows{3, 4};
    const std::vector<index_t> cols{3, 4};
    const std::vector<const LinearOperator<T>*> blocks{&*sum, &*product,
                                                       nullptr, &*shift};
    Result<BlockOperator<T>> block =
        MakeBlockOperator<T>(space, rows, cols, blocks);
    ASSERT_TRUE(block.ok()) << block.status().message();
    const Exact s = Combine(2, a, 1, b);
    const Exact p = Multiply(c, d);
    const Exact h = Shifted(e, 3);
    CheckOperator<T>(*block, Assemble(rows, cols, {&s, &p, nullptr, &h}), space,
                     g, "nested");
    // A sum of the block operator with itself: one more level.
    Result<SumOperator<T>> twice =
        MakeSumOperator<T>(T{1}, *block, T{-2}, *block);
    ASSERT_TRUE(twice.ok());
    const Exact whole = Assemble(rows, cols, {&s, &p, nullptr, &h});
    CheckOperator<T>(*twice, Combine(1, whole, -2, whole), space, g,
                     "sum of nested");
  }
}

}  // namespace
}  // namespace imce
