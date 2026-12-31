// SPDX-License-Identifier: Apache-2.0
// DecodeDataFile() and ReadDataFile() of container.h.
#include <algorithm>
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

#include "container_format.h"
#include "data_text.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/data/container.h"
#include "imce/foundation/io/file.h"
#include "imce/foundation/io/sha256.h"

namespace imce {
namespace internal_foundation_io_data {
namespace {

Status Encoding(std::string_view message) noexcept {
  return Status(ErrorCode::kEncoding, message);
}

// Reads little-endian fields from the body [at, end) of a file.
class Reader {
 public:
  Reader(std::span<const std::byte> bytes, std::size_t at,
         std::size_t end) noexcept
      : bytes_(bytes), at_(at), end_(end) {}

  [[nodiscard]] std::size_t remaining() const noexcept { return end_ - at_; }

  // Takes `count` bytes, or returns false when fewer remain.
  [[nodiscard]] bool Take(std::uint64_t count,
                          std::span<const std::byte>& out) noexcept {
    if (count > remaining()) {
      return false;
    }
    out = bytes_.subspan(at_, static_cast<std::size_t>(count));
    at_ += static_cast<std::size_t>(count);
    return true;
  }

  template <LittleEndianScalar T>
  [[nodiscard]] bool Get(T& value) noexcept {
    std::span<const std::byte> field;
    if (!Take(sizeof(T), field)) {
      return false;
    }
    value = *DecodeLittleEndian<T>(field);
    return true;
  }

