// SPDX-License-Identifier: Apache-2.0
// Tests of data_files.h: array files, CSR sparse-matrix files and
// checkpoints, including a restart from a checkpoint that continues a
// computation bit for bit (acceptance A2).
#include "imce/foundation/io/data/data_files.h"

#include <gtest/gtest.h>

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "data_test_support.h"
#include "imce/foundation/array/scalars/complex.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/data/container.h"

namespace imce {
namespace {

using data_test::FromHex;
using data_test::TemporaryDirectory;

constexpr std::size_t kLimit = std::size_t{1} << 20U;

TEST(ArrayFile, RoundTripsAndHasTheContainerLayout) {
  const TemporaryDirectory directory;
  const std::filesystem::path path = directory.path() / "a.imce";
  const std::array<std::int64_t, 2> extents = {2, 3};
  const std::array<Complex<double>, 6> values = {
      Complex<double>(1, 2), Complex<double>(-0.0, 3), Complex<double>(4, 5),
      Complex<double>(6, 7), Complex<double>(8, 9),    Complex<double>(10, 11)};
  const Result<Dataset> dataset =
      MakeDataset("values", extents, std::span<const Complex<double>>(values));
  ASSERT_TRUE(dataset.ok());
  ASSERT_TRUE(WriteArrayFile(path, *dataset).ok());
  // Kind 1 (array) at offset 16, no attribute, one dataset.
  const std::vector<std::byte> bytes = data_test::ReadRaw(path);
  ASSERT_GE(bytes.size(), 40U);
  EXPECT_EQ(std::vector<std::byte>(bytes.begin() + 16, bytes.begin() + 32),
            FromHex("01000000000000000000000001000000"));
  const Result<Dataset> read = ReadArrayFile(path, kLimit);
  ASSERT_TRUE(read.ok()) << read.status().message();
  EXPECT_EQ(read->extents, (std::vector<std::int64_t>{2, 3}));
  std::vector<Complex<double>> got;
  ASSERT_TRUE(DatasetValues(*read, got).ok());
  ASSERT_EQ(got.size(), 6U);
  for (std::size_t i = 0; i < 6; ++i) {
    EXPECT_EQ(std::bit_cast<std::uint64_t>(got[i].real()),
              std::bit_cast<std::uint64_t>(values[i].real()));
    EXPECT_EQ(std::bit_cast<std::uint64_t>(got[i].imag()),
              std::bit_cast<std::uint64_t>(values[i].imag()));
  }
}

// Writes `file` with the container writer and reads it as an array file.
Status ReadAsArray(const DataFile& file, const std::filesystem::path& path) {
  EXPECT_TRUE(WriteDataFile(path, file).ok());
  return ReadArrayFile(path, kLimit).status();
}

TEST(ArrayFile, RefusesEachDefectByName) {
  const TemporaryDirectory directory;
  const std::filesystem::path path = directory.path() / "a.imce";
  const std::array<std::int64_t, 1> one = {1};
  const std::array<double, 1> x = {1.0};
  const Dataset values =
      *MakeDataset("values", one, std::span<const double>(x));
  Dataset other = values;
  other.name = "other";
  const Status unnamed = WriteArrayFile(path, other);
  EXPECT_EQ(unnamed.code(), ErrorCode::kInvalidArgument);
  EXPECT_EQ(unnamed.message(), "array file: the dataset is not named values");
  EXPECT_FALSE(std::filesystem::exists(path));
  struct Case {
    std::string label;
    DataFile file;
    std::string message;
  };
  std::vector<Case> cases;
  DataFile good;
  good.kind = DataFileKind::kArray;
  good.datasets = {values};
  DataFile c = good;
  c.kind = DataFileKind::kCollection;
  cases.push_back({"kind", c, "array file: wrong kind"});
  c = good;
  DataAttribute attribute;
  attribute.name = "a";
  c.attributes = {attribute};
  cases.push_back({"attribute", c, "array file: unexpected attribute"});
  c = good;
  c.datasets.clear();
  cases.push_back({"no dataset", c, "array file: missing dataset values"});
  c = good;
  c.datasets = {other};
  cases.push_back({"other name", c, "array file: unexpected dataset"});
  c = good;
  c.datasets.push_back(other);
  cases.push_back({"two datasets", c, "array file: unexpected dataset"});
  EXPECT_TRUE(ReadAsArray(good, path).ok());
  for (const Case& k : cases) {
    const Status status = ReadAsArray(k.file, path);
    EXPECT_EQ(status.code(), ErrorCode::kEncoding) << k.label;
    EXPECT_EQ(status.message(), k.message) << k.label;
  }
}

// The 3 x 4 matrix [[1 0 2 0] [0 0 0 0] [0 -0.0 0 NaN]] with the zero row
// in the middle and entries stored as given.
CsrMatrixData SampleCsr() {
  CsrMatrixData m;
  m.rows = 3;
  m.columns = 4;
  m.row_offsets = {0, 2, 2, 4};
  m.column_indices = {2, 0, 1, 3};
  m.values = {2.0, 1.0, -0.0,
              std::bit_cast<double>(UINT64_C(0x7ff8000000000042))};
  return m;
}

TEST(CsrMatrixFile, RoundTripsBitForBit) {
  const TemporaryDirectory directory;
  const std::filesystem::path path = directory.path() / "m.imce";
  const CsrMatrixData m = SampleCsr();
  ASSERT_TRUE(WriteCsrMatrixFile(path, m).ok());
  const Result<CsrMatrixData> read = ReadCsrMatrixFile(path, kLimit);
  ASSERT_TRUE(read.ok()) << read.status().message();
  EXPECT_EQ(read->rows, 3);
  EXPECT_EQ(read->columns, 4);
  EXPECT_EQ(read->row_offsets, m.row_offsets);
  EXPECT_EQ(read->column_indices, m.column_indices);
  ASSERT_EQ(read->values.size(), 4U);
  for (std::size_t i = 0; i < 4; ++i) {
    EXPECT_EQ(std::bit_cast<std::uint64_t>(read->values[i]),
              std::bit_cast<std::uint64_t>(m.values[i]));
  }
  // The layout: kind 2, two attributes, three datasets, in this order.
  const Result<DataFile> file = ReadDataFile(path, kLimit);
  ASSERT_TRUE(file.ok());
  EXPECT_EQ(file->kind, DataFileKind::kSparseMatrix);
  ASSERT_EQ(file->attributes.size(), 2U);
  EXPECT_EQ(file->attributes[0].name, "rows");
  EXPECT_EQ(file->attributes[1].name, "columns");
  ASSERT_EQ(file->datasets.size(), 3U);
  EXPECT_EQ(file->datasets[0].name, "row_offsets");
  EXPECT_EQ(file->datasets[1].name, "column_indices");
  EXPECT_EQ(file->datasets[2].name, "values");
  // An empty 0 x 0 matrix.
  CsrMatrixData empty;
  empty.row_offsets = {0};
  ASSERT_TRUE(WriteCsrMatrixFile(path, empty).ok());
  const Result<CsrMatrixData> read_empty = ReadCsrMatrixFile(path, kLimit);
  ASSERT_TRUE(read_empty.ok());
  EXPECT_EQ(read_empty->row_offsets, std::vector<std::int64_t>{0});
}

struct CsrCase {
  std::string label;
  CsrMatrixData matrix;
  std::string message;
};

// One defect per case; each is refused by the writer (kShape) and, written
// through the container, by the reader with the same message.
std::vector<CsrCase> CsrCases() {
  std::vector<CsrCase> cases;
  const auto edited = [](auto edit) {
    CsrMatrixData m = SampleCsr();
    edit(m);
    return m;
  };
  cases.push_back({"rows -1", edited([](CsrMatrixData& m) { m.rows = -1; }),
                   "sparse file: size out of range"});
  cases.push_back({"columns 2^62 + 1", edited([](CsrMatrixData& m) {
                     m.columns = (INT64_C(1) << 62) + 1;
                   }),
                   "sparse file: size out of range"});
  cases.push_back({"offsets length",
                   edited([](CsrMatrixData& m) { m.row_offsets.pop_back(); }),
                   "sparse file: row offsets length"});
  cases.push_back({"values length",
                   edited([](CsrMatrixData& m) { m.values.pop_back(); }),
                   "sparse file: values length"});
  cases.push_back({"first offset", edited([](CsrMatrixData& m) {
                     m.row_offsets = {1, 2, 2, 4};
                   }),
                   "sparse file: first row offset not zero"});
  cases.push_back({"decreasing", edited([](CsrMatrixData& m) {
                     m.row_offsets = {0, 3, 2, 4};
                   }),
                   "sparse file: row offsets decrease"});
  cases.push_back({"last offset", edited([](CsrMatrixData& m) {
                     m.row_offsets = {0, 2, 2, 3};
                   }),
                   "sparse file: last row offset"});
  cases.push_back({"column 4",
                   edited([](CsrMatrixData& m) { m.column_indices[3] = 4; }),
                   "sparse file: column index out of range"});
  cases.push_back({"column -1",
                   edited([](CsrMatrixData& m) { m.column_indices[0] = -1; }),
                   "sparse file: column index out of range"});
  return cases;
}

// The container image of a CSR matrix without the writer's checks.
DataFile RawCsr(const CsrMatrixData& m) {
  DataFile file;
  file.kind = DataFileKind::kSparseMatrix;
  DataAttribute rows;
  rows.name = "rows";
  rows.integer = m.rows;
  DataAttribute columns;
  columns.name = "columns";
  columns.integer = m.columns;
  file.attributes = {rows, columns};
  const std::array<std::int64_t, 1> n_offsets = {
      static_cast<std::int64_t>(m.row_offsets.size())};
  const std::array<std::int64_t, 1> n_columns = {
      static_cast<std::int64_t>(m.column_indices.size())};
  const std::array<std::int64_t, 1> n_values = {
      static_cast<std::int64_t>(m.values.size())};
  file.datasets.push_back(*MakeDataset(
      "row_offsets", n_offsets, std::span<const std::int64_t>(m.row_offsets)));
  file.datasets.push_back(
      *MakeDataset("column_indices", n_columns,
                   std::span<const std::int64_t>(m.column_indices)));
  file.datasets.push_back(
      *MakeDataset("values", n_values, std::span<const double>(m.values)));
  return file;
}

TEST(CsrMatrixFile, RefusesEachInvalidMatrixByName) {
  const TemporaryDirectory directory;
  const std::filesystem::path path = directory.path() / "m.imce";
  for (const CsrCase& c : CsrCases()) {
    const Status written = WriteCsrMatrixFile(path, c.matrix);
    EXPECT_EQ(written.code(), ErrorCode::kShape) << c.label;
    EXPECT_EQ(written.message(), c.message) << c.label;
    EXPECT_FALSE(std::filesystem::exists(path)) << c.label;
    ASSERT_TRUE(WriteDataFile(path, RawCsr(c.matrix)).ok()) << c.label;
    const Result<CsrMatrixData> read = ReadCsrMatrixFile(path, kLimit);
    EXPECT_EQ(read.status().code(), ErrorCode::kShape) << c.label;
    EXPECT_EQ(read.status().message(), c.message) << c.label;
    std::filesystem::remove(path);
  }
}

TEST(CsrMatrixFile, RefusesEachLayoutDefectByName) {
  const TemporaryDirectory directory;
  const std::filesystem::path path = directory.path() / "m.imce";
  struct Case {
    std::string label;
    DataFile file;
    std::string message;
  };
  const DataFile good = RawCsr(SampleCsr());
  std::vector<Case> cases;
  const auto edited = [&good](auto edit) {
    DataFile file = good;
    edit(file);
    return file;
  };
  cases.push_back({"kind",
                   edited([](DataFile& f) { f.kind = DataFileKind::kArray; }),
                   "sparse file: wrong kind"});
  cases.push_back({"no rows", edited([](DataFile& f) {
                     f.attributes.erase(f.attributes.begin());
                   }),
                   "sparse file: missing attribute rows"});
  cases.push_back({"no columns",
                   edited([](DataFile& f) { f.attributes.pop_back(); }),
                   "sparse file: missing attribute columns"});
  cases.push_back({"rows real", edited([](DataFile& f) {
                     f.attributes[0].type = AttributeType::kReal;
                   }),
                   "sparse file: unexpected attribute"});
  cases.push_back({"third attribute", edited([](DataFile& f) {
                     DataAttribute extra;
                     extra.name = "extra";
                     f.attributes.push_back(extra);
                   }),
                   "sparse file: unexpected attribute"});
  cases.push_back({"no offsets", edited([](DataFile& f) {
                     f.datasets.erase(f.datasets.begin());
                   }),
                   "sparse file: missing dataset row_offsets"});
  cases.push_back({"no columns", edited([](DataFile& f) {
                     f.datasets.erase(f.datasets.begin() + 1);
                   }),
                   "sparse file: missing dataset column_indices"});
  cases.push_back({"no values",
                   edited([](DataFile& f) { f.datasets.pop_back(); }),
                   "sparse file: missing dataset values"});
  cases.push_back({"offsets float64", edited([](DataFile& f) {
                     f.datasets[0].type = ElementType::kFloat64;
                   }),
                   "sparse file: unexpected dataset"});
  cases.push_back({"values rank 2",
                   edited([](DataFile& f) { f.datasets[2].extents = {2, 2}; }),
                   "sparse file: unexpected dataset"});
  cases.push_back({"fourth dataset", edited([](DataFile& f) {
                     Dataset extra = f.datasets[2];
                     extra.name = "extra";
                     f.datasets.push_back(extra);
                   }),
                   "sparse file: unexpected dataset"});
  ASSERT_TRUE(WriteDataFile(path, good).ok());
  ASSERT_TRUE(ReadCsrMatrixFile(path, kLimit).ok());
  for (const Case& c : cases) {
    ASSERT_TRUE(WriteDataFile(path, c.file).ok()) << c.label;
    const Result<CsrMatrixData> read = ReadCsrMatrixFile(path, kLimit);
    EXPECT_EQ(read.status().code(), ErrorCode::kEncoding) << c.label;
    EXPECT_EQ(read.status().message(), c.message) << c.label;
  }
}

// A deterministic computation with a floating-point state, an integer
// random-number state and a time: an explicit step of
// u' = (u[i-1] - 2 u[i] + u[i+1]) - u^3 + noise on a periodic grid.
struct Simulation {
  std::vector<double> u;
  std::uint64_t random = UINT64_C(0x9E3779B97F4A7C15);
  std::int64_t step = 0;
  double time = 0.0;

