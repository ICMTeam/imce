// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Data files in HDF5: the optional HDF5 provider of foundation.io
 *   (ADR 0016), a second encoder and decoder of DataFile (container.h).
 *
 * Built in with `IMCE_WITH_HDF5=ON` (the serial HDF5 C library, 1.14 or
 * later, found by CMake's FindHDF5; docs/dependencies.json); otherwise
 * every function but Hdf5DataFilesAvailable() returns
 * ErrorCode::kUnavailable "data file: HDF5 is not built in
 * (IMCE_WITH_HDF5)". The IMCE container of container.h is always built
 * and stays the format of the module's other writers; a DataFile written
 * with either encoder and read back with its decoder is the same DataFile.
 *
 * **Layout 1.** The file's root group tracks and indexes the creation
 * order of its links and attributes, and holds:
 * - the attributes `imce:format` (64-bit signed integer, 1) and
 *   `imce:kind` (the DataFileKind), first, then each DataAttribute in
 *   order under its own name, a scalar: an integer as a 64-bit
 *   little-endian signed integer, a real as a 64-bit little-endian IEEE
 *   float (its bits kept), a text as a fixed-length, null-padded ASCII
 *   string of max(length, 1) bytes;
 * - each Dataset in order as a contiguous dataset under its own name, with
 *   the attribute `imce:type` (the ElementType): the integer types as
 *   little-endian integers of their width, the real ones as little-endian
 *   IEEE floats, a complex type as a compound of the members `r` and `i`
 *   of its real type (the h5py convention); the dataspace is scalar for
 *   rank 0 and otherwise has the extents in reverse order, so the
 *   elements, first index fastest in IMCE, keep their byte order.
 * A name outside the DataFile alphabet (`imce:` prefix) cannot collide
 * with an attribute or dataset of the file. Object modification times are
 * not stored.
 *
 * **Reading.** DecodeHdf5DataFile() reads files of layout 1 only. It
 * refuses, as ErrorCode::kEncoding with a message "HDF5 file: <reason>",
 * bytes without the HDF5 signature, a file HDF5 cannot open, a missing or
 * other `imce:format` or an `imce:kind` outside DataFileKind, untracked
 * creation order, a root link that is not a dataset, an attribute or
 * dataset whose type or dataspace is not one of layout 1, an `imce:type`
 * that does not match the dataset's type, a rank above 8, an extent above
 * 2^62, an element count (or that times the element size) above 2^62, a
 * dataset that is not contiguous or whose stored size differs from its
 * element count times the element size, datasets whose element bytes
 * together exceed the file's size (so the decoded data is no larger than
 * the file), a dataset linked twice (two root links to one object), text longer
 * than 65535 bytes or with a byte outside 0x20 to 0x7E, and names the DataFile
 * model refuses. HDF5's own failures are ErrorCode::kProvider (provider
 * "hdf5").
 *
 * @note Not thread-safe: the serial HDF5 library is not (HDF5's own
 *   thread-safe build is not assumed). The functions turn off HDF5's
 *   automatic error printing for the process.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_IO_DATA_HDF5_FILES_H_
#define IMCE_FOUNDATION_IO_DATA_HDF5_FILES_H_

#include <cstddef>
#include <filesystem>
#include <span>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/data/container.h"

namespace imce {

/**
 * @brief Whether this build provides HDF5 data files (`IMCE_WITH_HDF5`).
 * @return True when the HDF5 provider is built in.
 * @ingroup imce_foundation
 */
[[nodiscard]] bool Hdf5DataFilesAvailable() noexcept;

/**
 * @brief Encodes `file` as the bytes of an HDF5 file of layout 1.
 * @param[in] file The contents.
 * @return The bytes; the refusals of EncodeDataFile() for contents the
 *   DataFile model refuses; ErrorCode::kUnsupported "HDF5 file: dataset
 *   name . or .." for a dataset named `.` or `..` (HDF5 path
 *   components); ErrorCode::kProvider when HDF5 fails; kAllocation;
 *   kUnavailable without the provider.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<std::vector<std::byte>> EncodeHdf5DataFile(
    const DataFile& file) noexcept;

/**
 * @brief Decodes the bytes of an HDF5 file of layout 1 (see the file).
 * @param[in] bytes The whole file.
 * @return The contents; the refusals of the file description; kAllocation;
 *   kUnavailable without the provider.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<DataFile> DecodeHdf5DataFile(
    std::span<const std::byte> bytes) noexcept;

/**
 * @brief Encodes `file` (EncodeHdf5DataFile()) and writes it with
 *   WriteFileAtomically().
 * @param[in] path The file.
 * @param[in] file The contents.
 * @return OK or the failure of either step; nothing is written when the
 *   encoding fails.
 * @ingroup imce_foundation
 */
[[nodiscard]] Status WriteHdf5DataFile(const std::filesystem::path& path,
                                       const DataFile& file) noexcept;

/**
 * @brief Reads the whole file `path` (at most `maximum_bytes` bytes) and
 *   decodes it with DecodeHdf5DataFile().
 * @param[in] path The file.
 * @param[in] maximum_bytes The largest file accepted.
 * @return The contents; the failures of imce::ReadTextFile() (kOverflow
 *   for a larger file) and of DecodeHdf5DataFile(); kUnavailable without
 *   the provider (the file is not read).
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<DataFile> ReadHdf5DataFile(
    const std::filesystem::path& path, std::size_t maximum_bytes) noexcept;

}  // namespace imce

#endif  // IMCE_FOUNDATION_IO_DATA_HDF5_FILES_H_
