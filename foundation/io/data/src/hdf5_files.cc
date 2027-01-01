// SPDX-License-Identifier: Apache-2.0
// The HDF5 provider of foundation.io data files (hdf5_files.h): layout 1,
// written into and read from an in-memory HDF5 file image (the core
// driver without a backing store), so whole files go through
// WriteFileAtomically() like the IMCE container.
#include "imce/foundation/io/data/hdf5_files.h"

#include <cstddef>
#include <filesystem>
#include <span>
#include <string_view>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/data/container.h"

#ifdef IMCE_WITH_HDF5
#include <hdf5.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <new>
#include <stdexcept>
#include <string>
#include <utility>

#include "imce/foundation/io/file.h"
#endif

namespace imce {

#ifndef IMCE_WITH_HDF5

namespace {

Status NotBuilt() noexcept {
  return Status(ErrorCode::kUnavailable,
                "data file: HDF5 is not built in (IMCE_WITH_HDF5)");
}

}  // namespace

bool Hdf5DataFilesAvailable() noexcept { return false; }

Result<std::vector<std::byte>> EncodeHdf5DataFile(
    const DataFile& /*file*/) noexcept {
  return NotBuilt();
}

Result<DataFile> DecodeHdf5DataFile(
    std::span<const std::byte> /*bytes*/) noexcept {
  return NotBuilt();
}

Status WriteHdf5DataFile(const std::filesystem::path& /*path*/,
                         const DataFile& /*file*/) noexcept {
  return NotBuilt();
}

Result<DataFile> ReadHdf5DataFile(const std::filesystem::path& /*path*/,
                                  std::size_t /*maximum_bytes*/) noexcept {
  return NotBuilt();
}

#else  // IMCE_WITH_HDF5

namespace {

constexpr std::int64_t kLayout = 1;
constexpr char kFormatName[] = "imce:format";
constexpr char kKindName[] = "imce:kind";
constexpr char kTypeName[] = "imce:type";
constexpr char kImageName[] = "imce-memory.h5";
constexpr std::uint64_t kLimit = std::uint64_t{1} << 62;
constexpr std::size_t kMaxText = 65535;
constexpr std::size_t kMaxRank = 8;
constexpr std::array<unsigned char, 8> kSignature = {0x89, 'H',  'D',  'F',
                                                     '\r', '\n', 0x1a, '\n'};

// An HDF5 identifier closed with its own close function at scope exit.
class Handle {
 public:
  using Close = herr_t (*)(hid_t);
  Handle(hid_t id, Close close) noexcept : id_(id), close_(close) {}
  Handle(const Handle&) = delete;
  Handle& operator=(const Handle&) = delete;
  Handle(Handle&&) = delete;
  Handle& operator=(Handle&&) = delete;
  ~Handle() {
    if (id_ >= 0) {
      (void)close_(id_);
    }
  }
  [[nodiscard]] bool ok() const noexcept { return id_ >= 0; }
  [[nodiscard]] hid_t get() const noexcept { return id_; }

