// SPDX-License-Identifier: Apache-2.0
// Tests of composite_operators.h (CTX-K-LINOP): sums, products, shifts and
// block operators of dense, banded, sparse and callback operators, nested,
// on the host and (in the CUDA build) the device, against exact integer
// references (operator_test_support.h).
#include "imce/kernels/algebra/composite_operators.h"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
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
  const std::vector<std::pair<std::int64_t, std::int64_t>> coefficients{
      {1, 1}, {2, -3}, {0, 1}, {-1, 0}};
  for (const MemorySpace space : Spaces()) {
    // The same cases in every space.
    Generator g(51);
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
  // (m, k, n): A is m x k, B is k x n.
  const std::vector<std::array<index_t, 3>> shapes{
      {0, 0, 0}, {2, 0, 3}, {3, 4, 2}, {4, 4, 4}, {1, 5, 6}, {6, 2, 1}};
  for (const MemorySpace space : Spaces()) {
    // The same cases in every space.
    Generator g(52);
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
  for (const MemorySpace space : Spaces()) {
    // The same cases in every space.
    Generator g(53);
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
  for (const MemorySpace space : Spaces()) {
    // The same cases in every space.
    Generator g(54);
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
  for (const MemorySpace space : Spaces()) {
    // The same cases in every space.
    Generator g(55);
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

TYPED_TEST(CompositeOperatorsTest, BlockDiagonalOffTheBlocksIsProbed) {
  // Rows (1, 2), columns (2, 1): the diagonal element (1, 1) lies in block
  // (1, 0), which starts at row 1 and column 0, so the diagonal is probed.
  using T = TypeParam;
  for (const MemorySpace space : Spaces()) {
    Generator g(56);
    const std::vector<index_t> rows{1, 2};
    const std::vector<index_t> cols{2, 1};
    const Exact a00 = RandomExact(1, 2, g);
    const Exact a10 = RandomExact(2, 2, g);
    const Exact a11 = RandomExact(2, 1, g, 50);
    Array<T, 2> s00 = DenseArray<T>(a00, space);
    Array<T, 2> s10 = DenseArray<T>(a10, space);
    Result<DenseOperator<T>> b00 = MakeDenseOperator<T>(s00.view());
    Result<DenseOperator<T>> b10 = MakeDenseOperator<T>(s10.view());
    Result<SparseOperator<T>> b11 =
        MakeSparseOperator<T>(CsrOf<T>(a11, false, space));
    ASSERT_TRUE(b00.ok() && b10.ok() && b11.ok());
    const std::vector<const LinearOperator<T>*> blocks{&*b00, nullptr, &*b10,
                                                       &*b11};
    Result<BlockOperator<T>> block =
        MakeBlockOperator<T>(space, rows, cols, blocks);
    ASSERT_TRUE(block.ok());
    CheckOperator<T>(*block, Assemble(rows, cols, {&a00, nullptr, &a10, &a11}),
                     space, g, "misaligned block grid");
    // The 2 x 2 identity as two 1 x 2 block rows: diagonal (1, 1).
    Exact top(1, 2);
    top(0, 0) = 1;
    Exact bottom(1, 2);
    bottom(0, 1) = 1;
    Array<T, 2> s_top = DenseArray<T>(top, space);
    Array<T, 2> s_bottom = DenseArray<T>(bottom, space);
    Result<DenseOperator<T>> o_top = MakeDenseOperator<T>(s_top.view());
    Result<DenseOperator<T>> o_bottom = MakeDenseOperator<T>(s_bottom.view());
    ASSERT_TRUE(o_top.ok() && o_bottom.ok());
    const std::vector<index_t> unit_rows{1, 1};
    const std::vector<index_t> two{2};
    const std::vector<const LinearOperator<T>*> halves{&*o_top, &*o_bottom};
    Result<BlockOperator<T>> identity =
        MakeBlockOperator<T>(space, unit_rows, two, halves);
    ASSERT_TRUE(identity.ok());
    CheckOperator<T>(*identity, Shifted(Exact(2, 2), 1), space, g,
                     "identity by block rows");
    Array<T, 1> d = Vector<T>({T{9}, T{9}}, space);
    ASSERT_TRUE(identity->Diagonal(d.view()).ok());
    EXPECT_EQ(Fetch(d), (std::vector<T>{T{1}, T{1}}));
    // Without a block on the diagonal's path, the diagonal is zero.
    const std::vector<const LinearOperator<T>*> none{nullptr, nullptr, nullptr,
                                                     nullptr};
    Result<BlockOperator<T>> zero =
        MakeBlockOperator<T>(space, rows, cols, none);
    ASSERT_TRUE(zero.ok());
    Array<T, 1> z = Vector<T>({T{9}, T{9}, T{9}}, space);
    ASSERT_TRUE(zero->Diagonal(z.view()).ok());
    EXPECT_EQ(Fetch(z), (std::vector<T>{T{0}, T{0}, T{0}}));
  }
}

// An apply function that counts its calls and writes zero.
template <class T>
struct Counting {
  int* calls = nullptr;
  MemorySpace space = MemorySpace::kHost;
  Status operator()(Transpose /*trans*/, const ReadOnlyArrayView<T, 1>& /*x*/,
                    const ArrayView<T, 1>& /*y*/) const {
    ++*calls;
    return Status::Ok();
  }
};

TYPED_TEST(CompositeOperatorsTest, NestedScalarRefusalsComeBeforeAnyWork) {
  // With alpha = 2^E (E = 500 for double, 60 for float) and a shift by 2
  // nested in a sum, a product and a block, alpha sigma = 2^(E+1) is outside
  // the domain: each composite refuses before calling any operand. A
  // product applies its outer factor with alpha and its inner one with 1:
  // U S refuses only transposed (S outer), S U only untransposed.
  using T = TypeParam;
  constexpr int kEnd = std::is_same_v<T, double> ? 500 : 60;
  const T alpha = std::ldexp(T{1}, kEnd);
  for (const MemorySpace space : Spaces()) {
    int calls = 0;
    Result unit =
        MakeCallbackOperator<T>(2, 2, space, Counting<T>{&calls, space});
    ASSERT_TRUE(unit.ok());
    Result<ShiftOperator<T>> shift = MakeShiftOperator<T>(*unit, T{2});
    ASSERT_TRUE(shift.ok());
    Result<SumOperator<T>> sum = MakeSumOperator<T>(T{1}, *unit, T{1}, *shift);
    Result<ProductOperator<T>> product = MakeProductOperator<T>(*unit, *shift);
    Result<ProductOperator<T>> swapped = MakeProductOperator<T>(*shift, *unit);
    const std::vector<index_t> sizes{2, 2};
    const std::vector<const LinearOperator<T>*> blocks{&*unit, nullptr, nullptr,
                                                       &*shift};
    Result<BlockOperator<T>> block =
        MakeBlockOperator<T>(space, sizes, sizes, blocks);
    ASSERT_TRUE(sum.ok() && product.ok() && swapped.ok() && block.ok());
    Array<T, 1> x = Vector<T>({T{1}, T{1}}, space);
    Array<T, 1> y = Vector<T>({T{7}, T{8}}, space);
    Array<T, 1> x4 = Vector<T>({T{1}, T{1}, T{1}, T{1}}, space);
    Array<T, 1> y4 = Vector<T>({T{7}, T{8}, T{9}, T{10}}, space);
    for (const Transpose trans : {Transpose::kNo, Transpose::kTranspose}) {
      EXPECT_EQ(sum->Apply(trans, alpha, x.view(), T{0}, y.view()).code(),
                ErrorCode::kInvalidArgument);
      EXPECT_EQ(block->Apply(trans, alpha, x4.view(), T{0}, y4.view()).code(),
                ErrorCode::kInvalidArgument);
    }
    EXPECT_EQ(
        product->Apply(Transpose::kTranspose, alpha, x.view(), T{0}, y.view())
            .code(),
        ErrorCode::kInvalidArgument);
    EXPECT_EQ(
        swapped->Apply(Transpose::kNo, alpha, x.view(), T{0}, y.view()).code(),
        ErrorCode::kInvalidArgument);
    EXPECT_EQ(calls, 0);
    EXPECT_EQ(Fetch(y), (std::vector<T>{T{7}, T{8}}));
    EXPECT_EQ(Fetch(y4), (std::vector<T>{T{7}, T{8}, T{9}, T{10}}));
  }
}

TYPED_TEST(CompositeOperatorsTest,
           FailedOperandDiagonalLeavesTheDiagonalUnchanged) {
  // A sum and a block-diagonal operator whose second operand is a callback
  // without a diagonal function: its first probing application succeeds
  // (it applies the first operand) and its second fails, after the first
  // operand's diagonal exists. The callback's Status comes back unchanged
  // and d keeps its values.
  using T = TypeParam;
  for (const MemorySpace space : Spaces()) {
    Array<T, 2> storage = DenseArray<T>(Shifted(Exact(2, 2), 1), space);
    Result<DenseOperator<T>> unit = MakeDenseOperator<T>(storage.view());
    ASSERT_TRUE(unit.ok());
    int calls = 0;
    const LinearOperator<T>* first = &*unit;
    Result failing = MakeCallbackOperator<T>(
        2, 2, space,
        [first, &calls](Transpose trans, const ReadOnlyArrayView<T, 1>& x,
                        const ArrayView<T, 1>& y) {
          if (++calls == 2) {
            return Status(ErrorCode::kProvider, "cannot apply");
          }
          return first->Apply(trans, T{1}, x, T{0}, y);
        });
    ASSERT_TRUE(failing.ok());
    Result<SumOperator<T>> sum =
        MakeSumOperator<T>(T{1}, *unit, T{1}, *failing);
    const std::vector<index_t> sizes{2, 2};
    const std::vector<const LinearOperator<T>*> blocks{&*unit, nullptr, nullptr,
                                                       &*failing};
    Result<BlockOperator<T>> block =
        MakeBlockOperator<T>(space, sizes, sizes, blocks);
    ASSERT_TRUE(sum.ok() && block.ok());
    Array<T, 1> d = Vector<T>({T{7}, T{8}}, space);
    const Status summed = sum->Diagonal(d.view());
    EXPECT_EQ(summed.code(), ErrorCode::kProvider);
    EXPECT_EQ(summed.message(), "cannot apply");
    EXPECT_EQ(calls, 2);
    EXPECT_EQ(Fetch(d), (std::vector<T>{T{7}, T{8}}));
    calls = 0;
    Array<T, 1> d4 = Vector<T>({T{7}, T{8}, T{9}, T{10}}, space);
    const Status blocked = block->Diagonal(d4.view());
    EXPECT_EQ(blocked.code(), ErrorCode::kProvider);
    EXPECT_EQ(blocked.message(), "cannot apply");
    EXPECT_EQ(calls, 2);
    EXPECT_EQ(Fetch(d4), (std::vector<T>{T{7}, T{8}, T{9}, T{10}}));
  }
}

TYPED_TEST(CompositeOperatorsTest, OperandsApplySkipsAreNotScaleChecked) {
  // CheckScale() descends only where Apply() works. With alpha = 2^E:
  // P = (2 A + B) R with A, B of 1 x 0 and R of 0 x 1 is the 1 x 1 zero
  // matrix; untransposed its outer factor has an empty inner extent, and
  // transposed its factors have empty outputs or inner extents, so P x = 0
  // although 2 alpha is outside the domain. S = 0 Q + I, with
  // Q = C (2^E (C + 2 I) + C), applies Q with 0, so I x comes back
  // although Q itself refuses every application untransposed. No callback
  // is called.
  using T = TypeParam;
  constexpr int kEnd = std::is_same_v<T, double> ? 500 : 60;
  const T alpha = std::ldexp(T{1}, kEnd);
  for (const MemorySpace space : Spaces()) {
    int calls = 0;
    Result a = MakeCallbackOperator<T>(1, 0, space, Counting<T>{&calls, space});
    Result b = MakeCallbackOperator<T>(1, 0, space, Counting<T>{&calls, space});
    Result r = MakeCallbackOperator<T>(0, 1, space, Counting<T>{&calls, space});
    ASSERT_TRUE(a.ok() && b.ok() && r.ok());
    Result<SumOperator<T>> left = MakeSumOperator<T>(T{2}, *a, T{1}, *b);
    ASSERT_TRUE(left.ok());
    Result<ProductOperator<T>> empty = MakeProductOperator<T>(*left, *r);
    ASSERT_TRUE(empty.ok());
    for (const Transpose trans : {Transpose::kNo, Transpose::kTranspose}) {
      Array<T, 1> x = Vector<T>({T{1}}, space);
      Array<T, 1> y = Vector<T>({T{7}}, space);
      EXPECT_TRUE(empty->Apply(trans, alpha, x.view(), T{0}, y.view()).ok());
      EXPECT_EQ(Fetch(y), (std::vector<T>{T{0}}));
    }

    Result c = MakeCallbackOperator<T>(2, 2, space, Counting<T>{&calls, space});
    ASSERT_TRUE(c.ok());
    Result<ShiftOperator<T>> shift = MakeShiftOperator<T>(*c, T{2});
    ASSERT_TRUE(shift.ok());
    Result<SumOperator<T>> wide = MakeSumOperator<T>(alpha, *shift, T{1}, *c);
    ASSERT_TRUE(wide.ok());
    Result<ProductOperator<T>> q = MakeProductOperator<T>(*c, *wide);
    ASSERT_TRUE(q.ok());
    Array<T, 2> storage = DenseArray<T>(Shifted(Exact(2, 2), 1), space);
    Result<DenseOperator<T>> unit = MakeDenseOperator<T>(storage.view());
    ASSERT_TRUE(unit.ok());
    Result<SumOperator<T>> s = MakeSumOperator<T>(T{0}, *q, T{1}, *unit);
    ASSERT_TRUE(s.ok());
    for (const Transpose trans : {Transpose::kNo, Transpose::kTranspose}) {
      Array<T, 1> x = Vector<T>({T{1}, T{-1}}, space);
      Array<T, 1> y = Vector<T>({T{7}, T{8}}, space);
      EXPECT_TRUE(s->Apply(trans, T{1}, x.view(), T{0}, y.view()).ok());
      EXPECT_EQ(Fetch(y), (std::vector<T>{T{1}, T{-1}}));
    }
    Array<T, 1> x = Vector<T>({T{1}, T{-1}}, space);
    Array<T, 1> y = Vector<T>({T{7}, T{8}}, space);
    EXPECT_EQ(q->Apply(Transpose::kNo, T{1}, x.view(), T{0}, y.view()).code(),
              ErrorCode::kInvalidArgument);
    EXPECT_EQ(Fetch(y), (std::vector<T>{T{7}, T{8}}));
    EXPECT_EQ(calls, 0);
  }
}

TYPED_TEST(CompositeOperatorsTest, ProductScalesOnlyItsOuterFactor) {
  // P = I (I + 2 I) with alpha = 2^E: untransposed, the shift is the inner
  // factor, applied with 1, and the identity the outer, applied with alpha,
  // so y = 3 alpha x. Transposed, alpha would reach the shift: refused.
  // Swapping the factors swaps the orientations.
  using T = TypeParam;
  constexpr int kEnd = std::is_same_v<T, double> ? 500 : 60;
  const T alpha = std::ldexp(T{1}, kEnd);
  for (const MemorySpace space : Spaces()) {
    Array<T, 2> storage = DenseArray<T>(Shifted(Exact(2, 2), 1), space);
    Result<DenseOperator<T>> unit = MakeDenseOperator<T>(storage.view());
    ASSERT_TRUE(unit.ok());
    Result<ShiftOperator<T>> shift = MakeShiftOperator<T>(*unit, T{2});
    ASSERT_TRUE(shift.ok());
    Result<ProductOperator<T>> product = MakeProductOperator<T>(*unit, *shift);
    Result<ProductOperator<T>> swapped = MakeProductOperator<T>(*shift, *unit);
    ASSERT_TRUE(product.ok() && swapped.ok());
    Array<T, 1> x = Vector<T>({T{1}, T{-1}}, space);
    const std::vector<T> expected{T{3} * alpha, T{-3} * alpha};
    Array<T, 1> y = Vector<T>({T{7}, T{8}}, space);
    ASSERT_TRUE(
        product->Apply(Transpose::kNo, alpha, x.view(), T{0}, y.view()).ok());
    EXPECT_EQ(Fetch(y), expected);
    Array<T, 1> z = Vector<T>({T{7}, T{8}}, space);
    ASSERT_TRUE(
        swapped->Apply(Transpose::kTranspose, alpha, x.view(), T{0}, z.view())
            .ok());
    EXPECT_EQ(Fetch(z), expected);
    Array<T, 1> w = Vector<T>({T{7}, T{8}}, space);
    EXPECT_EQ(
        product->Apply(Transpose::kTranspose, alpha, x.view(), T{0}, w.view())
            .code(),
        ErrorCode::kInvalidArgument);
    EXPECT_EQ(
        swapped->Apply(Transpose::kNo, alpha, x.view(), T{0}, w.view()).code(),
        ErrorCode::kInvalidArgument);
    EXPECT_EQ(Fetch(w), (std::vector<T>{T{7}, T{8}}));
  }
}

TYPED_TEST(CompositeOperatorsTest, OutputsSharingAnOperandsMatrixAreRefused) {
  // y is the memory of the dense operand of a sum, a product, a shift and a
  // block: refused before anything is written.
  using T = TypeParam;
  for (const MemorySpace space : Spaces()) {
    Array<T, 1> memory = Vector<T>({T{1}, T{2}, T{3}, T{4}}, space);
    Result<Layout<2>> by_columns = MakeLayout(*MakeExtents(2, 2), LayoutLeft{});
    ASSERT_TRUE(by_columns.ok());
    Result<ArrayView<T, 2>> matrix =
        MakeArrayView(memory.view().elements(), *by_columns);
    ASSERT_TRUE(matrix.ok());
    const std::array<index_t, 1> at2{2};
    Result<ArrayView<T, 1>> y = Subview(memory.view(), at2, *MakeExtents(2));
    ASSERT_TRUE(y.ok());
    Result<DenseOperator<T>> dense = MakeDenseOperator<T>(*matrix);
    Array<T, 2> other_storage = DenseArray<T>(Exact(2, 2), space);
    Result<DenseOperator<T>> other = MakeDenseOperator<T>(other_storage.view());
    ASSERT_TRUE(dense.ok() && other.ok());
    Result<SumOperator<T>> sum = MakeSumOperator<T>(T{1}, *other, T{1}, *dense);
    Result<ProductOperator<T>> product = MakeProductOperator<T>(*other, *dense);
    Result<ShiftOperator<T>> shift = MakeShiftOperator<T>(*dense, T{1});
    const std::vector<index_t> sizes{2};
    const std::vector<const LinearOperator<T>*> blocks{&*dense};
    Result<BlockOperator<T>> block =
        MakeBlockOperator<T>(space, sizes, sizes, blocks);
    ASSERT_TRUE(sum.ok() && product.ok() && shift.ok() && block.ok());
    Array<T, 1> x = Vector<T>({T{1}, T{1}}, space);
    for (const LinearOperator<T>* op :
         {static_cast<const LinearOperator<T>*>(&*sum),
          static_cast<const LinearOperator<T>*>(&*product),
          static_cast<const LinearOperator<T>*>(&*shift),
          static_cast<const LinearOperator<T>*>(&*block)}) {
      EXPECT_EQ(op->Apply(Transpose::kNo, T{1}, x.view(), T{0}, *y).code(),
                ErrorCode::kInvalidArgument);
      EXPECT_EQ(op->Diagonal(*y).code(), ErrorCode::kInvalidArgument);
      EXPECT_EQ(Fetch(memory), (std::vector<T>{T{1}, T{2}, T{3}, T{4}}));
    }
  }
}

TYPED_TEST(CompositeOperatorsTest, NestedComposition) {
  // [[2 A + B, C D], [0, E + 3 I]] with A, B dense 3 x 3, C callback 3 x 2,
  // D sparse 2 x 4, E banded 4 x 4: compositions of compositions.
  using T = TypeParam;
  for (const MemorySpace space : Spaces()) {
    // The same cases in every space.
    Generator g(57);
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
