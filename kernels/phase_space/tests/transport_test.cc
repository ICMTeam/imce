// SPDX-License-Identifier: Apache-2.0
// Tests of kernels.phase_space (CTX-K-PHASE-SPACE A1). The same source runs
// on the host and, in the CUDA build (nvcc, IMCE_PHASE_SPACE_REQUIRE_DEVICE),
// on the device; in a CPU-only build the device cases return at once and
// DeviceWorkIsRefusedWithoutTheDevice checks that device work is refused.
//
// Benchmark D1 (docs/mathematics/benchmarks.md): free transport with
// velocities +1 and -1 (weights 1/2) on the periodic unit interval, initial
// intensities 1 + cos(2 pi x)/2 at the cell centres x_i = (i + 1/2)/N, CFL
// 1/2 (Courant numbers +1/2 and -1/2), N/4 steps to t = 1/8, and the moment
// J = (1/N) sum rho_i cos(2 pi x_i) against the exact sqrt(2)/8. The
// expected values are not computed by the code under test:
// - the D1 errors of both schemes are the frozen rows of
//   benchmarks/references/D/expected.json (80-digit Fourier analysis of
//   reference_d.py, CTX-REF-D), read through transport_declared.h; the test
//   first checks that these are the frozen files (their SHA-256 equals
//   research/interfaces/ref-D.json, whose directory digest
//   research/interfaces/parity-transport.json records);
// - the spatial error against the translated intensities
//   1 + cos(2 pi (x -+ t))/2 is bounded by the Fourier amplitude of the
//   benchmark's amplification factors, evaluated here in complex
//   arithmetic: the discrete solution is 1 + Re(G^k e^{2 pi i x_i})/2
//   exactly in exact arithmetic, so the error at x_i is Re(z e^{2 pi i
//   x_i})/2 with z = G^k - e^{-2 pi i t}, and its maximum over the N
//   centres, spaced 2 pi/N in phase, lies in [|z| cos(pi/N), |z|]/2;
// - the small cases are stated by hand on exactly representable data.
#include "imce/kernels/phase_space/transport.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <iostream>
#include <limits>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/annotations.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/device.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/runtime/parallel.h"
#include "transport_declared.h"

