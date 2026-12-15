// SPDX-License-Identifier: Apache-2.0
// kernels.estimate step doubling on observations given by the test: the
// estimate from the stated formula (written here), the pointwise
// difference, applicability and assessment_unavailable with no number
// (E1, A3), refusals before any observation, failing observations, and the
// work charged.
#include "imce/kernels/estimate/step_doubling.h"

#include <algorithm>
#include <bit>
#include <cfenv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <random>
#include <utility>
#include <vector>

#include "gtest/gtest.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/kernels/estimate/work.h"

namespace imce {
namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
constexpr std::uint64_t kMaxCount = std::numeric_limits<std::uint64_t>::max();

EstimateWorkspace Workspace(extent_t values) {
  Result<EstimateWorkspace> made = CreateEstimateWorkspace(values);
  EXPECT_TRUE(made.ok());
  return std::move(made).value();
}

// An observation operator returning `coarse` for the first call and `fine`
// for the second, recording the steps asked for. A call past `fail_from`
// (counting from 1) returns kNumerical instead.
struct Scripted {
  std::vector<double> coarse;
  std::vector<double> fine;
  std::vector<std::int64_t>* steps = nullptr;
  int fail_from = 0;

  Status operator()(std::int64_t n, const ObservationView& out) noexcept {
    steps->push_back(n);
    if (fail_from != 0 && static_cast<int>(steps->size()) >= fail_from) {
      return Status(ErrorCode::kNumerical, "the solve failed");
    }
    const std::vector<double>& values = (steps->size() == 1) ? coarse : fine;
    for (extent_t i = 0; i < out.size(); ++i) {
      out(i) = values[static_cast<std::size_t>(i)];
    }
    return Status::Ok();
  }
};

StepDoublingRequest Applicable(int order, std::int64_t n, double safety) {
  StepDoublingRequest request;
  request.order = order;
  request.coarse_steps = n;
  request.coarse_stable = true;
  request.fine_stable = true;
  request.safety = safety;
  return request;
}

bool SameWork(const EstimateWork& a, const EstimateWork& b) {
  return a.observations == b.observations &&
         a.observed_values == b.observed_values &&
         a.assessments == b.assessments && a.unavailable == b.unavailable;
}

TEST(EstimateStepDoubling, EstimatesFromTheStatedFormula) {
  // Values with exact differences: d = max |c - f| = 0.75 (third value).
  const std::vector<double> coarse = {1.0, -0.5, 2.0, 0.25};
  const std::vector<double> fine = {1.25, -0.25, 1.25, 0.25};
  EstimateWorkspace workspace = Workspace(4);
  struct Case {
    int order;
    double safety;
    double estimate;  // s d / (2^p - 1), worked by hand
  };
  const Case cases[] = {{1, 1.0, 0.75},
                        {2, 1.0, 0.25},
                        {3, 1.0, 0.75 / 7.0},
                        {2, 1.5, 0.375},
                        {52, 1.0, 0.75 / (std::ldexp(1.0, 52) - 1.0)}};
  for (const Case& c : cases) {
    std::vector<std::int64_t> steps;
    Scripted observe{coarse, fine, &steps};
    ErrorAssessment assessment;
    EstimateWork work;
    ASSERT_TRUE(EstimateStepDoubling(Applicable(c.order, 12, c.safety), observe,
                                     workspace, assessment, work)
                    .ok());
    ASSERT_TRUE(assessment.available()) << c.order;
    EXPECT_EQ(assessment.reason(), UnavailableReason::kNone);
    EXPECT_EQ(assessment.difference(), std::optional<double>(0.75));
    EXPECT_EQ(assessment.estimate(), std::optional<double>(c.estimate))
        << c.order << " " << c.safety;
    EXPECT_EQ(steps, (std::vector<std::int64_t>{12, 24}));
    EXPECT_EQ(work.observations, 2U);
    EXPECT_EQ(work.observed_values, 8U);
    EXPECT_EQ(work.assessments, 1U);
    EXPECT_EQ(work.unavailable, 0U);
    // The observations stay in the workspace as observed.
    for (extent_t i = 0; i < 4; ++i) {
      EXPECT_EQ(workspace.coarse()(i), coarse[static_cast<std::size_t>(i)]);
      EXPECT_EQ(workspace.fine()(i), fine[static_cast<std::size_t>(i)]);
    }
  }
}

TEST(EstimateStepDoubling, NoIntermediateUnderflowOrOverflow) {
  const double d = std::numeric_limits<double>::denorm_min();
  const double big = std::numeric_limits<double>::max();
  EstimateWorkspace workspace = Workspace(1);
  struct Case {
    double coarse;
    double fine;
    int order;
    double safety;
    double estimate;  // s d / (2^p - 1), worked by hand
  };
  const Case cases[] = {
      // d / 3 underflows to zero; s d / 3 = 2^-1022.
      {d, 0.0, 2, 3.0 * std::ldexp(1.0, 52), std::ldexp(1.0, -1022)},
      // A subnormal estimate: 2^-1000 2^-60 / 1.
      {std::ldexp(1.0, -1000), 0.0, 1, std::ldexp(1.0, -60),
       std::ldexp(1.0, -1060)},
      // A large difference and a small factor: DBL_MAX / 2.
      {big, 0.0, 1, 0.5, 0.5 * big},
      {0.0, 0.0, 3, 1.0e300, 0.0},
      // 3d (7/6 rounded) / 7: the significand product rounds to 7/16, a
      // tie at d/2, but the exact value is above it, so d, not 0.
      {3.0 * d, 0.0, 3, 7.0 / 6.0, d},
      // Exactly d/2 is a tie: to the even 0. Below it: 0.
      {d, 0.0, 1, 0.5, 0.0},
      {d, 0.0, 1, 0.25, 0.0},
      // Just above d/2 by the factor (1 + 2^-52): d.
      {d, 0.0, 1, 0.5 + std::ldexp(1.0, -53), d},
      // Just below 3d/2 by the factor (1 - 2^-53): d, not the even 2d.
      {3.0 * d, 0.0, 1, 0.5 - std::ldexp(1.0, -54), d},
  };
  for (const Case& c : cases) {
    std::vector<std::int64_t> steps;
    Scripted observe{{c.coarse}, {c.fine}, &steps};
    ErrorAssessment assessment;
    EstimateWork work;
    ASSERT_TRUE(EstimateStepDoubling(Applicable(c.order, 10, c.safety), observe,
                                     workspace, assessment, work)
                    .ok());
    EXPECT_EQ(assessment.estimate(), std::optional<double>(c.estimate))
        << c.coarse << " " << c.safety;
  }
}

// s d / (2^p - 1) rounded once to nearest, ties to even, written apart
// from kernels.estimate: the exact product of the integer significands
// scaled up by 2^20, divided by 2^p - 1 in 128-bit integers, rounded with
// the remainder as sticky bit.
double ExactEstimate(double s, double d, int p) {
  __extension__ using Wide128 = unsigned __int128;
  if (d == 0.0) {
    return 0.0;
  }
  int es = 0;
  int ed = 0;
  const auto sb =
      static_cast<std::uint64_t>(std::ldexp(std::frexp(s, &es), 53));
  const auto db =
      static_cast<std::uint64_t>(std::ldexp(std::frexp(d, &ed), 53));
  const Wide128 q = (Wide128{1} << static_cast<unsigned>(p)) - 1U;
  const Wide128 dividend = (static_cast<Wide128>(sb) * db) << 20U;
  const Wide128 quotient = dividend / q;
  const bool sticky = (dividend % q) != 0;
  const int scale = es + ed - 106 - 20;
  int bits = 0;
  for (Wide128 v = quotient; v != 0; v >>= 1U) {
    ++bits;
  }
  const int quantum = std::max(scale + bits - 53, -1074);
  const int shift = quantum - scale;
  if (shift > bits) {
    return 0.0;
  }
  // The quotient has at least 73 bits, so at least 20 are dropped.
  if (shift < 1 || shift > 127) {
    ADD_FAILURE() << "unexpected shift " << shift;
    return std::nan("");
  }
  const Wide128 kept_wide = quotient >> static_cast<unsigned>(shift);
  auto kept = static_cast<std::uint64_t>(kept_wide);
  const Wide128 rest = quotient - (kept_wide << static_cast<unsigned>(shift));
  const Wide128 half = Wide128{1} << static_cast<unsigned>(shift - 1);
  if (rest > half || (rest == half && (sticky || (kept & 1U) != 0))) {
    ++kept;
  }
  return std::ldexp(static_cast<double>(kept), quantum);
}

TEST(EstimateStepDoubling, RoundsTheEstimateOnce) {
  const double d = std::numeric_limits<double>::denorm_min();
  struct Case {
    double difference;
    int order;
    double safety;
    double estimate;  // worked by hand
    const char* what;
  };
  const Case cases[] = {
      // (1.5 + 2^-51) 2^-1022 0.75 / 3 = (3 2^49 + 1/2) d: a tie, to the
      // even 3 2^49 d.
      {std::ldexp(1.5 + std::ldexp(1.0, -51), -1022), 2, 0.75,
       std::ldexp(3.0, 49) * d, "a displaced tie"},
      // d d / 3: far below d/2, zero, with no overflow on the way.
      {d, 2, d, 0.0, "far below the least subnormal"},
      {3.0 * d, 3, 7.0 / 6.0, d, "above a tie at d/2"},
  };
  for (const Case& c : cases) {
    std::feclearexcept(FE_ALL_EXCEPT);
    const double estimate = internal_estimate_step_doubling::ScaledEstimate(
        c.safety, c.difference, c.order);
    EXPECT_EQ(std::fetestexcept(FE_OVERFLOW), 0) << c.what;
    EXPECT_EQ(estimate, c.estimate) << c.what;
    EXPECT_EQ(ExactEstimate(c.safety, c.difference, c.order), c.estimate)
        << c.what;
  }
  // Against the 128-bit computation over the whole range, results
  // subnormal, normal and overflowing included.
  std::mt19937_64 random(20261216);
  std::uniform_real_distribution<double> fraction(1.0, 2.0);
  std::uniform_int_distribution<int> exponent(-1074, 1023);
  std::uniform_int_distribution<int> order(1, 52);
  int subnormal = 0;
  int ties_or_near = 0;
  for (int i = 0; i < 50000; ++i) {
    const double safety = std::ldexp(fraction(random), exponent(random) / 2);
    double difference = std::ldexp(fraction(random), exponent(random));
    if (i % 4 == 0) {
      // Small integers times the least subnormal: many exact ties.
      difference = static_cast<double>(1 + (i % 97)) * d;
    }
    const int p = order(random);
    const double expected = ExactEstimate(safety, difference, p);
    subnormal += static_cast<int>(std::fpclassify(expected) == FP_SUBNORMAL);
    ties_or_near += static_cast<int>(i % 4 == 0);
    ASSERT_EQ(std::bit_cast<std::uint64_t>(
                  internal_estimate_step_doubling::ScaledEstimate(
                      safety, difference, p)),
              std::bit_cast<std::uint64_t>(expected))
        << safety << " " << difference << " " << p;
  }
  EXPECT_GT(subnormal, 1000);
  EXPECT_GT(ties_or_near, 10000);
}

TEST(EstimateStepDoubling, UsesTheRequestAsGiven) {
  // The callback changes the caller's request during the first
  // observation; the estimate keeps the request it was given.
  EstimateWorkspace workspace = Workspace(1);
  StepDoublingRequest request = Applicable(1, 10, 1.0);
  std::vector<std::int64_t> steps;
  auto observe = [&request, &steps](std::int64_t n,
                                    const ObservationView& out) noexcept {
    steps.push_back(n);
    request.coarse_steps = std::numeric_limits<std::int64_t>::max();
    request.order = 0;
    request.safety = kNan;
    out(0) = (steps.size() == 1) ? 1.0 : 0.5;
    return Status::Ok();
  };
  ErrorAssessment assessment;
  EstimateWork work;
  ASSERT_TRUE(
      EstimateStepDoubling(request, observe, workspace, assessment, work).ok());
  EXPECT_EQ(steps, (std::vector<std::int64_t>{10, 20}));
  EXPECT_EQ(assessment.estimate(), std::optional<double>(0.5));
}

TEST(EstimateStepDoubling, ComparesPointwiseNotThePeaks) {
  // Equal peaks (2) and so a zero difference of the maxima, but the values
  // differ by 1.5 at the second time: the estimate is not zero (A1).
  const std::vector<double> coarse = {2.0, 0.25, 0.5};
  const std::vector<double> fine = {1.0, 1.75, 2.0};
  EstimateWorkspace workspace = Workspace(3);
  std::vector<std::int64_t> steps;
  Scripted observe{coarse, fine, &steps};
  ErrorAssessment assessment;
  EstimateWork work;
  ASSERT_TRUE(EstimateStepDoubling(Applicable(1, 10, 1.0), observe, workspace,
                                   assessment, work)
                  .ok());
  EXPECT_EQ(assessment.difference(), std::optional<double>(1.5));
  EXPECT_EQ(assessment.estimate(), std::optional<double>(1.5));
}

TEST(EstimateStepDoubling, AnInapplicableEstimatorGivesNoNumber) {
  EstimateWorkspace workspace = Workspace(2);
  struct Case {
    int order;
    bool coarse_stable;
    bool fine_stable;
    UnavailableReason reason;
  };
  // In the stated order: no order before the coarse and the fine step.
  const Case cases[] = {
      {0, true, true, UnavailableReason::kNoOrder},
      {-3, false, false, UnavailableReason::kNoOrder},
      {std::numeric_limits<int>::min(), true, true,
       UnavailableReason::kNoOrder},
      {1, false, true, UnavailableReason::kCoarseUnstable},
      {2, false, false, UnavailableReason::kCoarseUnstable},
      {1, true, false, UnavailableReason::kFineUnstable},
  };
  for (const Case& c : cases) {
    std::vector<std::int64_t> steps;
    Scripted observe{{1.0, 2.0}, {1.5, 2.0}, &steps};
    StepDoublingRequest request = Applicable(c.order, 10, 1.0);
    request.coarse_stable = c.coarse_stable;
    request.fine_stable = c.fine_stable;
    ErrorAssessment assessment = ErrorAssessment::Available(7.0, 8.0);
    EstimateWork work;
    ASSERT_TRUE(
        EstimateStepDoubling(request, observe, workspace, assessment, work)
            .ok());
    EXPECT_FALSE(assessment.available());
    EXPECT_EQ(assessment.reason(), c.reason);
    EXPECT_EQ(assessment.estimate(), std::nullopt);
    EXPECT_EQ(assessment.difference(), std::nullopt);
    EXPECT_TRUE(steps.empty()) << "observed although inapplicable";
    EXPECT_EQ(work.observations, 0U);
    EXPECT_EQ(work.observed_values, 0U);
    EXPECT_EQ(work.assessments, 0U);
    EXPECT_EQ(work.unavailable, 1U);
  }
}

TEST(EstimateStepDoubling, NonFiniteValuesGiveNoNumber) {
  EstimateWorkspace workspace = Workspace(2);
  const double big = std::numeric_limits<double>::max();
  struct Case {
    std::vector<double> coarse;
    std::vector<double> fine;
    double safety;
    UnavailableReason reason;
  };
  const Case cases[] = {
      {{kNan, 1.0}, {1.0, 1.0}, 1.0, UnavailableReason::kNonFiniteObservation},
      {{1.0, 1.0}, {1.0, kInf}, 1.0, UnavailableReason::kNonFiniteObservation},
      {{1.0, -kInf},
       {1.0, -kInf},
       1.0,
       UnavailableReason::kNonFiniteObservation},
      // Finite values whose difference overflows.
      {{big, 0.0}, {-big, 0.0}, 1.0, UnavailableReason::kNonFiniteEstimate},
      // A finite difference whose estimate overflows.
      {{big, 0.0}, {0.0, 0.0}, 4.0, UnavailableReason::kNonFiniteEstimate},
  };
  for (const Case& c : cases) {
    std::vector<std::int64_t> steps;
    Scripted observe{c.coarse, c.fine, &steps};
    ErrorAssessment assessment;
    EstimateWork work;
    ASSERT_TRUE(EstimateStepDoubling(Applicable(1, 10, c.safety), observe,
                                     workspace, assessment, work)
                    .ok());
    EXPECT_FALSE(assessment.available());
    EXPECT_EQ(assessment.reason(), c.reason);
    EXPECT_EQ(assessment.estimate(), std::nullopt);
    EXPECT_EQ(assessment.difference(), std::nullopt);
    EXPECT_EQ(steps.size(), 2U);
    EXPECT_EQ(work.observations, 2U);
    EXPECT_EQ(work.observed_values, 4U);
    EXPECT_EQ(work.assessments, 0U);
    EXPECT_EQ(work.unavailable, 1U);
  }
}

TEST(EstimateStepDoubling, RefusesBeforeAnyObservation) {
  EstimateWorkspace workspace = Workspace(3);
  const EstimateWorkspace empty;
  struct Case {
    const char* what;
    StepDoublingRequest request;
    const EstimateWorkspace* space;
    EstimateWork work;
    ErrorCode code;
  };
  const auto with = [](auto change) {
    StepDoublingRequest request = Applicable(1, 10, 1.0);
    change(request);
    return request;
  };
  const auto full = [](auto change) {
    EstimateWork work;
    change(work);
    return work;
  };
  const StepDoublingRequest good = Applicable(1, 10, 1.0);
  const std::int64_t largest = std::numeric_limits<std::int64_t>::max() / 2;
  const Case cases[] = {
      {"no memory", good, &empty, {}, ErrorCode::kInvalidArgument},
      {"zero steps",
       with([](auto& r) { r.coarse_steps = 0; }),
       &workspace,
       {},
       ErrorCode::kInvalidArgument},
      {"negative steps",
       with([](auto& r) { r.coarse_steps = -4; }),
       &workspace,
       {},
       ErrorCode::kInvalidArgument},
      {"steps whose double overflows",
       with([&](auto& r) { r.coarse_steps = largest + 1; }),
       &workspace,
       {},
       ErrorCode::kInvalidArgument},
      {"order 53",
       with([](auto& r) { r.order = 53; }),
       &workspace,
       {},
       ErrorCode::kInvalidArgument},
      // A refusal comes before applicability: no order and bad steps.
      {"no order, zero steps",
       with([](auto& r) {
         r.order = 0;
         r.coarse_steps = 0;
       }),
       &workspace,
       {},
       ErrorCode::kInvalidArgument},
      {"zero safety",
       with([](auto& r) { r.safety = 0.0; }),
       &workspace,
       {},
       ErrorCode::kInvalidArgument},
      {"negative safety",
       with([](auto& r) { r.safety = -1.0; }),
       &workspace,
       {},
       ErrorCode::kInvalidArgument},
      {"NaN safety",
       with([](auto& r) { r.safety = kNan; }),
       &workspace,
       {},
       ErrorCode::kInvalidArgument},
      {"infinite safety",
       with([](auto& r) { r.safety = kInf; }),
       &workspace,
       {},
       ErrorCode::kInvalidArgument},
      {"observations full", good, &workspace,
       full([](auto& w) { w.observations = kMaxCount - 1; }),
       ErrorCode::kOverflow},
      {"observed values full", good, &workspace,
       full([](auto& w) { w.observed_values = kMaxCount - 5; }),
       ErrorCode::kOverflow},
      {"assessments full", good, &workspace,
       full([](auto& w) { w.assessments = kMaxCount; }), ErrorCode::kOverflow},
      {"unavailable full", good, &workspace,
       full([](auto& w) { w.unavailable = kMaxCount; }), ErrorCode::kOverflow},
  };
  for (const Case& c : cases) {
    std::vector<std::int64_t> steps;
    Scripted observe{{1.0, 2.0, 3.0}, {1.0, 2.0, 3.0}, &steps};
    ErrorAssessment assessment = ErrorAssessment::Available(7.0, 8.0);
    EstimateWork work = c.work;
    EXPECT_EQ(
        EstimateStepDoubling(c.request, observe, *c.space, assessment, work)
            .code(),
        c.code)
        << c.what;
    EXPECT_TRUE(steps.empty()) << c.what;
    EXPECT_EQ(assessment.difference(), std::optional<double>(7.0)) << c.what;
    EXPECT_EQ(assessment.estimate(), std::optional<double>(8.0)) << c.what;
    EXPECT_TRUE(SameWork(work, c.work)) << c.what;
  }
  // The largest steps whose double does not overflow are accepted.
  std::vector<std::int64_t> steps;
  Scripted observe{{1.0, 2.0, 3.0}, {1.0, 2.0, 3.0}, &steps};
  ErrorAssessment assessment;
  EstimateWork work;
  StepDoublingRequest request = good;
  request.coarse_steps = largest;
  ASSERT_TRUE(
      EstimateStepDoubling(request, observe, workspace, assessment, work).ok());
  EXPECT_EQ(steps, (std::vector<std::int64_t>{largest, 2 * largest}));
  EXPECT_EQ(assessment.estimate(), std::optional<double>(0.0));
}

TEST(EstimateStepDoubling, AFailingObservationIsReturned) {
  EstimateWorkspace workspace = Workspace(2);
  for (const int fail_from : {1, 2}) {
    std::vector<std::int64_t> steps;
    Scripted observe{{1.0, 2.0}, {1.5, 2.0}, &steps, fail_from};
    ErrorAssessment assessment = ErrorAssessment::Available(7.0, 8.0);
    EstimateWork work;
    const Status status = EstimateStepDoubling(Applicable(1, 10, 1.0), observe,
                                               workspace, assessment, work);
    // The callback's own Status, message included.
    EXPECT_EQ(status.code(), ErrorCode::kNumerical);
    EXPECT_EQ(status.message(), "the solve failed");
    EXPECT_EQ(static_cast<int>(steps.size()), fail_from);
    EXPECT_TRUE(assessment.available());
    EXPECT_EQ(assessment.reason(), UnavailableReason::kNone);
    EXPECT_EQ(assessment.difference(), std::optional<double>(7.0));
    EXPECT_EQ(assessment.estimate(), std::optional<double>(8.0));
    EXPECT_EQ(work.observations, static_cast<std::uint64_t>(fail_from));
    EXPECT_EQ(work.observed_values,
              static_cast<std::uint64_t>(2 * (fail_from - 1)));
    EXPECT_EQ(work.assessments, 0U);
    EXPECT_EQ(work.unavailable, 0U);
  }
}

TEST(EstimateStepDoubling, AddsToTheWork) {
  EstimateWorkspace workspace = Workspace(2);
  EstimateWork work;
  work.observations = 5;
  work.observed_values = 7;
  work.assessments = 3;
  work.unavailable = 2;
  std::vector<std::int64_t> steps;
  Scripted observe{{1.0, 2.0}, {1.5, 2.0}, &steps};
  ErrorAssessment assessment;
  ASSERT_TRUE(EstimateStepDoubling(Applicable(1, 10, 1.0), observe, workspace,
                                   assessment, work)
                  .ok());
  EXPECT_EQ(work.observations, 7U);
  EXPECT_EQ(work.observed_values, 11U);
  EXPECT_EQ(work.assessments, 4U);
  EXPECT_EQ(work.unavailable, 2U);
  // The counts at the edge of room still succeed.
  work = EstimateWork();
  work.observations = kMaxCount - 2;
  work.observed_values = kMaxCount - 4;
  work.assessments = kMaxCount - 1;
  work.unavailable = kMaxCount - 1;
  steps.clear();
  ASSERT_TRUE(EstimateStepDoubling(Applicable(1, 10, 1.0), observe, workspace,
                                   assessment, work)
                  .ok());
  EXPECT_EQ(work.observations, kMaxCount);
  EXPECT_EQ(work.observed_values, kMaxCount);
  EXPECT_EQ(work.assessments, kMaxCount);
}

TEST(ErrorAssessment, CarriesANumberOnlyWhenAvailable) {
  const ErrorAssessment none;
  EXPECT_FALSE(none.available());
  EXPECT_EQ(none.reason(), UnavailableReason::kNotAssessed);
  EXPECT_EQ(none.estimate(), std::nullopt);
  EXPECT_EQ(none.difference(), std::nullopt);
  // kNone is no reason for an unavailable assessment.
  EXPECT_EQ(ErrorAssessment::Unavailable(UnavailableReason::kNone).reason(),
            UnavailableReason::kNotAssessed);
  EXPECT_FALSE(ErrorAssessment::Unavailable(UnavailableReason::kFineUnstable)
                   .estimate()
                   .has_value());
  const ErrorAssessment some = ErrorAssessment::Available(0.5, 0.25);
  EXPECT_TRUE(some.available());
  EXPECT_EQ(some.difference(), std::optional<double>(0.5));
  EXPECT_EQ(some.estimate(), std::optional<double>(0.25));
}

TEST(CreateEstimateWorkspace, HoldsTwoObservations) {
  for (const extent_t m : {extent_t{0}, extent_t{-1}}) {
    EXPECT_EQ(CreateEstimateWorkspace(m).status().code(), ErrorCode::kShape)
        << m;
  }
  const EstimateWorkspace workspace = Workspace(5);
  EXPECT_TRUE(workspace.holds_memory());
  EXPECT_EQ(workspace.values(), 5);
  EXPECT_EQ(workspace.coarse().size(), 5);
  EXPECT_EQ(workspace.fine().size(), 5);
  EXPECT_NE(workspace.coarse().data(), workspace.fine().data());
  const EstimateWorkspace empty;
  EXPECT_FALSE(empty.holds_memory());
  EXPECT_EQ(empty.values(), 0);
  // A moved-from workspace holds no memory, like a default-constructed
  // one, which the estimator refuses (RefusesBeforeAnyObservation).
  EstimateWorkspace moved = Workspace(2);
  const EstimateWorkspace target = std::move(moved);
  EXPECT_TRUE(target.holds_memory());
  // The moved-from state is what is under test.
  // NOLINTNEXTLINE(bugprone-use-after-move,clang-analyzer-cplusplus.Move)
  EXPECT_FALSE(moved.holds_memory());
}

// The observation operator must be nothrow-invocable with a prvalue
// std::int64_t and a const lvalue view, and return a Status.
struct MayThrow {
  Status operator()(std::int64_t /*steps*/, const ObservationView& /*out*/) {
    return Status::Ok();
  }
};
struct NoThrow {
  Status operator()(std::int64_t /*steps*/,
                    const ObservationView& /*out*/) noexcept {
    return Status::Ok();
  }
};
struct ReturnsBool {
  bool operator()(std::int64_t /*steps*/,
                  const ObservationView& /*out*/) noexcept {
    return true;
  }
};
struct TakesAReference {
  Status operator()(std::int64_t& /*steps*/,
                    const ObservationView& /*out*/) noexcept {
    return Status::Ok();
  }
};
static_assert(ObservationOperator<NoThrow>);
static_assert(!ObservationOperator<MayThrow>);
static_assert(!ObservationOperator<ReturnsBool>);
static_assert(!ObservationOperator<TakesAReference>);

}  // namespace
}  // namespace imce
