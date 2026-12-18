// SPDX-License-Identifier: Apache-2.0
// engine.catalog: the semantic rules of a method card (numbers usable as
// doubles and counts, unique estimator and condition ids, an embedded
// order different from the order) on schema-valid cards written here by
// hand, each row with the exact set of field-level reasons; and loading a
// catalog directory (file selection and order, duplicate ids, a refused
// card, an empty or missing directory).
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "catalog_test_util.h"
#include "gtest/gtest.h"
#include "imce/engine/catalog/catalog.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/file.h"
#include "imce/foundation/records/schema.h"

namespace imce {
namespace {

using internal_engine_catalog_test::ReadText;
using internal_engine_catalog_test::Reasons;
using internal_engine_catalog_test::ReasonsOf;
using internal_engine_catalog_test::Replace;
using internal_engine_catalog_test::Repository;

// A schema-valid card with step control, two conditions and two
// estimators.
constexpr std::string_view kBase = R"({
  "contract": "method_card", "version": "0.1.0", "id": "test.card",
  "name": "Test card", "family": "ode", "models": ["relaxation"],
  "scheme": "explicit", "order": 2,
  "stability": {"kind": "conditional", "max_step_over_scale": 2.0},
  "step_control": {"kind": "embedded_difference", "embedded_order": 1,
                   "use": "local_step_control"},
  "work_per_step": {"rhs_evaluations": 2, "jacobian_evaluations": 0,
                    "nonlinear_solves": 0},
  "estimators": [
    {"id": "global_step_doubling", "evidence_class": "Posterior estimate",
     "acts_on": "observation_operator", "safety_factor": 1.5,
     "applicability": [
       {"id": "stable", "quantity": "step_over_scale", "relation": "le",
        "value": 2.0},
       {"id": "two", "quantity": "steps", "relation": "ge", "value": 2}]},
    {"id": "global_step_doubling", "evidence_class": "Certified bound",
     "acts_on": "observation_operator", "safety_factor": 1,
     "applicability": [
       {"id": "one", "quantity": "steps", "relation": "ge", "value": 1}]}
  ],
  "devices": ["cpu"]
})";

struct Edit {
  std::string_view from;
  std::string_view to;
};

struct Row {
  std::string_view name;
  std::vector<Edit> edits;
  Reasons expected;
};

std::string Apply(const std::vector<Edit>& edits) {
  std::string text(kBase);
  for (const Edit& edit : edits) {
    text = Replace(text, edit.from, edit.to);
  }
  return text;
}

TEST(CatalogCard, EachRowIsRefusedWithExactlyItsReasons) {
  const std::vector<Row> rows = {
      {"repeated estimator id (the schema allows one estimator id)",
       {},
       {{"/estimators/1/id", "unique"}}},
      {"repeated condition id",
       {{R"("id": "two")", R"("id": "stable")"}},
       {{"/estimators/1/id", "unique"},
        {"/estimators/0/applicability/1/id", "unique"}}},
      {"embedded order equals the order",
       {{R"("embedded_order": 1)", R"("embedded_order": 2)"}},
       {{"/estimators/1/id", "unique"},
        {"/step_control/embedded_order", "differs_from_order"}}},
      {"stability limit overflows",
       {{R"("max_step_over_scale": 2.0)", R"("max_step_over_scale": 1e400)"}},
       {{"/estimators/1/id", "unique"},
        {"/stability/max_step_over_scale", "representable"}}},
      {"stability limit underflows",
       {{R"("max_step_over_scale": 2.0)", R"("max_step_over_scale": 1e-400)"}},
       {{"/estimators/1/id", "unique"},
        {"/stability/max_step_over_scale", "representable"}}},
      {"condition value overflows",
       {{R"("value": 2.0})", R"("value": -1e400})"}},
       {{"/estimators/1/id", "unique"},
        {"/estimators/0/applicability/0/value", "representable"}}},
      {"safety factor overflows",
       {{R"("safety_factor": 1.5)", R"("safety_factor": 1e400)"}},
       {{"/estimators/1/id", "unique"},
        {"/estimators/0/safety_factor", "representable"}}},
      {"order above 2^64 - 1",
       {{R"("order": 2)", R"("order": 18446744073709551616)"}},
       {{"/estimators/1/id", "unique"}, {"/order", "representable"}}},
      {"work above 2^64 - 1",
       {{R"("rhs_evaluations": 2)", R"("rhs_evaluations": 1e30)"}},
       {{"/estimators/1/id", "unique"},
        {"/work_per_step/rhs_evaluations", "representable"}}},
  };
  for (const Row& row : rows) {
    SCOPED_TRACE(std::string(row.name));
    std::vector<RecordViolation> violations;
    violations.emplace_back("/stale", "stale", "set before the call");
    const Result<MethodCard> card =
        ReadMethodCard(Apply(row.edits), &violations);
    EXPECT_EQ(ReasonsOf(violations), row.expected);
    ASSERT_FALSE(card.ok());
    EXPECT_EQ(card.status().code(), ErrorCode::kInvalidArgument);
  }
}