namespace {

using imce::Buffer;
using imce::ErrorCode;
using imce::index_t;
using imce::MemorySpace;
using imce::Result;
using imce::Status;
using imce::TransportScheme;
using imce::View;
namespace declared = imce::phase_space_declared;

#ifdef IMCE_PHASE_SPACE_REQUIRE_DEVICE
constexpr bool kDeviceBuild = true;
#else
constexpr bool kDeviceBuild = false;
#endif

// The computed D1 errors agree with the frozen ones to this: they differ by
// the rounding of at most 64 steps on values of order 1 (below 1e-16
// measured with an independent binary64 stencil in Python), far below the
// smallest frozen error, 1.0e-5.
constexpr double kReferenceAgreement = 1e-13;
// The spatial error bounds [|z| cos(pi/N), |z|]/2 hold to this: the
// rounding of the steps and of the complex evaluation (below 1e-15
// measured; the upwind maximum sits on the lower bound).
constexpr double kBoundSlack = 1e-13;
// Observed orders lie within this of the design order: on the D1 grids the
// frozen moment orders deviate by at most 0.064 (Lax-Wendroff, 32/64
// cells) and the spatial orders by at most 0.018 (upwind, 32/64).
constexpr double kOrderBand = 0.1;
// The computed orders agree with the orders of the frozen errors to this:
// the errors agree to kReferenceAgreement, a relative 1e-8 at 1.0e-5.
constexpr double kOrderAgreement = 1e-6;
// The D1 target of benchmarks.md (ref-D.json /d1/target).
constexpr double kTarget = 0.001;

// Whether work in `space` must succeed in this build.
constexpr bool Runs(MemorySpace space) {
  return space == MemorySpace::kHost || kDeviceBuild;
}

MemorySpace Other(MemorySpace space) {
  return space == MemorySpace::kHost ? MemorySpace::kDevice
                                     : MemorySpace::kHost;
}

// A new buffer in `space` holding `values`, copied there from the host.
Result<Buffer<double>> Place(MemorySpace space,
                             const std::vector<double>& values) {
  const auto size = static_cast<index_t>(values.size());
  Result<Buffer<double>> host =
      imce::CreateBuffer<double>(MemorySpace::kHost, size);
  if (!host.ok()) {
    return host;
  }
  for (index_t i = 0; i < size; ++i) {
    host->view()[i] = values[static_cast<std::size_t>(i)];
  }
  Result<Buffer<double>> placed = imce::CreateBuffer<double>(space, size);
  if (!placed.ok()) {
    return placed;
  }
  Status copied = imce::Copy(*host, *placed);
  if (!copied.ok()) {
    return copied;
  }
  return placed;
}

// The values of `buffer`, copied to the host after Fence of its space.
Result<std::vector<double>> Fetch(const Buffer<double>& buffer) {
  Status fenced = imce::Fence(buffer.space());
  if (!fenced.ok()) {
    return fenced;
  }
  Result<Buffer<double>> host =
      imce::CreateBuffer<double>(MemorySpace::kHost, buffer.size());
  if (!host.ok()) {
    return host.status();
  }
  Status copied = imce::Copy(buffer, *host);
  if (!copied.ok()) {
    return copied;
  }
  std::vector<double> values;
  values.reserve(static_cast<std::size_t>(host->size()));
  for (index_t i = 0; i < host->size(); ++i) {
    values.push_back(host->view()[i]);
  }
  return values;
}

// One TransportStep() of `in` in `space`; the results on the host.
Result<std::vector<double>> Step(MemorySpace space, TransportScheme scheme,
                                 double courant,
                                 const std::vector<double>& in) {
  Result<Buffer<double>> f = Place(space, in);
  if (!f.ok()) {
    return f.status();
  }
  Result<Buffer<double>> out =
      imce::CreateBuffer<double>(space, static_cast<index_t>(in.size()));
  if (!out.ok()) {
    return out.status();
  }
  const imce::Launched launched =
      imce::TransportStep(space, scheme, courant, f->view(), out->view());
  if (!launched.ok()) {
    return launched.status();
  }
  return Fetch(*out);
}

// The outcome of D1 on N cells with one scheme in one space.
struct D1Run {
  std::vector<double> plus;   // intensities of v = +1 at t = 1/8
  std::vector<double> minus;  // intensities of v = -1 at t = 1/8
  double moment = 0.0;        // J
};

double Centre(index_t i, index_t n) {
  return (static_cast<double>(i) + 0.5) / static_cast<double>(n);
}

// D1 in `space`: both velocities in one direction-major layout of 2N
// values, N/4 steps of each block, the density with weights 1/2 and the
// midpoint moment against cos(2 pi x_i).
Result<D1Run> RunD1(MemorySpace space, TransportScheme scheme, index_t n,
                    index_t steps) {
  std::vector<double> initial(static_cast<std::size_t>(2 * n));
  std::vector<double> test(static_cast<std::size_t>(n));
  for (index_t i = 0; i < n; ++i) {
    const double c = std::cos(2.0 * std::numbers::pi * Centre(i, n));
    initial[static_cast<std::size_t>(i)] = 1.0 + (0.5 * c);
    initial[static_cast<std::size_t>(n + i)] = 1.0 + (0.5 * c);
    test[static_cast<std::size_t>(i)] = c;
  }
  Result<Buffer<double>> a = Place(space, initial);
  if (!a.ok()) {
    return a.status();
  }
  Result<Buffer<double>> b = imce::CreateBuffer<double>(space, 2 * n);
  if (!b.ok()) {
    return b.status();
  }
  View<double> from = a->view();
  View<double> to = b->view();
  constexpr std::array<double, 2> kCourant = {0.5, -0.5};
  for (index_t k = 0; k < steps; ++k) {
    for (index_t d = 0; d < 2; ++d) {
      const imce::Launched launched = imce::TransportStep(
          space, scheme, kCourant[static_cast<std::size_t>(d)],
          from.Sub(d * n, n), to.Sub(d * n, n));
      if (!launched.ok()) {
        return launched.status();
      }
    }
    std::swap(from, to);
  }
  const Buffer<double>& last = from.data() == a->view().data() ? *a : *b;
  Result<Buffer<double>> weights = Place(space, {0.5, 0.5});
  if (!weights.ok()) {
    return weights.status();
  }
  Result<Buffer<double>> rho = imce::CreateBuffer<double>(space, n);
  if (!rho.ok()) {
    return rho.status();
  }
  const imce::Launched density =
      imce::Density(space, from, weights->view(), rho->view());
  if (!density.ok()) {
    return density.status();
  }
  Result<Buffer<double>> phi = Place(space, test);
  if (!phi.ok()) {
    return phi.status();
  }
  Status fenced = imce::Fence(space);
  if (!fenced.ok()) {
    return fenced;
  }
  Result<double> moment =
      imce::MidpointMoment(space, 1.0, rho->view(), phi->view());
  if (!moment.ok()) {
    return moment.status();
  }
  Result<std::vector<double>> values = Fetch(last);
  if (!values.ok()) {
    return values.status();
  }
  D1Run run;
  run.plus.assign(values->begin(), values->begin() + n);
  run.minus.assign(values->begin() + n, values->end());
  run.moment = *moment;
  return run;
}

// The one-step amplification factor of `scheme` for v = +1, r = 1/2, at the
// mode theta = 2 pi/N (benchmarks.md, D1).
std::complex<double> Amplification(TransportScheme scheme, index_t n) {
  const double theta = 2.0 * std::numbers::pi / static_cast<double>(n);
  const double r = 0.5;
  if (scheme == TransportScheme::kUpwind) {
    return 1.0 - (r * (1.0 - std::polar(1.0, -theta)));
  }
  return {1.0 + (r * r * (std::cos(theta) - 1.0)), -r * std::sin(theta)};
}

// |z|/2, z = G^k - e^{-2 pi i t}: the amplitude of the spatial error of D1
// after k steps (file comment); the same for v = -1 (conjugates).
double SpatialAmplitude(TransportScheme scheme, index_t n, index_t steps) {
  const std::complex<double> g = Amplification(scheme, n);
  std::complex<double> power = 1.0;
  for (index_t k = 0; k < steps; ++k) {
    power *= g;
  }
  const double t = 0.125;
  return std::abs(power - std::polar(1.0, -2.0 * std::numbers::pi * t)) / 2.0;
}

// The largest |f_i - (1 + cos(2 pi (x_i - v t))/2)| over the centres.
double SpatialError(const std::vector<double>& f, double velocity) {
  const auto n = static_cast<index_t>(f.size());
  double largest = 0.0;
  for (index_t i = 0; i < n; ++i) {
    const double exact =
        1.0 + (0.5 * std::cos(2.0 * std::numbers::pi *
                              (Centre(i, n) - (velocity * 0.125))));
    const double value = f[static_cast<std::size_t>(i)];
    // A NaN would be dropped by std::max: every value must be finite.
    EXPECT_TRUE(std::isfinite(value)) << "cell " << i;
    largest = std::max(largest, std::fabs(value - exact));
  }
  return largest;
}

// ---------------------------------------------------------------------------
// The declarations the tests read.

// parity-transport.json names the frozen D references that ref-D.json
// describes, and the files read when configured are those ref-D.json pins.
TEST(Declared, ReferencesAreTheFrozenDFiles) {
  EXPECT_EQ(declared::kReferenceSha256, declared::kRefDSha256);
  EXPECT_EQ(declared::kReferencePath, "benchmarks/references/D");
  EXPECT_EQ(declared::kRefDPath, "benchmarks/references/D");
  EXPECT_EQ(declared::kCasesSha256, declared::kRefDCasesSha256);
  EXPECT_EQ(declared::kExpectedSha256, declared::kRefDExpectedSha256);
}

// D1 as ref-D.json states it: t = 1/8, CFL 1/2, 32, 64, 128 and 256 cells,
// target 0.001; expected.json has one row per grid with N/4 steps
// (t / (CFL h) = N/4) and the exact moment sqrt(2)/8; parity-transport.json
// tests the same grids with design orders 1 and 2.
TEST(Declared, D1IsTheBenchmark) {
  EXPECT_EQ(declared::kRefDTime, "1/8");
  EXPECT_EQ(declared::kRefDCfl, "1/2");
  EXPECT_EQ(declared::kRefDTarget, "0.001");
  constexpr std::array<int, 4> kGrids = {32, 64, 128, 256};
  EXPECT_TRUE(std::ranges::equal(declared::kRefDCells, kGrids));
  EXPECT_TRUE(std::ranges::equal(declared::kCells, kGrids));
  ASSERT_EQ(declared::kRows.size(), kGrids.size());
  for (std::size_t j = 0; j < kGrids.size(); ++j) {
    EXPECT_EQ(declared::kRows[j].cells, kGrids[j]);
    EXPECT_EQ(declared::kRows[j].steps, kGrids[j] / 4);
  }
  EXPECT_NEAR(declared::kExactMoment, std::numbers::sqrt2 / 8.0, 1e-16);
  EXPECT_EQ(declared::kUpwindOrder, 1.0);
  EXPECT_EQ(declared::kLaxWendroffOrder, 2.0);
}

// parity-transport.json lists the memory spaces of foundation.runtime in
// enumerator order and finite non-negative tolerances.
TEST(Declared, SpacesAndTolerances) {
  ASSERT_EQ(declared::kMemorySpaces.size(),
            static_cast<std::size_t>(imce::kMemorySpaceCount));
  for (int i = 0; i < imce::kMemorySpaceCount; ++i) {
    EXPECT_EQ(declared::kMemorySpaces[static_cast<std::size_t>(i)],
              imce::MemorySpaceName(static_cast<MemorySpace>(i)));
  }
  for (const double tolerance :
       {declared::kIntensityTolerance, declared::kMomentTolerance}) {
    EXPECT_TRUE(std::isfinite(tolerance));
    EXPECT_GE(tolerance, 0.0);
  }
}

class InSpace : public testing::TestWithParam<MemorySpace> {};

// ---------------------------------------------------------------------------
// Benchmark D1.

struct Scheme {
  TransportScheme scheme;
  double design_order;
  double (*frozen)(const declared::Row&);
};

constexpr std::array<Scheme, 2> kSchemes = {{
    {TransportScheme::kUpwind, 1.0,
     [](const declared::Row& row) { return row.upwind_error; }},
    {TransportScheme::kLaxWendroff, 2.0,
     [](const declared::Row& row) { return row.lax_wendroff_error; }},
}};

// For each scheme and grid: the moment error |J - sqrt(2)/8| equals the
// frozen error to kReferenceAgreement; the observed orders
// log2(e_N / e_2N) of the three grid pairs agree with the frozen orders to
// kOrderAgreement and lie within kOrderBand of the design order; at 256
// cells both schemes meet the target, and upwind at 32 cells does not.
TEST_P(InSpace, D1MomentErrorsAndOrdersAreTheFrozenOnes) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;
  }
  for (const Scheme& s : kSchemes) {
    std::vector<double> errors;
    for (const declared::Row& row : declared::kRows) {
      Result<D1Run> run = RunD1(space, s.scheme, row.cells, row.steps);
      ASSERT_TRUE(run.ok()) << run.status().message();
      const double error = std::fabs(run->moment - (std::numbers::sqrt2 / 8.0));
      EXPECT_NEAR(error, s.frozen(row), kReferenceAgreement)
          << "N = " << row.cells << ", design order " << s.design_order;
      errors.push_back(error);
    }
    for (std::size_t j = 0; j + 1 < errors.size(); ++j) {
      const double order = std::log2(errors[j] / errors[j + 1]);
      const double frozen = std::log2(s.frozen(declared::kRows[j]) /
                                      s.frozen(declared::kRows[j + 1]));
      EXPECT_NEAR(order, frozen, kOrderAgreement) << "pair " << j;
      EXPECT_NEAR(order, s.design_order, kOrderBand) << "pair " << j;
    }
    EXPECT_LT(errors.back(), kTarget);
  }
  Result<D1Run> coarse =
      RunD1(space, TransportScheme::kUpwind, declared::kRows[0].cells,
            declared::kRows[0].steps);
  ASSERT_TRUE(coarse.ok());
  EXPECT_GT(std::fabs(coarse->moment - (std::numbers::sqrt2 / 8.0)), kTarget);
}

