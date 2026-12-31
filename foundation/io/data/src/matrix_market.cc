// SPDX-License-Identifier: Apache-2.0
#include "imce/foundation/io/data/matrix_market.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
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
#include "imce/foundation/io/file.h"

namespace imce {
namespace internal_foundation_io_data {
namespace {

// The shortest text of a coordinate entry line: "1 1 0\n".
constexpr std::size_t kShortestEntryLine = 6;
// The shortest text of an array value line: "0\n".
constexpr std::size_t kShortestValueLine = 2;
constexpr std::size_t kBannerFields = 5;

Status MmError(ErrorCode code, std::string_view message) noexcept {
  return Status(code, message);
}

// Splits `line` at runs of spaces and tabs; leading and trailing ones are
// ignored. Stops after `limit` + 1 fields.
std::size_t SplitTokens(std::string_view line, std::string_view* tokens,
                        std::size_t limit) noexcept {
  std::size_t count = 0;
  std::size_t at = 0;
  while (at < line.size() && count <= limit) {
    while (at < line.size() && (line[at] == ' ' || line[at] == '\t')) {
      ++at;
    }
    if (at == line.size()) {
      break;
    }
    const std::size_t start = at;
    while (at < line.size() && line[at] != ' ' && line[at] != '\t') {
      ++at;
    }
    if (count < limit) {
      tokens[count] = line.substr(start, at - start);  // NOLINT
    }
    ++count;
  }
  return count;
}

bool EqualsIgnoringCase(std::string_view a, std::string_view b) noexcept {
  if (a.size() != b.size()) {
    return false;
  }
  for (std::size_t i = 0; i < a.size(); ++i) {
    const char x =
        (a[i] >= 'A' && a[i] <= 'Z') ? static_cast<char>(a[i] + 32) : a[i];
    if (x != b[i]) {
      return false;
    }
  }
  return true;
}

// Splits text (which ends in '\n') into lines, one at a time.
class Lines {
 public:
  explicit Lines(std::string_view text) noexcept : text_(text) {}
  [[nodiscard]] bool done() const noexcept { return at_ >= text_.size(); }
  [[nodiscard]] std::size_t remaining() const noexcept {
    return text_.size() - at_;
  }
  std::string_view Next() noexcept {
    const std::size_t end = text_.find('\n', at_);
    const std::string_view line = text_.substr(at_, end - at_);
    at_ = end + 1;
    return line;
  }

