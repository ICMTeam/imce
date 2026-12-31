// SPDX-License-Identifier: Apache-2.0
#include "imce/foundation/io/data/csv.h"

#include <cmath>
#include <cstddef>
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

Status CsvError(std::string_view message) noexcept {
  return Status(ErrorCode::kEncoding, message);
}

// Splits `line` at ',' into `fields` (views into `line`).
void SplitFields(std::string_view line, std::vector<std::string_view>& fields) {
  fields.clear();
  std::size_t start = 0;
  while (true) {
    const std::size_t comma = line.find(',', start);
    if (comma == std::string_view::npos) {
      fields.push_back(line.substr(start));
      return;
    }
    fields.push_back(line.substr(start, comma - start));
    start = comma + 1;
  }
}

Status ParseHeader(std::string_view line, CsvTable& table,
                   std::vector<std::string_view>& fields) {
  SplitFields(line, fields);
  for (std::size_t i = 0; i < fields.size(); ++i) {
    if (!IsValidName(fields[i])) {
      return CsvError("CSV: invalid name");
    }
    for (std::size_t j = 0; j < i; ++j) {
      if (fields[j] == fields[i]) {
        return CsvError("CSV: duplicate name");
      }
    }
    table.columns.emplace_back(fields[i]);
  }
  return Status::Ok();
}

Status ParseRow(std::string_view line, std::size_t columns,
                std::vector<std::string_view>& fields,
                std::vector<double>& values) {
  SplitFields(line, fields);
  if (fields.size() != columns) {
    return CsvError("CSV: wrong number of fields");
  }
  for (const std::string_view field : fields) {
    double value = 0.0;
    const NumberParse parsed = ParseDouble(field, false, false, value);
    if (parsed == NumberParse::kInvalid) {
      return CsvError("CSV: invalid number");
    }
    if (parsed == NumberParse::kOutOfRange) {
      return CsvError("CSV: number out of range");
    }
    values.push_back(value);
  }
  return Status::Ok();
}

Result<CsvTable> Parse(std::string_view text) {
  if (text.empty()) {
    return CsvError("CSV: empty text");
  }
  if (text.back() != '\n') {
    return CsvError("CSV: line not terminated");
  }
  if (text.find('\r') != std::string_view::npos) {
    return CsvError("CSV: carriage return");
  }
  CsvTable table;
  std::vector<std::string_view> fields;
  std::size_t start = 0;
  bool header = true;
  while (start < text.size()) {
    const std::size_t end = text.find('\n', start);
    const std::string_view line = text.substr(start, end - start);
    start = end + 1;
    Status parsed =
        header ? ParseHeader(line, table, fields)
               : ParseRow(line, table.columns.size(), fields, table.values);
    if (!parsed.ok()) {
      return parsed;
    }
    header = false;
  }
  return table;
}

Result<std::string> Format(const CsvTable& table) {
  if (table.columns.empty()) {
    return Status(ErrorCode::kShape, "CSV: no column");
  }
  if (table.values.size() % table.columns.size() != 0) {
    return Status(ErrorCode::kShape, "CSV: values do not fill the rows");
  }
  for (std::size_t i = 0; i < table.columns.size(); ++i) {
    if (!IsValidName(table.columns[i])) {
      return Status(ErrorCode::kInvalidArgument, "CSV: invalid name");
    }
    for (std::size_t j = 0; j < i; ++j) {
      if (table.columns[j] == table.columns[i]) {
        return Status(ErrorCode::kInvalidArgument, "CSV: duplicate name");
      }
    }
  }
  for (const double value : table.values) {
    if (!std::isfinite(value)) {
      return Status(ErrorCode::kInvalidArgument, "CSV: non-finite value");
    }
  }
  std::string text;
  for (std::size_t i = 0; i < table.columns.size(); ++i) {
    text += i == 0 ? "" : ",";
    text += table.columns[i];
  }
  text += '\n';
  for (std::size_t i = 0; i < table.values.size(); ++i) {
    const bool first = i % table.columns.size() == 0;
    const bool last = (i + 1) % table.columns.size() == 0;
    if (!first) {
      text += ',';
    }
    AppendDouble(text, table.values[i]);
    if (last) {
      text += '\n';
    }
  }
  return text;
}

}  // namespace
}  // namespace internal_foundation_io_data

Result<std::string> FormatCsv(const CsvTable& table) noexcept {
  try {
    return internal_foundation_io_data::Format(table);
  } catch (const std::bad_alloc&) {
    return Status(ErrorCode::kAllocation, "CSV: out of memory");
  } catch (const std::length_error&) {
    return Status(ErrorCode::kAllocation, "CSV: out of memory");
  }
}

Result<CsvTable> ParseCsv(std::string_view text) noexcept {
  try {
    return internal_foundation_io_data::Parse(text);
  } catch (const std::bad_alloc&) {
    return Status(ErrorCode::kAllocation, "CSV: out of memory");
  } catch (const std::length_error&) {
    return Status(ErrorCode::kAllocation, "CSV: out of memory");
  }
}

Status WriteCsvFile(const std::filesystem::path& path,
                    const CsvTable& table) noexcept {
  Result<std::string> text = FormatCsv(table);
  if (!text.ok()) {
    return text.status();
  }
  return WriteFileAtomically(path, std::as_bytes(std::span<const char>(*text)));
}

Result<CsvTable> ReadCsvFile(const std::filesystem::path& path,
                             std::size_t maximum_bytes) noexcept {
  Result<std::string> text = ReadTextFile(path, maximum_bytes);
  if (!text.ok()) {
    return text.status();
  }
  return ParseCsv(*text);
}

}  // namespace imce
