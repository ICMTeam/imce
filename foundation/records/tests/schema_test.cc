// SPDX-License-Identifier: Apache-2.0
// The validation profile of ADR 0005 (CTX-F-RECORDS A1): on every schema
// case of records_reference.h, generated from contracts/validator.py, the
// registry accepts exactly the schema sets the reference accepts, and
// reports for each instance the same violations (pointer and keyword) as
// the reference; the cases cover every keyword, exact numbers, the pattern
// grammar (with patterns generated at random from it) and the refusals.
#include "imce/foundation/records/schema.h"

#include <cstddef>
#include <cstdio>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "gtest/gtest.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/records/value.h"
#include "records_reference.h"
#include "test_support.h"

namespace imce {
namespace {

using records_reference::kInstanceCases;
using records_reference::kSchemaCases;
using records_test::ViolationsText;

Result<SchemaRegistry> RegistryOf(std::string_view schemas_text) {
  const Result<RecordValue> list = ReadRecordText(schemas_text);
  if (!list.ok()) {
    return list.status();
  }
  std::vector<RecordValue> schemas;
  for (std::size_t i = 0; i < list->size(); ++i) {
    Result<RecordValue> schema = CloneRecordValue(**list->At(i));
    if (!schema.ok()) {
      return schema.status();
    }
    schemas.push_back(std::move(*schema));
  }
  return MakeSchemaRegistry(std::move(schemas));
}

TEST(SchemaRegistry, AgreesWithTheReferenceValidator) {
  std::vector<Result<SchemaRegistry>> registries;
  int accepted = 0;
  for (const records_reference::SchemaCase& schema_case : kSchemaCases) {
    Result<SchemaRegistry> registry = RegistryOf(schema_case.schemas);
    EXPECT_EQ(registry.ok(), schema_case.accepted) << schema_case.schemas;
    if (!registry.ok()) {
      EXPECT_EQ(registry.status().code(), ErrorCode::kInvalidArgument)
          << schema_case.schemas;
    } else {
      ++accepted;
      EXPECT_TRUE(registry->Contains(schema_case.uri));
    }
    registries.push_back(std::move(registry));
  }
  int valid = 0;
  int invalid = 0;
  for (const records_reference::InstanceCase& instance_case : kInstanceCases) {
    const Result<SchemaRegistry>& registry =
        registries[static_cast<std::size_t>(instance_case.schema_case)];
    ASSERT_TRUE(registry.ok());
    const Result<RecordValue> instance = ReadRecordText(instance_case.instance);
    ASSERT_TRUE(instance.ok()) << instance_case.instance;
    const Result<std::vector<RecordViolation>> found = registry->Validate(
        *instance, kSchemaCases[instance_case.schema_case].uri);
    ASSERT_TRUE(found.ok()) << found.status().message();
    EXPECT_EQ(ViolationsText(*found), instance_case.violations)
        << kSchemaCases[instance_case.schema_case].schemas << "\n"
        << instance_case.instance;
    ++(found->empty() ? valid : invalid);
  }
  std::printf(
      "schema sets: %d accepted, %zu refused; instances: %d valid, "
      "%d invalid\n",
      accepted, std::size(kSchemaCases) - accepted, valid, invalid);
  EXPECT_GT(valid, 1000);
  EXPECT_GT(invalid, 1000);
}

TEST(SchemaRegistry, RefusalsAndLimits) {
  Result<SchemaRegistry> registry = RegistryOf(
      R"([{"$schema":"https://json-schema.org/draft/2020-12/schema",)"
      R"("$id":"urn:t:loop","$defs":{"a":{"type":"string"}},"$ref":"#"}])");
  ASSERT_TRUE(registry.ok());
  // A $ref cycle that never moves into the instance.
  const Result<std::vector<RecordViolation>> loop =
      registry->Validate(RecordValue::Null(), "urn:t:loop");
  EXPECT_EQ(loop.status().code(), ErrorCode::kInvalidArgument);
  // A fragment naming a checked location; unknown $id and locations.
  EXPECT_TRUE(
      registry->Validate(RecordValue::Null(), "urn:t:loop#/$defs/a").ok());
  EXPECT_EQ(
      registry->Validate(RecordValue::Null(), "urn:t:none").status().code(),
      ErrorCode::kInvalidArgument);
  EXPECT_EQ(registry->Validate(RecordValue::Null(), "urn:t:loop#/$defs/b")
                .status()
                .code(),
            ErrorCode::kInvalidArgument);
  EXPECT_FALSE(registry->Contains("urn:t:none"));
  // A moved-from registry.
  SchemaRegistry moved = std::move(*registry);
  EXPECT_TRUE(moved.Contains("urn:t:loop"));
  EXPECT_FALSE(
      registry->Contains("urn:t:loop"));  // NOLINT(bugprone-use-after-move)
  EXPECT_EQ(
      registry->Validate(RecordValue::Null(), "urn:t:loop").status().code(),
      ErrorCode::kInvalidState);
  // An empty set of schemas is a registry with nothing in it.
  std::vector<RecordValue> none;
  Result<SchemaRegistry> empty = MakeSchemaRegistry(std::move(none));
  ASSERT_TRUE(empty.ok());
  const Result<std::vector<RecordViolation>> document =
      empty->ValidateDocument(*MakeRecordObject());
  ASSERT_TRUE(document.ok());
  EXPECT_EQ(ViolationsText(*document), "/contract\tcontract\n");
}

}  // namespace
}  // namespace imce
