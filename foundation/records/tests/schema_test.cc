// SPDX-License-Identifier: Apache-2.0
// The validation profile of ADR 0005 (CTX-F-RECORDS A1): on every schema
// case of records_reference.h, generated from contracts/validator.py, the
// registry accepts exactly the schema sets the reference accepts, and
// reports for each instance the same violations (pointer and keyword) as
// the reference; the cases cover every keyword, exact numbers, the pattern
// grammar (with patterns generated at random from it) and the refusals.
#include "imce/foundation/records/schema.h"

#include <pthread.h>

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

// A chain through one applicator keyword: the schema urn:t:chain is
// {"$ref": "#/$defs/h0"}, each hop h<i> leads to h<i+1> through the keyword
// and the last is {"type": "null"}. A validation of the chain's instance
// nests 2 + (sum of the hops' applications) schema applications: the root,
// h0, and per hop the applications from h<i> to h<i+1> (`per`: 1 for a
// plain $ref hop, 2 when the keyword applies the {"$ref"} subschema, 3 for
// not of not). Plain $ref hops first make up the rest, so the chain nests
// exactly `applications`.
struct Applicator {
  const char* name;
  const char* before;  // the hop's text up to the {"$ref"} of the next hop
  const char* after;   // and after it
  int per;
  const char* instance_open;  // one level of the instance per keyword hop
  const char* instance_close;
};

constexpr Applicator kRefHop{"$ref", "", "", 1, "", ""};
constexpr Applicator kApplicators[] = {
    kRefHop,
    {"allOf", R"({"allOf":[)", "]}", 2, "", ""},
    {"anyOf", R"({"anyOf":[)", "]}", 2, "", ""},
    {"oneOf", R"({"oneOf":[)", "]}", 2, "", ""},
    {"not", R"({"not":{"not":)", "}}", 3, "", ""},
    {"if", R"({"if":)", R"(,"then":{}})", 2, "", ""},
    {"properties", R"({"properties":{"a":)", "}}", 2, R"({"a":)", "}"},
    {"items", R"({"items":)", "}", 2, "[", "]"},
    {"then", R"({"if":{},"then":)", "}", 2, "", ""},
    {"else", R"({"if":{"type":"string"},"else":)", "}", 2, "", ""},
    {"contains", R"({"contains":)", "}", 2, "[", "]"},
    {"additionalProperties", R"({"additionalProperties":)", "}", 2, R"({"a":)",
     "}"},
};

struct Chain {
  std::string schemas;
  std::string instance;
};

Chain ChainOf(const Applicator& kind, int applications) {
  const int rest = applications - 2;
  const int hops = rest / kind.per;
  const int pads = rest - (hops * kind.per);
  Chain chain;
  chain.schemas =
      R"([{"$schema":"https://json-schema.org/draft/2020-12/schema",)"
      R"("$id":"urn:t:chain","$ref":"#/$defs/h0","$defs":{)";
  const int total = pads + hops;
  for (int i = 0; i < total; ++i) {
    const Applicator& hop = i < pads ? kRefHop : kind;
    const std::string next =
        R"({"$ref":"#/$defs/h)" + std::to_string(i + 1) + "\"}";
    chain.schemas += "\"h" + std::to_string(i) + "\":";
    chain.schemas += std::string(hop.before) + next + hop.after + ",";
  }
  chain.schemas += "\"h" + std::to_string(total) + R"(":{"type":"null"}}}])";
  for (int i = 0; i < hops; ++i) {
    chain.instance += kind.instance_open;
  }
  chain.instance += "null";
  for (int i = 0; i < hops; ++i) {
    chain.instance += kind.instance_close;
  }
  return chain;
}

// The stack of the thread the limit test validates on: the budget the
// limit must fit in every recorded configuration (schema.h), smaller than
// the default stack of a thread.
constexpr std::size_t kTestStackBytes = std::size_t{2} << 20U;

struct DeepValidation {
  const SchemaRegistry* registry = nullptr;
  const RecordValue* instance = nullptr;
  bool validated = false;
  bool valid = false;
};

void* ValidateDeep(void* argument) {
  auto* job = static_cast<DeepValidation*>(argument);
  const Result<std::vector<RecordViolation>> found =
      job->registry->Validate(*job->instance, "urn:t:chain");
  job->validated = found.ok();
  job->valid = found.ok() && found->empty();
  return nullptr;
}

