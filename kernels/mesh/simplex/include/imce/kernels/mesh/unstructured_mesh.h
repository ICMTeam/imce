// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Unstructured meshes of one cell type in one to three dimensions:
 *   intervals, triangles, quadrilaterals, tetrahedra and hexahedra, with
 *   their topology, orientation repair, geometry and point location.
 *
 * Written from the definitions. A mesh of dimension @f$D \in \{1, 2, 3\}@f$
 * has vertices in @f$\mathbb{R}^D@f$ and cells of one type of dimension
 * @f$D@f$ (CellType): intervals in 1D, triangles or quadrilaterals in 2D,
 * tetrahedra or hexahedra in 3D. A cell lists its vertices in the order of
 * its reference cell (the order of VTK and Gmsh):
 *
 * - interval @f$(v_0, v_1)@f$, reference @f$[0, 1]@f$;
 * - triangle and tetrahedron: the vertices of the reference simplex
 *   @f$0, e_1, \dots, e_D@f$;
 * - quadrilateral: the corners @f$(0,0), (1,0), (1,1), (0,1)@f$ of
 *   @f$[0, 1]^2@f$;
 * - hexahedron: the bottom @f$(0,0,0), (1,0,0), (1,1,0), (0,1,0)@f$, then
 *   the top in the same order at @f$z = 1@f$.
 *
 * The map of a cell takes the reference cell onto it: affine for intervals
 * and simplices, bilinear for quadrilaterals and trilinear for hexahedra.
 * A cell is **positive** when its map keeps orientation: for an interval
 * @f$x_1 > x_0@f$; for a simplex @f$\det(v_1 - v_0, \dots, v_D - v_0) >
 * 0@f$; for a quadrilateral the Jacobian determinant is positive at every
 * corner (the corner determinants of the edges leaving the corner, in the
 * reference order; it is then positive in the whole cell, as it is linear
 * in each reference coordinate); for a hexahedron the Jacobian determinant
 * is positive at the eight corners and at the eight points
 * @f$(1/2 \pm 1/(2\sqrt3))^3@f$ of the two-point Gauss rule (so the
 * measure, their weighted sum, is positive; the determinant may still
 * vanish elsewhere inside). MakeUnstructuredMesh() accepts only
 * meshes whose cells are positive after **orientation repair**: a cell
 * whose determinants are all negative is reordered (intervals @f$(1, 0)@f$,
 * triangles @f$(0, 2, 1)@f$, tetrahedra @f$(0, 1, 3, 2)@f$, quadrilaterals
 * @f$(0, 3, 2, 1)@f$, hexahedra @f$(0, 3, 2, 1, 4, 7, 6, 5)@f$); a cell with
 * a zero determinant (degenerate) or with determinants of both signs (a
 * non-convex quadrilateral, a folded hexahedron) is refused.
 *
 * **Topology.** The entities of dimension @f$0@f$ to @f$D@f$ are the
 * vertices, the edges (@f$D \ge 2@f$), the faces (@f$D = 3@f$) and the
 * cells; the facets are the entities of dimension @f$D - 1@f$ (vertices in
 * 1D, edges in 2D, faces in 3D). Edges and faces are found from the cells'
 * local entities (tables below) and numbered by their sorted vertex lists in
 * lexicographic order, so their numbering does not depend on the order of
 * the cells. A facet lies in one cell (a boundary facet) or two (an
 * interior facet); a facet in three or more cells (non-manifold) and an
 * interior facet that its two cells do not see with opposite orientations
 * (overlapping or folded cells) are refused. A facet's vertices are listed
 * in the order of its first cell (the one of lower index), which orders
 * them so that the facet's normal points out of that cell.
 *
 * Local entities, with each facet listed outward (positive cells):
 *
 * | Cell | Facets | Edges |
 * |---|---|---|
 * | interval | (0), (1) | |
 * | triangle | (1,2), (2,0), (0,1) | the facets |
 * | quadrilateral | (0,1), (1,2), (2,3), (3,0) | the facets |
 * | tetrahedron | (1,2,3), (0,3,2), (0,1,3), (0,2,1) | (0,1), (0,2), (0,3),
 * (1,2), (1,3), (2,3) | | hexahedron | (0,3,2,1), (4,5,6,7), (0,1,5,4),
 * (1,2,6,5), (2,3,7,6), (3,0,4,7) | (0,1), (1,2), (2,3), (3,0), (4,5), (5,6),
 * (6,7), (7,4), (0,4), (1,5), (2,6), (3,7) |
 *
 * Facet @f$j@f$ of a simplex is the one opposite vertex @f$j@f$.
 *
 * Numbers follow the numeric domain of docs/OS.md: a point to locate is
 * refused with kInvalidArgument when a coordinate is not finite or is
 * nonzero of magnitude outside @f$[2^{-500}, 2^{500}]@f$; vertex
 * coordinates are array contents, of which only finiteness is checked.
 * Everything lives on the host.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_MESH_UNSTRUCTURED_MESH_H_
#define IMCE_KERNELS_MESH_UNSTRUCTURED_MESH_H_

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numbers>
#include <span>
#include <utility>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/core/assert.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/mesh/shapes.h"

