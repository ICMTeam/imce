// SPDX-License-Identifier: Apache-2.0
#include "imce/foundation/io/data/vtk.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <new>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "data_text.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/data/container.h"

namespace imce {
namespace internal_foundation_io_data {
namespace {

constexpr int kMaximumComponents = 4;
constexpr std::uint64_t kMaximumGridPoints =
    static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max());

bool AllFinite(std::span<const double> values) noexcept {
  return std::all_of(values.begin(), values.end(),
                     [](double v) { return std::isfinite(v); });
}

Status CheckTitle(std::string_view title) noexcept {
  if (title.empty() || title.size() > kMaximumNameBytes ||
      !std::all_of(title.begin(), title.end(),
                   [](char c) { return c >= 0x20 && c <= 0x7E; })) {
    return Status(ErrorCode::kInvalidArgument, "VTK: invalid title");
  }
  return Status::Ok();
}

// Checks one group of fields (point or cell data) against `tuples`.
Status CheckFields(std::span<const VtkField> fields,
                   std::uint64_t tuples) noexcept {
  for (std::size_t i = 0; i < fields.size(); ++i) {
    const VtkField& field = fields[i];
    if (!IsValidName(field.name)) {
      return Status(ErrorCode::kInvalidArgument, "VTK: invalid name");
    }
    for (std::size_t j = 0; j < i; ++j) {
      if (fields[j].name == field.name) {
        return Status(ErrorCode::kInvalidArgument, "VTK: duplicate name");
      }
    }
    if (field.components < 1 || field.components > kMaximumComponents) {
      return Status(ErrorCode::kInvalidArgument,
                    "VTK: components out of range");
    }
    if (field.values.size() / static_cast<std::size_t>(field.components) !=
            tuples ||
        field.values.size() % static_cast<std::size_t>(field.components) != 0) {
      return Status(ErrorCode::kShape, "VTK: field length");
    }
    if (!AllFinite(field.values)) {
      return Status(ErrorCode::kInvalidArgument, "VTK: non-finite value");
    }
  }
  return Status::Ok();
}

void AppendFields(std::string& text, std::string_view section,
                  std::span<const VtkField> fields, std::uint64_t tuples) {
  if (fields.empty()) {
    return;
  }
  text += section;
  text += ' ';
  AppendInteger(text, static_cast<std::int64_t>(tuples));
  text += '\n';
  for (const VtkField& field : fields) {
    text += "SCALARS ";
    text += field.name;
    text += " double ";
    AppendInteger(text, field.components);
    text += "\nLOOKUP_TABLE default\n";
    const auto width = static_cast<std::size_t>(field.components);
    for (std::size_t i = 0; i < field.values.size(); ++i) {
      AppendDouble(text, field.values[i]);
      text += (i + 1) % width == 0 ? '\n' : ' ';
    }
  }
}

void AppendHeader(std::string& text, std::string_view title,
                  std::string_view dataset) {
  text += "# vtk DataFile Version 3.0\n";
  text += title;
  text += "\nASCII\nDATASET ";
  text += dataset;
  text += '\n';
}

Status CheckRectilinear(const VtkRectilinearGrid& grid, std::uint64_t& points,
                        std::uint64_t& cells) noexcept {
  points = 1;
  cells = 1;
  bool has_cell = false;
  for (const std::vector<double>* axis : {&grid.x, &grid.y, &grid.z}) {
    if (axis->empty()) {
      return Status(ErrorCode::kShape, "VTK: empty coordinates");
    }
    if (!AllFinite(*axis)) {
      return Status(ErrorCode::kInvalidArgument, "VTK: non-finite value");
    }
    for (std::size_t i = 1; i < axis->size(); ++i) {
      if (!((*axis)[i - 1] < (*axis)[i])) {
        return Status(ErrorCode::kShape, "VTK: coordinates not increasing");
      }
    }
    if (axis->size() > kMaximumGridPoints ||
        points > kMaximumGridPoints / axis->size()) {
      return Status(ErrorCode::kOverflow, "VTK: grid too large");
    }
    points *= axis->size();
    has_cell = has_cell || axis->size() > 1;
    cells *= std::max<std::uint64_t>(axis->size() - 1, 1);
  }
  if (!has_cell) {
    return Status(ErrorCode::kShape, "VTK: grid has no cell");
  }
  return Status::Ok();
}

std::string FormatRectilinear(std::string_view title,
                              const VtkRectilinearGrid& grid,
                              std::span<const VtkField> point_fields,
                              std::span<const VtkField> cell_fields,
                              std::uint64_t points, std::uint64_t cells) {
  std::string text;
  AppendHeader(text, title, "RECTILINEAR_GRID");
  text += "DIMENSIONS ";
  AppendInteger(text, static_cast<std::int64_t>(grid.x.size()));
  text += ' ';
  AppendInteger(text, static_cast<std::int64_t>(grid.y.size()));
  text += ' ';
  AppendInteger(text, static_cast<std::int64_t>(grid.z.size()));
  text += '\n';
  for (const auto& [name, axis] :
       {std::pair<std::string_view, const std::vector<double>*>{
            "X_COORDINATES ", &grid.x},
        std::pair<std::string_view, const std::vector<double>*>{
            "Y_COORDINATES ", &grid.y},
        std::pair<std::string_view, const std::vector<double>*>{
            "Z_COORDINATES ", &grid.z}}) {
    text += name;
    AppendInteger(text, static_cast<std::int64_t>(axis->size()));
    text += " double\n";
    for (const double value : *axis) {
      AppendDouble(text, value);
      text += '\n';
    }
  }
  AppendFields(text, "POINT_DATA", point_fields, points);
  AppendFields(text, "CELL_DATA", cell_fields, cells);
  return text;
}

// The number of nodes of a cell type, or 0 for an unknown one.
int NodeCount(VtkCellType type) noexcept {
  switch (type) {
    case VtkCellType::kVertex:
      return 1;
    case VtkCellType::kLine:
      return 2;
    case VtkCellType::kTriangle:
      return 3;
    case VtkCellType::kQuad:
    case VtkCellType::kTetra:
      return 4;
    case VtkCellType::kPyramid:
      return 5;
    case VtkCellType::kWedge:
      return 6;
    case VtkCellType::kHexahedron:
      return 8;
  }
  return 0;
}

Status CheckUnstructured(const VtkUnstructuredGrid& grid) noexcept {
  if (grid.points.size() % 3 != 0) {
    return Status(ErrorCode::kShape, "VTK: points length");
  }
  if (!AllFinite(grid.points)) {
    return Status(ErrorCode::kInvalidArgument, "VTK: non-finite value");
  }
  const std::size_t cells = grid.types.size();
  if (grid.offsets.size() != cells + 1 || grid.offsets.front() != 0 ||
      static_cast<std::uint64_t>(grid.offsets.back()) !=
          grid.connectivity.size()) {
    return Status(ErrorCode::kShape, "VTK: offsets");
  }
  for (std::size_t c = 0; c < cells; ++c) {
    if (grid.offsets[c + 1] < grid.offsets[c]) {
      return Status(ErrorCode::kShape, "VTK: offsets");
    }
  }
  const auto points = static_cast<std::int64_t>(grid.points.size() / 3);
  for (std::size_t c = 0; c < cells; ++c) {
    const int nodes = NodeCount(grid.types[c]);
    if (nodes == 0) {
      return Status(ErrorCode::kInvalidArgument, "VTK: unknown cell type");
    }
    if (grid.offsets[c + 1] - grid.offsets[c] != nodes) {
      return Status(ErrorCode::kShape, "VTK: cell node count");
    }
  }
  for (const std::int64_t index : grid.connectivity) {
    if (index < 0 || index >= points) {
      return Status(ErrorCode::kIndex, "VTK: point index out of range");
    }
  }
  return Status::Ok();
}

std::string FormatUnstructured(std::string_view title,
                               const VtkUnstructuredGrid& grid,
                               std::span<const VtkField> point_fields,
                               std::span<const VtkField> cell_fields) {
  const std::size_t points = grid.points.size() / 3;
  const std::size_t cells = grid.types.size();
  std::string text;
  AppendHeader(text, title, "UNSTRUCTURED_GRID");
  text += "POINTS ";
  AppendInteger(text, static_cast<std::int64_t>(points));
  text += " double\n";
  for (std::size_t i = 0; i < grid.points.size(); ++i) {
    AppendDouble(text, grid.points[i]);
    text += (i + 1) % 3 == 0 ? '\n' : ' ';
  }
  text += "CELLS ";
  AppendInteger(text, static_cast<std::int64_t>(cells));
  text += ' ';
  AppendInteger(text,
                static_cast<std::int64_t>(cells + grid.connectivity.size()));
  text += '\n';
  for (std::size_t c = 0; c < cells; ++c) {
    AppendInteger(text, grid.offsets[c + 1] - grid.offsets[c]);
    for (auto i = static_cast<std::size_t>(grid.offsets[c]);
         i < static_cast<std::size_t>(grid.offsets[c + 1]); ++i) {
      text += ' ';
      AppendInteger(text, grid.connectivity[i]);
    }
    text += '\n';
  }
  text += "CELL_TYPES ";
  AppendInteger(text, static_cast<std::int64_t>(cells));
  text += '\n';
  for (const VtkCellType type : grid.types) {
    AppendInteger(text, static_cast<std::int64_t>(type));
    text += '\n';
  }
  AppendFields(text, "POINT_DATA", point_fields, points);
  AppendFields(text, "CELL_DATA", cell_fields, cells);
  return text;
}

Status OutOfMemory() noexcept {
  return Status(ErrorCode::kAllocation, "VTK: out of memory");
}

}  // namespace
}  // namespace internal_foundation_io_data

