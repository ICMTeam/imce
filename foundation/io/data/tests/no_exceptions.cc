// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.foundation.io.data.no_exceptions:
// the public headers of foundation/io/data, through the layer's umbrella
// header, must compile without exceptions (CODING_STANDARD 3.8).
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "imce/foundation.h"

namespace imce {
namespace {

[[maybe_unused]] Status UsesEveryFunction() {
  const std::array<std::int64_t, 1> extents = {1};
  const std::array<double, 1> values = {1.0};
  Result<Dataset> dataset =
      MakeDataset("values", extents, std::span<const double>(values));
  std::vector<double> decoded;
  if (!dataset.ok() || !DatasetValues(*dataset, decoded).ok() ||
      ElementSize(ElementType::kFloat64) != 8) {
    return Status(ErrorCode::kInternal, "dataset");
  }
  DataFile file;
  Result<std::vector<std::byte>> bytes = EncodeDataFile(file);
  if (!bytes.ok() || !DecodeDataFile(*bytes).ok() ||
      !WriteFileAtomically("x", *bytes).ok() ||
      !WriteDataFile("x", file).ok() || !ReadDataFile("x", 1).ok()) {
    return Status(ErrorCode::kInternal, "container");
  }
  if (!Hdf5DataFilesAvailable() || !EncodeHdf5DataFile(file).ok() ||
      !DecodeHdf5DataFile(*bytes).ok() || !WriteHdf5DataFile("x", file).ok() ||
      !ReadHdf5DataFile("x", 1).ok()) {
    return Status(ErrorCode::kInternal, "hdf5");
  }
  if (!WriteArrayFile("x", *dataset).ok() || !ReadArrayFile("x", 1).ok() ||
      !WriteCsrMatrixFile("x", CsrMatrixData{}).ok() ||
      !ReadCsrMatrixFile("x", 1).ok() ||
      !WriteCheckpoint("x", Checkpoint{}).ok() ||
      !ReadCheckpoint("x", 1).ok()) {
    return Status(ErrorCode::kInternal, "data files");
  }
  Result<AppendStream> stream = CreateAppendStream("x");
  if (!stream.ok() || !stream->Append(file).ok() || !stream->Close().ok() ||
      !OpenAppendStream("x", 1).ok() || !ReadAppendStream("x", 1).ok()) {
    return Status(ErrorCode::kInternal, "append stream");
  }
  if (!FormatCsv(CsvTable{}).ok() || !ParseCsv("").ok() ||
      !WriteCsvFile("x", CsvTable{}).ok() || !ReadCsvFile("x", 1).ok()) {
    return Status(ErrorCode::kInternal, "csv");
  }
  if (!FormatMatrixMarket(MatrixMarketMatrix{}).ok() ||
      !ParseMatrixMarket("").ok() ||
      !WriteMatrixMarketFile("x", MatrixMarketMatrix{}).ok() ||
      !ReadMatrixMarketFile("x", 1).ok()) {
    return Status(ErrorCode::kInternal, "matrix market");
  }
  const VtkRectilinearGrid grid;
  const VtkUnstructuredGrid mesh;
  if (!FormatVtk("t", grid, {}, {}).ok() ||
      !FormatVtk("t", mesh, {}, {}).ok() ||
      !WriteVtkFile("x", "t", grid, {}, {}).ok() ||
      !WriteVtkFile("x", "t", mesh, {}, {}).ok()) {
    return Status(ErrorCode::kInternal, "vtk");
  }
  return Status::Ok();
}

}  // namespace
}  // namespace imce