namespace imce {

/**
 * @brief The type of the cells of an unstructured mesh.
 * @ingroup imce_kernels
 */
enum class CellType : std::uint8_t {
  kInterval,       ///< Two vertices, dimension 1.
  kTriangle,       ///< Three vertices, dimension 2.
  kQuadrilateral,  ///< Four vertices, dimension 2.
  kTetrahedron,    ///< Four vertices, dimension 3.
  kHexahedron,     ///< Eight vertices, dimension 3.
};

/**
 * @brief The dimension of a cell type.
 * @param[in] type The cell type.
 * @return 1, 2 or 3.
 * @ingroup imce_kernels
 */
[[nodiscard]] constexpr std::size_t CellTypeDimension(CellType type) noexcept {
  switch (type) {
    case CellType::kInterval:
      return 1;
    case CellType::kTriangle:
    case CellType::kQuadrilateral:
      return 2;
    case CellType::kTetrahedron:
    case CellType::kHexahedron:
      return 3;
  }
  return 0;
}

/**
 * @brief The number of vertices of a cell type.
 * @param[in] type The cell type.
 * @return 2, 3, 4, 4 or 8.
 * @ingroup imce_kernels
 */
[[nodiscard]] constexpr int CellVertexCount(CellType type) noexcept {
  switch (type) {
    case CellType::kInterval:
      return 2;
    case CellType::kTriangle:
      return 3;
    case CellType::kQuadrilateral:
    case CellType::kTetrahedron:
      return 4;
    case CellType::kHexahedron:
      return 8;
  }
  return 0;
}

/**
 * @brief The number of facets of a cell type.
 * @param[in] type The cell type.
 * @return 2, 3, 4, 4 or 6.
 * @ingroup imce_kernels
 */
[[nodiscard]] constexpr int CellFacetCount(CellType type) noexcept {
  switch (type) {
    case CellType::kInterval:
      return 2;
    case CellType::kTriangle:
      return 3;
    case CellType::kQuadrilateral:
    case CellType::kTetrahedron:
      return 4;
    case CellType::kHexahedron:
      return 6;
  }
  return 0;
}

/**
 * @brief The number of vertices of each facet of a cell type.
 * @param[in] type The cell type.
 * @return 1 (interval), 2 (triangle, quadrilateral), 3 (tetrahedron) or 4
 *   (hexahedron).
 * @ingroup imce_kernels
 */
[[nodiscard]] constexpr int FacetVertexCount(CellType type) noexcept {
  switch (type) {
    case CellType::kInterval:
      return 1;
    case CellType::kTriangle:
    case CellType::kQuadrilateral:
      return 2;
    case CellType::kTetrahedron:
      return 3;
    case CellType::kHexahedron:
      return 4;
  }
  return 0;
}

/**
 * @brief The number of edges of a cell type.
 * @param[in] type The cell type.
 * @return 0 (interval: its edge is the cell), 3, 4, 6 or 12.
 * @ingroup imce_kernels
 */
[[nodiscard]] constexpr int CellEdgeCount(CellType type) noexcept {
  switch (type) {
    case CellType::kInterval:
      return 0;
    case CellType::kTriangle:
      return 3;
    case CellType::kQuadrilateral:
      return 4;
    case CellType::kTetrahedron:
      return 6;
    case CellType::kHexahedron:
      return 12;
  }
  return 0;
}

/**
 * @brief The local vertices of facet `j` of a cell type, outward for a
 *   positive cell (the table of the file comment).
 * @param[in] type The cell type.
 * @param[in] j The facet, below CellFacetCount().
 * @return The local vertices; the first FacetVertexCount() entries count.
 * @ingroup imce_kernels
 */
[[nodiscard]] constexpr std::array<int, 4> CellFacetVertices(CellType type,
                                                             int j) noexcept {
  constexpr std::array<std::array<int, 4>, 2> kInterval{{{0}, {1}}};
  constexpr std::array<std::array<int, 4>, 3> kTriangle{
      {{1, 2}, {2, 0}, {0, 1}}};
  constexpr std::array<std::array<int, 4>, 4> kQuadrilateral{
      {{0, 1}, {1, 2}, {2, 3}, {3, 0}}};
  constexpr std::array<std::array<int, 4>, 4> kTetrahedron{
      {{1, 2, 3}, {0, 3, 2}, {0, 1, 3}, {0, 2, 1}}};
  constexpr std::array<std::array<int, 4>, 6> kHexahedron{{{0, 3, 2, 1},
                                                           {4, 5, 6, 7},
                                                           {0, 1, 5, 4},
                                                           {1, 2, 6, 5},
                                                           {2, 3, 7, 6},
                                                           {3, 0, 4, 7}}};
  const auto k = static_cast<std::size_t>(j);
  switch (type) {
    case CellType::kInterval:
      return kInterval.at(k);
    case CellType::kTriangle:
      return kTriangle.at(k);
    case CellType::kQuadrilateral:
      return kQuadrilateral.at(k);
    case CellType::kTetrahedron:
      return kTetrahedron.at(k);
    case CellType::kHexahedron:
      return kHexahedron.at(k);
  }
  return {};
}

/**
 * @brief The two local vertices of edge `j` of a cell type (the table of
 *   the file comment).
 * @param[in] type The cell type, not an interval.
 * @param[in] j The edge, below CellEdgeCount().
 * @return The local vertices.
 * @ingroup imce_kernels
 */
[[nodiscard]] constexpr std::array<int, 2> CellEdgeVertices(CellType type,
                                                            int j) noexcept {
  constexpr std::array<std::array<int, 2>, 6> kTetrahedron{
      {{0, 1}, {0, 2}, {0, 3}, {1, 2}, {1, 3}, {2, 3}}};
  constexpr std::array<std::array<int, 2>, 12> kHexahedron{{{0, 1},
                                                            {1, 2},
                                                            {2, 3},
                                                            {3, 0},
                                                            {4, 5},
                                                            {5, 6},
                                                            {6, 7},
                                                            {7, 4},
                                                            {0, 4},
                                                            {1, 5},
                                                            {2, 6},
                                                            {3, 7}}};
  const auto k = static_cast<std::size_t>(j);
  switch (type) {
    case CellType::kTriangle:
    case CellType::kQuadrilateral: {
      const std::array<int, 4> f = CellFacetVertices(type, j);
      return {f[0], f[1]};
    }
    case CellType::kTetrahedron:
      return kTetrahedron.at(k);
    case CellType::kHexahedron:
      return kHexahedron.at(k);
    case CellType::kInterval:
      break;
  }
  return {};
}

/**
 * @brief The most vertices and the most cells of an unstructured mesh,
 *   @f$2^{31}@f$ each; more are refused with kShape (also by refinement,
 *   before any allocation).
 * @ingroup imce_kernels
 */
inline constexpr extent_t kMaxMeshEntities = extent_t{1} << 31;

/**
 * @brief The tolerance of point location in reference coordinates,
 *   @f$10^{-12}@f$: a point is in a cell when its reference point is within
 *   it of the reference cell.
 * @ingroup imce_kernels
 */
inline constexpr double kMeshLocateTolerance = 1e-12;

/**
 * @brief What MakeUnstructuredMesh() does with a negative cell.
 * @ingroup imce_kernels
 */
enum class MeshOrientation : std::uint8_t {
  kRepair,           ///< Reorder it so that it is positive.
  kRequirePositive,  ///< Refuse it with kInvalidArgument.
};

/**
 * @brief The cells on either side of a facet.
 * @ingroup imce_kernels
 */
struct FacetCells {
  index_t first = -1;     ///< The cell of lower index.
  int first_local = 0;    ///< The facet's local number in `first`.
  index_t second = -1;    ///< The other cell; -1 for a boundary facet.
  int second_local = -1;  ///< Its local number in `second`; -1 on the boundary.
};

/**
 * @brief Where a point lies in a mesh.
 * @tparam Dim The dimension, 1 to 3.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
struct MeshLocation {
  index_t cell = -1;  ///< The cell.
  /// The point of the reference cell that the cell's map takes to the point.
  GeometryPoint<Dim> reference{};
};

template <std::size_t Dim>
  requires GeometryDimension<Dim>
class UnstructuredMesh;

namespace internal_kernels_unstructured_mesh {

/**
 * The widening of a cell's bounding box in Locate(), relative to its
 * extent: 16 kMeshLocateTolerance. A point whose reference point lies in
 * the reference cell widened by kMeshLocateTolerance is an affine
 * (simplices) or multilinear (tensor cells) combination of the vertices
 * whose negative weights sum to at most @f$(D + 1)\tau@f$ or
 * @f$2^D \tau (1 + \tau)^{D - 1}@f$, both below 9 kMeshLocateTolerance,
 * so it lies in the box widened by that times the extent; the rest covers
 * rounding.
 */
inline constexpr double kLocateSlack = 16 * kMeshLocateTolerance;

/// The smallest and largest nonzero magnitudes of the numeric domain.
inline constexpr double kDomainMin = 0x1p-500;
/// See kDomainMin.
inline constexpr double kDomainMax = 0x1p500;

/**
 * @brief Whether `x` is finite and zero or of magnitude in
 *   @f$[2^{-500}, 2^{500}]@f$.
 * @param[in] x The number.
 * @return True inside the domain.
 */
[[nodiscard]] inline bool InDomain(double x) noexcept {
  const double m = std::fabs(x);
  return m == 0.0 || (m >= kDomainMin && m <= kDomainMax);
}

/**
 * @brief A host array of `T` with its data pointer and size.
 * @tparam T The element type.
 */
template <typename T>
class HostVector {
 public:
  HostVector() noexcept = default;
  HostVector(const HostVector&) = delete;
  HostVector& operator=(const HostVector&) = delete;
  /// Moves; `other` is left empty.
  /// @param[in,out] other The source.
  HostVector(HostVector&& other) noexcept
      : array_(std::move(other.array_)),
        data_(std::exchange(other.data_, nullptr)),
        size_(std::exchange(other.size_, 0)) {}
  /**
   * @brief Moves; `other` is left empty.
   * @param[in,out] other The source.
   * @return This vector.
   */
  HostVector& operator=(HostVector&& other) noexcept {
    if (this != &other) {
      array_ = std::move(other.array_);
      data_ = std::exchange(other.data_, nullptr);
      size_ = std::exchange(other.size_, 0);
    }
    return *this;
  }
  ~HostVector() = default;

  /// @return The size.
  [[nodiscard]] extent_t size() const noexcept { return size_; }
  /// @return The first element.
  [[nodiscard]] T* begin() const noexcept { return data_; }
  /// @return One past the last element.
  [[nodiscard]] T* end() const noexcept {
    return data_ == nullptr ? data_ : data_ + size_;
  }
  /// @param[in] i The index, below size().
  /// @return The element.
  [[nodiscard]] T& operator[](index_t i) const noexcept {
    IMCE_DEBUG_ASSERT_MESSAGE(i >= 0 && i < size_, "index outside a vector");
    return data_[i];
  }
  /// @return The elements.
  [[nodiscard]] std::span<const T> span() const noexcept {
    return data_ == nullptr
               ? std::span<const T>()
               : std::span<const T>(data_, static_cast<std::size_t>(size_));
  }

 private:
  template <typename U>
  friend Result<HostVector<U>> MakeHostVector(extent_t n, U value) noexcept;

