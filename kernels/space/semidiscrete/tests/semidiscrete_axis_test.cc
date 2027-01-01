// SPDX-License-Identifier: Apache-2.0
// Tests of the GridAxis overloads of AssembleDiffusionOperator() and
// AssembleControlVolumeAverages() (M1 layer end, callers-only migration;
// the UniformMesh overloads and their tests in semidiscrete_test.cc are
// unchanged): on the meshes and coefficients of semidiscrete_test.cc the
// axis overloads give the bits and the work of the UniformMesh overloads,
// for the axis made from the mesh (MakeAxis()) and the uniform axis with
// its ends (MakeUniformAxis()); an axis without cells or not uniform is
// refused before any other check; the other refusals are those of the
// UniformMesh overloads.
#include <gtest/gtest.h>

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/mesh/tensor_grid.h"
#include "imce/kernels/mesh/uniform_mesh.h"
#include "imce/kernels/space/semidiscrete.h"
#include "imce/kernels/space/work.h"

namespace imce {
namespace {

ArrayView<double, 1> ViewOf(std::vector<double>& memory,
                            MemorySpace space = MemorySpace::kHost) {
  const auto size = static_cast<extent_t>(memory.size());
  const View<double> elements(memory.data(), size, space);
  Result<ArrayView<double, 1>> view =
      MakeArrayView(elements, *MakeLayout(*MakeExtents(size), LayoutLeft{}));
  EXPECT_TRUE(view.ok());
  return *view;
}

std::vector<double> Sized(extent_t n, double value = 0.0) {
  return std::vector<double>(static_cast<std::size_t>(n), value);
}

std::vector<std::uint64_t> Bits(const std::vector<double>& v) {
  std::vector<std::uint64_t> bits;
  bits.reserve(v.size());
  for (const double x : v) {
    bits.push_back(std::bit_cast<std::uint64_t>(x));
  }
  return bits;
}

void ExpectSameWork(const SpaceWork& a, const SpaceWork& b) {
  EXPECT_EQ(a.coefficient_evaluations, b.coefficient_evaluations);
  EXPECT_EQ(a.source_evaluations, b.source_evaluations);
  EXPECT_EQ(a.cells_assembled, b.cells_assembled);
  EXPECT_EQ(a.linear_solves, b.linear_solves);
  EXPECT_EQ(a.linear_unknowns, b.linear_unknowns);
  EXPECT_EQ(a.elliptic_solves, b.elliptic_solves);
  EXPECT_EQ(a.failed_elliptic_solves, b.failed_elliptic_solves);
}

TEST(SemidiscreteOnAGridAxis, GivesTheBitsOfTheUniformMeshOverloads) {
  const auto constant = [](double&) { return 3.0; };
  const auto linear = [](double& x) { return 1.0 + x; };
  const auto wavy = [](double& x) { return 2.0 + std::sin(20.0 * x); };
  const auto cubic = [](double& x) {
    return ((((x - 0.3) * x) + 2.0) * x) - 1.0;
  };
  for (const extent_t cells : {2, 3, 8, 64, 1000}) {
    for (const auto& [lower, upper] :
         {std::pair{0.0, 1.0}, std::pair{-0.3, 0.7}}) {
      Result<UniformMesh> mesh = MakeUniformMesh(lower, upper, cells);
      ASSERT_TRUE(mesh.ok());
      Result<GridAxis> from_mesh = MakeAxis(*mesh);
      Result<GridAxis> uniform = MakeUniformAxis(lower, upper, cells);
      ASSERT_TRUE(from_mesh.ok());
      ASSERT_TRUE(uniform.ok());
      for (const GridAxis* axis : {&*from_mesh, &*uniform}) {
        for (int k = 0; k < 3; ++k) {
          std::vector<double> d_old = Sized(cells - 1);
          std::vector<double> o_old = Sized(cells - 2);
          std::vector<double> d_now = Sized(cells - 1, 7.0);
          std::vector<double> o_now = Sized(cells - 2, 7.0);
          SpaceWork w_old;
          SpaceWork w_now;
          Status old_status;
          Status now_status;
          if (k == 0) {
            old_status = AssembleDiffusionOperator(
                *mesh, constant, {}, ViewOf(d_old), ViewOf(o_old), w_old);
            now_status = AssembleDiffusionOperator(
                *axis, constant, {}, ViewOf(d_now), ViewOf(o_now), w_now);
          } else if (k == 1) {
            old_status = AssembleDiffusionOperator(
                *mesh, linear, {}, ViewOf(d_old), ViewOf(o_old), w_old);
            now_status = AssembleDiffusionOperator(
                *axis, linear, {}, ViewOf(d_now), ViewOf(o_now), w_now);
          } else {
            old_status = AssembleDiffusionOperator(
                *mesh, wavy, {}, ViewOf(d_old), ViewOf(o_old), w_old);
            now_status = AssembleDiffusionOperator(
                *axis, wavy, {}, ViewOf(d_now), ViewOf(o_now), w_now);
          }
          ASSERT_TRUE(old_status.ok()) << old_status.message();
          ASSERT_TRUE(now_status.ok()) << now_status.message();
          EXPECT_EQ(Bits(d_now), Bits(d_old)) << cells << " " << k;
          EXPECT_EQ(Bits(o_now), Bits(o_old)) << cells << " " << k;
          ExpectSameWork(w_now, w_old);
        }
        std::vector<double> s_old = Sized(cells - 1);
        std::vector<double> s_now = Sized(cells - 1, 7.0);
        SpaceWork w_old;
        SpaceWork w_now;
        ASSERT_TRUE(AssembleControlVolumeAverages(*mesh, cubic, {},
                                                  ViewOf(s_old), w_old)
                        .ok());
        ASSERT_TRUE(AssembleControlVolumeAverages(*axis, cubic, {},
                                                  ViewOf(s_now), w_now)
                        .ok());
        EXPECT_EQ(Bits(s_now), Bits(s_old)) << cells;
        ExpectSameWork(w_now, w_old);
      }
    }
  }
}

TEST(SemidiscreteOnAGridAxis, RefusesBeforeWork) {
  const auto a = [](double&) { return 1.0; };
  const GridAxis empty;
  const std::vector<double> nodes = {0.0, 0.25, 0.5, 1.0};
  Result<GridAxis> graded = MakeAxis(std::span<const double>(nodes));
  ASSERT_TRUE(graded.ok());
  Result<GridAxis> periodic =
      MakeUniformAxis(0.0, 1.0, 8, MeshBoundary::kPeriodic);
  Result<GridAxis> one = MakeUniformAxis(0.0, 1.0, 1);
  Result<GridAxis> eight = MakeUniformAxis(0.0, 1.0, 8);
  ASSERT_TRUE(periodic.ok());
  ASSERT_TRUE(one.ok());
  ASSERT_TRUE(eight.ok());
  // An axis MakeUniformAxis() accepts and MakeUniformMesh() refuses.
  Result<GridAxis> fine = MakeUniformAxis(1.0 - 0x1p-53, 1.0 + 0x1p-52, 2);
  ASSERT_TRUE(fine.ok()) << fine.status().message();
  ASSERT_FALSE(MakeUniformMesh(1.0 - 0x1p-53, 1.0 + 0x1p-52, 2).ok());
  // The vectors have the wrong sizes, so the axis checks come first.
  std::vector<double> d = Sized(5, 7.0);
  std::vector<double> o = Sized(5, 7.0);
  std::vector<double> d7 = Sized(7, 7.0);
  std::vector<double> o6 = Sized(6, 7.0);
  // Nonzero counters: a refusal leaves all seven as they were.
  SpaceWork work;
  work.coefficient_evaluations = 1;
  work.source_evaluations = 2;
  work.cells_assembled = 3;
  work.linear_solves = 4;
  work.linear_unknowns = 5;
  work.elliptic_solves = 6;
  work.failed_elliptic_solves = 7;
  const SpaceWork before = work;
  // After each call: the status, and every vector and counter unchanged.
  const auto unchanged = [&](std::string_view call) {
    SCOPED_TRACE(call);
    for (const std::vector<double>* v : {&d, &o, &d7, &o6}) {
      for (const double x : *v) {
        EXPECT_EQ(x, 7.0);
      }
    }
    ExpectSameWork(work, before);
  };
  const auto expect = [&](const Status& status, ErrorCode code,
                          std::string_view message) {
    EXPECT_EQ(status.code(), code) << message;
    EXPECT_EQ(status.message(), message);
    unchanged(message);
  };
  expect(AssembleDiffusionOperator(empty, a, {}, ViewOf(d), ViewOf(o), work),
         ErrorCode::kInvalidArgument, "the axis has no cells");
  expect(AssembleControlVolumeAverages(empty, a, {}, ViewOf(d), work),
         ErrorCode::kInvalidArgument, "the axis has no cells");
  expect(AssembleDiffusionOperator(*graded, a, {}, ViewOf(d), ViewOf(o), work),
         ErrorCode::kInvalidArgument, "the axis is not uniform");
  expect(AssembleControlVolumeAverages(*graded, a, {}, ViewOf(d), work),
         ErrorCode::kInvalidArgument, "the axis is not uniform");
  const char* const narrow =
      "the cells are narrower than the spacing of doubles";
  expect(AssembleDiffusionOperator(*fine, a, {}, ViewOf(d), ViewOf(o), work),
         ErrorCode::kInvalidArgument, narrow);
  expect(AssembleControlVolumeAverages(*fine, a, {}, ViewOf(d), work),
         ErrorCode::kInvalidArgument, narrow);
  // The refusals of the UniformMesh overloads.
  const char* const mesh_message =
      "the semidiscrete scheme needs a bounded mesh of at least 2 cells";
  expect(
      AssembleDiffusionOperator(*periodic, a, {}, ViewOf(d), ViewOf(o), work),
      ErrorCode::kInvalidArgument, mesh_message);
  expect(AssembleControlVolumeAverages(*one, a, {}, ViewOf(d), work),
         ErrorCode::kInvalidArgument, mesh_message);
  EXPECT_EQ(AssembleDiffusionOperator(*eight, a, {}, ViewOf(d), ViewOf(o), work)
                .code(),
            ErrorCode::kShape);
  unchanged("kShape");
  EXPECT_EQ(
      AssembleDiffusionOperator(*eight, a, {}, ViewOf(d7, MemorySpace::kDevice),
                                ViewOf(o6), work)
          .code(),
      ErrorCode::kMemoryAccess);
  unchanged("kMemoryAccess");
}

}  // namespace
}  // namespace imce
