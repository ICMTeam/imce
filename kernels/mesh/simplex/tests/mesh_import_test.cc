// SPDX-License-Identifier: Apache-2.0
// imce.kernels.mesh.simplex.mesh_import: ReadGmshMesh and ReadVtkMesh.
// The fixtures are written here by hand from the format descriptions
// (Gmsh MSH 2.2 and 4.1, legacy VTK); the expected vertices and cells are
// read off the fixtures.
#include "imce/kernels/mesh/mesh_import.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/io/file.h"
#include "imce/kernels/mesh/unstructured_mesh.h"

namespace imce {
namespace {

// The unit square as two triangles, with boundary lines, a point element,
// sparse node tags, an unused node (tag 99) and a negative triangle
// (10, 40, 30), in MSH 2.2.
constexpr std::string_view kSquare22 = R"($MeshFormat
2.2 0 8
$EndMeshFormat
$PhysicalNames
1
2 1 "the domain"
$EndPhysicalNames
$Nodes
5
10 0 0 0
20 1 0 0
30 1 1 0
40 0 1 0
99 5 5 0
$EndNodes
$Elements
5
1 15 2 0 1 10
2 1 2 0 1 10 20
3 2 2 1 1 10 20 30
4 2 2 1 1 10 40 30
5 1 2 0 2 30 40
$EndElements
$NodeData
1
"u"
$EndNodeData
)";

// The same mesh in MSH 4.1.
constexpr std::string_view kSquare41 = R"($MeshFormat
4.1 0 8
$EndMeshFormat
$Entities
1 0 1 0
1 0 0 0 0
2 0 0 0 1 1 0 1 0
$EndEntities
$Nodes
2 5 10 99
2 1 0 4
10
20
30
40
0 0 0
1 0 0
1 1 0
0 1 0
0 7 0 1
99
5 5 0
$EndNodes
$Elements
2 3 3 5
1 1 1 1
5 30 40
2 1 2 2
3 10 20 30
4 10 40 30
$EndElements
)";

// The same mesh in legacy VTK 2.0 with a line and a vertex cell and point
// data after the cells.
constexpr std::string_view kSquareVtk = R"(# vtk DataFile Version 2.0
the unit square
ASCII
DATASET UNSTRUCTURED_GRID
POINTS 5 double
0 0 0
1 0 0
1 1 0
0 1 0
5 5 0
CELLS 4 13
2 0 1
3 0 1 2
3 0 3 2
1 4
CELL_TYPES 4
3
5
5
1
POINT_DATA 5
SCALARS u double 1
LOOKUP_TABLE default
0 1 2 3 4
)";

// The 2.2 square with one piece replaced (each refusal changes one thing).
std::string Square22With(std::string_view from, std::string_view to) {
  std::string s(kSquare22);
  const std::size_t at = s.find(from);
  EXPECT_NE(at, std::string::npos) << from;
  s.replace(at, from.size(), to);
  return s;
}

void ExpectSquare(const Result<UnstructuredMesh<2>>& r) {
  ASSERT_TRUE(r.ok()) << r.status().message();
  const UnstructuredMesh<2>& m = *r;
  // Nodes 10, 20, 30, 40 in file order; the unused node is dropped.
  ASSERT_EQ(m.vertex_count(), 4);
  const std::vector<double> x{0, 0, 1, 0, 1, 1, 0, 1};
  for (index_t v = 0; v < 4; ++v) {
    EXPECT_EQ(m.Vertex(v)[0], x[2 * v]);
    EXPECT_EQ(m.Vertex(v)[1], x[(2 * v) + 1]);
  }
  ASSERT_EQ(m.cell_type(), CellType::kTriangle);
  ASSERT_EQ(m.cell_count(), 2);
  // (0, 1, 2) and the repaired (0, 3, 2) -> (0, 2, 3).
  const std::vector<index_t> c{0, 1, 2, 0, 2, 3};
  for (index_t k = 0; k < 2; ++k) {
    for (int j = 0; j < 3; ++j) {
      EXPECT_EQ(m.CellVertex(k, j), c[(3 * k) + j]);
    }
  }
  EXPECT_EQ(m.repaired_cells(), 1);
}

