// SPDX-License-Identifier: Apache-2.0
// AssembleDiffusionOperator() and AssembleControlVolumeAverages() of
// kernels.space.semidiscrete against closed forms written here, not taken
// from the code under test: the entries for a constant coefficient
// (c / h^2 and 2 c / h^2) and for a = 1 + x, where the cell conductance is
// 1 / ln((1 + x_{i+1}) / (1 + x_i)); the exact weak diagonal dominance of
// the interior rows (the diagonal the smallest double at least the exact
// sum of the off-diagonal magnitudes); control-volume averages of a cubic,
// which the 4-point rule integrates exactly; the agreement of the operator
// with the conservative scheme of kernels.space (A u = s-bar for the node
// values of SolveElliptic); the work charged; and every refusal, with the
// outputs and the work unchanged.
#include "imce/kernels/space/semidiscrete.h"

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>
#include <vector>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/mesh/uniform_mesh.h"
#include "imce/kernels/space/elliptic.h"
#include "imce/kernels/space/work.h"

namespace imce {
namespace {

// Relative bound of a closed-form entry: a quotient and a sum rounded,
// plus the 4-point Gauss rule's error for 1 / (1 + x) on cells of width
// 1/8 (below 1e-11 relative), with a margin.
constexpr double kEntryTolerance = 1e-10;
// Relative bound of an average of a cubic: exact quadrature, a few
// roundings.
constexpr double kAverageTolerance = 1e-13;
// Relative bound of A u - s-bar for the node values of SolveElliptic():
// the same conductances and loads, eliminated in 64 rows, so only
// rounding remains (measured below 1e-12), with a margin.
constexpr double kEllipticTolerance = 1e-10;

ArrayView<double, 1> ViewOf(std::vector<double>& memory,
                            MemorySpace space = MemorySpace::kHost) {
  const auto size = static_cast<extent_t>(memory.size());
  const View<double> elements(memory.data(), size, space);
  Result<ArrayView<double, 1>> view =
      MakeArrayView(elements, *MakeLayout(*MakeExtents(size), LayoutLeft{}));
  EXPECT_TRUE(view.ok());
  return *view;
}

UniformMesh Mesh(extent_t cells,
                 MeshBoundary boundary = MeshBoundary::kBounded) {
  Result<UniformMesh> mesh = MakeUniformMesh(0.0, 1.0, cells, boundary);
  EXPECT_TRUE(mesh.ok());
  return *mesh;
}

std::vector<double> Sized(extent_t n, double value = 0.0) {
  return std::vector<double>(static_cast<std::size_t>(n), value);
}

bool AllZero(const SpaceWork& w) {
  return w.coefficient_evaluations == 0 && w.source_evaluations == 0 &&
         w.cells_assembled == 0 && w.linear_solves == 0 &&
         w.linear_unknowns == 0 && w.elliptic_solves == 0 &&
         w.failed_elliptic_solves == 0;
}

TEST(SemidiscreteOperator, ConstantCoefficient) {
  constexpr double kC = 3.0;
  for (extent_t cells : {2, 3, 8, 64}) {
    const UniformMesh mesh = Mesh(cells);
    std::vector<double> d = Sized(cells - 1);
    std::vector<double> o = Sized(cells - 2);
    SpaceWork work;
    ASSERT_TRUE(AssembleDiffusionOperator(
                    mesh, [](double&) { return kC; }, EllipticOptions{},
                    ViewOf(d), ViewOf(o), work)
                    .ok());
    const double h = 1.0 / static_cast<double>(cells);
    const double entry = kC / (h * h);
    for (double value : d) {
      EXPECT_NEAR(value, 2.0 * entry, kEntryTolerance * entry);
    }
    for (double value : o) {
      EXPECT_NEAR(value, -entry, kEntryTolerance * entry);
    }
    EXPECT_EQ(work.coefficient_evaluations, 4 * cells);
    EXPECT_EQ(work.cells_assembled, cells);
    EXPECT_EQ(work.source_evaluations, 0);
    EXPECT_EQ(work.linear_solves, 0);
    EXPECT_EQ(work.elliptic_solves, 0);
  }
}

TEST(SemidiscreteOperator, LinearCoefficientAndDominance) {
  constexpr extent_t kCells = 8;
  const UniformMesh mesh = Mesh(kCells);
  std::vector<double> d = Sized(kCells - 1);
  std::vector<double> o = Sized(kCells - 2);
  SpaceWork work;
  ASSERT_TRUE(AssembleDiffusionOperator(
                  mesh, [](double& x) { return 1.0 + x; }, EllipticOptions{},
                  ViewOf(d), ViewOf(o), work)
                  .ok());
  const double h = 1.0 / static_cast<double>(kCells);
  std::vector<double> k(kCells);
  for (std::size_t i = 0; i < k.size(); ++i) {
    const double left = static_cast<double>(i) * h;
    k[i] = 1.0 / std::log((1.0 + left + h) / (1.0 + left));
  }
  for (std::size_t j = 0; j + 1 < k.size(); ++j) {
    const double diagonal = (k[j] + k[j + 1]) / h;
    EXPECT_NEAR(d[j], diagonal, kEntryTolerance * diagonal) << j;
    if (j + 2 < k.size()) {
      EXPECT_NEAR(o[j], -k[j + 1] / h, kEntryTolerance * k[j + 1] / h) << j;
    }
  }
  // Interior rows: the diagonal is the smallest double at least the exact
  // sum of the off-diagonal magnitudes (exact in long double, whose 64-bit
  // significand holds the sum of two doubles of the same binade); boundary
  // rows exceed their one magnitude.
  for (std::size_t j = 1; j + 1 < d.size(); ++j) {
    const long double exact = static_cast<long double>(std::abs(o[j - 1])) +
                              static_cast<long double>(std::abs(o[j]));
    EXPECT_GE(static_cast<long double>(d[j]), exact) << j;
    EXPECT_LT(static_cast<long double>(std::nextafter(
                  d[j], -std::numeric_limits<double>::infinity())),
              exact)
        << j;
  }
  EXPECT_GT(d.front(), std::abs(o.front()));
  EXPECT_GT(d.back(), std::abs(o.back()));
}

TEST(SemidiscreteAverages, CubicIsExact) {
  for (extent_t cells : {2, 5, 16}) {
    const UniformMesh mesh = Mesh(cells);
    std::vector<double> s = Sized(cells - 1);
    SpaceWork work;
    ASSERT_TRUE(AssembleControlVolumeAverages(
                    mesh, [](double& x) { return (x * x * x) - x + 2.0; },
                    EllipticOptions{}, ViewOf(s), work)
                    .ok());
    const double h = 1.0 / static_cast<double>(cells);
    const auto primitive = [](double x) {
      return (x * x * x * x / 4.0) - (x * x / 2.0) + (2.0 * x);
    };
    for (std::size_t j = 0; j < s.size(); ++j) {
      const double left = (static_cast<double>(j) + 0.5) * h;
      const double expected = (primitive(left + h) - primitive(left)) / h;
      EXPECT_NEAR(s[j], expected, kAverageTolerance * std::abs(expected)) << j;
    }
    EXPECT_EQ(work.source_evaluations, 8 * (cells - 1));
    EXPECT_EQ(work.coefficient_evaluations, 0);
    EXPECT_EQ(work.cells_assembled, 0);
  }
}

// A u = s-bar for the interior node values u of SolveElliptic() (zero
// Dirichlet values): the operator is the elliptic balance divided by h.
TEST(SemidiscreteOperator, AgreesWithEllipticScheme) {
  constexpr extent_t kCells = 64;
  const auto a = [](double& x) {
    return 2.0 + std::sin(2.0 * std::numbers::pi * x / 0.3);
  };
  const auto f = [](double& x) { return std::exp(x) + 1.0; };
  const UniformMesh mesh = Mesh(kCells);
  std::vector<double> nodes = Sized(kCells + 1);
  std::vector<double> flux = Sized(kCells);
  std::vector<double> scratch = Sized(kCells + 1);
  SpaceWork work;
  ASSERT_TRUE(SolveElliptic(mesh, a, f, 0.0, 0.0, EllipticOptions{},
                            ViewOf(nodes), ViewOf(flux), ViewOf(scratch), work)
                  .ok());
  std::vector<double> d = Sized(kCells - 1);
  std::vector<double> o = Sized(kCells - 2);
  std::vector<double> s = Sized(kCells - 1);
  ASSERT_TRUE(AssembleDiffusionOperator(mesh, a, EllipticOptions{}, ViewOf(d),
                                        ViewOf(o), work)
                  .ok());
  ASSERT_TRUE(
      AssembleControlVolumeAverages(mesh, f, EllipticOptions{}, ViewOf(s), work)
          .ok());
  for (std::size_t j = 0; j < d.size(); ++j) {
    double au = d[j] * nodes[j + 1];
    if (j > 0) {
      au += o[j - 1] * nodes[j];
    }
    if (j + 1 < d.size()) {
      au += o[j] * nodes[j + 2];
    }
    EXPECT_NEAR(au, s[j], kEllipticTolerance * std::abs(s[j])) << j;
  }
}

TEST(SemidiscreteRefusals, ChecksBeforeWork) {
  const auto a = [](double&) { return 1.0; };
  struct Case {
    extent_t cells;
    MeshBoundary boundary;
    int points;
    extent_t d_size;
    extent_t o_size;
    MemorySpace space;
    ErrorCode code;
  };
  const Case cases[] = {
      {8, MeshBoundary::kPeriodic, 4, 7, 6, MemorySpace::kHost,
       ErrorCode::kInvalidArgument},
      {1, MeshBoundary::kBounded, 4, 0, 0, MemorySpace::kHost,
       ErrorCode::kInvalidArgument},
      {8, MeshBoundary::kBounded, 0, 7, 6, MemorySpace::kHost,
       ErrorCode::kInvalidArgument},
      {8, MeshBoundary::kBounded, 65, 7, 6, MemorySpace::kHost,
       ErrorCode::kInvalidArgument},
      {8, MeshBoundary::kBounded, 4, 8, 6, MemorySpace::kHost,
       ErrorCode::kShape},
      {8, MeshBoundary::kBounded, 4, 7, 7, MemorySpace::kHost,
       ErrorCode::kShape},
      {8, MeshBoundary::kBounded, 4, 7, 6, MemorySpace::kDevice,
       ErrorCode::kMemoryAccess},
  };
  for (const Case& c : cases) {
    const UniformMesh mesh = Mesh(c.cells, c.boundary);
    std::vector<double> d = Sized(c.d_size, 7.0);
    std::vector<double> o = Sized(c.o_size, 7.0);
    SpaceWork work;
    EllipticOptions options;
    options.quadrature_points = c.points;
    const Status status = AssembleDiffusionOperator(
        mesh, a, options, ViewOf(d, c.space), ViewOf(o), work);
    EXPECT_EQ(status.code(), c.code) << c.cells << " " << c.points;
    EXPECT_EQ(d, Sized(c.d_size, 7.0));
    EXPECT_EQ(o, Sized(c.o_size, 7.0));
    EXPECT_TRUE(AllZero(work));
    std::vector<double> s = Sized(c.d_size, 7.0);
    const Status averaged = AssembleControlVolumeAverages(
        mesh, a, options, ViewOf(s, c.space), work);
    if (c.o_size == 7) {  // only the off-diagonal was of the wrong size
      EXPECT_TRUE(averaged.ok());
    } else {
      EXPECT_EQ(averaged.code(), c.code);
      EXPECT_EQ(s, Sized(c.d_size, 7.0));
      EXPECT_TRUE(AllZero(work));
    }
  }
  // An off-diagonal in device memory, and the two vectors sharing memory.
  const UniformMesh mesh = Mesh(8);
  std::vector<double> d = Sized(7, 7.0);
  std::vector<double> o = Sized(6, 7.0);
  SpaceWork work;
  EXPECT_EQ(AssembleDiffusionOperator(mesh, a, EllipticOptions{}, ViewOf(d),
                                      ViewOf(o, MemorySpace::kDevice), work)
                .code(),
            ErrorCode::kMemoryAccess);
  std::vector<double> both = Sized(13, 7.0);
  const View<double> part(both.data() + 6, 7, MemorySpace::kHost);
  const ArrayView<double, 1> d_view =
      *MakeArrayView(part, *MakeLayout(*MakeExtents(7), LayoutLeft{}));
  const View<double> other(both.data(), 6, MemorySpace::kHost);
  const ArrayView<double, 1> o_view =
      *MakeArrayView(other, *MakeLayout(*MakeExtents(6), LayoutLeft{}));
  const View<double> overlapping(both.data() + 5, 6, MemorySpace::kHost);
  const ArrayView<double, 1> o_overlap =
      *MakeArrayView(overlapping, *MakeLayout(*MakeExtents(6), LayoutLeft{}));
  EXPECT_TRUE(AssembleDiffusionOperator(mesh, a, EllipticOptions{}, d_view,
                                        o_view, work)
                  .ok());
  work = SpaceWork{};
  const std::vector<double> before = both;
  EXPECT_EQ(AssembleDiffusionOperator(mesh, a, EllipticOptions{}, d_view,
                                      o_overlap, work)
                .code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(both, before);
  EXPECT_TRUE(AllZero(work));
  EXPECT_EQ(d, Sized(7, 7.0));
  EXPECT_EQ(o, Sized(6, 7.0));
}

TEST(SemidiscreteRefusals, NumericalFailures) {
  const UniformMesh mesh = Mesh(4);
  const double nan = std::numeric_limits<double>::quiet_NaN();
  for (double bad : {0.0, -1.0, nan, std::numeric_limits<double>::infinity()}) {
    std::vector<double> d = Sized(3);
    std::vector<double> o = Sized(2);
    SpaceWork work;
    // The coefficient is bad on the third cell only.
    const auto a = [bad](double& x) { return x > 0.5 && x < 0.75 ? bad : 1.0; };
    EXPECT_EQ(AssembleDiffusionOperator(mesh, a, EllipticOptions{}, ViewOf(d),
                                        ViewOf(o), work)
                  .code(),
              ErrorCode::kNumerical);
    EXPECT_EQ(work.cells_assembled, 3);
    EXPECT_EQ(work.coefficient_evaluations, 12);
  }
  std::vector<double> s = Sized(3);
  SpaceWork work;
  EXPECT_EQ(AssembleControlVolumeAverages(
                mesh, [nan](double& x) { return x > 0.65 ? nan : 1.0; },
                EllipticOptions{}, ViewOf(s), work)
                .code(),
            ErrorCode::kNumerical);
  // Node 3's control volume [0.625, 0.875] is the first to reach x > 0.65.
  EXPECT_EQ(work.source_evaluations, 24);
}

}  // namespace
}  // namespace imce
