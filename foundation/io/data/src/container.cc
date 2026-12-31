// SPDX-License-Identifier: Apache-2.0
#include "imce/foundation/io/data/container.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <new>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "container_format.h"
#include "data_text.h"
#include "imce/foundation/array/scalars/complex.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/file.h"
#include "imce/foundation/io/sha256.h"

namespace imce {
namespace internal_foundation_io_data {
namespace {

// The element count of `extents`, or a refusal: kShape for a rank above 8 or
// an extent outside [0, 2^62], kOverflow when the count or its byte size
// exceeds 2^62.
Result<std::uint64_t> CountElements(std::span<const std::int64_t> extents,
                                    std::size_t element_size) noexcept {
  if (extents.size() > kMaximumRank) {
    return Status(ErrorCode::kShape, "data file: rank above 8");
  }
  bool empty = false;
  for (const std::int64_t extent : extents) {
    if (extent < 0 || static_cast<std::uint64_t>(extent) > kMaximumExtent) {
      return Status(ErrorCode::kShape, "data file: extent out of range");
    }
    empty = empty || extent == 0;
  }
  // A zero extent anywhere makes the dataset empty, whatever the others.
  std::uint64_t count = empty ? 0 : 1;
  for (std::size_t i = 0; !empty && i < extents.size(); ++i) {
    const auto e = static_cast<std::uint64_t>(extents[i]);
    if (count > kMaximumExtent / e) {
      return Status(ErrorCode::kOverflow, "data file: element count overflows");
    }
    count *= e;
  }
  if (count > kMaximumExtent / element_size) {
    return Status(ErrorCode::kOverflow, "data file: element count overflows");
  }
  return count;
}

template <typename T>
struct ElementTraits;

#define IMCE_DATAIO_ELEMENT(Type, Code, Scalar, Parts) \
  template <>                                          \
  struct ElementTraits<Type> {                         \
    using ScalarType = Scalar;                         \
    static constexpr ElementType kType = Code;         \
    static constexpr std::size_t kScalars = Parts;     \
  }
IMCE_DATAIO_ELEMENT(std::uint8_t, ElementType::kUint8, std::uint8_t, 1);
IMCE_DATAIO_ELEMENT(std::int32_t, ElementType::kInt32, std::int32_t, 1);
IMCE_DATAIO_ELEMENT(std::int64_t, ElementType::kInt64, std::int64_t, 1);
IMCE_DATAIO_ELEMENT(std::uint64_t, ElementType::kUint64, std::uint64_t, 1);
IMCE_DATAIO_ELEMENT(float, ElementType::kFloat32, float, 1);
IMCE_DATAIO_ELEMENT(double, ElementType::kFloat64, double, 1);
IMCE_DATAIO_ELEMENT(Complex<float>, ElementType::kComplex64, float, 2);
IMCE_DATAIO_ELEMENT(Complex<double>, ElementType::kComplex128, double, 2);
#undef IMCE_DATAIO_ELEMENT

static_assert(sizeof(Complex<float>) == 2 * sizeof(float) &&
              sizeof(Complex<double>) == 2 * sizeof(double));

// The scalar parts of an element: itself, or its real and imaginary part.
template <typename T>
std::array<typename ElementTraits<T>::ScalarType, ElementTraits<T>::kScalars>
Parts(const T& value) noexcept {
  if constexpr (ElementTraits<T>::kScalars == 2) {
    return {value.real(), value.imag()};
  } else {
    return {value};
  }
}

template <typename T>
T FromParts(const std::array<typename ElementTraits<T>::ScalarType,
                             ElementTraits<T>::kScalars>& parts) noexcept {
  if constexpr (ElementTraits<T>::kScalars == 2) {
    return T(parts[0], parts[1]);
  } else {
    return parts[0];
  }
}

template <typename T>
Result<Dataset> Make(std::string_view name,
                     std::span<const std::int64_t> extents,
                     std::span<const T> values) noexcept {
  using Scalar = typename ElementTraits<T>::ScalarType;
  if (!IsValidName(name)) {
    return Status(ErrorCode::kInvalidArgument, "data file: invalid name");
  }
  Result<std::uint64_t> count = CountElements(extents, sizeof(T));
  if (!count.ok()) {
    return count.status();
  }
  if (*count != values.size()) {
    return Status(ErrorCode::kShape,
                  "data file: values do not match the extents");
  }
  try {
    Dataset dataset;
    dataset.name.assign(name);
    dataset.type = ElementTraits<T>::kType;
    dataset.extents.assign(extents.begin(), extents.end());
    dataset.bytes.resize(values.size() * sizeof(T));
    std::size_t at = 0;
    for (const T& value : values) {
      for (const Scalar part : Parts(value)) {
        const Status encoded = EncodeLittleEndian(
            part,
            std::span<std::byte>(dataset.bytes).subspan(at, sizeof(Scalar)));
        static_cast<void>(encoded);  // The size is exact by construction.
        at += sizeof(Scalar);
      }
    }
    return dataset;
  } catch (const std::bad_alloc&) {
    return Status(ErrorCode::kAllocation, "data file: out of memory");
  } catch (const std::length_error&) {
    return Status(ErrorCode::kAllocation, "data file: out of memory");
  }
}

template <typename T>
Status Values(const Dataset& dataset, std::vector<T>& values) noexcept {
  using Scalar = typename ElementTraits<T>::ScalarType;
  constexpr std::size_t kScalars = ElementTraits<T>::kScalars;
  if (dataset.type != ElementTraits<T>::kType) {
    return Status(ErrorCode::kInvalidArgument,
                  "data file: element type differs");
  }
  Result<std::uint64_t> count = CountElements(dataset.extents, sizeof(T));
  if (!count.ok()) {
    return Status(ErrorCode::kShape, count.status().message());
  }
  if (*count * sizeof(T) != dataset.bytes.size()) {
    return Status(ErrorCode::kShape, "data file: payload length mismatch");
  }
  try {
    std::vector<T> decoded(static_cast<std::size_t>(*count));
    std::size_t at = 0;
    const std::span<const std::byte> bytes(dataset.bytes);
    for (T& value : decoded) {
      std::array<Scalar, kScalars> parts{};
      for (Scalar& part : parts) {
        part = *DecodeLittleEndian<Scalar>(bytes.subspan(at, sizeof(Scalar)));
        at += sizeof(Scalar);
      }
      value = FromParts<T>(parts);
    }
    values = std::move(decoded);
    return Status::Ok();
  } catch (const std::bad_alloc&) {
    return Status(ErrorCode::kAllocation, "data file: out of memory");
  } catch (const std::length_error&) {
    return Status(ErrorCode::kAllocation, "data file: out of memory");
  }
}

// Appends little-endian scalars and byte strings to a growing buffer.
class Writer {
 public:
  explicit Writer(std::vector<std::byte>& bytes) : bytes_(bytes) {}

