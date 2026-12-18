// SPDX-License-Identifier: Apache-2.0
// engine.request: the semantic rules of ADR 0005 ("semantic validation":
// the interval is ordered, observation times lie in it, QoI ids are
// unique) and of the declared scales (architecture README, engine: only
// the scales the user declares are validated and normalised), each on a
// schema-valid request written here by hand. Every row states the exact
// set of field-level reasons (pointer and keyword) the request must be
// refused with; the expected reasons follow from the rules, not from the
// code. Boundary rows (a time equal to an end of the interval, the largest
// memory size) must be accepted.
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "gtest/gtest.h"
#include "imce/engine/request/request.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/records/schema.h"
#include "request_test_util.h"

namespace imce {
namespace {

using internal_engine_request_test::Reasons;
using internal_engine_request_test::ReasonsOf;
using internal_engine_request_test::Replace;

// A schema-valid request: interval [0, 1], one declared scale, an endpoint
// QoI and a sampled QoI.
constexpr std::string_view kBase = R"({
  "contract": "problem_specification",
  "version": "0.1.0",
  "id": "semantic-base",
  "mode": "normal",
  "model": {"name": "relaxation", "epsilon": 0.25, "initial_value": 2.0,
            "interval": {"start": 0.0, "end": 1.0}},
  "declared_scales": [{"name": "epsilon", "value": 0.25}],
  "qois": [
    {"id": "end", "observation": "endpoint", "metric": "max_abs",
     "tolerance": 0.001},
    {"id": "sampled", "observation": "samples", "times": [0.5, 0.25],
     "interpolation": "linear", "metric": "max_abs", "tolerance": 0.01}
  ],
  "budget": {"wall_time_seconds": 10, "memory_bytes": 268435456,
             "devices": ["cpu"]}
})";

struct Edit {
  std::string_view from;
  std::string_view to;
};

struct Row {
  std::string_view name;
  std::vector<Edit> edits;
  Reasons expected;  // empty: the request is accepted.
};

std::string Apply(const std::vector<Edit>& edits) {
  std::string text(kBase);
  for (const Edit& edit : edits) {
    text = Replace(text, edit.from, edit.to);
  }
  return text;
}

// Rows on single numbers and on the interval.
std::vector<Row> NumberRows() {
  return {
      {"base", {}, {}},
      {"end equals start",
       {{R"("end": 1.0)", R"("end": 0.0)"}, {"[0.5, 0.25]", "[0.0]"}},
       {{"/model/interval/end", "interval_order"}}},
      {"end before start",
       {{R"("start": 0.0)", R"("start": 2.0)"}, {"[0.5, 0.25]", "[1.5]"}},
       {{"/model/interval/end", "interval_order"}}},
      {"interval length overflows",
       {{R"("start": 0.0)", R"("start": -1e308)"},
        {R"("end": 1.0)", R"("end": 1e308)"}},
       {{"/model/interval", "representable"}}},
      {"epsilon underflows to zero",
       {{R"("epsilon": 0.25,)", R"("epsilon": 1e-400,)"}},
       {{"/model/epsilon", "representable"}}},
      {"initial value overflows",
       {{R"("initial_value": 2.0)", R"("initial_value": 1e400)"}},
       {{"/model/initial_value", "representable"}}},
      {"start overflows",
       {{R"("start": 0.0)", R"("start": -1e400)"}},
       {{"/model/interval/start", "representable"}}},
      {"tolerance underflows",
       {{R"("tolerance": 0.001)", R"("tolerance": 1e-400)"}},
       {{"/qois/0/tolerance", "representable"}}},
      {"wall time overflows",
       {{R"("wall_time_seconds": 10)", R"("wall_time_seconds": 1e309)"}},
       {{"/budget/wall_time_seconds", "representable"}}},
      {"memory above 2^64 - 1",
       {{"268435456", "18446744073709551616"}},
       {{"/budget/memory_bytes", "representable"}}},
      {"memory 2^64 - 1 is accepted",
       {{"268435456", "18446744073709551615"}},
       {}},
      {"declared scale value underflows",
       {{R"("value": 0.25)", R"("value": 1e-400)"}},
       {{"/declared_scales/0/value", "representable"}}},
  };
}