  static constexpr double kStep = 0.1;

  Simulation() : u(16) {
    for (std::size_t i = 0; i < u.size(); ++i) {
      u[i] = 1.0 / static_cast<double>(i + 3);
    }
  }

  void Advance() {
    // xorshift64 (Marsaglia 2003).
    random ^= random << 13U;
    random ^= random >> 7U;
    random ^= random << 17U;
    const double noise = (static_cast<double>(random >> 11U) * 0x1.0p-53) - 0.5;
    std::vector<double> next(u.size());
    const std::size_t n = u.size();
    for (std::size_t i = 0; i < n; ++i) {
      const double left = u[(i + n - 1) % n];
      const double right = u[(i + 1) % n];
      const double laplacian = left - (2.0 * u[i]) + right;
      next[i] =
          u[i] + (kStep * (laplacian - (u[i] * u[i] * u[i]) + (1e-3 * noise)));
    }
    u = next;
    time += kStep;
    ++step;
  }

  [[nodiscard]] Checkpoint Save() const {
    Checkpoint checkpoint;
    checkpoint.step = step;
    checkpoint.time = time;
    const std::array<std::int64_t, 1> n = {static_cast<std::int64_t>(u.size())};
    checkpoint.state.push_back(
        *MakeDataset("u", n, std::span<const double>(u)));
    const std::array<std::uint64_t, 1> r = {random};
    checkpoint.state.push_back(*MakeDataset("random",
                                            std::span<const std::int64_t>(),
                                            std::span<const std::uint64_t>(r)));
    return checkpoint;
  }

