// SPDX-License-Identifier: Apache-2.0
// Tests of vtk.h: files written by hand after "VTK File Formats" (simple
// legacy formats) compared byte for byte, and the named refusals.
#include "imce/foundation/io/data/vtk.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <filesystem>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "data_test_support.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/file.h"

namespace imce {
namespace {

using data_test::TemporaryDirectory;

VtkRectilinearGrid Grid() { return {{0.0, 1.0}, {0.0, 0.5, 1.0}, {0.0}}; }

std::vector<VtkField> PointFields() { return {{"p", 1, {1, 2, 3, 4, 5, 6}}}; }

std::vector<VtkField> CellFields() { return {{"v", 2, {1, 2, 3, 0.1}}}; }

constexpr std::string_view kRectilinearText =
    "# vtk DataFile Version 3.0\n"
    "test grid\n"
    "ASCII\n"
    "DATASET RECTILINEAR_GRID\n"
    "DIMENSIONS 2 3 1\n"
    "X_COORDINATES 2 double\n"
    "0\n1\n"
    "Y_COORDINATES 3 double\n"
    "0\n0.5\n1\n"
    "Z_COORDINATES 1 double\n"
    "0\n"
    "POINT_DATA 6\n"
    "SCALARS p double 1\n"
    "LOOKUP_TABLE default\n"
    "1\n2\n3\n4\n5\n6\n"
    "CELL_DATA 2\n"
    "SCALARS v double 2\n"
    "LOOKUP_TABLE default\n"
    "1 2\n3 0.1\n";

TEST(Vtk, WritesTheExpectedRectilinearFile) {
  const std::vector<VtkField> points = PointFields();
  const std::vector<VtkField> cells = CellFields();
  const Result<std::string> text =
      FormatVtk("test grid", Grid(), points, cells);
  ASSERT_TRUE(text.ok()) << text.status().message();
  EXPECT_EQ(*text, kRectilinearText);
  const TemporaryDirectory directory;
  const std::filesystem::path path = directory.path() / "g.vtk";
  ASSERT_TRUE(WriteVtkFile(path, "test grid", Grid(), points, cells).ok());
  EXPECT_EQ(*ReadTextFile(path, 10000), kRectilinearText);
  // Without fields, the data sections are left out; a 1D grid has
  // n - 1 cells.
  const VtkRectilinearGrid line = {{-1.0, 0.0, 2.0}, {0.0}, {0.0}};
  const std::vector<VtkField> line_cells = {{"c", 1, {7, 8}}};
  EXPECT_EQ(*FormatVtk("t", line, {}, line_cells),
            "# vtk DataFile Version 3.0\nt\nASCII\n"
            "DATASET RECTILINEAR_GRID\nDIMENSIONS 3 1 1\n"
            "X_COORDINATES 3 double\n-1\n0\n2\n"
            "Y_COORDINATES 1 double\n0\n"
            "Z_COORDINATES 1 double\n0\n"
            "CELL_DATA 2\nSCALARS c double 1\nLOOKUP_TABLE default\n7\n8\n");
}

// A triangle, a quadrilateral and a tetrahedron on five points.
VtkUnstructuredGrid Mesh() {
  VtkUnstructuredGrid mesh;
  mesh.points = {0, 0, 0, 1, 0, 0, 0, 1, 0, 1, 1, 0, 0, 0, 1};
  mesh.offsets = {0, 3, 7, 11};
  mesh.connectivity = {0, 1, 2, 0, 1, 3, 2, 0, 1, 2, 4};
  mesh.types = {VtkCellType::kTriangle, VtkCellType::kQuad,
                VtkCellType::kTetra};
  return mesh;
}

TEST(Vtk, WritesTheExpectedUnstructuredFile) {
  const std::vector<VtkField> points = {
      {"u", 3, std::vector<double>(15, 0.25)}};
  const std::vector<VtkField> cells = {{"id", 1, {0, 1, 2}}};
  const Result<std::string> text = FormatVtk("mesh", Mesh(), points, cells);
  ASSERT_TRUE(text.ok()) << text.status().message();
  EXPECT_EQ(*text,
            "# vtk DataFile Version 3.0\n"
            "mesh\n"
            "ASCII\n"
            "DATASET UNSTRUCTURED_GRID\n"
            "POINTS 5 double\n"
            "0 0 0\n1 0 0\n0 1 0\n1 1 0\n0 0 1\n"
            "CELLS 3 14\n"
            "3 0 1 2\n"
            "4 0 1 3 2\n"
            "4 0 1 2 4\n"
            "CELL_TYPES 3\n"
            "5\n9\n10\n"
            "POINT_DATA 5\n"
            "SCALARS u double 3\n"
            "LOOKUP_TABLE default\n"
            "0.25 0.25 0.25\n0.25 0.25 0.25\n0.25 0.25 0.25\n"
            "0.25 0.25 0.25\n0.25 0.25 0.25\n"
            "CELL_DATA 3\n"
            "SCALARS id double 1\n"
            "LOOKUP_TABLE default\n"
            "0\n1\n2\n");
  // Four components (the largest accepted), written to a file.
  const std::vector<VtkField> four = {
      {"q", 4, {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, -12}}};
  constexpr std::string_view kFourText =
      "# vtk DataFile Version 3.0\n"
      "mesh\n"
      "ASCII\n"
      "DATASET UNSTRUCTURED_GRID\n"
      "POINTS 5 double\n"
      "0 0 0\n1 0 0\n0 1 0\n1 1 0\n0 0 1\n"
      "CELLS 3 14\n"
      "3 0 1 2\n"
      "4 0 1 3 2\n"
      "4 0 1 2 4\n"
      "CELL_TYPES 3\n"
      "5\n9\n10\n"
      "CELL_DATA 3\n"
      "SCALARS q double 4\n"
      "LOOKUP_TABLE default\n"
      "1 2 3 4\n5 6 7 8\n9 10 11 -12\n";
  EXPECT_EQ(*FormatVtk("mesh", Mesh(), {}, four), kFourText);
  const TemporaryDirectory directory;
  const std::filesystem::path path = directory.path() / "m.vtk";
  ASSERT_TRUE(WriteVtkFile(path, "mesh", Mesh(), {}, four).ok());
  EXPECT_EQ(*ReadTextFile(path, 10000), kFourText);
}

TEST(Vtk, EveryCellTypeHasItsNumberAndNodeCount) {
  struct Case {
    VtkCellType type;
    int number;
    int nodes;
  };
  // VTK's cell type numbers and node counts (vtkCellType.h).
  const std::vector<Case> cases = {
      {VtkCellType::kVertex, 1, 1},   {VtkCellType::kLine, 3, 2},
      {VtkCellType::kTriangle, 5, 3}, {VtkCellType::kQuad, 9, 4},
      {VtkCellType::kTetra, 10, 4},   {VtkCellType::kHexahedron, 12, 8},
      {VtkCellType::kWedge, 13, 6},   {VtkCellType::kPyramid, 14, 5}};
  for (const Case& c : cases) {
    VtkUnstructuredGrid mesh;
    mesh.points.assign(24, 0.0);
    mesh.offsets = {0, c.nodes};
    for (int i = 0; i < c.nodes; ++i) {
      mesh.connectivity.push_back(i);
    }
    mesh.types = {c.type};
    const Result<std::string> text = FormatVtk("t", mesh, {}, {});
    ASSERT_TRUE(text.ok()) << c.number;
    EXPECT_NE(text->find("CELL_TYPES 1\n" + std::to_string(c.number) + "\n"),
              std::string::npos)
        << c.number;
    mesh.offsets = {0, c.nodes - 1};
    mesh.connectivity.pop_back();
    EXPECT_EQ(FormatVtk("t", mesh, {}, {}).status().message(),
              "VTK: cell node count")
        << c.number;
  }
}

TEST(Vtk, RefusesEachDefectByName) {
  using enum ErrorCode;
  struct Case {
    std::string label;
    Result<std::string> text;
    ErrorCode code;
    std::string message;
  };
  const std::vector<VtkField> p = PointFields();
  const std::vector<VtkField> c = CellFields();
  const auto grid = [](auto edit) {
    VtkRectilinearGrid g = Grid();
    edit(g);
    return g;
  };
  const auto mesh = [](auto edit) {
    VtkUnstructuredGrid m = Mesh();
    edit(m);
    return m;
  };
  const auto fields = [](auto edit) {
    std::vector<VtkField> f = PointFields();
    edit(f);
    return f;
  };
  std::vector<Case> cases;
  cases.push_back({"empty title", FormatVtk("", Grid(), p, c), kInvalidArgument,
                   "VTK: invalid title"});
  cases.push_back({"title newline", FormatVtk("a\nb", Grid(), p, c),
                   kInvalidArgument, "VTK: invalid title"});
  cases.push_back({"title 256", FormatVtk(std::string(256, 't'), Grid(), p, c),
                   kInvalidArgument, "VTK: invalid title"});
  cases.push_back(
      {"field name",
       FormatVtk("t", Grid(), fields([](auto& f) { f[0].name = "a b"; }), c),
       kInvalidArgument, "VTK: invalid name"});
  cases.push_back(
      {"duplicate",
       FormatVtk("t", Grid(), fields([](auto& f) { f.push_back(f[0]); }), c),
       kInvalidArgument, "VTK: duplicate name"});
  cases.push_back(
      {"components 0",
       FormatVtk("t", Grid(), fields([](auto& f) { f[0].components = 0; }), c),
       kInvalidArgument, "VTK: components out of range"});
  cases.push_back(
      {"components 5",
       FormatVtk("t", Grid(), fields([](auto& f) { f[0].components = 5; }), c),
       kInvalidArgument, "VTK: components out of range"});
  cases.push_back(
      {"field length",
       FormatVtk("t", Grid(), fields([](auto& f) { f[0].values.pop_back(); }),
                 c),
       kShape, "VTK: field length"});
  cases.push_back({"field length 2",
                   FormatVtk("t", Grid(), p,
                             fields([](auto& f) { f[0].values.resize(3); })),
                   kShape, "VTK: field length"});
  cases.push_back({"field nan",
                   FormatVtk("t", Grid(), fields([](auto& f) {
                               f[0].values[2] =
                                   std::numeric_limits<double>::quiet_NaN();
                             }),
                             c),
                   kInvalidArgument, "VTK: non-finite value"});
  cases.push_back({"empty axis",
                   FormatVtk("t", grid([](auto& g) { g.z.clear(); }), p, c),
                   kShape, "VTK: empty coordinates"});
  cases.push_back({"not increasing",
                   FormatVtk("t", grid([](auto& g) { g.y[1] = 0.0; }), p, c),
                   kShape, "VTK: coordinates not increasing"});
  cases.push_back({"coordinate inf",
                   FormatVtk("t", grid([](auto& g) {
                               g.x[1] = std::numeric_limits<double>::infinity();
                             }),
                             p, c),
                   kInvalidArgument, "VTK: non-finite value"});
  cases.push_back({"single point",
                   FormatVtk("t", VtkRectilinearGrid{{0}, {0}, {0}}, {}, {}),
                   kShape, "VTK: grid has no cell"});
  cases.push_back(
      {"points length",
       FormatVtk("t", mesh([](auto& m) { m.points.pop_back(); }), {}, {}),
       kShape, "VTK: points length"});
  cases.push_back({"point nan",
                   FormatVtk("t", mesh([](auto& m) {
                               m.points[4] =
                                   std::numeric_limits<double>::quiet_NaN();
                             }),
                             {}, {}),
                   kInvalidArgument, "VTK: non-finite value"});
  cases.push_back(
      {"offsets count",
       FormatVtk("t", mesh([](auto& m) { m.offsets.pop_back(); }), {}, {}),
       kShape, "VTK: offsets"});
  cases.push_back(
      {"offsets start",
       FormatVtk("t", mesh([](auto& m) { m.offsets[0] = 1; }), {}, {}), kShape,
       "VTK: offsets"});
  cases.push_back(
      {"offsets end",
       FormatVtk("t", mesh([](auto& m) { m.offsets[3] = 10; }), {}, {}), kShape,
       "VTK: offsets"});
  cases.push_back(
      {"offsets decrease",
       FormatVtk("t", mesh([](auto& m) { m.offsets = {0, 8, 7, 11}; }), {}, {}),
       kShape, "VTK: offsets"});
  cases.push_back(
      {"node count",
       FormatVtk("t", mesh([](auto& m) { m.types[0] = VtkCellType::kQuad; }),
                 {}, {}),
       kShape, "VTK: cell node count"});
  cases.push_back({"cell type 2",
                   FormatVtk("t", mesh([](auto& m) {
                               m.types[0] = data_test::Unnamed<VtkCellType>(2);
                             }),
                             {}, {}),
                   kInvalidArgument, "VTK: unknown cell type"});
  cases.push_back(
      {"point index 5",
       FormatVtk("t", mesh([](auto& m) { m.connectivity[10] = 5; }), {}, {}),
       kIndex, "VTK: point index out of range"});
  cases.push_back(
      {"point index -1",
       FormatVtk("t", mesh([](auto& m) { m.connectivity[0] = -1; }), {}, {}),
       kIndex, "VTK: point index out of range"});
  cases.push_back({"mesh field length",
                   FormatVtk("t", Mesh(), {},
                             fields([](auto& f) { f[0].values.resize(4); })),
                   kShape, "VTK: field length"});
  for (const Case& k : cases) {
    ASSERT_FALSE(k.text.ok()) << k.label;
    EXPECT_EQ(k.text.status().code(), k.code) << k.label;
    EXPECT_EQ(k.text.status().message(), k.message) << k.label;
  }
  // A refused write creates no file.
  const TemporaryDirectory directory;
  const std::filesystem::path path = directory.path() / "g.vtk";
  EXPECT_EQ(WriteVtkFile(path, "", Grid(), p, c).code(), kInvalidArgument);
  EXPECT_EQ(
      WriteVtkFile(path, "t", mesh([](auto& m) { m.offsets[0] = 1; }), {}, {})
          .code(),
      kShape);
  EXPECT_TRUE(directory.Names().empty());
}

TEST(Vtk, LargeGridIsRefused) {
  // 2^16 x 2^16 points exceed VTK's 2^31 - 1; checked before any output.
  VtkRectilinearGrid g;
  g.x.resize(65536);
  g.y.resize(65536);
  for (std::size_t i = 0; i < 65536; ++i) {
    g.x[i] = static_cast<double>(i);
    g.y[i] = static_cast<double>(i);
  }
  g.z = {0.0};
  const Result<std::string> text = FormatVtk("t", g, {}, {});
  EXPECT_EQ(text.status().code(), ErrorCode::kOverflow);
  EXPECT_EQ(text.status().message(), "VTK: grid too large");
}

}  // namespace
}  // namespace imce
