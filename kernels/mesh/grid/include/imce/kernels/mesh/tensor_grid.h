// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Tensor-product grids in one to three dimensions: axes, numbering,
 *   node and cell sampling, neighbours, faces, normals, refinement, graphs
 *   and point location.
 *
 * Written from the definition. A grid of dimension @f$D \in \{1, 2, 3\}@f$
 * is the product of @f$D@f$ axes. An axis has @f$N \ge 1@f$ cells between
 * strictly increasing nodes @f$x_0 < x_1 < \dots < x_N@f$; it is uniform
 * (MakeUniformAxis(), the nodes of UniformMesh) or given by its nodes
 * (MakeAxis()), and bounded or periodic (MeshBoundary). A periodic axis
 * identifies @f$x_N@f$ with @f$x_0@f$: it has @f$N@f$ distinct nodes, and
 * cell @f$N - 1@f$ and cell 0 are neighbours. Cell @f$c@f$ of the grid
 * (a GridIndex, one cell index per axis) is the box
 * @f$\prod_a [x^{(a)}_{c_a}, x^{(a)}_{c_a + 1}]@f$. Cells, nodes and faces
 * are numbered with axis 0 fastest (the left layout of foundation.array):
 * the identifier of index @f$c@f$ in extents @f$n@f$ is
 * @f$c_0 + n_0 (c_1 + n_1 c_2)@f$.
 *
 * The one-dimensional grid is the same interface as every other: a
 * UniformMesh converts exactly (MakeAxis(const UniformMesh&) keeps every
 * node, and Locate() then returns the cell UniformMesh::Locate() returns).
 *
 * Numbers follow the numeric domain of docs/OS.md: the scalar inputs (axis
 * ends, the coordinates of a point to locate) are refused with
 * kInvalidArgument when they are not finite or are nonzero of magnitude
 * outside @f$[2^{-500}, 2^{500}]@f$; the coordinates passed to MakeAxis()
 * are array contents, of which only finiteness and strict increase are
 * checked (their magnitudes are a precondition). Everything lives on the
 * host.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_MESH_TENSOR_GRID_H_
#define IMCE_KERNELS_MESH_TENSOR_GRID_H_

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <type_traits>
#include <utility>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/core/assert.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/mesh/shapes.h"
#include "imce/kernels/mesh/uniform_mesh.h"
#include "imce/kernels/quadrature/rule.h"

namespace imce {

/**
 * @brief The most cells of one axis, @f$2^{31}@f$; more are refused with
 *   kShape.
 * @ingroup imce_kernels
 */
inline constexpr extent_t kMaxGridAxisCells = extent_t{1} << 31;

/**
 * @brief The most nodes of a grid, counted as @f$\prod_a (N_a + 1)@f$,
 *   @f$2^{40}@f$; a larger grid is refused with kShape, so every count and
 *   identifier fits an index_t.
 * @ingroup imce_kernels
 */
inline constexpr extent_t kMaxGridNodes = extent_t{1} << 40;

/**
 * @brief A cell, node or face of a grid by its index along each axis.
 * @tparam Dim The dimension, 1 to 3.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
using GridIndex = std::array<index_t, Dim>;

/**
 * @brief The lower or the upper end of an axis.
 * @ingroup imce_kernels
 */
enum class GridSide : std::uint8_t {
  kLower,  ///< The end @f$x_0@f$; the outward normal is @f$-e_a@f$.
  kUpper,  ///< The end @f$x_N@f$; the outward normal is @f$+e_a@f$.
};

/**
 * @brief One side of a grid: an axis and an end. A bounded axis has two
 *   boundary parts, a periodic axis none.
 * @ingroup imce_kernels
 */
struct GridBoundaryPart {
  std::size_t axis = 0;              ///< The axis, below the dimension.
  GridSide side = GridSide::kLower;  ///< The end of the axis.

  /// @return the identifier @f$2a@f$ (lower) or @f$2a + 1@f$ (upper).
  [[nodiscard]] constexpr std::size_t id() const noexcept {
    return (2 * axis) + (side == GridSide::kUpper ? 1 : 0);
  }
  /// @param[in] other Another part.
  /// @return whether both name the same axis and end.
  [[nodiscard]] constexpr bool operator==(
      const GridBoundaryPart& other) const noexcept = default;
};

/**
 * @brief The outward unit normal of a side: @f$-e_a@f$ at the lower end of
 *   axis @f$a@f$ and @f$+e_a@f$ at the upper end (the normal of a cell's
 *   face on that side, and of the grid's boundary part).
 * @tparam Dim The dimension, 1 to 3.
 * @param[in] part The axis and the end; the caller guarantees
 *   `part.axis < Dim` (a larger axis gives the zero vector).
 * @return The normal, exactly @f$\pm e_a@f$.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] constexpr GeometryPoint<Dim> OutwardNormal(
    GridBoundaryPart part) noexcept {
  GeometryPoint<Dim> n{};
  if (part.axis < Dim) {
    n[part.axis] = part.side == GridSide::kUpper ? 1.0 : -1.0;
  }
  return n;
}

namespace internal_kernels_tensor_grid {

/// The smallest and largest nonzero magnitudes of the numeric domain.
inline constexpr double kDomainMin = 0x1p-500;
/// See kDomainMin.
inline constexpr double kDomainMax = 0x1p500;

/**
 * @brief Whether `x` is in the numeric domain: zero or finite of magnitude
 *   in @f$[2^{-500}, 2^{500}]@f$.
 * @param[in] x The number.
 * @return True inside the domain.
 */
[[nodiscard]] inline bool InDomain(double x) noexcept {
  const double m = std::fabs(x);
  return m == 0.0 || (m >= kDomainMin && m <= kDomainMax);
}

struct GridAxisAccess;

}  // namespace internal_kernels_tensor_grid

/**
 * @brief One axis of a tensor grid: @f$N@f$ cells between strictly
 *   increasing nodes, bounded or periodic.
 *
 * Made by MakeUniformAxis() or MakeAxis(). Move-only (it owns its nodes);
 * a moved-from axis has no cells and is refused by MakeTensorGrid().
 * @ingroup imce_kernels
 */
class GridAxis {
 public:
  /// An empty axis (no cells), refused by MakeTensorGrid().
  GridAxis() noexcept = default;
  /// Not copyable: an axis owns its nodes.
  GridAxis(const GridAxis&) = delete;
  /// Not copyable: an axis owns its nodes.
  /// @return Never returns.
  GridAxis& operator=(const GridAxis&) = delete;
  /**
   * @brief Takes over the nodes of `other`, which is left empty (no cells).
   * @param[in,out] other The axis to move from.
   */
  GridAxis(GridAxis&& other) noexcept
      : nodes_(std::move(other.nodes_)),
        cells_(std::exchange(other.cells_, 0)),
        boundary_(other.boundary_),
        uniform_(other.uniform_) {}
  /**
   * @brief Takes over the nodes of `other`, which is left empty (no cells);
   *   moving an axis onto itself changes nothing.
   * @param[in,out] other The axis to move from.
   * @return `*this`.
   */
  GridAxis& operator=(GridAxis&& other) noexcept {
    if (this != &other) {
      nodes_ = std::move(other.nodes_);
      cells_ = std::exchange(other.cells_, 0);
      boundary_ = other.boundary_;
      uniform_ = other.uniform_;
    }
    return *this;
  }
  /// Frees the nodes.
  ~GridAxis() = default;

