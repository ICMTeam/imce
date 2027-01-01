// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Array files, CSR sparse-matrix files and checkpoints: data files
 *   (container.h) of a fixed kind and layout, written atomically.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_IO_DATA_DATA_FILES_H_
#define IMCE_FOUNDATION_IO_DATA_DATA_FILES_H_

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/data/container.h"

namespace imce {

/**
 * @brief Writes an array file: a data file of kind kArray holding `values`
 *   as its one dataset, named `values`, and no attribute.
 * @param[in] path The file, written with WriteFileAtomically().
 * @param[in] values The array; its name must be `values` (make it with
 *   MakeDataset()).
 * @return OK; kInvalidArgument when the dataset is not named `values`; the
 *   failures of EncodeDataFile() and WriteFileAtomically().
 * @ingroup imce_foundation
 */
[[nodiscard]] Status WriteArrayFile(const std::filesystem::path& path,
                                    const Dataset& values) noexcept;

/**
 * @brief Reads an array file written by WriteArrayFile().
 * @param[in] path The file.
 * @param[in] maximum_bytes The largest file accepted (ReadDataFile()).
 * @return The dataset `values` (read its elements with DatasetValues());
 *   the failures of ReadDataFile(); kEncoding "array file: wrong kind" for
 *   another kind, "array file: unexpected attribute" for any attribute,
 *   "array file: missing dataset values" for no dataset and "array file:
 *   unexpected dataset" for another dataset or a second one.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<Dataset> ReadArrayFile(const std::filesystem::path& path,
                                            std::size_t maximum_bytes) noexcept;

/**
 * @brief A sparse matrix in compressed sparse row form, 0-based, with
 *   `double` values.
 *
 * Valid when `rows` and `columns` are in [0, 2^62]; `row_offsets` holds
 * `rows + 1` entries, starts at 0, never decreases and ends at
 * `column_indices.size()`; `values` has the size of `column_indices`; and
 * every column index is in [0, columns). The order of the entries of a row
 * and repeated column indices are kept as given, not checked.
 * @ingroup imce_foundation
 */
struct CsrMatrixData {
  /// The number of rows.
  std::int64_t rows = 0;
  /// The number of columns.
  std::int64_t columns = 0;
  /// Where each row starts in `column_indices` and `values`, then their
  /// size.
  std::vector<std::int64_t> row_offsets;
  /// The column of each stored entry.
  std::vector<std::int64_t> column_indices;
  /// The value of each stored entry, kept bit for bit.
  std::vector<double> values;
};

/**
 * @brief Writes a sparse-matrix file: a data file of kind kSparseMatrix
 *   with the integer attributes `rows` and `columns` and the datasets
 *   `row_offsets` (int64, rank 1), `column_indices` (int64, rank 1) and
 *   `values` (float64, rank 1), in this order.
 * @param[in] path The file, written with WriteFileAtomically().
 * @param[in] matrix The matrix.
 * @return OK; kShape when `matrix` is not valid (see CsrMatrixData), with
 *   the message of the reader's refusal for the same defect; the failures
 *   of EncodeDataFile() and WriteFileAtomically().
 * @ingroup imce_foundation
 */
[[nodiscard]] Status WriteCsrMatrixFile(const std::filesystem::path& path,
                                        const CsrMatrixData& matrix) noexcept;

/**
 * @brief Reads a sparse-matrix file written by WriteCsrMatrixFile().
 *
 * Besides the failures of ReadDataFile(), refuses with kEncoding:
 * "sparse file: wrong kind"; "sparse file: missing attribute rows" (or
 * `columns`); "sparse file: unexpected attribute" for any other attribute
 * or one of another type; "sparse file: missing dataset row_offsets" (or
 * `column_indices`, `values`); "sparse file: unexpected dataset" for any
 * other dataset or one of another element type or rank; and with kShape:
 * "sparse file: size out of range" (rows or columns outside [0, 2^62]),
 * "sparse file: row offsets length" (not rows + 1 entries), "sparse file:
 * values length" (not that of the column indices), "sparse file: first row
 * offset not zero", "sparse file: row offsets decrease", "sparse file: last
 * row offset" (not the number of entries) and "sparse file: column index out
 * of range".
 * @param[in] path The file.
 * @param[in] maximum_bytes The largest file accepted (ReadDataFile()).
 * @return The matrix.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<CsrMatrixData> ReadCsrMatrixFile(
    const std::filesystem::path& path, std::size_t maximum_bytes) noexcept;

/**
 * @brief The state of a computation after a completed step.
 *
 * A checkpoint holds what the caller puts in it; a computation restarts to
 * a bit-identical continuation when `state` holds every value its next
 * steps read, since every element, the step and the time are written and
 * read bit for bit.
 * @ingroup imce_foundation
 */
struct Checkpoint {
  /// The number of completed steps.
  std::int64_t step = 0;
  /// The time reached, kept bit for bit.
  double time = 0.0;
  /// The state, as named datasets (distinct names).
  std::vector<Dataset> state;
};

/**
 * @brief Writes a checkpoint: a data file of kind kCheckpoint with the
 *   integer attribute `step`, the real attribute `time` and the datasets of
 *   `checkpoint.state` in their order.
 * @param[in] path The file, written with WriteFileAtomically(), so an
 *   earlier checkpoint at `path` stays whole until the new one is complete.
 * @param[in] checkpoint The checkpoint.
 * @return OK, or the failures of EncodeDataFile() and
 *   WriteFileAtomically().
 * @ingroup imce_foundation
 */
[[nodiscard]] Status WriteCheckpoint(const std::filesystem::path& path,
                                     const Checkpoint& checkpoint) noexcept;

/**
 * @brief Reads a checkpoint written by WriteCheckpoint().
 * @param[in] path The file.
 * @param[in] maximum_bytes The largest file accepted (ReadDataFile()).
 * @return The checkpoint; the failures of ReadDataFile(); kEncoding
 *   "checkpoint: wrong kind", "checkpoint: missing attribute step" (or
 *   `time`, or either of another type) and "checkpoint: unexpected
 *   attribute" for any other attribute.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<Checkpoint> ReadCheckpoint(
    const std::filesystem::path& path, std::size_t maximum_bytes) noexcept;

}  // namespace imce

#endif  // IMCE_FOUNDATION_IO_DATA_DATA_FILES_H_
