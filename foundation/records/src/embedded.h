// SPDX-License-Identifier: Apache-2.0
// The files of contracts/schemas/<version>/ built into the library: the
// build writes their bytes into a generated source (see CMakeLists.txt),
// which defines SchemaFiles().
#ifndef IMCE_FOUNDATION_RECORDS_SRC_EMBEDDED_H_
#define IMCE_FOUNDATION_RECORDS_SRC_EMBEDDED_H_

#include <span>
#include <string_view>

namespace imce::internal_foundation_records_embedded {

struct EmbeddedFile {
  std::string_view path;     // the repository path, as in the digest rule
  std::string_view version;  // the directory below contracts/schemas
  std::string_view bytes;    // the content, byte for byte
};

// Every file of every version directory, in the order of their paths.
std::span<const EmbeddedFile> SchemaFiles() noexcept;

}  // namespace imce::internal_foundation_records_embedded

#endif  // IMCE_FOUNDATION_RECORDS_SRC_EMBEDDED_H_
