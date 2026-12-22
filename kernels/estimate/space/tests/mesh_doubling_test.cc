// SPDX-License-Identifier: Apache-2.0
// EstimateMeshDoubling() and ControlMeshDoubling() on observation operators
// whose values are known in closed form (CTX-K-ESTIMATE-SPACE A1). The
// synthetic operator observes O_N(i) = base_i + slope_i N^-q for meshes of
// N cells (N a power of two, so every value is exact in binary), whose
// pointwise differences, observed order and exact error are worked by hand
// below; expected estimates are computed in long double from those
// formulas, never by the code under test. The tests check the estimate
// formula with the algebraic bounds and the safety factor, every reason of
// assessment_unavailable, every refusal (with nothing observed and the
// outputs unchanged), the work counts, that the request is copied, and the
// refinement, budget, resolution and algebraic-error behaviour of the
// control.
#include "imce/kernels/estimate/mesh_doubling.h"

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <tuple>
#include <utility>
#include <vector>

#include "estimate_space_support.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/kernels/estimate/spatial_work.h"
#include "imce/kernels/estimate/step_doubling.h"

namespace imce {
namespace {

using estimate_space_test::ExpectRoundedUp;
using estimate_space_test::ExpectSameWork;
using estimate_space_test::SeededWork;
using estimate_space_test::Value;
using Reason = SpatialUnavailableReason;

constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();
// The observed order is the difference of two rounded base-2 logarithms of
// magnitude below 64: its rounding is at most a few units of 2^-46.
constexpr double kLogRounding = 1e-13;

// O_N(i) = base_i + slope_i N^-q, or, when `by_call` is not empty, the
// single value by_call[call]; the call with index `override_call` writes
// `override_value` into element 0 instead; the call with index `fail_call`
// fails with kNumerical without writing.
struct Synthetic {
  std::vector<double> by_call;
  std::vector<double> base{1.0, -2.0};
  std::vector<double> slope{3.0, 5.0};
  int q = 2;
  std::vector<double> algebraic;  // per call; 0 beyond its end
  int override_call = -1;
  double override_value = 0.0;
  int fail_call = -1;
  std::vector<std::int64_t> calls;