 private:
  std::string_view text_;
  std::size_t at_ = 0;
};

Status ParseBanner(std::string_view line, MatrixMarketMatrix& matrix) {
  std::array<std::string_view, kBannerFields> t{};
  if (SplitTokens(line, t.data(), t.size()) != kBannerFields ||
      t[0] != "%%MatrixMarket") {
    return MmError(ErrorCode::kEncoding, "Matrix Market: bad banner");
  }
  if (EqualsIgnoringCase(t[1], "vector")) {
    return MmError(ErrorCode::kUnsupported,
                   "Matrix Market: unsupported object");
  }
  if (!EqualsIgnoringCase(t[1], "matrix")) {
    return MmError(ErrorCode::kEncoding, "Matrix Market: unknown object");
  }
  if (EqualsIgnoringCase(t[2], "coordinate")) {
    matrix.format = MatrixMarketFormat::kCoordinate;
  } else if (EqualsIgnoringCase(t[2], "array")) {
    matrix.format = MatrixMarketFormat::kArray;
  } else {
    return MmError(ErrorCode::kEncoding, "Matrix Market: unknown format");
  }
  if (EqualsIgnoringCase(t[3], "integer") ||
      EqualsIgnoringCase(t[3], "complex") ||
      EqualsIgnoringCase(t[3], "pattern")) {
    return MmError(ErrorCode::kUnsupported, "Matrix Market: unsupported field");
  }
  if (!EqualsIgnoringCase(t[3], "real")) {
    return MmError(ErrorCode::kEncoding, "Matrix Market: unknown field");
  }
  if (EqualsIgnoringCase(t[4], "skew-symmetric") ||
      EqualsIgnoringCase(t[4], "hermitian")) {
    return MmError(ErrorCode::kUnsupported,
                   "Matrix Market: unsupported symmetry");
  }
  if (EqualsIgnoringCase(t[4], "general")) {
    matrix.symmetry = MatrixMarketSymmetry::kGeneral;
  } else if (EqualsIgnoringCase(t[4], "symmetric")) {
    matrix.symmetry = MatrixMarketSymmetry::kSymmetric;
  } else {
    return MmError(ErrorCode::kEncoding, "Matrix Market: unknown symmetry");
  }
  if (matrix.format == MatrixMarketFormat::kArray &&
      matrix.symmetry == MatrixMarketSymmetry::kSymmetric) {
    return MmError(ErrorCode::kUnsupported, "Matrix Market: array symmetric");
  }
  return Status::Ok();
}

Status ParseInteger(std::string_view token, std::int64_t& value) noexcept {
  const NumberParse parsed = ParseUnsigned(token, value);
  if (parsed == NumberParse::kInvalid) {
    return MmError(ErrorCode::kEncoding, "Matrix Market: invalid integer");
  }
  if (parsed == NumberParse::kOutOfRange) {
    return MmError(ErrorCode::kShape, "Matrix Market: size out of range");
  }
  return Status::Ok();
}

Status ParseValue(std::string_view token, double& value) noexcept {
  const NumberParse parsed = ParseDouble(token, true, true, value);
  if (parsed == NumberParse::kInvalid) {
    return MmError(ErrorCode::kEncoding, "Matrix Market: invalid number");
  }
  if (parsed == NumberParse::kOutOfRange) {
    return MmError(ErrorCode::kEncoding, "Matrix Market: number out of range");
  }
  return Status::Ok();
}

// Whether `entries` <= a * b, for a, b in [0, 2^62] and entries below
// 2^63, without forming the product: ceil(entries / a) <= b.
bool AtMostProduct(std::uint64_t entries, std::uint64_t a,
                   std::uint64_t b) noexcept {
  if (a == 0 || b == 0) {
    return entries == 0;
  }
  return (entries + a - 1) / a <= b;
}

// Whether `entries` fit the positions of the matrix: rows * columns, or the
// n (n + 1) / 2 positions of the lower triangle for symmetric.
bool EntriesFit(const MatrixMarketMatrix& matrix,
                std::uint64_t entries) noexcept {
  const auto rows = static_cast<std::uint64_t>(matrix.rows);
  if (matrix.symmetry == MatrixMarketSymmetry::kSymmetric) {
    return rows % 2 == 0 ? AtMostProduct(entries, rows / 2, rows + 1)
                         : AtMostProduct(entries, rows, (rows + 1) / 2);
  }
  return AtMostProduct(entries, rows,
                       static_cast<std::uint64_t>(matrix.columns));
}

Status ParseSize(std::string_view line, MatrixMarketMatrix& matrix,
                 std::uint64_t& entries) {
  const bool coordinate = matrix.format == MatrixMarketFormat::kCoordinate;
  const std::size_t expected = coordinate ? 3 : 2;
  std::array<std::string_view, 3> t{};
  if (SplitTokens(line, t.data(), t.size()) != expected) {
    return MmError(ErrorCode::kEncoding, "Matrix Market: bad size line");
  }
  std::array<std::int64_t, 3> n{};
  for (std::size_t i = 0; i < expected; ++i) {
    if (Status parsed = ParseInteger(t[i], n[i]); !parsed.ok()) {
      return parsed;
    }
  }
  if (static_cast<std::uint64_t>(n[0]) > kMaximumExtent ||
      static_cast<std::uint64_t>(n[1]) > kMaximumExtent) {
    return MmError(ErrorCode::kShape, "Matrix Market: size out of range");
  }
  matrix.rows = n[0];
  matrix.columns = n[1];
  if (matrix.symmetry == MatrixMarketSymmetry::kSymmetric &&
      matrix.rows != matrix.columns) {
    return MmError(ErrorCode::kShape, "Matrix Market: not square");
  }
  if (coordinate) {
    entries = static_cast<std::uint64_t>(n[2]);
    if (!EntriesFit(matrix, entries)) {
      return MmError(ErrorCode::kShape, "Matrix Market: size out of range");
    }
  } else {
    const auto rows = static_cast<std::uint64_t>(matrix.rows);
    const auto columns = static_cast<std::uint64_t>(matrix.columns);
    if (rows != 0 && columns > kMaximumExtent / rows) {
      return MmError(ErrorCode::kShape, "Matrix Market: size out of range");
    }
    entries = rows * columns;
  }
  return Status::Ok();
}

Status ParseEntry(std::string_view line, MatrixMarketMatrix& matrix) {
  if (matrix.format == MatrixMarketFormat::kArray) {
    std::array<std::string_view, 1> t{};
    double value = 0.0;
    if (SplitTokens(line, t.data(), t.size()) != 1) {
      return MmError(ErrorCode::kEncoding, "Matrix Market: bad entry line");
    }
    if (Status parsed = ParseValue(t[0], value); !parsed.ok()) {
      return parsed;
    }
    matrix.values.push_back(value);
    return Status::Ok();
  }
  std::array<std::string_view, 3> t{};
  if (SplitTokens(line, t.data(), t.size()) != 3) {
    return MmError(ErrorCode::kEncoding, "Matrix Market: bad entry line");
  }
  std::int64_t row = 0;
  std::int64_t column = 0;
  double value = 0.0;
  for (const auto& [token, target] :
       {std::pair<std::string_view, std::int64_t*>{t[0], &row},
        std::pair<std::string_view, std::int64_t*>{t[1], &column}}) {
    const NumberParse parsed = ParseUnsigned(token, *target);
    if (parsed == NumberParse::kInvalid) {
      return MmError(ErrorCode::kEncoding, "Matrix Market: invalid integer");
    }
    if (parsed == NumberParse::kOutOfRange) {
      return MmError(ErrorCode::kIndex, "Matrix Market: index out of range");
    }
  }
  if (Status parsed = ParseValue(t[2], value); !parsed.ok()) {
    return parsed;
  }
  if (row < 1 || row > matrix.rows || column < 1 || column > matrix.columns) {
    return MmError(ErrorCode::kIndex, "Matrix Market: index out of range");
  }
  if (matrix.symmetry == MatrixMarketSymmetry::kSymmetric && row < column) {
    return MmError(ErrorCode::kIndex,
                   "Matrix Market: entry above the diagonal");
  }
  matrix.row_indices.push_back(row - 1);
  matrix.column_indices.push_back(column - 1);
  matrix.values.push_back(value);
  return Status::Ok();
}

// Reads the comment and empty lines after the banner, then the size line.
Status ParsePreamble(Lines& lines, MatrixMarketMatrix& matrix,
                     std::uint64_t& entries) {
  while (!lines.done()) {
    const std::string_view line = lines.Next();
    if (line.empty() || line.front() == '%') {
      continue;
    }
    return ParseSize(line, matrix, entries);
  }
  return MmError(ErrorCode::kEncoding, "Matrix Market: missing size line");
}

Result<MatrixMarketMatrix> Parse(std::string_view text) {
  if (text.empty() || text.back() != '\n') {
    return MmError(ErrorCode::kEncoding, "Matrix Market: line not terminated");
  }
  if (text.find('\r') != std::string_view::npos) {
    return MmError(ErrorCode::kEncoding, "Matrix Market: carriage return");
  }
  MatrixMarketMatrix matrix;
  Lines lines(text);
  if (Status banner = ParseBanner(lines.Next(), matrix); !banner.ok()) {
    return banner;
  }
  std::uint64_t entries = 0;
  if (Status size = ParsePreamble(lines, matrix, entries); !size.ok()) {
    return size;
  }
  const bool coordinate = matrix.format == MatrixMarketFormat::kCoordinate;
  const std::size_t shortest =
      coordinate ? kShortestEntryLine : kShortestValueLine;
  if (entries > lines.remaining() / shortest) {
    return MmError(ErrorCode::kEncoding, "Matrix Market: missing entries");
  }
  const auto count = static_cast<std::size_t>(entries);
  if (coordinate) {
    matrix.row_indices.reserve(count);
    matrix.column_indices.reserve(count);
  }
  matrix.values.reserve(count);
  for (std::size_t i = 0; i < count; ++i) {
    if (lines.done()) {
      return MmError(ErrorCode::kEncoding, "Matrix Market: missing entries");
    }
    if (Status entry = ParseEntry(lines.Next(), matrix); !entry.ok()) {
      return entry;
    }
  }
  if (!lines.done()) {
    return MmError(ErrorCode::kEncoding, "Matrix Market: trailing data");
  }
  return matrix;
}

Status CheckForFormat(const MatrixMarketMatrix& matrix) noexcept {
  const bool coordinate = matrix.format == MatrixMarketFormat::kCoordinate;
  if (!coordinate && matrix.format != MatrixMarketFormat::kArray) {
    return MmError(ErrorCode::kInvalidArgument,
                   "Matrix Market: unknown format");
  }
  const bool symmetric = matrix.symmetry == MatrixMarketSymmetry::kSymmetric;
  if (!symmetric && matrix.symmetry != MatrixMarketSymmetry::kGeneral) {
    return MmError(ErrorCode::kInvalidArgument,
                   "Matrix Market: unknown symmetry");
  }
  if (!coordinate && symmetric) {
    return MmError(ErrorCode::kUnsupported, "Matrix Market: array symmetric");
  }
  const auto in_range = [](std::int64_t size) {
    return size >= 0 && static_cast<std::uint64_t>(size) <= kMaximumExtent;
  };
  if (!in_range(matrix.rows) || !in_range(matrix.columns)) {
    return MmError(ErrorCode::kShape, "Matrix Market: size out of range");
  }
  if (symmetric && matrix.rows != matrix.columns) {
    return MmError(ErrorCode::kShape, "Matrix Market: not square");
  }
  if (coordinate
          ? matrix.row_indices.size() != matrix.values.size() ||
                matrix.column_indices.size() != matrix.values.size()
          : !matrix.row_indices.empty() || !matrix.column_indices.empty()) {
    return MmError(ErrorCode::kShape, "Matrix Market: index vectors");
  }
  // The reader refuses more entries than positions; so does the writer.
  if (coordinate && !EntriesFit(matrix, matrix.values.size())) {
    return MmError(ErrorCode::kShape, "Matrix Market: size out of range");
  }
  const auto rows = static_cast<std::uint64_t>(matrix.rows);
  const auto columns = static_cast<std::uint64_t>(matrix.columns);
  if (!coordinate && ((rows != 0 && columns > kMaximumExtent / rows) ||
                      matrix.values.size() != rows * columns)) {
    return MmError(ErrorCode::kShape, "Matrix Market: array length");
  }
  for (std::size_t i = 0; coordinate && i < matrix.values.size(); ++i) {
    const std::int64_t row = matrix.row_indices[i];
    const std::int64_t column = matrix.column_indices[i];
    if (row < 0 || row >= matrix.rows || column < 0 ||
        column >= matrix.columns) {
      return MmError(ErrorCode::kIndex, "Matrix Market: index out of range");
    }
    if (symmetric && row < column) {
      return MmError(ErrorCode::kIndex,
                     "Matrix Market: entry above the diagonal");
    }
  }
  for (const double value : matrix.values) {
    if (!std::isfinite(value)) {
      return MmError(ErrorCode::kInvalidArgument,
                     "Matrix Market: non-finite value");
    }
  }
  return Status::Ok();
}

std::string Format(const MatrixMarketMatrix& matrix) {
  const bool coordinate = matrix.format == MatrixMarketFormat::kCoordinate;
  std::string text = "%%MatrixMarket matrix ";
  text += coordinate ? "coordinate real " : "array real ";
  text += matrix.symmetry == MatrixMarketSymmetry::kSymmetric ? "symmetric\n"
                                                              : "general\n";
  AppendInteger(text, matrix.rows);
  text += ' ';
  AppendInteger(text, matrix.columns);
  if (coordinate) {
    text += ' ';
    AppendInteger(text, static_cast<std::int64_t>(matrix.values.size()));
  }
  text += '\n';
  for (std::size_t i = 0; i < matrix.values.size(); ++i) {
    if (coordinate) {
      AppendInteger(text, matrix.row_indices[i] + 1);
      text += ' ';
      AppendInteger(text, matrix.column_indices[i] + 1);
      text += ' ';
    }
    AppendDouble(text, matrix.values[i]);
    text += '\n';
  }
  return text;
}

}  // namespace
}  // namespace internal_foundation_io_data

Result<std::string> FormatMatrixMarket(
    const MatrixMarketMatrix& matrix) noexcept {
  if (Status checked = internal_foundation_io_data::CheckForFormat(matrix);
      !checked.ok()) {
    return checked;
  }
  try {
    return internal_foundation_io_data::Format(matrix);
  } catch (const std::bad_alloc&) {
    return Status(ErrorCode::kAllocation, "Matrix Market: out of memory");
  } catch (const std::length_error&) {
    return Status(ErrorCode::kAllocation, "Matrix Market: out of memory");
  }
}

Status WriteMatrixMarketFile(const std::filesystem::path& path,
                             const MatrixMarketMatrix& matrix) noexcept {
  Result<std::string> text = FormatMatrixMarket(matrix);
  if (!text.ok()) {
    return text.status();
  }
  return WriteFileAtomically(path, std::as_bytes(std::span<const char>(*text)));
}

Result<MatrixMarketMatrix> ParseMatrixMarket(std::string_view text) noexcept {
  try {
    return internal_foundation_io_data::Parse(text);
  } catch (const std::bad_alloc&) {
    return Status(ErrorCode::kAllocation, "Matrix Market: out of memory");
  } catch (const std::length_error&) {
    return Status(ErrorCode::kAllocation, "Matrix Market: out of memory");
  }
}

Result<MatrixMarketMatrix> ReadMatrixMarketFile(
    const std::filesystem::path& path, std::size_t maximum_bytes) noexcept {
  Result<std::string> text = ReadTextFile(path, maximum_bytes);
  if (!text.ok()) {
    return text.status();
  }
  return ParseMatrixMarket(*text);
}

}  // namespace imce