// Rows on the relations between fields.
std::vector<Row> RelationRows() {
  return {
      {"duplicate QoI id",
       {{R"("id": "sampled")", R"("id": "end")"}},
       {{"/qois/1/id", "unique"}}},
      {"time after the interval",
       {{"[0.5, 0.25]", "[0.5, 1.5]"}},
       {{"/qois/1/times/1", "within_interval"}}},
      {"time before the interval",
       {{"[0.5, 0.25]", "[-0.125]"}},
       {{"/qois/1/times/0", "within_interval"}}},
      {"times at both ends are accepted",
       {{"[0.5, 0.25]", "[1.0, 0.0, 1]"}},
       {}},
      {"time overflows",
       {{"[0.5, 0.25]", "[0.5, 1e400]"}},
       {{"/qois/1/times/1", "representable"}}},
      {"duplicate declared scale",
       {{R"([{"name": "epsilon", "value": 0.25}])",
         R"([{"name": "epsilon", "value": 0.25},
             {"name": "epsilon", "value": 0.25}])"}},
       {{"/declared_scales/1/name", "unique"}}},
      {"unknown declared scale",
       {{R"("name": "epsilon")", R"("name": "delta")"}},
       {{"/declared_scales/0/name", "known_scale"}}},
      {"declared epsilon differs from the model",
       {{R"("value": 0.25)", R"("value": 0.5)"}},
       {{"/declared_scales/0/value", "agrees_with_model"}}},
      {"declared epsilon with another spelling is accepted",
       {{R"("value": 0.25)", R"("value": 25e-2)"}},
       {}},
      // Exact values where the doubles agree (ADR 0005: decide from the
      // number's text where a double would change the decision).
      {"time just after the end, equal as doubles",
       {{"[0.5, 0.25]", "[0.5, 1.00000000000000001]"}},
       {{"/qois/1/times/1", "within_interval"}}},
      {"time just before the start, equal as doubles",
       {{R"("start": 0.0)", R"("start": 0.5)"},
        {"[0.5, 0.25]", "[0.49999999999999999]"}},
       {{"/qois/1/times/0", "within_interval"}}},
      {"time equal to the end in another spelling is accepted",
       {{"[0.5, 0.25]", "[100e-2, 0e5]"}},
       {}},
      {"end just below the start, equal as doubles",
       {{R"("start": 0.0)", R"("start": 1.00000000000000001)"},
        {R"("end": 1.0)", R"("end": 1)"},
        {"[0.5, 0.25]", "[1]"}},
       {{"/model/interval/end", "interval_order"}}},
      {"ordered interval of zero length as doubles",
       {{R"("start": 0.0)", R"("start": 1)"},
        {R"("end": 1.0)", R"("end": 1.00000000000000001)"},
        {"[0.5, 0.25]", "[1]"}},
       {{"/model/interval", "representable"}}},
      {"declared epsilon differs, equal as doubles",
       {{R"("value": 0.25)", R"("value": 0.25000000000000001)"}},
       {{"/declared_scales/0/value", "agrees_with_model"}}},
      {"every violation is reported",
       {{R"("end": 1.0)", R"("end": -1.0)"},
        {R"("id": "sampled")", R"("id": "end")"},
        {R"("name": "epsilon")", R"("name": "delta")"},
        {R"("wall_time_seconds": 10)", R"("wall_time_seconds": 1e309)"}},
       {{"/model/interval/end", "interval_order"},
        {"/qois/1/id", "unique"},
        {"/declared_scales/0/name", "known_scale"},
        {"/budget/wall_time_seconds", "representable"}}},
  };
}

std::vector<Row> Rows() {
  std::vector<Row> rows = NumberRows();
  for (Row& row : RelationRows()) {
    rows.push_back(std::move(row));
  }
  return rows;
}

TEST(RequestSemantics, EachRowIsRefusedWithExactlyItsReasons) {
  for (const Row& row : Rows()) {
    SCOPED_TRACE(std::string(row.name));
    std::vector<RecordViolation> violations;
    violations.emplace_back("/stale", "stale", "set before the call");
    const Result<ProblemRequest> request =
        ReadProblemRequest(Apply(row.edits), &violations);
    EXPECT_EQ(ReasonsOf(violations), row.expected);
    if (row.expected.empty()) {
      EXPECT_TRUE(request.ok()) << request.status().message();
    } else {
      ASSERT_FALSE(request.ok());
      EXPECT_EQ(request.status().code(), ErrorCode::kInvalidArgument);
      // The message names the first reason.
      EXPECT_NE(request.status().message().find(violations.front().pointer),
                std::string_view::npos);
    }
  }
}

