// SPDX-License-Identifier: Apache-2.0
// The contracts in C++ (CTX-F-RECORDS A1 and A2). A1: every fixture of
// contracts/fixtures/ is valid in C++ exactly when it is valid for the
// reference validator, with the same violations, and each invalid fixture
// is refused with the pointer and keyword (and dispatch result) that
// invalid/expectations.json states; so are 2240 mutations of the valid
// fixtures, whose violations records_reference.h holds as the reference
// reports them. A2: research/interfaces/records.json lists the versions
// ContractVersions() names and, by version, the schema digest
// SchemaDigest() computes from the built-in schema files, which equals the
// digest of research/interfaces/contracts.json.
#include "imce/foundation/records/contracts.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "gtest/gtest.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/records/schema.h"
#include "imce/foundation/records/value.h"
#include "records_reference.h"
#include "test_support.h"

namespace imce {
namespace {

using records_reference::kDocumentCases;
using records_test::ApplyPatch;
using records_test::RepositoryFile;
using records_test::ViolationsText;

Result<RecordValue> RepositoryJson(std::string_view relative) {
  const Result<std::string> text = RepositoryFile(relative);
  if (!text.ok()) {
    return text.status();
  }
  return ReadRecordText(*text);
}

TEST(Contracts, VersionsAndDigestsMatchTheInterfaceFiles) {
  ASSERT_EQ(ContractVersions().size(), 1U);
  EXPECT_EQ(ContractVersions()[0], "0.1.0");
  EXPECT_EQ(kNewestContractVersion, ContractVersions().back());
  const Result<RecordValue> records =
      RepositoryJson("research/interfaces/records.json");
  const Result<RecordValue> contracts =
      RepositoryJson("research/interfaces/contracts.json");
  ASSERT_TRUE(records.ok());
  ASSERT_TRUE(contracts.ok());
  const RecordValue& versions = **records->Find("contract_versions");
  const RecordValue& digests = **records->Find("schema_sha256");
  ASSERT_EQ(versions.size(), ContractVersions().size());
  ASSERT_EQ(digests.size(), ContractVersions().size());
  for (std::size_t i = 0; i < versions.size(); ++i) {
    const std::string_view version = *(*versions.At(i))->AsString();
    EXPECT_EQ(version, ContractVersions()[i]);
    const Result<std::string> digest = SchemaDigest(version);
    ASSERT_TRUE(digest.ok());
    EXPECT_EQ(*(*digests.Find(version))->AsString(), *digest);
  }
  // The digest stated by the contracts (ADR 0005, Versioning item 4).
  EXPECT_EQ(*(*contracts->Find("version"))->AsString(), "0.1.0");
  EXPECT_EQ(*(*contracts->Find("schema_sha256"))->AsString(),
            *SchemaDigest("0.1.0"));
  EXPECT_EQ(*SchemaDigest("0.1.0"),
            "70031ae0e8004d6bbbae041a7ade3bca87af6ab7504d4058188a41bb9f1aa37f");
  EXPECT_EQ(SchemaDigest("0.2.0").status().code(), ErrorCode::kInvalidArgument);
  EXPECT_EQ(ContractName(ContractKind::kProblemSpecification),
            "problem_specification");
  EXPECT_EQ(ContractName(ContractKind::kMethodCard), "method_card");
  EXPECT_EQ(ContractName(ContractKind::kRunRecord), "run_record");
}

// Every fixture and every mutation: the same violations as the reference.
TEST(Contracts, DocumentsAgreeWithTheReferenceValidator) {
  const Result<const SchemaRegistry*> registry = ContractSchemas();
  ASSERT_TRUE(registry.ok()) << registry.status().message();
  std::map<std::string, RecordValue, std::less<>> fixtures;
  int fixtures_valid = 0;
  int fixtures_invalid = 0;
  int mutations_valid = 0;
  int mutations_invalid = 0;
  for (const records_reference::DocumentCase& document_case : kDocumentCases) {
    auto found = fixtures.find(document_case.fixture);
    if (found == fixtures.end()) {
      Result<RecordValue> fixture = RepositoryJson(document_case.fixture);
      ASSERT_TRUE(fixture.ok()) << document_case.fixture;
      found =
          fixtures
              .emplace(std::string(document_case.fixture), std::move(*fixture))
              .first;
    }
    const Result<RecordValue> document =
        ApplyPatch(found->second, document_case.patch);
    ASSERT_TRUE(document.ok()) << document_case.patch;
    const Result<std::vector<RecordViolation>> violations =
        (*registry)->ValidateDocument(*document);
    ASSERT_TRUE(violations.ok());
    EXPECT_EQ(ViolationsText(*violations), document_case.violations)
        << document_case.fixture << " " << document_case.patch;
    const bool mutation = document_case.patch != "[]";
    if (violations->empty()) {
      ++(mutation ? mutations_valid : fixtures_valid);
    } else {
      ++(mutation ? mutations_invalid : fixtures_invalid);
    }
  }
  std::printf(
      "fixtures: %d valid, %d invalid; mutations: %d valid, %d "
      "invalid\n",
      fixtures_valid, fixtures_invalid, mutations_valid, mutations_invalid);
  EXPECT_EQ(fixtures_valid, 14);
  EXPECT_EQ(fixtures_invalid, 50);
  EXPECT_GT(mutations_valid, 200);
  EXPECT_GT(mutations_invalid, 1500);
}

// The conformance set of ADR 0005, as contracts/tests/test_contracts.py
// checks it: the 0.1.0 schema of each invalid fixture's contract, applied
// directly, reports the pointer and keyword invalid/expectations.json
// states; reading the fixture refuses it with that violation too, or with
// exactly the stated dispatch violation; each valid fixture is read,
// written canonically and read back equal.
TEST(Contracts, ConformanceSet) {
  const Result<RecordValue> expectations =
      RepositoryJson("contracts/fixtures/0.1.0/invalid/expectations.json");
  ASSERT_TRUE(expectations.ok());
  ASSERT_EQ(expectations->size(), 50U);
  for (std::size_t i = 0; i < expectations->size(); ++i) {
    const std::string name(*expectations->KeyAt(i));
    const RecordValue& expected = **expectations->At(i);
    const Result<std::string> text =
        RepositoryFile("contracts/fixtures/0.1.0/invalid/" + name);
    ASSERT_TRUE(text.ok()) << name;
    const std::string_view pointer = *(*expected.Find("pointer"))->AsString();
    const std::string_view keyword = *(*expected.Find("keyword"))->AsString();
    // Whether the exact (pointer, keyword) pair is among the violations.
    const auto has_expected = [&](const std::vector<RecordViolation>& found) {
      return std::ranges::any_of(found, [&](const RecordViolation& v) {
        return v.pointer == pointer && v.keyword == keyword;
      });
    };
    const Result<RecordValue> value = ReadRecordText(*text);
    ASSERT_TRUE(value.ok()) << name;
    const std::string uri =
        "urn:imce:contract:" + name.substr(0, name.find('/')) + ":0.1.0";
    const Result<std::vector<RecordViolation>> direct =
        (*ContractSchemas())->Validate(*value, uri);
    ASSERT_TRUE(direct.ok()) << name;
    EXPECT_TRUE(has_expected(*direct)) << name << "\n"
                                       << ViolationsText(*direct);
    std::vector<RecordViolation> violations;
    const Result<ContractDocument> document =
        ReadContractDocument(*text, &violations);
    ASSERT_FALSE(document.ok()) << name;
    const Result<const RecordValue*> dispatch = expected.Find("dispatch");
    if (dispatch.ok()) {
      const std::string dispatch_line =
          std::string(*(*(*dispatch)->Find("pointer"))->AsString()) + "\t" +
          std::string(*(*(*dispatch)->Find("keyword"))->AsString()) + "\n";
      EXPECT_EQ(ViolationsText(violations), dispatch_line) << name;
      EXPECT_EQ(document.status().code(), ErrorCode::kVersion) << name;
    } else {
      EXPECT_TRUE(has_expected(violations)) << name << "\n"
                                            << ViolationsText(violations);
      EXPECT_EQ(document.status().code(), ErrorCode::kInvalidArgument) << name;
    }
  }
  const std::map<std::string_view, ContractKind> kinds = {
      {"problem_specification", ContractKind::kProblemSpecification},
      {"method_card", ContractKind::kMethodCard},
      {"run_record", ContractKind::kRunRecord}};
  int valid = 0;
  for (const records_reference::DocumentCase& document_case : kDocumentCases) {
    const std::string_view fixture = document_case.fixture;
    if (document_case.patch != "[]" ||
        fixture.find("/valid/") == std::string_view::npos) {
      continue;
    }
    const Result<std::string> text = RepositoryFile(fixture);
    ASSERT_TRUE(text.ok());
    std::vector<RecordViolation> violations;
    const Result<ContractDocument> document =
        ReadContractDocument(*text, &violations);
    ASSERT_TRUE(document.ok()) << fixture << " " << document.status().message();
    EXPECT_TRUE(violations.empty());
    const std::string_view directory = fixture.substr(0, fixture.rfind('/'));
    EXPECT_EQ(document->kind,
              kinds.at(directory.substr(directory.rfind('/') + 1)));
    EXPECT_EQ(document->version, "0.1.0");
    const Result<std::string> written = WriteContractDocument(*document);
    ASSERT_TRUE(written.ok()) << written.status().message();
    const Result<ContractDocument> again = ReadContractDocument(*written);
    ASSERT_TRUE(again.ok());
    EXPECT_TRUE(again->value.Equals(document->value));
    EXPECT_EQ(*WriteContractDocument(*again), *written);
    ++valid;
  }
  EXPECT_EQ(valid, 14);
}

TEST(Contracts, ReadingAndWritingRefusals) {
  std::vector<RecordViolation> violations;
  EXPECT_EQ(ReadContractDocument("{", &violations).status().code(),
            ErrorCode::kEncoding);
  EXPECT_TRUE(violations.empty());
  EXPECT_EQ(ReadContractDocument("[]", &violations).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(ViolationsText(violations), "\ttype\n");
  // The text may view a string of the output: it is read before the
  // output is cleared (a long text, outside any small-string buffer).
  violations.front().message = "[" + std::string(100, ' ') + "]";
  EXPECT_EQ(ReadContractDocument(violations.front().message, &violations)
                .status()
                .code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(ViolationsText(violations), "\ttype\n");
  EXPECT_EQ(
      ReadContractDocument(R"({"contract":"x"})", &violations).status().code(),
      ErrorCode::kInvalidArgument);
  EXPECT_EQ(ViolationsText(violations), "/contract\tcontract\n");
  EXPECT_EQ(ReadContractDocument(R"({"contract":"method_card","version":1})",
                                 &violations)
                .status()
                .code(),
            ErrorCode::kVersion);
  EXPECT_EQ(ViolationsText(violations), "/version\tversion\n");

  // Writing: the newest version only, valid documents only, and a kind and
  // version that agree with the document.
  const Result<std::string> text = RepositoryFile(
      "contracts/fixtures/0.1.0/valid/method_card/forward_euler.json");
  ASSERT_TRUE(text.ok());
  Result<ContractDocument> document = ReadContractDocument(*text);
  ASSERT_TRUE(document.ok());
  document->kind = ContractKind::kRunRecord;
  EXPECT_EQ(WriteContractDocument(*document).status().code(),
            ErrorCode::kInvalidArgument);
  document->kind = ContractKind::kMethodCard;
  document->version = "0.0.9";
  EXPECT_EQ(WriteContractDocument(*document).status().code(),
            ErrorCode::kVersion);
  ContractDocument empty;
  empty.version = std::string(kNewestContractVersion);
  EXPECT_EQ(WriteContractDocument(empty).status().code(),
            ErrorCode::kInvalidArgument);
  // ValidateContractDocument takes the value only when it is valid.
  Result<RecordValue> value = ReadRecordText(*text);
  ASSERT_TRUE(value.ok());
  Result<ContractDocument> taken = ValidateContractDocument(std::move(*value));
  ASSERT_TRUE(taken.ok());
  EXPECT_EQ(taken->kind, ContractKind::kMethodCard);
}

}  // namespace
}  // namespace imce
