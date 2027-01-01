// SPDX-License-Identifier: Apache-2.0
// Tests of container.h: the byte layout against images built by hand and
// by an independent field-by-field builder, bit-exact round trips of every
// element type, the named refusals of the decoder and the encoder, and
// atomic writes.
#include "imce/foundation/io/data/container.h"

#include <gtest/gtest.h>
#include <sys/stat.h>
#include <sys/types.h>

#include <array>
#include <bit>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "data_test_support.h"
#include "imce/foundation/array/scalars/complex.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"

namespace imce {
namespace {

using data_test::FromHex;
using data_test::ImageBuilder;
using data_test::TemporaryDirectory;

// A data file of kind 4 with the attributes n = -2 (integer) and t = "ab"
// (text) and the float64 dataset v of extents [2] holding 1.0 and -0.0,
// written out byte by byte from the layout of container.h; the trailer is
// the SHA-256 of the first 117 bytes as Python's hashlib computes it.
constexpr std::string_view kHandImage =
    "89494d43450d0a1a"                  // magic
    "01000000"                          // version 1
    "04030201"                          // byte-order mark 0x01020304
    "04000000"                          // kind: collection
    "00000000"                          // reserved
    "02000000"                          // 2 attributes
    "01000000"                          // 1 dataset
    "9500000000000000"                  // length 149
    "010000006e"                        // name "n"
    "01000000feffffffffffffff"          // integer -2
    "0100000074"                        // name "t"
    "03000000020000006162"              // text "ab"
    "0100000076"                        // name "v"
    "06000000"                          // float64
    "01000000"                          // rank 1
    "0200000000000000"                  // extent 2
    "1000000000000000"                  // 16 payload bytes
    "000000000000f03f"                  // 1.0
    "0000000000000080"                  // -0.0
    "b55e7f0c3e1798f06dba18b4583ec0ba"  // SHA-256
    "309352c92bac3c3809cc03e4428dc80f";

DataFile HandFile() {
  DataFile file;
  file.kind = DataFileKind::kCollection;
  DataAttribute n;
  n.name = "n";
  n.type = AttributeType::kInteger;
  n.integer = -2;
  DataAttribute t;
  t.name = "t";
  t.type = AttributeType::kText;
  t.text = "ab";
  file.attributes = {n, t};
  const std::array<std::int64_t, 1> extents = {2};
  const std::array<double, 2> values = {1.0, -0.0};
  file.datasets.push_back(
      *MakeDataset("v", extents, std::span<const double>(values)));
  return file;
}

TEST(DataContainer, HandBuiltImageDecodes) {
  const std::vector<std::byte> image = FromHex(kHandImage);
  ASSERT_EQ(image.size(), 149U);
  const Result<DataFile> file = DecodeDataFile(image);
  ASSERT_TRUE(file.ok()) << file.status().message();
  EXPECT_EQ(file->kind, DataFileKind::kCollection);
  ASSERT_EQ(file->attributes.size(), 2U);
  EXPECT_EQ(file->attributes[0].name, "n");
  EXPECT_EQ(file->attributes[0].type, AttributeType::kInteger);
  EXPECT_EQ(file->attributes[0].integer, -2);
  EXPECT_EQ(file->attributes[1].name, "t");
  EXPECT_EQ(file->attributes[1].type, AttributeType::kText);
  EXPECT_EQ(file->attributes[1].text, "ab");
  ASSERT_EQ(file->datasets.size(), 1U);
  EXPECT_EQ(file->datasets[0].name, "v");
  EXPECT_EQ(file->datasets[0].type, ElementType::kFloat64);
  EXPECT_EQ(file->datasets[0].extents, std::vector<std::int64_t>{2});
  std::vector<double> values;
  ASSERT_TRUE(DatasetValues(file->datasets[0], values).ok());
  ASSERT_EQ(values.size(), 2U);
  EXPECT_EQ(std::bit_cast<std::uint64_t>(values[0]),
            UINT64_C(0x3ff0000000000000));
  EXPECT_EQ(std::bit_cast<std::uint64_t>(values[1]),
            UINT64_C(0x8000000000000000));
}

TEST(DataContainer, EncoderAndWriterGiveTheHandBuiltImage) {
  const std::vector<std::byte> image = FromHex(kHandImage);
  const Result<std::vector<std::byte>> encoded = EncodeDataFile(HandFile());
  ASSERT_TRUE(encoded.ok()) << encoded.status().message();
  EXPECT_EQ(*encoded, image);
  // Determinism: the same contents give the same bytes again.
  EXPECT_EQ(*EncodeDataFile(HandFile()), image);
  const TemporaryDirectory directory;
  const std::filesystem::path path = directory.path() / "hand.imce";
  ASSERT_TRUE(WriteDataFile(path, HandFile()).ok());
  EXPECT_EQ(data_test::ReadRaw(path), image);
  EXPECT_EQ(directory.Names(), std::vector<std::string>{"hand.imce"});
}

// The payload bytes of one element of each type, written by hand from
// IEC 559 and two's complement, little-endian.
TEST(DataContainer, PayloadBytesOfEachElementType) {
  const std::array<std::int64_t, 1> one = {1};
  const auto payload = [](const Result<Dataset>& dataset) {
    EXPECT_TRUE(dataset.ok());
    return dataset.ok() ? dataset->bytes : std::vector<std::byte>{};
  };
  const std::array<std::uint8_t, 1> u8 = {0xAB};
  const std::array<std::int32_t, 1> i32 = {-2};
  const std::array<std::int64_t, 1> i64 = {0x0102030405060708};
  const std::array<std::uint64_t, 1> u64 = {UINT64_C(0xF1F2F3F4F5F6F7F8)};
  const std::array<float, 1> f32 = {1.0F};
  const std::array<double, 1> f64 = {-2.0};
  const std::array<Complex<float>, 1> c64 = {Complex<float>(1.0F, -0.0F)};
  const std::array<Complex<double>, 1> c128 = {Complex<double>(0.5, 2.0)};
  EXPECT_EQ(payload(MakeDataset("a", one, std::span<const std::uint8_t>(u8))),
            FromHex("ab"));
  EXPECT_EQ(payload(MakeDataset("a", one, std::span<const std::int32_t>(i32))),
            FromHex("feffffff"));
  EXPECT_EQ(payload(MakeDataset("a", one, std::span<const std::int64_t>(i64))),
            FromHex("0807060504030201"));
  EXPECT_EQ(payload(MakeDataset("a", one, std::span<const std::uint64_t>(u64))),
            FromHex("f8f7f6f5f4f3f2f1"));
  EXPECT_EQ(payload(MakeDataset("a", one, std::span<const float>(f32))),
            FromHex("0000803f"));
  EXPECT_EQ(payload(MakeDataset("a", one, std::span<const double>(f64))),
            FromHex("00000000000000c0"));
  EXPECT_EQ(
      payload(MakeDataset("a", one, std::span<const Complex<float>>(c64))),
      FromHex("0000803f00000080"));
  EXPECT_EQ(
      payload(MakeDataset("a", one, std::span<const Complex<double>>(c128))),
      FromHex("000000000000e03f0000000000000040"));
  EXPECT_EQ(ElementSize(ElementType::kUint8), 1U);
  EXPECT_EQ(ElementSize(ElementType::kComplex128), 16U);
  EXPECT_EQ(ElementSize(data_test::Unnamed<ElementType>(0)), 0U);
  EXPECT_EQ(ElementSize(data_test::Unnamed<ElementType>(9)), 0U);
}

// Encodes `values` in a dataset of extents {n} (or {} for one value), writes
// it to a file, reads it back and returns the decoded values.
template <typename T>
std::vector<T> RoundTrip(const std::vector<T>& values,
                         const std::filesystem::path& path) {
  const std::array<std::int64_t, 1> extents = {
      static_cast<std::int64_t>(values.size())};
  Result<Dataset> dataset =
      MakeDataset("values", extents, std::span<const T>(values));
  EXPECT_TRUE(dataset.ok());
  DataFile file;
  file.datasets.push_back(*dataset);
  EXPECT_TRUE(WriteDataFile(path, file).ok());
  const Result<DataFile> read = ReadDataFile(path, std::size_t{1} << 20U);
  EXPECT_TRUE(read.ok());
  std::vector<T> decoded;
  if (read.ok() && read->datasets.size() == 1) {
    EXPECT_EQ(read->datasets[0].extents,
              std::vector<std::int64_t>(extents.begin(), extents.end()));
    EXPECT_TRUE(DatasetValues(read->datasets[0], decoded).ok());
  }
  return decoded;
}

template <typename T, typename Bits>
std::vector<Bits> BitsOf(const std::vector<T>& values) {
  std::vector<Bits> bits;
  bits.reserve(values.size());
  for (const T& v : values) {
    bits.push_back(std::bit_cast<Bits>(v));
  }
  return bits;
}

const std::vector<std::uint64_t>& DoubleSpecials() {
  static const std::vector<std::uint64_t> bits = {
      UINT64_C(0x0000000000000000),  // +0
      UINT64_C(0x8000000000000000),  // -0
      UINT64_C(0x7ff0000000000000),  // +inf
      UINT64_C(0xfff0000000000000),  // -inf
      UINT64_C(0x7ff8000000000123),  // quiet NaN with a payload
      UINT64_C(0x7ff0000000000001),  // signalling NaN
      UINT64_C(0xfff800000000abcd),  // negative quiet NaN with a payload
      UINT64_C(0x0000000000000001),  // smallest subnormal
      UINT64_C(0x000fffffffffffff),  // largest subnormal
      UINT64_C(0x7fefffffffffffff),  // largest finite
      UINT64_C(0x3fb999999999999a),  // 0.1
  };
  return bits;
}

const std::vector<std::uint32_t>& FloatSpecials() {
  static const std::vector<std::uint32_t> bits = {
      0x00000000U, 0x80000000U, 0x7f800000U, 0xff800000U,
      0x7fc00123U, 0x7f800001U, 0xffc0abcdU, 0x00000001U,
      0x007fffffU, 0x7f7fffffU, 0x3dcccccdU,
  };
  return bits;
}

TEST(DataContainer, EveryElementTypeRoundTripsBitForBit) {
  const TemporaryDirectory directory;
  const std::filesystem::path path = directory.path() / "f.imce";
  std::vector<double> doubles;
  for (const std::uint64_t b : DoubleSpecials()) {
    doubles.push_back(std::bit_cast<double>(b));
  }
  std::vector<float> floats;
  for (const std::uint32_t b : FloatSpecials()) {
    floats.push_back(std::bit_cast<float>(b));
  }
  EXPECT_EQ((BitsOf<double, std::uint64_t>(RoundTrip(doubles, path))),
            DoubleSpecials());
  EXPECT_EQ((BitsOf<float, std::uint32_t>(RoundTrip(floats, path))),
            FloatSpecials());
  std::vector<Complex<double>> zd;
  std::vector<std::uint64_t> zd_bits;
  for (std::size_t i = 0; i + 1 < doubles.size(); ++i) {
    zd.emplace_back(doubles[i], doubles[i + 1]);
    zd_bits.push_back(DoubleSpecials()[i]);
    zd_bits.push_back(DoubleSpecials()[i + 1]);
  }
  std::vector<std::uint64_t> zd_read;
  for (const Complex<double>& z : RoundTrip(zd, path)) {
    zd_read.push_back(std::bit_cast<std::uint64_t>(z.real()));
    zd_read.push_back(std::bit_cast<std::uint64_t>(z.imag()));
  }
  EXPECT_EQ(zd_read, zd_bits);
  std::vector<Complex<float>> zf;
  std::vector<std::uint32_t> zf_bits;
  for (std::size_t i = 0; i + 1 < floats.size(); ++i) {
    zf.emplace_back(floats[i], floats[i + 1]);
    zf_bits.push_back(FloatSpecials()[i]);
    zf_bits.push_back(FloatSpecials()[i + 1]);
  }
  std::vector<std::uint32_t> zf_read;
  for (const Complex<float>& z : RoundTrip(zf, path)) {
    zf_read.push_back(std::bit_cast<std::uint32_t>(z.real()));
    zf_read.push_back(std::bit_cast<std::uint32_t>(z.imag()));
  }
  EXPECT_EQ(zf_read, zf_bits);
  const std::vector<std::uint8_t> u8 = {0, 1, 127, 128, 255};
  EXPECT_EQ(RoundTrip(u8, path), u8);
  const std::vector<std::int32_t> i32 = {
      0, -1, std::numeric_limits<std::int32_t>::min(),
      std::numeric_limits<std::int32_t>::max()};
  EXPECT_EQ(RoundTrip(i32, path), i32);
  const std::vector<std::int64_t> i64 = {
      0, -1, std::numeric_limits<std::int64_t>::min(),
      std::numeric_limits<std::int64_t>::max()};
  EXPECT_EQ(RoundTrip(i64, path), i64);
  const std::vector<std::uint64_t> u64 = {
      0, 1, std::numeric_limits<std::uint64_t>::max()};
  EXPECT_EQ(RoundTrip(u64, path), u64);
  EXPECT_EQ(RoundTrip(std::vector<double>{}, path), std::vector<double>{});
}

TEST(DataContainer, ShapesAndAttributesRoundTrip) {
  DataFile file;
  file.kind = DataFileKind::kCheckpoint;
  for (const std::uint64_t bits :
       {UINT64_C(0x7ff8000000000123), UINT64_C(0x8000000000000000)}) {
    DataAttribute real;
    real.name = bits == UINT64_C(0x8000000000000000) ? "zero" : "nan";
    real.type = AttributeType::kReal;
    real.real = std::bit_cast<double>(bits);
    file.attributes.push_back(real);
  }
  DataAttribute text;
  text.name = "Text_1.-";
  text.type = AttributeType::kText;
  text.text = std::string(65535, '~');
  file.attributes.push_back(text);
  const std::vector<std::int32_t> values(24, 7);
  const std::array<std::int64_t, 3> extents = {2, 3, 4};
  file.datasets.push_back(
      *MakeDataset("rank3", extents, std::span<const std::int32_t>(values)));
  const std::array<double, 1> scalar = {3.5};
  file.datasets.push_back(*MakeDataset("rank0", std::span<const std::int64_t>(),
                                       std::span<const double>(scalar)));
  const std::array<std::int64_t, 2> empty_extents = {0, 5};
  file.datasets.push_back(
      *MakeDataset("empty", empty_extents, std::span<const double>()));
  const std::array<std::int64_t, 8> rank8 = {1, 1, 1, 1, 1, 1, 1, 2};
  const std::array<std::uint8_t, 2> two = {9, 8};
  file.datasets.push_back(
      *MakeDataset("rank8", rank8, std::span<const std::uint8_t>(two)));
  const Result<std::vector<std::byte>> bytes = EncodeDataFile(file);
  ASSERT_TRUE(bytes.ok());
  const Result<DataFile> read = DecodeDataFile(*bytes);
  ASSERT_TRUE(read.ok()) << read.status().message();
  EXPECT_EQ(read->kind, DataFileKind::kCheckpoint);
  ASSERT_EQ(read->attributes.size(), 3U);
  EXPECT_EQ(std::bit_cast<std::uint64_t>(read->attributes[0].real),
            UINT64_C(0x7ff8000000000123));
  EXPECT_EQ(std::bit_cast<std::uint64_t>(read->attributes[1].real),
            UINT64_C(0x8000000000000000));
  EXPECT_EQ(read->attributes[2].name, "Text_1.-");
  EXPECT_EQ(read->attributes[2].text, text.text);
  ASSERT_EQ(read->datasets.size(), 4U);
  for (std::size_t i = 0; i < 4; ++i) {
    EXPECT_EQ(read->datasets[i].name, file.datasets[i].name);
    EXPECT_EQ(read->datasets[i].type, file.datasets[i].type);
    EXPECT_EQ(read->datasets[i].extents, file.datasets[i].extents);
    EXPECT_EQ(read->datasets[i].bytes, file.datasets[i].bytes);
  }
  // Re-encoding what was read gives the same bytes.
  EXPECT_EQ(*EncodeDataFile(*read), *bytes);
}

// One refusal of the decoder: a byte image with one violated condition and
// the expected code and message.
struct DecodeCase {
  std::string label;
  std::vector<std::byte> image;
  ErrorCode code;
  std::string message;
};

// A valid file with one integer attribute "a" = 1 and one uint8 dataset
// "d" of extents [2]; `edit` changes the builder before Finish().
std::vector<std::byte> Image(void (*edit)(ImageBuilder&) = nullptr,
                             std::uint32_t kind = 4,
                             std::uint32_t attributes = 1,
                             std::uint32_t datasets = 1) {
  ImageBuilder b;
  b.Header(kind, attributes, datasets);
  b.Name("a").U32(1).I64(1);
  b.Name("d").U32(1).U32(1).U64(2).U64(2).U8(5).U8(6);
  if (edit != nullptr) {
    edit(b);
  }
  return b.Finish();
}

// Builds a header and the given body, sets the length and the trailer.
std::vector<std::byte> Body(std::uint32_t attributes, std::uint32_t datasets,
                            void (*body)(ImageBuilder&)) {
  ImageBuilder b;
  b.Header(4, attributes, datasets);
  body(b);
  return b.Finish();
}

std::vector<std::byte> WithByte(std::size_t at, std::uint8_t value) {
  std::vector<std::byte> bytes = Image();
  bytes[at] = static_cast<std::byte>(value);
  return bytes;
}

// Re-seals an edited image: recomputes the trailer.
std::vector<std::byte> Reseal(const std::vector<std::byte>& bytes) {
  ImageBuilder b;
  b.Bytes(std::span<const std::byte>(bytes).first(bytes.size() - 32));
  return b.Finish(true);
}

// The valid image with `width` bytes at `at` set to `value`, re-sealed.
std::vector<std::byte> WithField(std::size_t at, std::size_t width,
                                 std::uint64_t value) {
  std::vector<std::byte> bytes = Image();
  for (std::size_t i = 0; i < width; ++i) {
    bytes[at + i] = static_cast<std::byte>((value >> (8 * i)) & 0xFFU);
  }
  return Reseal(bytes);
}

// The refusals of the decoder, in the order of the table of container.h.
std::vector<DecodeCase> DecodeCases1() {
  using enum ErrorCode;
  const std::vector<std::byte> good = Image();
  std::vector<DecodeCase> cases;
  cases.push_back({"empty", {}, kEndOfFile, "data file: truncated header"});
  cases.push_back({"7 bytes",
                   std::vector<std::byte>(good.begin(), good.begin() + 7),
                   kEndOfFile, "data file: truncated header"});
  cases.push_back(
      {"magic byte 0", WithByte(0, 0x88), kEncoding, "data file: bad magic"});
  cases.push_back(
      {"magic byte 7", WithByte(7, 0x1B), kEncoding, "data file: bad magic"});
  cases.push_back({"71 bytes",
                   std::vector<std::byte>(good.begin(), good.begin() + 71),
                   kEndOfFile, "data file: truncated header"});
  cases.push_back({"version 2", WithField(8, 4, 2), kVersion,
                   "data file: unsupported version"});
  cases.push_back({"version 0", WithField(8, 4, 0), kVersion,
                   "data file: unsupported version"});
  cases.push_back({"big-endian mark", WithField(12, 4, 0x04030201U), kEncoding,
                   "data file: foreign byte order"});
  cases.push_back({"other mark", WithField(12, 4, 0x01020305U), kEncoding,
                   "data file: bad byte-order mark"});
  cases.push_back({"length 71", WithField(32, 8, 71), kEncoding,
                   "data file: length below minimum"});
  return cases;
}

std::vector<DecodeCase> DecodeCases2() {
  using enum ErrorCode;
  const std::vector<std::byte> good = Image();
  std::vector<DecodeCase> cases;
  cases.push_back({"length + 1", WithField(32, 8, good.size() + 1), kEndOfFile,
                   "data file: truncated"});
  cases.push_back({"length - 1", WithField(32, 8, good.size() - 1), kEncoding,
                   "data file: trailing bytes"});
  {
    std::vector<std::byte> cut(good.begin(), good.end() - 1);
    cases.push_back({"last byte cut", cut, kEndOfFile, "data file: truncated"});
    std::vector<std::byte> longer = good;
    longer.push_back(std::byte{0});
    {
      // The last byte of the trailer with its lowest bit flipped.
      std::vector<std::byte> trailer = Image();
      trailer.back() ^= std::byte{1};
      cases.push_back(
          {"trailer byte", trailer, kEncoding, "data file: checksum mismatch"});
    }
    cases.push_back(
        {"one byte appended", longer, kEncoding, "data file: trailing bytes"});
  }
  cases.push_back({"payload byte", WithByte(good.size() - 33, 7), kEncoding,
                   "data file: checksum mismatch"});
  cases.push_back(
      {"kind 0", WithField(16, 4, 0), kEncoding, "data file: unknown kind"});
  cases.push_back(
      {"kind 5", WithField(16, 4, 5), kEncoding, "data file: unknown kind"});
  cases.push_back({"reserved", WithField(20, 4, 1), kEncoding,
                   "data file: reserved field not zero"});
  cases.push_back({"65536 attributes", WithField(24, 4, 65536), kEncoding,
                   "data file: too many sections"});
  cases.push_back({"65536 datasets", WithField(28, 4, 65536), kEncoding,
                   "data file: too many sections"});
  cases.push_back({"2 attributes stated", WithField(24, 4, 2), kEncoding,
                   "data file: invalid name"});
  return cases;
}

std::vector<DecodeCase> DecodeCases3() {
  using enum ErrorCode;
  std::vector<DecodeCase> cases;
  cases.push_back({"2 datasets stated", WithField(28, 4, 2), kEncoding,
                   "data file: section extends past the body"});
  cases.push_back({"0 datasets stated", WithField(28, 4, 0), kEncoding,
                   "data file: unused bytes in the body"});
  cases.push_back({"name length past body", WithField(40, 4, 1000), kEncoding,
                   "data file: section extends past the body"});
  cases.push_back(
      {"empty name",
       Body(1, 0, [](ImageBuilder& b) { b.Name("").U32(1).I64(1); }), kEncoding,
       "data file: invalid name"});
  cases.push_back(
      {"name with space",
       Body(1, 0, [](ImageBuilder& b) { b.Name("a b").U32(1).I64(1); }),
       kEncoding, "data file: invalid name"});
  cases.push_back({"256-byte name",
                   Body(1, 0,
                        [](ImageBuilder& b) {
                          b.Name(std::string(256, 'a')).U32(1).I64(1);
                        }),
                   kEncoding, "data file: invalid name"});
  cases.push_back(
      {"attribute type 4",
       Body(1, 0, [](ImageBuilder& b) { b.Name("a").U32(4).I64(1); }),
       kEncoding, "data file: unknown attribute type"});
  cases.push_back(
      {"attribute type 0",
       Body(1, 0, [](ImageBuilder& b) { b.Name("a").U32(0).I64(1); }),
       kEncoding, "data file: unknown attribute type"});
  cases.push_back(
      {"integer cut",
       Body(1, 0, [](ImageBuilder& b) { b.Name("a").U32(1).U32(1); }),
       kEncoding, "data file: section extends past the body"});
  cases.push_back(
      {"text with newline",
       Body(1, 0, [](ImageBuilder& b) { b.Name("a").U32(3).Name("x\n"); }),
       kEncoding, "data file: invalid text"});
  return cases;
}

std::vector<DecodeCase> DecodeCases4() {
  using enum ErrorCode;
  std::vector<DecodeCase> cases;
  cases.push_back(
      {"text with byte 0x7f",
       Body(1, 0, [](ImageBuilder& b) { b.Name("a").U32(3).Name("\x7f"); }),
       kEncoding, "data file: invalid text"});
  cases.push_back({"text length 65536",
                   Body(1, 0,
                        [](ImageBuilder& b) {
                          b.Name("a").U32(3).U32(65536).Text(
                              std::string(65536, 'x'));
                        }),
                   kEncoding, "data file: invalid text"});
  cases.push_back(
      {"text past body",
       Body(1, 0,
            [](ImageBuilder& b) { b.Name("a").U32(3).U32(5).Text("abc"); }),
       kEncoding, "data file: section extends past the body"});
  cases.push_back({"duplicate attribute",
                   Body(2, 0,
                        [](ImageBuilder& b) {
                          b.Name("a").U32(1).I64(1).Name("a").U32(2).U64(0);
                        }),
                   kEncoding, "data file: duplicate attribute name"});
  cases.push_back(
      {"element type 0",
       Body(0, 1,
            [](ImageBuilder& b) { b.Name("d").U32(0).U32(0).U64(1).U8(0); }),
       kEncoding, "data file: unknown element type"});
  cases.push_back(
      {"element type 257",
       Body(0, 1,
            [](ImageBuilder& b) { b.Name("d").U32(257).U32(0).U64(1).U8(0); }),
       kEncoding, "data file: unknown element type"});
  cases.push_back(
      {"element type 9",
       Body(0, 1,
            [](ImageBuilder& b) { b.Name("d").U32(9).U32(0).U64(1).U8(0); }),
       kEncoding, "data file: unknown element type"});
  cases.push_back({"rank 9",
                   Body(0, 1,
                        [](ImageBuilder& b) {
                          b.Name("d").U32(1).U32(9);
                          for (int i = 0; i < 9; ++i) {
                            b.U64(1);
                          }
                          b.U64(1).U8(0);
                        }),
                   kEncoding, "data file: rank above 8"});
  cases.push_back(
      {"extent 2^62 + 1",
       Body(0, 1,
            [](ImageBuilder& b) {
              b.Name("d").U32(1).U32(1).U64((UINT64_C(1) << 62U) + 1).U64(0);
            }),
       kEncoding, "data file: extent out of range"});
  cases.push_back({"extent 2^64 - 1",
                   Body(0, 1,
                        [](ImageBuilder& b) {
                          b.Name("d").U32(1).U32(1).U64(~UINT64_C(0)).U64(0);
                        }),
                   kEncoding, "data file: extent out of range"});
  cases.push_back(
      {"count 2^62 * 2",
       Body(0, 1,
            [](ImageBuilder& b) {
              b.Name("d").U32(1).U32(2).U64(UINT64_C(1) << 62U).U64(2).U64(0);
            }),
       kEncoding, "data file: element count overflows"});
  return cases;
}

std::vector<DecodeCase> DecodeCases5() {
  using enum ErrorCode;
  std::vector<DecodeCase> cases;
  cases.push_back(
      {"bytes 2^60 * 8",
       Body(0, 1,
            [](ImageBuilder& b) {
              b.Name("d").U32(6).U32(1).U64(UINT64_C(1) << 60U).U64(0);
            }),
       kEncoding, "data file: element count overflows"});
  cases.push_back(
      {"payload length 3 for 2",
       Body(0, 1,
            [](ImageBuilder& b) {
              b.Name("d").U32(1).U32(1).U64(2).U64(3).U8(1).U8(2).U8(3);
            }),
       kEncoding, "data file: payload length mismatch"});
  cases.push_back({"payload past body",
                   Body(0, 1,
                        [](ImageBuilder& b) {
                          b.Name("d").U32(1).U32(1).U64(4).U64(4).U8(1).U8(2);
                        }),
                   kEncoding, "data file: section extends past the body"});
  cases.push_back(
      {"extent past body",
       Body(0, 1, [](ImageBuilder& b) { b.Name("d").U32(1).U32(2).U64(1); }),
       kEncoding, "data file: section extends past the body"});
  cases.push_back({"duplicate dataset",
                   Body(0, 2,
                        [](ImageBuilder& b) {
                          b.Name("d").U32(1).U32(0).U64(1).U8(0);
                          b.Name("d").U32(1).U32(0).U64(1).U8(0);
                        }),
                   kEncoding, "data file: duplicate dataset name"});
  cases.push_back({"unused body byte",
                   Body(0, 0, [](ImageBuilder& b) { b.U8(0); }), kEncoding,
                   "data file: unused bytes in the body"});
  return cases;
}

TEST(DataContainer, DecoderRefusesEachDefectByName) {
  ASSERT_TRUE(DecodeDataFile(Image()).ok());
  std::vector<DecodeCase> cases;
  for (auto* make : {&DecodeCases1, &DecodeCases2, &DecodeCases3, &DecodeCases4,
                     &DecodeCases5}) {
    for (DecodeCase& c : make()) {
      cases.push_back(std::move(c));
    }
  }
  for (const DecodeCase& c : cases) {
    const Result<DataFile> file = DecodeDataFile(c.image);
    ASSERT_FALSE(file.ok()) << c.label;
    EXPECT_EQ(file.status().code(), c.code) << c.label;
    EXPECT_EQ(file.status().message(), c.message) << c.label;
  }
}

// Changing any one byte of a file, header and trailer included, is
// detected: every bit of every byte is flipped in turn.
TEST(DataContainer, EveryCorruptedByteIsDetected) {
  const std::vector<std::byte> image = FromHex(kHandImage);
  for (std::size_t at = 0; at < image.size(); ++at) {
    for (unsigned bit = 0; bit < 8; ++bit) {
      std::vector<std::byte> bytes = image;
      bytes[at] ^= static_cast<std::byte>(1U << bit);
      EXPECT_FALSE(DecodeDataFile(bytes).ok()) << at << ":" << bit;
    }
  }
}

struct EncodeCase {
  std::string label;
  DataFile file;
  ErrorCode code;
  std::string message;
};

// Replaces the attributes of `f` by 65536 valid ones with distinct names.
void ManyAttributes(DataFile& f) {
  f.attributes.clear();
  for (int i = 0; i < 65536; ++i) {
    DataAttribute a;
    a.name = "a" + std::to_string(i);
    f.attributes.push_back(a);
  }
}

// Replaces the datasets of `f` by 65536 valid empty ones with distinct names.
void ManyDatasets(DataFile& f) {
  const std::array<std::int64_t, 1> zero = {0};
  f.datasets.clear();
  for (int i = 0; i < 65536; ++i) {
    f.datasets.push_back(
        *MakeDataset("d" + std::to_string(i), zero, std::span<const double>()));
  }
}

std::vector<EncodeCase> EncodeCases() {
  using enum ErrorCode;
  std::vector<EncodeCase> cases;
  const DataFile good = HandFile();
  const auto edited = [&good](auto edit) {
    DataFile file = good;
    edit(file);
    return file;
  };
  cases.push_back({"kind 0", edited([](DataFile& f) {
                     f.kind = data_test::Unnamed<DataFileKind>(0);
                   }),
                   kInvalidArgument, "data file: unknown kind"});
  cases.push_back({"kind 5", edited([](DataFile& f) {
                     f.kind = data_test::Unnamed<DataFileKind>(5);
                   }),
                   kInvalidArgument, "data file: unknown kind"});
  // 65536 valid sections with distinct names: only their count is wrong.
  cases.push_back({"65536 attributes", edited(ManyAttributes), kOverflow,
                   "data file: too many sections"});
  cases.push_back({"65536 datasets", edited(ManyDatasets), kOverflow,
                   "data file: too many sections"});
  cases.push_back({"attribute name",
                   edited([](DataFile& f) { f.attributes[0].name = "a/b"; }),
                   kInvalidArgument, "data file: invalid name"});
  cases.push_back({"attribute type", edited([](DataFile& f) {
                     f.attributes[0].type =
                         data_test::Unnamed<AttributeType>(4);
                   }),
                   kInvalidArgument, "data file: unknown attribute type"});
  cases.push_back({"text byte",
                   edited([](DataFile& f) { f.attributes[1].text = "a\tb"; }),
                   kInvalidArgument, "data file: invalid text"});
  cases.push_back({"text length", edited([](DataFile& f) {
                     f.attributes[1].text = std::string(65536, 'x');
                   }),
                   kInvalidArgument, "data file: invalid text"});
  cases.push_back({"duplicate attribute",
                   edited([](DataFile& f) { f.attributes[1].name = "n"; }),
                   kInvalidArgument, "data file: duplicate attribute name"});
  cases.push_back({"dataset name",
                   edited([](DataFile& f) { f.datasets[0].name.clear(); }),
                   kInvalidArgument, "data file: invalid name"});
  cases.push_back({"element type", edited([](DataFile& f) {
                     f.datasets[0].type = data_test::Unnamed<ElementType>(9);
                   }),
                   kInvalidArgument, "data file: unknown element type"});
  cases.push_back({"rank 9", edited([](DataFile& f) {
                     // Still 2 elements, as the payload holds.
                     f.datasets[0].extents.assign(9, 1);
                     f.datasets[0].extents[0] = 2;
                   }),
                   kShape, "data file: rank above 8"});
  cases.push_back({"negative extent",
                   edited([](DataFile& f) { f.datasets[0].extents = {-1}; }),
                   kShape, "data file: extent out of range"});
  cases.push_back({"count overflow", edited([](DataFile& f) {
                     f.datasets[0].extents = {INT64_C(1) << 62, 2};
                   }),
                   kOverflow, "data file: element count overflows"});
  cases.push_back({"payload length",
                   edited([](DataFile& f) { f.datasets[0].bytes.pop_back(); }),
                   kShape, "data file: payload length mismatch"});
  cases.push_back({"duplicate dataset", edited([](DataFile& f) {
                     f.datasets.push_back(f.datasets[0]);
                   }),
                   kInvalidArgument, "data file: duplicate dataset name"});
  return cases;
}

TEST(DataContainer, EncoderAndWriterRefuseEachDefectByName) {
  const TemporaryDirectory directory;
  const std::filesystem::path path = directory.path() / "out.imce";
  ASSERT_TRUE(WriteDataFile(path, HandFile()).ok());
  const std::vector<std::byte> before = data_test::ReadRaw(path);
  for (const EncodeCase& c : EncodeCases()) {
    const Result<std::vector<std::byte>> bytes = EncodeDataFile(c.file);
    ASSERT_FALSE(bytes.ok()) << c.label;
    EXPECT_EQ(bytes.status().code(), c.code) << c.label;
    EXPECT_EQ(bytes.status().message(), c.message) << c.label;
    const Status written = WriteDataFile(path, c.file);
    EXPECT_EQ(written.code(), c.code) << c.label;
    // The earlier file is unchanged and no other file appeared.
    EXPECT_EQ(data_test::ReadRaw(path), before) << c.label;
    EXPECT_EQ(directory.Names(), std::vector<std::string>{"out.imce"})
        << c.label;
  }
}

TEST(DataContainer, DatasetBuildersRefuseEachDefectByName) {
  using enum ErrorCode;
  const std::array<double, 2> two = {1.0, 2.0};
  const auto make = [&two](std::string_view name,
                           std::vector<std::int64_t> extents) {
    return MakeDataset(name, extents, std::span<const double>(two));
  };
  const auto expect = [](const Result<Dataset>& r, ErrorCode code,
                         std::string_view message) {
    ASSERT_FALSE(r.ok()) << message;
    EXPECT_EQ(r.status().code(), code);
    EXPECT_EQ(r.status().message(), message);
  };
  expect(make("", {2}), kInvalidArgument, "data file: invalid name");
  expect(make("a,b", {2}), kInvalidArgument, "data file: invalid name");
  expect(make(std::string(256, 'n'), {2}), kInvalidArgument,
         "data file: invalid name");
  EXPECT_TRUE(make(std::string(255, 'n'), {2}).ok());
  expect(make("a", {2, 1, 1, 1, 1, 1, 1, 1, 1}), kShape,
         "data file: rank above 8");
  EXPECT_TRUE(make("a", {2, 1, 1, 1, 1, 1, 1, 1}).ok());
  expect(make("a", {-1}), kShape, "data file: extent out of range");
  expect(make("a", {(INT64_C(1) << 62) + 1}), kShape,
         "data file: extent out of range");
  expect(make("a", {INT64_C(1) << 31, INT64_C(1) << 31, 2}), kOverflow,
         "data file: element count overflows");
  expect(make("a", {INT64_C(1) << 60}), kOverflow,
         "data file: element count overflows");
  expect(make("a", {3}), kShape, "data file: values do not match the extents");
  expect(make("a", {1, 1}), kShape,
         "data file: values do not match the extents");
  // Reading values: each case edits one field of a valid dataset, and the
  // output is unchanged on a refusal.
  const Dataset good = *make("a", {2});
  struct ValuesCase {
    std::string label;
    Dataset dataset;
    ErrorCode code;
    std::string message;
  };
  const auto edited = [&good](auto edit) {
    Dataset d = good;
    edit(d);
    return d;
  };
  const std::vector<ValuesCase> cases = {
      {"short payload", edited([](Dataset& d) { d.bytes.pop_back(); }), kShape,
       "data file: payload length mismatch"},
      {"extent -2", edited([](Dataset& d) { d.extents[0] = -2; }), kShape,
       "data file: extent out of range"},
      {"extent 2^62 + 1",
       edited([](Dataset& d) { d.extents = {(INT64_C(1) << 62) + 1}; }), kShape,
       "data file: extent out of range"},
      {"rank 9", edited([](Dataset& d) {
         d.extents.assign(9, 1);
         d.extents[0] = 2;
       }),
       kShape, "data file: rank above 8"},
      {"count overflows", edited([](Dataset& d) {
         d.extents = {INT64_C(1) << 31, INT64_C(1) << 31, 2};
       }),
       kShape, "data file: element count overflows"},
      {"bytes overflow",
       edited([](Dataset& d) { d.extents = {INT64_C(1) << 60}; }), kShape,
       "data file: element count overflows"},
  };
  for (const ValuesCase& c : cases) {
    std::vector<double> doubles = {9.0};
    const Status read = DatasetValues(c.dataset, doubles);
    EXPECT_EQ(read.code(), c.code) << c.label;
    EXPECT_EQ(read.message(), c.message) << c.label;
    EXPECT_EQ(doubles, std::vector<double>{9.0}) << c.label;
  }
  std::vector<float> floats = {9.0F};
  const Status read = DatasetValues(good, floats);
  EXPECT_EQ(read.code(), kInvalidArgument);
  EXPECT_EQ(read.message(), "data file: element type differs");
  EXPECT_EQ(floats, std::vector<float>{9.0F});
}

// A zero extent makes a dataset empty wherever it stands, even after
// extents whose product exceeds 2^62.
TEST(DataContainer, AZeroExtentAnywhereGivesAnEmptyDataset) {
  const std::int64_t big = (INT64_C(1) << 31) + 1;
  const std::int64_t half = INT64_C(1) << 31;
  for (const std::vector<std::int64_t>& extents :
       {std::vector<std::int64_t>{big, half, 0},
        std::vector<std::int64_t>{big, 0, half},
        std::vector<std::int64_t>{0, big, half}}) {
    const Result<Dataset> made =
        MakeDataset("z", extents, std::span<const double>());
    ASSERT_TRUE(made.ok()) << made.status().message();
    EXPECT_TRUE(made->bytes.empty());
    std::vector<double> values = {1.0};
    ASSERT_TRUE(DatasetValues(*made, values).ok());
    EXPECT_TRUE(values.empty());
    DataFile file;
    file.datasets.push_back(*made);
    const Result<std::vector<std::byte>> encoded = EncodeDataFile(file);
    ASSERT_TRUE(encoded.ok()) << encoded.status().message();
    // The image built by hand decodes to the same extents.
    ImageBuilder b;
    b.Header(4, 0, 1).Name("z").U32(6).U32(3);
    for (const std::int64_t e : extents) {
      b.U64(static_cast<std::uint64_t>(e));
    }
    b.U64(0);
    const std::vector<std::byte> image = b.Finish();
    EXPECT_EQ(*encoded, image);
    const Result<DataFile> decoded = DecodeDataFile(image);
    ASSERT_TRUE(decoded.ok()) << decoded.status().message();
    ASSERT_EQ(decoded->datasets.size(), 1U);
    EXPECT_EQ(decoded->datasets[0].extents, extents);
    EXPECT_TRUE(decoded->datasets[0].bytes.empty());
  }
  // Without the zero the same extents overflow in MakeDataset() (the
  // other checks have their own overflow cases).
  const std::array<std::int64_t, 2> two = {big, half};
  EXPECT_EQ(MakeDataset("z", two, std::span<const double>()).status().message(),
            "data file: element count overflows");
}

TEST(DataContainer, AtomicWriteReplacesWholeFilesOnly) {
  const TemporaryDirectory directory;
  const std::filesystem::path path = directory.path() / "a.bin";
  const std::vector<std::byte> first = FromHex("0102");
  const std::vector<std::byte> second = FromHex("030405");
  ASSERT_TRUE(WriteFileAtomically(path, first).ok());
  EXPECT_EQ(data_test::ReadRaw(path), first);
  ASSERT_TRUE(WriteFileAtomically(path, second).ok());
  EXPECT_EQ(data_test::ReadRaw(path), second);
  EXPECT_EQ(directory.Names(), std::vector<std::string>{"a.bin"});
  // A failed write (the file-size limit stops it after 4 bytes) leaves
  // the earlier contents and no temporary file.
  {
    const std::vector<std::byte> large(64, std::byte{7});
    const data_test::FileSizeLimit limit(4);
    ASSERT_TRUE(limit.ok());
    const Status failed = WriteFileAtomically(path, large);
    EXPECT_EQ(failed.code(), ErrorCode::kIo);
    EXPECT_EQ(failed.provider(), "system");
    EXPECT_EQ(failed.native_code(), EFBIG);
  }
  EXPECT_EQ(data_test::ReadRaw(path), second);
  EXPECT_EQ(directory.Names(), std::vector<std::string>{"a.bin"});
  // A missing directory: nothing is created.
  const Status missing =
      WriteFileAtomically(directory.path() / "no" / "a.bin", first);
  EXPECT_EQ(missing.code(), ErrorCode::kIo);
  EXPECT_EQ(missing.native_code(), ENOENT);
  // A directory at the path: it stays, and no temporary file is left.
  std::filesystem::create_directory(directory.path() / "d");
  const Status over_directory =
      WriteFileAtomically(directory.path() / "d", first);
  EXPECT_EQ(over_directory.code(), ErrorCode::kIo);
  EXPECT_TRUE(std::filesystem::is_directory(directory.path() / "d"));
  EXPECT_EQ(directory.Names(), (std::vector<std::string>{"a.bin", "d"}));
  // Invalid paths.
  EXPECT_EQ(WriteFileAtomically("", first).code(), ErrorCode::kInvalidArgument);
  EXPECT_EQ(WriteFileAtomically(directory.path() / "", first).code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(WriteFileAtomically(
                directory.path().native() + std::string("/a\0b", 4), first)
                .code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(directory.Names(), (std::vector<std::string>{"a.bin", "d"}));
  EXPECT_EQ(data_test::ReadRaw(path), second);
}

TEST(DataContainer, AtomicWriteReplacesALinkNotItsTarget) {
  const TemporaryDirectory directory;
  const std::filesystem::path target = directory.path() / "target";
  const std::filesystem::path link = directory.path() / "link";
  ASSERT_TRUE(WriteFileAtomically(target, FromHex("01")).ok());
  std::filesystem::create_symlink(target, link);
  ASSERT_TRUE(WriteFileAtomically(link, FromHex("02")).ok());
  EXPECT_FALSE(std::filesystem::is_symlink(link));
  EXPECT_EQ(data_test::ReadRaw(link), FromHex("02"));
  EXPECT_EQ(data_test::ReadRaw(target), FromHex("01"));
}

TEST(DataContainer, AtomicWriteUsesTheUmask) {
  const TemporaryDirectory directory;
  const mode_t previous = ::umask(022);
  const Status written =
      WriteFileAtomically(directory.path() / "m", FromHex("01"));
  static_cast<void>(::umask(previous));
  ASSERT_TRUE(written.ok());
  struct stat status{};
  ASSERT_EQ(::stat((directory.path() / "m").c_str(), &status), 0);
  EXPECT_EQ(status.st_mode & 0777U, 0644U);
}

TEST(DataContainer, ReadingIsBoundedAndReportsMissingFiles) {
  const TemporaryDirectory directory;
  const std::filesystem::path path = directory.path() / "f.imce";
  ASSERT_TRUE(WriteDataFile(path, HandFile()).ok());
  EXPECT_TRUE(ReadDataFile(path, 149).ok());
  const Result<DataFile> small = ReadDataFile(path, 148);
  EXPECT_EQ(small.status().code(), ErrorCode::kOverflow);
  const Result<DataFile> missing = ReadDataFile(directory.path() / "x", 1000);
  EXPECT_EQ(missing.status().code(), ErrorCode::kIo);
}

}  // namespace
}  // namespace imce
