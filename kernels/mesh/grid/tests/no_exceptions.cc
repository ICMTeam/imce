// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions (imce.kernels.mesh.grid.no_exceptions):
// instantiates every public template of kernels.mesh.grid in 1D, 2D and 3D
// and calls every public function; building it is the test.
#include <array>
#include <cstddef>
#include <span>
#include <utility>

#include "imce/foundation/array/array.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels.h"
#include "imce/kernels/mesh/boundary_conditions.h"
#include "imce/kernels/mesh/tensor_grid.h"

namespace imce {
namespace {

double One(const GeometryPoint<1>& /*x*/, double /*t*/,
           const void* /*context*/) noexcept {
  return 1.0;
}

template <std::size_t D>
bool Use() {
  std::array<GridAxis, D> axes;
  for (std::size_t a = 0; a < D; ++a) {
    Result<GridAxis> axis = MakeUniformAxis(0.0, 1.0, 2);
    if (!axis.ok()) {
      return false;
    }
    axes[a] = std::move(*axis);
  }
  Result<TensorGrid<D>> grid = MakeTensorGrid<D>(axes);
  if (!grid.ok()) {
    return false;
  }
  const TensorGrid<D>& g = *grid;
  GridIndex<D> z{};
  GridIndex<D> two{};
  two.fill(2);
  GeometryPoint<D> p{};
  bool ok = g.CellId(z).ok() && g.CellIndex(0).ok() && g.NodeId(z).ok() &&
            g.NodeIndex(0).ok() && g.NodePoint(z).ok() &&
            g.CellCentre(z).ok() && g.CellWidths(z).ok() &&
            g.CellVolume(z).ok() && g.Neighbour(z, 0, GridSide::kLower).ok() &&
            g.Face(0, z).ok() && g.Locate(p).ok() && g.face_count(0) > 0 &&
            g.cell_count() > 0 && g.node_count() > 0;
  ok = ok && Refine<D>(g, two).ok() && ParentCell<D>(z, two).ok() &&
       CellGraph<D>(g).ok() && NodeGraph<D>(g).ok();
  const auto f = [](const GeometryPoint<D>& /*x*/) noexcept { return 0.0; };
  Result<Array<double, 1>> v =
      CreateArray<double>(MemorySpace::kHost, *MakeExtents(g.node_count()));
  ok = ok && v.ok() && SampleNodes<D>(g, f, v->view()).ok();
  ok = ok && !SampleCells<D>(g, f, v->view()).ok() &&
       !SampleCellAverages<D>(g, MidpointRule(), f, v->view()).ok();
  const GridBoundaryPart lower{0, GridSide::kLower};
  ok = ok && OutwardNormal<D>(lower)[0] == -1.0 && Flow<D>(lower, p).ok() &&
       ReflectVelocity<D>(lower, p).ok();
  BoundaryData<D> data;
  std::array<BoundaryAssignment<D>, 2 * D> given{};
  for (std::size_t k = 0; k < 2 * D; ++k) {
    given[k].part = GridBoundaryPart{
        k / 2, k % 2 == 0 ? GridSide::kLower : GridSide::kUpper};
  }
  given[0].condition = *DirichletCondition<D>(data);
  given[1].condition = *NeumannCondition<D>(data);
  if constexpr (D >= 2) {
    given[2].condition = *RobinCondition<D>(1.0, 1.0, data);
    given[3].condition = *InflowCondition<D>(data);
  }
  if constexpr (D >= 3) {
    given[4].condition = OutflowCondition<D>();
    given[5].condition = ReflectingCondition<D>();
  }
  const auto set = MakeBoundaryConditionSet<D>(
      g, std::span<const BoundaryAssignment<D>>(given));
  ok = ok && set.ok() && set->Condition(lower).ok() &&
       set->Condition(*g.Face(0, z)).ok() && set->Value(lower, p, 0.0).ok() &&
       PeriodicCondition<D>().kind() == BoundaryKind::kPeriodic &&
       RobinCondition<D>(1.0, 1.0, data).ok() &&
       InflowCondition<D>(data).ok() &&
       OutflowCondition<D>().kind() == BoundaryKind::kOutflow &&
       ReflectingCondition<D>().kind() == BoundaryKind::kReflecting;
  return ok;
}

[[maybe_unused]] bool GridNoExceptions() {
  BoundaryData<1> d;
  d.function = &One;
  Result<UniformMesh> mesh = MakeUniformMesh(0.0, 1.0, 4);
  const std::array<double, 3> nodes{0.0, 0.5, 1.0};
  return Use<1>() && Use<2>() && Use<3>() && mesh.ok() &&
         MakeTensorGrid(*mesh).ok() && MakeAxis(*mesh).ok() &&
         MakeAxis(std::span<const double>(nodes)).ok() &&
         DirichletCondition<1>(d)->Value({0.0}, 0.0).ok();
}

}  // namespace
}  // namespace imce
