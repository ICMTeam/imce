// SPDX-License-Identifier: Apache-2.0
// Tests of matrix_market.h: texts written by hand after the format's
// description, bit-exact round trips and the named refusals.
#include "imce/foundation/io/data/matrix_market.h"

#include <gtest/gtest.h>

#include <bit>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <string>
#include <vector>

#include "data_test_support.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"

namespace imce {
namespace {

using data_test::TemporaryDirectory;

std::vector<std::uint64_t> Bits(const std::vector<double>& values) {
  std::vector<std::uint64_t> bits;
  bits.reserve(values.size());
  for (const double v : values) {
    bits.push_back(std::bit_cast<std::uint64_t>(v));
  }
  return bits;
}

// The example of the format description (a 5 x 5 matrix with 8 entries),
// with its comment lines, leading blanks, tabs and an upper-case banner.
TEST(MatrixMarket, ReadsTheExampleOfTheFormatDescription) {
  const Result<MatrixMarketMatrix> m = ParseMatrixMarket(
      "%%MatrixMarket MATRIX Coordinate Real General\n"
      "%=================================================================\n"
      "%\n"
      "% This ASCII file represents a sparse MxN matrix with L\n"
      "% nonzeros in the following Matrix Market format:\n"
      "\n"
      "  5  5  8\n"
      "    1     1   1.000e+00\n"
      "    2     2   1.050e+01\n"
      "    3     3   1.500e-02\n"
      "    1     4   6.000e+00\n"
      "    4     2   2.505e+02\n"
      "    4     4  -2.800e+02\n"
      "    4     5   3.332e+01\n"
      "    5\t5\t1.200e+01\t\n");
  ASSERT_TRUE(m.ok()) << m.status().message();
  EXPECT_EQ(m->format, MatrixMarketFormat::kCoordinate);
  EXPECT_EQ(m->symmetry, MatrixMarketSymmetry::kGeneral);
  EXPECT_EQ(m->rows, 5);
  EXPECT_EQ(m->columns, 5);
  EXPECT_EQ(m->row_indices,
            (std::vector<std::int64_t>{0, 1, 2, 0, 3, 3, 3, 4}));
  EXPECT_EQ(m->column_indices,
            (std::vector<std::int64_t>{0, 1, 2, 3, 1, 3, 4, 4}));
  EXPECT_EQ(Bits(m->values),
            Bits({1.0, 10.5, 0.015, 6.0, 250.5, -280.0, 33.32, 12.0}));
}

TEST(MatrixMarket, ReadsSymmetricAndArrayForms) {
  const Result<MatrixMarketMatrix> s = ParseMatrixMarket(
      "%%MatrixMarket matrix coordinate real symmetric\n"
      "3 3 3\n"
      "1 1 2\n"
      "3 1 -.5\n"
      "3 3 +4.\n");
  ASSERT_TRUE(s.ok()) << s.status().message();
  EXPECT_EQ(s->symmetry, MatrixMarketSymmetry::kSymmetric);
  EXPECT_EQ(s->row_indices, (std::vector<std::int64_t>{0, 2, 2}));
  EXPECT_EQ(s->column_indices, (std::vector<std::int64_t>{0, 0, 2}));
  EXPECT_EQ(Bits(s->values), Bits({2.0, -0.5, 4.0}));
  const Result<MatrixMarketMatrix> a = ParseMatrixMarket(
      "%%MatrixMarket matrix array real general\n"
      "% column by column\n"
      "2 3\n1\n2\n3\n4\n5\n-0\n");
  ASSERT_TRUE(a.ok()) << a.status().message();
  EXPECT_EQ(a->format, MatrixMarketFormat::kArray);
  EXPECT_EQ(a->rows, 2);
  EXPECT_EQ(a->columns, 3);
  EXPECT_TRUE(a->row_indices.empty());
  EXPECT_EQ(Bits(a->values), Bits({1, 2, 3, 4, 5, -0.0}));
  const Result<MatrixMarketMatrix> empty = ParseMatrixMarket(
      "%%MatrixMarket matrix coordinate real general\n0 7 0\n");
  ASSERT_TRUE(empty.ok());
  EXPECT_EQ(empty->columns, 7);
}

TEST(MatrixMarket, WritesTheExpectedText) {
  MatrixMarketMatrix m;
  m.rows = 3;
  m.columns = 2;
  m.row_indices = {0, 2};
  m.column_indices = {1, 0};
  m.values = {0.1, -1e-300};
  EXPECT_EQ(*FormatMatrixMarket(m),
            "%%MatrixMarket matrix coordinate real general\n"
            "3 2 2\n"
            "1 2 0.1\n"
            "3 1 -1e-300\n");
  MatrixMarketMatrix s;
  s.symmetry = MatrixMarketSymmetry::kSymmetric;
  s.rows = 2;
  s.columns = 2;
  s.row_indices = {1};
  s.column_indices = {0};
  s.values = {3.0};
  EXPECT_EQ(*FormatMatrixMarket(s),
            "%%MatrixMarket matrix coordinate real symmetric\n"
            "2 2 1\n"
            "2 1 3\n");
  MatrixMarketMatrix a;
  a.format = MatrixMarketFormat::kArray;
  a.rows = 1;
  a.columns = 2;
  a.values = {-0.0, 1e21};
  EXPECT_EQ(*FormatMatrixMarket(a),
            "%%MatrixMarket matrix array real general\n"
            "1 2\n"
            "-0\n"
            "1e+21\n");
}

TEST(MatrixMarket, FilesRoundTripBitForBit) {
  MatrixMarketMatrix m;
  m.rows = 4;
  m.columns = 3;
  m.row_indices = {3, 0, 3, 1};
  m.column_indices = {2, 0, 2, 1};
  m.values = {std::bit_cast<double>(UINT64_C(0x0000000000000001)),
              std::bit_cast<double>(UINT64_C(0x7fefffffffffffff)), 1.0 / 3.0,
              -0.0};
  const TemporaryDirectory directory;
  const std::filesystem::path path = directory.path() / "m.mtx";
  ASSERT_TRUE(WriteMatrixMarketFile(path, m).ok());
  const Result<MatrixMarketMatrix> read = ReadMatrixMarketFile(path, 1000);
  ASSERT_TRUE(read.ok()) << read.status().message();
  EXPECT_EQ(read->row_indices, m.row_indices);
  EXPECT_EQ(read->column_indices, m.column_indices);
  EXPECT_EQ(Bits(read->values), Bits(m.values));
  EXPECT_EQ(ReadMatrixMarketFile(path, 10).status().code(),
            ErrorCode::kOverflow);
}

TEST(MatrixMarket, ReaderRefusesEachDefectByName) {
  using enum ErrorCode;
  struct Case {
    std::string text;
    ErrorCode code;
    std::string message;
  };
  const std::string g = "%%MatrixMarket matrix coordinate real general\n";
  const std::string a = "%%MatrixMarket matrix array real general\n";
  const std::string s = "%%MatrixMarket matrix coordinate real symmetric\n";
  const std::vector<Case> cases = {
      {"", kEncoding, "Matrix Market: line not terminated"},
      {g + "1 1 1\n1 1 1", kEncoding, "Matrix Market: line not terminated"},
      {g + "1 1 1\r\n1 1 1\n", kEncoding, "Matrix Market: carriage return"},
      {"%MatrixMarket matrix coordinate real general\n1 1 0\n", kEncoding,
       "Matrix Market: bad banner"},
      {"%%MatrixMarket matrix coordinate real\n1 1 0\n", kEncoding,
       "Matrix Market: bad banner"},
      {"%%MatrixMarket matrix coordinate real general x\n1 1 0\n", kEncoding,
       "Matrix Market: bad banner"},
      {"%%MatrixMarket tensor coordinate real general\n1 1 0\n", kEncoding,
       "Matrix Market: unknown object"},
      {"%%MatrixMarket vector coordinate real general\n1 1 0\n", kUnsupported,
       "Matrix Market: unsupported object"},
      {"%%MatrixMarket matrix dense real general\n1 1\n1\n", kEncoding,
       "Matrix Market: unknown format"},
      {"%%MatrixMarket matrix coordinate double general\n1 1 0\n", kEncoding,
       "Matrix Market: unknown field"},
      {"%%MatrixMarket matrix coordinate integer general\n1 1 0\n",
       kUnsupported, "Matrix Market: unsupported field"},
      {"%%MatrixMarket matrix coordinate complex general\n1 1 0\n",
       kUnsupported, "Matrix Market: unsupported field"},
      {"%%MatrixMarket matrix coordinate pattern general\n1 1 0\n",
       kUnsupported, "Matrix Market: unsupported field"},
      {"%%MatrixMarket matrix coordinate real upper\n1 1 0\n", kEncoding,
       "Matrix Market: unknown symmetry"},
      {"%%MatrixMarket matrix coordinate real skew-symmetric\n1 1 0\n",
       kUnsupported, "Matrix Market: unsupported symmetry"},
      {"%%MatrixMarket matrix coordinate real hermitian\n1 1 0\n", kUnsupported,
       "Matrix Market: unsupported symmetry"},
      {"%%MatrixMarket matrix array real symmetric\n1 1\n1\n", kUnsupported,
       "Matrix Market: array symmetric"},
      {g, kEncoding, "Matrix Market: missing size line"},
      {g + "% only a comment\n\n", kEncoding,
       "Matrix Market: missing size line"},
      {g + "1 1\n", kEncoding, "Matrix Market: bad size line"},
      {g + "1 1 0 0\n", kEncoding, "Matrix Market: bad size line"},
      {a + "1 1 1\n1\n", kEncoding, "Matrix Market: bad size line"},
      {g + "1 -1 0\n", kEncoding, "Matrix Market: invalid integer"},
      {g + "1 +1 0\n", kEncoding, "Matrix Market: invalid integer"},
      {g + "1 1.0 0\n", kEncoding, "Matrix Market: invalid integer"},
      {g + "9223372036854775808 1 0\n", kShape,
       "Matrix Market: size out of range"},
      {g + "4611686018427387905 1 0\n", kShape,
       "Matrix Market: size out of range"},
      {g + "2 3 7\n", kShape, "Matrix Market: size out of range"},
      {g + "0 3 1\n", kShape, "Matrix Market: size out of range"},
      {s + "3 3 7\n", kShape, "Matrix Market: size out of range"},
      {s + "2 3 0\n", kShape, "Matrix Market: not square"},
      {g + "2 2 2\n1 1 1\n", kEncoding, "Matrix Market: missing entries"},
      {g + "2 2 1\n1 1 1\n2 2 2\n", kEncoding, "Matrix Market: trailing data"},
      {g + "2 2 1\n1 1 1\n\n", kEncoding, "Matrix Market: trailing data"},
      {g + "2 2 2\n1 1 1\n\n2 2 2\n", kEncoding,
       "Matrix Market: bad entry line"},
      {g + "2 2 1\n1 1   \n", kEncoding, "Matrix Market: bad entry line"},
      // Fewer bytes than the shortest entry line ("1 1 0\n") needs.
      {g + "2 2 1\n1 1\n", kEncoding, "Matrix Market: missing entries"},
      {g + "2 2 1\n1 1 1 1\n", kEncoding, "Matrix Market: bad entry line"},
      {a + "1 1\n1 2\n", kEncoding, "Matrix Market: bad entry line"},
      {g + "2 2 1\n1 x 1\n", kEncoding, "Matrix Market: invalid integer"},
      {g + "2 2 1\n1 1 nan\n", kEncoding, "Matrix Market: invalid number"},
      {g + "2 2 1\n1 1 inf\n", kEncoding, "Matrix Market: invalid number"},
      {g + "2 2 1\n1 1 1.0d0\n", kEncoding, "Matrix Market: invalid number"},
      {g + "2 2 1\n1 1 .\n", kEncoding, "Matrix Market: invalid number"},
      {g + "2 2 1\n1 1 1e999\n", kEncoding,
       "Matrix Market: number out of range"},
      {g + "2 2 1\n0 1 1\n", kIndex, "Matrix Market: index out of range"},
      {g + "2 2 1\n3 1 1\n", kIndex, "Matrix Market: index out of range"},
      {g + "2 2 1\n1 3 1\n", kIndex, "Matrix Market: index out of range"},
      {g + "2 2 1\n1 99999999999999999999 1\n", kIndex,
       "Matrix Market: index out of range"},
      {s + "2 2 1\n1 2 1\n", kIndex, "Matrix Market: entry above the diagonal"},
  };
  ASSERT_TRUE(ParseMatrixMarket(g + "2 2 1\n1 1 1\n").ok());
  for (const Case& c : cases) {
    const Result<MatrixMarketMatrix> m = ParseMatrixMarket(c.text);
    ASSERT_FALSE(m.ok()) << c.text;
    EXPECT_EQ(m.status().code(), c.code) << c.text;
    EXPECT_EQ(m.status().message(), c.message) << c.text;
  }
}

// A stated number of entries larger than the text can hold is refused
// before memory is reserved for it.
TEST(MatrixMarket, EntryCountIsCheckedAgainstTheText) {
  const Result<MatrixMarketMatrix> m = ParseMatrixMarket(
      "%%MatrixMarket matrix coordinate real general\n"
      "4611686018427387904 4611686018427387904 4611686018427387904\n"
      "1 1 1\n");
  EXPECT_EQ(m.status().message(), "Matrix Market: missing entries");
  const Result<MatrixMarketMatrix> a = ParseMatrixMarket(
      "%%MatrixMarket matrix array real general\n"
      "2147483648 2147483648\n1\n");
  EXPECT_EQ(a.status().message(), "Matrix Market: missing entries");
  // An array of more than 2^62 values (the product is representable).
  const Result<MatrixMarketMatrix> large = ParseMatrixMarket(
      "%%MatrixMarket matrix array real general\n"
      "2147483649 2147483648\n1\n");
  EXPECT_EQ(large.status().code(), ErrorCode::kShape);
  EXPECT_EQ(large.status().message(), "Matrix Market: size out of range");
}

// The writer accepts exactly the entry counts the reader accepts: every
// position (repeated positions allowed) of a general and of a symmetric
// matrix is written and read back.
TEST(MatrixMarket, WriterAndReaderAgreeOnTheEntryLimit) {
  MatrixMarketMatrix general;
  general.rows = 1;
  general.columns = 2;
  general.row_indices = {0, 0};
  general.column_indices = {0, 0};
  general.values = {1.0, 2.0};
  MatrixMarketMatrix symmetric;
  symmetric.symmetry = MatrixMarketSymmetry::kSymmetric;
  symmetric.rows = 2;
  symmetric.columns = 2;
  symmetric.row_indices = {1, 1, 1};
  symmetric.column_indices = {0, 0, 1};
  symmetric.values = {1.0, 2.0, 3.0};
  for (const MatrixMarketMatrix& m : {general, symmetric}) {
    const Result<std::string> text = FormatMatrixMarket(m);
    ASSERT_TRUE(text.ok()) << text.status().message();
    const Result<MatrixMarketMatrix> read = ParseMatrixMarket(*text);
    ASSERT_TRUE(read.ok()) << read.status().message();
    EXPECT_EQ(read->row_indices, m.row_indices);
    EXPECT_EQ(read->column_indices, m.column_indices);
    EXPECT_EQ(read->values, m.values);
  }
  EXPECT_EQ(*FormatMatrixMarket(general),
            "%%MatrixMarket matrix coordinate real general\n1 2 2\n"
            "1 1 1\n1 1 2\n");
  // One entry more than the positions: the reader refuses it, as the
  // writer does (WriterRefusesEachDefectByName).
  const Result<MatrixMarketMatrix> over = ParseMatrixMarket(
      "%%MatrixMarket matrix coordinate real general\n1 2 3\n"
      "1 1 1\n1 1 2\n1 1 3\n");
  EXPECT_EQ(over.status().message(), "Matrix Market: size out of range");
  const Result<MatrixMarketMatrix> over_symmetric = ParseMatrixMarket(
      "%%MatrixMarket matrix coordinate real symmetric\n2 2 4\n"
      "2 1 1\n2 1 2\n2 2 3\n1 1 4\n");
  EXPECT_EQ(over_symmetric.status().message(),
            "Matrix Market: size out of range");
  general.values.push_back(3.0);
  general.row_indices.push_back(0);
  general.column_indices.push_back(1);
  EXPECT_EQ(FormatMatrixMarket(general).status().message(),
            "Matrix Market: size out of range");
}

TEST(MatrixMarket, WriterRefusesEachDefectByName) {
  using enum ErrorCode;
  MatrixMarketMatrix good;
  good.rows = 2;
  good.columns = 2;
  good.row_indices = {1};
  good.column_indices = {0};
  good.values = {1.0};
  struct Case {
    std::string label;
    MatrixMarketMatrix m;
    ErrorCode code;
    std::string message;
  };
  const auto edited = [&good](auto edit) {
    MatrixMarketMatrix m = good;
    edit(m);
    return m;
  };
  const std::vector<Case> cases = {
      {"format", edited([](MatrixMarketMatrix& m) {
         m.format = data_test::Unnamed<MatrixMarketFormat>(2);
       }),
       kInvalidArgument, "Matrix Market: unknown format"},
      {"symmetry", edited([](MatrixMarketMatrix& m) {
         m.symmetry = data_test::Unnamed<MatrixMarketSymmetry>(2);
       }),
       kInvalidArgument, "Matrix Market: unknown symmetry"},
      {"array symmetric", edited([](MatrixMarketMatrix& m) {
         m.format = MatrixMarketFormat::kArray;
         m.symmetry = MatrixMarketSymmetry::kSymmetric;
         m.row_indices.clear();
         m.column_indices.clear();
         m.values = {1, 2, 2, 3};
       }),
       kUnsupported, "Matrix Market: array symmetric"},
      {"rows -1", edited([](MatrixMarketMatrix& m) { m.rows = -1; }), kShape,
       "Matrix Market: size out of range"},
      {"columns 2^62 + 1", edited([](MatrixMarketMatrix& m) {
         m.columns = (INT64_C(1) << 62) + 1;
       }),
       kShape, "Matrix Market: size out of range"},
      {"not square", edited([](MatrixMarketMatrix& m) {
         m.symmetry = MatrixMarketSymmetry::kSymmetric;
         m.columns = 3;
       }),
       kShape, "Matrix Market: not square"},
      {"5 entries in 2 x 2", edited([](MatrixMarketMatrix& m) {
         m.row_indices = {0, 0, 1, 1, 1};
         m.column_indices = {0, 1, 0, 1, 1};
         m.values = {1, 2, 3, 4, 5};
       }),
       kShape, "Matrix Market: size out of range"},
      {"4 symmetric entries in 2 x 2", edited([](MatrixMarketMatrix& m) {
         m.symmetry = MatrixMarketSymmetry::kSymmetric;
         m.row_indices = {0, 1, 1, 1};
         m.column_indices = {0, 0, 1, 1};
         m.values = {1, 2, 3, 4};
       }),
       kShape, "Matrix Market: size out of range"},
      {"index lengths",
       edited([](MatrixMarketMatrix& m) { m.row_indices.push_back(0); }),
       kShape, "Matrix Market: index vectors"},
      {"array with indices", edited([](MatrixMarketMatrix& m) {
         m.format = MatrixMarketFormat::kArray;
         m.values = {1, 2, 3, 4};
       }),
       kShape, "Matrix Market: index vectors"},
      {"array length", edited([](MatrixMarketMatrix& m) {
         m.format = MatrixMarketFormat::kArray;
         m.row_indices.clear();
         m.column_indices.clear();
         m.values = {1, 2, 3};
       }),
       kShape, "Matrix Market: array length"},
      {"row 2", edited([](MatrixMarketMatrix& m) { m.row_indices = {2}; }),
       kIndex, "Matrix Market: index out of range"},
      {"column -1",
       edited([](MatrixMarketMatrix& m) { m.column_indices = {-1}; }), kIndex,
       "Matrix Market: index out of range"},
      {"above diagonal", edited([](MatrixMarketMatrix& m) {
         m.symmetry = MatrixMarketSymmetry::kSymmetric;
         m.row_indices = {0};
         m.column_indices = {1};
       }),
       kIndex, "Matrix Market: entry above the diagonal"},
      {"nan", edited([](MatrixMarketMatrix& m) {
         m.values = {std::numeric_limits<double>::quiet_NaN()};
       }),
       kInvalidArgument, "Matrix Market: non-finite value"},
      {"inf", edited([](MatrixMarketMatrix& m) {
         m.values = {-std::numeric_limits<double>::infinity()};
       }),
       kInvalidArgument, "Matrix Market: non-finite value"},
  };
  ASSERT_TRUE(FormatMatrixMarket(good).ok());
  const TemporaryDirectory directory;
  const std::filesystem::path path = directory.path() / "m.mtx";
  for (const Case& c : cases) {
    const Result<std::string> text = FormatMatrixMarket(c.m);
    ASSERT_FALSE(text.ok()) << c.label;
    EXPECT_EQ(text.status().code(), c.code) << c.label;
    EXPECT_EQ(text.status().message(), c.message) << c.label;
    EXPECT_EQ(WriteMatrixMarketFile(path, c.m).message(), c.message);
    EXPECT_FALSE(std::filesystem::exists(path)) << c.label;
  }
}

}  // namespace
}  // namespace imce