// For each scheme, grid and velocity: the largest error of the intensities
// against the translated exact intensities lies in the Fourier bounds
// [|z| cos(pi/N), |z|]/2 (file comment) to kBoundSlack, and its observed
// orders over the three grid pairs lie within kOrderBand of the design
// order.
TEST_P(InSpace, D1SpatialErrorsHaveTheDesignOrder) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;
  }
  for (const Scheme& s : kSchemes) {
    std::array<std::vector<double>, 2> errors;
    for (const declared::Row& row : declared::kRows) {
      Result<D1Run> run = RunD1(space, s.scheme, row.cells, row.steps);
      ASSERT_TRUE(run.ok()) << run.status().message();
      const double amplitude = SpatialAmplitude(s.scheme, row.cells, row.steps);
      const double lower = amplitude * std::cos(std::numbers::pi / row.cells);
      const std::array<double, 2> measured = {SpatialError(run->plus, 1.0),
                                              SpatialError(run->minus, -1.0)};
      for (std::size_t d = 0; d < 2; ++d) {
        EXPECT_GE(measured[d], lower - kBoundSlack)
            << "N = " << row.cells << ", direction " << d;
        EXPECT_LE(measured[d], amplitude + kBoundSlack)
            << "N = " << row.cells << ", direction " << d;
        errors[d].push_back(measured[d]);
      }
    }
    for (std::size_t d = 0; d < 2; ++d) {
      for (std::size_t j = 0; j + 1 < errors[d].size(); ++j) {
        EXPECT_NEAR(std::log2(errors[d][j] / errors[d][j + 1]), s.design_order,
                    kOrderBand)
            << "direction " << d << ", pair " << j;
      }
    }
  }
}