  Array<T, 1> array_;
  T* data_ = nullptr;
  extent_t size_ = 0;
};

/**
 * @brief Allocates `n` elements, each set to `value`.
 * @tparam T The element type.
 * @param[in] n The size, at least 0.
 * @param[in] value The initial value.
 * @return The vector, or the failure of the allocation.
 */
template <typename T>
[[nodiscard]] Result<HostVector<T>> MakeHostVector(extent_t n,
                                                   T value) noexcept {
  Result<Extents<1>> extents = MakeExtents(n);
  if (!extents.ok()) {
    return extents.status();
  }
  Result<Array<T, 1>> array = CreateArray<T>(MemorySpace::kHost, *extents);
  if (!array.ok()) {
    return array.status();
  }
  HostVector<T> v;
  v.array_ = std::move(*array);
  v.data_ = v.array_.view().data();
  v.size_ = n;
  std::fill(v.begin(), v.end(), value);
  return v;
}

/**
 * @brief The determinant of the rows (a, b) and (c, d).
 * @param[in] a Row 0, column 0.
 * @param[in] b Row 0, column 1.
 * @param[in] c Row 1, column 0.
 * @param[in] d Row 1, column 1.
 * @return ad - bc.
 */
[[nodiscard]] inline double Det2(double a, double b, double c,
                                 double d) noexcept {
  return (a * d) - (b * c);
}

/**
 * @brief The determinant of the columns `a`, `b`, `c`.
 * @param[in] a Column 0.
 * @param[in] b Column 1.
 * @param[in] c Column 2.
 * @return The determinant.
 */
[[nodiscard]] inline double Det3(const GeometryPoint<3>& a,
                                 const GeometryPoint<3>& b,
                                 const GeometryPoint<3>& c) noexcept {
  return (a[0] * Det2(b[1], c[1], b[2], c[2])) -
         (b[0] * Det2(a[1], c[1], a[2], c[2])) +
         (c[0] * Det2(a[1], b[1], a[2], b[2]));
}

/**
 * @brief The difference `a - b`.
 * @tparam Dim The dimension.
 * @param[in] a A point.
 * @param[in] b Another.
 * @return a - b.
 */
template <std::size_t Dim>
[[nodiscard]] inline GeometryPoint<Dim> Sub(
    const GeometryPoint<Dim>& a, const GeometryPoint<Dim>& b) noexcept {
  GeometryPoint<Dim> d{};
  for (std::size_t k = 0; k < Dim; ++k) {
    d[k] = a[k] - b[k];
  }
  return d;
}

/**
 * @brief The cross product.
 * @param[in] a A vector.
 * @param[in] b Another.
 * @return a x b.
 */
[[nodiscard]] inline GeometryPoint<3> Cross(
    const GeometryPoint<3>& a, const GeometryPoint<3>& b) noexcept {
  return {Det2(a[1], a[2], b[1], b[2]), Det2(a[2], a[0], b[2], b[0]),
          Det2(a[0], a[1], b[0], b[1])};
}

/**
 * @brief The Euclidean norm.
 * @tparam Dim The dimension.
 * @param[in] a A vector.
 * @return |a|.
 */
template <std::size_t Dim>
[[nodiscard]] inline double Length(const GeometryPoint<Dim>& a) noexcept {
  double s = 0.0;
  for (std::size_t k = 0; k < Dim; ++k) {
    s += a[k] * a[k];
  }
  return std::sqrt(s);
}

/**
 * @brief The vertices of a cell, up to eight.
 * @tparam Dim The dimension.
 */
template <std::size_t Dim>
using CellPoints = std::array<GeometryPoint<Dim>, 8>;

/**
 * @brief The determinant of the edges leaving corner `i` of a hexahedron
 *   along its three reference directions.
 * @param[in] p The eight vertices.
 * @param[in] i The corner.
 * @return The corner determinant, positive for a positive hexahedron.
 */
[[nodiscard]] inline double HexCornerDet(const CellPoints<3>& p,
                                         int i) noexcept {
  // Neighbours of each corner along x, y and z in right-handed order.
  constexpr std::array<std::array<int, 3>, 8> kNext{{{1, 3, 4},
                                                     {2, 0, 5},
                                                     {3, 1, 6},
                                                     {0, 2, 7},
                                                     {7, 5, 0},
                                                     {4, 6, 1},
                                                     {5, 7, 2},
                                                     {6, 4, 3}}};
  const std::array<int, 3>& n = kNext.at(static_cast<std::size_t>(i));
  const GeometryPoint<3>& o = p.at(static_cast<std::size_t>(i));
  return Det3(Sub(p.at(static_cast<std::size_t>(n[0])), o),
              Sub(p.at(static_cast<std::size_t>(n[1])), o),
              Sub(p.at(static_cast<std::size_t>(n[2])), o));
}

/**
 * @brief The corner determinant of a quadrilateral at corner `i`.
 * @param[in] p The four vertices.
 * @param[in] i The corner.
 * @return The determinant of the edges to the next and previous corners.
 */
[[nodiscard]] inline double QuadCornerDet(const CellPoints<2>& p,
                                          int i) noexcept {
  const auto c = static_cast<std::size_t>(i);
  const GeometryPoint<2> a = Sub(p.at((c + 1) % 4), p.at(c));
  const GeometryPoint<2> b = Sub(p.at((c + 3) % 4), p.at(c));
  return Det2(a[0], b[0], a[1], b[1]);
}

template <std::size_t Dim>
[[nodiscard]] GeometryPoint<Dim> CellMap(
    CellType type, const CellPoints<Dim>& p, const GeometryPoint<Dim>& xi,
    std::array<GeometryPoint<Dim>, Dim>& jacobian) noexcept;

/**
 * @brief The Jacobian determinant of a hexahedron at Gauss point `i` of
 *   the two-point rule per axis.
 * @param[in] p The eight vertices.
 * @param[in] i The point, 0 to 7 (bit k selects the upper point on axis k).
 * @return The determinant.
 */
[[nodiscard]] inline double HexGaussDet(const CellPoints<3>& p,
                                        int i) noexcept {
  const double g = 0.5 / std::numbers::sqrt3;
  GeometryPoint<3> xi{};
  for (std::size_t k = 0; k < 3; ++k) {
    xi.at(k) = ((i >> k) & 1) != 0 ? 0.5 + g : 0.5 - g;
  }
  std::array<GeometryPoint<3>, 3> jac{};
  (void)CellMap<3>(CellType::kHexahedron, p, xi, jac);
  return Det3(jac[0], jac[1], jac[2]);
}

/**
 * @brief The sign of a cell: +1 positive, -1 negative (every determinant
 *   negative), 0 degenerate or of mixed signs.
 * @param[in] type The cell type, of dimension `Dim`.
 * @param[in] p Its vertices.
 * @return The sign.
 */
template <std::size_t Dim>
[[nodiscard]] int CellSign(CellType type, const CellPoints<Dim>& p) noexcept {
  int positive = 0;
  int negative = 0;
  const auto count = [&](double d) {
    positive += d > 0.0 ? 1 : 0;
    negative += d < 0.0 ? 1 : 0;
  };
  int needed = 1;
  if constexpr (Dim == 1) {
    count(p[1][0] - p[0][0]);
  } else if constexpr (Dim == 2) {
    if (type == CellType::kTriangle) {
      const GeometryPoint<2> a = Sub(p[1], p[0]);
      const GeometryPoint<2> b = Sub(p[2], p[0]);
      count(Det2(a[0], b[0], a[1], b[1]));
    } else {
      needed = 4;
      for (int i = 0; i < 4; ++i) {
        count(QuadCornerDet(p, i));
      }
    }
  } else {
    if (type == CellType::kTetrahedron) {
      count(Det3(Sub(p[1], p[0]), Sub(p[2], p[0]), Sub(p[3], p[0])));
    } else {
      needed = 16;
      for (int i = 0; i < 8; ++i) {
        count(HexCornerDet(p, i));
        count(HexGaussDet(p, i));
      }
    }
  }
  if (positive == needed) {
    return 1;
  }
  return negative == needed ? -1 : 0;
}

/**
 * @brief The order that makes a negative cell positive.
 * @param[in] type The cell type.
 * @return The new local order: new vertex k is old vertex result[k].
 */
[[nodiscard]] constexpr std::array<int, 8> RepairOrder(CellType type) noexcept {
  switch (type) {
    case CellType::kInterval:
      return {1, 0};
    case CellType::kTriangle:
      return {0, 2, 1};
    case CellType::kQuadrilateral:
      return {0, 3, 2, 1};
    case CellType::kTetrahedron:
      return {0, 1, 3, 2};
    case CellType::kHexahedron:
      return {0, 3, 2, 1, 4, 7, 6, 5};
  }
  return {};
}

/**
 * @brief The map of a cell at a reference point and its Jacobian.
 * @param[in] type The cell type.
 * @param[in] p The vertices.
 * @param[in] xi The reference point.
 * @param[out] jacobian Column k is the derivative along reference axis k.
 * @return The image of `xi`.
 */
template <std::size_t Dim>
[[nodiscard]] GeometryPoint<Dim> CellMap(
    CellType type, const CellPoints<Dim>& p, const GeometryPoint<Dim>& xi,
    std::array<GeometryPoint<Dim>, Dim>& jacobian) noexcept {
  GeometryPoint<Dim> x = p[0];
  if (type == CellType::kInterval || type == CellType::kTriangle ||
      type == CellType::kTetrahedron) {
    for (std::size_t k = 0; k < Dim; ++k) {
      jacobian.at(k) = Sub(p.at(k + 1), p[0]);
      for (std::size_t r = 0; r < Dim; ++r) {
        x[r] += xi[k] * jacobian.at(k)[r];
      }
    }
    return x;
  }
  // Tensor cells: corner c has reference coordinates from its index bits
  // (quadrilateral corners 0, 1, 3, 2 and hexahedron corners likewise per
  // layer, as the reference order goes round each face).
  constexpr std::array<std::array<int, 3>, 8> kCorner{{{0, 0, 0},
                                                       {1, 0, 0},
                                                       {1, 1, 0},
                                                       {0, 1, 0},
                                                       {0, 0, 1},
                                                       {1, 0, 1},
                                                       {1, 1, 1},
                                                       {0, 1, 1}}};
  const int corners = Dim == 2 ? 4 : 8;
  x = GeometryPoint<Dim>{};
  for (std::size_t k = 0; k < Dim; ++k) {
    jacobian.at(k) = GeometryPoint<Dim>{};
  }
  for (int c = 0; c < corners; ++c) {
    const std::array<int, 3>& b = kCorner.at(static_cast<std::size_t>(c));
    std::array<double, Dim> f{};
    std::array<double, Dim> df{};
    for (std::size_t k = 0; k < Dim; ++k) {
      f.at(k) = b.at(k) == 1 ? xi[k] : 1.0 - xi[k];
      df.at(k) = b.at(k) == 1 ? 1.0 : -1.0;
    }
    double w = 1.0;
    for (std::size_t k = 0; k < Dim; ++k) {
      w *= f.at(k);
    }
    for (std::size_t r = 0; r < Dim; ++r) {
      x[r] += w * p.at(static_cast<std::size_t>(c))[r];
    }
    for (std::size_t k = 0; k < Dim; ++k) {
      double dw = df.at(k);
      for (std::size_t m = 0; m < Dim; ++m) {
        dw *= m == k ? 1.0 : f.at(m);
      }
      for (std::size_t r = 0; r < Dim; ++r) {
        jacobian.at(k)[r] += dw * p.at(static_cast<std::size_t>(c))[r];
      }
    }
  }
  return x;
}

/**
 * @brief Solves @f$J y = r@f$ by Cramer's rule.
 * @param[in] j The columns of @f$J@f$.
 * @param[in] r The right-hand side.
 * @param[out] y The solution.
 * @return False when the determinant is zero or not finite.
 */
template <std::size_t Dim>
[[nodiscard]] bool SolveSmall(const std::array<GeometryPoint<Dim>, Dim>& j,
                              const GeometryPoint<Dim>& r,
                              GeometryPoint<Dim>& y) noexcept {
  if constexpr (Dim == 1) {
    if (!(j[0][0] != 0.0) || !std::isfinite(j[0][0])) {
      return false;
    }
    y[0] = r[0] / j[0][0];
  } else if constexpr (Dim == 2) {
    const double d = Det2(j[0][0], j[1][0], j[0][1], j[1][1]);
    if (!(d != 0.0) || !std::isfinite(d)) {
      return false;
    }
    y[0] = Det2(r[0], j[1][0], r[1], j[1][1]) / d;
    y[1] = Det2(j[0][0], r[0], j[0][1], r[1]) / d;
  } else {
    const double d = Det3(j[0], j[1], j[2]);
    if (!(d != 0.0) || !std::isfinite(d)) {
      return false;
    }
    y[0] = Det3(r, j[1], j[2]) / d;
    y[1] = Det3(j[0], r, j[2]) / d;
    y[2] = Det3(j[0], j[1], r) / d;
  }
  return true;
}

/**
 * @brief Whether a reference point lies in the reference cell, within
 *   kMeshLocateTolerance.
 * @param[in] type The cell type.
 * @param[in] xi The reference point.
 * @return True inside.
 */
template <std::size_t Dim>
[[nodiscard]] bool InReference(CellType type,
                               const GeometryPoint<Dim>& xi) noexcept {
  const double t = kMeshLocateTolerance;
  double sum = 0.0;
  for (std::size_t k = 0; k < Dim; ++k) {
    if (!(xi[k] >= -t)) {
      return false;
    }
    sum += xi[k];
    const bool tensor = type == CellType::kQuadrilateral ||
                        type == CellType::kHexahedron ||
                        type == CellType::kInterval;
    if (tensor && !(xi[k] <= 1.0 + t)) {
      return false;
    }
  }
  if (type == CellType::kTriangle || type == CellType::kTetrahedron) {
    return sum <= 1.0 + t;
  }
  return true;
}

/**
 * @brief Newton's method for the reference point of `x` in a tensor cell
 *   from `start` (at most 50 steps, converged when a step is below
 *   @f$10^{-14}@f$ in every reference coordinate).
 * @param[in] type kQuadrilateral or kHexahedron.
 * @param[in] p The vertices.
 * @param[in] x The point.
 * @param[in] start The first iterate.
 * @param[out] xi The reference point.
 * @return False when the iteration does not converge or a Jacobian is
 *   singular.
 */
template <std::size_t Dim>
[[nodiscard]] bool Newton(CellType type, const CellPoints<Dim>& p,
                          const GeometryPoint<Dim>& x,
                          const GeometryPoint<Dim>& start,
                          GeometryPoint<Dim>& xi) noexcept {
  std::array<GeometryPoint<Dim>, Dim> jac{};
  xi = start;
  constexpr int kSteps = 50;
  constexpr double kStep = 1e-14;
  for (int s = 0; s < kSteps; ++s) {
    const GeometryPoint<Dim> y = CellMap(type, p, xi, jac);
    GeometryPoint<Dim> step{};
    if (!SolveSmall(jac, Sub(y, x), step)) {
      return false;
    }
    double largest = 0.0;
    for (std::size_t k = 0; k < Dim; ++k) {
      xi[k] -= step[k];
      largest = std::fmax(largest, std::fabs(step[k]));
    }
    if (!std::isfinite(largest)) {
      return false;
    }
    if (largest <= kStep) {
      return true;
    }
  }
  return false;
}

/// The subcells per axis whose centres start Newton's method again.
inline constexpr int kNewtonSubcells = 4;

/**
 * @brief Whether the bounding box of the corner images of a subcell of a
 *   tensor cell, widened by `slack`, holds `x`. The image of a subcell
 *   lies in the convex hull of its corner images (the map is multilinear
 *   on it), so a point of the cell passes for the subcell holding its
 *   reference point.
 * @param[in] type kQuadrilateral or kHexahedron.
 * @param[in] p The vertices.
 * @param[in] x The point.
 * @param[in] lower The subcell's lower reference corner.
 * @param[in] slack The widening.
 * @return Whether the box holds the point.
 */
template <std::size_t Dim>
[[nodiscard]] bool SubcellHolds(CellType type, const CellPoints<Dim>& p,
                                const GeometryPoint<Dim>& x,
                                const GeometryPoint<Dim>& lower,
                                double slack) noexcept {
  constexpr double kWidth = 1.0 / kNewtonSubcells;
  std::array<GeometryPoint<Dim>, Dim> jac{};
  GeometryPoint<Dim> lo{};
  GeometryPoint<Dim> hi{};
  for (int c = 0; c < (1 << Dim); ++c) {
    GeometryPoint<Dim> xi = lower;
    for (std::size_t k = 0; k < Dim; ++k) {
      xi[k] += ((c >> k) & 1) != 0 ? kWidth : 0.0;
    }
    const GeometryPoint<Dim> y = CellMap(type, p, xi, jac);
    for (std::size_t k = 0; k < Dim; ++k) {
      lo[k] = c == 0 ? y[k] : std::fmin(lo[k], y[k]);
      hi[k] = c == 0 ? y[k] : std::fmax(hi[k], y[k]);
    }
  }
  for (std::size_t k = 0; k < Dim; ++k) {
    if (!(x[k] >= lo[k] - slack && x[k] <= hi[k] + slack)) {
      return false;
    }
  }
  return true;
}

/**
 * @brief The reference point of `x` in a cell: the affine inverse for
 *   intervals and simplices; for tensor cells Newton() from the centre,
 *   then, until a start converges into the reference cell (within
 *   kMeshLocateTolerance), from the centre of each of the
 *   kNewtonSubcells^D subcells (axis 0 fastest) for which SubcellHolds()
 *   with `slack`.
 * @param[in] type The cell type.
 * @param[in] p The vertices.
 * @param[in] x The point.
 * @param[in] slack The widening of the subcell boxes.
 * @param[out] xi The reference point.
 * @return False when no start gives a reference point in the reference
 *   cell (tensor cells) or the affine map is singular.
 */
template <std::size_t Dim>
[[nodiscard]] bool ReferencePoint(CellType type, const CellPoints<Dim>& p,
                                  const GeometryPoint<Dim>& x, double slack,
                                  GeometryPoint<Dim>& xi) noexcept {
  const bool tensor =
      type == CellType::kQuadrilateral || type == CellType::kHexahedron;
  if (!tensor) {
    std::array<GeometryPoint<Dim>, Dim> jac{};
    xi = GeometryPoint<Dim>{};
    (void)CellMap(type, p, xi, jac);
    return SolveSmall(jac, Sub(x, p[0]), xi) && InReference(type, xi);
  }
  GeometryPoint<Dim> start{};
  start.fill(0.5);
  if (Newton(type, p, x, start, xi) && InReference(type, xi)) {
    return true;
  }
  constexpr int kN = kNewtonSubcells;
  int total = 1;
  for (std::size_t k = 0; k < Dim; ++k) {
    total *= kN;
  }
  for (int s = 0; s < total; ++s) {
    GeometryPoint<Dim> lower{};
    int rest = s;
    for (std::size_t k = 0; k < Dim; ++k) {
      lower[k] = static_cast<double>(rest % kN) / kN;
      rest /= kN;
    }
    if (!SubcellHolds(type, p, x, lower, slack)) {
      continue;
    }
    for (std::size_t k = 0; k < Dim; ++k) {
      start[k] = lower[k] + (0.5 / kN);
    }
    if (Newton(type, p, x, start, xi) && InReference(type, xi)) {
      return true;
    }
  }
  return false;
}

/**
 * @brief Whether `b` is `a` reversed (an edge) or reversed up to a
 *   rotation (a triangle or quadrilateral): the orientation a second cell
 *   must give a shared facet.
 * @param[in] a The facet in one cell.
 * @param[in] b The facet in the other.
 * @param[in] n The number of vertices, 2 to 4.
 * @return True when they are opposite.
 */
[[nodiscard]] inline bool Opposite(const std::array<index_t, 4>& a,
                                   const std::array<index_t, 4>& b,
                                   int n) noexcept {
  if (n == 2) {
    // An edge has no rotations: its reversal is the only opposite order.
    return a[0] == b[1] && a[1] == b[0];
  }
  const auto m = static_cast<std::size_t>(n);
  for (std::size_t shift = 0; shift < m; ++shift) {
    bool same = true;
    for (std::size_t k = 0; k < m && same; ++k) {
      same = a.at(k) == b.at((shift + m - k) % m);
    }
    if (same) {
      return true;
    }
  }
  return false;
}

/// Builds UnstructuredMesh values (the factory and the refinement).
template <std::size_t Dim>
struct MeshAccess;

}  // namespace internal_kernels_unstructured_mesh

