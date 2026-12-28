// SPDX-License-Identifier: Apache-2.0
// The checks of SolveKrylov() (CTX-K-KRYLOV A1): each refusal has a test
// that returns its ErrorCode and leaves x (bit for bit) and every field of
// the report unchanged, with no operator called (the operators count their
// applications), for float and double; and the values at the edges of each
// accepted range are accepted.
#include <gtest/gtest.h>

#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <type_traits>
#include <vector>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas_options.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/algebra/krylov.h"
#include "imce/kernels/algebra/linear_operator.h"
#include "imce/kernels/algebra/matrix_operators.h"
#include "krylov_test_support.h"

namespace imce {
namespace {

using internal_krylov_test::AllMethods;
using internal_krylov_test::MethodName;
using internal_krylov_test::Vector;

constexpr index_t kOrder = 4;

template <class T>
class KrylovRefusals : public ::testing::Test {};
TYPED_TEST_SUITE(KrylovRefusals, internal_krylov_test::ScalarTypes);

// The identity in `space`, counting its applications.
template <class T>
struct Identity {
  std::int64_t* calls;
  Status operator()(Transpose /*trans*/, const ReadOnlyArrayView<T, 1>& x,
                    const ArrayView<T, 1>& y) const noexcept {
    ++*calls;
    for (index_t i = 0; i < y.extent(0); ++i) {
      y(i) = x(i);
    }
    return Status::Ok();
  }
};

template <class T>
using IdentityOperator = CallbackOperator<T, Identity<T>, NoDiagonal>;

template <class T>
IdentityOperator<T> MakeIdentity(index_t rows, index_t cols, MemorySpace space,
                                 std::int64_t& calls) {
  Result<IdentityOperator<T>> op =
      MakeCallbackOperator<T>(rows, cols, space, Identity<T>{&calls});
  EXPECT_TRUE(op.ok());
  return std::move(op).value();
}

// A view of `n` elements at `data` labelled `space` (never dereferenced
// when refused).
template <class T>
ArrayView<T, 1> Labelled(T* data, index_t n, MemorySpace space) {
  Result<ArrayView<T, 1>> view = MakeArrayView(
      View<T>(data, n, space), *MakeLayout(*MakeExtents(n), LayoutLeft{}));
  EXPECT_TRUE(view.ok());
  return *view;
}

// The bit patterns of `n` elements at `data` (read through host memory),
// so that a NaN or a signed zero also counts.
template <class T>
auto BitPatterns(const T* data, index_t n) {
  using Bits = std::conditional_t<sizeof(T) == 4, std::uint32_t, std::uint64_t>;
  std::vector<Bits> bits;
  bits.reserve(static_cast<std::size_t>(n));
  for (index_t i = 0; i < n; ++i) {
    bits.push_back(std::bit_cast<Bits>(data[i]));
  }
  return bits;
}

KrylovReport Sentinel() {
  KrylovReport r;
  r.outcome = KrylovOutcome::kStagnation;
  r.breakdown = KrylovBreakdown::kPivot;
  r.iterations = 11;
  r.cycles = 12;
  r.operator_applications = 13;
  r.preconditioner_applications = 14;
  r.threshold = 15.0;
  r.initial_residual_norm = 16.0;
  r.residual_norm = 17.0;
  return r;
}

void ExpectSentinel(const KrylovReport& r) {
  const KrylovReport s = Sentinel();
  EXPECT_EQ(r.outcome, s.outcome);
  EXPECT_EQ(r.breakdown, s.breakdown);
  EXPECT_EQ(r.iterations, s.iterations);
  EXPECT_EQ(r.cycles, s.cycles);
  EXPECT_EQ(r.operator_applications, s.operator_applications);
  EXPECT_EQ(r.preconditioner_applications, s.preconditioner_applications);
  EXPECT_EQ(r.threshold, s.threshold);
  EXPECT_EQ(r.initial_residual_norm, s.initial_residual_norm);
  EXPECT_EQ(r.residual_norm, s.residual_norm);
}

// The memory of one call: A, M_L and M_R as counting identities, b and x
// of kOrder elements (x holds 0.25, 0.5, ...).
template <class T>
struct Fixture {
  std::int64_t a_calls = 0;
  std::int64_t left_calls = 0;
  std::int64_t right_calls = 0;
  IdentityOperator<T> a =
      MakeIdentity<T>(kOrder, kOrder, MemorySpace::kHost, a_calls);
  IdentityOperator<T> left =
      MakeIdentity<T>(kOrder, kOrder, MemorySpace::kHost, left_calls);
  IdentityOperator<T> right =
      MakeIdentity<T>(kOrder, kOrder, MemorySpace::kHost, right_calls);
  Array<T, 1> b =
      Vector<T>(std::vector<double>(kOrder, 1.0), MemorySpace::kHost);
  Array<T, 1> x = Vector<T>({0.25, 0.5, 0.75, 1.0}, MemorySpace::kHost);
};

// Calls SolveKrylov() and checks the refusal.
template <class T>
void ExpectRefused(const LinearOperator<T>& a, const ReadOnlyArrayView<T, 1>& b,
                   const ArrayView<T, 1>& x, const KrylovOptions<T>& options,
                   ErrorCode code,
                   const std::vector<const std::int64_t*>& counters) {
  std::vector<T> before(static_cast<std::size_t>(x.extent(0)));
  const bool readable = x.space() == MemorySpace::kHost;
  if (readable) {
    for (index_t i = 0; i < x.extent(0); ++i) {
      before[static_cast<std::size_t>(i)] = x(i);
    }
  }
  KrylovReport report = Sentinel();
  const Status status = SolveKrylov<T>(a, b, x, options, report);
  EXPECT_EQ(status.code(), code) << status.message();
  ExpectSentinel(report);
  if (readable) {
    for (index_t i = 0; i < x.extent(0); ++i) {
      // The bit patterns, so that a NaN or a signed zero also counts.
      using Bits =
          std::conditional_t<sizeof(T) == 4, std::uint32_t, std::uint64_t>;
      EXPECT_EQ(std::bit_cast<Bits>(before[static_cast<std::size_t>(i)]),
                std::bit_cast<Bits>(T{x(i)}));
    }
  }
  for (const std::int64_t* c : counters) {
    EXPECT_EQ(*c, 0);
  }
}

template <class T>
void ExpectRefused(Fixture<T>& f, const KrylovOptions<T>& options,
                   ErrorCode code) {
  ExpectRefused<T>(f.a, f.b.view(), f.x.view(), options, code,
                   {&f.a_calls, &f.left_calls, &f.right_calls});
}

// The tolerances outside the domain (E = 500, in double).
std::vector<double> BadTolerances() {
  return {-1.0,
          -0x1p-500,
          std::numeric_limits<double>::quiet_NaN(),
          std::numeric_limits<double>::infinity(),
          -std::numeric_limits<double>::infinity(),
          0x1p501,
          0x1p-501,
          std::numeric_limits<double>::denorm_min()};
}

TYPED_TEST(KrylovRefusals, MethodOutsideItsEnumerators) {
  using T = TypeParam;
  Fixture<T> f;
  KrylovOptions<T> options;
  options.method = std::bit_cast<KrylovMethod>(std::uint8_t{9});
  ExpectRefused<T>(f, options, ErrorCode::kInvalidArgument);
  options.method = std::bit_cast<KrylovMethod>(std::uint8_t{255});
  ExpectRefused<T>(f, options, ErrorCode::kInvalidArgument);
}

TYPED_TEST(KrylovRefusals, RelativeToleranceOutsideTheDomain) {
  using T = TypeParam;
  for (double bad : BadTolerances()) {
    SCOPED_TRACE(bad);
    Fixture<T> f;
    KrylovOptions<T> options;
    options.relative_tolerance = bad;
    ExpectRefused<T>(f, options, ErrorCode::kInvalidArgument);
  }
}

TYPED_TEST(KrylovRefusals, AbsoluteToleranceOutsideTheDomain) {
  using T = TypeParam;
  for (double bad : BadTolerances()) {
    SCOPED_TRACE(bad);
    Fixture<T> f;
    KrylovOptions<T> options;
    options.absolute_tolerance = bad;
    ExpectRefused<T>(f, options, ErrorCode::kInvalidArgument);
  }
}

TYPED_TEST(KrylovRefusals, NegativeIterationLimit) {
  using T = TypeParam;
  Fixture<T> f;
  KrylovOptions<T> options;
  options.max_iterations = -1;
  ExpectRefused<T>(f, options, ErrorCode::kInvalidArgument);
}

TYPED_TEST(KrylovRefusals, RestartOutsideItsRange) {
  using T = TypeParam;
  for (KrylovMethod method :
       {KrylovMethod::kGmres, KrylovMethod::kFlexibleGmres}) {
    for (std::int64_t restart :
         {std::int64_t{0}, std::int64_t{-1}, std::int64_t{4097}}) {
      SCOPED_TRACE(MethodName(method) + " " + std::to_string(restart));
      Fixture<T> f;
      KrylovOptions<T> options;
      options.method = method;
      options.restart = restart;
      ExpectRefused<T>(f, options, ErrorCode::kInvalidArgument);
    }
  }
}

TYPED_TEST(KrylovRefusals, LOutsideItsRange) {
  using T = TypeParam;
  for (std::int64_t l : {std::int64_t{0}, std::int64_t{-1}, std::int64_t{17}}) {
    SCOPED_TRACE(l);
    Fixture<T> f;
    KrylovOptions<T> options;
    options.method = KrylovMethod::kBicgstabL;
    options.l = l;
    ExpectRefused<T>(f, options, ErrorCode::kInvalidArgument);
  }
}

TYPED_TEST(KrylovRefusals, TwoPreconditionersForASymmetricMethod) {
  using T = TypeParam;
  for (KrylovMethod method :
       {KrylovMethod::kPcg, KrylovMethod::kMinres, KrylovMethod::kSymmlq}) {
    SCOPED_TRACE(MethodName(method));
    Fixture<T> f;
    KrylovOptions<T> options;
    options.method = method;
    options.left = &f.left;
    options.right = &f.right;
    ExpectRefused<T>(f, options, ErrorCode::kInvalidArgument);
  }
}

TYPED_TEST(KrylovRefusals, OperatorNotSquare) {
  using T = TypeParam;
  std::int64_t calls = 0;
  const IdentityOperator<T> wide =
      MakeIdentity<T>(kOrder, kOrder + 1, MemorySpace::kHost, calls);
  Fixture<T> f;
  Array<T, 1> x5 =
      Vector<T>(std::vector<double>(kOrder + 1, 0.0), MemorySpace::kHost);
  ExpectRefused<T>(wide, f.b.view(), x5.view(), KrylovOptions<T>{},
                   ErrorCode::kShape, {&calls});
  ExpectRefused<T>(wide, f.b.view(), f.x.view(), KrylovOptions<T>{},
                   ErrorCode::kShape, {&calls});
}

TYPED_TEST(KrylovRefusals, VectorsOfAnotherExtent) {
  using T = TypeParam;
  Fixture<T> f;
  Array<T, 1> short_vector =
      Vector<T>(std::vector<double>(kOrder - 1, 0.0), MemorySpace::kHost);
  ExpectRefused<T>(f.a, short_vector.view(), f.x.view(), KrylovOptions<T>{},
                   ErrorCode::kShape, {&f.a_calls});
  ExpectRefused<T>(f.a, f.b.view(), short_vector.view(), KrylovOptions<T>{},
                   ErrorCode::kShape, {&f.a_calls});
}

TYPED_TEST(KrylovRefusals, PreconditionerOfAnotherShape) {
  using T = TypeParam;
  for (bool on_left : {true, false}) {
    for (index_t other_order : {kOrder - 1, kOrder + 1}) {
      std::int64_t calls = 0;
      const IdentityOperator<T> other =
          MakeIdentity<T>(kOrder, other_order, MemorySpace::kHost, calls);
      const IdentityOperator<T> other_rows =
          MakeIdentity<T>(other_order, kOrder, MemorySpace::kHost, calls);
      for (const IdentityOperator<T>* m : {&other, &other_rows}) {
        Fixture<T> f;
        KrylovOptions<T> options;
        options.method = KrylovMethod::kGmres;
        (on_left ? options.left : options.right) = m;
        ExpectRefused<T>(f.a, f.b.view(), f.x.view(), options,
                         ErrorCode::kShape, {&f.a_calls, &calls});
      }
    }
  }
}

TYPED_TEST(KrylovRefusals, VectorsInAnotherSpace) {
  using T = TypeParam;
  Fixture<T> f;
  std::vector<T> memory(kOrder, T{0});
  const ArrayView<T, 1> device =
      Labelled<T>(memory.data(), kOrder, MemorySpace::kDevice);
  const auto before = BitPatterns(memory.data(), kOrder);
  ExpectRefused<T>(f.a, device, f.x.view(), KrylovOptions<T>{},
                   ErrorCode::kMemoryAccess, {&f.a_calls});
  EXPECT_EQ(BitPatterns(memory.data(), kOrder), before);  // after b's refusal
  ExpectRefused<T>(f.a, f.b.view(), device, KrylovOptions<T>{},
                   ErrorCode::kMemoryAccess, {&f.a_calls});
  EXPECT_EQ(memory, std::vector<T>(kOrder, T{0}));
  EXPECT_EQ(BitPatterns(memory.data(), kOrder), before);  // and no -0
}

TYPED_TEST(KrylovRefusals, ResidualNormOutsideItsEnumerators) {
  using T = TypeParam;
  for (std::uint8_t value : {std::uint8_t{2}, std::uint8_t{255}}) {
    Fixture<T> f;
    KrylovOptions<T> options;
    options.residual_norm = std::bit_cast<KrylovResidualNorm>(value);
    ExpectRefused<T>(f, options, ErrorCode::kInvalidArgument);
  }
}

// KrylovResidualNorm::kScaled is evaluated on the host: refused for
// operators and vectors in device memory (labelled; never dereferenced).
TYPED_TEST(KrylovRefusals, ScaledNormInDeviceMemory) {
  using T = TypeParam;
  std::int64_t calls = 0;
  const IdentityOperator<T> device =
      MakeIdentity<T>(kOrder, kOrder, MemorySpace::kDevice, calls);
  // b = (1, 2, 3, 4) and x = (0.25, 0.5, 0.75, -0), distinct, so that a
  // copy between them or a cleared x also shows.
  Array<T, 1> memory = Vector<T>({1.0, 2.0, 3.0, 4.0, 0.25, 0.5, 0.75, -0.0},
                                 MemorySpace::kHost);
  const ArrayView<T, 1> b =
      Labelled<T>(memory.view().data(), kOrder, MemorySpace::kDevice);
  const ArrayView<T, 1> x =
      Labelled<T>(memory.view().data() + kOrder, kOrder, MemorySpace::kDevice);
  KrylovOptions<T> options;
  options.method = KrylovMethod::kPcg;
  options.residual_norm = KrylovResidualNorm::kScaled;
  const auto before = BitPatterns(memory.view().data(), 2 * kOrder);
  ExpectRefused<T>(device, b, x, options, ErrorCode::kMemoryAccess, {&calls});
  // ExpectRefused() cannot read x through its device label: compare b and x
  // through the host storage behind them.
  EXPECT_EQ(BitPatterns(memory.view().data(), 2 * kOrder), before);
}

TYPED_TEST(KrylovRefusals, PreconditionerInAnotherSpace) {
  using T = TypeParam;
  for (bool on_left : {true, false}) {
    std::int64_t calls = 0;
    const IdentityOperator<T> device =
        MakeIdentity<T>(kOrder, kOrder, MemorySpace::kDevice, calls);
    Fixture<T> f;
    KrylovOptions<T> options;
    options.method = KrylovMethod::kGmres;
    (on_left ? options.left : options.right) = &device;
    ExpectRefused<T>(f.a, f.b.view(), f.x.view(), options,
                     ErrorCode::kMemoryAccess, {&f.a_calls, &calls});
  }
}

TYPED_TEST(KrylovRefusals, XOverlapsB) {
  using T = TypeParam;
  Fixture<T> f;
  Array<T, 1> both = Vector<T>({1, 1, 1, 1, 1, 1}, MemorySpace::kHost);
  const ArrayView<T, 1> b =
      Labelled<T>(both.view().data(), kOrder, MemorySpace::kHost);
  const ArrayView<T, 1> x =
      Labelled<T>(both.view().data() + 2, kOrder, MemorySpace::kHost);
  ExpectRefused<T>(f.a, b, x, KrylovOptions<T>{}, ErrorCode::kInvalidArgument,
                   {&f.a_calls});
  ExpectRefused<T>(f.a, b, b, KrylovOptions<T>{}, ErrorCode::kInvalidArgument,
                   {&f.a_calls});
}

TYPED_TEST(KrylovRefusals, XSharesMemoryWithAnOperator) {
  using T = TypeParam;
  // A dense 4 x 4 matrix; x is its first column.
  Result<Array<T, 2>> matrix =
      CreateArray<T, 2>(MemorySpace::kHost, *MakeExtents(kOrder, kOrder));
  ASSERT_TRUE(matrix.ok());
  for (index_t i = 0; i < kOrder; ++i) {
    for (index_t j = 0; j < kOrder; ++j) {
      matrix->view()(i, j) = i == j ? T{2} : T{0};
    }
  }
  Result<DenseOperator<T>> dense = MakeDenseOperator<T>(matrix->view());
  ASSERT_TRUE(dense.ok());
  const ArrayView<T, 1> column =
      Labelled<T>(matrix->view().data(), kOrder, MemorySpace::kHost);
  Fixture<T> f;
  // ... of A.
  ExpectRefused<T>(*dense, f.b.view(), column, KrylovOptions<T>{},
                   ErrorCode::kInvalidArgument, {});
  // ... of a preconditioner, on either side.
  for (bool on_left : {true, false}) {
    KrylovOptions<T> options;
    options.method = KrylovMethod::kGmres;
    (on_left ? options.left : options.right) = &*dense;
    ExpectRefused<T>(f.a, f.b.view(), column, options,
                     ErrorCode::kInvalidArgument, {&f.a_calls});
  }
}

TYPED_TEST(KrylovRefusals, XOverlapsTheReport) {
  using T = TypeParam;
  // A one-element x inside the report, where the report has an element of
  // the type (the double members): solving would write x and then the
  // report over it.
  if constexpr (std::same_as<T, double>) {
    std::int64_t calls = 0;
    const IdentityOperator<T> one =
        MakeIdentity<T>(1, 1, MemorySpace::kHost, calls);
    Array<T, 1> b = Vector<T>({1.0}, MemorySpace::kHost);
    KrylovOptions<T> options;
    options.method = KrylovMethod::kPcg;
    for (double KrylovReport::* member :
         {&KrylovReport::threshold, &KrylovReport::initial_residual_norm,
          &KrylovReport::residual_norm}) {
      KrylovReport report = Sentinel();
      double* target = &(report.*member);
      const ArrayView<T, 1> x = Labelled<T>(target, 1, MemorySpace::kHost);
      const Status status = SolveKrylov<T>(one, b.view(), x, options, report);
      EXPECT_EQ(status.code(), ErrorCode::kInvalidArgument) << status.message();
      ExpectSentinel(report);  // x, inside it, unchanged too
      EXPECT_EQ(calls, 0);
    }
  }
}

TYPED_TEST(KrylovRefusals, RangeLimitsArePinned) {
  static_assert(kMaxKrylovRestart == 4096);
  static_assert(kMaxBicgstabL == 16);
}

TYPED_TEST(KrylovRefusals, EdgesOfTheRangesAreAccepted) {
  using T = TypeParam;
  // Tolerances 0, -0, 2^-500 and 2^500; an iteration limit of 0; a restart
  // of 1 and 4096; l of 1 and 16 (the limits written out, not read from
  // kMaxKrylovRestart and kMaxBicgstabL, which are pinned below); a restart or
  // l that a method does not use is not checked; one preconditioner on either
  // side of a symmetric method.
  for (double tol : {0.0, -0.0, 0x1p-500, 0x1p500}) {
    Fixture<T> f;
    KrylovOptions<T> options;
    options.relative_tolerance = tol;
    options.absolute_tolerance = tol;
    KrylovReport report;
    const Status s =
        SolveKrylov<T>(f.a, f.b.view(), f.x.view(), options, report);
    EXPECT_TRUE(s.ok() || s.code() == ErrorCode::kNumerical) << s.message();
    EXPECT_NE(report.outcome, KrylovOutcome::kNotRun);
  }
  std::vector<KrylovOptions<T>> accepted;
  KrylovOptions<T> o;
  o.max_iterations = 0;
  accepted.push_back(o);
  for (std::int64_t restart : {std::int64_t{1}, std::int64_t{4096}}) {
    o = KrylovOptions<T>{};
    o.method = KrylovMethod::kFlexibleGmres;
    o.restart = restart;
    accepted.push_back(o);
  }
  for (std::int64_t l : {std::int64_t{1}, std::int64_t{16}}) {
    o = KrylovOptions<T>{};
    o.method = KrylovMethod::kBicgstabL;
    o.l = l;
    accepted.push_back(o);
  }
  for (KrylovMethod method : AllMethods()) {
    o = KrylovOptions<T>{};
    o.method = method;
    if (method != KrylovMethod::kGmres &&
        method != KrylovMethod::kFlexibleGmres) {
      o.restart = 0;
    }
    if (method != KrylovMethod::kBicgstabL) {
      o.l = 0;
    }
    accepted.push_back(o);
  }
  for (std::size_t k = 0; k < accepted.size(); ++k) {
    for (int side = 0; side < 3; ++side) {
      SCOPED_TRACE(std::to_string(k) + " side " + std::to_string(side));
      Fixture<T> f;
      KrylovOptions<T> options = accepted[k];
      if (side == 1) {
        options.left = &f.left;
      } else if (side == 2) {
        options.right = &f.right;
      }
      KrylovReport report;
      const Status s =
          SolveKrylov<T>(f.a, f.b.view(), f.x.view(), options, report);
      EXPECT_TRUE(s.ok() || s.code() == ErrorCode::kNumerical) << s.message();
      EXPECT_NE(report.outcome, KrylovOutcome::kNotRun);
    }
  }
}

}  // namespace
}  // namespace imce
