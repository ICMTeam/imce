// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions (imce.kernels.mesh.geometry.no_exceptions):
// instantiates every public template of kernels.mesh.geometry in 1D, 2D and
// 3D; building it is the test.
#include <array>
#include <cstddef>
#include <span>

#include "imce/kernels.h"
#include "imce/kernels/mesh/polytope.h"
#include "imce/kernels/mesh/segment_intersection.h"
#include "imce/kernels/mesh/shapes.h"

namespace imce {
namespace {

template <std::size_t D>
bool Use() {
  GeometryPoint<D> z{};
  GeometryPoint<D> o{};
  o.fill(1.0);
  bool ok = true;
  const auto box = MakeOrthotope<D>(z, o);
  ok = ok && box.ok() && box->Map(z).ok() && box->Inverse(z).ok() &&
       box->Level(z).ok() && box->Classify(z).ok() && box->Normal(0).ok();
  std::array<GeometryPoint<D>, D + 1> v{};
  for (std::size_t k = 0; k < D; ++k) {
    v[k + 1][k] = 1.0;
  }
  const auto simplex = MakeSimplex<D>(v);
  ok = ok && simplex.ok() && simplex->Map(z).ok() && simplex->Inverse(z).ok() &&
       simplex->Barycentric(z).ok() && simplex->Level(z).ok() &&
       simplex->Classify(z).ok() && simplex->Normal(0).ok();
  const auto ball = MakeBall<D>(z, 1.0);
  ok = ok && ball.ok() && ball->Map(z).ok() && ball->Inverse(z).ok() &&
       ball->Normal(o).ok() && ball->Level(z).ok() && ball->Classify(z).ok();
  if constexpr (D >= 2) {
    const auto sphere = MakeSphere<D>(z, 1.0);
    typename Sphere<D>::Angles a{};
    ok = ok && sphere.ok() && sphere->Map(a).ok() && sphere->Inverse(o).ok() &&
         sphere->AreaElement(a).ok() && sphere->Normal(o).ok() &&
         sphere->Level(z).ok() && sphere->Classify(z).ok();
  }
  const Polytope<D> cell = ToPolytope(*box);
  const auto both = IntersectPolytopes(cell, ToPolytope(*simplex));
  const std::array<Halfspace<D>, 1> h = {{{o, 1.0}}};
  const auto made = MakePolytope<D>(std::span<const Halfspace<D>>(h));
  GeometryPoint<D> c{};
  c.fill(0.5);
  const auto map = MakePolytopeMap(cell, c);
  ok = ok && both.ok() && made.ok() && PolytopeMeasure(cell).ok() &&
       cell.Level(z).ok() && cell.Classify(z).ok() && cell.Facet(0).ok() &&
       map.ok() && map->Map(z).ok() && map->Inverse(z).ok();
  const auto plane = MakeHyperplane<D>(o, 0.5);
  ok = ok && plane.ok() && plane->SignedDistance(z).ok() &&
       IntersectSegmentPlane<D>(z, o, *plane).ok() &&
       IntersectSegments<D>(z, o, o, z).ok();
  return ok;
}

[[maybe_unused]] bool GeometryNoExceptions() {
  return Use<1>() && Use<2>() && Use<3>();
}

}  // namespace
}  // namespace imce
