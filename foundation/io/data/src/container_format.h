// SPDX-License-Identifier: Apache-2.0
// Internal constants of the data file layout of version 1 (container.h).
#ifndef IMCE_FOUNDATION_IO_DATA_SRC_CONTAINER_FORMAT_H_
#define IMCE_FOUNDATION_IO_DATA_SRC_CONTAINER_FORMAT_H_

#include <array>
#include <cstddef>
#include <cstdint>

namespace imce::internal_foundation_io_data {

inline constexpr std::array<std::uint8_t, 8> kMagic = {0x89, 0x49, 0x4D, 0x43,
                                                       0x45, 0x0D, 0x0A, 0x1A};
inline constexpr std::uint32_t kVersion = 1;
inline constexpr std::uint32_t kByteOrderMark = 0x01020304U;
inline constexpr std::uint32_t kForeignByteOrderMark = 0x04030201U;
inline constexpr std::size_t kHeaderBytes = 40;
inline constexpr std::size_t kTrailerBytes = 32;
inline constexpr std::size_t kMinimumBytes = kHeaderBytes + kTrailerBytes;
inline constexpr std::size_t kMaximumRank = 8;
inline constexpr std::size_t kMaximumTextBytes = 65535;
inline constexpr std::size_t kMaximumSections = 65535;

}  // namespace imce::internal_foundation_io_data

#endif  // IMCE_FOUNDATION_IO_DATA_SRC_CONTAINER_FORMAT_H_