// ---------------------------------------------------------------------------
// Parity.

// In the CUDA build, for each scheme and grid, every device intensity of D1
// is within the declared intensity tolerance of the host one and the device
// moment within the declared moment tolerance of the host one; the
// declaration says within_tolerance. (A CPU-only build has no device run;
// DeviceWorkIsRefusedWithoutTheDevice covers it.)
TEST(Parity, DeviceAgreesWithHostWithinTheDeclaredTolerance) {
  if (!kDeviceBuild) {
    return;
  }
  EXPECT_TRUE(declared::kWithinTolerance);
  for (const Scheme& s : kSchemes) {
    for (const declared::Row& row : declared::kRows) {
      Result<D1Run> host =
          RunD1(MemorySpace::kHost, s.scheme, row.cells, row.steps);
      Result<D1Run> device =
          RunD1(MemorySpace::kDevice, s.scheme, row.cells, row.steps);
      ASSERT_TRUE(host.ok()) << host.status().message();
      ASSERT_TRUE(device.ok()) << device.status().message();
      double largest = 0.0;
      for (std::size_t i = 0; i < host->plus.size(); ++i) {
        // A NaN would be dropped by std::max: every value must be finite.
        EXPECT_TRUE(
            std::isfinite(host->plus[i]) && std::isfinite(host->minus[i]) &&
            std::isfinite(device->plus[i]) && std::isfinite(device->minus[i]))
            << "cell " << i;
        largest = std::max({largest, std::fabs(host->plus[i] - device->plus[i]),
                            std::fabs(host->minus[i] - device->minus[i])});
      }
      std::cout << "parity N = " << row.cells << ", design order "
                << s.design_order << ": largest intensity difference "
                << largest << ", moment difference "
                << std::fabs(host->moment - device->moment) << '\n';
      EXPECT_LE(largest, declared::kIntensityTolerance)
          << "N = " << row.cells << ", design order " << s.design_order;
      EXPECT_LE(std::fabs(host->moment - device->moment),
                declared::kMomentTolerance)
          << "N = " << row.cells << ", design order " << s.design_order;
    }
  }
}

// In a CPU-only build, device work is refused: CreateBuffer refuses a device
// buffer of the size D1 needs with kUnavailable (so D1 in the device space
// fails with kUnavailable), and each function
// refuses device work on host memory labelled device with kUnavailable,
// leaving its results unchanged.
TEST(Parity, DeviceWorkIsRefusedWithoutTheDevice) {
  if (kDeviceBuild) {
    return;
  }
  Result<Buffer<double>> buffer =
      imce::CreateBuffer<double>(MemorySpace::kDevice, 64);
  ASSERT_FALSE(buffer.ok());
  EXPECT_EQ(buffer.status().code(), ErrorCode::kUnavailable);
  Result<D1Run> run =
      RunD1(MemorySpace::kDevice, TransportScheme::kUpwind, 32, 8);
  ASSERT_FALSE(run.ok());
  EXPECT_EQ(run.status().code(), ErrorCode::kUnavailable);
  std::array<double, 4> in = {1, 2, 3, 4};
  std::array<double, 4> out = {9, 9, 9, 9};
  std::array<double, 2> weights = {0.5, 0.5};
  std::array<double, 2> density = {7, 7};
  const View<double> device_in(in.data(), 4, MemorySpace::kDevice);
  const View<double> device_out(out.data(), 4, MemorySpace::kDevice);
  const View<double> device_weights(weights.data(), 2, MemorySpace::kDevice);
  const View<double> device_density(density.data(), 2, MemorySpace::kDevice);
  for (const TransportScheme scheme :
       {TransportScheme::kUpwind, TransportScheme::kLaxWendroff}) {
    EXPECT_EQ(imce::TransportStep(MemorySpace::kDevice, scheme, 0.5, device_in,
                                  device_out)
                  .code(),
              ErrorCode::kUnavailable);
  }
  EXPECT_EQ(imce::Density(MemorySpace::kDevice, device_in, device_weights,
                          device_density)
                .code(),
            ErrorCode::kUnavailable);
  EXPECT_EQ(
      imce::MidpointMoment(MemorySpace::kDevice, 1.0, device_in, device_out)
          .status()
          .code(),
      ErrorCode::kUnavailable);
  EXPECT_EQ(out, (std::array<double, 4>{9, 9, 9, 9}));
  EXPECT_EQ(density, (std::array<double, 2>{7, 7}));
}