  /// @return the number of cells @f$N@f$ (0 for an empty axis).
  [[nodiscard]] extent_t cells() const noexcept { return cells_; }
  /// @return the number of distinct nodes: @f$N + 1@f$ bounded, @f$N@f$
  /// periodic, 0 for an empty axis.
  [[nodiscard]] extent_t nodes() const noexcept {
    if (cells_ == 0) {
      return 0;
    }
    return periodic() ? cells_ : cells_ + 1;
  }
  /// @return how the axis treats its ends.
  [[nodiscard]] MeshBoundary boundary() const noexcept { return boundary_; }
  /// @return whether the axis is periodic.
  [[nodiscard]] bool periodic() const noexcept {
    return boundary_ == MeshBoundary::kPeriodic;
  }
  /// @return whether the axis was made uniform (MakeUniformAxis() or from a
  /// UniformMesh).
  [[nodiscard]] bool uniform() const noexcept { return uniform_; }
  /// @return the lower end @f$x_0@f$.
  [[nodiscard]] double lower() const noexcept { return Node(0); }
  /// @return the upper end @f$x_N@f$.
  [[nodiscard]] double upper() const noexcept { return Node(cells_); }

  /**
   * @brief The node @f$x_i@f$ as stored.
   * @param[in] i The node, @f$0 \le i \le N@f$ (checked in debug builds),
   *   also for a periodic axis, whose @f$x_N@f$ is the image of @f$x_0@f$.
   * @return The coordinate; NaN for an axis without nodes (made by the
   *   default constructor or moved from).
   */
  [[nodiscard]] double Node(index_t i) const noexcept {
    IMCE_DEBUG_ASSERT_MESSAGE(i >= 0 && i <= cells_,
                              "a node index is outside the axis");
    // Read through the contiguous storage; an axis without storage (empty
    // or moved from) gives NaN rather than reading through a null pointer.
    const double* nodes = nodes_.view().data();
    return nodes != nullptr ? nodes[i]
                            : std::numeric_limits<double>::quiet_NaN();
  }

  /**
   * @brief The width @f$x_{i+1} - x_i@f$ of cell @f$i@f$, rounded once.
   * @param[in] i The cell, @f$0 \le i < N@f$ (checked in debug builds).
   * @return The width, positive.
   */
  [[nodiscard]] double Width(index_t i) const noexcept {
    return Node(i + 1) - Node(i);
  }

  /**
   * @brief The centre @f$x_i + (x_{i+1} - x_i) / 2@f$ of cell @f$i@f$.
   * @param[in] i The cell, @f$0 \le i < N@f$ (checked in debug builds).
   * @return The centre, in @f$[x_i, x_{i+1}]@f$.
   */
  [[nodiscard]] double Centre(index_t i) const noexcept {
    const double c = Node(i) + (0.5 * Width(i));
    return std::fmin(std::fmax(c, Node(i)), Node(i + 1));
  }

  /**
   * @brief The cell of index `i`: `i` in a bounded axis, `i` modulo
   *   @f$N@f$ (in @f$[0, N)@f$) in a periodic one.
   * @param[in] i Any index.
   * @return The cell, or kIndex for @f$i \notin [0, N)@f$ on a bounded axis
   *   and for every @f$i@f$ on an empty axis.
   */
  [[nodiscard]] Result<index_t> Cell(index_t i) const noexcept {
    if (cells_ == 0) {
      return Status(ErrorCode::kIndex, "the axis is empty");
    }
    if (periodic()) {
      index_t r = i % cells_;
      return r < 0 ? r + cells_ : r;
    }
    if (i < 0 || i >= cells_) {
      return Status(ErrorCode::kIndex, "the cell index is outside the axis");
    }
    return i;
  }

  /**
   * @brief The cell containing `x`: the @f$c@f$ with
   *   @f$x_c \le x < x_{c+1}@f$, and for @f$x = x_N@f$ cell @f$N - 1@f$ of a
   *   bounded axis or cell 0 of a periodic one (as UniformMesh::Locate()).
   *   Found by bisection on the stored nodes.
   * @param[in] x The coordinate.
   * @return The cell; kInvalidArgument for an @f$x@f$ outside the numeric
   *   domain, kIndex for @f$x \notin [x_0, x_N]@f$ (also on a periodic
   *   axis: the reduction modulo the period is the caller's) or an empty
   *   axis.
   */
  [[nodiscard]] Result<index_t> Locate(double x) const noexcept {
    if (!std::isfinite(x) || !internal_kernels_tensor_grid::InDomain(x)) {
      return Status(ErrorCode::kInvalidArgument,
                    "the coordinate is outside the numeric domain");
    }
    if (cells_ == 0) {
      return Status(ErrorCode::kIndex, "the axis is empty");
    }
    if (x < lower() || x > upper()) {
      return Status(ErrorCode::kIndex, "the point is outside the axis");
    }
    if (x == upper()) {
      return periodic() ? index_t{0} : cells_ - 1;
    }
    index_t lo = 0;       // Node(lo) <= x
    index_t hi = cells_;  // x < Node(hi)
    while (hi - lo > 1) {
      const index_t mid = lo + ((hi - lo) / 2);
      if (Node(mid) <= x) {
        lo = mid;
      } else {
        hi = mid;
      }
    }
    return lo;
  }

 private:
  friend struct internal_kernels_tensor_grid::GridAxisAccess;

  Array<double, 1> nodes_;
  extent_t cells_ = 0;
  MeshBoundary boundary_ = MeshBoundary::kBounded;
  bool uniform_ = false;
};

namespace internal_kernels_tensor_grid {

/// Builds GridAxis values for the factories.
struct GridAxisAccess {
  /**
   * @brief An axis of `cells` cells with zero nodes, to be filled.
   * @param[in] cells The number of cells, 1 to kMaxGridAxisCells.
   * @param[in] boundary How the axis treats its ends.
   * @param[in] uniform Whether it is uniform.
   * @return The axis, or the failure of the allocation.
   */
  [[nodiscard]] static Result<GridAxis> Allocate(extent_t cells,
                                                 MeshBoundary boundary,
                                                 bool uniform) noexcept {
    Result<Extents<1>> extents = MakeExtents(cells + 1);
    if (!extents.ok()) {
      return extents.status();
    }
    Result<Array<double, 1>> nodes =
        CreateArray<double>(MemorySpace::kHost, *extents);
    if (!nodes.ok()) {
      return nodes.status();
    }
    GridAxis axis;
    axis.nodes_ = std::move(*nodes);
    axis.cells_ = cells;
    axis.boundary_ = boundary;
    axis.uniform_ = uniform;
    return axis;
  }

