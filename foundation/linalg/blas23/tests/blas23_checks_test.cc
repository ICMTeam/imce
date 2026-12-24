// SPDX-License-Identifier: Apache-2.0
// The argument checks of blas2.h and blas3.h (CTX-F-BLAS23) and the
// provider selection of blas_options.h. The refusals precede any work, so
// they are shown on host memory whose views are labelled with a space (as
// in the tests of foundation.linalg): each refused call must return its
// code and leave every operand's memory as it was.
#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <functional>
#include <limits>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "blas23_test_support.h"
#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/array/scalars/complex.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas2.h"
#include "imce/foundation/linalg/blas23_internal.h"
#include "imce/foundation/linalg/blas3.h"
#include "imce/foundation/linalg/blas_options.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/runtime/parallel.h"

namespace {

using imce::ArrayView;
using imce::BlasProvider;
using imce::Complex;
using imce::Diagonal;
using imce::ErrorCode;
using imce::extent_t;
using imce::index_t;
using imce::Launched;
using imce::MemorySpace;
using imce::Side;
using imce::stride_t;
using imce::Transpose;
using imce::Triangle;
using imce::internal_blas23_test::kCublasBuild;

using C = Complex<float>;

constexpr Transpose kN = Transpose::kNo;
constexpr Transpose kT = Transpose::kTranspose;
constexpr Transpose kC = Transpose::kConjugateTranspose;
constexpr Triangle kU = Triangle::kUpper;
constexpr Diagonal kD = Diagonal::kNonUnit;
constexpr Side kL = Side::kLeft;

// Host memory of distinct values, viewed with any layout and space label.
template <class T>
class Memory {
 public:
  explicit Memory(std::size_t size) : values_(size) {
    for (std::size_t k = 0; k < size; ++k) {
      values_[k] = T(static_cast<float>(k + 1));
    }
  }

  template <imce::rank_t Rank>
  ArrayView<T, Rank> View(const imce::Extents<Rank>& extents,
                          const std::array<stride_t, Rank>& strides,
                          MemorySpace space, std::size_t offset = 0) {
    const imce::View<T> memory(values_.data() + offset,
                               static_cast<index_t>(values_.size() - offset),
                               space);
    const imce::Result<imce::Layout<Rank>> layout =
        imce::MakeLayout(extents, imce::LayoutStride<Rank>{strides});
    EXPECT_TRUE(layout.ok()) << layout.status().message();
    const imce::Result<ArrayView<T, Rank>> view =
        imce::MakeArrayView(memory, *layout);
    EXPECT_TRUE(view.ok()) << view.status().message();
    return *view;
  }

  [[nodiscard]] const std::vector<T>& values() const { return values_; }
  [[nodiscard]] std::vector<T> Snapshot() const { return values_; }

 private:
  std::vector<T> values_;
};

// Operands of order 3 for every routine, in one space: A, B and C are
// 3 x 3 matrices stored by columns (leading dimension 4), x and y vectors
// of 3, ap a packed triangle of 6 elements; separate memories, so that no
// operand overlaps another.
template <class T>
struct Operands {
  Memory<T> ma{12};
  Memory<T> mb{12};
  Memory<T> mc{12};
  Memory<T> mx{3};
  Memory<T> my{3};
  Memory<T> mp{6};
  ArrayView<T, 2> a;
  ArrayView<T, 2> b;
  ArrayView<T, 2> c;
  ArrayView<T, 1> x;
  ArrayView<T, 1> y;
  ArrayView<T, 1> ap;

  explicit Operands(MemorySpace space)
      : a(ma.template View<2>(*imce::MakeExtents(3, 3), {1, 4}, space)),
        b(mb.template View<2>(*imce::MakeExtents(3, 3), {1, 4}, space)),
        c(mc.template View<2>(*imce::MakeExtents(3, 3), {1, 4}, space)),
        x(mx.template View<1>(*imce::MakeExtents(3), {1}, space)),
        y(my.template View<1>(*imce::MakeExtents(3), {1}, space)),
        ap(mp.template View<1>(*imce::MakeExtents(6), {1}, space)) {}