  Status operator()(std::int64_t cells, const ObservationView& out,
                    double& bound) noexcept {
    const auto call = static_cast<int>(calls.size());
    calls.push_back(cells);
    if (call == fail_call) {
      return Status(ErrorCode::kNumerical, "synthetic failure");
    }
    const double h = std::ldexp(1.0, -static_cast<int>(std::log2(cells)) * q);
    for (extent_t i = 0; i < out.size(); ++i) {
      out(i) = by_call.empty() ? base[static_cast<std::size_t>(i)] +
                                     (slope[static_cast<std::size_t>(i)] * h)
                               : by_call[static_cast<std::size_t>(call)];
    }
    if (call == override_call) {
      out(0) = override_value;
    }
    bound = static_cast<std::size_t>(call) < algebraic.size()
                ? algebraic[static_cast<std::size_t>(call)]
                : 0.0;
    return Status::Ok();
  }
};

MeshDoublingWorkspace Workspace(extent_t values = 2) {
  Result<MeshDoublingWorkspace> made = CreateMeshDoublingWorkspace(values);
  EXPECT_TRUE(made.ok());
  return std::move(made).value();
}

MeshDoublingRequest Request(std::int64_t coarse = 16) {
  MeshDoublingRequest request;
  request.order = 2;
  request.coarse_cells = coarse;
  request.resolved_cells = coarse;
  return request;
}

struct EstimateRun {
  Status status;
  SpatialAssessment assessment;
  SpatialEstimateWork work;
};

EstimateRun Estimate(const MeshDoublingRequest& request, Synthetic& observe,
                     const MeshDoublingWorkspace& workspace) {
  EstimateRun run;
  run.status = EstimateMeshDoubling(request, observe, workspace, run.assessment,
                                    run.work);
  return run;
}

void ExpectWork(const SpatialEstimateWork& work, std::uint64_t observations,
                std::uint64_t values, std::uint64_t assessments,
                std::uint64_t unavailable) {
  EXPECT_EQ(work.observations, observations);
  EXPECT_EQ(work.observed_values, values);
  EXPECT_EQ(work.assessments, assessments);
  EXPECT_EQ(work.unavailable, unavailable);
  EXPECT_EQ(work.residuals, 0U);
  EXPECT_EQ(work.algebraic_bounds, 0U);
  EXPECT_EQ(work.model_error_bounds, 0U);
}

// An available assessment that no refusal can produce, and the check that
// a refusal left it unchanged.
SpatialAssessment Seeded() {
  return SpatialAssessment::Available(7, 2.5, 0.25, 0.125, 0.0625, 0.1875);
}

void ExpectSeeded(const SpatialAssessment& assessment) {
  const SpatialAssessment seeded = Seeded();
  EXPECT_EQ(assessment.reason(), seeded.reason());
  EXPECT_EQ(assessment.cells(), seeded.cells());
  EXPECT_EQ(assessment.observed_order(), seeded.observed_order());
  EXPECT_EQ(assessment.difference(), seeded.difference());
  EXPECT_EQ(assessment.discretisation(), seeded.discretisation());
  EXPECT_EQ(assessment.algebraic(), seeded.algebraic());
  EXPECT_EQ(assessment.estimate(), seeded.estimate());
}

void ExpectUnavailable(const EstimateRun& run, Reason reason,
                       std::int64_t cells) {
  ASSERT_TRUE(run.status.ok()) << run.status.message();
  EXPECT_FALSE(run.assessment.available());
  EXPECT_EQ(run.assessment.reason(), reason);
  EXPECT_EQ(run.assessment.cells(), cells);
  EXPECT_FALSE(run.assessment.estimate().has_value());
  EXPECT_FALSE(run.assessment.discretisation().has_value());
  EXPECT_FALSE(run.assessment.algebraic().has_value());
  EXPECT_FALSE(run.assessment.difference().has_value());
  EXPECT_FALSE(run.assessment.observed_order().has_value());
}

TEST(SpatialAssessment, DefaultIsNotAssessed) {
  const SpatialAssessment none;
  EXPECT_FALSE(none.available());
  EXPECT_EQ(none.reason(), Reason::kNotAssessed);
  EXPECT_EQ(none.cells(), 0);
  EXPECT_FALSE(none.estimate().has_value());
  EXPECT_EQ(SpatialAssessment::Unavailable(Reason::kNone, 4).reason(),
            Reason::kNotAssessed);
}

TEST(MeshDoublingWorkspace, ThreeLevelsOrNone) {
  EXPECT_EQ(CreateMeshDoublingWorkspace(0).status().code(), ErrorCode::kShape);
  const MeshDoublingWorkspace workspace = Workspace(3);
  EXPECT_TRUE(workspace.holds_memory());
  EXPECT_EQ(workspace.values(), 3);
  for (int i = 0; i < 3; ++i) {
    EXPECT_EQ(workspace.level(i).size(), 3);
  }
  EXPECT_EQ(workspace.level(3).size(), 0);
  EXPECT_EQ(workspace.level(-1).size(), 0);
  EXPECT_FALSE(MeshDoublingWorkspace().holds_memory());
}

// N = 16, q = 2: O_16 - O_32 = slope (1/256 - 1/1024) = slope 3/1024 and
// O_32 - O_64 = slope 3/4096, so d1 = 15/1024 and d2 = 15/4096 (element 1,
// slope 5), the observed order is exactly 2, eta_h = d2 / 3 = 5/4096, and
// the exact error of O_64 is slope / 4096, at most 5/4096: effectivity 1.
TEST(EstimateMeshDoubling, EstimatesTheFinestErrorFromTheFinerDifference) {
  Synthetic observe;
  const MeshDoublingWorkspace workspace = Workspace();
  const EstimateRun run = Estimate(Request(), observe, workspace);
  ASSERT_TRUE(run.status.ok());
  ASSERT_TRUE(run.assessment.available());
  EXPECT_EQ(run.assessment.reason(), Reason::kNone);
  EXPECT_EQ(observe.calls, (std::vector<std::int64_t>{16, 32, 64}));
  EXPECT_EQ(run.assessment.cells(), 64);
  // log2(15/1024) - log2(15/4096), each logarithm rounded.
  EXPECT_NEAR(Value(run.assessment.observed_order()), 2.0, kLogRounding);
  EXPECT_EQ(Value(run.assessment.difference()), 15.0 / 4096.0);
  EXPECT_EQ(Value(run.assessment.algebraic()), 0.0);
  ExpectRoundedUp(Value(run.assessment.discretisation()), 5.0L / 4096.0L);
  ExpectRoundedUp(Value(run.assessment.estimate()), 5.0L / 4096.0L);
  // The observations stay in the workspace, coarse to fine.
  EXPECT_EQ(workspace.level(2)(1), -2.0 + (5.0 / 4096.0));
  ExpectWork(run.work, 3, 6, 1, 0);
}

// With s = 1.5 and the bounds (alpha_N, alpha_2N, alpha_4N) =
// (2^-10, 2^-20, 2^-21): eta_h = 1.5 (15/4096 + 2^-20 + 2^-21) / 3 and
// eta = eta_h + 2^-21 (alpha_N enters neither).
TEST(EstimateMeshDoubling, AddsTheAlgebraicBoundsAndTheSafetyFactor) {
  Synthetic observe;
  observe.algebraic = {0x1p-10, 0x1p-20, 0x1p-21};
  MeshDoublingRequest request = Request();
  request.safety = 1.5;
  const EstimateRun run = Estimate(request, observe, Workspace());
  ASSERT_TRUE(run.assessment.available());
  const long double eta_h =
      1.5L * (15.0L / 4096.0L + 0x1p-20L + 0x1p-21L) / 3.0L;
  ExpectRoundedUp(Value(run.assessment.discretisation()), eta_h);
  ExpectRoundedUp(Value(run.assessment.estimate()), eta_h + 0x1p-21L);
  EXPECT_EQ(Value(run.assessment.algebraic()), 0x1p-21);
}

// Orders 1 and 3 with matching observations: d2 = slope (2^-5q - 2^-6q)
// for N = 16 at q, so eta_h = d2 / (2^q - 1) = slope 2^-6q.
TEST(EstimateMeshDoubling, UsesTheDesignOrder) {
  for (const int q : {1, 3}) {
    Synthetic observe;
    observe.q = q;
    MeshDoublingRequest request = Request();
    request.order = q;
    const EstimateRun run = Estimate(request, observe, Workspace());
    ASSERT_TRUE(run.assessment.available()) << q;
    EXPECT_NEAR(Value(run.assessment.observed_order()), static_cast<double>(q),
                kLogRounding);
    ExpectRoundedUp(Value(run.assessment.estimate()),
                    5.0L * std::ldexp(1.0L, -6 * q));
  }
}

// The order tolerance is inclusive. Observations 0, 2^-a, 2^-a + 2^-b give
// d1 = 2^-a and d2 = 2^-b, so the observed order b - a is exact. With
// tolerance 1 and design order 2, the observed orders 1 and 3 are accepted
// (eta = 2^-b / 3) and 0.5 below or above them is not.
TEST(EstimateMeshDoubling, AcceptsObservedOrdersWithinTheTolerance) {
  for (const auto& [a, b, accepted] :
       {std::tuple{8, 9, true}, std::tuple{8, 11, true},
        std::tuple{8, 12, false}, std::tuple{8, 8, false}}) {
    Synthetic observe;
    const double first = std::ldexp(1.0, -a);
    observe.by_call = {0.0, first, first + std::ldexp(1.0, -b)};
    MeshDoublingRequest request = Request();
    request.order_tolerance = 1.0;
    const EstimateRun run = Estimate(request, observe, Workspace(1));
    EXPECT_EQ(run.assessment.available(), accepted) << a << " " << b;
    if (accepted) {
      EXPECT_EQ(Value(run.assessment.observed_order()),
                static_cast<double>(b - a));
      ExpectRoundedUp(Value(run.assessment.estimate()),
                      std::ldexp(1.0L, -b) / 3.0L);
    } else {
      ExpectUnavailable(run, Reason::kNotAsymptotic, 64);
    }
  }
}

TEST(EstimateMeshDoubling, IsUnavailableWithoutOrderOrResolution) {
  Synthetic observe;
  MeshDoublingRequest request = Request();
  request.order = 0;
  EstimateRun run = Estimate(request, observe, Workspace());
  ExpectUnavailable(run, Reason::kNoOrder, 64);
  request.order = -3;
  run = Estimate(request, observe, Workspace());
  ExpectUnavailable(run, Reason::kNoOrder, 64);
  request = Request();
  request.resolved_cells = 17;
  run = Estimate(request, observe, Workspace());
  ExpectUnavailable(run, Reason::kUnresolved, 64);
  EXPECT_TRUE(observe.calls.empty());
  ExpectWork(run.work, 0, 0, 0, 1);
}

TEST(EstimateMeshDoubling, IsUnavailableForNonFiniteObservations) {
  for (const int call : {0, 1, 2}) {
    for (const double value : {kNan, kInf, -kInf}) {
      Synthetic observe;
      observe.override_call = call;
      observe.override_value = value;
      const EstimateRun run = Estimate(Request(), observe, Workspace());
      ExpectUnavailable(run, Reason::kNonFiniteObservation, 64);
      ExpectWork(run.work, 3, 6, 0, 1);
    }
  }
}

TEST(EstimateMeshDoubling, IsUnavailableForAnInvalidAlgebraicBound) {
  for (const int call : {0, 1, 2}) {
    for (const double value : {-1.0, -0x1p-1074, kNan, kInf}) {
      Synthetic observe;
      observe.algebraic = {0.0, 0.0, 0.0};
      observe.algebraic[static_cast<std::size_t>(call)] = value;
      const EstimateRun run = Estimate(Request(), observe, Workspace());
      ExpectUnavailable(run, Reason::kInvalidAlgebraicBound, 64);
    }
  }
}

TEST(EstimateMeshDoubling, IsUnavailableOutsideTheAsymptoticRegime) {
  // d1 = 0: the coarse observation equals the middle one.
  Synthetic coarse_equal;
  coarse_equal.base = {1.0};
  coarse_equal.slope = {3.0};
  coarse_equal.override_call = 0;
  coarse_equal.override_value = 1.0 + (3.0 / 1024.0);
  EstimateRun run = Estimate(Request(), coarse_equal, Workspace(1));
  ExpectUnavailable(run, Reason::kNotAsymptotic, 64);
  // d2 = 0: constant observations.
  Synthetic constant;
  constant.slope = {0.0, 0.0};
  run = Estimate(Request(), constant, Workspace());
  ExpectUnavailable(run, Reason::kNotAsymptotic, 64);
  // Observed order 1 against design order 2 (tolerance 0.25).
  Synthetic first_order;
  first_order.q = 1;
  run = Estimate(Request(), first_order, Workspace());
  ExpectUnavailable(run, Reason::kNotAsymptotic, 64);
}

// d2 = 15/4096 is the floor itself: at most the floor gives kBelowFloor;
// the next double below it as the floor leaves the estimate available.
TEST(EstimateMeshDoubling, IsUnavailableAtOrBelowTheDifferenceFloor) {
  Synthetic observe;
  MeshDoublingRequest request = Request();
  request.difference_floor = 15.0 / 4096.0;
  EstimateRun run = Estimate(request, observe, Workspace());
  ExpectUnavailable(run, Reason::kBelowFloor, 64);
  request.difference_floor = std::nextafter(15.0 / 4096.0, 0.0);
  run = Estimate(request, observe, Workspace());
  EXPECT_TRUE(run.assessment.available());
}

TEST(EstimateMeshDoubling, IsUnavailableForANonFiniteDifferenceOrEstimate) {
  // O_16 - O_32 overflows: -1.5e308 against +1.5e308.
  Synthetic overflow;
  overflow.base = {1.5e308};
  overflow.slope = {0.0};
  overflow.override_call = 0;
  overflow.override_value = -1.5e308;
  EstimateRun run = Estimate(Request(), overflow, Workspace(1));
  ExpectUnavailable(run, Reason::kNonFiniteEstimate, 64);
  // Finite differences whose estimate overflows: d2 = 2^1020 3/4096 ...
  // with slope 2^1022 and s = 2^20 the estimate exceeds the largest double.
  Synthetic large;
  large.base = {0.0};
  large.slope = {0x1p1022};
  MeshDoublingRequest request = Request();
  request.safety = 0x1p20;
  run = Estimate(request, large, Workspace(1));
  ExpectUnavailable(run, Reason::kNonFiniteEstimate, 64);
}

TEST(EstimateMeshDoubling, RefusesInvalidRequestsBeforeObserving) {
  std::vector<MeshDoublingRequest> invalid;
  for (const std::int64_t cells :
       {std::int64_t{0}, std::int64_t{-1},
        (std::numeric_limits<std::int64_t>::max() / 4) + 1}) {
    invalid.push_back(Request());
    invalid.back().coarse_cells = cells;
    invalid.back().resolved_cells = 0;
  }
  invalid.push_back(Request());
  invalid.back().resolved_cells = -1;
  invalid.push_back(Request());
  invalid.back().order = 53;
  for (const double value : {kNan, kInf, -1.0}) {
    invalid.push_back(Request());
    invalid.back().order_tolerance = value;
    invalid.push_back(Request());
    invalid.back().difference_floor = value;
  }
  for (const double value : {0.0, -1.0, kNan, kInf}) {
    invalid.push_back(Request());
    invalid.back().safety = value;
  }
  for (const MeshDoublingRequest& request : invalid) {
    Synthetic observe;
    SpatialAssessment assessment = Seeded();
    SpatialEstimateWork work = SeededWork();
    const Status status =
        EstimateMeshDoubling(request, observe, Workspace(), assessment, work);
    EXPECT_EQ(status.code(), ErrorCode::kInvalidArgument);
    EXPECT_TRUE(observe.calls.empty());
    ExpectSeeded(assessment);
    ExpectSameWork(work, SeededWork());
  }
  // A workspace without memory.
  Synthetic observe;
  SpatialAssessment assessment = Seeded();
  SpatialEstimateWork work = SeededWork();
  EXPECT_EQ(EstimateMeshDoubling(Request(), observe, MeshDoublingWorkspace(),
                                 assessment, work)
                .code(),
            ErrorCode::kInvalidArgument);
  EXPECT_TRUE(observe.calls.empty());
  ExpectSeeded(assessment);
  ExpectSameWork(work, SeededWork());
}

TEST(EstimateMeshDoubling, RefusesCountsWithoutRoom) {
  constexpr std::uint64_t kMax = std::numeric_limits<std::uint64_t>::max();
  for (int field = 0; field < 4; ++field) {
    Synthetic observe;
    SpatialAssessment assessment = Seeded();
    SpatialEstimateWork work = SeededWork();
    std::uint64_t* const counts[] = {&work.observations, &work.observed_values,
                                     &work.assessments, &work.unavailable};
    *counts[field] = (field < 2) ? kMax - 2 : kMax;
    const SpatialEstimateWork before = work;
    EXPECT_EQ(
        EstimateMeshDoubling(Request(), observe, Workspace(), assessment, work)
            .code(),
        ErrorCode::kOverflow)
        << field;
    EXPECT_TRUE(observe.calls.empty());
    ExpectSameWork(work, before);
    ExpectSeeded(assessment);
  }
}

TEST(EstimateMeshDoubling, ReturnsAFailingObservationUnchanged) {
  for (const int call : {0, 1, 2}) {
    Synthetic observe;
    observe.fail_call = call;
    SpatialAssessment assessment =
        SpatialAssessment::Unavailable(Reason::kUnresolved, 7);
    SpatialEstimateWork work;
    const Status status =
        EstimateMeshDoubling(Request(), observe, Workspace(), assessment, work);
    EXPECT_EQ(status.code(), ErrorCode::kNumerical);
    EXPECT_EQ(status.message(), "synthetic failure");
    EXPECT_EQ(observe.calls.size(), static_cast<std::size_t>(call) + 1);
    EXPECT_EQ(assessment.cells(), 7);
    ExpectWork(work, static_cast<std::uint64_t>(call) + 1,
               2 * static_cast<std::uint64_t>(call), 0, 0);
  }
}

// The callback sets the caller's order to 0 during the first observation:
// the estimate still uses the copy taken on entry.
TEST(EstimateMeshDoubling, CopiesTheRequestOnEntry) {
  MeshDoublingRequest request = Request();
  Synthetic inner;
  auto observe = [&](std::int64_t cells, const ObservationView& out,
                     double& bound) noexcept {
    request.order = 0;
    request.coarse_cells = 1;
    return inner(cells, out, bound);
  };
  SpatialAssessment assessment;
  SpatialEstimateWork work;
  ASSERT_TRUE(
      EstimateMeshDoubling(request, observe, Workspace(), assessment, work)
          .ok());
  EXPECT_TRUE(assessment.available());
  EXPECT_EQ(inner.calls, (std::vector<std::int64_t>{16, 32, 64}));
}

MeshControlRequest Control(double tolerance, std::int64_t max_cells) {
  MeshControlRequest request;
  request.estimate = Request(4);
  request.estimate.resolved_cells = 16;
  request.tolerance = tolerance;
  request.max_cells = max_cells;
  return request;
}

struct ControlRun {
  Status status;
  MeshControlResult result;
  SpatialEstimateWork work;
};

ControlRun Controlled(const MeshControlRequest& request, Synthetic& observe) {
  ControlRun run;
  const MeshDoublingWorkspace workspace =
      Workspace(static_cast<extent_t>(observe.base.size()));
  run.status =
      ControlMeshDoubling(request, observe, workspace, run.result, run.work);
  return run;
}

// From N = 4 the control skips to N = 16 (resolved) without observing.
// Levels: (16, 32, 64) gives eta = 5/4096 (above 2^-10 = 4/4096), then
// (32, 64, 128) observes only 128 and gives eta = 5/16384, at most the
// tolerance 2^-10: met at 128 cells.
TEST(ControlMeshDoubling, RefinesUntilTheEstimateMeetsTheTolerance) {
  Synthetic observe;
  const ControlRun run = Controlled(Control(0x1p-10, 1 << 20), observe);
  ASSERT_TRUE(run.status.ok()) << run.status.message();
  EXPECT_EQ(run.result.outcome, ControlOutcome::kMet);
  EXPECT_EQ(observe.calls, (std::vector<std::int64_t>{16, 32, 64, 128}));
  EXPECT_EQ(run.result.assessment.cells(), 128);
  ExpectRoundedUp(Value(run.result.assessment.estimate()), 5.0L / 16384.0L);
  ExpectWork(run.work, 4, 8, 2, 0);
}

// A budget of 64 cells allows one level; its estimate 5/4096 exceeds
// 2^-10: not met, with that assessment.
TEST(ControlMeshDoubling, EndsNotMetAtTheBudget) {
  Synthetic observe;
  const ControlRun run = Controlled(Control(0x1p-10, 127), observe);
  ASSERT_TRUE(run.status.ok());
  EXPECT_EQ(run.result.outcome, ControlOutcome::kNotMet);
  EXPECT_EQ(observe.calls, (std::vector<std::int64_t>{16, 32, 64}));
  EXPECT_EQ(run.result.assessment.cells(), 64);
  ExpectRoundedUp(Value(run.result.assessment.estimate()), 5.0L / 4096.0L);
}

// The algebraic bound of every observation is 2^-12, so eta >= 2^-12 on
// every level, above the tolerance 2^-13 although the discretisation part
// alone falls below it from (64, 128, 256) on: the algebraic error keeps
// the target from being met.
TEST(ControlMeshDoubling, CountsTheAlgebraicError) {
  Synthetic observe;
  observe.algebraic = std::vector<double>(16, 0x1p-12);
  const ControlRun run = Controlled(Control(0x1p-13, 1024), observe);
  ASSERT_TRUE(run.status.ok());
  EXPECT_EQ(run.result.outcome, ControlOutcome::kNotMet);
  EXPECT_EQ(observe.calls,
            (std::vector<std::int64_t>{16, 32, 64, 128, 256, 512, 1024}));
  EXPECT_GE(Value(run.result.assessment.estimate()), 0x1p-12);
  EXPECT_LT(
      Value(run.result.assessment.discretisation()) - ((0x1p-12 * 2.0) / 3.0),
      0x1p-13);
  // Without the algebraic bounds the same control is met at 256 cells.
  Synthetic exact;
  const ControlRun met = Controlled(Control(0x1p-13, 1024), exact);
  EXPECT_EQ(met.result.outcome, ControlOutcome::kMet);
  EXPECT_EQ(met.result.assessment.cells(), 256);
}

TEST(ControlMeshDoubling, IsUnavailableWithoutAnAvailableEstimate) {
  // Unresolved within the budget: N = 4 doubles to 8 without observing;
  // N = 16 would need 64 cells, above the budget of 63.
  Synthetic observe;
  ControlRun run = Controlled(Control(1.0, 63), observe);
  ASSERT_TRUE(run.status.ok());
  EXPECT_EQ(run.result.outcome, ControlOutcome::kUnavailable);
  EXPECT_EQ(run.result.assessment.reason(), Reason::kUnresolved);
  EXPECT_EQ(run.result.assessment.cells(), 32);
  EXPECT_TRUE(observe.calls.empty());
  ExpectWork(run.work, 0, 0, 0, 1);
  // No order.
  MeshControlRequest request = Control(1.0, 1024);
  request.estimate.order = 0;
  run = Controlled(request, observe);
  EXPECT_EQ(run.result.outcome, ControlOutcome::kUnavailable);
  EXPECT_EQ(run.result.assessment.reason(), Reason::kNoOrder);
  EXPECT_TRUE(observe.calls.empty());
  // Constant observations: every level is kNotAsymptotic.
  Synthetic constant;
  constant.slope = {0.0, 0.0};
  run = Controlled(Control(1.0, 256), constant);
  EXPECT_EQ(run.result.outcome, ControlOutcome::kUnavailable);
  EXPECT_EQ(run.result.assessment.reason(), Reason::kNotAsymptotic);
  EXPECT_EQ(constant.calls, (std::vector<std::int64_t>{16, 32, 64, 128, 256}));
  ExpectWork(run.work, 5, 10, 0, 3);
}

TEST(ControlMeshDoubling, RefusesAnInvalidToleranceOrBudget) {
  const MeshDoublingWorkspace workspace = Workspace();
  for (const auto& [tolerance, max_cells] :
       {std::pair{0.0, std::int64_t{1024}}, std::pair{-1.0, std::int64_t{1024}},
        std::pair{kNan, std::int64_t{1024}},
        std::pair{kInf, std::int64_t{1024}},
        std::pair{1.0, std::int64_t{15}}}) {
    Synthetic observe;
    MeshControlResult result;
    result.outcome = ControlOutcome::kMet;
    result.assessment = Seeded();
    SpatialEstimateWork work = SeededWork();
    EXPECT_EQ(ControlMeshDoubling(Control(tolerance, max_cells), observe,
                                  workspace, result, work)
                  .code(),
              ErrorCode::kInvalidArgument);
    EXPECT_TRUE(observe.calls.empty());
    EXPECT_EQ(result.outcome, ControlOutcome::kMet);
    ExpectSeeded(result.assessment);
    ExpectSameWork(work, SeededWork());
  }
  // The estimate's own refusals apply.
  Synthetic observe;
  MeshControlRequest request = Control(1.0, 1024);
  request.estimate.safety = 0.0;
  MeshControlResult result;
  result.outcome = ControlOutcome::kMet;
  result.assessment = Seeded();
  SpatialEstimateWork work = SeededWork();
  EXPECT_EQ(
      ControlMeshDoubling(request, observe, workspace, result, work).code(),
      ErrorCode::kInvalidArgument);
  EXPECT_TRUE(observe.calls.empty());
  EXPECT_EQ(result.outcome, ControlOutcome::kMet);
  ExpectSeeded(result.assessment);
  ExpectSameWork(work, SeededWork());
}

TEST(ControlMeshDoubling, ReturnsAFailingObservation) {
  Synthetic observe;
  observe.fail_call = 3;  // the 128-cell mesh of the second level
  MeshControlResult result;
  result.outcome = ControlOutcome::kNotMet;
  SpatialEstimateWork work;
  const Status status = ControlMeshDoubling(Control(0x1p-10, 1024), observe,
                                            Workspace(), result, work);
  EXPECT_EQ(status.code(), ErrorCode::kNumerical);
  EXPECT_EQ(result.outcome, ControlOutcome::kNotMet);
  ExpectWork(work, 4, 6, 1, 0);
}

}  // namespace
}  // namespace imce
