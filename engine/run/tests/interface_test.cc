// SPDX-License-Identifier: Apache-2.0
// research/interfaces/events.json fixes the event schema (acceptance A3):
// its version is RunEventSchemaVersion(), a version of the form
// major.minor.patch; its kinds, fields and phases are, in order, the names
// the code publishes; and every event of a run has a kind listed there.
#include <algorithm>
#include <regex>
#include <string>
#include <string_view>
#include <vector>

#include "gtest/gtest.h"
#include "imce/engine/catalog/catalog.h"
#include "imce/engine/run/run.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/io/json.h"
#include "run_test_util.h"

namespace imce {
namespace {

using internal_engine_run_test::Member;
using internal_engine_run_test::OdeCards;
using internal_engine_run_test::OutOfRange;
using internal_engine_run_test::ReadJson;
using internal_engine_run_test::RequestOf;
using internal_engine_run_test::RetryCase;
using internal_engine_run_test::Strings;
using internal_engine_run_test::Text;

constexpr std::string_view kFile = "research/interfaces/events.json";

TEST(Interface, VersionIsFixed) {
  const Json events = ReadJson(kFile);
  const std::string version = Text(Member(events, "version"));
  EXPECT_EQ(version, RunEventSchemaVersion());
  EXPECT_TRUE(std::regex_match(version, std::regex("[0-9]+\\.[0-9]+\\.[0-9]+")))
      << version;
  EXPECT_EQ(Text(Member(events, "module")), "engine.run");
  EXPECT_EQ(Text(Member(events, "context")), "CTX-E-RUN");
  EXPECT_EQ(Text(Member(events, "header")),
            "engine/run/include/imce/engine/run/run.h");
}

TEST(Interface, KindsFieldsAndPhasesAreTheCode) {
  const Json events = ReadJson(kFile);
  std::vector<std::string> kinds;
  for (const RunEventKind kind : RunEventKinds()) {
    kinds.emplace_back(RunEventKindName(kind));
    EXPECT_FALSE(kinds.back().empty());
  }
  EXPECT_EQ(Strings(Member(events, "kinds")), kinds);
  // No other value below 256 has a name.
  for (int value = static_cast<int>(kinds.size()); value < 256; ++value) {
    EXPECT_TRUE(RunEventKindName(OutOfRange<RunEventKind>(value)).empty());
  }
  std::vector<std::string> fields;
  for (const std::string_view field : RunEventFields()) {
    fields.emplace_back(field);
  }
  EXPECT_EQ(Strings(Member(events, "fields")), fields);
  EXPECT_EQ(fields.size(), 8U);
  std::vector<std::string> phases;
  for (const RunPhase phase : RunPhases()) {
    phases.emplace_back(RunPhaseName(phase));
  }
  EXPECT_EQ(phases.size(), kRunPhases);
  EXPECT_EQ(Strings(Member(events, "phases")), phases);
  for (int value = static_cast<int>(kRunPhases); value < 256; ++value) {
    EXPECT_TRUE(RunPhaseName(OutOfRange<RunPhase>(value)).empty());
  }
}

TEST(Interface, EveryEventOfARunIsListed) {
  const std::vector<MethodCard> cards = OdeCards();
  const Result<OdeRunResult> result =
      RunOde(cards, RequestOf(RetryCase(cards)), RunControl{});
  ASSERT_TRUE(result.ok());
  const std::vector<std::string> listed =
      Strings(Member(ReadJson(kFile), "kinds"));
  // The run retries: every kind but `stopped` occurs.
  ASSERT_EQ(result->retry, RetryDecision::kScheduled);
  ASSERT_EQ(result->events.size(), 12U);
  for (const RunEvent& event : result->events) {
    const std::string name(RunEventKindName(event.kind));
    EXPECT_NE(std::find(listed.begin(), listed.end(), name), listed.end())
        << name;
  }
}

}  // namespace
}  // namespace imce