// ---------------------------------------------------------------------------
// Small cases stated by hand (exact in binary).

// Courant numbers 1 and -1 shift the values by one cell exactly, and 0
// leaves them unchanged, for both schemes.
TEST_P(InSpace, UnitCourantShiftsExactly) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;
  }
  const std::vector<double> in = {0, 2, 4, 6, 3};
  for (const TransportScheme scheme :
       {TransportScheme::kUpwind, TransportScheme::kLaxWendroff}) {
    Result<std::vector<double>> right = Step(space, scheme, 1.0, in);
    Result<std::vector<double>> left = Step(space, scheme, -1.0, in);
    Result<std::vector<double>> still = Step(space, scheme, 0.0, in);
    ASSERT_TRUE(right.ok() && left.ok() && still.ok());
    EXPECT_EQ(*right, (std::vector<double>{3, 0, 2, 4, 6}));
    EXPECT_EQ(*left, (std::vector<double>{2, 4, 6, 3, 0}));
    EXPECT_EQ(*still, in);
  }
}

// Courant numbers 1/2 and -1/2 on [0, 2, 4, 6]: upwind [3, 1, 3, 5] and
// [1, 3, 5, 3]; Lax-Wendroff [2, 1, 3, 6] and [0, 3, 5, 4] (each element
// worked from the formulas of the header by hand).
TEST_P(InSpace, HalfCourantStepsAreTheStatedOnes) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;
  }
  const std::vector<double> in = {0, 2, 4, 6};
  Result<std::vector<double>> up_plus =
      Step(space, TransportScheme::kUpwind, 0.5, in);
  Result<std::vector<double>> up_minus =
      Step(space, TransportScheme::kUpwind, -0.5, in);
  Result<std::vector<double>> lw_plus =
      Step(space, TransportScheme::kLaxWendroff, 0.5, in);
  Result<std::vector<double>> lw_minus =
      Step(space, TransportScheme::kLaxWendroff, -0.5, in);
  ASSERT_TRUE(up_plus.ok() && up_minus.ok() && lw_plus.ok() && lw_minus.ok());
  EXPECT_EQ(*up_plus, (std::vector<double>{3, 1, 3, 5}));
  EXPECT_EQ(*up_minus, (std::vector<double>{1, 3, 5, 3}));
  EXPECT_EQ(*lw_plus, (std::vector<double>{2, 1, 3, 6}));
  EXPECT_EQ(*lw_minus, (std::vector<double>{0, 3, 5, 4}));
}

// On one cell the periodic neighbours are the cell itself: every step
// returns the value. On two cells both neighbours are the other cell:
// [0, 4] with r = 1/2 gives upwind [2, 2] and Lax-Wendroff [1, 3]
// (0 - 0 + 1/8 (4 - 0 + 4) = 1; 4 - 0 + 1/8 (0 - 8 + 0) = 3).
TEST_P(InSpace, OneAndTwoCellGrids) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;
  }
  for (const TransportScheme scheme :
       {TransportScheme::kUpwind, TransportScheme::kLaxWendroff}) {
    for (const double r : {1.0, 0.5, -0.75}) {
      Result<std::vector<double>> one = Step(space, scheme, r, {5.0});
      ASSERT_TRUE(one.ok());
      EXPECT_EQ(*one, (std::vector<double>{5.0}));
    }
  }
  Result<std::vector<double>> up =
      Step(space, TransportScheme::kUpwind, 0.5, {0, 4});
  Result<std::vector<double>> lw =
      Step(space, TransportScheme::kLaxWendroff, 0.5, {0, 4});
  ASSERT_TRUE(up.ok() && lw.ok());
  EXPECT_EQ(*up, (std::vector<double>{2, 2}));
  EXPECT_EQ(*lw, (std::vector<double>{1, 3}));
}

// Density of a three-cell layout with two velocities, weights 1/2 and 1/4:
// [1, 2, 3 | 4, 8, 12] gives [1.5, 3, 4.5]. MidpointMoment over length 2 of
// [1, 2, 3, 4] against [1, 1, 1, 1] is 2/4 * 10 = 5 and against
// [1, -1, 1, -1] is 2/4 * (-2) = -1.
TEST_P(InSpace, DensityAndMomentAreTheStatedOnes) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;
  }
  Result<Buffer<double>> f = Place(space, {1, 2, 3, 4, 8, 12});
  Result<Buffer<double>> w = Place(space, {0.5, 0.25});
  Result<Buffer<double>> rho = imce::CreateBuffer<double>(space, 3);
  ASSERT_TRUE(f.ok() && w.ok() && rho.ok());
  ASSERT_TRUE(imce::Density(space, f->view(), w->view(), rho->view()).ok());
  Result<std::vector<double>> density = Fetch(*rho);
  ASSERT_TRUE(density.ok());
  EXPECT_EQ(*density, (std::vector<double>{1.5, 3, 4.5}));

  Result<Buffer<double>> values = Place(space, {1, 2, 3, 4});
  Result<Buffer<double>> ones = Place(space, {1, 1, 1, 1});
  Result<Buffer<double>> signs = Place(space, {1, -1, 1, -1});
  ASSERT_TRUE(values.ok() && ones.ok() && signs.ok());
  Result<double> total =
      imce::MidpointMoment(space, 2.0, values->view(), ones->view());
  Result<double> alternating =
      imce::MidpointMoment(space, 2.0, values->view(), signs->view());
  ASSERT_TRUE(total.ok() && alternating.ok());
  EXPECT_EQ(*total, 5.0);
  EXPECT_EQ(*alternating, -1.0);
}

