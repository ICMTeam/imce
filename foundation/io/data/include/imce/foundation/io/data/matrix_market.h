// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Matrix Market files of real matrices: coordinate general,
 *   coordinate symmetric and array general.
 *
 * **Accepted subset** of the format of the NIST Matrix Market
 * ("The Matrix Market Exchange Formats: Initial Design", Boisvert, Pozo
 * and Remington, 1996). Lines end in `\n` (LF only), the last included. The
 * first line is `%%MatrixMarket` followed by the object `matrix`, the
 * format `coordinate` or `array`, the field `real` and the symmetry
 * `general` or (for `coordinate` only) `symmetric`, separated by spaces or
 * tabs and compared without regard to case. Comment lines (starting with
 * `%`) and empty lines may follow; then the size line (`rows columns
 * entries` for coordinate, `rows columns` for array) and one line per
 * entry (`row column value`, 1-based, or `value` for array, column by
 * column). Fields are separated by spaces or tabs, which may also lead and
 * trail. Integers are unsigned decimal digits; values are decimal numbers
 * `[+|-]digits[.[digits]][(e|E)[+|-]digits]` (`4.` is accepted) or
 * with digits only after the point. The fields `integer`, `complex` and
 * `pattern`, the symmetries `skew-symmetric` and `hermitian`, `array symmetric`
 * and the object `vector` are refused with kUnsupported; anything else outside
 * the subset with kEncoding.
 *
 * **Numbers** are written as the shortest text that reads back as the same
 * `double` and read with `std::from_chars`, independently of the locale;
 * under the default rounding mode a finite value reads back bit for bit
 * (the round-trip guarantee of C++20 [charconv]).
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_IO_DATA_MATRIX_MARKET_H_
#define IMCE_FOUNDATION_IO_DATA_MATRIX_MARKET_H_

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"

