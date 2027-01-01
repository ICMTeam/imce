// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief CSV tables of named columns of `double` values.
 *
 * **Accepted subset** (a subset of RFC 4180): a header line of column
 * names, then one line per row; fields separated by `,`; every line,
 * the last included, ends with `\n` (LF only). Names are 1 to 255 bytes of
 * `A-Z a-z 0-9 _ . -`, distinct; values are decimal numbers of the form
 * `[-]digits[.digits][(e|E)[+|-]digits]`. Quoting, other separators,
 * white space, empty fields and non-finite values are outside the subset
 * and refused.
 *
 * **Numbers.** Written as the shortest decimal text that reads back as
 * the same `double` (`std::to_chars` without a format), and read with
 * `std::from_chars`; neither depends on the locale. Under the default
 * rounding mode a finite value, either zero and subnormal numbers
 * included, reads back bit for bit: the round-trip guarantee of
 * `std::to_chars` and `std::from_chars` (C++20 [charconv]).
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_IO_DATA_CSV_H_
#define IMCE_FOUNDATION_IO_DATA_CSV_H_

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"

namespace imce {

/**
 * @brief A table of named columns.
 * @ingroup imce_foundation
 */
struct CsvTable {
  /// The column names, at least one.
  std::vector<std::string> columns;
  /// The values, row by row: `values.size()` is the number of rows times
  /// the number of columns.
  std::vector<double> values;
};

/**
 * @brief Formats `table` as CSV text of the accepted subset.
 * @param[in] table The table.
 * @return The text; kShape "CSV: no column" or "CSV: values do not fill the
 *   rows"; kInvalidArgument "CSV: invalid name", "CSV: duplicate name" or
 *   "CSV: non-finite value"; kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<std::string> FormatCsv(const CsvTable& table) noexcept;

/**
 * @brief Parses CSV text of the accepted subset.
 *
 * Refuses with kEncoding and these messages: "CSV: empty text"; "CSV: line
 * not terminated" (the text does not end in `\n`); "CSV: carriage return";
 * "CSV: invalid name"; "CSV: duplicate name"; "CSV: invalid number" (a
 * field that is not of the number form, an empty field included); "CSV:
 * number out of range" (`std::from_chars` reports the result out of the
 * range of `double`: it would overflow, or underflow to zero); "CSV: wrong
 * number of fields" (a row with another number of fields than the header).
 * kAllocation is returned when memory runs out; the table never holds more
 * values than the text has bytes.
 * @param[in] text The text.
 * @return The table.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<CsvTable> ParseCsv(std::string_view text) noexcept;

/**
 * @brief Formats `table` (FormatCsv()) and writes it with
 *   WriteFileAtomically().
 * @param[in] path The file.
 * @param[in] table The table.
 * @return OK or the failure of either step.
 * @ingroup imce_foundation
 */
[[nodiscard]] Status WriteCsvFile(const std::filesystem::path& path,
                                  const CsvTable& table) noexcept;

/**
 * @brief Reads at most `maximum_bytes` bytes of the file (imce::ReadTextFile())
 *   and parses them with ParseCsv().
 * @param[in] path The file.
 * @param[in] maximum_bytes The largest file accepted.
 * @return The table, or the failure of either step.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<CsvTable> ReadCsvFile(const std::filesystem::path& path,
                                           std::size_t maximum_bytes) noexcept;

}  // namespace imce

#endif  // IMCE_FOUNDATION_IO_DATA_CSV_H_
