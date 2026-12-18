// SPDX-License-Identifier: Apache-2.0
// engine.catalog against the method card fixtures of contract 0.1.0
// (contracts/fixtures/0.1.0, CTX-CONTRACTS). Each valid card is accepted
// with the fields read from its file by foundation.io's reader; each
// invalid card is refused with the field-level reason (pointer and keyword)
// that contracts/fixtures/0.1.0/invalid/expectations.json states for it,
// which the reference validator contracts/validator.py checks.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "catalog_test_util.h"
#include "gtest/gtest.h"
#include "imce/engine/catalog/catalog.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/json.h"
#include "imce/foundation/records/schema.h"

namespace imce {
namespace {

using internal_engine_catalog_test::Element;
using internal_engine_catalog_test::Has;
using internal_engine_catalog_test::Member;
using internal_engine_catalog_test::Number;
using internal_engine_catalog_test::ReadJson;
using internal_engine_catalog_test::ReadText;
using internal_engine_catalog_test::ReasonsOf;
using internal_engine_catalog_test::Repository;
using internal_engine_catalog_test::Text;

constexpr std::string_view kValid =
    "contracts/fixtures/0.1.0/valid/method_card";
constexpr std::string_view kInvalid = "contracts/fixtures/0.1.0/invalid";

std::vector<std::filesystem::path> JsonFiles(std::string_view directory) {
  std::vector<std::filesystem::path> files;
  std::error_code error;
  for (const std::filesystem::directory_entry& entry :
       std::filesystem::directory_iterator(Repository(directory), error)) {
    if (entry.path().extension() == ".json") {
      files.push_back(entry.path());
    }
  }
  EXPECT_FALSE(error) << error.message();
  std::sort(files.begin(), files.end());
  return files;
}

std::uint64_t Count(const Json& value) {
  const Result<std::uint64_t> count = value.AsUint64();
  EXPECT_TRUE(count.ok());
  return count.ok() ? *count : 0;
}

std::vector<std::string> Strings(const Json& array) {
  std::vector<std::string> out;
  out.reserve(array.size());
  for (std::size_t i = 0; i < array.size(); ++i) {
    out.push_back(Text(Element(array, i)));
  }
  return out;
}

PredicateRelation RelationOf(const std::string& name) {
  if (name == "lt") {
    return PredicateRelation::kLt;
  }
  if (name == "le") {
    return PredicateRelation::kLe;
  }
  if (name == "ge") {
    return PredicateRelation::kGe;
  }
  EXPECT_EQ(name, "gt");
  return PredicateRelation::kGt;
}

TEST(CatalogFixtures, ValidCardsAreAcceptedWithTheirFields) {
  const std::vector<std::filesystem::path> files = JsonFiles(kValid);
  ASSERT_EQ(files.size(), 3U);
  for (const std::filesystem::path& file : files) {
    SCOPED_TRACE(file.filename().string());
    const Json json = ReadJson(file);
    std::vector<RecordViolation> violations;
    const Result<MethodCard> card = ReadMethodCard(ReadText(file), &violations);
    ASSERT_TRUE(card.ok()) << card.status().message();
    EXPECT_TRUE(violations.empty());
    EXPECT_EQ(card->version, Text(Member(json, "version")));
    EXPECT_EQ(card->id, Text(Member(json, "id")));
    EXPECT_EQ(card->name, Text(Member(json, "name")));
    EXPECT_EQ(card->models, Strings(Member(json, "models")));
    EXPECT_EQ(card->devices, Strings(Member(json, "devices")));
    EXPECT_EQ(card->implicit, Text(Member(json, "scheme")) == "implicit");
    EXPECT_EQ(card->order, Count(Member(json, "order")));
    const Json& stability = Member(json, "stability");
    if (Text(Member(stability, "kind")) == "conditional") {
      ASSERT_TRUE(card->max_step_over_scale.has_value());
      EXPECT_EQ(*card->max_step_over_scale,
                Number(Member(stability, "max_step_over_scale")));
    } else {
      EXPECT_FALSE(card->max_step_over_scale.has_value());
    }
    if (Has(json, "step_control")) {
      ASSERT_TRUE(card->embedded_order.has_value());
      EXPECT_EQ(*card->embedded_order,
                Count(Member(Member(json, "step_control"), "embedded_order")));
    } else {
      EXPECT_FALSE(card->embedded_order.has_value());
    }
    const Json& work = Member(json, "work_per_step");
    EXPECT_EQ(card->work_per_step.rhs_evaluations,
              Count(Member(work, "rhs_evaluations")));
    EXPECT_EQ(card->work_per_step.jacobian_evaluations,
              Count(Member(work, "jacobian_evaluations")));
    EXPECT_EQ(card->work_per_step.nonlinear_solves,
              Count(Member(work, "nonlinear_solves")));
    const Json& estimators = Member(json, "estimators");
    ASSERT_EQ(card->estimators.size(), estimators.size());
    for (std::size_t k = 0; k < estimators.size(); ++k) {
      const Json& estimator = Element(estimators, k);
      const CardEstimator& got = card->estimators[k];
      EXPECT_EQ(got.id, Text(Member(estimator, "id")));
      EXPECT_EQ(got.evidence_class, Text(Member(estimator, "evidence_class")));
      EXPECT_EQ(got.safety_factor, Number(Member(estimator, "safety_factor")));
      const Json& conditions = Member(estimator, "applicability");
      ASSERT_EQ(got.applicability.size(), conditions.size());
      for (std::size_t j = 0; j < conditions.size(); ++j) {
        const Json& condition = Element(conditions, j);
        const CardPredicate& predicate = got.applicability[j];
        EXPECT_EQ(predicate.id, Text(Member(condition, "id")));
        EXPECT_EQ(predicate.quantity,
                  Text(Member(condition, "quantity")) == "steps"
                      ? PredicateQuantity::kSteps
                      : PredicateQuantity::kStepOverScale);
        const std::string relation = Text(Member(condition, "relation"));
        EXPECT_EQ(predicate.relation, RelationOf(relation));
        EXPECT_EQ(predicate.value, Number(Member(condition, "value")));
      }
    }
  }
}

TEST(CatalogFixtures, InvalidCardsAreRefusedWithTheirFieldLevelReason) {
  const Json expectations =
      ReadJson(Repository(std::string(kInvalid) + "/expectations.json"));
  const std::vector<std::filesystem::path> files =
      JsonFiles(std::string(kInvalid) + "/method_card");
  ASSERT_EQ(files.size(), 10U);
  for (const std::filesystem::path& file : files) {
    const std::string key = "method_card/" + file.filename().string();
    SCOPED_TRACE(key);
    const Json& expected = Member(expectations, key);
    ASSERT_FALSE(Has(expected, "dispatch"));
    std::vector<RecordViolation> violations;
    const Result<MethodCard> card = ReadMethodCard(ReadText(file), &violations);
    ASSERT_FALSE(card.ok());
    EXPECT_EQ(card.status().code(), ErrorCode::kInvalidArgument);
    EXPECT_EQ(ReasonsOf(violations)
                  .count({Text(Member(expected, "pointer")),
                          Text(Member(expected, "keyword"))}),
              1U);
  }
}

TEST(CatalogFixtures, ARequestIsNotACard) {
  std::vector<RecordViolation> violations;
  const Result<MethodCard> card =
      ReadMethodCard(ReadText(Repository(
                         "contracts/fixtures/0.1.0/valid/problem_specification/"
                         "A-endpoint-eps0.01.json")),
                     &violations);
  ASSERT_FALSE(card.ok());
  EXPECT_EQ(card.status().code(), ErrorCode::kInvalidArgument);
  ASSERT_EQ(violations.size(), 1U);
  EXPECT_EQ(violations[0].pointer, "/contract");
  EXPECT_EQ(violations[0].keyword, "const");
}

TEST(CatalogFixtures, AnUnknownVersionIsRefusedAsAVersion) {
  std::string text =
      ReadText(Repository(std::string(kValid) + "/backward_euler.json"));
  text = internal_engine_catalog_test::Replace(text, R"("version": "0.1.0")",
                                               R"("version": "0.2.0")");
  std::vector<RecordViolation> violations;
  const Result<MethodCard> card = ReadMethodCard(text, &violations);
  ASSERT_FALSE(card.ok());
  EXPECT_EQ(card.status().code(), ErrorCode::kVersion);
  EXPECT_EQ(ReasonsOf(violations).count({"/version", "version"}), 1U);
}

}  // namespace
}  // namespace imce
