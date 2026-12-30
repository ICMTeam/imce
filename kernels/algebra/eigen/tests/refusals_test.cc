// SPDX-License-Identifier: Apache-2.0
// The checks of SolveEigen() (CTX-K-EIGEN): each refusal with its code, one
// reason per call on otherwise valid arguments, and after each refusal the
// complete state compared with a snapshot: every output array, the start
// vector and the matrices byte for byte, every field of the report, and no
// call of any operator. The edges of each range are accepted.
#include <gtest/gtest.h>

#include <concepts>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "eigen_test_support.h"
#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas_options.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/algebra/eigen.h"
#include "imce/kernels/algebra/krylov.h"
#include "imce/kernels/algebra/linear_operator.h"
#include "imce/kernels/algebra/matrix_operators.h"

namespace imce::internal_eigen_test {
namespace {

constexpr index_t kN = 8;
constexpr index_t kK = 2;

// Counts the calls of every operator of a fixture.
// A fixture's dense operator with the given shape and space label,
// counting every Apply() and Diagonal() and reporting the memory the dense
// operator reads as its own (so overlap checks see it).
template <class T>
class Counting final : public LinearOperator<T> {
 public:
  Counting(const Dense<T>& d, std::int64_t* calls, index_t rows, index_t cols,
           MemorySpace space)
      : LinearOperator<T>(rows, cols, space), inner_(&d.op), calls_(calls) {}

 private:
  [[nodiscard]] Status ApplyChecked(
      bool transpose, T alpha, const ReadOnlyArrayView<T, 1>& x, T beta,
      const ArrayView<T, 1>& y) const noexcept override {
    ++*calls_;
    return inner_->Apply(transpose ? Transpose::kTranspose : Transpose::kNo,
                         alpha, x, beta, y);
  }
  [[nodiscard]] Status DiagonalChecked(
      const ArrayView<T, 1>& d) const noexcept override {
    ++*calls_;
    return inner_->Diagonal(d);
  }
  [[nodiscard]] bool SharesMemoryChecked(
      const ArrayView<T, 1>& v) const noexcept override {
    return inner_->SharesMemoryWith(v);
  }

  const DenseOperator<T>* inner_;
  std::int64_t* calls_;
};

template <class T>
ArrayView<T, 1> Labelled(T* data, index_t n, MemorySpace space) {
  return *MakeArrayView(View<T>(data, n, space),
                        *MakeLayout(*MakeExtents(n), LayoutLeft{}));
}

template <class T>
ArrayView<T, 2> Labelled2(T* data, index_t rows, index_t cols,
                          MemorySpace space) {
  return *MakeArrayView(View<T>(data, rows * cols, space),
                        *MakeLayout(*MakeExtents(rows, cols), LayoutLeft{}));
}

template <class T>
class Refusals : public ::testing::Test {
 protected:
  Refusals()
      : lap_(Laplacian(kN)),
        mass_(Mass(kN)),
        diag_(Diagonal(std::vector<double>(Z(kN), 0.5))),
        da_(lap_),
        db_(mass_),
        dt_(diag_),
        a_(da_, &calls_, kN, kN, MemorySpace::kHost),
        b_(db_, &calls_, kN, kN, MemorySpace::kHost),
        t_(dt_, &calls_, kN, kN, MemorySpace::kHost),
        start_(VectorOf<T>(std::vector<double>(Z(kN), 1.0))),
        start_view_(start_.view()),
        sym_(kN, kK, false),
        nonsym_(kN, kK, true),
        scratch_(kN, kK + 1, true) {}

  [[nodiscard]] EigenOptions<T> Valid(bool nonsymmetric) const {
    EigenOptions<T> o;
    o.method = nonsymmetric ? EigenMethod::kArnoldi : EigenMethod::kLanczos;
    o.problem =
        nonsymmetric ? EigenProblem::kNonsymmetric : EigenProblem::kSymmetric;
    o.which = EigenWhich::kLargestReal;
    o.count = kK;
    o.start = &start_view_;
    return o;
  }