  [[nodiscard]] std::vector<std::vector<T>> Snapshot() const {
    return {ma.values(), mb.values(), mc.values(),
            mx.values(), my.values(), mp.values()};
  }
};

using Call = std::pair<std::string, std::function<Launched()>>;

// Every routine, on the operands of `r` (real, double) and `z` (complex,
// Complex<float>), with arguments that agree.
std::vector<Call> EveryRoutine(Operands<double>& r, Operands<C>& z) {
  static constexpr C kOne(1.0F);  // outlives the calls
  return {
      {"Gemv", [&] { return imce::Gemv(kN, 1.0, r.a, r.x, 1.0, r.y); }},
      {"Gbmv",
       [&] { return imce::Gbmv(kN, 3, 1, 1, 1.0, r.a, r.x, 1.0, r.y); }},
      {"Hemv", [&] { return imce::Hemv(kU, kOne, z.a, z.x, kOne, z.y); }},
      {"Hbmv", [&] { return imce::Hbmv(kU, 2, kOne, z.a, z.x, kOne, z.y); }},
      {"Hpmv", [&] { return imce::Hpmv(kU, kOne, z.ap, z.x, kOne, z.y); }},
      {"Symv", [&] { return imce::Symv(kU, 1.0, r.a, r.x, 1.0, r.y); }},
      {"Sbmv", [&] { return imce::Sbmv(kU, 2, 1.0, r.a, r.x, 1.0, r.y); }},
      {"Spmv", [&] { return imce::Spmv(kU, 1.0, r.ap, r.x, 1.0, r.y); }},
      {"Trmv", [&] { return imce::Trmv(kU, kN, kD, r.a, r.x); }},
      {"Tbmv", [&] { return imce::Tbmv(kU, kN, kD, 2, r.a, r.x); }},
      {"Tpmv", [&] { return imce::Tpmv(kU, kN, kD, r.ap, r.x); }},
      {"Trsv", [&] { return imce::Trsv(kU, kN, kD, z.a, z.x); }},
      {"Tbsv", [&] { return imce::Tbsv(kU, kN, kD, 2, z.a, z.x); }},
      {"Tpsv", [&] { return imce::Tpsv(kU, kN, kD, z.ap, z.x); }},
      {"Ger", [&] { return imce::Ger(1.0, r.x, r.y, r.a); }},
      {"Geru", [&] { return imce::Geru(kOne, z.x, z.y, z.a); }},
      {"Gerc", [&] { return imce::Gerc(kOne, z.x, z.y, z.a); }},
      {"Her", [&] { return imce::Her(kU, 1.0F, z.x, z.a); }},
      {"Hpr", [&] { return imce::Hpr(kU, 1.0F, z.x, z.ap); }},
      {"Her2", [&] { return imce::Her2(kU, kOne, z.x, z.y, z.a); }},
      {"Hpr2", [&] { return imce::Hpr2(kU, kOne, z.x, z.y, z.ap); }},
      {"Syr", [&] { return imce::Syr(kU, 1.0, r.x, r.a); }},
      {"Spr", [&] { return imce::Spr(kU, 1.0, r.x, r.ap); }},
      {"Syr2", [&] { return imce::Syr2(kU, 1.0, r.x, r.y, r.a); }},
      {"Spr2", [&] { return imce::Spr2(kU, 1.0, r.x, r.y, r.ap); }},
      {"Gemm", [&] { return imce::Gemm(kN, kN, 1.0, r.a, r.b, 1.0, r.c); }},
      {"Symm", [&] { return imce::Symm(kL, kU, kOne, z.a, z.b, kOne, z.c); }},
      {"Hemm", [&] { return imce::Hemm(kL, kU, kOne, z.a, z.b, kOne, z.c); }},
      {"Syrk", [&] { return imce::Syrk(kU, kN, 1.0, r.a, 1.0, r.c); }},
      {"Herk", [&] { return imce::Herk(kU, kN, 1.0F, z.a, 1.0F, z.c); }},
      {"Syr2k", [&] { return imce::Syr2k(kU, kT, 1.0, r.a, r.b, 1.0, r.c); }},
      {"Her2k", [&] { return imce::Her2k(kU, kC, kOne, z.a, z.b, 1.0F, z.c); }},
      {"Trmm", [&] { return imce::Trmm(kL, kU, kN, kD, 1.0, r.a, r.b); }},
      {"Trsm", [&] { return imce::Trsm(kL, kU, kN, kD, kOne, z.a, z.b); }},
  };
}

// Expects `call` refused with `code` and every operand unchanged.
template <class... Ops>
void ExpectRefused(const std::string& name, ErrorCode code,
                   const std::function<Launched()>& call, const Ops&... ops) {
  const auto before = std::make_tuple(ops.Snapshot()...);
  const Launched launched = call();
  EXPECT_EQ(launched.code(), code)
      << name << ": " << launched.status().message();
  EXPECT_TRUE(before == std::make_tuple(ops.Snapshot()...))
      << name << " wrote an operand";
}

#if !IMCE_LINALG_REQUIRE_DEVICE
// Without a device, an operand labelled device memory is refused before it
// is read. (A device build would dereference this host memory on the
// device, so the test exists only in the host build.)
TEST(Spaces, DeviceOperandsAreRefusedWithoutTheDevice) {
  Operands<double> r(MemorySpace::kDevice);
  Operands<C> z(MemorySpace::kDevice);
  for (const Call& call : EveryRoutine(r, z)) {
    ExpectRefused(call.first, ErrorCode::kUnavailable, call.second, r, z);
  }
}
#endif

TEST(Spaces, OperandsInTwoSpacesAreRefused) {
  // The written operand in one space and the others in the other, both
  // ways round.
  for (const MemorySpace output : {MemorySpace::kHost, MemorySpace::kDevice}) {
    const MemorySpace input = output == MemorySpace::kHost
                                  ? MemorySpace::kDevice
                                  : MemorySpace::kHost;
    Operands<double> ro(output);
    Operands<C> zo(output);
    Operands<double> ri(input);
    Operands<C> zi(input);
    const C one(1.0F);
    const std::vector<Call> calls{
        {"Gemv", [&] { return imce::Gemv(kN, 1.0, ri.a, ri.x, 1.0, ro.y); }},
        {"Hpmv", [&] { return imce::Hpmv(kU, one, zi.ap, zi.x, one, zo.y); }},
        {"Sbmv", [&] { return imce::Sbmv(kU, 2, 1.0, ri.a, ri.x, 1.0, ro.y); }},
        {"Tbsv", [&] { return imce::Tbsv(kU, kN, kD, 2, zi.a, zo.x); }},
        {"Tpmv", [&] { return imce::Tpmv(kU, kN, kD, ri.ap, ro.x); }},
        {"Gerc", [&] { return imce::Gerc(one, zi.x, zi.y, zo.a); }},
        {"Her2", [&] { return imce::Her2(kU, one, zi.x, zi.y, zo.a); }},
        {"Spr", [&] { return imce::Spr(kU, 1.0, ri.x, ro.ap); }},
        {"Gemm",
         [&] { return imce::Gemm(kN, kN, 1.0, ri.a, ri.b, 1.0, ro.c); }},
        {"Hemm",
         [&] { return imce::Hemm(kL, kU, one, zi.a, zi.b, one, zo.c); }},
        {"Herk", [&] { return imce::Herk(kU, kN, 1.0F, zi.a, 1.0F, zo.c); }},
        {"Syr2k",
         [&] { return imce::Syr2k(kU, kN, 1.0, ri.a, ri.b, 1.0, ro.c); }},
        {"Trsm", [&] { return imce::Trsm(kL, kU, kN, kD, one, zi.a, zo.b); }},
    };
    for (const Call& call : calls) {
      ExpectRefused(call.first, ErrorCode::kMemoryAccess, call.second, ro, zo,
                    ri, zi);
    }
  }
}

TEST(Options, ValuesOutsideTheEnumeratorsAreRefused) {
  Operands<double> r(MemorySpace::kHost);
  Operands<C> z(MemorySpace::kHost);
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  const auto bad_t = static_cast<Transpose>(7);
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  const auto bad_u = static_cast<Triangle>(7);
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  const auto bad_d = static_cast<Diagonal>(7);
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  const auto bad_s = static_cast<Side>(7);
  const C one(1.0F);
  const std::vector<Call> calls{
      {"Gemv", [&] { return imce::Gemv(bad_t, 1.0, r.a, r.x, 1.0, r.y); }},
      {"Gbmv",
       [&] { return imce::Gbmv(bad_t, 3, 1, 1, 1.0, r.a, r.x, 1.0, r.y); }},
      {"Hemv", [&] { return imce::Hemv(bad_u, one, z.a, z.x, one, z.y); }},
      {"Spmv", [&] { return imce::Spmv(bad_u, 1.0, r.ap, r.x, 1.0, r.y); }},
      {"Trmv triangle", [&] { return imce::Trmv(bad_u, kN, kD, r.a, r.x); }},
      {"Tbsv trans", [&] { return imce::Tbsv(kU, bad_t, kD, 1, z.a, z.x); }},
      {"Tpmv diagonal", [&] { return imce::Tpmv(kU, kN, bad_d, r.ap, r.x); }},
      {"Hpr", [&] { return imce::Hpr(bad_u, 1.0F, z.x, z.ap); }},
      {"Syr2", [&] { return imce::Syr2(bad_u, 1.0, r.x, r.y, r.a); }},
      {"Gemm a",
       [&] { return imce::Gemm(bad_t, kN, 1.0, r.a, r.b, 1.0, r.c); }},
      {"Gemm b",
       [&] { return imce::Gemm(kN, bad_t, 1.0, r.a, r.b, 1.0, r.c); }},
      {"Symm side",
       [&] { return imce::Symm(bad_s, kU, 1.0, r.a, r.b, 1.0, r.c); }},
      {"Hemm triangle",
       [&] { return imce::Hemm(kL, bad_u, one, z.a, z.b, one, z.c); }},
      {"Syrk", [&] { return imce::Syrk(kU, bad_t, 1.0, r.a, 1.0, r.c); }},
      {"Herk with T", [&] { return imce::Herk(kU, kT, 1.0F, z.a, 1.0F, z.c); }},
      {"Her2k with T",
       [&] { return imce::Her2k(kU, kT, one, z.a, z.b, 1.0F, z.c); }},
      {"complex Syrk with C",
       [&] { return imce::Syrk(kU, kC, one, z.a, one, z.c); }},
      {"complex Syr2k with C",
       [&] { return imce::Syr2k(kU, kC, one, z.a, z.b, one, z.c); }},
      {"Trmm side",
       [&] { return imce::Trmm(bad_s, kU, kN, kD, 1.0, r.a, r.b); }},
      {"Trsm diagonal",
       [&] { return imce::Trsm(kL, kU, kN, bad_d, one, z.a, z.b); }},
  };
  for (const Call& call : calls) {
    ExpectRefused(call.first, ErrorCode::kInvalidArgument, call.second, r, z);
  }
}

TEST(Options, NegativeCountsAreRefused) {
  Operands<double> r(MemorySpace::kHost);
  Operands<C> z(MemorySpace::kHost);
  const C one(1.0F);
  const std::vector<Call> calls{
      {"Gbmv m",
       [&] { return imce::Gbmv(kN, -1, 1, 1, 1.0, r.a, r.x, 1.0, r.y); }},
      {"Gbmv kl",
       [&] { return imce::Gbmv(kN, 3, -1, 1, 1.0, r.a, r.x, 1.0, r.y); }},
      {"Gbmv ku",
       [&] { return imce::Gbmv(kN, 3, 1, -1, 1.0, r.a, r.x, 1.0, r.y); }},
      {"Hbmv", [&] { return imce::Hbmv(kU, -1, one, z.a, z.x, one, z.y); }},
      {"Tbmv", [&] { return imce::Tbmv(kU, kN, kD, -1, r.a, r.x); }},
  };
  for (const Call& call : calls) {
    ExpectRefused(call.first, ErrorCode::kInvalidArgument, call.second, r, z);
  }
}

TEST(Layouts, MatricesNotStoredByColumnsAreRefused) {
  Operands<double> r(MemorySpace::kHost);
  Operands<C> z(MemorySpace::kHost);
  // The same memory viewed by rows (strides {4, 1}), as A and as the
  // written matrix.
  Memory<double> rows_r(12);
  Memory<C> rows_z(12);
  const auto ar =
      rows_r.View<2>(*imce::MakeExtents(3, 3), {4, 1}, MemorySpace::kHost);
  const auto az =
      rows_z.View<2>(*imce::MakeExtents(3, 3), {4, 1}, MemorySpace::kHost);
  const C one(1.0F);
  const std::vector<Call> calls{
      {"Gemv A", [&] { return imce::Gemv(kN, 1.0, ar, r.x, 1.0, r.y); }},
      {"Hbmv A", [&] { return imce::Hbmv(kU, 1, one, az, z.x, one, z.y); }},
      {"Trsv A", [&] { return imce::Trsv(kU, kN, kD, ar, r.x); }},
      {"Ger A", [&] { return imce::Ger(1.0, r.x, r.y, ar); }},
      {"Her A", [&] { return imce::Her(kU, 1.0F, z.x, az); }},
      {"Gemm A", [&] { return imce::Gemm(kN, kN, 1.0, ar, r.b, 1.0, r.c); }},
      {"Gemm C", [&] { return imce::Gemm(kN, kN, 1.0, r.a, r.b, 1.0, ar); }},
      {"Hemm B", [&] { return imce::Hemm(kL, kU, one, z.a, az, one, z.c); }},
      {"Herk C", [&] { return imce::Herk(kU, kN, 1.0F, z.a, 1.0F, az); }},
      {"Syr2k B", [&] { return imce::Syr2k(kU, kN, 1.0, r.a, ar, 1.0, r.c); }},
      {"Trmm B", [&] { return imce::Trmm(kL, kU, kN, kD, 1.0, r.a, ar); }},
  };
  for (const Call& call : calls) {
    ExpectRefused(call.first, ErrorCode::kInvalidArgument, call.second, r, z,
                  rows_r, rows_z);
  }
  // A packed triangle must be contiguous.
  Memory<double> sparse(12);
  const auto ap2 =
      sparse.View<1>(*imce::MakeExtents(6), {2}, MemorySpace::kHost);
  ExpectRefused(
      "Spmv strided AP", ErrorCode::kInvalidArgument,
      [&] { return imce::Spmv(kU, 1.0, ap2, r.x, 1.0, r.y); }, r, sparse);
  ExpectRefused(
      "Spr strided AP", ErrorCode::kInvalidArgument,
      [&] { return imce::Spr(kU, 1.0, r.x, ap2); }, r, sparse);
}

TEST(Shapes, ExtentsThatDoNotAgreeAreRefused) {
  Operands<double> r(MemorySpace::kHost);
  Operands<C> z(MemorySpace::kHost);
  Memory<double> wide_r(12);
  Memory<C> wide_z(12);
  // 2 x 4 and 4 x 2 matrices and a vector of 2 elements.
  const auto w =
      wide_r.View<2>(*imce::MakeExtents(2, 4), {1, 2}, MemorySpace::kHost);
  const auto wz =
      wide_z.View<2>(*imce::MakeExtents(4, 2), {1, 4}, MemorySpace::kHost);
  // A 2 x 3 matrix: as B of Gemm with a 3 x 3 A, only the inner
  // dimension disagrees.
  const auto w23 =
      wide_r.View<2>(*imce::MakeExtents(2, 3), {1, 2}, MemorySpace::kHost);
  Memory<double> short_r(2);
  Memory<C> short_z(2);
  const auto s =
      short_r.View<1>(*imce::MakeExtents(2), {1}, MemorySpace::kHost);
  const auto sz =
      short_z.View<1>(*imce::MakeExtents(2), {1}, MemorySpace::kHost);
  const C one(1.0F);
  const std::vector<Call> calls{
      {"Gemv x", [&] { return imce::Gemv(kN, 1.0, r.a, s, 1.0, r.y); }},
      {"Gemv y", [&] { return imce::Gemv(kT, 1.0, w, s, 1.0, r.y); }},
      {"Gbmv rows",
       [&] { return imce::Gbmv(kN, 3, 2, 1, 1.0, r.a, r.x, 1.0, r.y); }},
      {"Hemv A", [&] { return imce::Hemv(kU, one, wz, z.x, one, z.y); }},
      {"Hemv y", [&] { return imce::Hemv(kU, one, z.a, z.x, one, sz); }},
      {"Sbmv rows", [&] { return imce::Sbmv(kU, 3, 1.0, r.a, r.x, 1.0, r.y); }},
      {"Hpmv AP", [&] { return imce::Hpmv(kU, one, sz, z.x, one, z.y); }},
      {"Trmv A", [&] { return imce::Trmv(kU, kN, kD, w, r.x); }},
      {"Tbsv rows", [&] { return imce::Tbsv(kU, kN, kD, 3, z.a, z.x); }},
      {"Tpsv AP", [&] { return imce::Tpsv(kU, kN, kD, sz, z.x); }},
      {"Ger x", [&] { return imce::Ger(1.0, s, r.y, r.a); }},
      {"Geru y", [&] { return imce::Geru(one, z.x, sz, z.a); }},
      {"Her A", [&] { return imce::Her(kU, 1.0F, z.x, wz); }},
      {"Her2 y", [&] { return imce::Her2(kU, one, z.x, sz, z.a); }},
      {"Spr AP", [&] { return imce::Spr(kU, 1.0, r.x, s); }},
      {"Gemm k", [&] { return imce::Gemm(kN, kN, 1.0, r.a, w23, 1.0, r.c); }},
      {"Gemm C", [&] { return imce::Gemm(kN, kN, 1.0, r.a, r.b, 1.0, w); }},
      {"Symm A",
       [&] { return imce::Symm(Side::kRight, kU, one, wz, z.b, one, z.c); }},
      {"Hemm B", [&] { return imce::Hemm(kL, kU, one, z.a, wz, one, z.c); }},
      {"Syrk C", [&] { return imce::Syrk(kU, kN, 1.0, r.a, 1.0, w); }},
      {"Herk A", [&] { return imce::Herk(kU, kC, 1.0F, wz, 1.0F, z.c); }},
      {"Syr2k B", [&] { return imce::Syr2k(kU, kN, 1.0, r.a, w, 1.0, r.c); }},
      {"Her2k B", [&] { return imce::Her2k(kU, kN, one, z.a, wz, 1.0F, z.c); }},
      {"Trmm A", [&] { return imce::Trmm(kL, kU, kN, kD, 1.0, w, r.b); }},
      {"Trsm A",
       [&] { return imce::Trsm(Side::kRight, kU, kN, kD, one, wz, z.b); }},
  };
  for (const Call& call : calls) {
    ExpectRefused(call.first, ErrorCode::kShape, call.second, r, z, wide_r,
                  wide_z, short_r, short_z);
  }
}

// Empty matrices as CreateArray() lays them out (a 0 x 3 matrix has the
// strides (1, 0)) are accepted on every path: xGEMV takes its early return
// and xGEMM with k = 0 scales C.
TEST(Shapes, EmptyMatricesOfTheDefaultLayoutAreAccepted) {
  using imce::internal_blas23_test::Path;
  using imce::internal_blas23_test::Paths;
  using imce::internal_blas23_test::Place;
  using imce::internal_blas23_test::Select;
  using imce::internal_blas23_test::Stored;
  // Restores the selection found at the start, also on an early return.
  struct Restore {
    BlasProvider saved = imce::SelectedBlasProvider();
    Restore() = default;
    Restore(const Restore&) = delete;
    Restore& operator=(const Restore&) = delete;
    Restore(Restore&&) = delete;
    Restore& operator=(Restore&&) = delete;
    ~Restore() { static_cast<void>(imce::SelectBlasProvider(saved)); }
  } const restore;
  for (const Path& path : Paths()) {
    SCOPED_TRACE(path.Name());
    imce::Result<imce::Array<double, 2>> wide =
        imce::CreateArray<double>(path.space, *imce::MakeExtents(0, 3));
    imce::Result<imce::Array<double, 2>> tall =
        imce::CreateArray<double>(path.space, *imce::MakeExtents(3, 0));
    ASSERT_TRUE(wide.ok() && tall.ok());
    const auto x = Place<double, 1>(path.space, {1.0, 2.0, 3.0},
                                    *imce::MakeExtents(3), {1});
    const auto empty =
        Place<double, 1>(path.space, {5.0}, *imce::MakeExtents(0), {1});
    const auto y = Place<double, 1>(path.space, {4.0, 5.0, 6.0},
                                    *imce::MakeExtents(3), {1});
    Select(path);
    EXPECT_TRUE(
        imce::Gemv(kN, 1.0, wide->view(), x.view, 2.0, empty.view).ok());
    EXPECT_TRUE(
        imce::Gemv(kT, 1.0, wide->view(), empty.view, 2.0, y.view).ok());
    EXPECT_EQ(Stored(y), (std::vector<double>{4.0, 5.0, 6.0}));
    const auto c = Place<double, 2>(path.space, {1.0, 2.0, 3.0, 4.0, 5.0, 6.0},
                                    *imce::MakeExtents(3, 2), {1, 3});
    imce::Result<imce::Array<double, 2>> inner =
        imce::CreateArray<double>(path.space, *imce::MakeExtents(0, 2));
    ASSERT_TRUE(inner.ok());
    EXPECT_TRUE(
        imce::Gemm(kN, kN, 1.0, tall->view(), inner->view(), 2.0, c.view).ok());
    EXPECT_EQ(Stored(c), (std::vector<double>{2.0, 4.0, 6.0, 8.0, 10.0, 12.0}));
  }
}

TEST(Shapes, BandCountsBeyondTheStorageAreRefusedWithoutOverflow) {
  Operands<double> r(MemorySpace::kHost);
  Operands<C> z(MemorySpace::kHost);
  constexpr index_t kHuge = std::numeric_limits<index_t>::max();
  const C one(1.0F);
  const std::vector<Call> calls{
      {"Gbmv kl",
       [&] { return imce::Gbmv(kN, 3, kHuge, 1, 1.0, r.a, r.x, 1.0, r.y); }},
      {"Gbmv ku",
       [&] { return imce::Gbmv(kN, 3, 1, kHuge, 1.0, r.a, r.x, 1.0, r.y); }},
      {"Hbmv", [&] { return imce::Hbmv(kU, kHuge, one, z.a, z.x, one, z.y); }},
      {"Sbmv", [&] { return imce::Sbmv(kU, kHuge, 1.0, r.a, r.x, 1.0, r.y); }},
      {"Tbmv", [&] { return imce::Tbmv(kU, kN, kD, kHuge, r.a, r.x); }},
      {"Tbsv", [&] { return imce::Tbsv(kU, kN, kD, kHuge, z.a, z.x); }},
  };
  for (const Call& call : calls) {
    ExpectRefused(call.first, ErrorCode::kShape, call.second, r, z);
  }
}

TEST(Shapes, PackedSizesAreComparedWithoutOverflow) {
  using imce::internal_blas::PackedSizeIs;
  EXPECT_TRUE(PackedSizeIs(0, 0));
  EXPECT_TRUE(PackedSizeIs(1, 1));
  EXPECT_TRUE(PackedSizeIs(4, 10));
  EXPECT_TRUE(PackedSizeIs(5, 15));
  EXPECT_FALSE(PackedSizeIs(5, 14));
  EXPECT_FALSE(PackedSizeIs(0, 1));
  // n (n + 1) overflows for n = 3037000500, n (n + 1) / 2 does not.
  EXPECT_TRUE(
      PackedSizeIs(3037000500, index_t{1518500250} * index_t{3037000501}));
  EXPECT_FALSE(PackedSizeIs(3037000500, 1));
  // n (n + 1) / 2 overflows: no size matches.
  constexpr index_t kHuge = std::numeric_limits<index_t>::max();
  EXPECT_FALSE(PackedSizeIs(kHuge, kHuge));
  EXPECT_FALSE(PackedSizeIs(kHuge - 1, kHuge));
  EXPECT_FALSE(PackedSizeIs(4294967296, 0));
}

TEST(Overlaps, AWrittenOperandSharingMemoryIsRefused) {
  Operands<double> r(MemorySpace::kHost);
  Operands<C> z(MemorySpace::kHost);
  // Views into the memory of A: its second column as a vector, and the
  // matrix shifted by one element.
  const auto column =
      r.ma.View<1>(*imce::MakeExtents(3), {1}, MemorySpace::kHost, 4);
  const auto zcolumn =
      z.ma.View<1>(*imce::MakeExtents(3), {1}, MemorySpace::kHost, 4);
  const auto shifted =
      r.ma.View<2>(*imce::MakeExtents(3, 3), {1, 3}, MemorySpace::kHost, 1);
  const auto zshifted =
      z.ma.View<2>(*imce::MakeExtents(3, 3), {1, 3}, MemorySpace::kHost, 1);
  const C one(1.0F);
  const std::vector<Call> calls{
      {"Gemv y in A",
       [&] { return imce::Gemv(kN, 1.0, r.a, r.x, 1.0, column); }},
      {"Gemv y is x", [&] { return imce::Gemv(kN, 1.0, r.a, r.y, 1.0, r.y); }},
      {"Hpmv y is x", [&] { return imce::Hpmv(kU, one, z.ap, z.y, one, z.y); }},
      {"Trmv x in A", [&] { return imce::Trmv(kU, kN, kD, r.a, column); }},
      {"Tbsv x in A", [&] { return imce::Tbsv(kU, kN, kD, 1, z.a, zcolumn); }},
      {"Ger A holds x", [&] { return imce::Ger(1.0, column, r.y, r.a); }},
      {"Her2 A holds y",
       [&] { return imce::Her2(kU, one, z.x, zcolumn, z.a); }},
      {"Gemm C on A",
       [&] { return imce::Gemm(kN, kN, 1.0, r.a, r.b, 1.0, shifted); }},
      {"Hemm C is B",
       [&] { return imce::Hemm(kL, kU, one, z.a, z.b, one, z.b); }},
      {"Herk C on A",
       [&] { return imce::Herk(kU, kN, 1.0F, z.a, 1.0F, zshifted); }},
      {"Syr2k C on B",
       [&] { return imce::Syr2k(kU, kN, 1.0, r.b, r.a, 1.0, shifted); }},
      {"Trmm B on A",
       [&] { return imce::Trmm(kL, kU, kN, kD, 1.0, r.a, shifted); }},
      {"Trsm B is A",
       [&] { return imce::Trsm(kL, kU, kN, kD, one, z.a, z.a); }},
  };
  for (const Call& call : calls) {
    ExpectRefused(call.first, ErrorCode::kInvalidArgument, call.second, r, z);
  }
  // A packed triangle of order 1 that is y.
  const auto packed_on_y =
      r.my.View<1>(*imce::MakeExtents(1), {1}, MemorySpace::kHost, 1);
  Memory<double> one_element(1);
  const auto x1 =
      one_element.View<1>(*imce::MakeExtents(1), {1}, MemorySpace::kHost);
  const auto y1 =
      r.my.View<1>(*imce::MakeExtents(1), {1}, MemorySpace::kHost, 1);
  ExpectRefused(
      "Spr2 AP is y", ErrorCode::kInvalidArgument,
      [&] { return imce::Spr2(kU, 1.0, x1, y1, packed_on_y); }, r, one_element);
}

TEST(Providers, TheSelectionFollowsTheBuild) {
  EXPECT_TRUE(imce::BlasProviderBuilt(BlasProvider::kImce));
  EXPECT_EQ(imce::BlasProviderBuilt(BlasProvider::kCublas), kCublasBuild);
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  const auto bad = static_cast<BlasProvider>(7);
  EXPECT_FALSE(imce::BlasProviderBuilt(bad));
  // cuBLAS is the default when it is built in.
  EXPECT_EQ(imce::SelectedBlasProvider(),
            kCublasBuild ? BlasProvider::kCublas : BlasProvider::kImce);
  const BlasProvider before = imce::SelectedBlasProvider();
  EXPECT_EQ(imce::SelectBlasProvider(bad).code(), ErrorCode::kInvalidArgument);
  EXPECT_EQ(imce::SelectedBlasProvider(), before);
  if (kCublasBuild) {
    EXPECT_TRUE(imce::SelectBlasProvider(BlasProvider::kImce).ok());
    EXPECT_EQ(imce::SelectedBlasProvider(), BlasProvider::kImce);
    EXPECT_TRUE(imce::SelectBlasProvider(BlasProvider::kCublas).ok());
    EXPECT_EQ(imce::SelectedBlasProvider(), BlasProvider::kCublas);
  } else {
    EXPECT_EQ(imce::SelectBlasProvider(BlasProvider::kCublas).code(),
              ErrorCode::kUnavailable);
    EXPECT_EQ(imce::SelectedBlasProvider(), BlasProvider::kImce);
    EXPECT_TRUE(imce::SelectBlasProvider(BlasProvider::kImce).ok());
  }
}

}  // namespace
