// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.foundation.array.scalars.no_exceptions:
// the public headers of the scalars module, through the layer's umbrella
// header, and each public template must compile without exceptions
// (CODING_STANDARD 3.8).
#include <array>
#include <complex>

#include "imce/foundation.h"

namespace imce {
namespace {

[[maybe_unused]] Status UsesEveryTemplate() {
  const Complex<float> a(1.0F, 2.0F);
  const Complex<double> b(a);
  const Complex<double> c =
      (b + b - b) * Complex<double>(std::complex<double>(1.0, 0.0)) / b;
  if (!(Conj(c) == c) || Norm(c) != 1.0 || Abs(c) != 1.0 ||
      c.ToStd() != std::complex<double>(1.0, 0.0)) {
    return Status(ErrorCode::kInternal, "complex");
  }
  Result<Array<Complex<double>, 2>> array = imce::CreateArray<Complex<double>>(
      MemorySpace::kHost, *imce::MakeExtents(2, 3), LayoutLeft{});
  if (!array.ok()) {
    return array.status();
  }
  const ArrayView<Complex<double>, 2> view = array->view();
  const ReadOnlyArrayView<Complex<double>, 2> read = AsReadOnly(view);
  const std::array<index_t, 2> at = {0, 0};
  if (!read.At(at).ok() || !imce::Subview(read, at, read.extents()).ok() ||
      read(0, 0) == read.AtLinear(1) || read.data() == nullptr) {
    return Status(ErrorCode::kInternal, "read-only view");
  }
  if (!imce::Slice(view, 0, 1).ok() || !imce::Slice(read, 1, 0).ok() ||
      !imce::Permute(view, std::array<rank_t, 2>{1, 0}).ok() ||
      !imce::Permute(read, std::array<rank_t, 2>{1, 0}).ok() ||
      !imce::Reshape(view, *imce::MakeExtents(6)).ok() ||
      !imce::Reshape(read, *imce::MakeExtents(6), LayoutLeft{}).ok() ||
      imce::Reshape(view, *imce::MakeExtents(6), LayoutRight{}).ok()) {
    return Status(ErrorCode::kInternal, "view operations");
  }
  if (!imce::Sum(view).ok() || !imce::Sum(read).ok()) {
    return Status(ErrorCode::kInternal, "sums");
  }
  const Result<PaddedView<Complex<double>, 2>> padded = imce::MakePaddedView(
      view, std::array<Padding, 2>{Padding::kWrap, Padding::kSymmetric});
  if (!padded.ok() || !imce::MakePaddedView(read, {}).ok() ||
      !imce::PadIndex(Padding::kReflect, -1, 3).ok() ||
      FoldIndex(Padding::kEdge, 5, 3) != 2 ||
      (*padded)(-1, 7) == Complex<double>(5.0)) {
    return Status(ErrorCode::kInternal, "padding");
  }
  return {};
}

}  // namespace
}  // namespace imce