  /**
   * @brief The writable nodes of an axis being made.
   * @param[in] axis The axis.
   * @return A view of its @f$N + 1@f$ nodes.
   */
  [[nodiscard]] static ArrayView<double, 1> Nodes(
      const GridAxis& axis) noexcept {
    return axis.nodes_.view();
  }
};

/**
 * @brief Whether the nodes of `axis` are finite and strictly increasing.
 * @param[in] axis The axis.
 * @return True when they are.
 */
[[nodiscard]] inline bool StrictlyIncreasing(const GridAxis& axis) noexcept {
  for (index_t i = 0; i <= axis.cells(); ++i) {
    if (!std::isfinite(axis.Node(i))) {
      return false;
    }
    if (i > 0 && !(axis.Node(i - 1) < axis.Node(i))) {
      return false;
    }
  }
  return true;
}

/**
 * @brief Checks the number of cells of an axis.
 * @param[in] cells The number of cells.
 * @return OK, or kShape for fewer than 1 or more than kMaxGridAxisCells.
 */
[[nodiscard]] inline Status CheckCells(extent_t cells) noexcept {
  if (cells < 1) {
    return Status(ErrorCode::kShape, "an axis needs at least one cell");
  }
  if (cells > kMaxGridAxisCells) {
    return Status(ErrorCode::kShape, "an axis has too many cells");
  }
  return Status::Ok();
}

}  // namespace internal_kernels_tensor_grid

/**
 * @brief A uniform axis of `cells` cells of [`lower`, `upper`].
 *
 * The nodes are those of UniformMesh: @f$x_0 = a@f$, @f$x_N = b@f$ and
 * @f$x_i = \min(a + i h, b)@f$ with @f$h = (b - a) / N@f$ rounded and the
 * product and the sum rounded. Cells so narrow that two computed nodes do
 * not increase strictly are refused.
 * @param[in] lower The lower end @f$a@f$.
 * @param[in] upper The upper end @f$b@f$.
 * @param[in] cells The number of cells @f$N@f$.
 * @param[in] boundary Bounded (the default) or periodic.
 * @return The axis; kInvalidArgument for an end outside the numeric
 *   domain, @f$b \le a@f$ or nodes that do not increase strictly; kShape for
 *   @f$N < 1@f$ or @f$N >@f$ kMaxGridAxisCells; or the failure of the
 *   allocation.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Result<GridAxis> MakeUniformAxis(
    double lower, double upper, extent_t cells,
    MeshBoundary boundary = MeshBoundary::kBounded) noexcept {
  namespace grid = internal_kernels_tensor_grid;
  if (!std::isfinite(lower) || !std::isfinite(upper) ||
      !grid::InDomain(lower) || !grid::InDomain(upper)) {
    return Status(ErrorCode::kInvalidArgument,
                  "an end is outside the numeric domain");
  }
  if (!(lower < upper)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the upper end is not above the lower end");
  }
  if (Status checked = grid::CheckCells(cells); !checked.ok()) {
    return checked;
  }
  Result<GridAxis> axis =
      grid::GridAxisAccess::Allocate(cells, boundary, /*uniform=*/true);
  if (!axis.ok()) {
    return axis;
  }
  const ArrayView<double, 1> x = grid::GridAxisAccess::Nodes(*axis);
  const double width = (upper - lower) / static_cast<double>(cells);
  x(0) = lower;
  for (index_t i = 1; i < cells; ++i) {
    x(i) = std::fmin(lower + (static_cast<double>(i) * width), upper);
  }
  x(cells) = upper;
  if (!grid::StrictlyIncreasing(*axis)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the cells are too narrow for distinct nodes");
  }
  return axis;
}

/**
 * @brief An axis with the given nodes @f$x_0 < \dots < x_N@f$ (uniform or
 *   not).
 * @param[in] nodes The @f$N + 1 \ge 2@f$ nodes, finite and strictly
 *   increasing; their magnitudes are a precondition (zero or in
 *   @f$[2^{-500}, 2^{500}]@f$) and are not checked.
 * @param[in] boundary Bounded (the default) or periodic (then @f$x_N@f$ is
 *   the image of @f$x_0@f$).
 * @return The axis, which reports uniform() false; kShape for fewer than
 *   two nodes or more than kMaxGridAxisCells cells; kInvalidArgument for a
 *   node that is not finite or nodes that do not increase strictly; or the
 *   failure of the allocation.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Result<GridAxis> MakeAxis(
    std::span<const double> nodes,
    MeshBoundary boundary = MeshBoundary::kBounded) noexcept {
  namespace grid = internal_kernels_tensor_grid;
  const auto cells = static_cast<extent_t>(nodes.size()) - 1;
  if (Status checked = grid::CheckCells(cells); !checked.ok()) {
    return checked;
  }
  Result<GridAxis> axis =
      grid::GridAxisAccess::Allocate(cells, boundary, /*uniform=*/false);
  if (!axis.ok()) {
    return axis;
  }
  const ArrayView<double, 1> x = grid::GridAxisAccess::Nodes(*axis);
  for (index_t i = 0; i <= cells; ++i) {
    x(i) = nodes[static_cast<std::size_t>(i)];
  }
  if (!grid::StrictlyIncreasing(*axis)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the nodes are not finite and strictly increasing");
  }
  return axis;
}

/**
 * @brief The axis of a UniformMesh: the same cells, boundary and nodes
 *   (`Node(i)` equals `mesh.Node(i)` for every @f$0 \le i \le N@f$).
 * @param[in] mesh The mesh.
 * @return The axis, which reports uniform() true; kInvalidArgument for an
 *   end outside the numeric domain; kShape for more than
 *   kMaxGridAxisCells cells (a UniformMesh may have up to
 *   @f$2^{54}@f$); kInvalidArgument when its nodes do not
 *   increase strictly (UniformMesh's own check is necessary, not
 *   sufficient); or the failure of the allocation.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Result<GridAxis> MakeAxis(
    const UniformMesh& mesh) noexcept {
  namespace grid = internal_kernels_tensor_grid;
  if (!grid::InDomain(mesh.lower()) || !grid::InDomain(mesh.upper())) {
    return Status(ErrorCode::kInvalidArgument,
                  "an end is outside the numeric domain");
  }
  if (Status checked = grid::CheckCells(mesh.cells()); !checked.ok()) {
    return checked;
  }
  Result<GridAxis> axis = grid::GridAxisAccess::Allocate(
      mesh.cells(), mesh.boundary(), /*uniform=*/true);
  if (!axis.ok()) {
    return axis;
  }
  const ArrayView<double, 1> x = grid::GridAxisAccess::Nodes(*axis);
  for (index_t i = 0; i <= mesh.cells(); ++i) {
    x(i) = mesh.Node(i);
  }
  if (!grid::StrictlyIncreasing(*axis)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the nodes of the mesh are not strictly increasing");
  }
  return axis;
}