  // Every byte a call could write or that the arguments view: the memory
  // of the outputs and the start vector actually passed (their required
  // spans), and every fixture array.
  [[nodiscard]] std::vector<std::vector<unsigned char>> Snapshot(
      const EigenOutputs<T>& out, const EigenOptions<T>& o) const {
    std::vector<std::vector<unsigned char>> s;
    auto add = [&s](const void* p, std::size_t bytes) {
      const auto* c = static_cast<const unsigned char*>(p);
      s.emplace_back(c, c + bytes);
    };
    auto span = [&add](const auto& v) {
      add(v.data(), sizeof(*v.data()) * Z(v.layout().required_span()));
    };
    span(out.values);
    span(out.values_imag);
    span(out.vectors);
    span(out.vectors_imag);
    span(out.residuals);
    if (o.start != nullptr) {
      span(*o.start);
    }
    for (const Outputs<T>* o : {&sym_, &nonsym_, &scratch_}) {
      add(o->values.view().data(),
          sizeof(double) * Z(o->values.extents().extent(0)));
      add(o->values_imag.view().data(),
          sizeof(double) * Z(o->values_imag.extents().extent(0)));
      add(o->residuals.view().data(),
          sizeof(double) * Z(o->residuals.extents().extent(0)));
      add(o->vectors.view().data(),
          sizeof(T) * Z(o->vectors.extents().extent(0) *
                        o->vectors.extents().extent(1)));
      add(o->vectors_imag.view().data(),
          sizeof(T) * Z(o->vectors_imag.extents().extent(0) *
                        o->vectors_imag.extents().extent(1)));
    }
    add(start_.view().data(), sizeof(T) * Z(kN));
    for (const Dense<T>* d : {&da_, &db_, &dt_}) {
      add(d->storage.view().data(), sizeof(T) * Z(kN * kN));
    }
    return s;
  }

  // One refusal: its code, and the whole state unchanged.
  void Expect(const LinearOperator<T>& a, const EigenOptions<T>& o,
              const EigenOutputs<T>& out, ErrorCode code,
              const std::string& what, EigenReport* report_place = nullptr) {
    SCOPED_TRACE(what);
    EigenReport local;
    EigenReport& report = report_place == nullptr ? local : *report_place;
    report.outcome = EigenOutcome::kNotFinite;
    report.converged = 77;
    report.iterations = 5;
    report.restarts = 6;
    report.deflation_checks = 7;
    report.operator_applications = 8;
    report.b_applications = 9;
    report.preconditioner_applications = 10;
    report.inner_solves = 11;
    report.inner_iterations = 12;
    report.inner_outcome = KrylovOutcome::kStagnation;
    report.inner_breakdown = KrylovBreakdown::kPivot;
    const EigenReport before = report;
    const std::vector<std::vector<unsigned char>> snapshot = Snapshot(out, o);
    calls_ = 0;
    const Status status = SolveEigen<T>(a, o, out, report);
    EXPECT_EQ(status.code(), code) << status.message();
    EXPECT_EQ(calls_, 0);
    EXPECT_TRUE(Snapshot(out, o) == snapshot);
    EXPECT_EQ(report.outcome, before.outcome);
    EXPECT_EQ(report.converged, before.converged);
    EXPECT_EQ(report.iterations, before.iterations);
    EXPECT_EQ(report.restarts, before.restarts);
    EXPECT_EQ(report.deflation_checks, before.deflation_checks);
    EXPECT_EQ(report.operator_applications, before.operator_applications);
    EXPECT_EQ(report.b_applications, before.b_applications);
    EXPECT_EQ(report.preconditioner_applications,
              before.preconditioner_applications);
    EXPECT_EQ(report.inner_solves, before.inner_solves);
    EXPECT_EQ(report.inner_iterations, before.inner_iterations);
    EXPECT_EQ(report.inner_outcome, before.inner_outcome);
    EXPECT_EQ(report.inner_breakdown, before.inner_breakdown);
  }

  void ExpectOption(const EigenOptions<T>& o, ErrorCode code,
                    const std::string& what) {
    const bool nonsym = o.problem == EigenProblem::kNonsymmetric;
    Expect(a_, o, (nonsym ? nonsym_ : sym_).views(), code, what);
  }

