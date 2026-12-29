// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Import of unstructured meshes from Gmsh MSH and legacy VTK files
 *   (ASCII subsets).
 *
 * Written from the format descriptions (Gmsh reference manual, section
 * "MSH file format", versions 2.2 and 4.1; VTK "File Formats", legacy
 * format). Only the subset below is read; anything else is refused, never
 * guessed. The text is split into tokens at blanks (space, tab, CR, LF);
 * integers and reals are read with std::from_chars (a real may start
 * with one `+`, not followed by another sign).
 *
 * **Gmsh** (ReadGmshMesh()). `$MeshFormat` must come first, with version
 * `2.2` or `4.1` (else kVersion) and file type 0 (ASCII; else
 * kUnsupported). Sections `$Nodes` and `$Elements` are read, once each;
 * every other section is skipped up to its end line (a line that is
 * `$End` and the section's name). Version 4.1 nodes
 * must not be parametric (kUnsupported). Elements of types 1 (2-node
 * line), 2 (3-node triangle), 3 (4-node quadrangle), 4 (4-node
 * tetrahedron), 5 (8-node hexahedron) and 15 (point) are known; another
 * type is refused with kUnsupported. Elements of the mesh's dimension
 * become its cells, in file order, and must all be of one type
 * (kUnsupported for a mix); elements of lower dimension (boundary
 * entities) are skipped, after their nodes are checked to be listed
 * (kEncoding); an element of higher dimension is refused with
 * kInvalidArgument. Nodes are identified by their tags.
 *
 * **VTK** (ReadVtkMesh()). Line 1 is `# vtk DataFile Version 2.0`, `3.0`,
 * `4.0`, `4.1` or `4.2` (else kVersion: 5.1 has another cell layout);
 * line 2 is the title; line 3 is `ASCII` (`BINARY`: kUnsupported). Then
 * `DATASET UNSTRUCTURED_GRID` (another dataset: kUnsupported), `POINTS n
 * float|double`, `CELLS n size` with the vertex count before each cell,
 * and `CELL_TYPES n`; whatever follows (point and cell data) is not read.
 * Cell types 1 (vertex), 3 (line), 5 (triangle), 9 (quad), 10 (tetra)
 * and 12 (hexahedron) are known, others are refused with kUnsupported; the
 * cells of the mesh's dimension are kept as for Gmsh.
 *
 * Both readers keep only the nodes the kept cells use, in file order (so
 * vertex @f$i@f$ is the @f$i@f$-th such node), require the coordinates
 * beyond the mesh's dimension to be zero (kInvalidArgument), and build
 * the mesh with MakeUnstructuredMesh() (orientation repaired unless asked
 * otherwise). Malformed input (a missing or unexpected keyword, a token
 * that is not a number, a negative count, a count that disagrees with the
 * data or a node that is not listed) is refused with kEncoding, and input
 * that ends early with kEndOfFile. A count is checked against the tokens
 * left before anything is allocated: one larger than the rest of the input
 * can hold is refused with kEndOfFile.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_MESH_MESH_IMPORT_H_
#define IMCE_KERNELS_MESH_MESH_IMPORT_H_

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/io/file.h"
#include "imce/kernels/mesh/shapes.h"
#include "imce/kernels/mesh/unstructured_mesh.h"

namespace imce {

namespace internal_kernels_mesh_import {

using internal_kernels_unstructured_mesh::HostVector;
using internal_kernels_unstructured_mesh::MakeHostVector;

/// Splits text into blank-separated tokens.
class Tokens {
 public:
  /// @param[in] text The text.
  explicit Tokens(std::string_view text) noexcept : text_(text) {}

  /// @return The next token, or an empty view at the end.
  [[nodiscard]] std::string_view Next() noexcept {
    Skip();
    const std::size_t start = pos_;
    while (pos_ < text_.size() && !Blank(text_[pos_])) {
      ++pos_;
    }
    return text_.substr(start, pos_ - start);
  }
  /// @return The rest of the current line without its line end, and moves
  /// past the line end.
  [[nodiscard]] std::string_view Line() noexcept {
    const std::size_t start = pos_;
    while (pos_ < text_.size() && text_[pos_] != '\n') {
      ++pos_;
    }
    std::string_view line = text_.substr(start, pos_ - start);
    if (pos_ < text_.size()) {
      ++pos_;
    }
    while (!line.empty() &&
           (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) {
      line.remove_suffix(1);
    }
    return line;
  }
  /// @return Whether the whole text has been read.
  [[nodiscard]] bool AtEnd() const noexcept { return pos_ >= text_.size(); }
  /// @return An upper bound of the tokens left: each takes at least one
  /// byte and a blank before it, except a first token at the start of the
  /// text or right after a blank (half the bytes left, rounded down, or
  /// rounded up there).
  [[nodiscard]] std::size_t MaxLeft() const noexcept {
    const std::size_t left = text_.size() - pos_;
    const bool fresh = pos_ == 0 || Blank(text_[pos_ - 1]);
    return fresh ? (left + 1) / 2 : left / 2;
  }

 private:
  [[nodiscard]] static bool Blank(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
  }
  void Skip() noexcept {
    while (pos_ < text_.size() && Blank(text_[pos_])) {
      ++pos_;
    }
  }

  std::string_view text_;
  std::size_t pos_ = 0;
};

/**
 * @brief Reads the next token as a number of type `T`.
 * @param[in,out] t The tokens.
 * @param[out] value The number.
 * @return OK, kEndOfFile at the end, kEncoding for a token that is not
 *   wholly a number.
 */
template <typename T>
[[nodiscard]] Status Read(Tokens& t, T& value) noexcept {
  const std::string_view s = t.Next();
  if (s.empty()) {
    return Status(ErrorCode::kEndOfFile, "the input ends early");
  }
  const char* first = s.data();
  const char* last = s.data() + s.size();
  if constexpr (std::is_floating_point_v<T>) {
    // from_chars() takes no '+'; one is allowed before the digits (not
    // before another sign).
    if (*first == '+' && s.size() > 1 && s[1] != '-' && s[1] != '+') {
      ++first;
    }
  }
  const std::from_chars_result r = std::from_chars(first, last, value);
  if (r.ec != std::errc() || r.ptr != last) {
    return Status(ErrorCode::kEncoding, "a token is not a number");
  }
  return Status::Ok();
}

/**
 * @brief Reads the next token and requires it to be `word`.
 * @param[in,out] t The tokens.
 * @param[in] word The expected token.
 * @return OK, kEndOfFile at the end, or kEncoding.
 */
[[nodiscard]] inline Status Expect(Tokens& t, std::string_view word) noexcept {
  const std::string_view s = t.Next();
  if (s.empty()) {
    return Status(ErrorCode::kEndOfFile, "the input ends early");
  }
  if (s != word) {
    return Status(ErrorCode::kEncoding, "an expected keyword is missing");
  }
  return Status::Ok();
}

/**
 * @brief Reads a count and checks it against the tokens left.
 * @param[in,out] t The tokens.
 * @param[in] tokens_each The tokens each counted item takes at least.
 * @param[out] n The count.
 * @return OK, the failure of Read(), kEncoding for a negative count, or
 *   kEndOfFile for one the input left cannot hold.
 */
[[nodiscard]] inline Status ReadCount(Tokens& t, std::size_t tokens_each,
                                      extent_t& n) noexcept {
  Status s = Read(t, n);
  if (!s.ok()) {
    return s;
  }
  if (n < 0) {
    return Status(ErrorCode::kEncoding, "a count is negative");
  }
  if (static_cast<std::size_t>(n) > t.MaxLeft() / tokens_each) {
    return Status(ErrorCode::kEndOfFile,
                  "the input ends before the counted data");
  }
  return Status::Ok();
}

/// A cell type by a file's element code.
struct Known {
  int dimension = -1;  ///< Its dimension; -1 for an unknown code.
  int vertices = 0;    ///< Its vertex count.
  CellType type = CellType::kInterval;  ///< Its type (dimension >= 1).
};

/**
 * @brief The Gmsh element types this reader knows.
 * @param[in] code The type code.
 * @return The type, or dimension -1.
 */
[[nodiscard]] constexpr Known GmshType(int code) noexcept {
  switch (code) {
    case 1:
      return {1, 2, CellType::kInterval};
    case 2:
      return {2, 3, CellType::kTriangle};
    case 3:
      return {2, 4, CellType::kQuadrilateral};
    case 4:
      return {3, 4, CellType::kTetrahedron};
    case 5:
      return {3, 8, CellType::kHexahedron};
    case 15:
      return {0, 1, CellType::kInterval};
    default:
      return {};
  }
}

/**
 * @brief The VTK cell types this reader knows.
 * @param[in] code The type code.
 * @return The type, or dimension -1.
 */
[[nodiscard]] constexpr Known VtkType(int code) noexcept {
  switch (code) {
    case 1:
      return {0, 1, CellType::kInterval};
    case 3:
      return {1, 2, CellType::kInterval};
    case 5:
      return {2, 3, CellType::kTriangle};
    case 9:
      return {2, 4, CellType::kQuadrilateral};
    case 10:
      return {3, 4, CellType::kTetrahedron};
    case 12:
      return {3, 8, CellType::kHexahedron};
    default:
      return {};
  }
}

/// What a reader collects: nodes (identifier, three coordinates) and the
/// kept cells (node identifiers).
struct Collected {
  HostVector<index_t> ids;    ///< Node identifiers in file order.
  HostVector<double> xyz;     ///< Three coordinates per node.
  extent_t nodes = 0;         ///< Nodes read.
  HostVector<index_t> conn;   ///< Kept cells' node identifiers.
  extent_t cells = 0;         ///< Kept cells.
  HostVector<index_t> other;  ///< Skipped elements' node identifiers.
  extent_t others = 0;        ///< Identifiers in `other`.
  int type = -1;              ///< The kept cells' CellType, or -1.
  int dimension = 0;          ///< The mesh's dimension.
};

/**
 * @brief Records one element: skipped below the dimension (its node
 *   identifiers kept in `other`, to be checked), refused above it or when
 *   its type differs from the earlier cells'.
 * @param[in,out] c The collection; `conn` and `other` have room for the
 *   elements.
 * @param[in] k The element's type.
 * @param[in] nodes Its node identifiers.
 * @return OK, kInvalidArgument or kUnsupported.
 */
[[nodiscard]] inline Status Keep(Collected& c, const Known& k,
                                 const std::array<index_t, 8>& nodes) noexcept {
  if (k.dimension < c.dimension) {
    for (int j = 0; j < k.vertices; ++j) {
      c.other[c.others++] = nodes.at(static_cast<std::size_t>(j));
    }
    return Status::Ok();
  }
  if (k.dimension > c.dimension) {
    return Status(ErrorCode::kInvalidArgument,
                  "an element has a higher dimension than the mesh");
  }
  const int t = static_cast<int>(k.type);
  if (c.type >= 0 && c.type != t) {
    return Status(ErrorCode::kUnsupported, "the cells are of several types");
  }
  c.type = t;
  for (int j = 0; j < k.vertices; ++j) {
    c.conn[(c.cells * k.vertices) + j] = nodes.at(static_cast<std::size_t>(j));
  }
  ++c.cells;
  return Status::Ok();
}

/// A node identifier with its position in the file.
struct NodeRef {
  index_t id;    ///< The identifier.
  index_t file;  ///< The position.
};

/**
 * @brief Orders by identifier.
 * @param[in] a A reference.
 * @param[in] b Another.
 * @return Whether `a` comes first.
 */
[[nodiscard]] inline bool NodeLess(const NodeRef& a,
                                   const NodeRef& b) noexcept {
  return a.id < b.id;
}

/**
 * @brief Builds the mesh from what a reader collected (see the file
 *   comment).
 * @param[in] c The collection.
 * @param[in] orientation Passed to MakeUnstructuredMesh().
 * @return The mesh or the refusal.
 */
template <std::size_t Dim>
[[nodiscard]] Result<UnstructuredMesh<Dim>> Build(
    const Collected& c, MeshOrientation orientation) noexcept {
  if (c.cells == 0) {
    return Status(ErrorCode::kEncoding, "no cell of the mesh's dimension");
  }
  const auto type = static_cast<CellType>(c.type);
  const extent_t k = CellVertexCount(type);
  Result<HostVector<NodeRef>> refs = MakeHostVector<NodeRef>(c.nodes, {});
  Result<HostVector<index_t>> slot = MakeHostVector<index_t>(c.nodes, -1);
  Result<HostVector<index_t>> conn =
      MakeHostVector<index_t>(c.cells * k, index_t{});
  if (!refs.ok()) {
    return refs.status();
  }
  if (!slot.ok()) {
    return slot.status();
  }
  if (!conn.ok()) {
    return conn.status();
  }
  for (index_t i = 0; i < c.nodes; ++i) {
    (*refs)[i] = {c.ids[i], i};
  }
  std::sort(refs->begin(), refs->end(), NodeLess);
  for (index_t i = 1; i < c.nodes; ++i) {
    if ((*refs)[i].id == (*refs)[i - 1].id) {
      return Status(ErrorCode::kEncoding, "a node is listed twice");
    }
  }
  for (index_t i = 0; i < c.cells * k; ++i) {
    const NodeRef* r = std::lower_bound(refs->begin(), refs->end(),
                                        NodeRef{c.conn[i], 0}, NodeLess);
    if (r == refs->end() || r->id != c.conn[i]) {
      return Status(ErrorCode::kEncoding, "a cell names a node not listed");
    }
    (*conn)[i] = r->file;
    (*slot)[r->file] = 0;
  }
  for (index_t i = 0; i < c.others; ++i) {
    const NodeRef* r = std::lower_bound(refs->begin(), refs->end(),
                                        NodeRef{c.other[i], 0}, NodeLess);
    if (r == refs->end() || r->id != c.other[i]) {
      return Status(ErrorCode::kEncoding,
                    "a skipped element names a node not listed");
    }
  }
  extent_t used = 0;
  for (index_t i = 0; i < c.nodes; ++i) {
    (*slot)[i] = (*slot)[i] == 0 ? used++ : -1;
  }
  const auto d = static_cast<index_t>(Dim);
  Result<HostVector<double>> x = MakeHostVector<double>(used * d, 0.0);
  if (!x.ok()) {
    return x.status();
  }
  for (index_t i = 0; i < c.nodes; ++i) {
    if ((*slot)[i] < 0) {
      continue;
    }
    for (index_t a = 0; a < 3; ++a) {
      const double v = c.xyz[(3 * i) + a];
      if (a >= d && v != 0.0) {
        return Status(ErrorCode::kInvalidArgument,
                      "a node has a nonzero coordinate beyond the dimension");
      }
      if (a < d) {
        (*x)[((*slot)[i] * d) + a] = v;
      }
    }
  }
  for (index_t i = 0; i < c.cells * k; ++i) {
    (*conn)[i] = (*slot)[(*conn)[i]];
  }
  return MakeUnstructuredMesh<Dim>(type, x->span(), conn->span(), orientation);
}

/**
 * @brief Allocates room for `nodes` nodes and `elements` cells of up to
 *   eight vertices.
 * @param[in,out] c The collection.
 * @param[in] nodes The node count.
 * @param[in] elements The element count.
 * @return OK, kShape above kMaxMeshEntities, or an allocation failure.
 */
[[nodiscard]] inline Status Reserve(Collected& c, extent_t nodes,
                                    extent_t elements) noexcept {
  if (nodes > kMaxMeshEntities || elements > kMaxMeshEntities) {
    return Status(ErrorCode::kShape, "more than 2^31 nodes or cells");
  }
  if (nodes >= 0) {
    Result<HostVector<index_t>> ids = MakeHostVector<index_t>(nodes, 0);
    Result<HostVector<double>> xyz = MakeHostVector<double>(3 * nodes, 0.0);
    if (!ids.ok() || !xyz.ok()) {
      return ids.ok() ? xyz.status() : ids.status();
    }
    c.ids = std::move(*ids);
    c.xyz = std::move(*xyz);
  }
  if (elements >= 0) {
    Result<HostVector<index_t>> conn =
        MakeHostVector<index_t>(8 * elements, index_t{});
    if (!conn.ok()) {
      return conn.status();
    }
    Result<HostVector<index_t>> other =
        MakeHostVector<index_t>(8 * elements, index_t{});
    if (!other.ok()) {
      return other.status();
    }
    c.conn = std::move(*conn);
    c.other = std::move(*other);
  }
  return Status::Ok();
}

/**
 * @brief Reads the three coordinates of node `i`.
 * @param[in,out] t The tokens.
 * @param[in,out] c The collection.
 * @param[in] i The node's position.
 * @return OK or the failure of Read().
 */
[[nodiscard]] inline Status ReadXyz(Tokens& t, Collected& c,
                                    index_t i) noexcept {
  for (index_t a = 0; a < 3; ++a) {
    Status s = Read(t, c.xyz[(3 * i) + a]);
    if (!s.ok()) {
      return s;
    }
  }
  return Status::Ok();
}

/**
 * @brief Reads `$Nodes` of version 2.2.
 * @param[in,out] t The tokens.
 * @param[in,out] c The collected nodes and cells.
 * @return OK or the reason the text is refused.
 */
[[nodiscard]] inline Status GmshNodes2(Tokens& t, Collected& c) noexcept {
  extent_t n = 0;
  Status s = ReadCount(t, 4, n);
  if (s.ok()) {
    s = Reserve(c, n, -1);
  }
  for (index_t i = 0; s.ok() && i < n; ++i) {
    s = Read(t, c.ids[i]);
    if (s.ok()) {
      s = ReadXyz(t, c, i);
    }
  }
  c.nodes = n;
  return s.ok() ? Expect(t, "$EndNodes") : s;
}

/**
 * @brief Reads `$Nodes` of version 4.1.
 * @param[in,out] t The tokens.
 * @param[in,out] c The collected nodes and cells.
 * @return OK or the reason the text is refused.
 */
[[nodiscard]] inline Status GmshNodes4(Tokens& t, Collected& c) noexcept {
  extent_t blocks = 0;
  extent_t n = 0;
  index_t tag = 0;
  Status s = ReadCount(t, 4, blocks);
  if (s.ok()) {
    s = ReadCount(t, 4, n);
  }
  for (int k = 0; s.ok() && k < 2; ++k) {
    s = Read(t, tag);
  }
  if (s.ok()) {
    s = Reserve(c, n, -1);
  }
  index_t at = 0;
  for (index_t b = 0; s.ok() && b < blocks; ++b) {
    std::array<index_t, 3> head{};
    for (index_t& h : head) {
      s = s.ok() ? Read(t, h) : s;
    }
    extent_t m = 0;
    s = s.ok() ? ReadCount(t, 4, m) : s;
    if (s.ok() && head[2] != 0) {
      return Status(ErrorCode::kUnsupported, "parametric nodes");
    }
    if (s.ok() && m > n - at) {
      return Status(ErrorCode::kEncoding, "a count disagrees with the data");
    }
    for (index_t i = 0; s.ok() && i < m; ++i) {
      s = Read(t, c.ids[at + i]);
    }
    for (index_t i = 0; s.ok() && i < m; ++i) {
      s = ReadXyz(t, c, at + i);
    }
    at += m;
  }
  if (s.ok() && at != n) {
    return Status(ErrorCode::kEncoding, "a count disagrees with the data");
  }
  c.nodes = n;
  return s.ok() ? Expect(t, "$EndNodes") : s;
}

/**
 * @brief Reads one element's nodes after its type is known.
 * @param[in,out] t The tokens.
 * @param[in,out] c The collection.
 * @param[in] code The Gmsh type code.
 * @return OK, the failure of Read() or Keep(), or kUnsupported.
 */
[[nodiscard]] inline Status GmshElementNodes(Tokens& t, Collected& c,
                                             int code) noexcept {
  const Known k = GmshType(code);
  if (k.dimension < 0) {
    return Status(ErrorCode::kUnsupported, "an element type is not known");
  }
  std::array<index_t, 8> nodes{};
  for (int j = 0; j < k.vertices; ++j) {
    Status s = Read(t, nodes.at(static_cast<std::size_t>(j)));
    if (!s.ok()) {
      return s;
    }
  }
  return Keep(c, k, nodes);
}

/**
 * @brief Reads `$Elements` of version 2.2.
 * @param[in,out] t The tokens.
 * @param[in,out] c The collected nodes and cells.
 * @return OK or the reason the text is refused.
 */
[[nodiscard]] inline Status GmshElements2(Tokens& t, Collected& c) noexcept {
  extent_t n = 0;
  Status s = ReadCount(t, 4, n);
  if (s.ok()) {
    s = Reserve(c, -1, n);
  }
  for (index_t i = 0; s.ok() && i < n; ++i) {
    index_t tag = 0;
    int code = 0;
    extent_t tags = 0;
    s = Read(t, tag);
    s = s.ok() ? Read(t, code) : s;
    s = s.ok() ? ReadCount(t, 1, tags) : s;
    for (index_t j = 0; s.ok() && j < tags; ++j) {
      s = Read(t, tag);
    }
    s = s.ok() ? GmshElementNodes(t, c, code) : s;
  }
  return s.ok() ? Expect(t, "$EndElements") : s;
}

/**
 * @brief Reads `$Elements` of version 4.1.
 * @param[in,out] t The tokens.
 * @param[in,out] c The collected nodes and cells.
 * @return OK or the reason the text is refused.
 */
[[nodiscard]] inline Status GmshElements4(Tokens& t, Collected& c) noexcept {
  extent_t blocks = 0;
  extent_t n = 0;
  index_t tag = 0;
  Status s = ReadCount(t, 4, blocks);
  s = s.ok() ? ReadCount(t, 2, n) : s;
  for (int k = 0; s.ok() && k < 2; ++k) {
    s = Read(t, tag);
  }
  s = s.ok() ? Reserve(c, -1, n) : s;
  extent_t at = 0;
  for (index_t b = 0; s.ok() && b < blocks; ++b) {
    index_t entity = 0;
    int code = 0;
    extent_t m = 0;
    s = Read(t, entity);
    s = s.ok() ? Read(t, entity) : s;
    s = s.ok() ? Read(t, code) : s;
    s = s.ok() ? ReadCount(t, 2, m) : s;
    if (s.ok() && m > n - at) {
      return Status(ErrorCode::kEncoding, "a count disagrees with the data");
    }
    for (index_t i = 0; s.ok() && i < m; ++i) {
      s = Read(t, tag);
      s = s.ok() ? GmshElementNodes(t, c, code) : s;
    }
    at += m;
  }
  if (s.ok() && at != n) {
    return Status(ErrorCode::kEncoding, "a count disagrees with the data");
  }
  return s.ok() ? Expect(t, "$EndElements") : s;
}

/**
 * @brief Reads `$MeshFormat`.
 * @param[in,out] t The tokens.
 * @param[out] version 2 or 4.
 * @return OK, kEncoding, kVersion or kUnsupported.
 */
[[nodiscard]] inline Status GmshFormat(Tokens& t, int& version) noexcept {
  Status s = Expect(t, "$MeshFormat");
  if (!s.ok()) {
    return s;
  }
  const std::string_view v = t.Next();
  if (v != "2.2" && v != "4.1") {
    return v.empty() ? Status(ErrorCode::kEndOfFile, "the input ends early")
                     : Status(ErrorCode::kVersion,
                              "the MSH version is not 2.2 or 4.1");
  }
  version = v == "2.2" ? 2 : 4;
  int file_type = 0;
  int data_size = 0;
  s = Read(t, file_type);
  s = s.ok() ? Read(t, data_size) : s;
  if (s.ok() && file_type != 0) {
    return Status(ErrorCode::kUnsupported, "a binary MSH file");
  }
  return s.ok() ? Expect(t, "$EndMeshFormat") : s;
}

/**
 * @brief Skips a section up to its end line: the first later line that,
 *   without leading and trailing blanks, is `$End` followed by the
 *   section's name (so the word inside a quoted name does not end it).
 * @param[in,out] t The tokens, just after the section's name.
 * @param[in] name The section's name, with its `$`.
 * @return OK or kEndOfFile.
 */
[[nodiscard]] inline Status SkipSection(Tokens& t,
                                        std::string_view name) noexcept {
  (void)t.Line();  // the rest of the line that names the section
  while (!t.AtEnd()) {
    std::string_view line = t.Line();
    while (!line.empty() && (line.front() == ' ' || line.front() == '\t')) {
      line.remove_prefix(1);
    }
    if (line.size() == name.size() + 3 && line.starts_with("$End") &&
        line.substr(4) == name.substr(1)) {
      return Status::Ok();
    }
  }
  return Status(ErrorCode::kEndOfFile, "a section has no end");
}

/**
 * @brief Reads a Gmsh text into `c` (see ReadGmshMesh()).
 * @param[in] text The text.
 * @param[out] c The collected nodes and cells.
 * @return OK or the reason the text is refused.
 */
[[nodiscard]] inline Status GmshRead(std::string_view text,
                                     Collected& c) noexcept {
  Tokens t(text);
  int version = 0;
  Status s = GmshFormat(t, version);
  bool nodes = false;
  bool elements = false;
  for (std::string_view w = s.ok() ? t.Next() : std::string_view();
       s.ok() && !w.empty(); w = t.Next()) {
    if (w == "$Nodes" && !nodes) {
      nodes = true;
      s = version == 2 ? GmshNodes2(t, c) : GmshNodes4(t, c);
    } else if (w == "$Elements" && !elements) {
      elements = true;
      s = version == 2 ? GmshElements2(t, c) : GmshElements4(t, c);
    } else if (w.size() > 1 && w[0] == '$' && w != "$Nodes" &&
               w != "$Elements" && !w.starts_with("$End")) {
      s = SkipSection(t, w);
    } else {
      s = Status(ErrorCode::kEncoding, "unexpected text between sections");
    }
  }
  if (s.ok() && !(nodes && elements)) {
    s = Status(ErrorCode::kEncoding,
               "a $Nodes or $Elements section is missing");
  }
  return s;
}

/**
 * @brief Reads the three header lines of a legacy VTK file.
 * @param[in,out] t The tokens.
 * @return OK, kVersion, kUnsupported, kEncoding or kEndOfFile.
 */
[[nodiscard]] inline Status VtkHeader(Tokens& t) noexcept {
  constexpr std::string_view kMagic = "# vtk DataFile Version ";
  const std::string_view first = t.Line();
  if (!first.starts_with(kMagic)) {
    return Status(ErrorCode::kEncoding, "not a legacy VTK file");
  }
  const std::string_view v = first.substr(kMagic.size());
  if (v != "2.0" && v != "3.0" && v != "4.0" && v != "4.1" && v != "4.2") {
    return Status(ErrorCode::kVersion, "the VTK version is not 2.0 to 4.2");
  }
  (void)t.Line();  // the title
  const std::string_view format = t.Line();
  if (format == "BINARY") {
    return Status(ErrorCode::kUnsupported, "a binary VTK file");
  }
  if (format != "ASCII") {
    return format.empty() && t.MaxLeft() == 0
               ? Status(ErrorCode::kEndOfFile, "the input ends early")
               : Status(ErrorCode::kEncoding, "the format line is not ASCII");
  }
  Status s = Expect(t, "DATASET");
  if (!s.ok()) {
    return s;
  }
  const std::string_view d = t.Next();
  if (d != "UNSTRUCTURED_GRID") {
    return d.empty() ? Status(ErrorCode::kEndOfFile, "the input ends early")
                     : Status(ErrorCode::kUnsupported,
                              "the dataset is not an unstructured grid");
  }
  return Status::Ok();
}

/**
 * @brief Reads `POINTS n type` and the coordinates.
 * @param[in,out] t The tokens.
 * @param[in,out] c The collected nodes and cells.
 * @return OK or the reason the text is refused.
 */
[[nodiscard]] inline Status VtkPoints(Tokens& t, Collected& c) noexcept {
  extent_t n = 0;
  Status s = Expect(t, "POINTS");
  s = s.ok() ? ReadCount(t, 3, n) : s;
  if (!s.ok()) {
    return s;
  }
  const std::string_view type = t.Next();
  if (type != "float" && type != "double") {
    return type.empty() ? Status(ErrorCode::kEndOfFile, "the input ends early")
                        : Status(ErrorCode::kUnsupported,
                                 "the point type is not float or double");
  }
  s = Reserve(c, n, -1);
  for (index_t i = 0; s.ok() && i < n; ++i) {
    c.ids[i] = i;
    s = ReadXyz(t, c, i);
  }
  c.nodes = n;
  return s;
}

/**
 * @brief Reads `CELLS n size`, the cells and `CELL_TYPES`.
 * @param[in,out] t The tokens.
 * @param[in,out] c The collected nodes and cells.
 * @return OK or the reason the text is refused.
 */
[[nodiscard]] inline Status VtkCells(Tokens& t, Collected& c) noexcept {
  extent_t n = 0;
  extent_t size = 0;
  Status s = Expect(t, "CELLS");
  s = s.ok() ? ReadCount(t, 2, n) : s;
  s = s.ok() ? ReadCount(t, 1, size) : s;
  if (s.ok() && size < 2 * n) {
    s = Status(ErrorCode::kEncoding, "a count disagrees with the data");
  }
  if (!s.ok()) {
    return s;  // before allocating for a count the text cannot hold
  }
  Result<HostVector<index_t>> raw = MakeHostVector<index_t>(size, 0);
  if (!raw.ok()) {
    return raw.status();
  }
  for (index_t i = 0; s.ok() && i < size; ++i) {
    s = Read(t, (*raw)[i]);
  }
  extent_t types = 0;
  s = s.ok() ? Expect(t, "CELL_TYPES") : s;
  s = s.ok() ? ReadCount(t, 1, types) : s;
  if (s.ok() && types != n) {
    s = Status(ErrorCode::kEncoding, "a count disagrees with the data");
  }
  s = s.ok() ? Reserve(c, -1, n) : s;
  index_t at = 0;
  for (index_t i = 0; s.ok() && i < n; ++i) {
    int code = 0;
    s = Read(t, code);
    const Known k = VtkType(code);
    if (s.ok() && k.dimension < 0) {
      return Status(ErrorCode::kUnsupported, "a cell type is not known");
    }
    if (s.ok() && (at >= size || (*raw)[at] != k.vertices ||
                   size - at - 1 < k.vertices)) {
      return Status(ErrorCode::kEncoding, "a cell's vertex count is wrong");
    }
    std::array<index_t, 8> nodes{};
    for (int j = 0; s.ok() && j < k.vertices; ++j) {
      nodes.at(static_cast<std::size_t>(j)) = (*raw)[at + 1 + j];
    }
    at += 1 + k.vertices;
    s = s.ok() ? Keep(c, k, nodes) : s;
  }
  if (s.ok() && at != size) {
    s = Status(ErrorCode::kEncoding, "a count disagrees with the data");
  }
  return s;
}

}  // namespace internal_kernels_mesh_import

/**
 * @brief An unstructured mesh from the text of a Gmsh MSH file, version
 *   2.2 or 4.1, ASCII (see the file comment).
 * @tparam Dim The mesh's dimension, 1 to 3.
 * @param[in] text The file's contents.
 * @param[in] orientation Passed to MakeUnstructuredMesh().
 * @return The mesh; kVersion, kUnsupported, kInvalidArgument, kEncoding or
 *   kEndOfFile as the file comment says; kShape for more than
 *   kMaxMeshEntities nodes or elements; or the refusal of
 *   MakeUnstructuredMesh().
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] Result<UnstructuredMesh<Dim>> ReadGmshMesh(
    std::string_view text,
    MeshOrientation orientation = MeshOrientation::kRepair) noexcept {
  namespace detail = internal_kernels_mesh_import;
  detail::Collected c;
  c.dimension = static_cast<int>(Dim);
  Status s = detail::GmshRead(text, c);
  if (!s.ok()) {
    return s;
  }
  return detail::Build<Dim>(c, orientation);
}

/**
 * @brief An unstructured mesh from the text of a legacy VTK file, version
 *   2.0 to 4.2, ASCII, dataset UNSTRUCTURED_GRID (see the file comment).
 * @tparam Dim The mesh's dimension, 1 to 3.
 * @param[in] text The file's contents.
 * @param[in] orientation Passed to MakeUnstructuredMesh().
 * @return As ReadGmshMesh().
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] Result<UnstructuredMesh<Dim>> ReadVtkMesh(
    std::string_view text,
    MeshOrientation orientation = MeshOrientation::kRepair) noexcept {
  namespace detail = internal_kernels_mesh_import;
  detail::Tokens t(text);
  detail::Collected c;
  c.dimension = static_cast<int>(Dim);
  Status s = detail::VtkHeader(t);
  s = s.ok() ? detail::VtkPoints(t, c) : s;
  s = s.ok() ? detail::VtkCells(t, c) : s;
  if (!s.ok()) {
    return s;
  }
  return detail::Build<Dim>(c, orientation);
}

/**
 * @brief ReadGmshMesh() of a file's contents.
 * @tparam Dim The mesh's dimension, 1 to 3.
 * @param[in] path The file.
 * @param[in] maximum_bytes The largest file accepted.
 * @param[in] orientation Passed to MakeUnstructuredMesh().
 * @return The mesh, or the failure of ReadTextFile() or ReadGmshMesh().
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] Result<UnstructuredMesh<Dim>> ReadGmshMeshFile(
    const std::filesystem::path& path, std::size_t maximum_bytes,
    MeshOrientation orientation = MeshOrientation::kRepair) noexcept {
  Result<std::string> text = ReadTextFile(path, maximum_bytes);
  if (!text.ok()) {
    return text.status();
  }
  return ReadGmshMesh<Dim>(*text, orientation);
}

/**
 * @brief ReadVtkMesh() of a file's contents.
 * @tparam Dim The mesh's dimension, 1 to 3.
 * @param[in] path The file.
 * @param[in] maximum_bytes The largest file accepted.
 * @param[in] orientation Passed to MakeUnstructuredMesh().
 * @return The mesh, or the failure of ReadTextFile() or ReadVtkMesh().
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] Result<UnstructuredMesh<Dim>> ReadVtkMeshFile(
    const std::filesystem::path& path, std::size_t maximum_bytes,
    MeshOrientation orientation = MeshOrientation::kRepair) noexcept {
  Result<std::string> text = ReadTextFile(path, maximum_bytes);
  if (!text.ok()) {
    return text.status();
  }
  return ReadVtkMesh<Dim>(*text, orientation);
}

}  // namespace imce

#endif  // IMCE_KERNELS_MESH_MESH_IMPORT_H_