/**
 * @brief The neighbour of a cell across one of its faces.
 * @tparam Dim The dimension, 1 to 3.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
struct GridNeighbour {
  /// True when the face lies on a boundary part (no neighbour); then `cell`
  /// is the cell itself.
  bool boundary = false;
  /// The neighbouring cell (wrapped on a periodic axis).
  GridIndex<Dim> cell{};
  /// The face's side: the axis and the end of the cell it lies on.
  GridBoundaryPart part{};
};

/**
 * @brief A face of a grid: a cell of one node plane of an axis.
 *
 * The face of index @f$f@f$ on axis @f$a@f$ lies in the plane
 * @f$x_a = x^{(a)}_{f_a}@f$, @f$0 \le f_a <@f$ `nodes()` of the axis, and
 * spans transverse cell @f$f_b@f$ of every other axis @f$b@f$. Its unit
 * normal is @f$+e_a@f$, from the `lower` cell to the `upper` cell. On a
 * periodic axis both cells exist (face 0 joins cell @f$N - 1@f$ below to
 * cell 0 above). On a bounded axis face 0 and face @f$N@f$ lie on a
 * boundary part and have one cell: the field of the missing side then
 * names that same cell.
 * @tparam Dim The dimension, 1 to 3.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
struct GridFace {
  std::size_t axis = 0;  ///< The axis the face is normal to.
  /// The centre: the node along the axis, cell centres across it.
  GeometryPoint<Dim> centre{};
  /// The measure: the product of the transverse widths (1 in 1D).
  double area = 0.0;
  /// The unit normal @f$+e_a@f$.
  GeometryPoint<Dim> normal{};
  bool has_lower = false;  ///< Whether a cell lies below the face.
  GridIndex<Dim> lower{};  ///< That cell (when `has_lower`).
  bool has_upper = false;  ///< Whether a cell lies above the face.
  GridIndex<Dim> upper{};  ///< That cell (when `has_upper`).
  /// Whether the face lies on a boundary part (a bounded axis's end).
  bool boundary = false;
  /// That part (when `boundary`); its OutwardNormal() points away from the
  /// grid.
  GridBoundaryPart part{};
};

/**
 * @brief An undirected graph on the cells or the nodes of a grid, in
 *   compressed rows: the neighbours of vertex @f$v@f$ are
 *   `adjacent(k)` for `offsets(v)` @f$\le k <@f$ `offsets(v + 1)`, in
 *   increasing order, without @f$v@f$ itself and without repetition.
 * @ingroup imce_kernels
 */
struct GridGraph {
  Array<index_t, 1> offsets;   ///< Vertices + 1 offsets, from 0.
  Array<index_t, 1> adjacent;  ///< The neighbours of every vertex.
};

template <std::size_t Dim>
  requires GeometryDimension<Dim>
class TensorGrid;

namespace internal_kernels_tensor_grid {
template <std::size_t Dim>
  requires GeometryDimension<Dim>
struct TensorGridAccess;
}  // namespace internal_kernels_tensor_grid