Result<std::string> FormatVtk(std::string_view title,
                              const VtkRectilinearGrid& grid,
                              std::span<const VtkField> point_fields,
                              std::span<const VtkField> cell_fields) noexcept {
  namespace data = internal_foundation_io_data;
  std::uint64_t points = 0;
  std::uint64_t cells = 0;
  if (Status checked = data::CheckTitle(title); !checked.ok()) {
    return checked;
  }
  if (Status checked = data::CheckRectilinear(grid, points, cells);
      !checked.ok()) {
    return checked;
  }
  if (Status checked = data::CheckFields(point_fields, points); !checked.ok()) {
    return checked;
  }
  if (Status checked = data::CheckFields(cell_fields, cells); !checked.ok()) {
    return checked;
  }
  try {
    return data::FormatRectilinear(title, grid, point_fields, cell_fields,
                                   points, cells);
  } catch (const std::bad_alloc&) {
    return data::OutOfMemory();
  } catch (const std::length_error&) {
    return data::OutOfMemory();
  }
}

Result<std::string> FormatVtk(std::string_view title,
                              const VtkUnstructuredGrid& grid,
                              std::span<const VtkField> point_fields,
                              std::span<const VtkField> cell_fields) noexcept {
  namespace data = internal_foundation_io_data;
  if (Status checked = data::CheckTitle(title); !checked.ok()) {
    return checked;
  }
  if (Status checked = data::CheckUnstructured(grid); !checked.ok()) {
    return checked;
  }
  if (Status checked = data::CheckFields(point_fields, grid.points.size() / 3);
      !checked.ok()) {
    return checked;
  }
  if (Status checked = data::CheckFields(cell_fields, grid.types.size());
      !checked.ok()) {
    return checked;
  }
  try {
    return data::FormatUnstructured(title, grid, point_fields, cell_fields);
  } catch (const std::bad_alloc&) {
    return data::OutOfMemory();
  } catch (const std::length_error&) {
    return data::OutOfMemory();
  }
}

Status WriteVtkFile(const std::filesystem::path& path, std::string_view title,
                    const VtkRectilinearGrid& grid,
                    std::span<const VtkField> point_fields,
                    std::span<const VtkField> cell_fields) noexcept {
  Result<std::string> text = FormatVtk(title, grid, point_fields, cell_fields);
  if (!text.ok()) {
    return text.status();
  }
  return WriteFileAtomically(path, std::as_bytes(std::span<const char>(*text)));
}

Status WriteVtkFile(const std::filesystem::path& path, std::string_view title,
                    const VtkUnstructuredGrid& grid,
                    std::span<const VtkField> point_fields,
                    std::span<const VtkField> cell_fields) noexcept {
  Result<std::string> text = FormatVtk(title, grid, point_fields, cell_fields);
  if (!text.ok()) {
    return text.status();
  }
  return WriteFileAtomically(path, std::as_bytes(std::span<const char>(*text)));
}

}  // namespace imce