// ---------------------------------------------------------------------------
// Refusals: one test per refusal, every buffer checked unchanged. The
// buffers are real buffers of the space under test, so these tests run
// where work in that space runs (the host in every build, the device in the
// CUDA build); DeviceWorkIsRefusedWithoutTheDevice covers the device in a
// CPU-only build.

// Buffers in `space` with distinct sentinels: a = 1..8, b = 11..18,
// w = {0.5, 0.5}.
struct Arrays {
  explicit Arrays(MemorySpace space)
      : a(Place(space, {1, 2, 3, 4, 5, 6, 7, 8})),
        b(Place(space, {11, 12, 13, 14, 15, 16, 17, 18})),
        w(Place(space, {0.5, 0.5})) {}
  [[nodiscard]] bool ok() const { return a.ok() && b.ok() && w.ok(); }
  [[nodiscard]] View<double> A(index_t offset, index_t count) const {
    return a->view().Sub(offset, count);
  }
  [[nodiscard]] View<double> B(index_t offset, index_t count) const {
    return b->view().Sub(offset, count);
  }
  [[nodiscard]] View<double> W() const { return w->view(); }
  // Fetches every buffer (after Fence) and compares it with its sentinels.
  void ExpectUnchanged() const {
    const Result<std::vector<double>> fa = Fetch(*a);
    const Result<std::vector<double>> fb = Fetch(*b);
    const Result<std::vector<double>> fw = Fetch(*w);
    ASSERT_TRUE(fa.ok() && fb.ok() && fw.ok());
    EXPECT_EQ(*fa, (std::vector<double>{1, 2, 3, 4, 5, 6, 7, 8}));
    EXPECT_EQ(*fb, (std::vector<double>{11, 12, 13, 14, 15, 16, 17, 18}));
    EXPECT_EQ(*fw, (std::vector<double>{0.5, 0.5}));
  }
  Result<Buffer<double>> a;
  Result<Buffer<double>> b;
  Result<Buffer<double>> w;
};

constexpr std::array<TransportScheme, 2> kBoth = {
    TransportScheme::kUpwind, TransportScheme::kLaxWendroff};

TEST_P(InSpace, StepRefusesEmptyValues) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;
  }
  Arrays m(space);
  ASSERT_TRUE(m.ok());
  for (const TransportScheme scheme : kBoth) {
    EXPECT_EQ(
        imce::TransportStep(space, scheme, 0.5, m.A(0, 0), m.B(0, 0)).code(),
        ErrorCode::kShape);
  }
  m.ExpectUnchanged();
}

TEST_P(InSpace, StepRefusesDifferentSizes) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;
  }
  Arrays m(space);
  ASSERT_TRUE(m.ok());
  for (const TransportScheme scheme : kBoth) {
    EXPECT_EQ(
        imce::TransportStep(space, scheme, 0.5, m.A(0, 4), m.B(0, 3)).code(),
        ErrorCode::kShape);
  }
  m.ExpectUnchanged();
}

TEST_P(InSpace, StepRefusesANaNCourantNumber) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;
  }
  Arrays m(space);
  ASSERT_TRUE(m.ok());
  for (const TransportScheme scheme : kBoth) {
    EXPECT_EQ(imce::TransportStep(space, scheme,
                                  std::numeric_limits<double>::quiet_NaN(),
                                  m.A(0, 4), m.B(0, 4))
                  .code(),
              ErrorCode::kInvalidArgument);
  }
  m.ExpectUnchanged();
}

TEST_P(InSpace, StepRefusesAnInfiniteCourantNumber) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;
  }
  Arrays m(space);
  ASSERT_TRUE(m.ok());
  for (const TransportScheme scheme : kBoth) {
    for (const double r : {std::numeric_limits<double>::infinity(),
                           -std::numeric_limits<double>::infinity()}) {
      EXPECT_EQ(
          imce::TransportStep(space, scheme, r, m.A(0, 4), m.B(0, 4)).code(),
          ErrorCode::kInvalidArgument);
    }
  }
  m.ExpectUnchanged();
}

// |r| > 1 (unstable): the smallest doubles above 1 in magnitude.
TEST_P(InSpace, StepRefusesACourantNumberAboveOne) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;
  }
  Arrays m(space);
  ASSERT_TRUE(m.ok());
  const double above = std::nextafter(1.0, 2.0);
  for (const TransportScheme scheme : kBoth) {
    for (const double r : {above, -above}) {
      EXPECT_EQ(
          imce::TransportStep(space, scheme, r, m.A(0, 4), m.B(0, 4)).code(),
          ErrorCode::kInvalidArgument);
    }
  }
  m.ExpectUnchanged();
}

