// SPDX-License-Identifier: Apache-2.0
// The contract versions this build implements, their schema digests over
// the built-in schema files, the registry of those schemas, and reading,
// validating and writing contract documents.
#include "imce/foundation/records/contracts.h"

#include <algorithm>
#include <array>
#include <exception>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "embedded.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/sha256.h"
#include "imce/foundation/records/schema.h"
#include "imce/foundation/records/value.h"

namespace imce {
namespace internal_foundation_records_contracts {
namespace {

constexpr std::array<std::string_view, 1> kVersions = {"0.1.0"};
constexpr std::string_view kSchemaSuffix = ".schema.json";

bool Implemented(std::string_view version) {
  return std::find(kVersions.begin(), kVersions.end(), version) !=
         kVersions.end();
}

Result<SchemaRegistry> BuildRegistry() {
  std::vector<RecordValue> schemas;
  for (const internal_foundation_records_embedded::EmbeddedFile& file :
       internal_foundation_records_embedded::SchemaFiles()) {
    if (!Implemented(file.version) || !file.path.ends_with(kSchemaSuffix)) {
      continue;
    }
    Result<RecordValue> schema = ReadRecordText(file.bytes);
    if (!schema.ok()) {
      if (schema.status().code() == ErrorCode::kAllocation) {
        return schema.status();
      }
      return Status(ErrorCode::kInternal,
                    std::string(file.path) + ": " +
                        std::string(schema.status().message()));
    }
    schemas.push_back(std::move(*schema));
  }
  Result<SchemaRegistry> registry = MakeSchemaRegistry(std::move(schemas));
  if (!registry.ok() && registry.status().code() != ErrorCode::kAllocation) {
    return Status(ErrorCode::kInternal,
                  "a built-in schema is refused: " +
                      std::string(registry.status().message()));
  }
  return registry;
}

std::string Describe(const RecordViolation& violation) {
  return (violation.pointer.empty() ? std::string("/") : violation.pointer) +
         ": " + violation.keyword + ": " + violation.message;
}

Result<std::string> Write(const ContractDocument& document) {
  if (document.version != kNewestContractVersion) {
    return Status(ErrorCode::kVersion,
                  "a writer writes only the newest contract version");
  }
  const Result<const SchemaRegistry*> registry = ContractSchemas();
  if (!registry.ok()) {
    return registry.status();
  }
  const Result<std::vector<RecordViolation>> found =
      (*registry)->ValidateDocument(document.value);
  if (!found.ok()) {
    return found.status();
  }
  if (!found->empty()) {
    return Status(ErrorCode::kInvalidArgument,
                  "the document is not valid: " + Describe(found->front()));
  }
  const Result<const RecordValue*> contract = document.value.Find("contract");
  const Result<const RecordValue*> version = document.value.Find("version");
  if (*(*contract)->AsString() != ContractName(document.kind) ||
      *(*version)->AsString() != document.version) {
    return Status(ErrorCode::kInvalidArgument,
                  "the document's contract or version differs from its kind "
                  "or version");
  }
  return WriteRecordText(document.value);
}

}  // namespace
}  // namespace internal_foundation_records_contracts

std::string_view ContractName(ContractKind kind) noexcept {
  switch (kind) {
    case ContractKind::kProblemSpecification:
      return "problem_specification";
    case ContractKind::kMethodCard:
      return "method_card";
    case ContractKind::kRunRecord:
      return "run_record";
  }
  return "";
}

std::span<const std::string_view> ContractVersions() noexcept {
  return internal_foundation_records_contracts::kVersions;
}

Result<std::string> SchemaDigest(std::string_view version) noexcept {
  if (!internal_foundation_records_contracts::Implemented(version)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the version is not implemented");
  }
  try {
    std::vector<std::string> lines;
    for (const internal_foundation_records_embedded::EmbeddedFile& file :
         internal_foundation_records_embedded::SchemaFiles()) {
      if (file.version != version) {
        continue;
      }
      const Result<std::string> hex = ToHex(ComputeSha256(file.bytes));
      if (!hex.ok()) {
        return hex.status();
      }
      std::string line(file.path);
      line.push_back('\0');
      line += *hex;
      line.push_back('\n');
      lines.push_back(std::move(line));
    }
    std::sort(lines.begin(), lines.end());
    std::string all;
    for (const std::string& line : lines) {
      all += line;
    }
    return ToHex(ComputeSha256(all));
  } catch (const std::exception&) {
    return Status(ErrorCode::kAllocation, "the digest cannot be allocated");
  }
}

Result<const SchemaRegistry*> ContractSchemas() noexcept {
  // Built once; a failure is kept and reported to every caller.
  static const Result<SchemaRegistry> registry = [] {
    try {
      return internal_foundation_records_contracts::BuildRegistry();
    } catch (const std::exception&) {
      return Result<SchemaRegistry>(Status(
          ErrorCode::kAllocation, "the contract schemas cannot be allocated"));
    }
  }();
  if (!registry.ok()) {
    return registry.status();
  }
  return &*registry;
}

Result<ContractDocument> ValidateContractDocument(
    RecordValue&& value, std::vector<RecordViolation>* violations) noexcept {
  if (violations != nullptr) {
    violations->clear();
  }
  const Result<const SchemaRegistry*> registry = ContractSchemas();
  if (!registry.ok()) {
    return registry.status();
  }
  Result<std::vector<RecordViolation>> found =
      (*registry)->ValidateDocument(value);
  if (!found.ok()) {
    return found.status();
  }
  try {
    if (!found->empty()) {
      const RecordViolation& first = found->front();
      const ErrorCode code =
          first.keyword == "version" && first.pointer == "/version"
              ? ErrorCode::kVersion
              : ErrorCode::kInvalidArgument;
      Status status(code,
                    internal_foundation_records_contracts::Describe(first));
      if (violations != nullptr) {
        *violations = std::move(*found);
      }
      return status;
    }
    // Valid: contract and version are strings naming an implemented
    // version of a known contract.
    ContractDocument document;
    const std::string_view contract = *(*value.Find("contract"))->AsString();
    for (const ContractKind kind :
         {ContractKind::kProblemSpecification, ContractKind::kMethodCard,
          ContractKind::kRunRecord}) {
      if (ContractName(kind) == contract) {
        document.kind = kind;
      }
    }
    document.version = *(*value.Find("version"))->AsString();
    document.value = std::move(value);
    return document;
  } catch (const std::exception&) {
    return Status(ErrorCode::kAllocation, "the document cannot be allocated");
  }
}

Result<ContractDocument> ReadContractDocument(
    std::string_view text, std::vector<RecordViolation>* violations) noexcept {
  // Read first: `text` may view a string of `*violations`.
  Result<RecordValue> value = ReadRecordText(text);
  if (violations != nullptr) {
    violations->clear();
  }
  if (!value.ok()) {
    return value.status();
  }
  return ValidateContractDocument(std::move(*value), violations);
}

Result<std::string> WriteContractDocument(
    const ContractDocument& document) noexcept {
  try {
    return internal_foundation_records_contracts::Write(document);
  } catch (const std::exception&) {
    return Status(ErrorCode::kAllocation, "the text cannot be allocated");
  }
}

}  // namespace imce