/**
 * @brief An unstructured mesh of one cell type with its topology.
 *
 * Made by MakeUnstructuredMesh() (and by the readers, generators and
 * RefineUniformly(), which go through it). Move-only; a default-constructed
 * or moved-from mesh has no vertices and no cells. Accessors check their
 * indices in debug builds only.
 * @tparam Dim The dimension, 1 to 3.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
class UnstructuredMesh {
  template <typename T>
  using Vec = internal_kernels_unstructured_mesh::HostVector<T>;

 public:
  /// An empty mesh.
  UnstructuredMesh() noexcept = default;
  /// Not copyable: a mesh owns its arrays.
  UnstructuredMesh(const UnstructuredMesh&) = delete;
  /// Not copyable: a mesh owns its arrays.
  /// @return Never returns.
  UnstructuredMesh& operator=(const UnstructuredMesh&) = delete;
  /// Takes over `other`, which is left empty.
  /// @param[in,out] other The mesh to move from.
  UnstructuredMesh(UnstructuredMesh&& other) noexcept {
    *this = std::move(other);
  }
  /// Takes over `other`, which is left empty; moving a mesh onto itself
  /// changes nothing.
  /// @param[in,out] other The mesh to move from.
  /// @return `*this`.
  UnstructuredMesh& operator=(UnstructuredMesh&& other) noexcept {
    if (this != &other) {
      type_ = std::exchange(other.type_, CellType::kInterval);
      cells_ = std::exchange(other.cells_, 0);
      facets_ = std::exchange(other.facets_, 0);
      edges_ = std::exchange(other.edges_, 0);
      repaired_ = std::exchange(other.repaired_, 0);
      coordinates_ = std::move(other.coordinates_);
      connectivity_ = std::move(other.connectivity_);
      cell_facets_ = std::move(other.cell_facets_);
      facet_cells_ = std::move(other.facet_cells_);
      cell_edges_ = std::move(other.cell_edges_);
      edge_vertices_ = std::move(other.edge_vertices_);
      boundary_ = std::move(other.boundary_);
      vertex_offsets_ = std::move(other.vertex_offsets_);
      vertex_cells_ = std::move(other.vertex_cells_);
    }
    return *this;
  }
  /// Frees the arrays.
  ~UnstructuredMesh() = default;

  /// @return The dimension.
  [[nodiscard]] static constexpr std::size_t dimension() noexcept {
    return Dim;
  }
  /// @return The cell type.
  [[nodiscard]] CellType cell_type() const noexcept { return type_; }
  /// @return The number of vertices.
  [[nodiscard]] extent_t vertex_count() const noexcept {
    return coordinates_.size() / static_cast<extent_t>(Dim);
  }
  /// @return The number of cells.
  [[nodiscard]] extent_t cell_count() const noexcept { return cells_; }
  /// @return The number of facets (entities of dimension @f$D - 1@f$).
  [[nodiscard]] extent_t facet_count() const noexcept { return facets_; }
  /// @return The number of edges: 0 in 1D, the facets in 2D.
  [[nodiscard]] extent_t edge_count() const noexcept {
    return Dim == 2 ? facets_ : edges_;
  }
  /// @return The number of cells MakeUnstructuredMesh() reordered.
  [[nodiscard]] extent_t repaired_cells() const noexcept { return repaired_; }

  /**
   * @brief A vertex.
   * @param[in] v The vertex, below vertex_count().
   * @return Its coordinates.
   */
  [[nodiscard]] GeometryPoint<Dim> Vertex(index_t v) const noexcept {
    GeometryPoint<Dim> p{};
    for (std::size_t k = 0; k < Dim; ++k) {
      p[k] = coordinates_[(v * static_cast<index_t>(Dim)) +
                          static_cast<index_t>(k)];
    }
    return p;
  }
  /**
   * @brief A vertex of a cell, in the reference order.
   * @param[in] c The cell, below cell_count().
   * @param[in] j The local vertex, below CellVertexCount().
   * @return The vertex.
   */
  [[nodiscard]] index_t CellVertex(index_t c, int j) const noexcept {
    return connectivity_[(c * CellVertexCount(type_)) + j];
  }
  /**
   * @brief A facet of a cell.
   * @param[in] c The cell.
   * @param[in] j The local facet, below CellFacetCount().
   * @return The facet.
   */
  [[nodiscard]] index_t CellFacet(index_t c, int j) const noexcept {
    return cell_facets_[(c * CellFacetCount(type_)) + j];
  }
  /**
   * @brief An edge of a cell (in 2D the facet of the same local number).
   * @param[in] c The cell.
   * @param[in] j The local edge, below CellEdgeCount().
   * @return The edge.
   */
  [[nodiscard]] index_t CellEdge(index_t c, int j) const noexcept
    requires(Dim >= 2)
  {
    if constexpr (Dim == 2) {
      return CellFacet(c, j);
    } else {
      return cell_edges_[(c * CellEdgeCount(type_)) + j];
    }
  }
  /**
   * @brief The cells on either side of a facet.
   * @param[in] f The facet, below facet_count().
   * @return The cells and local numbers.
   */
  [[nodiscard]] FacetCells Facet(index_t f) const noexcept {
    const index_t a = facet_cells_[2 * f];
    const index_t b = facet_cells_[(2 * f) + 1];
    const int m = CellFacetCount(type_);
    FacetCells r;
    r.first = a / m;
    r.first_local = static_cast<int>(a % m);
    if (b >= 0) {
      r.second = b / m;
      r.second_local = static_cast<int>(b % m);
    }
    return r;
  }
  /**
   * @brief A vertex of a facet, in the outward order of its first cell.
   * @param[in] f The facet.
   * @param[in] j The local vertex, below FacetVertexCount().
   * @return The vertex.
   */
  [[nodiscard]] index_t FacetVertex(index_t f, int j) const noexcept {
    const FacetCells fc = Facet(f);
    const std::array<int, 4> local = CellFacetVertices(type_, fc.first_local);
    return CellVertex(fc.first, local.at(static_cast<std::size_t>(j)));
  }
  /**
   * @brief A vertex of an edge, the lower one first.
   * @param[in] e The edge, below edge_count().
   * @param[in] j 0 or 1.
   * @return The vertex.
   */
  [[nodiscard]] index_t EdgeVertex(index_t e, int j) const noexcept
    requires(Dim >= 2)
  {
    return edge_vertices_[(2 * e) + j];
  }
  /**
   * @brief Whether a facet lies in one cell only.
   * @param[in] f The facet.
   * @return True on the boundary.
   */
  [[nodiscard]] bool BoundaryFacet(index_t f) const noexcept {
    return facet_cells_[(2 * f) + 1] < 0;
  }
  /**
   * @brief The neighbour of a cell across a local facet.
   * @param[in] c The cell.
   * @param[in] j The local facet.
   * @return The other cell, or -1 across a boundary facet.
   */
  [[nodiscard]] index_t Neighbour(index_t c, int j) const noexcept {
    const FacetCells fc = Facet(CellFacet(c, j));
    return fc.first == c && fc.first_local == j ? fc.second : fc.first;
  }
  /// @return The boundary facets in increasing order.
  [[nodiscard]] std::span<const index_t> BoundaryFacets() const noexcept {
    return boundary_.span();
  }
  /**
   * @brief The cells that contain a vertex.
   * @param[in] v The vertex.
   * @return Them, in increasing order.
   */
  [[nodiscard]] std::span<const index_t> VertexCells(index_t v) const noexcept {
    const std::span<const index_t> all = vertex_cells_.span();
    const auto lo = static_cast<std::size_t>(vertex_offsets_[v]);
    const auto hi = static_cast<std::size_t>(vertex_offsets_[v + 1]);
    return all.subspan(lo, hi - lo);
  }

  /**
   * @brief The measure of a cell: length, area or volume (for a
   *   hexahedron the integral of its Jacobian determinant by the
   *   two-point Gauss rule per axis, exact for the trilinear map).
   * @param[in] c The cell.
   * @return The measure, positive (for a hexahedron a sum of the positive
   *   determinants at the Gauss points).
   */
  [[nodiscard]] double CellMeasure(index_t c) const noexcept;
  /**
   * @brief The vertex average of a cell.
   * @param[in] c The cell.
   * @return The mean of its vertices, summed in local order.
   */
  [[nodiscard]] GeometryPoint<Dim> CellCentroid(index_t c) const noexcept {
    const int n = CellVertexCount(type_);
    GeometryPoint<Dim> s{};
    for (int j = 0; j < n; ++j) {
      const GeometryPoint<Dim> p = Vertex(CellVertex(c, j));
      for (std::size_t k = 0; k < Dim; ++k) {
        s[k] += p[k];
      }
    }
    for (std::size_t k = 0; k < Dim; ++k) {
      s[k] /= n;
    }
    return s;
  }
  /**
   * @brief The area vector of a facet, out of its first cell: in 1D
   *   @f$\mp 1@f$ (local facet 0 or 1); in 2D the edge @f$(a, b)@f$ rotated,
   *   @f$(b_y - a_y, a_x - b_x)@f$; in 3D @f$(b - a) \times (c - a) / 2@f$
   *   for a triangle and @f$(c - a) \times (d - b) / 2@f$ for a
   *   quadrilateral @f$(a, b, c, d)@f$.
   * @param[in] f The facet.
   * @return The vector; its length is the facet's measure for a planar
   *   facet (1 in 1D; for a warped quadrilateral face it is the length of
   *   the integral of its normal, not its area).
   */
  [[nodiscard]] GeometryPoint<Dim> FacetAreaVector(index_t f) const noexcept;

  /**
   * @brief The cell containing a point and the point's reference
   *   coordinates in it: the cell of lowest index whose bounding box,
   *   widened by 16 kMeshLocateTolerance times its extent per axis (which
   *   holds every point whose reference point is in the reference cell
   *   within kMeshLocateTolerance), holds the point and for which the
   *   inverse map takes it into the reference cell within
   *   kMeshLocateTolerance: the affine inverse for intervals and
   *   simplices; for quadrilaterals and hexahedra Newton's method from the
   *   centre and then from subcell centres (see ReferencePoint() in the
   *   internal namespace). For tensor cells Newton's method is not proven
   *   to converge, so a point of a strongly distorted cell can be missed;
   *   the tests show the cases they name. A search over the cells.
   * @param[in] x The point.
   * @return The location; kInvalidArgument for a coordinate outside the
   *   numeric domain, kIndex for a point in no cell.
   */
  [[nodiscard]] Result<MeshLocation<Dim>> Locate(
      const GeometryPoint<Dim>& x) const noexcept;

 private:
  friend struct internal_kernels_unstructured_mesh::MeshAccess<Dim>;

  [[nodiscard]] internal_kernels_unstructured_mesh::CellPoints<Dim> Points(
      index_t c) const noexcept {
    internal_kernels_unstructured_mesh::CellPoints<Dim> p{};
    for (int j = 0; j < CellVertexCount(type_); ++j) {
      p.at(static_cast<std::size_t>(j)) = Vertex(CellVertex(c, j));
    }
    return p;
  }

  CellType type_ = CellType::kInterval;
  extent_t cells_ = 0;
  extent_t facets_ = 0;
  extent_t edges_ = 0;
  extent_t repaired_ = 0;
  Vec<double> coordinates_;
  Vec<index_t> connectivity_;
  Vec<index_t> cell_facets_;
  Vec<index_t> facet_cells_;    // two per facet: cell * m + local, or -1
  Vec<index_t> cell_edges_;     // 3D only
  Vec<index_t> edge_vertices_;  // 2D and 3D
  Vec<index_t> boundary_;
  Vec<index_t> vertex_offsets_;
  Vec<index_t> vertex_cells_;
};