TEST(MeshImport, GmshAndVtkSquaresGiveTheSameMesh) {
  ExpectSquare(ReadGmshMesh<2>(kSquare22));
  ExpectSquare(ReadGmshMesh<2>(kSquare41));
  ExpectSquare(ReadVtkMesh<2>(kSquareVtk));
  // Without repair the negative triangle is refused.
  EXPECT_EQ(ReadGmshMesh<2>(kSquare22, MeshOrientation::kRequirePositive)
                .status()
                .code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(ReadGmshMesh<2>(kSquare41, MeshOrientation::kRequirePositive)
                .status()
                .code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(ReadVtkMesh<2>(kSquareVtk, MeshOrientation::kRequirePositive)
                .status()
                .code(),
            ErrorCode::kInvalidArgument);
  // CR LF line ends read the same.
  std::string crlf;
  for (const char ch : kSquareVtk) {
    if (ch == '\n') {
      crlf += '\r';
    }
    crlf += ch;
  }
  ExpectSquare(ReadVtkMesh<2>(crlf));
  EXPECT_EQ(
      ReadVtkMesh<2>(crlf, MeshOrientation::kRequirePositive).status().code(),
      ErrorCode::kInvalidArgument);
  // A physical name holding the end word of its section as a word, and a
  // section end line with blanks around it, are read as such.
  ExpectSquare(ReadGmshMesh<2>(Square22With(
      "2 1 \"the domain\"", "2 1 \"region $EndPhysicalNames west\"")));
  ExpectSquare(ReadGmshMesh<2>(
      Square22With("$EndPhysicalNames\n", "  $EndPhysicalNames \n")));
}

TEST(MeshImport, TetrahedraHexahedraAndIntervals) {
  // The reference tetrahedron with its four boundary triangles (2.2).
  const std::string_view tet = R"($MeshFormat
2.2 0 8
$EndMeshFormat
$Nodes
4
1 0 0 0
2 1 0 0
3 0 1 0
4 0 0 1
$EndNodes
$Elements
5
1 2 0 2 3 4
2 2 0 1 4 3
3 2 0 1 2 4
4 2 0 1 3 2
5 4 0 1 2 3 4
$EndElements
)";
  Result<UnstructuredMesh<3>> t = ReadGmshMesh<3>(tet);
  ASSERT_TRUE(t.ok()) << t.status().message();
  EXPECT_EQ(t->cell_count(), 1);
  EXPECT_EQ(t->CellMeasure(0), 1.0 / 6.0);
  // The unit cube as a hexahedron in VTK 4.2.
  const std::string_view hex = R"(# vtk DataFile Version 4.2
cube
ASCII
DATASET UNSTRUCTURED_GRID
POINTS 8 float
0 0 0 1 0 0 1 1 0 0 1 0
0 0 1 1 0 1 1 1 1 0 1 1
CELLS 1 9
8 0 1 2 3 4 5 6 7
CELL_TYPES 1
12
)";
  Result<UnstructuredMesh<3>> h = ReadVtkMesh<3>(hex);
  ASSERT_TRUE(h.ok()) << h.status().message();
  EXPECT_EQ(h->cell_type(), CellType::kHexahedron);
  EXPECT_EQ(h->vertex_count(), 8);
  EXPECT_NEAR(h->CellMeasure(0), 1.0, 4 * 0x1p-52);
  // Two intervals and their end points in 4.1, read as a 1D mesh.
  const std::string_view line = R"($MeshFormat
4.1 0 8
$EndMeshFormat
$Nodes
1 3 1 3
1 1 0 3
1
2
3
-1 0 0
0.5 0 0
2 0 0
$EndNodes
$Elements
2 4 1 4
0 1 15 2
1 1
2 3
1 1 1 2
3 1 2
4 3 2
$EndElements
)";
  Result<UnstructuredMesh<1>> l = ReadGmshMesh<1>(line);
  ASSERT_TRUE(l.ok()) << l.status().message();
  EXPECT_EQ(l->cell_count(), 2);
  EXPECT_EQ(l->repaired_cells(), 1);
  EXPECT_EQ(l->CellMeasure(0) + l->CellMeasure(1), 3.0);
}