 private:
  hid_t id_;
  Close close_;
};

Status Failed(std::string_view what) noexcept {
  return Status(ErrorCode::kProvider, what, "hdf5");
}

Status Refused(std::string_view reason) noexcept {
  std::string message;
  try {
    message = "HDF5 file: ";
    message += reason;
  } catch (const std::bad_alloc&) {
    return Status(ErrorCode::kAllocation, "data file: out of memory");
  }
  return Status(ErrorCode::kEncoding, message);
}

Status OutOfMemory() noexcept {
  return Status(ErrorCode::kAllocation, "data file: out of memory");
}

void Quiet() noexcept { (void)H5Eset_auto2(H5E_DEFAULT, nullptr, nullptr); }

// The file type of a scalar element type (little-endian), or -1.
hid_t ScalarType(ElementType type) noexcept {
  switch (type) {
    case ElementType::kUint8:
      return H5T_STD_U8LE;
    case ElementType::kInt32:
      return H5T_STD_I32LE;
    case ElementType::kInt64:
      return H5T_STD_I64LE;
    case ElementType::kUint64:
      return H5T_STD_U64LE;
    case ElementType::kFloat32:
    case ElementType::kComplex64:
      return H5T_IEEE_F32LE;
    case ElementType::kFloat64:
    case ElementType::kComplex128:
      return H5T_IEEE_F64LE;
  }
  return -1;
}

bool IsComplex(ElementType type) noexcept {
  return type == ElementType::kComplex64 || type == ElementType::kComplex128;
}

// The type of a dataset's elements, in file and memory alike (a copy the
// caller closes).
hid_t ElementTypeId(ElementType type) noexcept {
  const hid_t scalar = ScalarType(type);
  if (scalar < 0) {
    return -1;
  }
  if (!IsComplex(type)) {
    return H5Tcopy(scalar);
  }
  const std::size_t part = H5Tget_size(scalar);
  const hid_t compound = H5Tcreate(H5T_COMPOUND, 2 * part);
  if (compound < 0) {
    return -1;
  }
  if (H5Tinsert(compound, "r", 0, scalar) < 0 ||
      H5Tinsert(compound, "i", part, scalar) < 0) {
    (void)H5Tclose(compound);
    return -1;
  }
  return compound;
}

Status WriteIntegerAttribute(hid_t object, const char* name,
                             std::int64_t value) noexcept {
  const Handle space(H5Screate(H5S_SCALAR), H5Sclose);
  if (!space.ok()) {
    return Failed("HDF5: creating a dataspace failed");
  }
  const Handle attribute(H5Acreate2(object, name, H5T_STD_I64LE, space.get(),
                                    H5P_DEFAULT, H5P_DEFAULT),
                         H5Aclose);
  if (!attribute.ok() || H5Awrite(attribute.get(), H5T_STD_I64LE, &value) < 0) {
    return Failed("HDF5: writing an attribute failed");
  }
  return Status::Ok();
}

Status WriteAttribute(hid_t root, const DataAttribute& a) noexcept {
  switch (a.type) {
    case AttributeType::kInteger:
      return WriteIntegerAttribute(root, a.name.c_str(), a.integer);
    case AttributeType::kReal: {
      const Handle space(H5Screate(H5S_SCALAR), H5Sclose);
      const Handle attribute(
          space.ok() ? H5Acreate2(root, a.name.c_str(), H5T_IEEE_F64LE,
                                  space.get(), H5P_DEFAULT, H5P_DEFAULT)
                     : -1,
          H5Aclose);
      if (!attribute.ok() ||
          H5Awrite(attribute.get(), H5T_IEEE_F64LE, &a.real) < 0) {
        return Failed("HDF5: writing an attribute failed");
      }
      return Status::Ok();
    }
    case AttributeType::kText: {
      const std::size_t size = std::max<std::size_t>(a.text.size(), 1);
      const Handle type(H5Tcopy(H5T_C_S1), H5Tclose);
      if (!type.ok() || H5Tset_size(type.get(), size) < 0 ||
          H5Tset_strpad(type.get(), H5T_STR_NULLPAD) < 0 ||
          H5Tset_cset(type.get(), H5T_CSET_ASCII) < 0) {
        return Failed("HDF5: creating a string type failed");
      }
      std::string padded;
      try {
        padded = a.text;
        padded.resize(size, '\0');
      } catch (const std::bad_alloc&) {
        return OutOfMemory();
      }
      const Handle space(H5Screate(H5S_SCALAR), H5Sclose);
      const Handle attribute(
          space.ok() ? H5Acreate2(root, a.name.c_str(), type.get(), space.get(),
                                  H5P_DEFAULT, H5P_DEFAULT)
                     : -1,
          H5Aclose);
      if (!attribute.ok() ||
          H5Awrite(attribute.get(), type.get(), padded.data()) < 0) {
        return Failed("HDF5: writing an attribute failed");
      }
      return Status::Ok();
    }
  }
  return Status(ErrorCode::kInvalidArgument,
                "data file: unknown attribute type");
}

Status WriteDataset(hid_t root, const Dataset& d) noexcept {
  if (d.name == "." || d.name == "..") {
    return Status(ErrorCode::kUnsupported, "HDF5 file: dataset name . or ..");
  }
  const Handle type(ElementTypeId(d.type), H5Tclose);
  if (!type.ok()) {
    return Failed("HDF5: creating a type failed");
  }
  std::vector<hsize_t> dims;
  try {
    dims.assign(d.extents.rbegin(), d.extents.rend());
  } catch (const std::bad_alloc&) {
    return OutOfMemory();
  }
  const Handle space(dims.empty()
                         ? H5Screate(H5S_SCALAR)
                         : H5Screate_simple(static_cast<int>(dims.size()),
                                            dims.data(), nullptr),
                     H5Sclose);
  const Handle dcpl(H5Pcreate(H5P_DATASET_CREATE), H5Pclose);
  if (!space.ok() || !dcpl.ok() ||
      H5Pset_layout(dcpl.get(), H5D_CONTIGUOUS) < 0 ||
      H5Pset_obj_track_times(dcpl.get(), false) < 0) {
    return Failed("HDF5: creating a dataspace failed");
  }
  const Handle dataset(H5Dcreate2(root, d.name.c_str(), type.get(), space.get(),
                                  H5P_DEFAULT, dcpl.get(), H5P_DEFAULT),
                       H5Dclose);
  if (!dataset.ok()) {
    return Failed("HDF5: creating a dataset failed");
  }
  if (!d.bytes.empty() && H5Dwrite(dataset.get(), type.get(), H5S_ALL, H5S_ALL,
                                   H5P_DEFAULT, d.bytes.data()) < 0) {
    return Failed("HDF5: writing a dataset failed");
  }
  return WriteIntegerAttribute(dataset.get(), kTypeName,
                               static_cast<std::int64_t>(d.type));
}

Result<std::vector<std::byte>> Encode(const DataFile& file) {
  Quiet();
  const Handle fapl(H5Pcreate(H5P_FILE_ACCESS), H5Pclose);
  const Handle fcpl(H5Pcreate(H5P_FILE_CREATE), H5Pclose);
  constexpr unsigned kOrder = H5P_CRT_ORDER_TRACKED | H5P_CRT_ORDER_INDEXED;
  if (!fapl.ok() || !fcpl.ok() ||
      H5Pset_fapl_core(fapl.get(), std::size_t{1} << 16, false) < 0 ||
      H5Pset_link_creation_order(fcpl.get(), kOrder) < 0 ||
      H5Pset_attr_creation_order(fcpl.get(), kOrder) < 0 ||
      H5Pset_obj_track_times(fcpl.get(), false) < 0) {
    return Failed("HDF5: creating file properties failed");
  }
  std::vector<std::byte> image;
  {
    const Handle h5(
        H5Fcreate(kImageName, H5F_ACC_TRUNC, fcpl.get(), fapl.get()), H5Fclose);
    if (!h5.ok()) {
      return Failed("HDF5: creating the file failed");
    }
    const Handle root(H5Gopen2(h5.get(), "/", H5P_DEFAULT), H5Gclose);
    if (!root.ok()) {
      return Failed("HDF5: opening the root group failed");
    }
    Status s = WriteIntegerAttribute(root.get(), kFormatName, kLayout);
    if (s.ok()) {
      s = WriteIntegerAttribute(root.get(), kKindName,
                                static_cast<std::int64_t>(file.kind));
    }
    for (const DataAttribute& a : file.attributes) {
      if (!s.ok()) {
        break;
      }
      s = WriteAttribute(root.get(), a);
    }
    for (const Dataset& d : file.datasets) {
      if (!s.ok()) {
        break;
      }
      s = WriteDataset(root.get(), d);
    }
    if (!s.ok()) {
      return s;
    }
    if (H5Fflush(h5.get(), H5F_SCOPE_GLOBAL) < 0) {
      return Failed("HDF5: flushing the file failed");
    }
    const ssize_t size = H5Fget_file_image(h5.get(), nullptr, 0);
    if (size <= 0) {
      return Failed("HDF5: reading the file image failed");
    }
    image.resize(static_cast<std::size_t>(size));
    if (H5Fget_file_image(h5.get(), image.data(), image.size()) != size) {
      return Failed("HDF5: reading the file image failed");
    }
  }
  return image;
}

// The scalar integer attribute `name` of `object`, or a refusal.
Result<std::int64_t> ReadIntegerAttribute(hid_t object,
                                          const char* name) noexcept {
  if (H5Aexists(object, name) <= 0) {
    return Refused("a missing imce: attribute");
  }
  const Handle attribute(H5Aopen(object, name, H5P_DEFAULT), H5Aclose);
  const Handle type(attribute.ok() ? H5Aget_type(attribute.get()) : -1,
                    H5Tclose);
  const Handle space(attribute.ok() ? H5Aget_space(attribute.get()) : -1,
                     H5Sclose);
  if (!type.ok() || !space.ok()) {
    return Failed("HDF5: opening an attribute failed");
  }
  if (H5Sget_simple_extent_type(space.get()) != H5S_SCALAR ||
      H5Tequal(type.get(), H5T_STD_I64LE) <= 0) {
    return Refused("an imce: attribute is not a 64-bit integer");
  }
  std::int64_t value = 0;
  if (H5Aread(attribute.get(), H5T_STD_I64LE, &value) < 0) {
    return Failed("HDF5: reading an attribute failed");
  }
  return value;
}

// The name of the index-th attribute or link of `object` in creation
// order.
Result<std::string> NameByIndex(hid_t object, hsize_t index, bool link) {
  const ssize_t length =
      link ? H5Lget_name_by_idx(object, ".", H5_INDEX_CRT_ORDER, H5_ITER_INC,
                                index, nullptr, 0, H5P_DEFAULT)
           : H5Aget_name_by_idx(object, ".", H5_INDEX_CRT_ORDER, H5_ITER_INC,
                                index, nullptr, 0, H5P_DEFAULT);
  if (length < 0) {
    return Refused("creation order not tracked");
  }
  std::string name(static_cast<std::size_t>(length) + 1, '\0');
  const ssize_t got =
      link ? H5Lget_name_by_idx(object, ".", H5_INDEX_CRT_ORDER, H5_ITER_INC,
                                index, name.data(), name.size(), H5P_DEFAULT)
           : H5Aget_name_by_idx(object, ".", H5_INDEX_CRT_ORDER, H5_ITER_INC,
                                index, name.data(), name.size(), H5P_DEFAULT);
  if (got != length) {
    return Failed("HDF5: reading a name failed");
  }
  name.resize(static_cast<std::size_t>(length));
  return name;
}

Result<DataAttribute> ReadAttribute(hid_t root, const std::string& name) {
  const Handle attribute(H5Aopen(root, name.c_str(), H5P_DEFAULT), H5Aclose);
  const Handle type(attribute.ok() ? H5Aget_type(attribute.get()) : -1,
                    H5Tclose);
  const Handle space(attribute.ok() ? H5Aget_space(attribute.get()) : -1,
                     H5Sclose);
  if (!type.ok() || !space.ok()) {
    return Failed("HDF5: opening an attribute failed");
  }
  if (H5Sget_simple_extent_type(space.get()) != H5S_SCALAR) {
    return Refused("an attribute is not a scalar");
  }
  DataAttribute a;
  a.name = name;
  if (H5Tequal(type.get(), H5T_STD_I64LE) > 0) {
    a.type = AttributeType::kInteger;
    if (H5Aread(attribute.get(), H5T_STD_I64LE, &a.integer) < 0) {
      return Failed("HDF5: reading an attribute failed");
    }
    return a;
  }
  if (H5Tequal(type.get(), H5T_IEEE_F64LE) > 0) {
    a.type = AttributeType::kReal;
    if (H5Aread(attribute.get(), H5T_IEEE_F64LE, &a.real) < 0) {
      return Failed("HDF5: reading an attribute failed");
    }
    return a;
  }
  if (H5Tget_class(type.get()) == H5T_STRING &&
      H5Tis_variable_str(type.get()) == 0 &&
      H5Tget_strpad(type.get()) == H5T_STR_NULLPAD &&
      H5Tget_cset(type.get()) == H5T_CSET_ASCII) {
    const std::size_t size = H5Tget_size(type.get());
    if (size == 0 || size > kMaxText) {
      return Refused("text longer than 65535 bytes");
    }
    std::string text(size, '\0');
    if (H5Aread(attribute.get(), type.get(), text.data()) < 0) {
      return Failed("HDF5: reading an attribute failed");
    }
    while (!text.empty() && text.back() == '\0') {
      text.pop_back();
    }
    a.type = AttributeType::kText;
    a.text = std::move(text);
    return a;
  }
  return Refused("an attribute type outside layout 1");
}

// `budget` is what the datasets read so far left of the file's size: the
// decoded payloads together are no larger than the file. `seen` holds the
// objects read so far: a dataset linked twice is refused.
Result<Dataset> ReadDataset(hid_t root, const std::string& name,
                            std::uint64_t& budget,
                            std::vector<H5O_token_t>& seen) {
  H5L_info2_t link;
  if (H5Lget_info2(root, name.c_str(), &link, H5P_DEFAULT) < 0) {
    return Failed("HDF5: reading a link failed");
  }
  if (link.type != H5L_TYPE_HARD) {
    return Refused("a root link is not a hard link");
  }
  H5O_info2_t info;
  if (H5Oget_info_by_name3(root, name.c_str(), &info,
                           H5O_INFO_BASIC | H5O_INFO_NUM_ATTRS,
                           H5P_DEFAULT) < 0) {
    return Failed("HDF5: reading an object failed");
  }
  if (info.type != H5O_TYPE_DATASET) {
    return Refused("a root link is not a dataset");
  }
  const Handle dataset(H5Dopen2(root, name.c_str(), H5P_DEFAULT), H5Dclose);
  if (!dataset.ok()) {
    return Failed("HDF5: opening a dataset failed");
  }
  Result<std::int64_t> code = ReadIntegerAttribute(dataset.get(), kTypeName);
  if (!code.ok()) {
    return code.status();
  }
  if (*code < 1 || *code > 8) {
    return Refused("unknown element type");
  }
  if (info.num_attrs != 1) {
    return Refused("a dataset has attributes other than imce:type");
  }
  Dataset d;
  d.name = name;
  d.type = static_cast<ElementType>(*code);
  const Handle expected(ElementTypeId(d.type), H5Tclose);
  const Handle type(H5Dget_type(dataset.get()), H5Tclose);
  const Handle space(H5Dget_space(dataset.get()), H5Sclose);
  const Handle dcpl(H5Dget_create_plist(dataset.get()), H5Pclose);
  if (!expected.ok() || !type.ok() || !space.ok() || !dcpl.ok()) {
    return Failed("HDF5: opening a dataset failed");
  }
  if (H5Tequal(type.get(), expected.get()) <= 0) {
    return Refused("imce:type does not match the dataset type");
  }
  if (H5Pget_layout(dcpl.get()) != H5D_CONTIGUOUS) {
    return Refused("a dataset is not contiguous");
  }
  const H5S_class_t kind = H5Sget_simple_extent_type(space.get());
  std::uint64_t count = 1;
  if (kind == H5S_SIMPLE) {
    const int rank = H5Sget_simple_extent_ndims(space.get());
    if (rank < 0) {
      return Failed("HDF5: reading a dataspace failed");
    }
    if (static_cast<std::size_t>(rank) > kMaxRank) {
      return Refused("rank above 8");
    }
    std::array<hsize_t, kMaxRank> dims{};
    if (H5Sget_simple_extent_dims(space.get(), dims.data(), nullptr) != rank) {
      return Failed("HDF5: reading a dataspace failed");
    }
    for (int i = rank - 1; i >= 0; --i) {
      if (dims[static_cast<std::size_t>(i)] > kLimit) {
        return Refused("extent out of range");
      }
      d.extents.push_back(
          static_cast<std::int64_t>(dims[static_cast<std::size_t>(i)]));
    }
    bool zero = false;
    for (const std::int64_t e : d.extents) {
      zero = zero || e == 0;
    }
    if (zero) {
      count = 0;
    } else {
      for (const std::int64_t e : d.extents) {
        const auto u = static_cast<std::uint64_t>(e);
        if (count > kLimit / u) {
          return Refused("element count overflows");
        }
        count *= u;
      }
    }
  } else if (kind != H5S_SCALAR) {
    return Refused("a dataspace outside layout 1");
  }
  const std::uint64_t size = ElementSize(d.type);
  if (count > kLimit / size) {
    return Refused("element count overflows");
  }
  const std::uint64_t bytes = count * size;
  if (H5Dget_storage_size(dataset.get()) != bytes) {
    return Refused("stored size differs from the element count");
  }
  if (bytes > budget) {
    return Refused("the datasets are larger than the file");
  }
  budget -= bytes;
  for (const H5O_token_t& token : seen) {
    int order = 0;
    if (H5Otoken_cmp(root, &token, &info.token, &order) < 0) {
      return Failed("HDF5: reading an object failed");
    }
    if (order == 0) {
      return Refused("a dataset is linked twice");
    }
  }
  seen.push_back(info.token);
  d.bytes.resize(static_cast<std::size_t>(bytes));
  if (bytes != 0 && H5Dread(dataset.get(), expected.get(), H5S_ALL, H5S_ALL,
                            H5P_DEFAULT, d.bytes.data()) < 0) {
    return Failed("HDF5: reading a dataset failed");
  }
  return d;
}

Result<DataFile> Decode(std::span<const std::byte> bytes) {
  if (bytes.size() < kSignature.size() ||
      std::memcmp(bytes.data(), kSignature.data(), kSignature.size()) != 0) {
    return Refused("no HDF5 signature");
  }
  Quiet();
  // HDF5 copies the image (no H5LT_FILE_IMAGE_DONT_COPY semantics here).
  const Handle fapl(H5Pcreate(H5P_FILE_ACCESS), H5Pclose);
  if (!fapl.ok() ||
      H5Pset_fapl_core(fapl.get(), std::size_t{1} << 16, false) < 0 ||
      H5Pset_file_image(fapl.get(), const_cast<std::byte*>(bytes.data()),
                        bytes.size()) < 0) {
    return Failed("HDF5: creating file properties failed");
  }
  const Handle h5(H5Fopen(kImageName, H5F_ACC_RDONLY, fapl.get()), H5Fclose);
  if (!h5.ok()) {
    return Refused("HDF5 cannot open the file");
  }
  const Handle root(H5Gopen2(h5.get(), "/", H5P_DEFAULT), H5Gclose);
  if (!root.ok()) {
    return Failed("HDF5: opening the root group failed");
  }
  {
    const Handle gcpl(H5Gget_create_plist(root.get()), H5Pclose);
    unsigned links = 0;
    unsigned attributes = 0;
    if (!gcpl.ok() || H5Pget_link_creation_order(gcpl.get(), &links) < 0 ||
        H5Pget_attr_creation_order(gcpl.get(), &attributes) < 0) {
      return Failed("HDF5: reading the root group failed");
    }
    constexpr unsigned kOrder = H5P_CRT_ORDER_TRACKED | H5P_CRT_ORDER_INDEXED;
    if ((links & kOrder) != kOrder || (attributes & kOrder) != kOrder) {
      return Refused("creation order not tracked");
    }
  }
  Result<std::int64_t> layout = ReadIntegerAttribute(root.get(), kFormatName);
  if (!layout.ok()) {
    return layout.status();
  }
  if (*layout != kLayout) {
    return Refused("unsupported layout");
  }
  Result<std::int64_t> kind = ReadIntegerAttribute(root.get(), kKindName);
  if (!kind.ok()) {
    return kind.status();
  }
  if (*kind < 1 || *kind > 4) {
    return Refused("unknown kind");
  }
  DataFile file;
  file.kind = static_cast<DataFileKind>(*kind);
  H5O_info2_t info;
  if (H5Oget_info3(root.get(), &info, H5O_INFO_NUM_ATTRS) < 0) {
    return Failed("HDF5: reading the root group failed");
  }
  for (hsize_t i = 0; i < info.num_attrs; ++i) {
    Result<std::string> name = NameByIndex(root.get(), i, false);
    if (!name.ok()) {
      return name.status();
    }
    // Attribute names are unique, so positions 0 and 1 hold the only two.
    if (i < 2) {
      if (*name != (i == 0 ? kFormatName : kKindName)) {
        return Refused(
            "imce:format and imce:kind are not the first attributes");
      }
      continue;
    }
    Result<DataAttribute> a = ReadAttribute(root.get(), *name);
    if (!a.ok()) {
      return a.status();
    }
    file.attributes.push_back(std::move(a).value());
  }
  H5G_info_t group;
  if (H5Gget_info(root.get(), &group) < 0) {
    return Failed("HDF5: reading the root group failed");
  }
  std::uint64_t budget = bytes.size();
  std::vector<H5O_token_t> seen;
  for (hsize_t i = 0; i < group.nlinks; ++i) {
    Result<std::string> name = NameByIndex(root.get(), i, true);
    if (!name.ok()) {
      return name.status();
    }
    Result<Dataset> d = ReadDataset(root.get(), *name, budget, seen);
    if (!d.ok()) {
      return d.status();
    }
    file.datasets.push_back(std::move(d).value());
  }
  // The DataFile model's own checks (names, text, extents, payloads).
  Result<std::vector<std::byte>> checked = EncodeDataFile(file);
  if (!checked.ok()) {
    if (checked.status().code() == ErrorCode::kAllocation) {
      return checked.status();
    }
    return Refused(checked.status().message());
  }
  return file;
}

}  // namespace

bool Hdf5DataFilesAvailable() noexcept { return true; }

Result<std::vector<std::byte>> EncodeHdf5DataFile(
    const DataFile& file) noexcept {
  // The DataFile model's refusals come first, as EncodeDataFile() has them.
  Result<std::vector<std::byte>> checked = EncodeDataFile(file);
  if (!checked.ok()) {
    return checked.status();
  }
  try {
    return Encode(file);
  } catch (const std::bad_alloc&) {
    return OutOfMemory();
  } catch (const std::length_error&) {
    return OutOfMemory();
  }
}

Result<DataFile> DecodeHdf5DataFile(std::span<const std::byte> bytes) noexcept {
  try {
    return Decode(bytes);
  } catch (const std::bad_alloc&) {
    return OutOfMemory();
  } catch (const std::length_error&) {
    return OutOfMemory();
  }
}

Status WriteHdf5DataFile(const std::filesystem::path& path,
                         const DataFile& file) noexcept {
  Result<std::vector<std::byte>> bytes = EncodeHdf5DataFile(file);
  if (!bytes.ok()) {
    return bytes.status();
  }
  return WriteFileAtomically(path, *bytes);
}

Result<DataFile> ReadHdf5DataFile(const std::filesystem::path& path,
                                  std::size_t maximum_bytes) noexcept {
  Result<std::string> text = ReadTextFile(path, maximum_bytes);
  if (!text.ok()) {
    return text.status();
  }
  return DecodeHdf5DataFile(std::as_bytes(std::span<const char>(*text)));
}

#endif  // IMCE_WITH_HDF5

}  // namespace imce