// The base without its repeated estimator id: the second estimator renamed
// is outside the schema's enumeration, so it is removed instead.
std::string Accepted() {
  return Replace(std::string(kBase),
                 R"(,
    {"id": "global_step_doubling", "evidence_class": "Certified bound",
     "acts_on": "observation_operator", "safety_factor": 1,
     "applicability": [
       {"id": "one", "quantity": "steps", "relation": "ge", "value": 1}]})",
                 "");
}

TEST(CatalogCard, AcceptsTheBaseWithOneEstimator) {
  std::vector<RecordViolation> violations;
  const Result<MethodCard> card = ReadMethodCard(Accepted(), &violations);
  ASSERT_TRUE(card.ok()) << card.status().message();
  EXPECT_TRUE(violations.empty());
  EXPECT_EQ(card->order, 2U);
  EXPECT_EQ(card->embedded_order, std::uint64_t{1});
  EXPECT_EQ(card->estimators.size(), 1U);
  EXPECT_EQ(card->estimators[0].safety_factor, 1.5);
  // Without the violations output.
  EXPECT_TRUE(ReadMethodCard(Accepted()).ok());
  EXPECT_EQ(ReadMethodCard(kBase).status().code(), ErrorCode::kInvalidArgument);
}

TEST(CatalogCard, UnreadableTextIsRefusedAsUnreadable) {
  std::vector<RecordViolation> violations;
  const Result<MethodCard> card = ReadMethodCard("[1,", &violations);
  ASSERT_FALSE(card.ok());
  EXPECT_EQ(card.status().code(), ErrorCode::kEncoding);
  EXPECT_EQ(ReasonsOf(violations), (Reasons{{"", "readable"}}));
}

// A fresh directory below the build tree's temporary directory.
class CatalogDirectory : public ::testing::Test {
 protected:
  void SetUp() override {
    const ::testing::TestInfo* info =
        ::testing::UnitTest::GetInstance()->current_test_info();
    // Unique per run: concurrent test runs do not share it.
    directory_ =
        std::filesystem::temp_directory_path() /
        (std::string("imce-catalog-") + info->name() + "-" +
         std::to_string(
             std::chrono::steady_clock::now().time_since_epoch().count()));
    std::error_code error;
    std::filesystem::remove_all(directory_, error);
    ASSERT_TRUE(std::filesystem::create_directories(directory_, error))
        << error.message();
  }
  void TearDown() override {
    std::error_code error;
    std::filesystem::remove_all(directory_, error);
  }
  void Write(std::string_view name, std::string_view text) {
    ASSERT_TRUE(WriteTextFile(directory_ / name, text).ok()) << name;
  }
  void CopyFixture(std::string_view fixture, std::string_view name) {
    Write(name, ReadText(Repository(
                    std::string("contracts/fixtures/0.1.0/valid/method_card/") +
                    std::string(fixture))));
  }
  std::filesystem::path directory_;
};

TEST_F(CatalogDirectory, LoadsTheJsonFilesSortedById) {
  CopyFixture("heun_euler_21.json", "a.json");
  CopyFixture("forward_euler.json", "b.json");
  CopyFixture("backward_euler.json", "c.json");
  Write("notes.txt", "not a card");
  Write("d.json.bak", "not a card");
  std::error_code error;
  ASSERT_TRUE(
      std::filesystem::create_directory(directory_ / "nested.json", error));
  std::vector<CatalogViolation> violations;
  const Result<std::vector<MethodCard>> cards =
      LoadMethodCatalog(directory_, &violations);
  ASSERT_TRUE(cards.ok()) << cards.status().message();
  EXPECT_TRUE(violations.empty());
  ASSERT_EQ(cards->size(), 3U);
  EXPECT_EQ((*cards)[0].id, "ode.backward_euler");
  EXPECT_EQ((*cards)[1].id, "ode.forward_euler");
  EXPECT_EQ((*cards)[2].id, "ode.heun_euler_21");
}