/**
 * @brief A tensor-product grid of dimension `Dim`; made by
 *   MakeTensorGrid() or Refine().
 *
 * Move-only (it owns its axes). The checked queries return kIndex for an
 * index outside the grid.
 * @tparam Dim The dimension, 1 to 3.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
class TensorGrid {
 public:
  /// @return the dimension.
  [[nodiscard]] static constexpr std::size_t dimension() noexcept {
    return Dim;
  }

  /**
   * @brief An axis.
   * @param[in] a The axis, below `Dim` (checked in debug builds).
   * @return The axis.
   */
  [[nodiscard]] const GridAxis& axis(std::size_t a) const noexcept {
    IMCE_DEBUG_ASSERT_MESSAGE(a < Dim, "the axis is outside the grid");
    return axes_[a];
  }

  /// @return the number of cells along each axis.
  [[nodiscard]] GridIndex<Dim> cell_extents() const noexcept {
    GridIndex<Dim> n{};
    for (std::size_t a = 0; a < Dim; ++a) {
      n[a] = axes_[a].cells();
    }
    return n;
  }
  /// @return the number of distinct nodes along each axis.
  [[nodiscard]] GridIndex<Dim> node_extents() const noexcept {
    GridIndex<Dim> n{};
    for (std::size_t a = 0; a < Dim; ++a) {
      n[a] = axes_[a].nodes();
    }
    return n;
  }
  /// @return the number of cells @f$\prod_a N_a@f$.
  [[nodiscard]] extent_t cell_count() const noexcept {
    return Count(cell_extents());
  }
  /// @return the number of distinct nodes.
  [[nodiscard]] extent_t node_count() const noexcept {
    return Count(node_extents());
  }

  /**
   * @brief The extents of the faces normal to axis `a`: `nodes()` of that
   *   axis, `cells()` of every other.
   * @param[in] a The axis, below `Dim` (checked in debug builds).
   * @return The extents.
   */
  [[nodiscard]] GridIndex<Dim> face_extents(std::size_t a) const noexcept {
    GridIndex<Dim> n = cell_extents();
    n[a] = axis(a).nodes();
    return n;
  }
  /**
   * @brief The number of faces normal to axis `a`.
   * @param[in] a The axis, below `Dim` (checked in debug builds).
   * @return The product of face_extents().
   */
  [[nodiscard]] extent_t face_count(std::size_t a) const noexcept {
    return Count(face_extents(a));
  }

  /**
   * @brief The identifier of a cell, axis 0 fastest.
   * @param[in] c The cell.
   * @return @f$c_0 + N_0 (c_1 + N_1 c_2)@f$, or kIndex outside the grid.
   */
  [[nodiscard]] Result<index_t> CellId(const GridIndex<Dim>& c) const noexcept {
    return Id(c, cell_extents());
  }
  /**
   * @brief The cell of an identifier (the inverse of CellId()).
   * @param[in] id The identifier.
   * @return The cell, or kIndex for @f$id \notin [0,@f$ cell_count()).
   */
  [[nodiscard]] Result<GridIndex<Dim>> CellIndex(index_t id) const noexcept {
    return Index(id, cell_extents());
  }
  /**
   * @brief The identifier of a distinct node, axis 0 fastest.
   * @param[in] n The node, each index below `nodes()` of its axis.
   * @return The identifier, or kIndex outside the grid.
   */
  [[nodiscard]] Result<index_t> NodeId(const GridIndex<Dim>& n) const noexcept {
    return Id(n, node_extents());
  }
  /**
   * @brief The node of an identifier (the inverse of NodeId()).
   * @param[in] id The identifier.
   * @return The node, or kIndex for @f$id \notin [0,@f$ node_count()).
   */
  [[nodiscard]] Result<GridIndex<Dim>> NodeIndex(index_t id) const noexcept {
    return Index(id, node_extents());
  }

  /**
   * @brief The coordinates of a distinct node.
   * @param[in] n The node.
   * @return @f$(x^{(a)}_{n_a})_a@f$, or kIndex outside the grid.
   */
  [[nodiscard]] Result<GeometryPoint<Dim>> NodePoint(
      const GridIndex<Dim>& n) const noexcept {
    if (!Inside(n, node_extents())) {
      return Status(ErrorCode::kIndex, "the node is outside the grid");
    }
    GeometryPoint<Dim> p{};
    for (std::size_t a = 0; a < Dim; ++a) {
      p[a] = axes_[a].Node(n[a]);
    }
    return p;
  }

  /**
   * @brief The centre of a cell (GridAxis::Centre() along each axis).
   * @param[in] c The cell.
   * @return The centre, or kIndex outside the grid.
   */
  [[nodiscard]] Result<GeometryPoint<Dim>> CellCentre(
      const GridIndex<Dim>& c) const noexcept {
    if (!Inside(c, cell_extents())) {
      return Status(ErrorCode::kIndex, "the cell is outside the grid");
    }
    GeometryPoint<Dim> p{};
    for (std::size_t a = 0; a < Dim; ++a) {
      p[a] = axes_[a].Centre(c[a]);
    }
    return p;
  }

  /**
   * @brief The widths of a cell (GridAxis::Width() along each axis).
   * @param[in] c The cell.
   * @return The widths, or kIndex outside the grid.
   */
  [[nodiscard]] Result<GeometryPoint<Dim>> CellWidths(
      const GridIndex<Dim>& c) const noexcept {
    if (!Inside(c, cell_extents())) {
      return Status(ErrorCode::kIndex, "the cell is outside the grid");
    }
    GeometryPoint<Dim> w{};
    for (std::size_t a = 0; a < Dim; ++a) {
      w[a] = axes_[a].Width(c[a]);
    }
    return w;
  }

  /**
   * @brief The volume of a cell, the product of its widths in axis order.
   * @param[in] c The cell.
   * @return The volume, or kIndex outside the grid.
   */
  [[nodiscard]] Result<double> CellVolume(
      const GridIndex<Dim>& c) const noexcept {
    Result<GeometryPoint<Dim>> w = CellWidths(c);
    if (!w.ok()) {
      return w.status();
    }
    double v = 1.0;
    for (std::size_t a = 0; a < Dim; ++a) {
      v *= (*w)[a];
    }
    return v;
  }

  /**
   * @brief The neighbour of cell `c` across its face on side `side` of axis
   *   `a`: index @f$c_a \pm 1@f$, wrapped on a periodic axis (a periodic
   *   axis of one cell is its own neighbour), or a boundary part at the end
   *   of a bounded axis.
   * @param[in] c The cell.
   * @param[in] a The axis.
   * @param[in] side The side of the cell.
   * @return The neighbour, or kIndex for a cell or an axis outside the grid.
   */
  [[nodiscard]] Result<GridNeighbour<Dim>> Neighbour(
      const GridIndex<Dim>& c, std::size_t a, GridSide side) const noexcept {
    if (a >= Dim || !Inside(c, cell_extents())) {
      return Status(ErrorCode::kIndex, "the cell or axis is outside the grid");
    }
    GridNeighbour<Dim> result;
    result.part = GridBoundaryPart{a, side};
    result.cell = c;
    const index_t step = side == GridSide::kUpper ? 1 : -1;
    Result<index_t> next = axes_[a].Cell(c[a] + step);
    if (!next.ok()) {
      result.boundary = true;
      return result;
    }
    result.cell[a] = *next;
    return result;
  }

  /**
   * @brief A face normal to axis `a` (see GridFace).
   * @param[in] a The axis.
   * @param[in] f The face, within face_extents().
   * @return The face, or kIndex for a face or an axis outside the grid.
   */
  [[nodiscard]] Result<GridFace<Dim>> Face(
      std::size_t a, const GridIndex<Dim>& f) const noexcept {
    if (a >= Dim || !Inside(f, face_extents(a))) {
      return Status(ErrorCode::kIndex, "the face or axis is outside the grid");
    }
    GridFace<Dim> face;
    face.axis = a;
    face.area = 1.0;
    face.normal[a] = 1.0;
    for (std::size_t b = 0; b < Dim; ++b) {
      if (b == a) {
        face.centre[b] = axes_[b].Node(f[b]);
      } else {
        face.centre[b] = axes_[b].Centre(f[b]);
        face.area *= axes_[b].Width(f[b]);
      }
    }
    const GridAxis& ax = axes_[a];
    face.upper = f;
    face.lower = f;
    face.has_upper = ax.periodic() || f[a] < ax.cells();
    face.has_lower = ax.periodic() || f[a] > 0;
    if (ax.periodic()) {
      face.lower[a] = *ax.Cell(f[a] - 1);
    } else {
      face.lower[a] = f[a] - 1;
    }
    face.boundary = !face.has_lower || !face.has_upper;
    if (face.boundary) {
      face.part = GridBoundaryPart{
          a, face.has_lower ? GridSide::kUpper : GridSide::kLower};
      if (!face.has_lower) {
        face.lower = f;
      } else {
        face.upper = face.lower;
      }
    }
    return face;
  }

  /**
   * @brief The cell containing a point: GridAxis::Locate() along each axis.
   * @param[in] p The point.
   * @return The cell; kInvalidArgument for a coordinate outside the numeric
   *   domain, kIndex for a point outside the grid's box.
   */
  [[nodiscard]] Result<GridIndex<Dim>> Locate(
      const GeometryPoint<Dim>& p) const noexcept {
    for (std::size_t a = 0; a < Dim; ++a) {
      if (!std::isfinite(p[a]) ||
          !internal_kernels_tensor_grid::InDomain(p[a])) {
        return Status(ErrorCode::kInvalidArgument,
                      "a coordinate is outside the numeric domain");
      }
    }
    GridIndex<Dim> c{};
    for (std::size_t a = 0; a < Dim; ++a) {
      Result<index_t> ca = axes_[a].Locate(p[a]);
      if (!ca.ok()) {
        return ca.status();
      }
      c[a] = *ca;
    }
    return c;
  }

  /**
   * @brief Whether every index lies in @f$[0, n_a)@f$.
   * @param[in] c The index.
   * @param[in] n The extents.
   * @return True inside.
   */
  [[nodiscard]] static bool Inside(const GridIndex<Dim>& c,
                                   const GridIndex<Dim>& n) noexcept {
    for (std::size_t a = 0; a < Dim; ++a) {
      if (c[a] < 0 || c[a] >= n[a]) {
        return false;
      }
    }
    return true;
  }

  /**
   * @brief The identifier of `c` in extents `n`, axis 0 fastest.
   * @param[in] c The index.
   * @param[in] n The extents.
   * @return The identifier, or kIndex outside.
   */
  [[nodiscard]] static Result<index_t> Id(const GridIndex<Dim>& c,
                                          const GridIndex<Dim>& n) noexcept {
    if (!Inside(c, n)) {
      return Status(ErrorCode::kIndex, "the index is outside the grid");
    }
    index_t id = 0;
    for (std::size_t k = Dim; k > 0; --k) {
      id = (id * n[k - 1]) + c[k - 1];
    }
    return id;
  }

  /**
   * @brief The index of identifier `id` in extents `n` (inverse of Id()).
   * @param[in] id The identifier.
   * @param[in] n The extents.
   * @return The index, or kIndex outside.
   */
  [[nodiscard]] static Result<GridIndex<Dim>> Index(
      index_t id, const GridIndex<Dim>& n) noexcept {
    if (id < 0 || id >= Count(n)) {
      return Status(ErrorCode::kIndex, "the identifier is outside the grid");
    }
    GridIndex<Dim> c{};
    for (std::size_t a = 0; a < Dim; ++a) {
      c[a] = id % n[a];
      id /= n[a];
    }
    return c;
  }

  /**
   * @brief The product of the extents.
   * @param[in] n The extents.
   * @return @f$\prod_a n_a@f$.
   */
  [[nodiscard]] static extent_t Count(const GridIndex<Dim>& n) noexcept {
    extent_t count = 1;
    for (std::size_t a = 0; a < Dim; ++a) {
      count *= n[a];
    }
    return count;
  }

 private:
  friend struct internal_kernels_tensor_grid::TensorGridAccess<Dim>;

  TensorGrid() noexcept = default;

  std::array<GridAxis, Dim> axes_;
};