template <std::size_t Dim>
  requires GeometryDimension<Dim>
double UnstructuredMesh<Dim>::CellMeasure(index_t c) const noexcept {
  namespace detail = internal_kernels_unstructured_mesh;
  const detail::CellPoints<Dim> p = Points(c);
  if constexpr (Dim == 1) {
    return p[1][0] - p[0][0];
  } else if constexpr (Dim == 2) {
    if (type_ == CellType::kTriangle) {
      const GeometryPoint<2> a = detail::Sub(p[1], p[0]);
      const GeometryPoint<2> b = detail::Sub(p[2], p[0]);
      return 0.5 * detail::Det2(a[0], b[0], a[1], b[1]);
    }
    const GeometryPoint<2> a = detail::Sub(p[2], p[0]);
    const GeometryPoint<2> b = detail::Sub(p[3], p[1]);
    return 0.5 * detail::Det2(a[0], b[0], a[1], b[1]);
  } else {
    if (type_ == CellType::kTetrahedron) {
      return detail::Det3(detail::Sub(p[1], p[0]), detail::Sub(p[2], p[0]),
                          detail::Sub(p[3], p[0])) /
             6.0;
    }
    // The same determinants MakeUnstructuredMesh() checked positive (point i
    // has bit k set for the upper point on axis k).
    double v = 0.0;
    for (int i = 0; i < 8; ++i) {
      v += detail::HexGaussDet(p, i);
    }
    return v / 8.0;
  }
}