void ExpectGmsh(std::string_view text, ErrorCode code, int dim = 2) {
  Status s = ReadGmshMesh<1>(text).status();
  if (dim == 2) {
    s = ReadGmshMesh<2>(text).status();
  } else if (dim == 3) {
    s = ReadGmshMesh<3>(text).status();
  }
  EXPECT_FALSE(s.ok()) << text;
  EXPECT_EQ(s.code(), code) << s.message() << "\n" << text;
}

TEST(MeshImport, GmshRefusals) {
  ExpectGmsh(Square22With("2.2 0 8", "4.0 0 8"), ErrorCode::kVersion);
  ExpectGmsh(Square22With("2.2 0 8", "2.1 0 8"), ErrorCode::kVersion);
  ExpectGmsh(Square22With("2.2 0 8", "2.2 1 8"), ErrorCode::kUnsupported);
  // A second-order triangle (type 9), a quadrangle among triangles, a
  // tetrahedron in a 2D mesh.
  ExpectGmsh(Square22With("3 2 2 1 1 10 20 30", "3 9 2 1 1 10 20 30 1 2 3"),
             ErrorCode::kUnsupported);
  ExpectGmsh(Square22With("3 2 2 1 1 10 20 30", "3 3 2 1 1 10 20 30 40"),
             ErrorCode::kUnsupported);
  ExpectGmsh(Square22With("3 2 2 1 1 10 20 30", "3 4 2 1 1 10 20 30 99"),
             ErrorCode::kInvalidArgument);
  // Not a number, a count that disagrees, a missing and a repeated node.
  ExpectGmsh(Square22With("20 1 0 0", "20 1.0x 0 0"), ErrorCode::kEncoding);
  // Two signs; one '+' is a number.
  ExpectGmsh(Square22With("20 1 0 0", "20 +-1 0 0"), ErrorCode::kEncoding);
  ExpectGmsh(Square22With("20 1 0 0", "20 ++1 0 0"), ErrorCode::kEncoding);
  ExpectSquare(ReadGmshMesh<2>(Square22With("20 1 0 0", "20 +1 0 0")));
  // A skipped boundary line or point naming a node not listed.
  ExpectGmsh(Square22With("2 1 2 0 1 10 20", "2 1 2 0 1 10 999"),
             ErrorCode::kEncoding);
  ExpectGmsh(Square22With("1 15 2 0 1 10", "1 15 2 0 1 11"),
             ErrorCode::kEncoding);
  ExpectGmsh(Square22With("$Nodes\n5\n", "$Nodes\n6\n"), ErrorCode::kEncoding);
  ExpectGmsh(Square22With("$Elements\n5\n", "$Elements\n4\n"),
             ErrorCode::kEncoding);
  ExpectGmsh(Square22With("10 40 30", "10 41 30"), ErrorCode::kEncoding);
  ExpectGmsh(Square22With("99 5 5 0", "40 5 5 0"), ErrorCode::kEncoding);
  // A nonzero z in a 2D mesh; no triangle at all when read as 3D.
  ExpectGmsh(Square22With("30 1 1 0", "30 1 1 0.5"),
             ErrorCode::kInvalidArgument);
  ExpectGmsh(kSquare22, ErrorCode::kEncoding, 3);
  // Truncated, a missing section, a section without its end, text between
  // sections, a repeated section, no $MeshFormat, empty input.
  ExpectGmsh(kSquare22.substr(0, kSquare22.find("30 1 1 0")),
             ErrorCode::kEndOfFile);
  ExpectGmsh(kSquare22.substr(0, kSquare22.find("$Elements")),
             ErrorCode::kEncoding);
  ExpectGmsh(std::string(kSquare22) + "$Comments\nno end\n",
             ErrorCode::kEndOfFile);
  ExpectGmsh(Square22With("$EndNodes\n", "$EndNodes\ngarbage\n"),
             ErrorCode::kEncoding);
  ExpectGmsh(std::string(kSquare22) + "$Nodes\n0\n$EndNodes\n",
             ErrorCode::kEncoding);
  ExpectGmsh(kSquare22.substr(kSquare22.find("$Nodes")), ErrorCode::kEncoding);
  ExpectGmsh("", ErrorCode::kEndOfFile);
  // A count the text cannot hold is refused before allocating; a negative
  // count is malformed.
  ExpectGmsh(Square22With("$Nodes\n5\n", "$Nodes\n1000000000\n"),
             ErrorCode::kEndOfFile);
  ExpectGmsh(Square22With("$Nodes\n5\n", "$Nodes\n-5\n"), ErrorCode::kEncoding);
}