namespace internal_kernels_tensor_grid {

/// Builds TensorGrid values for the factories.
template <std::size_t Dim>
  requires GeometryDimension<Dim>
struct TensorGridAccess {
  /**
   * @brief A grid of checked axes.
   * @param[in,out] axes The axes, moved into the grid.
   * @return The grid.
   */
  [[nodiscard]] static TensorGrid<Dim> Make(
      std::array<GridAxis, Dim>& axes) noexcept {
    TensorGrid<Dim> grid;
    for (std::size_t a = 0; a < Dim; ++a) {
      grid.axes_[a] = std::move(axes[a]);
    }
    return grid;
  }
};

}  // namespace internal_kernels_tensor_grid

/**
 * @brief A grid of the given axes, which are moved into it (and left empty)
 *   on success and left unchanged on failure.
 * @tparam Dim The dimension, 1 to 3.
 * @param[in,out] axes One axis per dimension.
 * @return The grid; kShape for an empty axis or more than kMaxGridNodes
 *   nodes counted as @f$\prod_a (N_a + 1)@f$.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] Result<TensorGrid<Dim>> MakeTensorGrid(
    std::array<GridAxis, Dim>& axes) noexcept {
  extent_t count = 1;
  for (std::size_t a = 0; a < Dim; ++a) {
    if (axes[a].cells() < 1) {
      return Status(ErrorCode::kShape, "an axis has no cells");
    }
    // Compared before multiplying, so the product never overflows.
    const extent_t factor = axes[a].cells() + 1;
    if (count > kMaxGridNodes / factor) {
      return Status(ErrorCode::kShape, "the grid has too many nodes");
    }
    count *= factor;
  }
  return internal_kernels_tensor_grid::TensorGridAccess<Dim>::Make(axes);
}

/**
 * @brief The one-dimensional grid of a UniformMesh (MakeAxis() of the
 *   mesh), the same nodes, cells and boundary.
 * @param[in] mesh The mesh.
 * @return The grid, or the failure of MakeAxis().
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Result<TensorGrid<1>> MakeTensorGrid(
    const UniformMesh& mesh) noexcept {
  Result<GridAxis> axis = MakeAxis(mesh);
  if (!axis.ok()) {
    return axis.status();
  }
  std::array<GridAxis, 1> axes{std::move(*axis)};
  return MakeTensorGrid<1>(axes);
}

/**
 * @brief The refinement of a grid: each cell of axis @f$a@f$ split into
 *   @f$r_a@f$ cells of equal width.
 *
 * The fine nodes of cell @f$i@f$ are @f$x_i + k (w_i / r_a)@f$,
 * @f$0 \le k < r_a@f$, with @f$w_i = x_{i+1} - x_i@f$, each rounded; every
 * coarse node is kept exactly (fine node @f$r_a i@f$ is @f$x_i@f$). Fine
 * cell @f$c@f$ lies in coarse cell @f$\lfloor c_a / r_a \rfloor@f$
 * (ParentCell()). The boundary of each axis is kept; uniform() is kept for
 * @f$r_a = 1@f$ and is false otherwise.
 * @tparam Dim The dimension, 1 to 3.
 * @param[in] grid The grid.
 * @param[in] factors @f$r_a \ge 1@f$ for each axis.
 * @return The fine grid; kShape for a factor below 1 or a fine grid beyond
 *   kMaxGridAxisCells or kMaxGridNodes; kInvalidArgument when fine nodes
 *   do not increase strictly; or the failure of an allocation.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] Result<TensorGrid<Dim>> Refine(
    const TensorGrid<Dim>& grid, const GridIndex<Dim>& factors) noexcept {
  namespace detail = internal_kernels_tensor_grid;
  std::array<GridAxis, Dim> axes;
  for (std::size_t a = 0; a < Dim; ++a) {
    const GridAxis& coarse = grid.axis(a);
    const index_t r = factors[a];
    if (r < 1 || r > kMaxGridAxisCells) {
      return Status(ErrorCode::kShape,
                    "a refinement factor is outside [1, 2^31]");
    }
    if (coarse.cells() > kMaxGridAxisCells / r) {
      return Status(ErrorCode::kShape, "a refined axis has too many cells");
    }
    Result<GridAxis> fine = detail::GridAxisAccess::Allocate(
        coarse.cells() * r, coarse.boundary(), coarse.uniform() && r == 1);
    if (!fine.ok()) {
      return fine.status();
    }
    const ArrayView<double, 1> x = detail::GridAxisAccess::Nodes(*fine);
    for (index_t i = 0; i < coarse.cells(); ++i) {
      const double step = coarse.Width(i) / static_cast<double>(r);
      x(i * r) = coarse.Node(i);
      for (index_t k = 1; k < r; ++k) {
        x((i * r) + k) = coarse.Node(i) + (static_cast<double>(k) * step);
      }
    }
    x(coarse.cells() * r) = coarse.upper();
    if (!detail::StrictlyIncreasing(*fine)) {
      return Status(ErrorCode::kInvalidArgument,
                    "the refined cells are too narrow for distinct nodes");
    }
    axes[a] = std::move(*fine);
  }
  return MakeTensorGrid<Dim>(axes);
}

/**
 * @brief The coarse cell containing a fine cell of Refine():
 *   @f$\lfloor c_a / r_a \rfloor@f$ along each axis.
 * @tparam Dim The dimension, 1 to 3.
 * @param[in] fine The fine cell, non-negative.
 * @param[in] factors The factors given to Refine(), each at least 1.
 * @return The coarse cell, or kInvalidArgument for a negative index or a
 *   factor below 1.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] Result<GridIndex<Dim>> ParentCell(
    const GridIndex<Dim>& fine, const GridIndex<Dim>& factors) noexcept {
  GridIndex<Dim> c{};
  for (std::size_t a = 0; a < Dim; ++a) {
    if (fine[a] < 0 || factors[a] < 1) {
      return Status(ErrorCode::kInvalidArgument,
                    "a negative index or a factor below 1");
    }
    c[a] = fine[a] / factors[a];
  }
  return c;
}

namespace internal_kernels_tensor_grid {

/**
 * @brief The lattice graph of `n` vertices per axis, each axis periodic or
 *   not: vertices whose indices differ by one along one axis (modulo
 *   @f$n_a@f$ on a periodic axis) are adjacent.
 * @tparam Dim The dimension.
 * @param[in] n The vertices per axis, each at least 1.
 * @param[in] periodic Whether each axis wraps.
 * @return The graph, or the failure of an allocation.
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] Result<GridGraph> LatticeGraph(
    const GridIndex<Dim>& n, const std::array<bool, Dim>& periodic) noexcept {
  using Grid = TensorGrid<Dim>;
  const extent_t count = Grid::Count(n);
  Result<Extents<1>> offset_extents = MakeExtents(count + 1);
  if (!offset_extents.ok()) {
    return offset_extents.status();
  }
  Result<Array<index_t, 1>> offsets =
      CreateArray<index_t>(MemorySpace::kHost, *offset_extents);
  if (!offsets.ok()) {
    return offsets.status();
  }
  // At most 2 Dim neighbours per vertex, sorted and unique.
  const auto neighbours = [&](index_t v, std::array<index_t, 2 * Dim>& out) {
    const GridIndex<Dim> c = *Grid::Index(v, n);
    std::size_t m = 0;
    for (std::size_t a = 0; a < Dim; ++a) {
      for (const index_t step : {index_t{-1}, index_t{1}}) {
        GridIndex<Dim> d = c;
        d[a] += step;
        if (periodic[a]) {
          d[a] = (d[a] + n[a]) % n[a];
        } else if (d[a] < 0 || d[a] >= n[a]) {
          continue;
        }
        const index_t w = *Grid::Id(d, n);
        if (w != v) {
          out[m++] = w;
        }
      }
    }
    // Insertion sort, then drop repeats (two steps that wrap to one vertex).
    for (std::size_t i = 1; i < m; ++i) {
      for (std::size_t j = i; j > 0 && out[j - 1] > out[j]; --j) {
        std::swap(out[j - 1], out[j]);
      }
    }
    std::size_t u = 0;
    for (std::size_t i = 0; i < m; ++i) {
      if (u == 0 || out[u - 1] != out[i]) {
        out[u++] = out[i];
      }
    }
    return u;
  };
  const ArrayView<index_t, 1> off = offsets->view();
  std::array<index_t, 2 * Dim> buffer{};
  off(0) = 0;
  for (index_t v = 0; v < count; ++v) {
    off(v + 1) = off(v) + static_cast<index_t>(neighbours(v, buffer));
  }
  Result<Extents<1>> adjacent_extents = MakeExtents(off(count));
  if (!adjacent_extents.ok()) {
    return adjacent_extents.status();
  }
  Result<Array<index_t, 1>> adjacent =
      CreateArray<index_t>(MemorySpace::kHost, *adjacent_extents);
  if (!adjacent.ok()) {
    return adjacent.status();
  }
  const ArrayView<index_t, 1> adj = adjacent->view();
  for (index_t v = 0; v < count; ++v) {
    const std::size_t m = neighbours(v, buffer);
    for (std::size_t k = 0; k < m; ++k) {
      adj(off(v) + static_cast<index_t>(k)) = buffer[k];
    }
  }
  GridGraph graph;
  graph.offsets = std::move(*offsets);
  graph.adjacent = std::move(*adjacent);
  return graph;
}

/**
 * @brief Whether each axis of `grid` is periodic.
 * @tparam Dim The dimension.
 * @param[in] grid The grid.
 * @return One flag per axis.
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] std::array<bool, Dim> Periodicity(
    const TensorGrid<Dim>& grid) noexcept {
  std::array<bool, Dim> p{};
  for (std::size_t a = 0; a < Dim; ++a) {
    p[a] = grid.axis(a).periodic();
  }
  return p;
}

/**
 * @brief Checks an output vector: host memory and `expected` elements.
 * @param[in] values The vector.
 * @param[in] expected The number of elements it must have.
 * @return OK, kShape for another size, kMemoryAccess for device memory.
 */