// The nesting limit, for each schema-applying keyword: a chain of exactly
// kMaxSchemaNesting applications validates on a thread with a
// kTestStackBytes stack; one more application, and a $ref cycle, are
// refused with the limit's name.
TEST(SchemaRegistry, NestingLimitFitsTheStackBudget) {
  EXPECT_EQ(kMaxSchemaNesting, 256);
  for (const Applicator& kind : kApplicators) {
    SCOPED_TRACE(kind.name);
    const Chain at_limit_text = ChainOf(kind, kMaxSchemaNesting);
    const Result<SchemaRegistry> at_limit = RegistryOf(at_limit_text.schemas);
    ASSERT_TRUE(at_limit.ok()) << at_limit.status().message();
    const Result<RecordValue> instance = ReadRecordText(at_limit_text.instance);
    ASSERT_TRUE(instance.ok()) << instance.status().message();
    DeepValidation job{&*at_limit, &*instance};
    // <pthread.h> provides it (glibc defines it in a private header).
    // NOLINTNEXTLINE(misc-include-cleaner)
    pthread_attr_t attributes;
    ASSERT_EQ(pthread_attr_init(&attributes), 0);
    ASSERT_EQ(pthread_attr_setstacksize(&attributes, kTestStackBytes), 0);
    // <pthread.h> provides it (glibc defines it in a private header).
    // NOLINTNEXTLINE(misc-include-cleaner)
    pthread_t thread;
    ASSERT_EQ(pthread_create(&thread, &attributes, &ValidateDeep, &job), 0);
    ASSERT_EQ(pthread_join(thread, nullptr), 0);
    ASSERT_EQ(pthread_attr_destroy(&attributes), 0);
    EXPECT_TRUE(job.validated);
    EXPECT_TRUE(job.valid);

    const Chain beyond_text = ChainOf(kind, kMaxSchemaNesting + 1);
    const Result<SchemaRegistry> beyond = RegistryOf(beyond_text.schemas);
    ASSERT_TRUE(beyond.ok()) << beyond.status().message();
    const Result<RecordValue> beyond_instance =
        ReadRecordText(beyond_text.instance);
    ASSERT_TRUE(beyond_instance.ok());
    const Result<std::vector<RecordViolation>> refused =
        beyond->Validate(*beyond_instance, "urn:t:chain");
    EXPECT_EQ(refused.status().code(), ErrorCode::kInvalidArgument);
    EXPECT_EQ(
        refused.status().message(),
        "validation nests more than kMaxSchemaNesting schema applications");
  }

  const Result<SchemaRegistry> loop = RegistryOf(
      R"([{"$schema":"https://json-schema.org/draft/2020-12/schema",)"
      R"("$id":"urn:t:loop","$ref":"#"}])");
  ASSERT_TRUE(loop.ok());
  const Result<std::vector<RecordViolation>> cycle =
      loop->Validate(RecordValue::Null(), "urn:t:loop");
  EXPECT_EQ(cycle.status().code(), ErrorCode::kInvalidArgument);
  EXPECT_EQ(cycle.status().message(),
            "validation nests more than kMaxSchemaNesting schema applications");
}

// Counted repetition is expanded, within a limit of this implementation
// beyond ADR 0005: the program of a pattern has at most 2^20 instructions.
// Items that match only the empty text are dropped before expansion, so
// repeating them costs nothing (the reference itself does not finish the
// first pattern below in reasonable time). The helper gives 1 for a match,
// 0 for no match, -1 for a schema refused as invalid and -2 or -3 for any
// other failure.
TEST(SchemaRegistry, PatternProgramLimit) {
  const auto search = [](std::string_view pattern, std::string_view text) {
    const std::string schemas =
        R"([{"$schema":"https://json-schema.org/draft/2020-12/schema",)"
        R"("$id":"urn:t:p","pattern":")" +
        std::string(pattern) + R"("}])";
    Result<SchemaRegistry> registry = RegistryOf(schemas);
    if (!registry.ok()) {
      return registry.status().code() == ErrorCode::kInvalidArgument ? -1 : -2;
    }
    Result<RecordValue> instance = MakeRecordString(text);
    if (!instance.ok()) {
      return -3;
    }
    const Result<std::vector<RecordViolation>> found =
        registry->Validate(*instance, "urn:t:p");
    if (!found.ok()) {
      return -3;
    }
    return found->empty() ? 1 : 0;
  };
  EXPECT_EQ(search("((((()){1000}){1000}){1000}){1000}a", "xa"), 1);
  EXPECT_EQ(search("((((()){1000}){1000}){1000}){1000}a", "b"), 0);
  EXPECT_EQ(search("((((a{0}){1000}){1000}){1000})*b", "b"), 1);
  // 500 * 2000 + 1 instructions fit; 1000 * 2000 + 1 do not.
  EXPECT_EQ(search("(a{1000}b{1000}){500}", "ab"), 0);
  EXPECT_EQ(search("(a{1000}b{1000}){1000}", "ab"), -1);
  EXPECT_EQ(search("(()|a{1000}b{100}){1000}", "b"), -1);
}

}  // namespace
}  // namespace imce