std::string Square41With(std::string_view from, std::string_view to) {
  std::string s(kSquare41);
  const std::size_t at = s.find(from);
  EXPECT_NE(at, std::string::npos) << from;
  s.replace(at, from.size(), to);
  return s;
}

TEST(MeshImport, Gmsh41Refusals) {
  // Parametric nodes; block sizes that disagree with the totals.
  ExpectGmsh(Square41With("2 1 0 4", "2 1 1 4"), ErrorCode::kUnsupported);
  ExpectGmsh(Square41With("2 5 10 99", "2 6 10 99"), ErrorCode::kEncoding);
  ExpectGmsh(Square41With("2 3 3 5", "2 4 3 5"), ErrorCode::kEncoding);
  ExpectGmsh(Square41With("2 1 2 2", "2 1 2 3"), ErrorCode::kEncoding);
}

void ExpectVtk(std::string_view text, ErrorCode code) {
  const Status s = ReadVtkMesh<2>(text).status();
  EXPECT_FALSE(s.ok()) << text;
  EXPECT_EQ(s.code(), code) << s.message() << "\n" << text;
}

std::string VtkWith(std::string_view from, std::string_view to) {
  std::string s(kSquareVtk);
  const std::size_t at = s.find(from);
  EXPECT_NE(at, std::string::npos) << from;
  s.replace(at, from.size(), to);
  return s;
}

