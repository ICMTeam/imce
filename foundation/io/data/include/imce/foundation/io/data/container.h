// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief The IMCE data file: a versioned, checksummed binary container of
 *   named, typed, shaped datasets and named attributes, written atomically.
 *
 * Every file kind of this module that is not a text format (array files,
 * sparse-matrix files, checkpoints, the frames of append streams) is a
 * DataFile: a kind, a list of attributes and a list of datasets. The
 * semantics of those kinds are defined on DataFile alone, not on its byte
 * layout, so a second container format (for example HDF5, which this build
 * does not provide) can be added as another encoder and decoder of DataFile
 * without changing them.
 *
 * **Byte layout, version 1.** Every integer and floating-point field is
 * little-endian; a file is written in this one byte order on every host.
 *
 * | Offset | Size | Field |
 * |---|---|---|
 * | 0 | 8 | magic `89 49 4D 43 45 0D 0A 1A` |
 * | 8 | 4 | format version, 1 |
 * | 12 | 4 | byte-order mark `0x01020304` (bytes `04 03 02 01`) |
 * | 16 | 4 | kind (DataFileKind) |
 * | 20 | 4 | reserved, 0 |
 * | 24 | 4 | attribute count |
 * | 28 | 4 | dataset count |
 * | 32 | 8 | file length in bytes, trailer included |
 * | 40 | | the attributes, then the datasets |
 * | length - 32 | 32 | SHA-256 of bytes [0, length - 32) |
 *
 * An attribute is a u32 name length, the name, a u32 type (1 integer,
 * 2 real, 3 text) and its value: 8 bytes of an `int64_t`, 8 bytes of the
 * bits of a `double`, or a u32 length and that many text bytes. A dataset
 * is a u32 name length, the name, a u32 element type (ElementType), a u32
 * rank, one u64 extent per dimension, a u64 payload length and the
 * payload: the elements in order, each scalar little-endian, a complex
 * number as its real then its imaginary part.
 *
 * **Reading.** DecodeDataFile() checks each field as it reads it and
 * refuses the defects of its table, each by a named reason
 * (Status::message()). A length, count or extent read from a file is
 * checked against the bytes that remain before it is used, so the element
 * data of the decoded datasets is no larger than the file.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_IO_DATA_CONTAINER_H_
#define IMCE_FOUNDATION_IO_DATA_CONTAINER_H_

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "imce/foundation/array/scalars/complex.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"