// Outside the numeric domain: a nonzero |r| below 2^-500 (the largest
// double below it, and the smallest subnormal).
TEST_P(InSpace, StepRefusesACourantNumberBelowTheDomain) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;
  }
  Arrays m(space);
  ASSERT_TRUE(m.ok());
  const double below = std::nextafter(0x1p-500, 0.0);
  for (const TransportScheme scheme : kBoth) {
    for (const double r :
         {below, -below, std::numeric_limits<double>::denorm_min()}) {
      EXPECT_EQ(
          imce::TransportStep(space, scheme, r, m.A(0, 4), m.B(0, 4)).code(),
          ErrorCode::kInvalidArgument);
    }
  }
  m.ExpectUnchanged();
}

// The results may not share memory with the values: the same elements, or
// a shifted overlap.
TEST_P(InSpace, StepRefusesSharedMemory) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;
  }
  Arrays m(space);
  ASSERT_TRUE(m.ok());
  for (const TransportScheme scheme : kBoth) {
    EXPECT_EQ(
        imce::TransportStep(space, scheme, 0.5, m.A(0, 4), m.A(0, 4)).code(),
        ErrorCode::kInvalidArgument);
    EXPECT_EQ(
        imce::TransportStep(space, scheme, 0.5, m.A(0, 4), m.A(3, 4)).code(),
        ErrorCode::kInvalidArgument);
  }
  m.ExpectUnchanged();
}

// A view of the other space is refused by ParallelFor.
TEST_P(InSpace, StepRefusesAViewOfTheOtherSpace) {
  const MemorySpace space = GetParam();
  if (!Runs(space) || !Runs(Other(space))) {
    return;  // the space check needs both spaces; see the CPU-only test
  }
  Result<Buffer<double>> here = Place(space, {1, 2, 3, 4});
  Result<Buffer<double>> there = Place(Other(space), {9, 9, 9, 9});
  ASSERT_TRUE(here.ok() && there.ok());
  for (const TransportScheme scheme : kBoth) {
    EXPECT_EQ(
        imce::TransportStep(space, scheme, 0.5, here->view(), there->view())
            .code(),
        ErrorCode::kMemoryAccess);
  }
  Result<std::vector<double>> kept = Fetch(*there);
  ASSERT_TRUE(kept.ok());
  EXPECT_EQ(*kept, (std::vector<double>{9, 9, 9, 9}));
}

TEST_P(InSpace, DensityRefusesEmptyWeightsOrCells) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;
  }
  Arrays m(space);
  ASSERT_TRUE(m.ok());
  EXPECT_EQ(imce::Density(space, m.A(0, 0), m.W().Sub(0, 0), m.B(0, 2)).code(),
            ErrorCode::kShape);
  EXPECT_EQ(imce::Density(space, m.A(0, 0), m.W(), m.B(0, 0)).code(),
            ErrorCode::kShape);
  m.ExpectUnchanged();
}

// intensities.size() must be weights.size() * density.size(): 5 and 3
// values for two weights and two cells are refused.
TEST_P(InSpace, DensityRefusesALayoutOfTheWrongSize) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;
  }
  Arrays m(space);
  ASSERT_TRUE(m.ok());
  for (const index_t size : {3, 5}) {
    EXPECT_EQ(imce::Density(space, m.A(0, size), m.W(), m.B(0, 2)).code(),
              ErrorCode::kShape);
  }
  m.ExpectUnchanged();
}

TEST_P(InSpace, DensityRefusesSharedMemory) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;
  }
  Arrays m(space);
  ASSERT_TRUE(m.ok());
  EXPECT_EQ(imce::Density(space, m.A(0, 4), m.W(), m.A(2, 2)).code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(imce::Density(space, m.A(0, 4), m.W(), m.W()).code(),
            ErrorCode::kInvalidArgument);
  m.ExpectUnchanged();
}

TEST_P(InSpace, DensityRefusesAViewOfTheOtherSpace) {
  const MemorySpace space = GetParam();
  if (!Runs(space) || !Runs(Other(space))) {
    return;
  }
  Result<Buffer<double>> f = Place(space, {1, 2, 3, 4});
  Result<Buffer<double>> w = Place(space, {0.5, 0.5});
  Result<Buffer<double>> there = Place(Other(space), {9, 9});
  ASSERT_TRUE(f.ok() && w.ok() && there.ok());
  EXPECT_EQ(imce::Density(space, f->view(), w->view(), there->view()).code(),
            ErrorCode::kMemoryAccess);
  Result<std::vector<double>> kept = Fetch(*there);
  ASSERT_TRUE(kept.ok());
  EXPECT_EQ(*kept, (std::vector<double>{9, 9}));
}

TEST_P(InSpace, MomentRefusesEmptyOrDifferentSizes) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;
  }
  Arrays m(space);
  ASSERT_TRUE(m.ok());
  EXPECT_EQ(
      imce::MidpointMoment(space, 1.0, m.A(0, 0), m.B(0, 0)).status().code(),
      ErrorCode::kShape);
  EXPECT_EQ(
      imce::MidpointMoment(space, 1.0, m.A(0, 4), m.B(0, 3)).status().code(),
      ErrorCode::kShape);
  m.ExpectUnchanged();
}

TEST_P(InSpace, MomentRefusesALengthThatIsNotFinite) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;
  }
  Arrays m(space);
  ASSERT_TRUE(m.ok());
  for (const double length : {std::numeric_limits<double>::quiet_NaN(),
                              std::numeric_limits<double>::infinity()}) {
    EXPECT_EQ(imce::MidpointMoment(space, length, m.A(0, 4), m.B(0, 4))
                  .status()
                  .code(),
              ErrorCode::kInvalidArgument);
  }
  m.ExpectUnchanged();
}

