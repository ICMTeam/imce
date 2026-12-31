// SPDX-License-Identifier: Apache-2.0
#include "imce/foundation/io/data/data_files.h"

#include <array>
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

namespace imce {
namespace internal_foundation_io_data {
namespace {

Status OutOfMemory() noexcept {
  return Status(ErrorCode::kAllocation, "out of memory");
}

// The dataset named `name`, or nullptr.
const Dataset* FindDataset(const DataFile& file,
                           std::string_view name) noexcept {
  for (const Dataset& dataset : file.datasets) {
    if (dataset.name == name) {
      return &dataset;
    }
  }
  return nullptr;
}

const DataAttribute* FindAttribute(const DataFile& file,
                                   std::string_view name) noexcept {
  for (const DataAttribute& attribute : file.attributes) {
    if (attribute.name == name) {
      return &attribute;
    }
  }
  return nullptr;
}

// The checks of CsrMatrixData, with the reader's messages.
Status CheckCsr(const CsrMatrixData& matrix) noexcept {
  const auto in_range = [](std::int64_t size) {
    return size >= 0 && static_cast<std::uint64_t>(size) <= kMaximumExtent;
  };
  if (!in_range(matrix.rows) || !in_range(matrix.columns)) {
    return Status(ErrorCode::kShape, "sparse file: size out of range");
  }
  if (matrix.row_offsets.size() !=
      static_cast<std::uint64_t>(matrix.rows) + 1) {
    return Status(ErrorCode::kShape, "sparse file: row offsets length");
  }
  if (matrix.values.size() != matrix.column_indices.size()) {
    return Status(ErrorCode::kShape, "sparse file: values length");
  }
  if (matrix.row_offsets.front() != 0) {
    return Status(ErrorCode::kShape, "sparse file: first row offset not zero");
  }
  for (std::size_t i = 1; i < matrix.row_offsets.size(); ++i) {
    if (matrix.row_offsets[i] < matrix.row_offsets[i - 1]) {
      return Status(ErrorCode::kShape, "sparse file: row offsets decrease");
    }
  }
  if (static_cast<std::uint64_t>(matrix.row_offsets.back()) !=
      matrix.column_indices.size()) {
    return Status(ErrorCode::kShape, "sparse file: last row offset");
  }
  for (const std::int64_t column : matrix.column_indices) {
    if (column < 0 || column >= matrix.columns) {
      return Status(ErrorCode::kShape,
                    "sparse file: column index out of range");
    }
  }
  return Status::Ok();
}

DataAttribute Integer(std::string_view name, std::int64_t value) {
  DataAttribute attribute;
  attribute.name.assign(name);
  attribute.type = AttributeType::kInteger;
  attribute.integer = value;
  return attribute;
}

Status WriteCsr(const std::filesystem::path& path,
                const CsrMatrixData& matrix) {
  DataFile file;
  file.kind = DataFileKind::kSparseMatrix;
  file.attributes.push_back(Integer("rows", matrix.rows));
  file.attributes.push_back(Integer("columns", matrix.columns));
  const std::array<std::int64_t, 1> offsets_extent = {
      static_cast<std::int64_t>(matrix.row_offsets.size())};
  const std::array<std::int64_t, 1> entries_extent = {
      static_cast<std::int64_t>(matrix.column_indices.size())};
  Result<Dataset> offsets =
      MakeDataset("row_offsets", offsets_extent,
                  std::span<const std::int64_t>(matrix.row_offsets));
  Result<Dataset> columns =
      MakeDataset("column_indices", entries_extent,
                  std::span<const std::int64_t>(matrix.column_indices));
  Result<Dataset> values = MakeDataset("values", entries_extent,
                                       std::span<const double>(matrix.values));
  for (Result<Dataset>* dataset : {&offsets, &columns, &values}) {
    if (!dataset->ok()) {
      return dataset->status();
    }
    file.datasets.push_back(std::move(**dataset));
  }
  return WriteDataFile(path, file);
}

// Moves the int64 or float64 rank-1 dataset `name` of `file` into `values`.
template <typename T>
Status TakeVector(const DataFile& file, std::string_view name, ElementType type,
                  std::vector<T>& values) {
  const Dataset* dataset = FindDataset(file, name);
  if (dataset == nullptr) {
    std::string message = "sparse file: missing dataset ";
    message += name;
    return Status(ErrorCode::kEncoding, message);
  }
  if (dataset->type != type || dataset->extents.size() != 1) {
    return Status(ErrorCode::kEncoding, "sparse file: unexpected dataset");
  }
  return DatasetValues(*dataset, values);
}

Result<CsrMatrixData> ReadCsr(const DataFile& file) {
  if (file.kind != DataFileKind::kSparseMatrix) {
    return Status(ErrorCode::kEncoding, "sparse file: wrong kind");
  }
  CsrMatrixData matrix;
  for (const auto& [name, target] :
       {std::pair<std::string_view, std::int64_t*>{"rows", &matrix.rows},
        std::pair<std::string_view, std::int64_t*>{"columns",
                                                   &matrix.columns}}) {
    const DataAttribute* attribute = FindAttribute(file, name);
    if (attribute == nullptr) {
      std::string message = "sparse file: missing attribute ";
      message += name;
      return Status(ErrorCode::kEncoding, message);
    }
    if (attribute->type != AttributeType::kInteger) {
      return Status(ErrorCode::kEncoding, "sparse file: unexpected attribute");
    }
    *target = attribute->integer;
  }
  if (file.attributes.size() != 2) {
    return Status(ErrorCode::kEncoding, "sparse file: unexpected attribute");
  }
  if (Status got = TakeVector(file, "row_offsets", ElementType::kInt64,
                              matrix.row_offsets);
      !got.ok()) {
    return got;
  }
  if (Status got = TakeVector(file, "column_indices", ElementType::kInt64,
                              matrix.column_indices);
      !got.ok()) {
    return got;
  }
  if (Status got =
          TakeVector(file, "values", ElementType::kFloat64, matrix.values);
      !got.ok()) {
    return got;
  }
  if (file.datasets.size() != 3) {
    return Status(ErrorCode::kEncoding, "sparse file: unexpected dataset");
  }
  if (Status checked = CheckCsr(matrix); !checked.ok()) {
    return checked;
  }
  return matrix;
}

Result<Checkpoint> ReadCheckpointFile(DataFile file) {
  if (file.kind != DataFileKind::kCheckpoint) {
    return Status(ErrorCode::kEncoding, "checkpoint: wrong kind");
  }
  const DataAttribute* step = FindAttribute(file, "step");
  if (step == nullptr || step->type != AttributeType::kInteger) {
    return Status(ErrorCode::kEncoding, "checkpoint: missing attribute step");
  }
  const DataAttribute* time = FindAttribute(file, "time");
  if (time == nullptr || time->type != AttributeType::kReal) {
    return Status(ErrorCode::kEncoding, "checkpoint: missing attribute time");
  }
  if (file.attributes.size() != 2) {
    return Status(ErrorCode::kEncoding, "checkpoint: unexpected attribute");
  }
  Checkpoint checkpoint;
  checkpoint.step = step->integer;
  checkpoint.time = time->real;
  checkpoint.state = std::move(file.datasets);
  return checkpoint;
}

}  // namespace
}  // namespace internal_foundation_io_data

Status WriteArrayFile(const std::filesystem::path& path,
                      const Dataset& values) noexcept {
  if (values.name != "values") {
    return Status(ErrorCode::kInvalidArgument,
                  "array file: the dataset is not named values");
  }
  try {
    DataFile file;
    file.kind = DataFileKind::kArray;
    file.datasets.push_back(values);
    return WriteDataFile(path, file);
  } catch (const std::bad_alloc&) {
    return internal_foundation_io_data::OutOfMemory();
  } catch (const std::length_error&) {
    return internal_foundation_io_data::OutOfMemory();
  }
}

Result<Dataset> ReadArrayFile(const std::filesystem::path& path,
                              std::size_t maximum_bytes) noexcept {
  Result<DataFile> file = ReadDataFile(path, maximum_bytes);
  if (!file.ok()) {
    return file.status();
  }
  if (file->kind != DataFileKind::kArray) {
    return Status(ErrorCode::kEncoding, "array file: wrong kind");
  }
  if (!file->attributes.empty()) {
    return Status(ErrorCode::kEncoding, "array file: unexpected attribute");
  }
  if (file->datasets.empty()) {
    return Status(ErrorCode::kEncoding, "array file: missing dataset values");
  }
  if (file->datasets.size() != 1 || file->datasets.front().name != "values") {
    return Status(ErrorCode::kEncoding, "array file: unexpected dataset");
  }
  return std::move(file->datasets.front());
}

Status WriteCsrMatrixFile(const std::filesystem::path& path,
                          const CsrMatrixData& matrix) noexcept {
  if (Status checked = internal_foundation_io_data::CheckCsr(matrix);
      !checked.ok()) {
    return checked;
  }
  try {
    return internal_foundation_io_data::WriteCsr(path, matrix);
  } catch (const std::bad_alloc&) {
    return internal_foundation_io_data::OutOfMemory();
  } catch (const std::length_error&) {
    return internal_foundation_io_data::OutOfMemory();
  }
}

Result<CsrMatrixData> ReadCsrMatrixFile(const std::filesystem::path& path,
                                        std::size_t maximum_bytes) noexcept {
  Result<DataFile> file = ReadDataFile(path, maximum_bytes);
  if (!file.ok()) {
    return file.status();
  }
  try {
    return internal_foundation_io_data::ReadCsr(*file);
  } catch (const std::bad_alloc&) {
    return internal_foundation_io_data::OutOfMemory();
  } catch (const std::length_error&) {
    return internal_foundation_io_data::OutOfMemory();
  }
}

Status WriteCheckpoint(const std::filesystem::path& path,
                       const Checkpoint& checkpoint) noexcept {
  try {
    DataFile file;
    file.kind = DataFileKind::kCheckpoint;
    file.attributes.push_back(
        internal_foundation_io_data::Integer("step", checkpoint.step));
    DataAttribute time;
    time.name = "time";
    time.type = AttributeType::kReal;
    time.real = checkpoint.time;
    file.attributes.push_back(std::move(time));
    file.datasets = checkpoint.state;
    return WriteDataFile(path, file);
  } catch (const std::bad_alloc&) {
    return internal_foundation_io_data::OutOfMemory();
  } catch (const std::length_error&) {
    return internal_foundation_io_data::OutOfMemory();
  }
}

Result<Checkpoint> ReadCheckpoint(const std::filesystem::path& path,
                                  std::size_t maximum_bytes) noexcept {
  Result<DataFile> file = ReadDataFile(path, maximum_bytes);
  if (!file.ok()) {
    return file.status();
  }
  return internal_foundation_io_data::ReadCheckpointFile(std::move(*file));
}

}  // namespace imce