  template <LittleEndianScalar T>
  void Put(T value) {
    const std::size_t at = bytes_.size();
    bytes_.resize(at + sizeof(T));
    const Status encoded = EncodeLittleEndian(
        value, std::span<std::byte>(bytes_).subspan(at, sizeof(T)));
    static_cast<void>(encoded);  // The size is exact by construction.
  }

  void PutBytes(std::span<const std::byte> bytes) {
    bytes_.insert(bytes_.end(), bytes.begin(), bytes.end());
  }

  void PutString(std::string_view text) {
    PutBytes(std::as_bytes(std::span<const char>(text.data(), text.size())));
  }

 private:
  std::vector<std::byte>& bytes_;
};

[[nodiscard]] bool IsValidText(std::string_view text) noexcept {
  return text.size() <= kMaximumTextBytes &&
         std::all_of(text.begin(), text.end(),
                     [](char c) { return c >= 0x20 && c <= 0x7E; });
}

[[nodiscard]] bool IsKnownKind(std::uint32_t kind) noexcept {
  return kind >= static_cast<std::uint32_t>(DataFileKind::kArray) &&
         kind <= static_cast<std::uint32_t>(DataFileKind::kCollection);
}

// Checks what EncodeDataFile() refuses, before anything is written.
Status CheckForEncoding(const DataFile& file) noexcept {
  if (!IsKnownKind(static_cast<std::uint32_t>(file.kind))) {
    return Status(ErrorCode::kInvalidArgument, "data file: unknown kind");
  }
  if (file.attributes.size() > kMaximumSections ||
      file.datasets.size() > kMaximumSections) {
    return Status(ErrorCode::kOverflow, "data file: too many sections");
  }
  for (std::size_t i = 0; i < file.attributes.size(); ++i) {
    const DataAttribute& attribute = file.attributes[i];
    if (!IsValidName(attribute.name)) {
      return Status(ErrorCode::kInvalidArgument, "data file: invalid name");
    }
    if (attribute.type != AttributeType::kInteger &&
        attribute.type != AttributeType::kReal &&
        attribute.type != AttributeType::kText) {
      return Status(ErrorCode::kInvalidArgument,
                    "data file: unknown attribute type");
    }
    if (attribute.type == AttributeType::kText &&
        !IsValidText(attribute.text)) {
      return Status(ErrorCode::kInvalidArgument, "data file: invalid text");
    }
    for (std::size_t j = 0; j < i; ++j) {
      if (file.attributes[j].name == attribute.name) {
        return Status(ErrorCode::kInvalidArgument,
                      "data file: duplicate attribute name");
      }
    }
  }
  for (std::size_t i = 0; i < file.datasets.size(); ++i) {
    const Dataset& dataset = file.datasets[i];
    if (!IsValidName(dataset.name)) {
      return Status(ErrorCode::kInvalidArgument, "data file: invalid name");
    }
    const std::size_t size = ElementSize(dataset.type);
    if (size == 0) {
      return Status(ErrorCode::kInvalidArgument,
                    "data file: unknown element type");
    }
    Result<std::uint64_t> count = CountElements(dataset.extents, size);
    if (!count.ok()) {
      return count.status();
    }
    if (*count * size != dataset.bytes.size()) {
      return Status(ErrorCode::kShape, "data file: payload length mismatch");
    }
    for (std::size_t j = 0; j < i; ++j) {
      if (file.datasets[j].name == dataset.name) {
        return Status(ErrorCode::kInvalidArgument,
                      "data file: duplicate dataset name");
      }
    }
  }
  return Status::Ok();
}

// The number of bytes EncodeDataFile() writes for a checked `file`, or
// kOverflow beyond SIZE_MAX.
Result<std::size_t> EncodedSize(const DataFile& file) noexcept {
  std::uint64_t total = kMinimumBytes;
  const auto add = [&total](std::uint64_t bytes) {
    constexpr std::uint64_t kLimit = std::numeric_limits<std::size_t>::max();
    if (bytes > kLimit - total) {
      return false;
    }
    total += bytes;
    return true;
  };
  for (const DataAttribute& attribute : file.attributes) {
    std::uint64_t value = 8;
    if (attribute.type == AttributeType::kText) {
      value = 4 + attribute.text.size();
    }
    if (!add(8 + attribute.name.size() + value)) {
      return Status(ErrorCode::kOverflow, "data file: file too large");
    }
  }
  for (const Dataset& dataset : file.datasets) {
    if (!add(4 + dataset.name.size() + 8 + (8 * dataset.extents.size()) + 8) ||
        !add(dataset.bytes.size())) {
      return Status(ErrorCode::kOverflow, "data file: file too large");
    }
  }
  return static_cast<std::size_t>(total);
}

void EncodeBody(const DataFile& file, Writer& writer) {
  for (const DataAttribute& attribute : file.attributes) {
    writer.Put(static_cast<std::uint32_t>(attribute.name.size()));
    writer.PutString(attribute.name);
    writer.Put(static_cast<std::uint32_t>(attribute.type));
    if (attribute.type == AttributeType::kInteger) {
      writer.Put(attribute.integer);
    } else if (attribute.type == AttributeType::kReal) {
      writer.Put(attribute.real);
    } else {
      writer.Put(static_cast<std::uint32_t>(attribute.text.size()));
      writer.PutString(attribute.text);
    }
  }
  for (const Dataset& dataset : file.datasets) {
    writer.Put(static_cast<std::uint32_t>(dataset.name.size()));
    writer.PutString(dataset.name);
    writer.Put(static_cast<std::uint32_t>(dataset.type));
    writer.Put(static_cast<std::uint32_t>(dataset.extents.size()));
    for (const std::int64_t extent : dataset.extents) {
      writer.Put(static_cast<std::uint64_t>(extent));
    }
    writer.Put(static_cast<std::uint64_t>(dataset.bytes.size()));
    writer.PutBytes(dataset.bytes);
  }
}

}  // namespace
}  // namespace internal_foundation_io_data

std::size_t ElementSize(ElementType type) noexcept {
  switch (type) {
    case ElementType::kUint8:
      return 1;
    case ElementType::kInt32:
    case ElementType::kFloat32:
      return 4;
    case ElementType::kInt64:
    case ElementType::kUint64:
    case ElementType::kFloat64:
    case ElementType::kComplex64:
      return 8;
    case ElementType::kComplex128:
      return 16;
  }
  return 0;
}

#define IMCE_DATAIO_DATASET_FUNCTIONS(Type)                                \
  Result<Dataset> MakeDataset(std::string_view name,                       \
                              std::span<const std::int64_t> extents,       \
                              std::span<const Type> values) noexcept {     \
    return internal_foundation_io_data::Make<Type>(name, extents, values); \
  }                                                                        \
  Status DatasetValues(const Dataset& dataset,                             \
                       std::vector<Type>& values) noexcept {               \
    return internal_foundation_io_data::Values<Type>(dataset, values);     \
  }
IMCE_DATAIO_DATASET_FUNCTIONS(std::uint8_t)
IMCE_DATAIO_DATASET_FUNCTIONS(std::int32_t)
IMCE_DATAIO_DATASET_FUNCTIONS(std::int64_t)
IMCE_DATAIO_DATASET_FUNCTIONS(std::uint64_t)
IMCE_DATAIO_DATASET_FUNCTIONS(float)
IMCE_DATAIO_DATASET_FUNCTIONS(double)
IMCE_DATAIO_DATASET_FUNCTIONS(Complex<float>)
IMCE_DATAIO_DATASET_FUNCTIONS(Complex<double>)
#undef IMCE_DATAIO_DATASET_FUNCTIONS

Result<std::vector<std::byte>> EncodeDataFile(const DataFile& file) noexcept {
  using namespace internal_foundation_io_data;  // NOLINT(google-build-using-namespace)
  if (Status checked = CheckForEncoding(file); !checked.ok()) {
    return checked;
  }
  Result<std::size_t> size = EncodedSize(file);
  if (!size.ok()) {
    return size.status();
  }
  try {
    std::vector<std::byte> bytes;
    bytes.reserve(*size);
    Writer writer(bytes);
    for (const std::uint8_t byte : kMagic) {
      writer.Put(byte);
    }
    writer.Put(kVersion);
    writer.Put(kByteOrderMark);
    writer.Put(static_cast<std::uint32_t>(file.kind));
    writer.Put(std::uint32_t{0});
    writer.Put(static_cast<std::uint32_t>(file.attributes.size()));
    writer.Put(static_cast<std::uint32_t>(file.datasets.size()));
    writer.Put(static_cast<std::uint64_t>(*size));
    EncodeBody(file, writer);
    const Sha256Digest digest =
        ComputeSha256(std::span<const std::byte>(bytes));
    writer.PutBytes(digest);
    return bytes;
  } catch (const std::bad_alloc&) {
    return Status(ErrorCode::kAllocation, "data file: out of memory");
  } catch (const std::length_error&) {
    return Status(ErrorCode::kAllocation, "data file: out of memory");
  }
}

}  // namespace imce