TEST_F(CatalogDirectory, RefusesARepeatedIdNamingTheLaterFile) {
  CopyFixture("backward_euler.json", "a.json");
  CopyFixture("backward_euler.json", "b.json");
  std::vector<CatalogViolation> violations;
  const Result<std::vector<MethodCard>> cards =
      LoadMethodCatalog(directory_, &violations);
  ASSERT_FALSE(cards.ok());
  EXPECT_EQ(cards.status().code(), ErrorCode::kInvalidArgument);
  ASSERT_EQ(violations.size(), 1U);
  EXPECT_EQ(violations[0].file, "b.json");
  EXPECT_EQ(violations[0].violation.pointer, "/id");
  EXPECT_EQ(violations[0].violation.keyword, "unique");
}

TEST_F(CatalogDirectory, RefusesACardWithItsFileAndReasons) {
  CopyFixture("backward_euler.json", "a.json");
  Write("b.json", kBase);
  Write("c.json", "{");
  std::vector<CatalogViolation> violations;
  const Result<std::vector<MethodCard>> cards =
      LoadMethodCatalog(directory_, &violations);
  ASSERT_FALSE(cards.ok());
  EXPECT_EQ(cards.status().code(), ErrorCode::kInvalidArgument);
  ASSERT_EQ(violations.size(), 2U);
  EXPECT_EQ(violations[0].file, "b.json");
  EXPECT_EQ(violations[0].violation.pointer, "/estimators/1/id");
  EXPECT_EQ(violations[0].violation.keyword, "unique");
  EXPECT_EQ(violations[1].file, "c.json");
  EXPECT_EQ(violations[1].violation.pointer, "");
  EXPECT_EQ(violations[1].violation.keyword, "readable");
}

TEST_F(CatalogDirectory, RefusesAnUnknownVersionAsAVersion) {
  Write("a.json",
        Replace(Accepted(), R"("version": "0.1.0")", R"("version": "9.9.9")"));
  std::vector<CatalogViolation> violations;
  const Result<std::vector<MethodCard>> cards =
      LoadMethodCatalog(directory_, &violations);
  ASSERT_FALSE(cards.ok());
  EXPECT_EQ(cards.status().code(), ErrorCode::kVersion);
  ASSERT_FALSE(violations.empty());
  EXPECT_EQ(violations[0].file, "a.json");
}

TEST_F(CatalogDirectory, RefusesAnEmptyDirectory) {
  Write("notes.txt", "no card");
  std::vector<CatalogViolation> violations;
  const Result<std::vector<MethodCard>> cards =
      LoadMethodCatalog(directory_, &violations);
  ASSERT_FALSE(cards.ok());
  EXPECT_EQ(cards.status().code(), ErrorCode::kInvalidArgument);
  ASSERT_EQ(violations.size(), 1U);
  EXPECT_EQ(violations[0].file, "");
  EXPECT_EQ(violations[0].violation.keyword, "nonempty");
}

TEST_F(CatalogDirectory, RefusesAMissingDirectoryAndAnOversizedFile) {
  const Result<std::vector<MethodCard>> missing =
      LoadMethodCatalog(directory_ / "missing");
  ASSERT_FALSE(missing.ok());
  EXPECT_EQ(missing.status().code(), ErrorCode::kIo);

  // 1 MiB is read (and refused as unreadable JSON); one byte more is not.
  constexpr std::size_t kMiB = 1048576;
  Write("big.json", std::string(kMiB, ' '));
  std::vector<CatalogViolation> at_limit;
  const Result<std::vector<MethodCard>> limit =
      LoadMethodCatalog(directory_, &at_limit);
  ASSERT_FALSE(limit.ok());
  EXPECT_EQ(limit.status().code(), ErrorCode::kInvalidArgument);
  ASSERT_EQ(at_limit.size(), 1U);
  EXPECT_EQ(at_limit[0].violation.keyword, "readable");

  Write("big.json", std::string(kMiB + 1, ' '));
  std::vector<CatalogViolation> violations;
  const Result<std::vector<MethodCard>> big =
      LoadMethodCatalog(directory_, &violations);
  ASSERT_FALSE(big.ok());
  EXPECT_EQ(big.status().code(), ErrorCode::kIo);
  ASSERT_EQ(violations.size(), 1U);
  EXPECT_EQ(violations[0].file, "big.json");
  EXPECT_EQ(violations[0].violation.keyword, "readable");
}

}  // namespace
}  // namespace imce
