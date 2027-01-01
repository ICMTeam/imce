// SPDX-License-Identifier: Apache-2.0
// Tests of hdf5_files.h. Without the provider (selected by the build
// option) every function but Hdf5DataFilesAvailable() is kUnavailable. With it:
// parity with the IMCE container (a DataFile of every element type, rank and
// attribute type written as HDF5 and read back encodes to the same IMCE bytes
// as the original), layout 1 read back through the HDF5 C library itself (not
// the decoder under test), and each refusal of the decoder on a file built with
// the HDF5 C library.
#include "imce/foundation/io/data/hdf5_files.h"

#include <gtest/gtest.h>

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "data_test_support.h"
#include "imce/foundation/array/scalars/complex.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/data/container.h"

#ifdef IMCE_WITH_HDF5
#include <hdf5.h>

#include <functional>
#include <tuple>
#include <utility>
#endif

namespace imce {
namespace {

using data_test::TemporaryDirectory;

// A DataFile of kind kCollection with an integer, two reals (a NaN with a
// payload and -0.0), an empty and a non-empty text, and one dataset of each
// element type at ranks 0 to 3, a zero extent included.
DataFile Sample() {
  DataFile file;
  file.kind = DataFileKind::kCollection;
  DataAttribute n;
  n.name = "n";
  n.type = AttributeType::kInteger;
  n.integer = std::numeric_limits<std::int64_t>::min();
  file.attributes.push_back(n);
  for (const std::uint64_t bits :
       {UINT64_C(0x7ff8000000000123), UINT64_C(0x8000000000000000)}) {
    DataAttribute real;
    real.name = bits == UINT64_C(0x8000000000000000) ? "zero" : "nan";
    real.type = AttributeType::kReal;
    real.real = std::bit_cast<double>(bits);
    file.attributes.push_back(real);
  }
  DataAttribute empty;
  empty.name = "empty";
  empty.type = AttributeType::kText;
  file.attributes.push_back(empty);
  DataAttribute text;
  text.name = "Text_1.-";
  text.type = AttributeType::kText;
  text.text = " printable ~";
  file.attributes.push_back(text);

  const std::array<std::uint8_t, 3> u8 = {0, 128, 255};
  const std::array<std::int64_t, 1> e3 = {3};
  file.datasets.push_back(
      *MakeDataset("u8", e3, std::span<const std::uint8_t>(u8)));
  const std::array<std::int32_t, 6> i32 = {
      0,
      -1,
      std::numeric_limits<std::int32_t>::min(),
      std::numeric_limits<std::int32_t>::max(),
      5,
      6};
  const std::array<std::int64_t, 2> e23 = {2, 3};
  file.datasets.push_back(
      *MakeDataset("i32", e23, std::span<const std::int32_t>(i32)));
  const std::array<std::int64_t, 1> i64 = {
      std::numeric_limits<std::int64_t>::min()};
  const std::array<std::int64_t, 0> scalar = {};
  file.datasets.push_back(
      *MakeDataset("i64", scalar, std::span<const std::int64_t>(i64)));
  const std::array<std::uint64_t, 2> u64 = {
      1, std::numeric_limits<std::uint64_t>::max()};
  const std::array<std::int64_t, 3> e121 = {1, 2, 1};
  file.datasets.push_back(
      *MakeDataset("u64", e121, std::span<const std::uint64_t>(u64)));
  const std::array<float, 4> f32 = {std::bit_cast<float>(UINT32_C(0x7fc00001)),
                                    -0.0F, 1.5F,
                                    std::bit_cast<float>(UINT32_C(0x00000001))};
  const std::array<std::int64_t, 2> e22 = {2, 2};
  file.datasets.push_back(
      *MakeDataset("f32", e22, std::span<const float>(f32)));
  const std::array<double, 0> none = {};
  const std::array<std::int64_t, 2> e30 = {3, 0};
  file.datasets.push_back(
      *MakeDataset("empty", e30, std::span<const double>(none)));
  const std::array<double, 2> f64 = {
      std::bit_cast<double>(UINT64_C(0xfff0000000000000)), 0.1};
  const std::array<std::int64_t, 1> e2 = {2};
  file.datasets.push_back(
      *MakeDataset("f64", e2, std::span<const double>(f64)));
  const std::array<Complex<float>, 2> c64 = {Complex<float>(1.0F, -2.0F),
                                             Complex<float>(-0.0F, 3.0F)};
  file.datasets.push_back(
      *MakeDataset("c64", e2, std::span<const Complex<float>>(c64)));
  const std::array<Complex<double>, 3> c128 = {Complex<double>(1.0, 2.0),
                                               Complex<double>(3.0, 4.0),
                                               Complex<double>(-5.0, 0.25)};
  file.datasets.push_back(
      *MakeDataset("c128", e3, std::span<const Complex<double>>(c128)));
  return file;
}

#ifndef IMCE_WITH_HDF5
// Selected by the build option, not by the function under test.
TEST(Hdf5DataFiles, WithoutTheProviderEveryFunctionIsUnavailable) {
  EXPECT_FALSE(Hdf5DataFilesAvailable());
  const std::string_view message =
      "data file: HDF5 is not built in (IMCE_WITH_HDF5)";
  const DataFile file = Sample();
  const TemporaryDirectory directory;
  const std::filesystem::path path = directory.path() / "f.h5";
  const Result<std::vector<std::byte>> encoded = EncodeHdf5DataFile(file);
  ASSERT_FALSE(encoded.ok());
  EXPECT_EQ(encoded.status().code(), ErrorCode::kUnavailable);
  EXPECT_EQ(encoded.status().message(), message);
  const std::array<std::byte, 1> bytes = {std::byte{0}};
  const Result<DataFile> decoded = DecodeHdf5DataFile(bytes);
  ASSERT_FALSE(decoded.ok());
  EXPECT_EQ(decoded.status().code(), ErrorCode::kUnavailable);
  EXPECT_EQ(decoded.status().message(), message);
  const Status written = WriteHdf5DataFile(path, file);
  EXPECT_EQ(written.code(), ErrorCode::kUnavailable);
  EXPECT_EQ(written.message(), message);
  EXPECT_FALSE(std::filesystem::exists(path));
  const Result<DataFile> read = ReadHdf5DataFile(path, 1024);
  ASSERT_FALSE(read.ok());
  EXPECT_EQ(read.status().code(), ErrorCode::kUnavailable);
  EXPECT_EQ(read.status().message(), message);
}
#else

TEST(Hdf5DataFiles, WithTheProviderItIsAvailable) {
  EXPECT_TRUE(Hdf5DataFilesAvailable());
}

// The IMCE container bytes of `file`, the parity oracle.
std::vector<std::byte> ImceBytes(const DataFile& file) {
  Result<std::vector<std::byte>> bytes = EncodeDataFile(file);
  EXPECT_TRUE(bytes.ok()) << bytes.status().message();
  return bytes.ok() ? *bytes : std::vector<std::byte>{};
}

// --- Files built with the HDF5 C library, independent of the provider. ---

// An HDF5 identifier closed at scope exit.
struct Id {
  hid_t id;
  herr_t (*close)(hid_t);
  Id(hid_t i, herr_t (*c)(hid_t)) : id(i), close(c) {}
  Id(const Id&) = delete;
  Id& operator=(const Id&) = delete;
  Id(Id&&) = delete;
  Id& operator=(Id&&) = delete;
  ~Id() {
    if (id >= 0) {
      (void)close(id);
    }
  }
};

// The image of an in-memory HDF5 file whose root group `build` fills; the
// root tracks and indexes creation order unless `tracked` is false.
// With `dense` the root keeps its attributes in dense storage, which holds
// attributes above 64 KiB.
std::vector<std::byte> Build(const std::function<void(hid_t)>& build,
                             bool tracked = true, bool dense = false) {
  const Id fapl(H5Pcreate(H5P_FILE_ACCESS), H5Pclose);
  const Id fcpl(H5Pcreate(H5P_FILE_CREATE), H5Pclose);
  EXPECT_GE(H5Pset_fapl_core(fapl.id, 4096, false), 0);
  if (dense) {
    EXPECT_GE(H5Pset_attr_phase_change(fcpl.id, 0, 0), 0);
  }
  if (tracked) {
    constexpr unsigned kOrder = H5P_CRT_ORDER_TRACKED | H5P_CRT_ORDER_INDEXED;
    EXPECT_GE(H5Pset_link_creation_order(fcpl.id, kOrder), 0);
    EXPECT_GE(H5Pset_attr_creation_order(fcpl.id, kOrder), 0);
  }
  std::vector<std::byte> image;
  const Id h5(H5Fcreate("test-image.h5", H5F_ACC_TRUNC, fcpl.id, fapl.id),
              H5Fclose);
  EXPECT_GE(h5.id, 0);
  {
    const Id root(H5Gopen2(h5.id, "/", H5P_DEFAULT), H5Gclose);
    build(root.id);
  }
  EXPECT_GE(H5Fflush(h5.id, H5F_SCOPE_GLOBAL), 0);
  const ssize_t size = H5Fget_file_image(h5.id, nullptr, 0);
  EXPECT_GT(size, 0);
  image.resize(static_cast<std::size_t>(size));
  EXPECT_EQ(H5Fget_file_image(h5.id, image.data(), image.size()), size);
  return image;
}

void ScalarAttribute(hid_t object, const char* name, hid_t type,
                     const void* value) {
  const Id space(H5Screate(H5S_SCALAR), H5Sclose);
  const Id a(H5Acreate2(object, name, type, space.id, H5P_DEFAULT, H5P_DEFAULT),
             H5Aclose);
  ASSERT_GE(a.id, 0) << name;
  ASSERT_GE(H5Awrite(a.id, type, value), 0);
}

void Int64Attribute(hid_t object, const char* name, std::int64_t value) {
  ScalarAttribute(object, name, H5T_STD_I64LE, &value);
}

// A null-padded ASCII text attribute of `text.size()` bytes.
void TextAttribute(hid_t object, const char* name, const std::string& text) {
  const Id type(H5Tcopy(H5T_C_S1), H5Tclose);
  ASSERT_GE(H5Tset_size(type.id, text.size()), 0);
  ASSERT_GE(H5Tset_strpad(type.id, H5T_STR_NULLPAD), 0);
  ScalarAttribute(object, name, type.id, text.data());
}

// A uint8 dataset `name` with the file dims `dims` whose storage is never
// allocated (late allocation, nothing written), with imce:type 1 or
// `code`.
void UnwrittenDataset(hid_t root, const char* name,
                      const std::vector<hsize_t>& dims,
                      hid_t type = H5T_STD_U8LE, std::int64_t code = 1) {
  const Id dcpl(H5Pcreate(H5P_DATASET_CREATE), H5Pclose);
  ASSERT_GE(H5Pset_alloc_time(dcpl.id, H5D_ALLOC_TIME_LATE), 0);
  const Id space(
      H5Screate_simple(static_cast<int>(dims.size()), dims.data(), nullptr),
      H5Sclose);
  const Id d(
      H5Dcreate2(root, name, type, space.id, H5P_DEFAULT, dcpl.id, H5P_DEFAULT),
      H5Dclose);
  ASSERT_GE(d.id, 0) << name;
  Int64Attribute(d.id, "imce:type", code);
}

// The header of layout 1: imce:format 1, imce:kind 4.
void Header(hid_t root) {
  Int64Attribute(root, "imce:format", 1);
  Int64Attribute(root, "imce:kind", 4);
}

// A contiguous float64 dataset `name` of extents [2] (file dims [2])
// holding 1.0, 2.0 with imce:type 6; `dcpl` may set another layout.
void Float64Dataset(hid_t root, const char* name, hid_t dcpl = H5P_DEFAULT,
                    hid_t type = H5T_IEEE_F64LE, std::int64_t code = 6) {
  const std::array<hsize_t, 1> dims = {2};
  const Id space(H5Screate_simple(1, dims.data(), nullptr), H5Sclose);
  const Id d(
      H5Dcreate2(root, name, type, space.id, H5P_DEFAULT, dcpl, H5P_DEFAULT),
      H5Dclose);
  ASSERT_GE(d.id, 0) << name;
  const std::array<double, 2> values = {1.0, 2.0};
  ASSERT_GE(H5Dwrite(d.id, H5T_NATIVE_DOUBLE, H5S_ALL, H5S_ALL, H5P_DEFAULT,
                     values.data()),
            0);
  Int64Attribute(d.id, "imce:type", code);
}

std::vector<std::byte> FileOf(const DataFile& file) {
  Result<std::vector<std::byte>> bytes = EncodeHdf5DataFile(file);
  EXPECT_TRUE(bytes.ok()) << bytes.status().message();
  return bytes.ok() ? *bytes : std::vector<std::byte>{};
}

TEST(Hdf5DataFiles, EveryContentRoundTripsToTheSameImceBytes) {
  ASSERT_TRUE(Hdf5DataFilesAvailable());
  const DataFile file = Sample();
  const std::vector<std::byte> bytes = FileOf(file);
  const Result<DataFile> decoded = DecodeHdf5DataFile(bytes);
  ASSERT_TRUE(decoded.ok()) << decoded.status().message();
  EXPECT_EQ(ImceBytes(*decoded), ImceBytes(file));
  // Through files, with the atomic writer and the bounded reader.
  const TemporaryDirectory directory;
  const std::filesystem::path path = directory.path() / "f.h5";
  ASSERT_TRUE(WriteHdf5DataFile(path, file).ok());
  EXPECT_EQ(directory.Names(), std::vector<std::string>{"f.h5"});
  const Result<DataFile> read = ReadHdf5DataFile(path, bytes.size() + 4096);
  ASSERT_TRUE(read.ok()) << read.status().message();
  EXPECT_EQ(ImceBytes(*read), ImceBytes(file));
  const Result<DataFile> small = ReadHdf5DataFile(path, 8);
  ASSERT_FALSE(small.ok());
  EXPECT_EQ(small.status().code(), ErrorCode::kOverflow);
  // Each kind, with the sample's contents and without attributes or
  // datasets.
  for (const DataFileKind kind :
       {DataFileKind::kArray, DataFileKind::kSparseMatrix,
        DataFileKind::kCheckpoint, DataFileKind::kCollection}) {
    DataFile full = Sample();
    full.kind = kind;
    const Result<DataFile> same = DecodeHdf5DataFile(FileOf(full));
    ASSERT_TRUE(same.ok()) << same.status().message();
    EXPECT_EQ(same->kind, kind);
    EXPECT_EQ(ImceBytes(*same), ImceBytes(full));
    DataFile bare;
    bare.kind = kind;
    const Result<DataFile> back = DecodeHdf5DataFile(FileOf(bare));
    ASSERT_TRUE(back.ok()) << back.status().message();
    EXPECT_EQ(back->kind, kind);
    EXPECT_TRUE(back->attributes.empty());
    EXPECT_TRUE(back->datasets.empty());
  }
}

TEST(Hdf5DataFiles, EncodingIsDeterministic) {
  ASSERT_TRUE(Hdf5DataFilesAvailable());
  EXPECT_EQ(FileOf(Sample()), FileOf(Sample()));
}

// Layout 1 as the HDF5 C library reads it, not as the decoder does.
TEST(Hdf5DataFiles, TheLayoutIsLayoutOne) {
  ASSERT_TRUE(Hdf5DataFilesAvailable());
  const std::vector<std::byte> bytes = FileOf(Sample());
  const Id fapl(H5Pcreate(H5P_FILE_ACCESS), H5Pclose);
  ASSERT_GE(H5Pset_fapl_core(fapl.id, 4096, false), 0);
  ASSERT_GE(H5Pset_file_image(fapl.id, const_cast<std::byte*>(bytes.data()),
                              bytes.size()),
            0);
  const Id h5(H5Fopen("layout.h5", H5F_ACC_RDONLY, fapl.id), H5Fclose);
  ASSERT_GE(h5.id, 0);
  const Id root(H5Gopen2(h5.id, "/", H5P_DEFAULT), H5Gclose);
  // Attributes in creation order.
  const std::vector<std::string> attributes = {
      "imce:format", "imce:kind", "n", "nan", "zero", "empty", "Text_1.-"};
  for (std::size_t i = 0; i < attributes.size(); ++i) {
    std::array<char, 64> name{};
    ASSERT_GT(H5Aget_name_by_idx(root.id, ".", H5_INDEX_CRT_ORDER, H5_ITER_INC,
                                 i, name.data(), name.size(), H5P_DEFAULT),
              0);
    EXPECT_EQ(std::string(name.data()), attributes[i]);
  }
  const auto int64_of = [](hid_t object, const char* name) {
    const Id a(H5Aopen(object, name, H5P_DEFAULT), H5Aclose);
    const Id t(H5Aget_type(a.id), H5Tclose);
    EXPECT_GT(H5Tequal(t.id, H5T_STD_I64LE), 0) << name;
    std::int64_t v = 0;
    EXPECT_GE(H5Aread(a.id, H5T_STD_I64LE, &v), 0);
    return v;
  };
  EXPECT_EQ(int64_of(root.id, "imce:format"), 1);
  EXPECT_EQ(int64_of(root.id, "imce:kind"), 4);
  EXPECT_EQ(int64_of(root.id, "n"), std::numeric_limits<std::int64_t>::min());
  {
    const Id a(H5Aopen(root.id, "nan", H5P_DEFAULT), H5Aclose);
    const Id t(H5Aget_type(a.id), H5Tclose);
    EXPECT_GT(H5Tequal(t.id, H5T_IEEE_F64LE), 0);
    double value = 0.0;
    EXPECT_GE(H5Aread(a.id, H5T_IEEE_F64LE, &value), 0);
    EXPECT_EQ(std::bit_cast<std::uint64_t>(value),
              UINT64_C(0x7ff8000000000123));
  }
  for (const auto& [name, text] :
       {std::pair<const char*, std::string>{"empty", std::string(1, '\0')},
        std::pair<const char*, std::string>{"Text_1.-", " printable ~"}}) {
    const Id a(H5Aopen(root.id, name, H5P_DEFAULT), H5Aclose);
    const Id t(H5Aget_type(a.id), H5Tclose);
    EXPECT_EQ(H5Tget_class(t.id), H5T_STRING);
    EXPECT_EQ(H5Tis_variable_str(t.id), 0);
    EXPECT_EQ(H5Tget_strpad(t.id), H5T_STR_NULLPAD);
    EXPECT_EQ(H5Tget_cset(t.id), H5T_CSET_ASCII);
    ASSERT_EQ(H5Tget_size(t.id), text.size()) << name;
    std::string stored(text.size(), 'x');
    EXPECT_GE(H5Aread(a.id, t.id, stored.data()), 0);
    EXPECT_EQ(stored, text);
  }
  // Datasets in creation order, dims reversed, contiguous, typed.
  const std::vector<std::string> datasets = {
      "u8", "i32", "i64", "u64", "f32", "empty", "f64", "c64", "c128"};
  for (std::size_t i = 0; i < datasets.size(); ++i) {
    std::array<char, 64> name{};
    ASSERT_GT(H5Lget_name_by_idx(root.id, ".", H5_INDEX_CRT_ORDER, H5_ITER_INC,
                                 i, name.data(), name.size(), H5P_DEFAULT),
              0);
    EXPECT_EQ(std::string(name.data()), datasets[i]);
  }
  const auto dims_of = [](hid_t root_id, const char* name) {
    const Id d(H5Dopen2(root_id, name, H5P_DEFAULT), H5Dclose);
    const Id s(H5Dget_space(d.id), H5Sclose);
    const Id p(H5Dget_create_plist(d.id), H5Pclose);
    EXPECT_EQ(H5Pget_layout(p.id), H5D_CONTIGUOUS) << name;
    std::vector<hsize_t> dims;
    if (H5Sget_simple_extent_type(s.id) == H5S_SCALAR) {
      return std::pair<bool, std::vector<hsize_t>>{true, dims};
    }
    dims.resize(static_cast<std::size_t>(H5Sget_simple_extent_ndims(s.id)));
    EXPECT_GE(H5Sget_simple_extent_dims(s.id, dims.data(), nullptr), 0);
    return std::pair<bool, std::vector<hsize_t>>{false, dims};
  };
  // Every dataset: contiguous, with the file dims (the extents of
  // Sample() reversed); i64 is the scalar.
  const std::array<std::pair<const char*, std::vector<hsize_t>>, 9> dims = {{
      {"u8", {3}},
      {"i32", {3, 2}},
      {"i64", {}},
      {"u64", {1, 2, 1}},
      {"f32", {2, 2}},
      {"empty", {0, 3}},
      {"f64", {2}},
      {"c64", {2}},
      {"c128", {3}},
  }};
  for (const auto& [name, expected] : dims) {
    const std::pair<bool, std::vector<hsize_t>> got = dims_of(root.id, name);
    EXPECT_EQ(got.first, std::string_view(name) == "i64") << name;
    EXPECT_EQ(got.second, expected) << name;
  }
  const std::array<std::pair<const char*, hid_t>, 7> types = {{
      {"u8", H5T_STD_U8LE},
      {"i32", H5T_STD_I32LE},
      {"i64", H5T_STD_I64LE},
      {"u64", H5T_STD_U64LE},
      {"f32", H5T_IEEE_F32LE},
      {"empty", H5T_IEEE_F64LE},
      {"f64", H5T_IEEE_F64LE},
  }};
  const std::array<std::int64_t, 7> codes = {1, 2, 3, 4, 5, 6, 6};
  for (std::size_t i = 0; i < types.size(); ++i) {
    const Id d(H5Dopen2(root.id, types[i].first, H5P_DEFAULT), H5Dclose);
    const Id t(H5Dget_type(d.id), H5Tclose);
    EXPECT_GT(H5Tequal(t.id, types[i].second), 0) << types[i].first;
    EXPECT_EQ(int64_of(d.id, "imce:type"), codes[i]);
  }
  // i32 in C order of the reversed dims is the IMCE order (first index
  // fastest): element (row r, column c) of dims [3, 2] is i32[2r + c].
  {
    const Id d(H5Dopen2(root.id, "i32", H5P_DEFAULT), H5Dclose);
    std::array<std::int32_t, 6> read{};
    EXPECT_GE(H5Dread(d.id, H5T_STD_I32LE, H5S_ALL, H5S_ALL, H5P_DEFAULT,
                      read.data()),
              0);
    EXPECT_EQ(read, (std::array<std::int32_t, 6>{
                        0, -1, std::numeric_limits<std::int32_t>::min(),
                        std::numeric_limits<std::int32_t>::max(), 5, 6}));
  }
  // Complex types: compound {r, i} of the real type, read by member name.
  for (const auto& [name, part, code] :
       {std::tuple<const char*, hid_t, std::int64_t>{"c64", H5T_IEEE_F32LE, 7},
        std::tuple<const char*, hid_t, std::int64_t>{"c128", H5T_IEEE_F64LE,
                                                     8}}) {
    const Id d(H5Dopen2(root.id, name, H5P_DEFAULT), H5Dclose);
    const Id t(H5Dget_type(d.id), H5Tclose);
    ASSERT_EQ(H5Tget_class(t.id), H5T_COMPOUND);
    ASSERT_EQ(H5Tget_nmembers(t.id), 2);
    for (unsigned m = 0; m < 2; ++m) {
      char* member = H5Tget_member_name(t.id, m);
      EXPECT_EQ(std::string(member), m == 0 ? "r" : "i");
      H5free_memory(member);
      const Id mt(H5Tget_member_type(t.id, m), H5Tclose);
      EXPECT_GT(H5Tequal(mt.id, part), 0);
      EXPECT_EQ(H5Tget_member_offset(t.id, m), m * H5Tget_size(part));
    }
    EXPECT_EQ(int64_of(d.id, "imce:type"), code);
  }
  {
    const Id d(H5Dopen2(root.id, "c128", H5P_DEFAULT), H5Dclose);
    const Id imag(H5Tcreate(H5T_COMPOUND, sizeof(double)), H5Tclose);
    ASSERT_GE(H5Tinsert(imag.id, "i", 0, H5T_NATIVE_DOUBLE), 0);
    std::array<double, 3> parts{};
    EXPECT_GE(
        H5Dread(d.id, imag.id, H5S_ALL, H5S_ALL, H5P_DEFAULT, parts.data()), 0);
    EXPECT_EQ(parts, (std::array<double, 3>{2.0, 4.0, 0.25}));
  }
  // No modification times are stored: times of 0 for the root and every
  // dataset.
  for (const char* name :
       {".", "u8", "i32", "i64", "u64", "f32", "empty", "f64", "c64", "c128"}) {
    H5O_info2_t info;
    ASSERT_GE(
        H5Oget_info_by_name3(root.id, name, &info, H5O_INFO_TIME, H5P_DEFAULT),
        0);
    EXPECT_EQ(info.atime, 0) << name;
    EXPECT_EQ(info.mtime, 0) << name;
    EXPECT_EQ(info.ctime, 0) << name;
    EXPECT_EQ(info.btime, 0) << name;
  }
}

TEST(Hdf5DataFiles, AFileBuiltWithTheLibraryDecodes) {
  ASSERT_TRUE(Hdf5DataFilesAvailable());
  const std::vector<std::byte> bytes = Build([](hid_t root) {
    Header(root);
    Int64Attribute(root, "count", 7);
    Float64Dataset(root, "v");
  });
  const Result<DataFile> decoded = DecodeHdf5DataFile(bytes);
  ASSERT_TRUE(decoded.ok()) << decoded.status().message();
  DataFile expected;
  expected.kind = DataFileKind::kCollection;
  DataAttribute count;
  count.name = "count";
  count.type = AttributeType::kInteger;
  count.integer = 7;
  expected.attributes.push_back(count);
  const std::array<double, 2> values = {1.0, 2.0};
  const std::array<std::int64_t, 1> extents = {2};
  expected.datasets.push_back(
      *MakeDataset("v", extents, std::span<const double>(values)));
  EXPECT_EQ(ImceBytes(*decoded), ImceBytes(expected));
}

void ExpectRefused(const std::vector<std::byte>& bytes,
                   std::string_view reason) {
  const Result<DataFile> decoded = DecodeHdf5DataFile(bytes);
  ASSERT_FALSE(decoded.ok()) << reason;
  EXPECT_EQ(decoded.status().code(), ErrorCode::kEncoding) << reason;
  EXPECT_EQ(decoded.status().message(), "HDF5 file: " + std::string(reason));
}

TEST(Hdf5DataFiles, DecoderRefusesEachDefectByName) {
  ASSERT_TRUE(Hdf5DataFilesAvailable());
  ExpectRefused({}, "no HDF5 signature");
  const std::vector<std::byte> good = FileOf(Sample());
  ExpectRefused(std::vector<std::byte>(good.begin() + 1, good.end()),
                "no HDF5 signature");
  ExpectRefused(std::vector<std::byte>(good.begin(), good.begin() + 64),
                "HDF5 cannot open the file");
  ExpectRefused(Build(
                    [](hid_t root) {
                      Header(root);
                      Float64Dataset(root, "v");
                    },
                    false),
                "creation order not tracked");
  ExpectRefused(Build([](hid_t root) { Int64Attribute(root, "imce:kind", 4); }),
                "a missing imce: attribute");
  ExpectRefused(Build([](hid_t root) {
                  Int64Attribute(root, "imce:format", 2);
                  Int64Attribute(root, "imce:kind", 4);
                }),
                "unsupported layout");
  ExpectRefused(Build([](hid_t root) {
                  const std::int32_t one = 1;
                  ScalarAttribute(root, "imce:format", H5T_STD_I32LE, &one);
                  Int64Attribute(root, "imce:kind", 4);
                }),
                "an imce: attribute is not a 64-bit integer");
  ExpectRefused(Build([](hid_t root) {
                  const std::int64_t one = 1;
                  ScalarAttribute(root, "imce:format", H5T_STD_I64BE, &one);
                  Int64Attribute(root, "imce:kind", 4);
                }),
                "an imce: attribute is not a 64-bit integer");
  for (const std::int64_t kind : {0, 5}) {
    ExpectRefused(Build([kind](hid_t root) {
                    Int64Attribute(root, "imce:format", 1);
                    Int64Attribute(root, "imce:kind", kind);
                  }),
                  "unknown kind");
  }
  ExpectRefused(Build([](hid_t root) {
                  Int64Attribute(root, "imce:kind", 4);
                  Int64Attribute(root, "imce:format", 1);
                }),
                "imce:format and imce:kind are not the first attributes");
  ExpectRefused(Build([](hid_t root) {
                  Int64Attribute(root, "x", 1);
                  Header(root);
                }),
                "imce:format and imce:kind are not the first attributes");
  ExpectRefused(Build([](hid_t root) {
                  Header(root);
                  const std::int32_t v = 1;
                  ScalarAttribute(root, "x", H5T_STD_I32LE, &v);
                }),
                "an attribute type outside layout 1");
  ExpectRefused(Build([](hid_t root) {
                  Header(root);
                  const Id type(H5Tcopy(H5T_C_S1), H5Tclose);
                  ASSERT_GE(H5Tset_size(type.id, 2), 0);
                  ASSERT_GE(H5Tset_strpad(type.id, H5T_STR_NULLTERM), 0);
                  ScalarAttribute(root, "x", type.id, "a");
                }),
                "an attribute type outside layout 1");
  ExpectRefused(Build([](hid_t root) {
                  Header(root);
                  const std::array<hsize_t, 1> dims = {2};
                  const Id space(H5Screate_simple(1, dims.data(), nullptr),
                                 H5Sclose);
                  const Id a(H5Acreate2(root, "x", H5T_STD_I64LE, space.id,
                                        H5P_DEFAULT, H5P_DEFAULT),
                             H5Aclose);
                  const std::array<std::int64_t, 2> v = {1, 2};
                  ASSERT_GE(H5Awrite(a.id, H5T_NATIVE_INT64, v.data()), 0);
                }),
                "an attribute is not a scalar");
  ExpectRefused(
      Build([](hid_t root) {
        Header(root);
        const Id g(H5Gcreate2(root, "g", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT),
                   H5Gclose);
      }),
      "a root link is not a dataset");
  ExpectRefused(
      Build([](hid_t root) {
        Header(root);
        Float64Dataset(root, "v");
        ASSERT_GE(H5Lcreate_soft("/v", root, "w", H5P_DEFAULT, H5P_DEFAULT), 0);
      }),
      "a root link is not a hard link");
  ExpectRefused(Build([](hid_t root) {
                  Header(root);
                  const Id dcpl(H5Pcreate(H5P_DATASET_CREATE), H5Pclose);
                  const std::array<hsize_t, 1> chunk = {1};
                  ASSERT_GE(H5Pset_chunk(dcpl.id, 1, chunk.data()), 0);
                  Float64Dataset(root, "v", dcpl.id);
                }),
                "a dataset is not contiguous");
  ExpectRefused(Build([](hid_t root) {
                  Header(root);
                  Float64Dataset(root, "v", H5P_DEFAULT, H5T_IEEE_F64BE);
                }),
                "imce:type does not match the dataset type");
  ExpectRefused(Build([](hid_t root) {
                  Header(root);
                  Float64Dataset(root, "v", H5P_DEFAULT, H5T_IEEE_F64LE, 5);
                }),
                "imce:type does not match the dataset type");
  for (const std::int64_t code : {0, 9}) {
    ExpectRefused(Build([code](hid_t root) {
                    Header(root);
                    Float64Dataset(root, "v", H5P_DEFAULT, H5T_IEEE_F64LE,
                                   code);
                  }),
                  "unknown element type");
  }
  ExpectRefused(Build([](hid_t root) {
                  Header(root);
                  const std::array<hsize_t, 1> dims = {2};
                  const Id space(H5Screate_simple(1, dims.data(), nullptr),
                                 H5Sclose);
                  const Id d(H5Dcreate2(root, "v", H5T_IEEE_F64LE, space.id,
                                        H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT),
                             H5Dclose);
                }),
                "a missing imce: attribute");
  ExpectRefused(Build([](hid_t root) {
                  Header(root);
                  Float64Dataset(root, "v");
                  const Id d(H5Dopen2(root, "v", H5P_DEFAULT), H5Dclose);
                  Int64Attribute(d.id, "extra", 1);
                }),
                "a dataset has attributes other than imce:type");
  ExpectRefused(
      Build([](hid_t root) {
        Header(root);
        const std::array<hsize_t, 9> dims = {1, 1, 1, 1, 1, 1, 1, 1, 1};
        const Id space(H5Screate_simple(9, dims.data(), nullptr), H5Sclose);
        const Id d(H5Dcreate2(root, "v", H5T_IEEE_F64LE, space.id, H5P_DEFAULT,
                              H5P_DEFAULT, H5P_DEFAULT),
                   H5Dclose);
        const double one = 1.0;
        ASSERT_GE(H5Dwrite(d.id, H5T_NATIVE_DOUBLE, H5S_ALL, H5S_ALL,
                           H5P_DEFAULT, &one),
                  0);
        Int64Attribute(d.id, "imce:type", 6);
      }),
      "rank above 8");
  ExpectRefused(Build([](hid_t root) {
                  Header(root);
                  const Id space(H5Screate(H5S_NULL), H5Sclose);
                  const Id d(H5Dcreate2(root, "v", H5T_IEEE_F64LE, space.id,
                                        H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT),
                             H5Dclose);
                  Int64Attribute(d.id, "imce:type", 6);
                }),
                "a dataspace outside layout 1");
  // Declared but never written: the storage is not allocated (late
  // allocation), so the stored size is 0 and not 16.
  ExpectRefused(Build([](hid_t root) {
                  Header(root);
                  const Id dcpl(H5Pcreate(H5P_DATASET_CREATE), H5Pclose);
                  ASSERT_GE(H5Pset_alloc_time(dcpl.id, H5D_ALLOC_TIME_LATE), 0);
                  const std::array<hsize_t, 1> dims = {2};
                  const Id space(H5Screate_simple(1, dims.data(), nullptr),
                                 H5Sclose);
                  const Id d(H5Dcreate2(root, "v", H5T_IEEE_F64LE, space.id,
                                        H5P_DEFAULT, dcpl.id, H5P_DEFAULT),
                             H5Dclose);
                  Int64Attribute(d.id, "imce:type", 6);
                }),
                "stored size differs from the element count");
  ExpectRefused(Build([](hid_t root) {
                  Header(root);
                  UnwrittenDataset(root, "v", {(hsize_t{1} << 62) + 1});
                }),
                "extent out of range");
  ExpectRefused(Build([](hid_t root) {
                  Header(root);
                  UnwrittenDataset(root, "v",
                                   {hsize_t{1} << 31, (hsize_t{1} << 31) + 1});
                }),
                "element count overflows");
  ExpectRefused(Build([](hid_t root) {
                  Header(root);
                  UnwrittenDataset(root, "v", {(hsize_t{1} << 59) + 1},
                                   H5T_IEEE_F64LE, 6);
                }),
                "element count overflows");
  ExpectRefused(Build(
                    [](hid_t root) {
                      Header(root);
                      TextAttribute(root, "t", std::string(65536, 'a'));
                    },
                    true, true),
                "text longer than 65535 bytes");
  // Two root links to one dataset: a small one is refused as linked twice;
  // a 1 MiB one, read twice, would exceed the file.
  ExpectRefused(
      Build([](hid_t root) {
        Header(root);
        Float64Dataset(root, "v");
        ASSERT_GE(
            H5Lcreate_hard(root, "v", root, "w", H5P_DEFAULT, H5P_DEFAULT), 0);
      }),
      "a dataset is linked twice");
  ExpectRefused(
      Build([](hid_t root) {
        Header(root);
        const std::array<hsize_t, 1> mib = {hsize_t{1} << 20};
        const Id space(H5Screate_simple(1, mib.data(), nullptr), H5Sclose);
        const Id d(H5Dcreate2(root, "v", H5T_STD_U8LE, space.id, H5P_DEFAULT,
                              H5P_DEFAULT, H5P_DEFAULT),
                   H5Dclose);
        ASSERT_GE(d.id, 0);
        const std::vector<std::uint8_t> zeros(std::size_t{1} << 20);
        ASSERT_GE(H5Dwrite(d.id, H5T_NATIVE_UINT8, H5S_ALL, H5S_ALL,
                           H5P_DEFAULT, zeros.data()),
                  0);
        Int64Attribute(d.id, "imce:type", 1);
        ASSERT_GE(
            H5Lcreate_hard(root, "v", root, "w", H5P_DEFAULT, H5P_DEFAULT), 0);
      }),
      "the datasets are larger than the file");
  // Names and text the DataFile model refuses.
  ExpectRefused(Build([](hid_t root) {
                  Header(root);
                  TextAttribute(root, "t", std::string("a\x01", 2));
                }),
                "data file: invalid text");
  ExpectRefused(Build([](hid_t root) {
                  Header(root);
                  Float64Dataset(root, "a b");
                }),
                "data file: invalid name");
}

TEST(Hdf5DataFiles, EncoderRefusesWhatTheModelRefusesAndDotNames) {
  ASSERT_TRUE(Hdf5DataFilesAvailable());
  DataFile bad = Sample();
  bad.attributes[0].name = "a b";
  const Result<std::vector<std::byte>> refused = EncodeHdf5DataFile(bad);
  ASSERT_FALSE(refused.ok());
  EXPECT_EQ(refused.status().code(), ErrorCode::kInvalidArgument);
  EXPECT_EQ(refused.status().message(), "data file: invalid name");
  // And the same refusal as the IMCE container's.
  const Result<std::vector<std::byte>> model = EncodeDataFile(bad);
  ASSERT_FALSE(model.ok());
  EXPECT_EQ(refused.status().code(), model.status().code());
  EXPECT_EQ(refused.status().message(), model.status().message());
  const TemporaryDirectory directory;
  const std::filesystem::path path = directory.path() / "f.h5";
  const Status written = WriteHdf5DataFile(path, bad);
  EXPECT_EQ(written.code(), ErrorCode::kInvalidArgument);
  EXPECT_EQ(written.message(), "data file: invalid name");
  EXPECT_FALSE(std::filesystem::exists(path));
  for (const char* name : {".", ".."}) {
    DataFile dot = Sample();
    dot.datasets[0].name = name;
    ASSERT_TRUE(EncodeDataFile(dot).ok()) << name;
    const Result<std::vector<std::byte>> r = EncodeHdf5DataFile(dot);
    ASSERT_FALSE(r.ok()) << name;
    EXPECT_EQ(r.status().code(), ErrorCode::kUnsupported);
    EXPECT_EQ(r.status().message(), "HDF5 file: dataset name . or ..");
  }
}

#endif  // IMCE_WITH_HDF5

}  // namespace
}  // namespace imce