[[nodiscard]] inline Status CheckOutput(const ArrayView<double, 1>& values,
                                        extent_t expected) noexcept {
  if (values.size() != expected) {
    return Status(ErrorCode::kShape,
                  "the vector does not have one element per sample");
  }
  if (values.space() != MemorySpace::kHost) {
    return Status(ErrorCode::kMemoryAccess, "the vector is not in host memory");
  }
  return Status::Ok();
}

/**
 * @brief A rule point in a cell: the ends for rule nodes @f$\mp 1@f$, else
 *   @f$m + \tfrac{h}{2} t@f$ limited to @f$[lo, hi]@f$.
 * @param[in] lo The lower end of the cell.
 * @param[in] hi The upper end of the cell.
 * @param[in] m The centre.
 * @param[in] h The width.
 * @param[in] t The rule node on @f$[-1, 1]@f$.
 * @return The point, in @f$[lo, hi]@f$.
 */
[[nodiscard]] inline double RulePoint(double lo, double hi, double m, double h,
                                      double t) noexcept {
  if (t <= -1.0) {
    return lo;
  }
  if (t >= 1.0) {
    return hi;
  }
  return std::fmin(std::fmax(m + (0.5 * h * t), lo), hi);
}

}  // namespace internal_kernels_tensor_grid