TEST(MeshImport, VtkRefusals) {
  ExpectVtk(VtkWith("# vtk", "# VTK"), ErrorCode::kEncoding);
  ExpectVtk(VtkWith("Version 2.0", "Version 5.1"), ErrorCode::kVersion);
  ExpectVtk(VtkWith("Version 2.0", "Version 1.0"), ErrorCode::kVersion);
  ExpectVtk(VtkWith("ASCII", "BINARY"), ErrorCode::kUnsupported);
  ExpectVtk(VtkWith("ASCII", "TEXT"), ErrorCode::kEncoding);
  ExpectVtk(VtkWith("UNSTRUCTURED_GRID", "POLYDATA"), ErrorCode::kUnsupported);
  ExpectVtk(VtkWith("POINTS 5 double", "POINTS 5 int"),
            ErrorCode::kUnsupported);
  // A polygon (7); a triangle among quads would be a mix, and a
  // tetrahedron is of higher dimension.
  ExpectVtk(VtkWith("5\n5\n1\n", "7\n5\n1\n"), ErrorCode::kUnsupported);
  ExpectVtk(VtkWith("3 0 3 2\n1 4", "4 0 3 2 1\n1 4"), ErrorCode::kEncoding);
  ExpectVtk(VtkWith("CELLS 4 13\n2 0 1\n3 0 1 2\n3 0 3 2\n1 4\n"
                    "CELL_TYPES 4\n3\n5\n5\n1",
                    "CELLS 4 14\n2 0 1\n3 0 1 2\n4 0 1 2 3\n1 4\n"
                    "CELL_TYPES 4\n3\n5\n9\n1"),
            ErrorCode::kUnsupported);
  ExpectVtk(VtkWith("CELLS 4 13\n2 0 1\n3 0 1 2\n3 0 3 2\n1 4\n"
                    "CELL_TYPES 4\n3\n5\n5\n1",
                    "CELLS 4 14\n2 0 1\n3 0 1 2\n4 0 1 2 3\n1 4\n"
                    "CELL_TYPES 4\n3\n5\n10\n1"),
            ErrorCode::kInvalidArgument);
  // Counts that disagree; a point that is not listed; truncation; a count
  // the text cannot hold.
  ExpectVtk(VtkWith("CELL_TYPES 4", "CELL_TYPES 3"), ErrorCode::kEncoding);
  ExpectVtk(VtkWith("CELLS 4 13", "CELLS 4 14"), ErrorCode::kEncoding);
  ExpectVtk(VtkWith("3 0 3 2", "3 0 5 2"), ErrorCode::kEncoding);
  ExpectVtk(kSquareVtk.substr(0, kSquareVtk.find("CELLS")),
            ErrorCode::kEndOfFile);
  ExpectVtk(VtkWith("POINTS 5 double", "POINTS 900000000 double"),
            ErrorCode::kEndOfFile);
  // A connectivity size the text cannot hold: refused before allocating
  // 8 * 10^9 bytes.
  ExpectVtk(VtkWith("CELLS 4 13", "CELLS 4 1000000000"), ErrorCode::kEndOfFile);
  ExpectVtk(std::string(kSquareVtk.substr(0, kSquareVtk.find("CELLS"))) +
                "CELLS 1 1000000000\n",
            ErrorCode::kEndOfFile);
  // Four entries announced, seven bytes left after the size: three tokens
  // at most, as each needs a blank before it.
  ExpectVtk(std::string(kSquareVtk.substr(0, kSquareVtk.find("CELLS"))) +
                "CELLS 1 4 3 0 1 ",
            ErrorCode::kEndOfFile);
  // Two signs in a coordinate; a skipped vertex cell naming a point not
  // listed.
  ExpectVtk(VtkWith("1 0 0\n1 1 0", "+-1 0 0\n1 1 0"), ErrorCode::kEncoding);
  ExpectVtk(VtkWith("\n1 4\nCELL_TYPES", "\n1 7\nCELL_TYPES"),
            ErrorCode::kEncoding);
  ExpectVtk("", ErrorCode::kEncoding);
  ExpectVtk(VtkWith("0 1 0\n5 5 0", "0 1 2\n5 5 0"),
            ErrorCode::kInvalidArgument);
}

TEST(MeshImport, FilesAreReadThroughTheTextReaders) {
  const std::filesystem::path dir(::testing::TempDir());
  const std::filesystem::path msh = dir / "imce_mesh_import_square.msh";
  const std::filesystem::path vtk = dir / "imce_mesh_import_square.vtk";
  ASSERT_TRUE(WriteTextFile(msh, kSquare41).ok());
  ASSERT_TRUE(WriteTextFile(vtk, kSquareVtk).ok());
  ExpectSquare(ReadGmshMeshFile<2>(msh, 1 << 20));
  ExpectSquare(ReadVtkMeshFile<2>(vtk, 1 << 20));
  EXPECT_EQ(ReadGmshMeshFile<2>(msh, 16).status().code(), ErrorCode::kOverflow);
  EXPECT_EQ(ReadVtkMeshFile<2>(dir / "imce_mesh_import_missing.vtk", 1 << 20)
                .status()
                .code(),
            ErrorCode::kIo);
  std::filesystem::remove(msh);
  std::filesystem::remove(vtk);
}

}  // namespace
}  // namespace imce
