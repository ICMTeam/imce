// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.foundation.array.no_exceptions: the
// public headers of foundation.array, and each public template, must
// compile without exceptions (CODING_STANDARD 3.8).
#include <array>

#include "imce/foundation.h"

namespace imce {
namespace {

[[maybe_unused]] Status UsesEveryTemplate() {
  Result<Extents<2>> extents = imce::MakeExtents(2, 3);
  if (!extents.ok()) {
    return extents.status();
  }
  const std::array<extent_t, 2> values = {2, 3};
  if (!imce::MakeExtents<2>(values).ok()) {
    return Status(ErrorCode::kInternal, "extents");
  }
  Result<Layout<2>> strided =
      imce::MakeLayout(*extents, LayoutStride<2>{{1, 2}});
  if (!strided.ok()) {
    return strided.status();
  }
  Result<Array<double, 2>> left =
      imce::CreateArray<double>(MemorySpace::kHost, *extents, LayoutLeft{});
  if (!left.ok()) {
    return left.status();
  }
  Result<Array<double, 2>> right =
      imce::CreateArray<double>(MemorySpace::kHost, *extents, LayoutRight{});
  if (!right.ok()) {
    return right.status();
  }
  Status copied = Copy(*left, *right);
  static_cast<void>(copied);
  Result<ArrayView<double, 2>> view = left->HostView();
  if (!view.ok()) {
    return view.status();
  }
  const std::array<index_t, 2> at = {0, 0};
  if (!view->At(at).ok() || !imce::Subview(*view, at, *extents).ok() ||
      !view->layout().Offset(at).ok()) {
    return Status(ErrorCode::kInternal, "view");
  }
  (*view)(1, 2) = 1.0;
  const Launched filled = Fill(*view, 2.0);
  if (!filled.ok()) {
    return filled.status();
  }
  const Launched assigned = Assign(right->view(), *view);
  if (!assigned.ok()) {
    return assigned.status();
  }
  const Launched transformed = Transform(
      *view, [](double x, double y) { return x + y; }, *view, right->view());
  if (!transformed.ok()) {
    return transformed.status();
  }
  Result<double> dot = TransformReduce([](double x, double y) { return x * y; },
                                       *view, right->view());
  if (!dot.ok()) {
    return dot.status();
  }
  Result<double> sum = Sum(*view);
  if (!sum.ok()) {
    return sum.status();
  }
  return Fence(MemorySpace::kHost);
}

}  // namespace
}  // namespace imce