  // An accepted edge: the call is not refused.
  void Accepted(const EigenOptions<T>& o, const std::string& what) {
    SCOPED_TRACE(what);
    const bool nonsym = o.problem == EigenProblem::kNonsymmetric;
    const Outputs<T> out(kN, o.count, nonsym);
    EigenReport report;
    const Status status = SolveEigen<T>(a_, o, out.views(), report);
    EXPECT_TRUE(status.ok() || status.code() == ErrorCode::kNumerical)
        << status.message();
  }

  Matrix lap_;
  Matrix mass_;
  Matrix diag_;
  Dense<T> da_;
  Dense<T> db_;
  Dense<T> dt_;
  std::int64_t calls_ = 0;
  Counting<T> a_;
  Counting<T> b_;
  Counting<T> t_;
  Array<T, 1> start_;
  ReadOnlyArrayView<T, 1> start_view_;
  Outputs<T> sym_;
  Outputs<T> nonsym_;
  Outputs<T> scratch_;
};

TYPED_TEST_SUITE(Refusals, ScalarTypes);

TYPED_TEST(Refusals, OptionsOutsideTheirEnumerators) {
  using T = TypeParam;
  EigenOptions<T> o = this->Valid(false);
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  o.method = static_cast<EigenMethod>(9);
  this->ExpectOption(o, ErrorCode::kInvalidArgument, "method");
  o = this->Valid(false);
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  o.problem = static_cast<EigenProblem>(9);
  this->Expect(this->a_, o, this->sym_.views(), ErrorCode::kInvalidArgument,
               "problem");
  o = this->Valid(false);
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  o.which = static_cast<EigenWhich>(9);
  this->ExpectOption(o, ErrorCode::kInvalidArgument, "which");
}

TYPED_TEST(Refusals, TolerancesOutsideTheDomain) {
  using T = TypeParam;
  constexpr double EigenOptions<T>::* kTolerances[] = {
      &EigenOptions<T>::relative_tolerance,
      &EigenOptions<T>::absolute_tolerance, &EigenOptions<T>::inner_tolerance};
  const double bad[] = {-1.0,
                        std::numeric_limits<double>::quiet_NaN(),
                        std::numeric_limits<double>::infinity(),
                        0x1p501,
                        0x1p-501,
                        std::numeric_limits<double>::denorm_min(),
                        -0x1p-500};
  for (double v : bad) {
    for (int which = 0; which < 3; ++which) {
      EigenOptions<T> o = this->Valid(false);
      o.*kTolerances[which] = v;
      this->ExpectOption(
          o, ErrorCode::kInvalidArgument,
          "tolerance " + std::to_string(which) + " " + std::to_string(v));
    }
  }
  for (double v : {0.0, 0x1p-500, 0x1p500}) {
    for (int which = 0; which < 3; ++which) {
      EigenOptions<T> o = this->Valid(false);
      o.max_iterations = 2;
      o.*kTolerances[which] = v;
      this->Accepted(o, "tolerance edge " + std::to_string(v));
    }
  }
}

TYPED_TEST(Refusals, ShiftsOutsideTheDomain) {
  using T = TypeParam;
  std::vector<double> bad{std::numeric_limits<double>::quiet_NaN(),
                          std::numeric_limits<double>::infinity(),
                          -std::numeric_limits<double>::infinity(),
                          0x1p501,
                          0x1p-501,
                          -0x1p501};
  if (std::same_as<T, float>) {
    for (double v : {0x1p61, 0x1p-61, -0x1p61, 1e-50}) {
      bad.push_back(v);
    }
  }
  for (double v : bad) {
    EigenOptions<T> o = this->Valid(false);
    o.which = EigenWhich::kNearestShift;
    o.shift = v;
    this->ExpectOption(o, ErrorCode::kInvalidArgument,
                       "shift " + std::to_string(v));
  }
  const double edge = std::same_as<T, float> ? 0x1p60 : 0x1p500;
  for (double v : {edge, -edge, 1.0 / edge, 0.0}) {
    EigenOptions<T> o = this->Valid(false);
    o.method = EigenMethod::kPower;
    o.which = EigenWhich::kLargestMagnitude;
    o.count = 1;
    o.shift = v;
    o.max_iterations = 1;
    this->Accepted(o, "shift edge " + std::to_string(v));
  }
}

TYPED_TEST(Refusals, LimitsAndCounts) {
  using T = TypeParam;
  EigenOptions<T> o = this->Valid(false);
  o.max_iterations = -1;
  this->ExpectOption(o, ErrorCode::kInvalidArgument, "max_iterations");
  o = this->Valid(false);
  o.inner_max_iterations = -1;
  this->ExpectOption(o, ErrorCode::kInvalidArgument, "inner_max_iterations");
  for (std::int64_t r :
       {std::int64_t{0}, std::int64_t{-1}, std::int64_t{4097}}) {
    o = this->Valid(false);
    o.inner_restart = r;
    this->ExpectOption(o, ErrorCode::kInvalidArgument,
                       "inner_restart " + std::to_string(r));
  }
  for (index_t k : {index_t{0}, index_t{-1}}) {
    o = this->Valid(false);
    o.count = k;
    this->ExpectOption(o, ErrorCode::kInvalidArgument,
                       "count " + std::to_string(k));
  }
  o = this->Valid(false);
  o.count = kN + 1;
  {
    const Outputs<T> out(kN, kN + 1, false);
    this->Expect(this->a_, o, out.views(), ErrorCode::kInvalidArgument,
                 "count above the order");
  }
  for (std::int64_t m : {std::int64_t{-1}, std::int64_t{1025}}) {
    o = this->Valid(false);
    o.subspace = m;
    this->ExpectOption(o, ErrorCode::kInvalidArgument,
                       "subspace " + std::to_string(m));
  }
  o = this->Valid(false);
  o.subspace = kK;
  this->ExpectOption(o, ErrorCode::kInvalidArgument, "Lanczos subspace k");
  o = this->Valid(true);
  o.subspace = kK + 1;
  this->ExpectOption(o, ErrorCode::kInvalidArgument, "Arnoldi subspace k+1");
  EXPECT_EQ(kMaxEigenSubspace, 1024);
  EXPECT_EQ(kMaxKrylovRestart, 4096);
  // The edges.
  o = this->Valid(false);
  o.max_iterations = 0;
  this->Accepted(o, "max_iterations 0");
  for (std::int64_t r : {std::int64_t{1}, std::int64_t{4096}}) {
    o = this->Valid(false);
    o.which = EigenWhich::kNearestShift;
    o.shift = 0.25;
    o.inner_restart = r;
    o.max_iterations = 1;
    this->Accepted(o, "inner_restart edge");
  }
  o = this->Valid(false);
  o.subspace = kK + 1;
  this->Accepted(o, "Lanczos subspace k+1");
  o = this->Valid(true);
  o.subspace = kK + 2;
  this->Accepted(o, "Arnoldi subspace k+2");
  o = this->Valid(false);
  o.subspace = 1024;
  this->Accepted(o, "subspace 1024");
  o = this->Valid(false);
  o.count = kN;
  this->Accepted(o, "count n");
}

TYPED_TEST(Refusals, CombinationsTheListDoesNotHave) {
  using T = TypeParam;
  struct Case {
    EigenMethod method;
    EigenProblem problem;
    EigenWhich which;
    index_t count;
    bool preconditioner;
    const char* what;
  };
  const EigenProblem s = EigenProblem::kSymmetric;
  const EigenProblem ns = EigenProblem::kNonsymmetric;
  for (const Case& c :
       {Case{EigenMethod::kPower, s, EigenWhich::kLargestReal, 1, false,
             "power which"},
        Case{EigenMethod::kPower, s, EigenWhich::kLargestMagnitude, 2, false,
             "power count"},
        Case{EigenMethod::kInverse, s, EigenWhich::kLargestMagnitude, 1, false,
             "inverse which"},
        Case{EigenMethod::kInverse, s, EigenWhich::kNearestShift, 2, false,
             "inverse count"},
        Case{EigenMethod::kLanczos, ns, EigenWhich::kLargestReal, 2, false,
             "Lanczos non-symmetric"},
        Case{EigenMethod::kArnoldi, s, EigenWhich::kLargestReal, 2, false,
             "Arnoldi symmetric"},
        Case{EigenMethod::kLobpcg, ns, EigenWhich::kSmallestReal, 2, false,
             "LOBPCG non-symmetric"},
        Case{EigenMethod::kLobpcg, s, EigenWhich::kLargestMagnitude, 2, false,
             "LOBPCG magnitude"},
        Case{EigenMethod::kLobpcg, s, EigenWhich::kNearestShift, 2, false,
             "LOBPCG shift"},
        Case{EigenMethod::kLanczos, s, EigenWhich::kLargestReal, 2, true,
             "Lanczos preconditioner"},
        Case{EigenMethod::kPower, s, EigenWhich::kLargestMagnitude, 1, true,
             "power preconditioner"}}) {
    EigenOptions<T> o = this->Valid(c.problem == ns);
    o.method = c.method;
    o.which = c.which;
    o.count = c.count;
    o.preconditioner = c.preconditioner ? &this->t_ : nullptr;
    const Outputs<T> out(kN, c.count, c.problem == ns);
    this->Expect(this->a_, o, out.views(), ErrorCode::kInvalidArgument, c.what);
  }
  // B with a non-symmetric problem is accepted for power and inverse
  // iteration and Arnoldi (generalised non-symmetric problems).
  for (EigenMethod method :
       {EigenMethod::kPower, EigenMethod::kInverse, EigenMethod::kArnoldi}) {
    EigenOptions<T> o = this->Valid(true);
    o.method = method;
    o.which = WhichFor(method, EigenWhich::kLargestReal);
    o.count = method == EigenMethod::kArnoldi ? kK : 1;
    o.shift = 0.25;
    o.b = &this->b_;
    o.max_iterations = 1;
    this->Accepted(o, "B with a non-symmetric problem");
  }
}

TYPED_TEST(Refusals, OperatorsAndStartVector) {
  using T = TypeParam;
  const Counting<T> wide(this->da_, &this->calls_, kN, kN + 1,
                         MemorySpace::kHost);
  this->Expect(wide, this->Valid(false), this->sym_.views(), ErrorCode::kShape,
               "A not square");
  const Counting<T> small(this->da_, &this->calls_, kN - 1, kN - 1,
                          MemorySpace::kHost);
  const Counting<T> device(this->da_, &this->calls_, kN, kN,
                           MemorySpace::kDevice);
  EigenOptions<T> o = this->Valid(false);
  o.b = &small;
  this->ExpectOption(o, ErrorCode::kShape, "B of another order");
  o = this->Valid(false);
  o.method = EigenMethod::kLobpcg;
  o.preconditioner = &small;
  this->ExpectOption(o, ErrorCode::kShape, "preconditioner of another order");
  this->Expect(device, this->Valid(false), this->sym_.views(),
               ErrorCode::kMemoryAccess, "A on the device");
  o = this->Valid(false);
  o.b = &device;
  this->ExpectOption(o, ErrorCode::kMemoryAccess, "B on the device");
  o = this->Valid(false);
  o.method = EigenMethod::kLobpcg;
  o.preconditioner = &device;
  this->ExpectOption(o, ErrorCode::kMemoryAccess, "preconditioner on device");
  Array<T, 1> shorter = VectorOf<T>(std::vector<double>(Z(kN - 1), 1.0));
  const ReadOnlyArrayView<T, 1> sv = shorter.view();
  o = this->Valid(false);
  o.start = &sv;
  this->ExpectOption(o, ErrorCode::kShape, "start of another extent");
  const ReadOnlyArrayView<T, 1> dv =
      Labelled<T>(this->start_.view().data(), kN, MemorySpace::kDevice);
  o = this->Valid(false);
  o.start = &dv;
  this->ExpectOption(o, ErrorCode::kMemoryAccess, "start on the device");
}

TYPED_TEST(Refusals, OutputsOfOtherExtentsSpacesAndLayouts) {
  using T = TypeParam;
  Outputs<T>& s = this->sym_;
  Outputs<T>& ns = this->nonsym_;
  Outputs<T>& x = this->scratch_;  // n x (k + 1), k + 1 values
  const EigenOptions<T> so = this->Valid(false);
  const EigenOptions<T> no = this->Valid(true);
  auto with = [](EigenOutputs<T> v, auto change) {
    change(v);
    return v;
  };
  struct Shape {
    bool nonsym;
    EigenOutputs<T> out;
    const char* what;
  };
  const std::vector<Shape> shapes{
      {false, with(s.views(), [&](auto& v) { v.values = x.values.view(); }),
       "values k+1"},
      {false,
       with(s.views(), [&](auto& v) { v.residuals = x.residuals.view(); }),
       "residuals k+1"},
      {false, with(s.views(), [&](auto& v) { v.vectors = x.vectors.view(); }),
       "vectors n x (k+1)"},
      {false,
       with(s.views(),
            [&](auto& v) {
              v.vectors = Labelled2<T>(x.vectors.view().data(), kN - 1, kK,
                                       MemorySpace::kHost);
            }),
       "vectors (n-1) x k"},
      {true, with(ns.views(), [&](auto& v) { v.values_imag = {}; }),
       "non-symmetric values_imag empty"},
      {true, with(ns.views(), [&](auto& v) { v.vectors_imag = {}; }),
       "non-symmetric vectors_imag empty"},
      {false,
       with(s.views(), [&](auto& v) { v.values_imag = x.values_imag.view(); }),
       "symmetric values_imag k+1"},
      {false,
       with(s.views(),
            [&](auto& v) { v.vectors_imag = x.vectors_imag.view(); }),
       "symmetric vectors_imag n x (k+1)"}};
  for (const Shape& c : shapes) {
    this->Expect(this->a_, c.nonsym ? no : so, c.out, ErrorCode::kShape,
                 c.what);
  }
  const MemorySpace dev = MemorySpace::kDevice;
  const std::vector<Shape> spaces{
      {true,
       with(ns.views(),
            [&](auto& v) {
              v.values = Labelled<double>(ns.values.view().data(), kK, dev);
            }),
       "values on the device"},
      {true,
       with(ns.views(),
            [&](auto& v) {
              v.values_imag =
                  Labelled<double>(ns.values_imag.view().data(), kK, dev);
            }),
       "values_imag on the device"},
      {true,
       with(ns.views(),
            [&](auto& v) {
              v.residuals =
                  Labelled<double>(ns.residuals.view().data(), kK, dev);
            }),
       "residuals on the device"},
      {true,
       with(ns.views(),
            [&](auto& v) {
              v.vectors = Labelled2<T>(ns.vectors.view().data(), kN, kK, dev);
            }),
       "vectors on the device"},
      {true,
       with(ns.views(),
            [&](auto& v) {
              v.vectors_imag =
                  Labelled2<T>(ns.vectors_imag.view().data(), kN, kK, dev);
            }),
       "vectors_imag on the device"}};
  for (const Shape& c : spaces) {
    this->Expect(this->a_, no, c.out, ErrorCode::kMemoryAccess, c.what);
  }
  // Stored by rows.
  auto by_rows = [](T* data) {
    return *MakeArrayView(View<T>(data, kN * kK, MemorySpace::kHost),
                          *MakeLayout(*MakeExtents(kN, kK), LayoutRight{}));
  };
  this->Expect(
      this->a_, no,
      with(ns.views(),
           [&](auto& v) { v.vectors = by_rows(ns.vectors.view().data()); }),
      ErrorCode::kInvalidArgument, "vectors by rows");
  this->Expect(this->a_, no,
               with(ns.views(),
                    [&](auto& v) {
                      v.vectors_imag = by_rows(ns.vectors_imag.view().data());
                    }),
               ErrorCode::kInvalidArgument, "vectors_imag by rows");
}

TYPED_TEST(Refusals, OverlappingMemory) {
  using T = TypeParam;
  Outputs<T>& ns = this->nonsym_;
  const EigenOptions<T> no = this->Valid(true);
  auto with = [](EigenOutputs<T> v, auto change) {
    change(v);
    return v;
  };
  this->Expect(this->a_, no,
               with(ns.views(), [&](auto& v) { v.residuals = v.values; }),
               ErrorCode::kInvalidArgument, "residuals over values");
  this->Expect(this->a_, no,
               with(ns.views(), [&](auto& v) { v.values_imag = v.values; }),
               ErrorCode::kInvalidArgument, "values_imag over values");
  this->Expect(this->a_, no,
               with(ns.views(), [&](auto& v) { v.vectors_imag = v.vectors; }),
               ErrorCode::kInvalidArgument, "vectors_imag over vectors");
  // An output over the start vector: vectors whose first column is it.
  {
    Array<T, 2> both =
        *CreateArray<T, 2>(MemorySpace::kHost, *MakeExtents(kN, kK));
    for (index_t j = 0; j < kK; ++j) {
      for (index_t i = 0; i < kN; ++i) {
        both.view()(i, j) = static_cast<T>(0.5);
      }
    }
    const ReadOnlyArrayView<T, 1> column =
        Labelled<T>(both.view().data(), kN, MemorySpace::kHost);
    EigenOptions<T> o = no;
    o.start = &column;
    this->Expect(this->a_, o,
                 with(ns.views(), [&](auto& v) { v.vectors = both.view(); }),
                 ErrorCode::kInvalidArgument, "vectors over the start");
  }
  // An output over the report.
  {
    EigenReport report;
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
    double* inside = reinterpret_cast<double*>(&report);
    this->Expect(
        this->a_, no,
        with(ns.views(),
             [&](auto& v) {
               v.residuals = Labelled<double>(inside, kK, MemorySpace::kHost);
             }),
        ErrorCode::kInvalidArgument, "residuals over the report", &report);
  }
  // Outputs over memory an operator reads: the dense storages of A, B and
  // the preconditioner.
  const Dense<T>* const dense[] = {&this->da_, &this->db_, &this->dt_};
  for (int which = 0; which < 3; ++which) {
    const Dense<T>& d = *dense[which];
    T* storage = const_cast<T*>(d.storage.view().data());
    EigenOptions<T> o = this->Valid(false);
    o.method = EigenMethod::kLobpcg;
    o.which = EigenWhich::kSmallestReal;
    o.b = &this->b_;
    o.preconditioner = &this->t_;
    this->Expect(this->a_, o,
                 with(this->sym_.views(),
                      [&](auto& v) {
                        v.vectors =
                            Labelled2<T>(storage, kN, kK, MemorySpace::kHost);
                      }),
                 ErrorCode::kInvalidArgument,
                 "vectors over an operator's matrix " + std::to_string(which));
    if constexpr (std::same_as<T, double>) {
      this->Expect(this->a_, o,
                   with(this->sym_.views(),
                        [&](auto& v) {
                          v.values =
                              Labelled<double>(storage, kK, MemorySpace::kHost);
                        }),
                   ErrorCode::kInvalidArgument,
                   "values over an operator's matrix " + std::to_string(which));
    }
  }
}

TYPED_TEST(Refusals, SymmetricOutputsMayOmitTheImaginaryParts) {
  using T = TypeParam;
  const Outputs<T> full(kN, kK, true);
  EigenOptions<T> o = this->Valid(false);
  EigenReport report;
  const Status status = SolveEigen<T>(this->a_, o, full.views(), report);
  ASSERT_TRUE(status.ok()) << status.message();
  for (index_t j = 0; j < kK; ++j) {
    EXPECT_EQ(full.values_imag.view()(j), 0.0);
    for (index_t i = 0; i < kN; ++i) {
      EXPECT_EQ(full.vectors_imag.view()(i, j), T{0});
    }
  }
  const Outputs<T> empty(kN, kK, false);
  EXPECT_TRUE(SolveEigen<T>(this->a_, o, empty.views(), report).ok());
  // vectors_imag with no elements in either orientation (n x 0, 0 x k).
  for (const auto& [rows, cols] : {std::pair<index_t, index_t>{kN, 0},
                                   std::pair<index_t, index_t>{0, kK}}) {
    SCOPED_TRACE(::testing::Message() << rows << " x " << cols);
    Array<T, 2> none =
        *CreateArray<T, 2>(MemorySpace::kHost, *MakeExtents(rows, cols));
    EigenOutputs<T> views = empty.views();
    views.vectors_imag = none.view();
    const Status accepted = SolveEigen<T>(this->a_, o, views, report);
    EXPECT_TRUE(accepted.ok()) << accepted.message();
  }
}

}  // namespace
}  // namespace imce::internal_eigen_test
