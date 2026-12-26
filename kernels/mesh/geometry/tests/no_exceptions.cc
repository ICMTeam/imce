// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.kernels.mesh.geometry.no_exceptions:
// the public headers of kernels.mesh.geometry, through the layer's umbrella
// header, must compile without exceptions (CODING_STANDARD 3.8). Every
// public template is instantiated in two and three dimensions.
#include <array>
#include <cstddef>

#include "imce/foundation.h"
#include "imce/kernels.h"

namespace imce {
namespace {

template <std::size_t Dim>
[[maybe_unused]] Status UsesEveryFunction(const GeometryPoint<Dim>& x) {
  GeometryPoint<Dim> one{};
  one.fill(1.0);
  Result<Orthotope<Dim>> box = MakeOrthotope<Dim>(GeometryPoint<Dim>{}, one);
  std::array<GeometryPoint<Dim>, Dim + 1> vertices{};
  for (std::size_t k = 0; k < Dim; ++k) {
    vertices[k + 1][k] = 1.0;
  }
  Result<Simplex<Dim>> simplex = MakeSimplex<Dim>(vertices);
  Result<Ball<Dim>> ball = MakeBall<Dim>(x, 1.0);
  Result<Sphere<Dim>> sphere = MakeSphere<Dim>(x, 1.0);
  if (!box.ok() || !simplex.ok() || !ball.ok() || !sphere.ok()) {
    return Status(ErrorCode::kInternal, "shapes");
  }
  // Every map, inverse and level function returns a Result (the numeric
  // contract refuses inputs outside the domain).
  const double sum =
      box->Measure() +
      box->Level(box->Map(box->Inverse(x).value()).value()).value() +
      simplex->Measure() +
      simplex->Level(simplex->Map(simplex->Inverse(x).value()).value())
          .value() +
      simplex->Barycentric(x).value()[0] + simplex->Determinant() +
      ball->Measure() +
      ball->Level(ball->Map(ball->Inverse(x).value()).value()).value() +
      sphere->Measure() + sphere->Level(x).value() +
      sphere->AreaElement(typename Sphere<Dim>::Angles{}).value();
  Result<GeometryPoint<Dim>> normals[] = {
      box->FacetNormal(0), simplex->FacetNormal(0), ball->Normal(one),
      sphere->Normal(one)};
  Result<PointLocation> located[] = {
      box->Classify(x, 0.0), simplex->Classify(x, 0.0), ball->Classify(x, 0.0),
      sphere->Classify(x, 0.0)};
  Result<double> offset = simplex->FacetOffset(0);
  Result<typename Sphere<Dim>::Angles> angles = sphere->Inverse(one);
  if (!angles.ok() || !offset.ok() || sum != sum) {
    return Status(ErrorCode::kInternal, "maps");
  }
  const GeometryPoint<Dim> mapped = sphere->Map(*angles).value();
  const std::array<Halfspace<Dim>, 1> halfspaces{{{one, 1.0}}};
  Result<Polytope<Dim>> made = MakePolytope<Dim>(halfspaces);
  if (!made.ok()) {
    return made.status();
  }
  Polytope<Dim> cell = ToPolytope(*box);
  Result<Polytope<Dim>> both = IntersectPolytopes(cell, ToPolytope(*simplex));
  if (!both.ok()) {
    return both.status();
  }
  Result<double> measure = PolytopeMeasure(*both);
  Result<PolytopeMap<Dim>> map =
      MakePolytopeMap(cell, box->Map(mapped).value());
  Result<Halfspace<Dim>> facet = both->Facet(0);
  Result<PointLocation> where = both->Classify(x, 0.0);
  Result<Hyperplane<Dim>> plane = MakeHyperplane<Dim>(one, 0.5);
  if (!measure.ok() || !map.ok() || !facet.ok() || !where.ok() || !plane.ok() ||
      !normals[0].ok() || !located[0].ok()) {
    return Status(ErrorCode::kInternal, "polytope");
  }
  const GeometryPoint<Dim> back = map->Inverse(map->Map(x).value()).value();
  Result<double> distance = plane->SignedDistance(back);
  Result<double> level = both->Level(back);
  if (!distance.ok() || !level.ok()) {
    return Status(ErrorCode::kInternal, "levels");
  }
  Result<SegmentIntersection<Dim>> crossing =
      IntersectSegmentPlane<Dim>(back, one, *plane, 0.0);
  Result<SegmentIntersection<Dim>> meeting =
      IntersectSegments<Dim>(x, one, back, map->centre(), 0.0);
  if (!crossing.ok() || !meeting.ok()) {
    return Status(ErrorCode::kInternal, "segments");
  }
  return Status::Ok();
}

[[maybe_unused]] Status UsesBothDimensions() {
  if (Status s = UsesEveryFunction<2>({0.25, 0.5}); !s.ok()) {
    return s;
  }
  return UsesEveryFunction<3>({0.25, 0.5, 0.125});
}

}  // namespace
}  // namespace imce