 private:
  std::span<const std::byte> bytes_;
  std::size_t at_;
  std::size_t end_;
};

Status PastBody() noexcept {
  return Encoding("data file: section extends past the body");
}

std::string_view AsText(std::span<const std::byte> bytes) noexcept {
  return {reinterpret_cast<const char*>(bytes.data()),  // NOLINT
          bytes.size()};
}

// Reads a u32 name length and the name.
Status GetName(Reader& reader, std::string& name) {
  std::uint32_t length = 0;
  std::span<const std::byte> bytes;
  if (!reader.Get(length) || !reader.Take(length, bytes)) {
    return PastBody();
  }
  if (!IsValidName(AsText(bytes))) {
    return Encoding("data file: invalid name");
  }
  name.assign(AsText(bytes));
  return Status::Ok();
}

Status GetAttribute(Reader& reader, DataAttribute& attribute) {
  if (Status named = GetName(reader, attribute.name); !named.ok()) {
    return named;
  }
  std::uint32_t type = 0;
  if (!reader.Get(type)) {
    return PastBody();
  }
  if (type == static_cast<std::uint32_t>(AttributeType::kInteger)) {
    attribute.type = AttributeType::kInteger;
    return reader.Get(attribute.integer) ? Status::Ok() : PastBody();
  }
  if (type == static_cast<std::uint32_t>(AttributeType::kReal)) {
    attribute.type = AttributeType::kReal;
    return reader.Get(attribute.real) ? Status::Ok() : PastBody();
  }
  if (type != static_cast<std::uint32_t>(AttributeType::kText)) {
    return Encoding("data file: unknown attribute type");
  }
  attribute.type = AttributeType::kText;
  std::uint32_t length = 0;
  std::span<const std::byte> bytes;
  if (!reader.Get(length)) {
    return PastBody();
  }
  if (length > kMaximumTextBytes) {
    return Encoding("data file: invalid text");
  }
  if (!reader.Take(length, bytes)) {
    return PastBody();
  }
  const std::string_view text = AsText(bytes);
  if (!std::all_of(text.begin(), text.end(),
                   [](char c) { return c >= 0x20 && c <= 0x7E; })) {
    return Encoding("data file: invalid text");
  }
  attribute.text.assign(text);
  return Status::Ok();
}

// Reads the element type, rank, extents and payload of a dataset.
Status GetDatasetShape(Reader& reader, Dataset& dataset) {
  std::uint32_t type = 0;
  std::uint32_t rank = 0;
  if (!reader.Get(type)) {
    return PastBody();
  }
  // Values above 255 do not fit ElementType: compare before converting.
  const std::size_t size =
      type > 0xFFU ? 0 : ElementSize(static_cast<ElementType>(type));
  if (size == 0) {
    return Encoding("data file: unknown element type");
  }
  dataset.type = static_cast<ElementType>(type);
  if (!reader.Get(rank)) {
    return PastBody();
  }
  if (rank > kMaximumRank) {
    return Encoding("data file: rank above 8");
  }
  dataset.extents.resize(rank);
  bool empty = false;
  for (std::int64_t& extent : dataset.extents) {
    std::uint64_t value = 0;
    if (!reader.Get(value)) {
      return PastBody();
    }
    if (value > kMaximumExtent) {
      return Encoding("data file: extent out of range");
    }
    empty = empty || value == 0;
    extent = static_cast<std::int64_t>(value);
  }
  // A zero extent anywhere makes the dataset empty, whatever the others.
  std::uint64_t count = empty ? 0 : 1;
  for (std::size_t i = 0; !empty && i < dataset.extents.size(); ++i) {
    const auto value = static_cast<std::uint64_t>(dataset.extents[i]);
    if (count > kMaximumExtent / value) {
      return Encoding("data file: element count overflows");
    }
    count *= value;
  }
  if (count > kMaximumExtent / size) {
    return Encoding("data file: element count overflows");
  }
  std::uint64_t length = 0;
  if (!reader.Get(length)) {
    return PastBody();
  }
  if (length != count * size) {
    return Encoding("data file: payload length mismatch");
  }
  std::span<const std::byte> payload;
  if (!reader.Take(length, payload)) {
    return PastBody();
  }
  dataset.bytes.assign(payload.begin(), payload.end());
  return Status::Ok();
}

Status GetSections(Reader& reader, std::uint32_t attributes,
                   std::uint32_t datasets, DataFile& file) {
  for (std::uint32_t i = 0; i < attributes; ++i) {
    DataAttribute attribute;
    if (Status got = GetAttribute(reader, attribute); !got.ok()) {
      return got;
    }
    for (const DataAttribute& earlier : file.attributes) {
      if (earlier.name == attribute.name) {
        return Encoding("data file: duplicate attribute name");
      }
    }
    file.attributes.push_back(std::move(attribute));
  }
  for (std::uint32_t i = 0; i < datasets; ++i) {
    Dataset dataset;
    if (Status named = GetName(reader, dataset.name); !named.ok()) {
      return named;
    }
    if (Status shaped = GetDatasetShape(reader, dataset); !shaped.ok()) {
      return shaped;
    }
    for (const Dataset& earlier : file.datasets) {
      if (earlier.name == dataset.name) {
        return Encoding("data file: duplicate dataset name");
      }
    }
    file.datasets.push_back(std::move(dataset));
  }
  if (reader.remaining() != 0) {
    return Encoding("data file: unused bytes in the body");
  }
  return Status::Ok();
}

std::uint32_t U32At(std::span<const std::byte> bytes, std::size_t at) noexcept {
  return *DecodeLittleEndian<std::uint32_t>(bytes.subspan(at, 4));
}

// The checks of the header and trailer, in the documented order.
Status CheckFrame(std::span<const std::byte> bytes) noexcept {
  if (bytes.size() < kMagic.size()) {
    return Status(ErrorCode::kEndOfFile, "data file: truncated header");
  }
  for (std::size_t i = 0; i < kMagic.size(); ++i) {
    if (bytes[i] != static_cast<std::byte>(kMagic[i])) {
      return Encoding("data file: bad magic");
    }
  }
  if (bytes.size() < kMinimumBytes) {
    return Status(ErrorCode::kEndOfFile, "data file: truncated header");
  }
  if (U32At(bytes, 8) != kVersion) {
    return Status(ErrorCode::kVersion, "data file: unsupported version");
  }
  const std::uint32_t mark = U32At(bytes, 12);
  if (mark == kForeignByteOrderMark) {
    return Encoding("data file: foreign byte order");
  }
  if (mark != kByteOrderMark) {
    return Encoding("data file: bad byte-order mark");
  }
  const std::uint64_t length =
      *DecodeLittleEndian<std::uint64_t>(bytes.subspan(32, 8));
  if (length < kMinimumBytes) {
    return Encoding("data file: length below minimum");
  }
  if (length > bytes.size()) {
    return Status(ErrorCode::kEndOfFile, "data file: truncated");
  }
  if (length < bytes.size()) {
    return Encoding("data file: trailing bytes");
  }
  const std::size_t body_end = bytes.size() - kTrailerBytes;
  const Sha256Digest digest = ComputeSha256(bytes.first(body_end));
  if (!std::equal(digest.begin(), digest.end(),
                  bytes.begin() + static_cast<std::ptrdiff_t>(body_end))) {
    return Encoding("data file: checksum mismatch");
  }
  return Status::Ok();
}

}  // namespace
}  // namespace internal_foundation_io_data

Result<DataFile> DecodeDataFile(std::span<const std::byte> bytes) noexcept {
  using internal_foundation_io_data::Encoding;
  using internal_foundation_io_data::U32At;
  if (Status framed = internal_foundation_io_data::CheckFrame(bytes);
      !framed.ok()) {
    return framed;
  }
  const std::uint32_t kind = U32At(bytes, 16);
  if (kind < static_cast<std::uint32_t>(DataFileKind::kArray) ||
      kind > static_cast<std::uint32_t>(DataFileKind::kCollection)) {
    return Encoding("data file: unknown kind");
  }
  if (U32At(bytes, 20) != 0) {
    return Encoding("data file: reserved field not zero");
  }
  const std::uint32_t attributes = U32At(bytes, 24);
  const std::uint32_t datasets = U32At(bytes, 28);
  if (attributes > internal_foundation_io_data::kMaximumSections ||
      datasets > internal_foundation_io_data::kMaximumSections) {
    return Encoding("data file: too many sections");
  }
  try {
    DataFile file;
    file.kind = static_cast<DataFileKind>(kind);
    internal_foundation_io_data::Reader reader(
        bytes, internal_foundation_io_data::kHeaderBytes,
        bytes.size() - internal_foundation_io_data::kTrailerBytes);
    if (Status got = internal_foundation_io_data::GetSections(
            reader, attributes, datasets, file);
        !got.ok()) {
      return got;
    }
    return file;
  } catch (const std::bad_alloc&) {
    return Status(ErrorCode::kAllocation, "data file: out of memory");
  } catch (const std::length_error&) {
    return Status(ErrorCode::kAllocation, "data file: out of memory");
  }
}

Result<DataFile> ReadDataFile(const std::filesystem::path& path,
                              std::size_t maximum_bytes) noexcept {
  Result<std::string> text = ReadTextFile(path, maximum_bytes);
  if (!text.ok()) {
    return text.status();
  }
  return DecodeDataFile(std::as_bytes(std::span<const char>(*text)));
}

}  // namespace imce