  // Restores from `checkpoint`; returns false when a dataset is missing.
  bool Restore(const Checkpoint& checkpoint) {
    step = checkpoint.step;
    time = checkpoint.time;
    std::vector<std::uint64_t> r;
    bool has_u = false;
    for (const Dataset& d : checkpoint.state) {
      has_u = has_u || d.name == "u";
      if (d.name == "u" && !DatasetValues(d, u).ok()) {
        return false;
      }
      if (d.name == "random" && (!DatasetValues(d, r).ok() || r.size() != 1)) {
        return false;
      }
    }
    if (r.size() != 1 || !has_u) {
      return false;
    }
    random = r[0];
    return true;
  }
};

std::vector<std::uint64_t> Bits(const Simulation& s) {
  std::vector<std::uint64_t> bits;
  bits.reserve(s.u.size() + 3);
  for (const double v : s.u) {
    bits.push_back(std::bit_cast<std::uint64_t>(v));
  }
  bits.push_back(s.random);
  bits.push_back(static_cast<std::uint64_t>(s.step));
  bits.push_back(std::bit_cast<std::uint64_t>(s.time));
  return bits;
}

// Acceptance A2: a checkpoint written after a completed step restarts to a
// continuation that equals the uninterrupted run bit for bit.
TEST(Checkpoint, RestartContinuesBitForBit) {
  constexpr int kSteps = 60;
  Simulation reference;
  for (int i = 0; i < kSteps; ++i) {
    reference.Advance();
  }
  const TemporaryDirectory directory;
  const std::filesystem::path path = directory.path() / "run.checkpoint";
  for (const int stop : {0, 1, 23, 59}) {
    Simulation first;
    for (int i = 0; i < stop; ++i) {
      first.Advance();
    }
    ASSERT_TRUE(WriteCheckpoint(path, first.Save()).ok()) << stop;
    const Result<Checkpoint> read = ReadCheckpoint(path, kLimit);
    ASSERT_TRUE(read.ok()) << read.status().message();
    Simulation restarted;
    restarted.u.assign(16, 0.0);
    restarted.random = 0;
    ASSERT_TRUE(restarted.Restore(*read)) << stop;
    EXPECT_EQ(Bits(restarted), Bits(first)) << stop;
    for (int i = stop; i < kSteps; ++i) {
      restarted.Advance();
    }
    EXPECT_EQ(Bits(restarted), Bits(reference)) << stop;
  }
  // The comparison is sensitive: restoring without the random state gives
  // another continuation.
  Simulation first;
  for (int i = 0; i < 23; ++i) {
    first.Advance();
  }
  Simulation partial;
  partial.u = first.u;
  partial.step = first.step;
  partial.time = first.time;
  for (int i = 23; i < kSteps; ++i) {
    partial.Advance();
  }
  EXPECT_NE(Bits(partial), Bits(reference));
}

TEST(Checkpoint, KeepsStepTimeAndStateBits) {
  const TemporaryDirectory directory;
  const std::filesystem::path path = directory.path() / "c";
  Checkpoint checkpoint;
  checkpoint.step = INT64_C(-9223372036854775807) - 1;
  checkpoint.time = std::bit_cast<double>(UINT64_C(0xfff0000000000001));
  const std::array<float, 2> f = {-0.0F, std::bit_cast<float>(0x7f800001U)};
  const std::array<std::int64_t, 1> two = {2};
  checkpoint.state.push_back(*MakeDataset("f", two, std::span<const float>(f)));
  ASSERT_TRUE(WriteCheckpoint(path, checkpoint).ok());
  const Result<Checkpoint> read = ReadCheckpoint(path, kLimit);
  ASSERT_TRUE(read.ok());
  EXPECT_EQ(read->step, checkpoint.step);
  EXPECT_EQ(std::bit_cast<std::uint64_t>(read->time),
            UINT64_C(0xfff0000000000001));
  ASSERT_EQ(read->state.size(), 1U);
  EXPECT_EQ(read->state[0].bytes, checkpoint.state[0].bytes);
  EXPECT_EQ(read->state[0].bytes, FromHex("000000800100807f"));
  // A refused write keeps the earlier checkpoint byte for byte.
  const std::vector<std::byte> before = data_test::ReadRaw(path);
  checkpoint.state.push_back(checkpoint.state[0]);
  EXPECT_EQ(WriteCheckpoint(path, checkpoint).code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(data_test::ReadRaw(path), before);
  EXPECT_EQ(directory.Names(), std::vector<std::string>{"c"});
}

TEST(Checkpoint, RefusesEachDefectByName) {
  const TemporaryDirectory directory;
  const std::filesystem::path path = directory.path() / "c";
  ASSERT_TRUE(WriteCheckpoint(path, Checkpoint{}).ok());
  const Result<DataFile> written = ReadDataFile(path, kLimit);
  ASSERT_TRUE(written.ok());
  const DataFile& good = *written;
  struct Case {
    std::string label;
    DataFile file;
    std::string message;
  };
  std::vector<Case> cases;
  const auto edited = [&good](auto edit) {
    DataFile file = good;
    edit(file);
    return file;
  };
  cases.push_back(
      {"kind", edited([](DataFile& f) { f.kind = DataFileKind::kCollection; }),
       "checkpoint: wrong kind"});
  cases.push_back({"no step", edited([](DataFile& f) {
                     f.attributes.erase(f.attributes.begin());
                   }),
                   "checkpoint: missing attribute step"});
  cases.push_back({"step real", edited([](DataFile& f) {
                     f.attributes[0].type = AttributeType::kReal;
                   }),
                   "checkpoint: missing attribute step"});
  cases.push_back({"no time",
                   edited([](DataFile& f) { f.attributes.pop_back(); }),
                   "checkpoint: missing attribute time"});
  cases.push_back({"time integer", edited([](DataFile& f) {
                     f.attributes[1].type = AttributeType::kInteger;
                   }),
                   "checkpoint: missing attribute time"});
  cases.push_back({"third attribute", edited([](DataFile& f) {
                     DataAttribute extra;
                     extra.name = "extra";
                     f.attributes.push_back(extra);
                   }),
                   "checkpoint: unexpected attribute"});
  for (const Case& c : cases) {
    ASSERT_TRUE(WriteDataFile(path, c.file).ok()) << c.label;
    const Result<Checkpoint> read = ReadCheckpoint(path, kLimit);
    EXPECT_EQ(read.status().code(), ErrorCode::kEncoding) << c.label;
    EXPECT_EQ(read.status().message(), c.message) << c.label;
  }
}

}  // namespace
}  // namespace imce