template <std::size_t Dim>
  requires GeometryDimension<Dim>
GeometryPoint<Dim> UnstructuredMesh<Dim>::FacetAreaVector(
    index_t f) const noexcept {
  namespace detail = internal_kernels_unstructured_mesh;
  GeometryPoint<Dim> n{};
  if constexpr (Dim == 1) {
    n[0] = Facet(f).first_local == 0 ? -1.0 : 1.0;
  } else if constexpr (Dim == 2) {
    const GeometryPoint<2> a = Vertex(FacetVertex(f, 0));
    const GeometryPoint<2> b = Vertex(FacetVertex(f, 1));
    n = {b[1] - a[1], a[0] - b[0]};
  } else {
    const GeometryPoint<3> a = Vertex(FacetVertex(f, 0));
    const GeometryPoint<3> b = Vertex(FacetVertex(f, 1));
    const GeometryPoint<3> c = Vertex(FacetVertex(f, 2));
    GeometryPoint<3> cr{};
    if (type_ == CellType::kTetrahedron) {
      cr = detail::Cross(detail::Sub(b, a), detail::Sub(c, a));
    } else {
      const GeometryPoint<3> d = Vertex(FacetVertex(f, 3));
      cr = detail::Cross(detail::Sub(c, a), detail::Sub(d, b));
    }
    n = {0.5 * cr[0], 0.5 * cr[1], 0.5 * cr[2]};
  }
  return n;
}

template <std::size_t Dim>
  requires GeometryDimension<Dim>