/**
 * @brief The face-adjacency graph of the cells: cells sharing a face are
 *   adjacent (across a periodic axis too), vertices are CellId().
 * @tparam Dim The dimension, 1 to 3.
 * @param[in] grid The grid.
 * @return The graph (see GridGraph), or the failure of an allocation.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] Result<GridGraph> CellGraph(
    const TensorGrid<Dim>& grid) noexcept {
  return internal_kernels_tensor_grid::LatticeGraph<Dim>(
      grid.cell_extents(), internal_kernels_tensor_grid::Periodicity(grid));
}

/**
 * @brief The edge graph of the distinct nodes: nodes joined by a grid edge
 *   are adjacent (across a periodic axis too), vertices are NodeId().
 * @tparam Dim The dimension, 1 to 3.
 * @param[in] grid The grid.
 * @return The graph (see GridGraph), or the failure of an allocation.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] Result<GridGraph> NodeGraph(
    const TensorGrid<Dim>& grid) noexcept {
  return internal_kernels_tensor_grid::LatticeGraph<Dim>(
      grid.node_extents(), internal_kernels_tensor_grid::Periodicity(grid));
}

/**
 * @brief Samples a function at the distinct nodes:
 *   `values(NodeId(n))` = @f$f(\text{NodePoint}(n))@f$.
 * @tparam Dim The dimension, 1 to 3.
 * @tparam F A callable `double(const GeometryPoint<Dim>&) noexcept`.
 * @param[in] grid The grid.
 * @param[in] f The function.
 * @param[out] values A host vector of node_count() elements; unchanged on
 *   failure.
 * @return OK, kShape for another size or kMemoryAccess for device memory.
 * @ingroup imce_kernels
 */
template <std::size_t Dim, typename F>
  requires GeometryDimension<Dim> &&
           std::is_nothrow_invocable_r_v<double, F, const GeometryPoint<Dim>&>
[[nodiscard]] Status SampleNodes(const TensorGrid<Dim>& grid, const F& f,
                                 const ArrayView<double, 1>& values) noexcept {
  if (Status checked =
          internal_kernels_tensor_grid::CheckOutput(values, grid.node_count());
      !checked.ok()) {
    return checked;
  }
  for (index_t id = 0; id < grid.node_count(); ++id) {
    values(id) = f(*grid.NodePoint(*grid.NodeIndex(id)));
  }
  return Status::Ok();
}

/**
 * @brief Samples a function at the cell centres:
 *   `values(CellId(c))` = @f$f(\text{CellCentre}(c))@f$.
 * @tparam Dim The dimension, 1 to 3.
 * @tparam F A callable `double(const GeometryPoint<Dim>&) noexcept`.
 * @param[in] grid The grid.
 * @param[in] f The function.
 * @param[out] values A host vector of cell_count() elements; unchanged on
 *   failure.
 * @return OK, kShape for another size or kMemoryAccess for device memory.
 * @ingroup imce_kernels
 */
template <std::size_t Dim, typename F>
  requires GeometryDimension<Dim> &&
           std::is_nothrow_invocable_r_v<double, F, const GeometryPoint<Dim>&>
[[nodiscard]] Status SampleCells(const TensorGrid<Dim>& grid, const F& f,
                                 const ArrayView<double, 1>& values) noexcept {
  if (Status checked =
          internal_kernels_tensor_grid::CheckOutput(values, grid.cell_count());
      !checked.ok()) {
    return checked;
  }
  for (index_t id = 0; id < grid.cell_count(); ++id) {
    values(id) = f(*grid.CellCentre(*grid.CellIndex(id)));
  }
  return Status::Ok();
}

/**
 * @brief Cell averages by a tensor-product rule:
 *   `values(CellId(c))` =
 *   @f$\sum_{j} \prod_a \tfrac{w_{j_a}}{2}\, f(y_j)@f$ with
 *   @f$y_{j,a} = m_a + \tfrac{h_a}{2} t_{j_a}@f$ (@f$m@f$ the centre and
 *   @f$h@f$ the widths of the cell, @f$t, w@f$ the nodes and weights of
 *   `rule` on @f$[-1, 1]@f$), which is the mean of @f$f@f$ over the cell
 *   whenever the rule integrates @f$f@f$ exactly along each axis (for
 *   example a polynomial of degree at most `rule.degree()` in each
 *   variable). The points are evaluated in the cell: rule nodes
 *   @f$\mp 1@f$ give the cell's stored ends exactly, and every other point
 *   is limited to @f$[x_{c_a}, x_{c_a + 1}]@f$, so rounding never places a
 *   point outside its cell.
 * @tparam Dim The dimension, 1 to 3.
 * @tparam F A callable `double(const GeometryPoint<Dim>&) noexcept`.
 * @param[in] grid The grid.
 * @param[in] rule The rule on @f$[-1, 1]@f$, for instance
 *   MakeGaussLegendreRule().
 * @param[in] f The function.
 * @param[out] values A host vector of cell_count() elements; unchanged on
 *   failure.
 * @return OK, kShape for another size or kMemoryAccess for device memory.
 * @ingroup imce_kernels
 */
template <std::size_t Dim, typename F>
  requires GeometryDimension<Dim> &&
           std::is_nothrow_invocable_r_v<double, F, const GeometryPoint<Dim>&>
[[nodiscard]] Status SampleCellAverages(
    const TensorGrid<Dim>& grid, const QuadratureRule& rule, const F& f,
    const ArrayView<double, 1>& values) noexcept {
  if (Status checked =
          internal_kernels_tensor_grid::CheckOutput(values, grid.cell_count());
      !checked.ok()) {
    return checked;
  }
  GridIndex<Dim> points{};
  points.fill(rule.points());
  const extent_t samples = TensorGrid<Dim>::Count(points);
  for (index_t id = 0; id < grid.cell_count(); ++id) {
    const GridIndex<Dim> c = *grid.CellIndex(id);
    const GeometryPoint<Dim> m = *grid.CellCentre(c);
    const GeometryPoint<Dim> h = *grid.CellWidths(c);
    GeometryPoint<Dim> lo{};
    GeometryPoint<Dim> hi{};
    for (std::size_t a = 0; a < Dim; ++a) {
      lo[a] = grid.axis(a).Node(c[a]);
      hi[a] = grid.axis(a).Node(c[a] + 1);
    }
    double sum = 0.0;
    for (index_t s = 0; s < samples; ++s) {
      const GridIndex<Dim> j = *TensorGrid<Dim>::Index(s, points);
      GeometryPoint<Dim> y{};
      double weight = 1.0;
      for (std::size_t a = 0; a < Dim; ++a) {
        const int ja = static_cast<int>(j[a]);
        y[a] = internal_kernels_tensor_grid::RulePoint(lo[a], hi[a], m[a], h[a],
                                                       rule.node(ja));
        weight *= 0.5 * rule.weight(ja);
      }
      sum += weight * f(y);
    }
    values(id) = sum;
  }
  return Status::Ok();
}

}  // namespace imce

#endif  // IMCE_KERNELS_MESH_TENSOR_GRID_H_
