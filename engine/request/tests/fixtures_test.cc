// SPDX-License-Identifier: Apache-2.0
// engine.request against the problem specification fixtures of contract
// 0.1.0 (contracts/fixtures/0.1.0, CTX-CONTRACTS). Each valid fixture is
// accepted, and its normalised request holds the fields read from the file
// by foundation.io's reader. Each invalid fixture is refused with the
// field-level reason (pointer and keyword) that
// contracts/fixtures/0.1.0/invalid/expectations.json states for it, which
// the reference validator contracts/validator.py checks
// (contracts/tests/test_contracts.py): the `dispatch` reason where one is
// stated, the schema's reason otherwise.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "gtest/gtest.h"
#include "imce/engine/request/request.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/json.h"
#include "imce/foundation/records/schema.h"
#include "request_test_util.h"

namespace imce {
namespace {

using internal_engine_request_test::Element;
using internal_engine_request_test::Has;
using internal_engine_request_test::Member;
using internal_engine_request_test::Number;
using internal_engine_request_test::ReadJson;
using internal_engine_request_test::ReadText;
using internal_engine_request_test::ReasonsOf;
using internal_engine_request_test::Repository;
using internal_engine_request_test::Text;

constexpr std::string_view kValid =
    "contracts/fixtures/0.1.0/valid/problem_specification";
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

// The four valid requests of family A, each accepted with the fields of
// its file.
TEST(RequestFixtures, ValidFixturesAreAcceptedWithTheirFields) {
  const std::vector<std::filesystem::path> files = JsonFiles(kValid);
  ASSERT_EQ(files.size(), 4U);
  for (const std::filesystem::path& file : files) {
    SCOPED_TRACE(file.filename().string());
    const Json json = ReadJson(file);
    std::vector<RecordViolation> violations;
    const Result<ProblemRequest> request =
        ReadProblemRequest(ReadText(file), &violations);
    ASSERT_TRUE(request.ok()) << request.status().message();
    EXPECT_TRUE(violations.empty());
    EXPECT_EQ(request->version, Text(Member(json, "version")));
    EXPECT_EQ(request->id, Text(Member(json, "id")));
    EXPECT_EQ(request->mode, Text(Member(json, "mode")) == "benchmark"
                                 ? ProblemMode::kBenchmark
                                 : ProblemMode::kNormal);
    const Json& model = Member(json, "model");
    EXPECT_EQ(request->model.epsilon, Number(Member(model, "epsilon")));
    EXPECT_EQ(request->model.initial_value,
              Number(Member(model, "initial_value")));
    const Json& interval = Member(model, "interval");
    EXPECT_EQ(request->model.start, Number(Member(interval, "start")));
    EXPECT_EQ(request->model.end, Number(Member(interval, "end")));

    // Every fixture declares the one scale of the model, epsilon.
    const Json& scales = Member(json, "declared_scales");
    ASSERT_EQ(scales.size(), 1U);
    ASSERT_EQ(request->scales.size(), 1U);
    EXPECT_EQ(request->scales[0].name,
              Text(Member(Element(scales, 0), "name")));
    EXPECT_EQ(request->scales[0].value,
              Number(Member(Element(scales, 0), "value")));

    const Json& qois = Member(json, "qois");
    ASSERT_EQ(request->qois.size(), qois.size());
    for (std::size_t k = 0; k < qois.size(); ++k) {
      const Json& qoi = Element(qois, k);
      const RequestQoi& got = request->qois[k];
      EXPECT_EQ(got.id, Text(Member(qoi, "id")));
      EXPECT_EQ(got.tolerance, Number(Member(qoi, "tolerance")));
      if (Text(Member(qoi, "observation")) == "samples") {
        EXPECT_EQ(got.observation, ObservationKind::kSamples);
        const Json& times = Member(qoi, "times");
        ASSERT_EQ(got.times.size(), times.size());
        for (std::size_t j = 0; j < times.size(); ++j) {
          EXPECT_EQ(got.times[j], Number(Element(times, j))) << j;
        }
      } else {
        EXPECT_EQ(got.observation, ObservationKind::kEndpoint);
        EXPECT_FALSE(Has(qoi, "times"));
        EXPECT_TRUE(got.times.empty());
      }
    }

    const Json& budget = Member(json, "budget");
    EXPECT_EQ(request->budget.wall_time_seconds,
              Number(Member(budget, "wall_time_seconds")));
    const Result<std::uint64_t> memory =
        Member(budget, "memory_bytes").AsUint64();
    ASSERT_TRUE(memory.ok());
    EXPECT_EQ(request->budget.memory_bytes, *memory);
    const Json& devices = Member(budget, "devices");
    ASSERT_EQ(devices.size(), 1U);
    EXPECT_EQ(Text(Element(devices, 0)), "cpu");
    EXPECT_EQ(request->budget.devices,
              std::vector<BudgetDevice>{BudgetDevice::kCpu});
  }
}

// Each invalid problem specification is refused for the reason its
// expectation states.
TEST(RequestFixtures, InvalidFixturesAreRefusedWithTheirFieldLevelReason) {
  const Json expectations =
      ReadJson(Repository(std::string(kInvalid) + "/expectations.json"));
  const std::vector<std::filesystem::path> files =
      JsonFiles(std::string(kInvalid) + "/problem_specification");
  ASSERT_EQ(files.size(), 15U);
  std::size_t checked = 0;
  for (const std::filesystem::path& file : files) {
    const std::string key = "problem_specification/" + file.filename().string();
    SCOPED_TRACE(key);
    const Json& expected = Member(expectations, key);
    std::string pointer = Text(Member(expected, "pointer"));
    std::string keyword = Text(Member(expected, "keyword"));
    const bool dispatched = Has(expected, "dispatch");
    if (dispatched) {
      pointer = Text(Member(Member(expected, "dispatch"), "pointer"));
      keyword = Text(Member(Member(expected, "dispatch"), "keyword"));
    }
    std::vector<RecordViolation> violations;
    const Result<ProblemRequest> request =
        ReadProblemRequest(ReadText(file), &violations);
    ASSERT_FALSE(request.ok());
    EXPECT_EQ(request.status().code(), keyword == "version"
                                           ? ErrorCode::kVersion
                                           : ErrorCode::kInvalidArgument);
    const internal_engine_request_test::Reasons reasons = ReasonsOf(violations);
    EXPECT_EQ(reasons.count({pointer, keyword}), 1U)
        << "expected " << pointer << " " << keyword;
    ++checked;
  }
  EXPECT_EQ(checked, 15U);
}

// A valid document of another contract is not a request.
TEST(RequestFixtures, AMethodCardIsNotARequest) {
  std::vector<RecordViolation> violations;
  const Result<ProblemRequest> request = ReadProblemRequest(
      ReadText(Repository(
          "contracts/fixtures/0.1.0/valid/method_card/backward_euler.json")),
      &violations);
  ASSERT_FALSE(request.ok());
  EXPECT_EQ(request.status().code(), ErrorCode::kInvalidArgument);
  ASSERT_EQ(violations.size(), 1U);
  EXPECT_EQ(violations[0].pointer, "/contract");
  EXPECT_EQ(violations[0].keyword, "const");
}

}  // namespace
}  // namespace imce