TEST_P(InSpace, MomentRefusesALengthThatIsNotPositive) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;
  }
  Arrays m(space);
  ASSERT_TRUE(m.ok());
  for (const double length : {0.0, -1.0}) {
    EXPECT_EQ(imce::MidpointMoment(space, length, m.A(0, 4), m.B(0, 4))
                  .status()
                  .code(),
              ErrorCode::kInvalidArgument);
  }
  m.ExpectUnchanged();
}

// Outside the numeric domain: lengths just below 2^-500 and just above
// 2^500.
TEST_P(InSpace, MomentRefusesALengthOutsideTheDomain) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;
  }
  Arrays m(space);
  ASSERT_TRUE(m.ok());
  for (const double length :
       {std::nextafter(0x1p-500, 0.0), std::nextafter(0x1p500, 0x1p501)}) {
    EXPECT_EQ(imce::MidpointMoment(space, length, m.A(0, 4), m.B(0, 4))
                  .status()
                  .code(),
              ErrorCode::kInvalidArgument);
  }
  m.ExpectUnchanged();
}

TEST_P(InSpace, MomentRefusesAViewOfTheOtherSpace) {
  const MemorySpace space = GetParam();
  if (!Runs(space) || !Runs(Other(space))) {
    return;
  }
  Result<Buffer<double>> rho = Place(space, {1, 2});
  Result<Buffer<double>> there = Place(Other(space), {1, 1});
  ASSERT_TRUE(rho.ok() && there.ok());
  EXPECT_EQ(imce::MidpointMoment(space, 1.0, rho->view(), there->view())
                .status()
                .code(),
            ErrorCode::kMemoryAccess);
}

// The domain ends themselves are accepted: |r| = 2^-500 and |r| = 1 steps,
// lengths 2^-500 and 2^500.
TEST_P(InSpace, DomainEndsAreAccepted) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;
  }
  for (const TransportScheme scheme : kBoth) {
    for (const double r : {0x1p-500, -0x1p-500, 1.0, -1.0}) {
      Result<std::vector<double>> out = Step(space, scheme, r, {1, 1, 1});
      ASSERT_TRUE(out.ok()) << r;
      EXPECT_EQ(*out, (std::vector<double>{1, 1, 1}));
    }
  }
  Result<Buffer<double>> rho = Place(space, {1, 1});
  ASSERT_TRUE(rho.ok());
  Result<double> tiny =
      imce::MidpointMoment(space, 0x1p-500, rho->view(), rho->view());
  Result<double> huge =
      imce::MidpointMoment(space, 0x1p500, rho->view(), rho->view());
  ASSERT_TRUE(tiny.ok() && huge.ok());
  EXPECT_EQ(*tiny, 0x1p-500);
  EXPECT_EQ(*huge, 0x1p500);
}

// ---------------------------------------------------------------------------
// No intermediate overflow inside the numeric domain (header, "Sums").

// Fills `buffer` in its space: element i is `first` for i < `split`, else
// `second`.
Status Fill(const Buffer<double>& buffer, index_t split, double first,
            double second) {
  const View<double> v = buffer.view();
  const imce::Launched filled = imce::ParallelFor(
      buffer.space(), v.size(), {v},
      [=] IMCE_HOST_DEVICE(index_t i) { v[i] = i < split ? first : second; });
  if (!filled.ok()) {
    return filled.status();
  }
  return imce::Fence(buffer.space());
}

// MidpointMoment over length 2^-500 of 2^24 cells with density and test
// values 2^500: the products 2^1000 sum to 2^1024, which overflows a plain
// sum, but the moment is exactly 2^-524 * 2^1024 = 2^500.
TEST_P(InSpace, MomentDoesNotOverflowInsideTheDomain) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;
  }
  constexpr index_t kCells = index_t{1} << 24U;
  Result<Buffer<double>> values = imce::CreateBuffer<double>(space, kCells);
  ASSERT_TRUE(values.ok());
  ASSERT_TRUE(Fill(*values, kCells, 0x1p500, 0x1p500).ok());
  Result<double> moment =
      imce::MidpointMoment(space, 0x1p-500, values->view(), values->view());
  ASSERT_TRUE(moment.ok());
  EXPECT_EQ(*moment, 0x1p500);
}

// Density of one cell with 2^25 velocities, weights 2^500, intensities
// 2^500 for the first half and -2^500 for the second: a plain sum overflows
// after the first half and cannot recover, but the density is exactly 0.
TEST_P(InSpace, DensityDoesNotOverflowInsideTheDomain) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;
  }
  constexpr index_t kHalf = index_t{1} << 24U;
  Result<Buffer<double>> f = imce::CreateBuffer<double>(space, 2 * kHalf);
  Result<Buffer<double>> w = imce::CreateBuffer<double>(space, 2 * kHalf);
  Result<Buffer<double>> rho = Place(space, {7.0});
  ASSERT_TRUE(f.ok() && w.ok() && rho.ok());
  ASSERT_TRUE(Fill(*f, kHalf, 0x1p500, -0x1p500).ok());
  ASSERT_TRUE(Fill(*w, 2 * kHalf, 0x1p500, 0x1p500).ok());
  ASSERT_TRUE(imce::Density(space, f->view(), w->view(), rho->view()).ok());
  Result<std::vector<double>> density = Fetch(*rho);
  ASSERT_TRUE(density.ok());
  EXPECT_EQ(*density, (std::vector<double>{0.0}));
}

INSTANTIATE_TEST_SUITE_P(
    Spaces, InSpace, testing::Values(MemorySpace::kHost, MemorySpace::kDevice),
    [](const testing::TestParamInfo<MemorySpace>& info) {
      return std::string(imce::MemorySpaceName(info.param));
    });

}  // namespace