namespace imce {

/**
 * @brief The element types of a dataset. The values are part of the file
 *   format.
 * @ingroup imce_foundation
 */
enum class ElementType : std::uint8_t {
  kUint8 = 1,       ///< `std::uint8_t`.
  kInt32 = 2,       ///< `std::int32_t`.
  kInt64 = 3,       ///< `std::int64_t`.
  kUint64 = 4,      ///< `std::uint64_t`.
  kFloat32 = 5,     ///< `float` (IEC 559 binary32).
  kFloat64 = 6,     ///< `double` (IEC 559 binary64).
  kComplex64 = 7,   ///< `Complex<float>`, real then imaginary part.
  kComplex128 = 8,  ///< `Complex<double>`, real then imaginary part.
};

/**
 * @brief The size in bytes of one element of `type`.
 * @param[in] type The element type.
 * @return 1, 4, 8 or 16; 0 for a value outside the enumerators.
 * @ingroup imce_foundation
 */
[[nodiscard]] std::size_t ElementSize(ElementType type) noexcept;

/**
 * @brief The kind of a data file. The values are part of the file format.
 * @ingroup imce_foundation
 */
enum class DataFileKind : std::uint8_t {
  kArray = 1,         ///< One dataset `values` (WriteArrayFile()).
  kSparseMatrix = 2,  ///< A CSR matrix (WriteCsrMatrixFile()).
  kCheckpoint = 3,    ///< A checkpoint (WriteCheckpoint()).
  kCollection = 4,    ///< Any attributes and datasets.
};

/**
 * @brief The type of an attribute's value. The values are part of the file
 *   format.
 * @ingroup imce_foundation
 */
enum class AttributeType : std::uint8_t {
  kInteger = 1,  ///< An `int64_t`, DataAttribute::integer.
  kReal = 2,     ///< The bits of a `double`, DataAttribute::real.
  kText = 3,     ///< Printable ASCII text, DataAttribute::text.
};

/**
 * @brief A named value of a data file. Only the member named by `type`
 *   is written and read; the others are ignored by the writer and left
 *   default by the reader.
 * @ingroup imce_foundation
 */
struct DataAttribute {
  /// The name: 1 to 255 bytes of `A-Z a-z 0-9 _ . -`.
  std::string name;
  /// Which value the attribute holds.
  AttributeType type = AttributeType::kInteger;
  /// The value of an integer attribute.
  std::int64_t integer = 0;
  /// The value of a real attribute, kept bit for bit (NaN payloads and the
  /// sign of zero included).
  double real = 0.0;
  /// The value of a text attribute: at most 65535 bytes in 0x20 to 0x7E.
  std::string text;
};

/**
 * @brief A named array of one element type: its extents (first index
 *   fastest) and its elements, encoded as in the file.
 *
 * Make one with MakeDataset() and read its elements with
 * DatasetValues(); both check the element type and that `bytes` holds
 * exactly the product of the extents elements. Every extent is checked
 * first; a zero extent then makes the product 0 whatever the other
 * extents (so the order of the extents does not decide a refusal), and
 * only a product of nonzero extents can overflow. The decoder counts
 * alike.
 * @ingroup imce_foundation
 */
struct Dataset {
  /// The name: 1 to 255 bytes of `A-Z a-z 0-9 _ . -`.
  std::string name;
  /// The element type.
  ElementType type = ElementType::kFloat64;
  /// The extents, at most 8 (rank 0 holds one element); each in
  /// [0, 2^62].
  std::vector<std::int64_t> extents;
  /// The elements as the file stores them: little-endian scalars, a complex
  /// number as its real then imaginary part.
  std::vector<std::byte> bytes;
};

/**
 * @brief The contents of a data file.
 * @ingroup imce_foundation
 */
struct DataFile {
  /// The kind.
  DataFileKind kind = DataFileKind::kCollection;
  /// The attributes, in file order; names are distinct.
  std::vector<DataAttribute> attributes;
  /// The datasets, in file order; names are distinct.
  std::vector<Dataset> datasets;
};

/**
 * @brief Builds a dataset of `std::uint8_t` elements named `name` with
 * `extents` from `values` (first index fastest), encoding each element bit for
 * bit.
 * @param[in] name The name: 1 to 255 bytes of `A-Z a-z 0-9 _ . -`.
 * @param[in] extents At most 8 extents, each in [0, 2^62].
 * @param[in] values Exactly the product of the extents values.
 * @return The dataset; kInvalidArgument "data file: invalid name"; kShape
 *   "data file: rank above 8" or "data file: extent out of range";
 *   kOverflow "data file: element count overflows" when the product of the
 *   extents, or that times the element size, exceeds 2^62; kShape "data
 *   file: values do not match the extents"; kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<Dataset> MakeDataset(
    std::string_view name, std::span<const std::int64_t> extents,
    std::span<const std::uint8_t> values) noexcept;

/**
 * @brief Builds a dataset of `std::int32_t` elements named `name` with
 * `extents` from `values` (first index fastest), encoding each element bit for
 * bit.
 * @param[in] name The name: 1 to 255 bytes of `A-Z a-z 0-9 _ . -`.
 * @param[in] extents At most 8 extents, each in [0, 2^62].
 * @param[in] values Exactly the product of the extents values.
 * @return The dataset; kInvalidArgument "data file: invalid name"; kShape
 *   "data file: rank above 8" or "data file: extent out of range";
 *   kOverflow "data file: element count overflows" when the product of the
 *   extents, or that times the element size, exceeds 2^62; kShape "data
 *   file: values do not match the extents"; kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<Dataset> MakeDataset(
    std::string_view name, std::span<const std::int64_t> extents,
    std::span<const std::int32_t> values) noexcept;

/**
 * @brief Builds a dataset of `std::int64_t` elements named `name` with
 * `extents` from `values` (first index fastest), encoding each element bit for
 * bit.
 * @param[in] name The name: 1 to 255 bytes of `A-Z a-z 0-9 _ . -`.
 * @param[in] extents At most 8 extents, each in [0, 2^62].
 * @param[in] values Exactly the product of the extents values.
 * @return The dataset; kInvalidArgument "data file: invalid name"; kShape
 *   "data file: rank above 8" or "data file: extent out of range";
 *   kOverflow "data file: element count overflows" when the product of the
 *   extents, or that times the element size, exceeds 2^62; kShape "data
 *   file: values do not match the extents"; kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<Dataset> MakeDataset(
    std::string_view name, std::span<const std::int64_t> extents,
    std::span<const std::int64_t> values) noexcept;

/**
 * @brief Builds a dataset of `std::uint64_t` elements named `name` with
 * `extents` from `values` (first index fastest), encoding each element bit for
 * bit.
 * @param[in] name The name: 1 to 255 bytes of `A-Z a-z 0-9 _ . -`.
 * @param[in] extents At most 8 extents, each in [0, 2^62].
 * @param[in] values Exactly the product of the extents values.
 * @return The dataset; kInvalidArgument "data file: invalid name"; kShape
 *   "data file: rank above 8" or "data file: extent out of range";
 *   kOverflow "data file: element count overflows" when the product of the
 *   extents, or that times the element size, exceeds 2^62; kShape "data
 *   file: values do not match the extents"; kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<Dataset> MakeDataset(
    std::string_view name, std::span<const std::int64_t> extents,
    std::span<const std::uint64_t> values) noexcept;

/**
 * @brief Builds a dataset of `float` elements named `name` with `extents`
 *   from `values` (first index fastest), encoding each element bit for bit.
 * @param[in] name The name: 1 to 255 bytes of `A-Z a-z 0-9 _ . -`.
 * @param[in] extents At most 8 extents, each in [0, 2^62].
 * @param[in] values Exactly the product of the extents values.
 * @return The dataset; kInvalidArgument "data file: invalid name"; kShape
 *   "data file: rank above 8" or "data file: extent out of range";
 *   kOverflow "data file: element count overflows" when the product of the
 *   extents, or that times the element size, exceeds 2^62; kShape "data
 *   file: values do not match the extents"; kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<Dataset> MakeDataset(
    std::string_view name, std::span<const std::int64_t> extents,
    std::span<const float> values) noexcept;

/**
 * @brief Builds a dataset of `double` elements named `name` with `extents`
 *   from `values` (first index fastest), encoding each element bit for bit.
 * @param[in] name The name: 1 to 255 bytes of `A-Z a-z 0-9 _ . -`.
 * @param[in] extents At most 8 extents, each in [0, 2^62].
 * @param[in] values Exactly the product of the extents values.
 * @return The dataset; kInvalidArgument "data file: invalid name"; kShape
 *   "data file: rank above 8" or "data file: extent out of range";
 *   kOverflow "data file: element count overflows" when the product of the
 *   extents, or that times the element size, exceeds 2^62; kShape "data
 *   file: values do not match the extents"; kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<Dataset> MakeDataset(
    std::string_view name, std::span<const std::int64_t> extents,
    std::span<const double> values) noexcept;

/**
 * @brief Builds a dataset of `Complex<float>` elements named `name` with
 * `extents` from `values` (first index fastest), encoding each element bit for
 * bit.
 * @param[in] name The name: 1 to 255 bytes of `A-Z a-z 0-9 _ . -`.
 * @param[in] extents At most 8 extents, each in [0, 2^62].
 * @param[in] values Exactly the product of the extents values.
 * @return The dataset; kInvalidArgument "data file: invalid name"; kShape
 *   "data file: rank above 8" or "data file: extent out of range";
 *   kOverflow "data file: element count overflows" when the product of the
 *   extents, or that times the element size, exceeds 2^62; kShape "data
 *   file: values do not match the extents"; kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<Dataset> MakeDataset(
    std::string_view name, std::span<const std::int64_t> extents,
    std::span<const Complex<float>> values) noexcept;

/**
 * @brief Builds a dataset of `Complex<double>` elements named `name` with
 * `extents` from `values` (first index fastest), encoding each element bit for
 * bit.
 * @param[in] name The name: 1 to 255 bytes of `A-Z a-z 0-9 _ . -`.
 * @param[in] extents At most 8 extents, each in [0, 2^62].
 * @param[in] values Exactly the product of the extents values.
 * @return The dataset; kInvalidArgument "data file: invalid name"; kShape
 *   "data file: rank above 8" or "data file: extent out of range";
 *   kOverflow "data file: element count overflows" when the product of the
 *   extents, or that times the element size, exceeds 2^62; kShape "data
 *   file: values do not match the extents"; kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<Dataset> MakeDataset(
    std::string_view name, std::span<const std::int64_t> extents,
    std::span<const Complex<double>> values) noexcept;

/**
 * @brief Decodes the `std::uint8_t` elements of `dataset` into `values`, bit
 * for bit.
 * @param[in] dataset The dataset.
 * @param[out] values Replaced by the elements on success; unchanged on
 *   failure.
 * @return OK; kInvalidArgument "data file: element type differs" when the
 *   dataset's element type is not `std::uint8_t`; kShape with the message of
 *   MakeDataset() for invalid extents (an overflowing count included), or
 *   "data file: payload length mismatch" when `bytes` does not hold exactly
 *   the product of the extents elements; kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Status DatasetValues(const Dataset& dataset,
                                   std::vector<std::uint8_t>& values) noexcept;

/**
 * @brief Decodes the `std::int32_t` elements of `dataset` into `values`, bit
 * for bit.
 * @param[in] dataset The dataset.
 * @param[out] values Replaced by the elements on success; unchanged on
 *   failure.
 * @return OK; kInvalidArgument "data file: element type differs" when the
 *   dataset's element type is not `std::int32_t`; kShape with the message of
 *   MakeDataset() for invalid extents (an overflowing count included), or
 *   "data file: payload length mismatch" when `bytes` does not hold exactly
 *   the product of the extents elements; kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Status DatasetValues(const Dataset& dataset,
                                   std::vector<std::int32_t>& values) noexcept;

/**
 * @brief Decodes the `std::int64_t` elements of `dataset` into `values`, bit
 * for bit.
 * @param[in] dataset The dataset.
 * @param[out] values Replaced by the elements on success; unchanged on
 *   failure.
 * @return OK; kInvalidArgument "data file: element type differs" when the
 *   dataset's element type is not `std::int64_t`; kShape with the message of
 *   MakeDataset() for invalid extents (an overflowing count included), or
 *   "data file: payload length mismatch" when `bytes` does not hold exactly
 *   the product of the extents elements; kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Status DatasetValues(const Dataset& dataset,
                                   std::vector<std::int64_t>& values) noexcept;

/**
 * @brief Decodes the `std::uint64_t` elements of `dataset` into `values`, bit
 * for bit.
 * @param[in] dataset The dataset.
 * @param[out] values Replaced by the elements on success; unchanged on
 *   failure.
 * @return OK; kInvalidArgument "data file: element type differs" when the
 *   dataset's element type is not `std::uint64_t`; kShape with the message of
 *   MakeDataset() for invalid extents (an overflowing count included), or
 *   "data file: payload length mismatch" when `bytes` does not hold exactly
 *   the product of the extents elements; kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Status DatasetValues(const Dataset& dataset,
                                   std::vector<std::uint64_t>& values) noexcept;

/**
 * @brief Decodes the `float` elements of `dataset` into `values`, bit for
 *   bit.
 * @param[in] dataset The dataset.
 * @param[out] values Replaced by the elements on success; unchanged on
 *   failure.
 * @return OK; kInvalidArgument "data file: element type differs" when the
 *   dataset's element type is not `float`; kShape with the message of
 *   MakeDataset() for invalid extents (an overflowing count included), or
 *   "data file: payload length mismatch" when `bytes` does not hold exactly
 *   the product of the extents elements; kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Status DatasetValues(const Dataset& dataset,
                                   std::vector<float>& values) noexcept;

/**
 * @brief Decodes the `double` elements of `dataset` into `values`, bit for
 *   bit.
 * @param[in] dataset The dataset.
 * @param[out] values Replaced by the elements on success; unchanged on
 *   failure.
 * @return OK; kInvalidArgument "data file: element type differs" when the
 *   dataset's element type is not `double`; kShape with the message of
 *   MakeDataset() for invalid extents (an overflowing count included), or
 *   "data file: payload length mismatch" when `bytes` does not hold exactly
 *   the product of the extents elements; kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Status DatasetValues(const Dataset& dataset,
                                   std::vector<double>& values) noexcept;

/**
 * @brief Decodes the `Complex<float>` elements of `dataset` into `values`, bit
 * for bit.
 * @param[in] dataset The dataset.
 * @param[out] values Replaced by the elements on success; unchanged on
 *   failure.
 * @return OK; kInvalidArgument "data file: element type differs" when the
 *   dataset's element type is not `Complex<float>`; kShape with the message of
 *   MakeDataset() for invalid extents (an overflowing count included), or
 *   "data file: payload length mismatch" when `bytes` does not hold exactly
 *   the product of the extents elements; kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Status DatasetValues(
    const Dataset& dataset, std::vector<Complex<float>>& values) noexcept;

/**
 * @brief Decodes the `Complex<double>` elements of `dataset` into `values`, bit
 * for bit.
 * @param[in] dataset The dataset.
 * @param[out] values Replaced by the elements on success; unchanged on
 *   failure.
 * @return OK; kInvalidArgument "data file: element type differs" when the
 *   dataset's element type is not `Complex<double>`; kShape with the message of
 *   MakeDataset() for invalid extents (an overflowing count included), or
 *   "data file: payload length mismatch" when `bytes` does not hold exactly
 *   the product of the extents elements; kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Status DatasetValues(
    const Dataset& dataset, std::vector<Complex<double>>& values) noexcept;

/**
 * @brief Encodes `file` in the byte layout of version 1 (see the file
 *   description). The bytes depend only on `file`: no time, host name or
 *   padding enters them.
 * @param[in] file The contents.
 * @return The bytes; kInvalidArgument for a kind, attribute type or element
 *   type outside the enumerators, an invalid name, a repeated attribute or
 *   dataset name, or text outside 0x20 to 0x7E or longer than 65535 bytes;
 *   kShape for invalid extents or a payload whose length is not that of
 *   the product of the extents elements; kOverflow for more than 65535
 *   attributes or datasets or a file longer than `SIZE_MAX`; kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<std::vector<std::byte>> EncodeDataFile(
    const DataFile& file) noexcept;

/**
 * @brief Decodes the bytes of a data file of version 1.
 *
 * Refuses, checking in this order, with these codes and messages:
 *
 * | Code | Message | Condition |
 * |---|---|---|
 * | kEndOfFile | data file: truncated header | fewer than 8 bytes |
 * | kEncoding | data file: bad magic | the first 8 bytes differ |
 * | kEndOfFile | data file: truncated header | fewer than 72 bytes |
 * | kVersion | data file: unsupported version | version other than 1 |
 * | kEncoding | data file: foreign byte order | the mark reads `0x04030201` |
 * | kEncoding | data file: bad byte-order mark | any other mark |
 * | kEncoding | data file: length below minimum | length field below 72 |
 * | kEndOfFile | data file: truncated | length field above the size |
 * | kEncoding | data file: trailing bytes | length field below the size |
 * | kEncoding | data file: checksum mismatch | the trailer differs |
 * | kEncoding | data file: unknown kind | kind outside DataFileKind |
 * | kEncoding | data file: reserved field not zero | |
 * | kEncoding | data file: too many sections | more than 65535 attributes or
 * datasets | | kEncoding | data file: section extends past the body | a field
 * or payload would end after byte length - 32 | | kEncoding | data file:
 * invalid name | name empty, longer than 255 bytes or with another byte | |
 * kEncoding | data file: unknown attribute type | | | kEncoding | data file:
 * invalid text | text longer than 65535 bytes or with a byte outside 0x20 to
 * 0x7E | | kEncoding | data file: duplicate attribute name | | | kEncoding |
 * data file: unknown element type | | | kEncoding | data file: rank above 8 | |
 * | kEncoding | data file: extent out of range | extent above 2^62 |
 * | kEncoding | data file: element count overflows | the product of the
 * extents, or times the element size, exceeds 2^62 | | kEncoding | data file:
 * payload length mismatch | payload length is not count times element size | |
 * kEncoding | data file: duplicate dataset name | | | kEncoding | data file:
 * unused bytes in the body | the sections end before byte length - 32 |
 *
 * The section checks run in file order, field by field. kAllocation is
 * returned when memory runs out.
 * @param[in] bytes The whole file.
 * @return The contents.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<DataFile> DecodeDataFile(
    std::span<const std::byte> bytes) noexcept;

/**
 * @brief Writes `bytes` as the whole file `path`, atomically: they go to a
 *   new file in the same directory, which is flushed to the device
 *   (`fsync`) and then renamed over `path`, and the directory is flushed.
 *
 * Until the rename, `path` keeps its earlier contents (or stays absent);
 * on a failure the temporary file is removed and `path` is unchanged. A
 * `path` that is a symbolic link is replaced by the file; the link's
 * target is not written. The new file is created with mode 0666 less the
 * process's umask.
 * @param[in] path The file; its directory must exist.
 * @param[in] bytes The contents.
 * @return OK; kInvalidArgument for an empty path, one without a file name
 *   or one holding a NUL character; kIo (provider "system", the `errno`
 *   value as native code) when a step fails: before the rename `path` is
 *   unchanged; a failure to flush the directory is reported after the
 *   rename, when `path` already holds `bytes`; kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Status WriteFileAtomically(
    const std::filesystem::path& path,
    std::span<const std::byte> bytes) noexcept;

/**
 * @brief Encodes `file` (EncodeDataFile()) and writes it with
 *   WriteFileAtomically().
 * @param[in] path The file.
 * @param[in] file The contents.
 * @return OK or the failure of either step; nothing is written when the
 *   encoding fails.
 * @ingroup imce_foundation
 */
[[nodiscard]] Status WriteDataFile(const std::filesystem::path& path,
                                   const DataFile& file) noexcept;

/**
 * @brief Reads the whole file `path` (at most `maximum_bytes` bytes) and
 *   decodes it with DecodeDataFile(); the read holds the file and its
 *   decoded contents.
 * @param[in] path The file.
 * @param[in] maximum_bytes The largest file accepted.
 * @return The contents; the failures of imce::ReadTextFile() (kOverflow
 *   for a larger file) and of DecodeDataFile().
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<DataFile> ReadDataFile(const std::filesystem::path& path,
                                            std::size_t maximum_bytes) noexcept;

}  // namespace imce

#endif  // IMCE_FOUNDATION_IO_DATA_CONTAINER_H_