Result<MeshLocation<Dim>> UnstructuredMesh<Dim>::Locate(
    const GeometryPoint<Dim>& x) const noexcept {
  namespace detail = internal_kernels_unstructured_mesh;
  for (std::size_t k = 0; k < Dim; ++k) {
    if (!std::isfinite(x[k]) || !detail::InDomain(x[k])) {
      return Status(ErrorCode::kInvalidArgument,
                    "a coordinate is outside the numeric domain");
    }
  }
  const int n = CellVertexCount(type_);
  for (index_t c = 0; c < cells_; ++c) {
    const detail::CellPoints<Dim> p = Points(c);
    bool inside = true;
    double extent = 0.0;
    for (std::size_t k = 0; k < Dim && inside; ++k) {
      double lo = p[0][k];
      double hi = p[0][k];
      for (int j = 1; j < n; ++j) {
        lo = std::fmin(lo, p.at(static_cast<std::size_t>(j))[k]);
        hi = std::fmax(hi, p.at(static_cast<std::size_t>(j))[k]);
      }
      extent = std::fmax(extent, hi - lo);
      const double slack = detail::kLocateSlack * (hi - lo);
      inside = x[k] >= lo - slack && x[k] <= hi + slack;
    }
    if (!inside) {
      continue;
    }
    MeshLocation<Dim> location;
    if (detail::ReferencePoint(type_, p, x, detail::kLocateSlack * extent,
                               location.reference)) {
      location.cell = c;
      return location;
    }
  }
  return Status(ErrorCode::kIndex, "the point is in no cell of the mesh");
}

namespace internal_kernels_unstructured_mesh {

/**
 * @brief Checks the sizes and the vertex lists of a mesh's input.
 * @param[in] type The cell type.
 * @param[in] coordinates The vertex coordinates.
 * @param[in] connectivity The cells' vertices.
 * @return OK or the refusal MakeUnstructuredMesh() documents.
 */
template <std::size_t Dim>
[[nodiscard]] Status CheckInput(
    CellType type, std::span<const double> coordinates,
    std::span<const index_t> connectivity) noexcept {
  if (CellTypeDimension(type) != Dim) {
    return Status(ErrorCode::kInvalidArgument,
                  "the cell type is not of the mesh's dimension");
  }
  const auto k = static_cast<std::size_t>(CellVertexCount(type));
  if (coordinates.size() % Dim != 0 || connectivity.size() % k != 0) {
    return Status(ErrorCode::kShape,
                  "an array is not a whole number of vertices or cells");
  }
  const std::size_t nv = coordinates.size() / Dim;
  const std::size_t nc = connectivity.size() / k;
  const auto cap = static_cast<std::size_t>(kMaxMeshEntities);
  if (nv < 1 || nc < 1 || nv > cap || nc > cap) {
    return Status(ErrorCode::kShape,
                  "a mesh needs 1 to 2^31 vertices and cells");
  }
  for (const double x : coordinates) {
    if (!std::isfinite(x)) {
      return Status(ErrorCode::kInvalidArgument,
                    "a vertex coordinate is not finite");
    }
  }
  for (std::size_t c = 0; c < nc; ++c) {
    for (std::size_t j = 0; j < k; ++j) {
      const index_t v = connectivity[(c * k) + j];
      if (v < 0 || static_cast<std::size_t>(v) >= nv) {
        return Status(ErrorCode::kIndex, "a cell names a missing vertex");
      }
      for (std::size_t i = 0; i < j; ++i) {
        if (connectivity[(c * k) + i] == v) {
          return Status(ErrorCode::kInvalidArgument,
                        "a cell names a vertex twice");
        }
      }
    }
  }
  return Status::Ok();
}

/**
 * @brief A local entity of a cell, for sorting: its sorted vertices and
 *   where it came from.
 */
struct EntityKey {
  std::array<index_t, 4> sorted;  ///< Ascending; unused entries -1.
  index_t origin;  ///< cell * (entities per cell) + local number.
};

/**
 * @brief Lexicographic order by sorted vertices, then origin.
 * @param[in] a A key.
 * @param[in] b Another.
 * @return Whether `a` comes first.
 */
[[nodiscard]] inline bool KeyLess(const EntityKey& a,
                                  const EntityKey& b) noexcept {
  if (a.sorted != b.sorted) {
    return a.sorted < b.sorted;
  }
  return a.origin < b.origin;
}

/**
 * @brief Builds the topology of an UnstructuredMesh.
 * @tparam Dim The dimension.
 */
template <std::size_t Dim>
struct MeshAccess {
  using Mesh = UnstructuredMesh<Dim>;  ///< The mesh type.

  /**
   * @brief Copies the input and repairs the orientation
   *   (see MakeUnstructuredMesh()).
   * @param[out] m The mesh.
   * @param[in] type The cell type.
   * @param[in] coordinates The vertex coordinates.
   * @param[in] connectivity The cell vertices.
   * @param[in] orientation Repair or refuse inverted cells.
   * @return OK or the refusal.
   */
  [[nodiscard]] static Status Fill(Mesh& m, CellType type,
                                   std::span<const double> coordinates,
                                   std::span<const index_t> connectivity,
                                   MeshOrientation orientation) noexcept {
    const extent_t k = CellVertexCount(type);
    const auto nc = static_cast<extent_t>(connectivity.size()) / k;
    Result<HostVector<double>> xs =
        MakeHostVector<double>(static_cast<extent_t>(coordinates.size()), 0.0);
    Result<HostVector<index_t>> cs = MakeHostVector<index_t>(nc * k, index_t{});
    if (!xs.ok() || !cs.ok()) {
      return xs.ok() ? cs.status() : xs.status();
    }
    std::copy(coordinates.begin(), coordinates.end(), xs->begin());
    std::copy(connectivity.begin(), connectivity.end(), cs->begin());
    m.type_ = type;
    m.cells_ = nc;
    m.coordinates_ = std::move(*xs);
    m.connectivity_ = std::move(*cs);
    const std::array<int, 8> order = RepairOrder(type);
    for (index_t c = 0; c < nc; ++c) {
      const int sign = CellSign<Dim>(type, m.Points(c));
      if (sign == 0) {
        return Status(ErrorCode::kInvalidArgument,
                      "a cell is degenerate or not convex");
      }
      if (sign < 0) {
        if (orientation == MeshOrientation::kRequirePositive) {
          return Status(ErrorCode::kInvalidArgument, "a cell is negative");
        }
        std::array<index_t, 8> old{};
        for (index_t j = 0; j < k; ++j) {
          old.at(static_cast<std::size_t>(j)) = m.connectivity_[(c * k) + j];
        }
        for (index_t j = 0; j < k; ++j) {
          m.connectivity_[(c * k) + j] = old.at(
              static_cast<std::size_t>(order.at(static_cast<std::size_t>(j))));
        }
        ++m.repaired_;
      }
    }
    return Status::Ok();
  }

  /**
   * @brief The local entities of every cell, sorted.
   * @param[in] m The mesh.
   * @param[in] per The entities per cell.
   * @param[in] size The vertices per entity.
   * @param[in] local The local vertices of entity j.
   * @return The keys in KeyLess order.
   */
  template <typename Local>
  [[nodiscard]] static Result<HostVector<EntityKey>> SortedKeys(
      const Mesh& m, int per, int size, Local local) noexcept {
    Result<HostVector<EntityKey>> keys =
        MakeHostVector<EntityKey>(m.cells_ * per, EntityKey{});
    if (!keys.ok()) {
      return keys.status();
    }
    for (index_t c = 0; c < m.cells_; ++c) {
      for (int j = 0; j < per; ++j) {
        EntityKey& key = (*keys)[(c * per) + j];
        const std::array<int, 4> lv = local(j);
        for (int i = 0; i < size; ++i) {
          key.sorted.at(static_cast<std::size_t>(i)) =
              m.CellVertex(c, lv.at(static_cast<std::size_t>(i)));
        }
        std::sort(key.sorted.begin(), key.sorted.begin() + size);
        key.origin = (c * per) + j;
      }
    }
    std::sort(keys->begin(), keys->end(), KeyLess);
    return keys;
  }

  /**
   * @brief The vertices of a local facet in the order its cell lists them.
   * @param[in] m The mesh.
   * @param[in] origin cell * (facets per cell) + local facet.
   * @return The vertices; unused entries -1.
   */
  [[nodiscard]] static std::array<index_t, 4> FacetSequence(
      const Mesh& m, index_t origin) noexcept {
    const int per = CellFacetCount(m.type_);
    const std::array<int, 4> lv =
        CellFacetVertices(m.type_, static_cast<int>(origin % per));
    std::array<index_t, 4> s{-1, -1, -1, -1};
    for (int i = 0; i < FacetVertexCount(m.type_); ++i) {
      s.at(static_cast<std::size_t>(i)) =
          m.CellVertex(origin / per, lv.at(static_cast<std::size_t>(i)));
    }
    return s;
  }