TEST(RequestSemantics, AcceptsWithoutAViolationsOutput) {
  EXPECT_TRUE(ReadProblemRequest(kBase).ok());
  const Result<ProblemRequest> refused = ReadProblemRequest(
      Replace(std::string(kBase), R"("end": 1.0)", R"("end": 0.0)"));
  ASSERT_FALSE(refused.ok());
  EXPECT_EQ(refused.status().code(), ErrorCode::kInvalidArgument);
}

// Staged validation: a request that breaks its schema is refused with
// every schema violation (here two, each the exclusiveMinimum 0 of the
// schema's `positive`), and the semantic rules (here a repeated QoI id) are
// not applied to it.
TEST(RequestSemantics, SchemaViolationsAreAllReportedBeforeSemantics) {
  std::string text(kBase);
  text = Replace(text, R"("epsilon": 0.25,)", R"("epsilon": 0,)");
  text = Replace(text, R"("tolerance": 0.001)", R"("tolerance": 0)");
  text = Replace(text, R"("id": "sampled")", R"("id": "end")");
  std::vector<RecordViolation> violations;
  const Result<ProblemRequest> request = ReadProblemRequest(text, &violations);
  ASSERT_FALSE(request.ok());
  EXPECT_EQ(request.status().code(), ErrorCode::kInvalidArgument);
  EXPECT_EQ(ReasonsOf(violations),
            (Reasons{{"/model/epsilon", "exclusiveMinimum"},
                     {"/qois/0/tolerance", "exclusiveMinimum"}}));
}

TEST(RequestSemantics, UnreadableTextIsRefusedAsUnreadable) {
  for (const std::string_view text :
       {std::string_view("{"), std::string_view(""),
        std::string_view(R"({"id": 1, "id": 2})")}) {
    SCOPED_TRACE(std::string(text));
    std::vector<RecordViolation> violations;
    const Result<ProblemRequest> request =
        ReadProblemRequest(text, &violations);
    ASSERT_FALSE(request.ok());
    EXPECT_EQ(request.status().code(), ErrorCode::kEncoding);
    EXPECT_EQ(ReasonsOf(violations), (Reasons{{"", "readable"}}));
  }
}

TEST(RequestSemantics, NormalisesScalesDevicesAndKeepsTimes) {
  // No declared scale: none is added.
  {
    const Result<ProblemRequest> request = ReadProblemRequest(Replace(
        std::string(kBase),
        R"("declared_scales": [{"name": "epsilon", "value": 0.25}],)", ""));
    ASSERT_TRUE(request.ok()) << request.status().message();
    EXPECT_TRUE(request->scales.empty());
  }
  // Devices in the order cpu, cuda; times in the order given.
  const Result<ProblemRequest> request = ReadProblemRequest(
      Replace(Replace(std::string(kBase), R"(["cpu"])", R"(["cuda", "cpu"])"),
              R"("mode": "normal")", R"("mode": "benchmark")"));
  ASSERT_TRUE(request.ok()) << request.status().message();
  EXPECT_EQ(
      request->budget.devices,
      (std::vector<BudgetDevice>{BudgetDevice::kCpu, BudgetDevice::kCuda}));
  EXPECT_EQ(request->mode, ProblemMode::kBenchmark);
  ASSERT_EQ(request->qois.size(), 2U);
  EXPECT_EQ(request->qois[1].times, (std::vector<double>{0.5, 0.25}));
  EXPECT_EQ(request->qois[0].observation, ObservationKind::kEndpoint);
  EXPECT_TRUE(request->qois[0].times.empty());
  EXPECT_EQ(request->qois[0].tolerance, 0.001);
  EXPECT_EQ(request->budget.memory_bytes, std::uint64_t{268435456});
  EXPECT_EQ(request->budget.wall_time_seconds, 10.0);
  ASSERT_EQ(request->scales.size(), 1U);
  EXPECT_EQ(request->scales[0].name, "epsilon");
  EXPECT_EQ(request->scales[0].value, 0.25);
  EXPECT_EQ(BudgetDeviceName(BudgetDevice::kCpu), "cpu");
  EXPECT_EQ(BudgetDeviceName(BudgetDevice::kCuda), "cuda");
}

}  // namespace
}  // namespace imce
