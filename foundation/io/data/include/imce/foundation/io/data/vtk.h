// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief VTK legacy files (format version 3.0, ASCII) of rectilinear
 *   (structured) and unstructured grids with point and cell data, for
 *   viewers such as ParaView and VisIt. Writing only.
 *
 * The layout follows "VTK File Formats" of the VTK User's Guide
 * (Kitware), section "Simple Legacy Formats": the header line
 * `# vtk DataFile Version 3.0`, a title line, `ASCII`, the dataset
 * (`RECTILINEAR_GRID` with `DIMENSIONS` and `X_COORDINATES`,
 * `Y_COORDINATES`, `Z_COORDINATES`, or `UNSTRUCTURED_GRID` with `POINTS`,
 * `CELLS` and `CELL_TYPES`), then `POINT_DATA` and `CELL_DATA` sections,
 * each field as `SCALARS <name> double <components>` and
 * `LOOKUP_TABLE default`. Every number is written as the shortest text
 * that reads back as the same `double` (`std::to_chars`), independently of
 * the locale; one coordinate, point, cell or tuple per line; `\n` line
 * ends.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_IO_DATA_VTK_H_
#define IMCE_FOUNDATION_IO_DATA_VTK_H_

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"

namespace imce {

/**
 * @brief A named field of point or cell data.
 * @ingroup imce_foundation
 */
struct VtkField {
  /// The name: 1 to 255 bytes of `A-Z a-z 0-9 _ . -`.
  std::string name;
  /// The number of components, 1 to 4.
  int components = 1;
  /// The values, tuple by tuple: the number of points (or cells) times
  /// `components`.
  std::vector<double> values;
};

/**
 * @brief A rectilinear grid: the points (x[i], y[j], z[k]), x fastest.
 *
 * Each coordinate vector holds at least one value, strictly increasing;
 * a 1D or 2D grid has one value in the unused directions. The grid has
 * prod(max(n_d - 1, 1)) cells, and at least one direction must have two
 * points.
 * @ingroup imce_foundation
 */
struct VtkRectilinearGrid {
  /// The x coordinates.
  std::vector<double> x;
  /// The y coordinates.
  std::vector<double> y;
  /// The z coordinates.
  std::vector<double> z;
};

/**
 * @brief The cell types of VTK that VtkUnstructuredGrid accepts, with
 *   VTK's numbers and node orders.
 * @ingroup imce_foundation
 */
enum class VtkCellType : std::uint8_t {
  kVertex = 1,       ///< 1 node.
  kLine = 3,         ///< 2 nodes.
  kTriangle = 5,     ///< 3 nodes.
  kQuad = 9,         ///< 4 nodes, counter-clockwise.
  kTetra = 10,       ///< 4 nodes.
  kHexahedron = 12,  ///< 8 nodes.
  kWedge = 13,       ///< 6 nodes.
  kPyramid = 14,     ///< 5 nodes.
};

/**
 * @brief An unstructured grid of points in 3D and cells of the types of
 *   VtkCellType.
 * @ingroup imce_foundation
 */
struct VtkUnstructuredGrid {
  /// The points, three coordinates each (x, y, z).
  std::vector<double> points;
  /// Where each cell's nodes start in `connectivity`, then its size: the
  /// number of cells plus one entries, from 0.
  std::vector<std::int64_t> offsets;
  /// The point indices of every cell, in VTK's node order.
  std::vector<std::int64_t> connectivity;
  /// The type of each cell.
  std::vector<VtkCellType> types;
};

/**
 * @brief Formats a rectilinear grid with its fields as a VTK legacy file.
 *
 * Refuses with kInvalidArgument: "VTK: invalid title" (empty, longer than
 * 255 bytes, or a byte outside 0x20 to 0x7E); "VTK: invalid name"; "VTK:
 * duplicate name" (within the point fields or within the cell fields);
 * "VTK: components out of range"; "VTK: non-finite value" (in a coordinate
 * or a field); with kShape: "VTK: empty coordinates", "VTK: coordinates not
 * increasing", "VTK: grid has no cell", "VTK: field length" (not the number
 * of points or cells times the components); kOverflow "VTK: grid too
 * large" (more than 2^31 - 1 points, the limit of VTK's dimensions);
 * kAllocation.
 * @param[in] title The title line.
 * @param[in] grid The grid.
 * @param[in] point_fields The point data, in order.
 * @param[in] cell_fields The cell data, in order.
 * @return The text.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<std::string> FormatVtk(
    std::string_view title, const VtkRectilinearGrid& grid,
    std::span<const VtkField> point_fields,
    std::span<const VtkField> cell_fields) noexcept;

/**
 * @brief Formats an unstructured grid with its fields as a VTK legacy
 *   file.
 *
 * Refuses as the other overload for the title, names, components and
 * values, and with kShape: "VTK: points length" (not a multiple of 3),
 * "VTK: offsets" (not one more than the cells, not starting at 0,
 * decreasing, or not ending at the connectivity's size), "VTK: cell node
 * count" (a cell with another number of nodes than its type has), "VTK:
 * field length"; kInvalidArgument "VTK: unknown cell type"; kIndex "VTK:
 * point index out of range"; kAllocation.
 * @param[in] title The title line.
 * @param[in] grid The grid.
 * @param[in] point_fields The point data, in order.
 * @param[in] cell_fields The cell data, in order.
 * @return The text.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<std::string> FormatVtk(
    std::string_view title, const VtkUnstructuredGrid& grid,
    std::span<const VtkField> point_fields,
    std::span<const VtkField> cell_fields) noexcept;

/**
 * @brief Formats a rectilinear grid (FormatVtk()) and writes it with
 *   WriteFileAtomically().
 * @param[in] path The file.
 * @param[in] title The title line.
 * @param[in] grid The grid.
 * @param[in] point_fields The point data.
 * @param[in] cell_fields The cell data.
 * @return OK or the failure of either step.
 * @ingroup imce_foundation
 */
[[nodiscard]] Status WriteVtkFile(
    const std::filesystem::path& path, std::string_view title,
    const VtkRectilinearGrid& grid, std::span<const VtkField> point_fields,
    std::span<const VtkField> cell_fields) noexcept;

/**
 * @brief Formats an unstructured grid (FormatVtk()) and writes it with
 *   WriteFileAtomically().
 * @param[in] path The file.
 * @param[in] title The title line.
 * @param[in] grid The grid.
 * @param[in] point_fields The point data.
 * @param[in] cell_fields The cell data.
 * @return OK or the failure of either step.
 * @ingroup imce_foundation
 */
[[nodiscard]] Status WriteVtkFile(
    const std::filesystem::path& path, std::string_view title,
    const VtkUnstructuredGrid& grid, std::span<const VtkField> point_fields,
    std::span<const VtkField> cell_fields) noexcept;

}  // namespace imce

#endif  // IMCE_FOUNDATION_IO_DATA_VTK_H_
