// SPDX-License-Identifier: Apache-2.0
// Tests of csv.h: texts written by hand, bit-exact round trips checked
// with the C library's strtod as an independent reader, the named refusals
// and independence of the locale.
#include "imce/foundation/io/data/csv.h"

#include <gtest/gtest.h>
#include <locale.h>  // NOLINT(modernize-deprecated-headers): newlocale

#include <bit>
#include <clocale>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <limits>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include "data_test_support.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/file.h"

namespace imce {
namespace {

using data_test::TemporaryDirectory;

std::uint64_t BitsOf(double value) {
  return std::bit_cast<std::uint64_t>(value);
}

TEST(Csv, WritesTheExpectedText) {
  CsvTable table;
  table.columns = {"x", "Y_2.a-b"};
  table.values = {0.1,  -0.0, 1e100, 5e-324, 123456789012345680.0,
                  1e21, 1e-7, 2.5};
  const Result<std::string> text = FormatCsv(table);
  ASSERT_TRUE(text.ok()) << text.status().message();
  // The shortest text that reads back as each value, in the shorter of the
  // fixed and the scientific form (the fixed one when they tie).
  EXPECT_EQ(*text,
            "x,Y_2.a-b\n"
            "0.1,-0\n"
            "1e+100,5e-324\n"
            "123456789012345680,1e+21\n"
            "1e-07,2.5\n");
  CsvTable header_only;
  header_only.columns = {"a"};
  EXPECT_EQ(*FormatCsv(header_only), "a\n");
}

TEST(Csv, ReadsAHandWrittenText) {
  const Result<CsvTable> table =
      ParseCsv("t,u,v\n1,-2.5,1e3\n1E-3,0.000,-0\n2.5e+1,7e-0,0.1\n");
  ASSERT_TRUE(table.ok()) << table.status().message();
  EXPECT_EQ(table->columns, (std::vector<std::string>{"t", "u", "v"}));
  const std::vector<std::uint64_t> expected = {
      BitsOf(1.0),   BitsOf(-2.5), BitsOf(1000.0),
      BitsOf(0.001), BitsOf(0.0),  UINT64_C(0x8000000000000000),
      BitsOf(25.0),  BitsOf(7.0),  UINT64_C(0x3fb999999999999a)};
  std::vector<std::uint64_t> got;
  for (const double v : table->values) {
    got.push_back(BitsOf(v));
  }
  EXPECT_EQ(got, expected);
}

// 200000 finite doubles of uniformly random bit patterns (fixed seed) and
// the extremes: each is written, read back by ParseCsv and by strtod in
// the C locale, and both give its bits.
TEST(Csv, FiniteValuesRoundTripBitForBit) {
  std::mt19937_64 engine(20261231);
  CsvTable table;
  table.columns = {"v"};
  for (const std::uint64_t bits :
       {UINT64_C(0x0000000000000001), UINT64_C(0x000fffffffffffff),
        UINT64_C(0x0010000000000000), UINT64_C(0x7fefffffffffffff),
        UINT64_C(0x8000000000000000), UINT64_C(0xffefffffffffffff)}) {
    table.values.push_back(std::bit_cast<double>(bits));
  }
  while (table.values.size() < 200006) {
    const double value = std::bit_cast<double>(engine());
    if (std::isfinite(value)) {
      table.values.push_back(value);
    }
  }
  const Result<std::string> text = FormatCsv(table);
  ASSERT_TRUE(text.ok());
  const Result<CsvTable> read = ParseCsv(*text);
  ASSERT_TRUE(read.ok()) << read.status().message();
  ASSERT_EQ(read->values.size(), table.values.size());
  std::size_t line_start = 2;  // after "v\n"
  for (std::size_t i = 0; i < table.values.size(); ++i) {
    ASSERT_EQ(BitsOf(read->values[i]), BitsOf(table.values[i])) << i;
    const std::size_t end = text->find('\n', line_start);
    const std::string line = text->substr(line_start, end - line_start);
    line_start = end + 1;
    ASSERT_EQ(BitsOf(std::strtod(line.c_str(), nullptr)),
              BitsOf(table.values[i]))
        << line;
  }
}

TEST(Csv, RefusesEachDefectByName) {
  struct Case {
    std::string text;
    std::string message;
  };
  const std::vector<Case> cases = {
      {"", "CSV: empty text"},
      {"a\n1", "CSV: line not terminated"},
      {"a", "CSV: line not terminated"},
      {"a\r\n1\r\n", "CSV: carriage return"},
      {"a\n1\r\n", "CSV: carriage return"},
      {"\n", "CSV: invalid name"},
      {"a,\n", "CSV: invalid name"},
      {"a b\n", "CSV: invalid name"},
      {"\"a\"\n", "CSV: invalid name"},
      {std::string(256, 'a') + "\n", "CSV: invalid name"},
      {"a,b,a\n", "CSV: duplicate name"},
      {"a\n\n", "CSV: invalid number"},
      {"a\n+1\n", "CSV: invalid number"},
      {"a\n.5\n", "CSV: invalid number"},
      {"a\n5.\n", "CSV: invalid number"},
      {"a\n1e\n", "CSV: invalid number"},
      {"a\n1e+\n", "CSV: invalid number"},
      {"a\n 1\n", "CSV: invalid number"},
      {"a\n1 \n", "CSV: invalid number"},
      {"a\nnan\n", "CSV: invalid number"},
      {"a\ninf\n", "CSV: invalid number"},
      {"a\n-inf\n", "CSV: invalid number"},
      {"a\n0x1p3\n", "CSV: invalid number"},
      {"a\n1,5\n", "CSV: wrong number of fields"},
      {"a,b\n1\n", "CSV: wrong number of fields"},
      {"a,b\n1,2\n3,4,5\n", "CSV: wrong number of fields"},
      {"a\n\"1\"\n", "CSV: invalid number"},
      {"a\n1e309\n", "CSV: number out of range"},
      {"a\n-1e309\n", "CSV: number out of range"},
      {"a\n1e-400\n", "CSV: number out of range"},
  };
  ASSERT_TRUE(ParseCsv("a\n1\n").ok());
  for (const Case& c : cases) {
    const Result<CsvTable> table = ParseCsv(c.text);
    ASSERT_FALSE(table.ok()) << c.text;
    EXPECT_EQ(table.status().code(), ErrorCode::kEncoding) << c.text;
    EXPECT_EQ(table.status().message(), c.message) << c.text;
  }
}

TEST(Csv, WriterRefusesEachDefectByName) {
  struct Case {
    CsvTable table;
    ErrorCode code;
    std::string message;
  };
  const std::vector<Case> cases = {
      {{{}, {}}, ErrorCode::kShape, "CSV: no column"},
      {{{"a", "b"}, {1.0}},
       ErrorCode::kShape,
       "CSV: values do not fill the rows"},
      {{{"a b"}, {}}, ErrorCode::kInvalidArgument, "CSV: invalid name"},
      {{{"a", "a"}, {}}, ErrorCode::kInvalidArgument, "CSV: duplicate name"},
      {{{"a"}, {std::numeric_limits<double>::infinity()}},
       ErrorCode::kInvalidArgument,
       "CSV: non-finite value"},
      {{{"a"}, {std::numeric_limits<double>::quiet_NaN()}},
       ErrorCode::kInvalidArgument,
       "CSV: non-finite value"},
  };
  const TemporaryDirectory directory;
  const std::filesystem::path path = directory.path() / "t.csv";
  for (const Case& c : cases) {
    const Result<std::string> text = FormatCsv(c.table);
    ASSERT_FALSE(text.ok()) << c.message;
    EXPECT_EQ(text.status().code(), c.code);
    EXPECT_EQ(text.status().message(), c.message);
    EXPECT_EQ(WriteCsvFile(path, c.table).message(), c.message);
    EXPECT_FALSE(std::filesystem::exists(path)) << c.message;
  }
}

TEST(Csv, FilesRoundTrip) {
  const TemporaryDirectory directory;
  const std::filesystem::path path = directory.path() / "t.csv";
  CsvTable table;
  table.columns = {"step", "error"};
  table.values = {1, 0.25, 2, 0.0625};
  ASSERT_TRUE(WriteCsvFile(path, table).ok());
  EXPECT_EQ(*ReadTextFile(path, 100), "step,error\n1,0.25\n2,0.0625\n");
  const Result<CsvTable> read = ReadCsvFile(path, 100);
  ASSERT_TRUE(read.ok());
  EXPECT_EQ(read->columns, table.columns);
  EXPECT_EQ(read->values, table.values);
  EXPECT_EQ(ReadCsvFile(path, 10).status().code(), ErrorCode::kOverflow);
}

// In each locale of IMCE_IO_TEST_LOCALES (decimal separators ',' and
// U+066B, built by foundation.io's fixture), numbers are written and read
// as in the C locale.
TEST(Csv, NumbersIgnoreTheLocale) {
  // The test's process has one thread.
  // NOLINTNEXTLINE(concurrency-mt-unsafe)
  const char* names = std::getenv("IMCE_IO_TEST_LOCALES");
  if (names == nullptr || *names == '\0') {
    GTEST_SKIP() << "no test locales were built (IMCE_IO_TEST_LOCALES)";
  }
  CsvTable table;
  table.columns = {"a", "b"};
  table.values = {0.1, -2.5e-3};
  const std::string expected = "a,b\n0.1,-0.0025\n";
  std::string_view list(names);
  while (!list.empty()) {
    const std::size_t comma = list.find(',');
    const std::string name(list.substr(0, comma));
    list = comma == std::string_view::npos ? std::string_view()
                                           : list.substr(comma + 1);
    using LocaleHandle = decltype(uselocale(nullptr));
    const LocaleHandle locale = newlocale(LC_ALL_MASK, name.c_str(), nullptr);
    ASSERT_NE(locale, nullptr) << name;
    const LocaleHandle previous = uselocale(locale);
    // As above, one thread.
    // NOLINTNEXTLINE(concurrency-mt-unsafe)
    EXPECT_STRNE(localeconv()->decimal_point, ".") << name;
    const Result<std::string> text = FormatCsv(table);
    const Result<CsvTable> read = ParseCsv(expected);
    uselocale(previous);
    freelocale(locale);
    ASSERT_TRUE(text.ok()) << name;
    EXPECT_EQ(*text, expected) << name;
    ASSERT_TRUE(read.ok()) << name;
    EXPECT_EQ(BitsOf(read->values[0]), UINT64_C(0x3fb999999999999a)) << name;
    EXPECT_EQ(BitsOf(read->values[1]), UINT64_C(0xbf647ae147ae147b)) << name;
  }
}

}  // namespace
}  // namespace imce
