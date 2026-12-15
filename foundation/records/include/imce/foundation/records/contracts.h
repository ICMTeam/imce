// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief The contracts of ADR 0005 in C++: the versions implemented, their
 *   schema digests, and reading, validating and writing contract
 *   documents (problem specifications, method cards and run records).
 *
 * The schemas are the files of `contracts/schemas/<version>/`, built into
 * the library when it is compiled; ContractSchemas() checks them once with
 * MakeSchemaRegistry(). A contract document is valid when it is readable
 * (ReadRecordText()) and SchemaRegistry::ValidateDocument() reports no
 * violation, as for the reference validator contracts/validator.py.
 * `research/interfaces/records.json` lists ContractVersions() and
 * SchemaDigest() of each.
 *
 * Readers accept every version this build implements; a writer writes only
 * the newest (ADR 0005, Compatibility item 2). At 0.1.0, the first version,
 * there is nothing to migrate.
 *
 * No function throws. Functions that allocate report a failed allocation
 * as ErrorCode::kAllocation.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_RECORDS_CONTRACTS_H_
#define IMCE_FOUNDATION_RECORDS_CONTRACTS_H_

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/records/schema.h"
#include "imce/foundation/records/value.h"

namespace imce {

/**
 * @brief The newest contract version this build implements, the only one
 *   WriteContractDocument() writes.
 * @ingroup imce_foundation
 */
inline constexpr std::string_view kNewestContractVersion = "0.1.0";

/**
 * @brief The three contracts.
 * @ingroup imce_foundation
 */
enum class ContractKind : std::uint8_t {
  kProblemSpecification,  ///< `problem_specification`: a request.
  kMethodCard,  ///< `method_card`: what the catalog knows of a method.
  kRunRecord,   ///< `run_record`: what one request did and concluded.
};

/**
 * @brief The name of a contract, as its documents write it in `contract`.
 * @param[in] kind The contract.
 * @return The name.
 * @ingroup imce_foundation
 */
[[nodiscard]] std::string_view ContractName(ContractKind kind) noexcept;

/**
 * @brief The contract versions this build implements, oldest first.
 * @return The versions (`0.1.0`).
 * @ingroup imce_foundation
 */
[[nodiscard]] std::span<const std::string_view> ContractVersions() noexcept;

/**
 * @brief The schema digest of a version (ADR 0005, Versioning item 4): the
 *   SHA-256, in lower-case hexadecimal, of the sorted lines
 *   `<repository path>\0<SHA-256 of the file>\n`, one per file of
 *   `contracts/schemas/<version>/`, computed from the files built into
 *   the library.
 * @param[in] version The version.
 * @return The digest, kInvalidArgument for a version not in
 *   ContractVersions(), or kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<std::string> SchemaDigest(
    std::string_view version) noexcept;

/**
 * @brief The registry of the schemas of every version in
 *   ContractVersions(), checked once on the first call.
 * @return The registry, valid for the life of the program; kInternal if a
 *   built-in schema is refused (a defect of the build), or kAllocation.
 * @note Thread-safe.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<const SchemaRegistry*> ContractSchemas() noexcept;

/**
 * @brief A valid contract document.
 * @ingroup imce_foundation
 */
struct ContractDocument {
  /// The contract, from `contract`.
  ContractKind kind = ContractKind::kProblemSpecification;
  /// The version, from `version`.
  std::string version;
  /// The document.
  RecordValue value;
};

/**
 * @brief Validates a document and takes it as a contract document.
 * @param[in] value The document, moved from on success.
 * @param[out] violations If not null, set to the violations (empty when the
 *   document is valid).
 * @return The document; kVersion if `contract` names a contract but
 *   `version` is not a version of it in ContractVersions(); kInvalidArgument
 *   for any other violation, with the first as the message
 *   (`<pointer>: <keyword>: <message>`); or the failures of
 *   ContractSchemas() and SchemaRegistry::ValidateDocument().
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<ContractDocument> ValidateContractDocument(
    RecordValue&& value,
    std::vector<RecordViolation>* violations = nullptr) noexcept;

/**
 * @brief Reads and validates a contract document.
 * @param[in] text The text, UTF-8.
 * @param[out] violations If not null, set to the violations (empty when
 *   the text is unreadable or the document valid).
 * @return The document, the failure of ReadRecordText() (kEncoding for
 *   unreadable text), or that of ValidateContractDocument().
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<ContractDocument> ReadContractDocument(
    std::string_view text,
    std::vector<RecordViolation>* violations = nullptr) noexcept;

/**
 * @brief Writes a contract document as canonical text (WriteRecordText()).
 * @param[in] document The document.
 * @return The text; kVersion for a version other than
 *   kNewestContractVersion; kInvalidArgument if the document is not valid
 *   (it may have been built by hand) or its `contract` and `version` are
 *   not `kind` and `version`; or kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<std::string> WriteContractDocument(
    const ContractDocument& document) noexcept;

}  // namespace imce

#endif  // IMCE_FOUNDATION_RECORDS_CONTRACTS_H_