namespace imce {

/**
 * @brief The storage form of a Matrix Market matrix.
 * @ingroup imce_foundation
 */
enum class MatrixMarketFormat : std::uint8_t {
  kCoordinate,  ///< Entries `row column value`.
  kArray,       ///< Every value, column by column.
};

/**
 * @brief The symmetry of a Matrix Market matrix.
 * @ingroup imce_foundation
 */
enum class MatrixMarketSymmetry : std::uint8_t {
  kGeneral,    ///< Every entry is stored.
  kSymmetric,  ///< Entries on or below the diagonal are stored; a(j, i) =
               ///< a(i, j).
};

/**
 * @brief A real matrix as a Matrix Market file stores it, with 0-based
 *   indices.
 *
 * Coordinate: `row_indices`, `column_indices` and `values` hold the stored
 * entries in file order (repeated positions are kept, not checked), at
 * most as many as the matrix has positions (`rows * columns`, or the
 * `rows * (rows + 1) / 2` of the lower triangle for symmetric); each
 * index is in [0, rows) or [0, columns); symmetric requires `rows ==
 * columns` and every entry on or below the diagonal. Array: the index
 * vectors are empty and `values` holds `rows * columns` values, column by
 * column, with `rows * columns` at most 2^62. `rows` and `columns` are in
 * [0, 2^62].
 * @ingroup imce_foundation
 */
struct MatrixMarketMatrix {
  /// The storage form.
  MatrixMarketFormat format = MatrixMarketFormat::kCoordinate;
  /// The symmetry; kSymmetric only with kCoordinate.
  MatrixMarketSymmetry symmetry = MatrixMarketSymmetry::kGeneral;
  /// The number of rows.
  std::int64_t rows = 0;
  /// The number of columns.
  std::int64_t columns = 0;
  /// The row of each entry (coordinate only).
  std::vector<std::int64_t> row_indices;
  /// The column of each entry (coordinate only).
  std::vector<std::int64_t> column_indices;
  /// The values.
  std::vector<double> values;
};

/**
 * @brief Formats `matrix` as a Matrix Market file: the banner in lower
 *   case, the size line, one entry per line, single spaces, `\n` line
 *   ends, no comment.
 * @param[in] matrix The matrix.
 * @return The text; kInvalidArgument "Matrix Market: unknown format" or
 *   "Matrix Market: unknown symmetry" (a value outside the enumerators),
 *   "Matrix Market: non-finite value"; kUnsupported "Matrix Market: array
 *   symmetric"; kShape "Matrix Market: size out of range" (rows or
 *   columns outside [0, 2^62], or more coordinate entries than positions,
 *   as the reader refuses), "Matrix Market: not square", "Matrix Market: index
 * vectors" (coordinate vectors of different lengths, or non-empty ones for
 * array), "Matrix Market: array length" (not rows times columns values); kIndex
 * "Matrix Market: index out of range" or "Matrix Market: entry above the
 * diagonal"; kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<std::string> FormatMatrixMarket(
    const MatrixMarketMatrix& matrix) noexcept;

/**
 * @brief Parses a Matrix Market file of the accepted subset.
 *
 * Refuses with kEncoding: "Matrix Market: line not terminated" (no final
 * `\n`, an empty text included); "Matrix Market: carriage return"; "Matrix
 * Market: bad banner" (the first line is not `%%MatrixMarket` and four
 * fields); "Matrix Market: unknown object", "unknown format", "unknown
 * field" or "unknown symmetry" (each prefixed "Matrix Market: ");
 * "Matrix Market: missing size line"; "Matrix Market: bad size line" (not
 * three, or for array two, integers); "Matrix Market: invalid integer";
 * "Matrix Market: invalid number" (also for `nan` and `inf`); "Matrix
 * Market: number out of range" (as for CSV); "Matrix Market: bad entry
 * line" (another number of fields, or an empty line among the entries);
 * "Matrix Market: missing entries" (fewer entry lines than stated, or
 * fewer bytes after the size line than the stated entries need at 6 bytes
 * per coordinate line and 2 per array line);
 * "Matrix Market: trailing data" (more lines). With kUnsupported: "Matrix
 * Market: unsupported object" (`vector`), "unsupported field" (`integer`,
 * `complex`, `pattern`), "unsupported symmetry" (`skew-symmetric`,
 * `hermitian`), "array symmetric". With kShape: "Matrix Market: size out of
 * range" (rows or columns above 2^62, more entries than the matrix has
 * positions, the lower triangle for symmetric, or for array `rows *
 * columns` above 2^62), "Matrix Market: not
 * square" (symmetric). With kIndex: "Matrix Market: index out of range"
 * (0 or above the size) and "Matrix Market: entry above the diagonal"
 * (symmetric). The number of entries is checked against the remaining
 * text before memory is reserved for them: the matrix never holds more
 * values than the text has bytes.
 * @param[in] text The text.
 * @return The matrix.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<MatrixMarketMatrix> ParseMatrixMarket(
    std::string_view text) noexcept;

/**
 * @brief Formats `matrix` (FormatMatrixMarket()) and writes it with
 *   WriteFileAtomically().
 * @param[in] path The file.
 * @param[in] matrix The matrix.
 * @return OK or the failure of either step.
 * @ingroup imce_foundation
 */
[[nodiscard]] Status WriteMatrixMarketFile(
    const std::filesystem::path& path,
    const MatrixMarketMatrix& matrix) noexcept;

/**
 * @brief Reads at most `maximum_bytes` bytes of the file
 *   (imce::ReadTextFile()) and parses them with ParseMatrixMarket().
 * @param[in] path The file.
 * @param[in] maximum_bytes The largest file accepted.
 * @return The matrix, or the failure of either step.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<MatrixMarketMatrix> ReadMatrixMarketFile(
    const std::filesystem::path& path, std::size_t maximum_bytes) noexcept;

}  // namespace imce

#endif  // IMCE_FOUNDATION_IO_DATA_MATRIX_MARKET_H_