  /**
   * @brief Whether two cells see a shared facet with opposite orientations.
   * @param[in] m The mesh.
   * @param[in] a The origin of the first local facet.
   * @param[in] b The origin of the second.
   * @return Whether the orientations are opposite.
   */
  [[nodiscard]] static bool Consistent(const Mesh& m, index_t a,
                                       index_t b) noexcept {
    const int per = CellFacetCount(m.type_);
    if (m.type_ == CellType::kInterval) {
      return (a % per) != (b % per);
    }
    return Opposite(FacetSequence(m, a), FacetSequence(m, b),
                    FacetVertexCount(m.type_));
  }

  /**
   * @brief Numbers the facets and records their cells (see the file
   *   comment).
   * @param[in,out] m The mesh.
   * @return OK, kInvalidArgument or the failure of an allocation.
   */
  [[nodiscard]] static Status Facets(Mesh& m) noexcept {
    const int per = CellFacetCount(m.type_);
    const int size = FacetVertexCount(m.type_);
    const CellType type = m.type_;
    Result<HostVector<EntityKey>> keys = SortedKeys(
        m, per, size, [type](int j) { return CellFacetVertices(type, j); });
    if (!keys.ok()) {
      return keys.status();
    }
    const HostVector<EntityKey>& ks = *keys;
    Result<HostVector<index_t>> cf =
        MakeHostVector<index_t>(m.cells_ * per, index_t{});
    if (!cf.ok()) {
      return cf.status();
    }
    extent_t count = 0;
    for (index_t i = 0; i < ks.size(); ++i) {
      count += i == 0 || ks[i].sorted != ks[i - 1].sorted ? 1 : 0;
    }
    Result<HostVector<index_t>> fc = MakeHostVector<index_t>(2 * count, -1);
    if (!fc.ok()) {
      return fc.status();
    }
    index_t f = -1;
    for (index_t i = 0; i < ks.size(); ++i) {
      const bool fresh = i == 0 || ks[i].sorted != ks[i - 1].sorted;
      if (fresh) {
        ++f;
        (*fc)[2 * f] = ks[i].origin;
      } else if ((*fc)[(2 * f) + 1] < 0) {
        if (!Consistent(m, (*fc)[2 * f], ks[i].origin)) {
          return Status(ErrorCode::kInvalidArgument,
                        "two cells overlap across a shared facet");
        }
        (*fc)[(2 * f) + 1] = ks[i].origin;
      } else {
        return Status(ErrorCode::kInvalidArgument,
                      "a facet lies in more than two cells");
      }
      (*cf)[ks[i].origin] = f;
    }
    m.facets_ = count;
    m.cell_facets_ = std::move(*cf);
    m.facet_cells_ = std::move(*fc);
    return Status::Ok();
  }

  /**
   * @brief Numbers the edges (in 2D they are the facets).
   * @param[in,out] m The mesh.
   * @return OK or the failure of an allocation.
   */
  [[nodiscard]] static Status Edges(Mesh& m) noexcept {
    if constexpr (Dim == 1) {
      return Status::Ok();
    } else {
      const int per = CellEdgeCount(m.type_);
      const CellType type = m.type_;
      Result<HostVector<EntityKey>> keys = SortedKeys(m, per, 2, [type](int j) {
        const std::array<int, 2> e = CellEdgeVertices(type, j);
        return std::array<int, 4>{e[0], e[1], 0, 0};
      });
      if (!keys.ok()) {
        return keys.status();
      }
      const HostVector<EntityKey>& ks = *keys;
      extent_t count = 0;
      for (index_t i = 0; i < ks.size(); ++i) {
        count += i == 0 || ks[i].sorted != ks[i - 1].sorted ? 1 : 0;
      }
      Result<HostVector<index_t>> ev =
          MakeHostVector<index_t>(2 * count, index_t{});
      Result<HostVector<index_t>> ce =
          MakeHostVector<index_t>(Dim == 3 ? m.cells_ * per : 0, index_t{});
      if (!ev.ok() || !ce.ok()) {
        return ev.ok() ? ce.status() : ev.status();
      }
      index_t e = -1;
      for (index_t i = 0; i < ks.size(); ++i) {
        if (i == 0 || ks[i].sorted != ks[i - 1].sorted) {
          ++e;
          (*ev)[2 * e] = ks[i].sorted[0];
          (*ev)[(2 * e) + 1] = ks[i].sorted[1];
        }
        if constexpr (Dim == 3) {
          (*ce)[ks[i].origin] = e;
        }
      }
      m.edges_ = count;
      m.edge_vertices_ = std::move(*ev);
      m.cell_edges_ = std::move(*ce);
      return Status::Ok();
    }
  }

  /**
   * @brief Lists the boundary facets and the cells of every vertex.
   * @param[in,out] m The mesh.
   * @return OK, kInvalidArgument for an unused vertex, or the failure of
   *   an allocation.
   */
  [[nodiscard]] static Status Incidence(Mesh& m) noexcept {
    extent_t nb = 0;
    for (index_t f = 0; f < m.facets_; ++f) {
      nb += m.BoundaryFacet(f) ? 1 : 0;
    }
    const extent_t nv = m.vertex_count();
    const int k = CellVertexCount(m.type_);
    Result<HostVector<index_t>> b = MakeHostVector<index_t>(nb, index_t{});
    Result<HostVector<index_t>> off = MakeHostVector<index_t>(nv + 1, 0);
    Result<HostVector<index_t>> vc =
        MakeHostVector<index_t>(m.cells_ * k, index_t{});
    if (!b.ok()) {
      return b.status();
    }
    if (!off.ok()) {
      return off.status();
    }
    if (!vc.ok()) {
      return vc.status();
    }
    index_t i = 0;
    for (index_t f = 0; f < m.facets_; ++f) {
      if (m.BoundaryFacet(f)) {
        (*b)[i++] = f;
      }
    }
    for (index_t c = 0; c < m.cells_; ++c) {
      for (int j = 0; j < k; ++j) {
        ++(*off)[m.CellVertex(c, j) + 1];
      }
    }
    for (index_t v = 0; v < nv; ++v) {
      if ((*off)[v + 1] == 0) {
        return Status(ErrorCode::kInvalidArgument, "a vertex lies in no cell");
      }
      (*off)[v + 1] += (*off)[v];
    }
    Result<HostVector<index_t>> fill = MakeHostVector<index_t>(nv, index_t{});
    if (!fill.ok()) {
      return fill.status();
    }
    for (index_t c = 0; c < m.cells_; ++c) {
      for (int j = 0; j < k; ++j) {
        const index_t v = m.CellVertex(c, j);
        (*vc)[(*off)[v] + (*fill)[v]++] = c;
      }
    }
    m.boundary_ = std::move(*b);
    m.vertex_offsets_ = std::move(*off);
    m.vertex_cells_ = std::move(*vc);
    return Status::Ok();
  }
};

}  // namespace internal_kernels_unstructured_mesh

/**
 * @brief An unstructured mesh of `type` cells from vertex coordinates and
 *   cell vertex lists, with its topology (see the file comment).
 * @tparam Dim The dimension, 1 to 3.
 * @param[in] type The cell type, of dimension `Dim`.
 * @param[in] coordinates @f$D@f$ coordinates per vertex, vertex after
 *   vertex.
 * @param[in] connectivity CellVertexCount() vertices per cell, in the
 *   reference order, cell after cell.
 * @param[in] orientation Whether a negative cell is reordered (the
 *   default) or refused.
 * @return The mesh. kInvalidArgument: a cell type of another dimension, a
 *   coordinate that is not finite, a cell naming a vertex twice, a
 *   degenerate cell (a zero determinant) or one of mixed signs, a negative
 *   cell under kRequirePositive, a vertex in no cell, a facet in more than
 *   two cells, or two cells that do not see a shared facet with opposite
 *   orientations. kShape: arrays that are not whole vertices or cells, or
 *   no vertex, no cell, or more than kMaxMeshEntities of either. kIndex: a
 *   vertex index outside the coordinates. Or the failure of an allocation.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] Result<UnstructuredMesh<Dim>> MakeUnstructuredMesh(
    CellType type, std::span<const double> coordinates,
    std::span<const index_t> connectivity,
    MeshOrientation orientation = MeshOrientation::kRepair) noexcept {
  using Access = internal_kernels_unstructured_mesh::MeshAccess<Dim>;
  Status s = internal_kernels_unstructured_mesh::CheckInput<Dim>(
      type, coordinates, connectivity);
  UnstructuredMesh<Dim> m;
  if (s.ok()) {
    s = Access::Fill(m, type, coordinates, connectivity, orientation);
  }
  if (s.ok()) {
    s = Access::Facets(m);
  }
  if (s.ok()) {
    s = Access::Edges(m);
  }
  if (s.ok()) {
    s = Access::Incidence(m);
  }
  if (!s.ok()) {
    return s;
  }
  return m;
}

}  // namespace imce

#endif  // IMCE_KERNELS_MESH_UNSTRUCTURED_MESH_H_
