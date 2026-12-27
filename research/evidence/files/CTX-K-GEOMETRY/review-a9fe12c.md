SUBJECT: b7518fe99a705fd0d6d5d0f702df964310ae0ffeed196b7f7bc112c5b5c4f56e

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Rotated small-angle crossing | Withdrawn | The former example falls below the revised angular threshold. |
| 2. Redundant constraint making a rectangle flat | Withdrawn | The vertex-mean flatness calculation was removed. A different redundant-constraint failure appears in finding 8. |
| 3. Aligned duplicate after replacement | Withdrawn | The former replacement algorithm was deleted. Its nearly aligned example falls below the new shape threshold. |
| 4. Infinity at an exact sphere pole | Withdrawn | The ten-dimensional example is outside A2. A separate three-dimensional pole defect appears below. |
| 5. Loss of subnormal normalisation scale | Withdrawn | Outside the revised domain. |
| 6. Out-of-range radial-map centre | Open | The guard is present, but the rewrite removed the regression distinguishing an excessive coordinate from an exterior centre. |
| 7. Underflowed radial gauge | Withdrawn | The former magnitude and conditioning examples are excluded by A2. |
| 8. Tightest-bound regression | Open | The permutation and tightest-bound checks were removed. The new recursion can discard the entire tight facet. |
| 9. Mixed-scale segment crossing | Withdrawn | The earlier magnitudes are outside A2 and the length-based degeneracy rule was replaced. |
| 10. Overflow of segment parameters | Withdrawn | Outside the revised domain. |
| 11. Radial gauge cancellation | Withdrawn | The earlier example is outside the revised dimensional or shape scope. |
| 12. Subnormal perpendicular crossing | Withdrawn | Outside the revised domain. |
| 13. Claimed origin-classification regression | Withdrawn | The old fixture and corresponding claim were removed. The replacement normal checks are assessed below. |
| 14. Nearly parallel segments lose an exact shared endpoint | Fixed | The rotated collinear example now projects the shared endpoint to exactly one. The former nearly parallel examples are excluded by A2. |
| 15. Simplex facet cancellation | Withdrawn | The inverse-row algorithm was deleted. Facet normals are now constructed directly. |
| 16. LU growth | Withdrawn | The earlier dimensions and factorisation are gone. |
| 17. Nearly coincident facets produce inconsistent area | Withdrawn | The tight-vertex-mask algorithm was deleted and the cited polygon falls below the revised shape threshold. |
| 18. Polytope volume overflow and underflow | Withdrawn | The former cubes exceed the revised domain. The replacement tests cover both new magnitude limits. |
| 19. Radial inverse overflow | Withdrawn | The former square and query exceed the revised domain. |
| 20. Index-order summation and dimension cap | Fixed | The lead decision explicitly limits the specification to dimensions one through three. |
| 21. Hyperplane normalised-offset refusal | Fixed | The replacement test exercises the normalised-offset guard with valid raw inputs and includes an accepted limit. |
| 22. Additive predicate band | Open | The distinguishing classification checks were removed. The remaining caller-tolerance check also passes with a maximum instead of a sum. |
| 23. Backward-error checks | Withdrawn | Revised A2 explicitly removes this guarantee. |
| 24. Unbounded-polytope claim | Open | A genuine three-dimensional slab is no longer tested and is incorrectly accepted. |
| 25. Parallel-segment projection underflow | Withdrawn | The former endpoints exceed the revised domain. |
| 26. Simplex inverse scaling overflow | Withdrawn | The former inputs exceed A2 and the QR scaling path was deleted. |
| 27. Translated polytope scale | Withdrawn | The former flatness rule was deleted. The cited prism also fails the new shape criterion. |
| 28. Elongated parallelogram loses vertices | Fixed | The defining-equation feasibility filter was removed. The cited directions remain distinguishable in the new recursion. |
| 29. Independent facet intersections rejected | Open | The same diamond satisfies the new documented shape measure but is rejected by the new parallelism cutoff. |
| 30. Untested vertex-cap refusal | Withdrawn | The vertex cap was deleted. The replacement half-space limit has refusal and acceptance tests. |
| 31. Incorrect numeric-contract fixture descriptions | Withdrawn | Both former fixtures and their descriptions were removed. The new scaling description has a separate discrepancy below. |

| New finding | Assessment |
|---|---|
| 32. Segment-plane endpoint snapping exceeds the point tolerance | Blocking |
| 33. Projected collinear overlap loses a segment longer than the band | Blocking |
| 34. Signed zero changes the prescribed spherical azimuth | Blocking |
| 35. Forward-map accuracy is impossible with the documented call scale | Blocking |
| 36. Reference comparisons use enlarged or implementation-derived scales | Blocking |
| 37. Unit-normal checks were removed without equivalent coverage | Blocking |
| 38. Radial-map reference cases are not scaled copies as claimed | Blocking |
| 39. Classification can return boundary strictly outside the band | Blocking |
| 40. The per-function shape contract is incomplete | Blocking |

## Blocking findings

Header references are relative to `kernels/mesh/geometry/include/imce/kernels/mesh/`, test references to `kernels/mesh/geometry/`, and claim references to `research/claims/`.

I use `τ = 2^-24` and `θ = 2^-16` throughout. The numerical counterexamples below use the revised A2 domain and shape measures.

### 6. The radial-map upper-domain regression was removed

`polytope.h:734–757`, `tests/polytope_test.cc:219–236`, `CLM-GEOMETRY-CONTRACT.yaml:8–14`. Previous `tests/polytope_test.cc:742–758` at `57fac40`.

The replacement refusal loop supplies invalid centres to `[-1,1]²`. Every excessively large centre is also geometrically outside this square.

Removing only the upper-magnitude check for finite centre coordinates would still produce `kInvalidArgument` for those cases through the facet-gap check.

The previous regression deliberately separated these two reasons for refusal.

For the revised domain, let `M = 2^150` and construct the one-dimensional interval using

```text
 0.25 x ≤ 0.75 M
−0.25 x ≤ 0.75 M
```

The interval is `[-3M,3M]`. Both stored offsets are below `2^152`.

A centre `2M` is geometrically interior but must be refused for exceeding the input domain. A centre `M` must be accepted. The latter has shape measure `1/3`.

**Fix.** Restore the distinguishing regression at the revised limits, retaining the existing outside-domain loop.

### 8. A chain of parallel bounds discards the tight facet

`polytope.h:325–329,477–493,512–548,589–590,623–633`, `tests/polytope_test.cc:143–162`.

Let `h = 3 × 2^-42`. Supply these constraints in order:

```text
−x ≤ 0
−y ≤ 0
 y ≤ 1
 x ≤ 1 + 2h
 x ≤ 1 + h
 x ≤ 1
```

The polytope is the unit square. Its diameter is `√2`, its smallest nonzero directional sine is one, and its shape measure is approximately `√2`.

The coincidence band is

```text
B = 2^-40 (1 + 2h)
```

Consequently `h < B < 2h`.

The recursion processes the three right-hand bounds as follows.

- The loosest bound is infeasible on its own face because the tightest bound violates it by `2h`.
- The middle bound is skipped because it coincides within the band with the earlier loosest bound.
- The tightest bound is skipped because it coincides within the band with the earlier middle bound.

No right-hand face contributes.

The top and bottom faces still terminate at `x = 1`, so the first pass finds the correct bounding box. The second pass uses `(0.5,0.5)` and counts only three sides.

The returned area is therefore `0.75`. The exact area is one and the allowed error is `τd² = 2^-23`.

This is also a regression in test coverage. The prior tests at `57fac40` exercised three successive bounds in permutations and independently checked the retained tightest offset.

**Fix.** Select the tightest constraint of each coincident, equally directed group before counting faces. A skipped or infeasible representative must never suppress the actual contributing face. Test the example in all six orders with an independently specified area of one.

### 22. The classification tests no longer distinguish addition from maximum

`shapes.h:314–323`, `tests/shapes_test.cc:223–236`, `CLM-GEOMETRY-CONTRACT.yaml:30–33`. Previous `tests/shapes_test.cc:877–895` and `tests/polytope_test.cc:932–944`.

The implementation currently adds the two tolerances correctly.

The only positive caller-tolerance classification example uses a gap of `0.125`, numerical band `0.0625`, and caller tolerance `0.25`. Both addition and maximum classify the point as boundary.

Replacing the addition in `Locate` with

```cpp
std::max(tolerance, kGeometryTolerance * scale)
```

passes the replacement checks.

This loses the distinction established in the previous review, despite the continued explicit additive-band claim.

**Fix.** Restore the distinguishing tests with `τ = 2^-24`. For example, on the unit square with caller tolerance `τ`, test points at signed distances `1.5τ` and `2.5τ` from the side `x = 0`, keeping the other coordinate at `0.5`. Check boundary and outside respectively. Restore the corresponding simplex, ball and polytope checks.

### 24. A three-dimensional slab is accepted as bounded

`polytope.h:410–429,508–549,585–594,615–622,741–759`, `tests/polytope_test.cc:164–185`, `CLM-GEOMETRY-SHAPES.yaml:7–8,25–26`.

Consider

```text
0 ≤ z ≤ 1
```

in three dimensions.

This is an unbounded slab with exactly opposite normals. The documented shape conditions explicitly allow slabs.

Restricting either defining constraint to its face leaves a two-dimensional problem with only a satisfied parallel constraint.

`LasserreMeasure` skips every parallel constraint in its face loop. It returns zero without reaching `LasserreInterval`, the only place that sets `state.unbounded`.

Consequently:

- `PolytopeMeasure` returns successful zero.
- `MakePolytopeMap` accepts `(0,0,0.5)`.
- Mapping `(1,0,0)` through that map produces a zero gauge and division by zero.

The previous test at `57fac40:tests/polytope_test.cc:424–427` exercised this actual slab. The new fixture named `slab` additionally constrains a second coordinate. It is an infinite rectangular prism and reaches an unbounded interval, so it misses the regression.

**Fix.** Detect a feasible positive-dimensional subproblem with no remaining bounding constraints. Alternatively, establish boundedness independently before the measure recursion. Restore the genuine slab test with the new `kNumerical` status, add a single three-dimensional half-space, and check both measure and map construction.

### 29. The documented shape measure permits the previously rejected diamond

`polytope.h:23–31,318–322,477–490,585–594`, `CLM-GEOMETRY-CONTRACT.yaml:17–21`.

The earlier counterexample remains applicable. Let

```text
a = 0.625 × 2^-40

|a x + y| ≤ 1
|a x − y| ≤ 1
```

Its diameter is `2/a`, its normalised offset scale is `1/√(1+a²)`, and its smallest nonzero directional sine is `2a/(1+a²)`.

The documented two-dimensional shape measure is therefore

```text
q = σ d / S_P
  = 4/√(1+a²)
  ≈ 4.
```

This is well above `θ`.

Nevertheless, every nonzero restricted directional length is approximately `2a`, below `kParallelSine = 2^-30`. The recursion treats all directions as parallel, encounters an unrestricted line, and reports the bounded diamond as unbounded.

The assertion at `polytope.h:319–320` that every nonzero sine of a well-shaped polytope is at least `θ` does not follow from the documented formula. The factor `d/S_P` can be arbitrarily large.

**Fix.** Make the rank decisions consistent with the documented shape measure. If the intended measure requires a separate lower bound on directional separation, express that in the shape measure itself and reconcile the implementation, generator and claims. Retain the diamond as a regression under the applicable contract.

### 32. Segment-plane snapping can displace an intersection by hundreds of bands

`segment_intersection.h:12–21,33–35,245–271`, `tests/segment_intersection_test.cc:95–120`.

Use the plane `y = 0` and the segment

```text
p = (0, −2^-25)
q = (1, 2^-10 − 2^-25).
```

The scale is one and the band is `2^-24`. The angular sine is

```text
2^-10 / √(1 + 2^-20) > θ.
```

The exact intersection is `(2^-15,0)`.

The first endpoint lies within the plane-distance band, so the endpoint branch returns `p`. Its first-coordinate error is `2^-15`, which is **512 times the allowed point error**.

The endpoint's normal distance to the plane does not bound its distance along an oblique segment to the actual crossing.

**Fix.** For genuine opposite-side crossings, calculate the crossing before applying endpoint snapping. Snap only when the displacement along the segment satisfies the point tolerance. Exercise this case in both orientations, with a second case where both endpoint distances are within the band but the segment has a genuine interior crossing.

### 33. A collinear overlap longer than the band becomes a point

`segment_intersection.h:22–35,215–221,314–342`, `tests/segment_intersection_test.cc:145–176`.

In one dimension, take

```text
first  = [−1, 1]
second = [−2^-24, 2^-55].
```

Both segments are valid. Their angular sine is zero, explicitly well-shaped. The scale is one.

The common segment has length `2^-24 + 2^-55`, strictly greater than the band.

The second endpoint's projected parameter is computed from `1 + 2^-55`, which rounds to one. Its parameter becomes exactly `0.5`. The first projected parameter is `(1−2^-24)/2`.

The computed overlap length is therefore exactly `2^-24`. The strict comparison at line 331 fails, so the result is `kPoint` at `−2^-24`. The discarded endpoint is farther away than the permitted point error.

**Fix.** Determine the overlap endpoints first and compare their physical separation against the band using the original endpoint coordinates. Preserve a conservative decision at the rounding boundary. Add this example with reversal and exchange.

### 34. Signed zero produces a nonzero azimuth at an exact pole

`shapes.h:1018–1044`, `tests/shapes_test.cc:281–287`.

For the unit sphere centred at positive zero in every coordinate, call

```cpp
sphere.Inverse({-0.0, 0.0, 1.0})
```

Signed zero is permitted by the domain. The sphere is always well-shaped.

The point lies exactly on the positive polar axis, where the documented azimuth is zero. Its displacement has components `(-0,+0,1)`.

The implementation computes `atan2(+0,-0)`, which returns `π` in the relevant IEEE floating-point environment. The angular error is `π`, exceeding `2^-24`.

The existing north-pole case uses only positive zeros.

**Fix.** Explicitly assign azimuth zero when both transverse displacement components compare equal to zero. Test all four signed-zero combinations at both poles.

### 35. The forward-map accuracy bound cannot hold for all accepted reference coordinates

`shapes.h:34–54,404–420,564–583,811–826`, `polytope.h:655–677`, `CLM-GEOMETRY-CONTRACT.yaml:26–28`.

The file defines the call scale through the magnitudes of its data and point. The affine maps explicitly accept any reference point in the numeric domain.

Let

```text
A = 2^40 + 2^13.
```

Use the one-dimensional orthotope `[0,A]` and reference coordinate `A`. This orthotope is always well-shaped.

The exact image is

```text
A² = 2^80 + 2^54 + 2^26.
```

Binary64 spacing at this magnitude is `2^28`. Even the nearest representable result has error `2^26`.

The documented input scale is `A`, giving an allowed error of approximately `2^16`. The unavoidable rounding error exceeds it by approximately three orders of magnitude.

The same multiplication occurs for the one-dimensional simplex with vertices `0,A` and a ball of radius `A` centred at zero. The radial map of `[-A,A]` has the same representability problem.

All supplied numbers and even the exact image magnitude are inside A2.

**Fix.** Specify a feasible forward-map scale that accounts for extrapolation, or explicitly delimit the reference-coordinate region for which the forward accuracy guarantee applies. Apply the same rule to every map, the committed comparisons and the claim. Include an extrapolation regression demonstrating the chosen guarantee.

### 36. Some reference tolerances are enlarged or obtained from the implementation

`tests/shapes_test.cc:69–79,99–124,151–180`, `tests/polytope_test.cc:72–81`, `tests/segment_intersection_test.cc:33–43`, `shapes.h:34–54`, `CLM-GEOMETRY-CONTRACT.yaml:26–29`.

The comparison constants in `geometry_test_support.h:22–31` are independent. Several scales used with them are not the documented input scale.

For example, the orthotope at `tests/reference_cases.h:178–185` has largest input magnitude `5.842041015625`. Its expected mapped point has largest component approximately `9.03238648`.

The test permits an error of `9.03238648τ`, although `5.842041015625τ` is the documented call-scale allowance. A first-coordinate error of `7τ` would pass.

The simplex at `tests/reference_cases.h:1313–1331` similarly increases the vertex scale from approximately `3.1943` to `8.1680`. The ball at lines 2140–2155 increases it from approximately `3.8677` to `7.3712`.

Two additional comparisons depend directly on the implementation:

- `CheckMap` uses `p.scale()` to establish the allowed radial-map error. It also includes the diameter, which is documented in the radial shape measure but is not identified as a separate forward-map accuracy scale.
- `CheckPlane` uses `plane.offset()` to establish the allowed intersection-point error.

An implementation that inflates a stored scale can relax its own comparison. The raw reference normals, offsets and centre are available independently.

**Fix.** Resolve the forward-map scale in finding 35, then compute every reference error budget from the independent fixture data according to that definition. Generate or independently calculate normalised offsets and `S_P`. Compare the implementation's stored scale and offset separately.

### 37. The replacement tests omit independent checks of stored unit normals

`tests/polytope_test.cc:36–53,104–120`, `tests/segment_intersection_test.cc:33–43,95–110,178–198`, `tests/reference/make_reference.py:548–555,726–733`, `CLM-GEOMETRY-CONTRACT.yaml:26–27`.

The previous tests directly checked the normalised half-space and hyperplane normals, including the oblique normal `(3,4)`.

The replacement generated records contain raw normals, but their consumers never directly compare `Hyperplane::normal()` or a successful `Polytope::Facet(i).normal` against independently normalised reference values.

For example, an implementation that stores `(1.2,1.6)` and offset `4` for the hyperplane `(3,4)·x = 10` represents the same plane but has a normal of length two. An intersection calculation based on ratios of signed distances can still return the correct crossing point. The current direct signed-distance assertion uses an axis-aligned plane.

This leaves the unit-normal guarantee weaker than claimed and removes applicable coverage from `57fac40:tests/polytope_test.cc:177–186` and `tests/segment_intersection_test.cc:95–106`.

**Fix.** For each generated half-space and hyperplane, independently compute `n/|n|` and `b/|n|` from the reference data, preferably in the generator. Check the stored values directly, including oblique and domain-limit examples. Retain the intersection and measure comparisons.

### 38. The radial-map fixtures are not scaled copies of each case

`tests/reference/make_reference.py:521–547`, `tests/reference_cases.h:3241–3258`, `tests/polytope_test.cc:84–100`, `CLM-GEOMETRY-CONTRACT.yaml:22–25`.

The generator draws the radial reference direction `u` and the inverse query displacement inside the scale loop.

For the first one-dimensional polytope, the three reference directions in the committed header are

```text
−0x1.4b20000000000p-1
 0x1.1600000000000p-2
−0x1.1680000000000p-2
```

These are different directions or reference magnitudes. The inverse queries also differ after undoing the physical scale.

The statement that each radial-map case is supplied unscaled and scaled by `2^-136` and `2^136` is false. Only the underlying polytope and centre form scaled triples.

The test also accepts any total of at least 40 radial-map cases, despite the claim specifying 57.

**Fix.** Draw the reference direction and physical query displacement once per base polytope, then scale only the dimensional quantities. Regenerate the committed data, verify 57 cases, and check that each triple has the intended scaling relationship. Alternatively, accurately describe the independently sampled queries and verify the actual promised coverage.

### 39. Rounding can move an outside classification into the band

`shapes.h:47–54,314–323,463–484`, `CLM-GEOMETRY-CONTRACT.yaml:30–33`.

Take the one-dimensional orthotope

```text
[2^-80, 1]
```

and classify `x = −2^-24` at zero caller tolerance.

The shape measure is one and the call scale is one. The exact level is

```text
2^-24 + 2^-80 > τ.
```

The lower-side subtraction rounds to exactly `2^-24`. `Locate` therefore returns `kBoundary`, although the point lies strictly outside the documented band.

The revised acceptance allows neighbouring classifications inside the band. The header explicitly promises correct classification outside it. The generated reference selection at twice the band does not exercise this distinction.

**Fix.** Account for evaluation rounding at the predicate threshold. For example, use a conservative inner comparison with a justified rounding allowance, taking advantage of the permitted freedom inside the band. Add this example and corresponding inside and outside controls.

### 40. Several public functions lack the required shape measure

`research/contexts/CTX-K-GEOMETRY.yaml:25–29`, `shapes.h:26–33`, `polytope.h:20–34,197–208,235–244,254–264,273–285`, `segment_intersection.h:12–35,107–118,131–142`, `CLM-GEOMETRY-CONTRACT.yaml:17–21`.

A2 requires each function to document one shape measure and threshold. Both the common header and the claim say this requirement has been met.

The polytope file defines measures for classification, measure and radial mapping. It gives none for `MakePolytope`, `ToPolytope` or `IntersectPolytopes`. The segment file defines measures for the two intersection operations but gives none for `MakeHyperplane` or `SignedDistance`.

For example, the standalone query

```cpp
MakeHyperplane<2>({3.0, 4.0}, 10.0)->SignedDistance({3.0, 4.0})
```

has no segment, so the only supplied segment-plane angular measure cannot describe its conditioning.

**Fix.** Explicitly assign the always-well-shaped measure where appropriate, identify which operations inherit their input shape's measure, and distinguish structural validity checks from numerical degeneracy. Cover the resulting contract in the claim and tests.

## Non-blocking observations

- The reference generator is independent of the C++ implementation. It uses exact rational calculations for affine and intersection geometry, decimal arithmetic for the transcendental and normalisation references, and vertex enumeration followed by hull decomposition for polytope measures. The polytope reference method is independent of Lasserre's recursion.
- I inspected the committed case tables. Their counts are 54 orthotope, 63 simplex, 45 round-shape, 57 polytope, 57 radial-map, 72 segment-plane and 90 segment-pair cases. I found no out-of-domain numerical fixture inputs. The polytope base cases are bounded and meet the documented shape threshold.
- `tests/segment_intersection_test.cc:112–120` uses directions whose angular sines are approximately `2^-20`, below `θ`. The assertions exercise the current endpoint policy, but stronger evidence for the well-shaped regime would use a steeper direction while preserving the endpoint gaps.
- `tests/reference/make_reference.py:573–582` describes endpoint-to-segment minimisation as the general exact distance for nonintersecting segments. This is insufficient for arbitrary skew segments in three dimensions. The generated disjoint construction places the closest line intersection outside the second segment before translating it orthogonally, so I found no incorrect committed result attributable to this description.
- `segment_intersection.h:419–424` can return `kNumerical` for a zero-length first segment before observing an out-of-domain second segment. The claimed `kInvalidArgument` precedence is consequently broader than the implementation. This mixed-invalid-input example is outside the numerical counterexample domain.
- `shapes.h:94–95` leaves the `GeometryPoint` alias unconstrained. The shape and operation templates themselves impose the dimension constraints, so this does not establish an unsupported geometry operation.
- The reduction from 64 to 32 half-spaces is documented and tested. A1 specifies no minimum capacity.
- The committed review-7 report has SHA-256 `f2e8fe971943bc782e2e0b4b2370544a9d244a3410a577bd8f2160984705a34e`, matching its evidence record. The record identifies the earlier reviewed commit and subject.
- The incremental diff is confined to the declared geometry output and the two node claims. I found no additional layer, dependency or engine-invariant conflict.
- Both claims remain proposed. Fresh passing test evidence and the aggregate integration results covering `kernels` and `kernels/mesh` remain necessary before gluing.

I verified the rebuilt brief's subject against HEAD `a9fe12caadcd`, reviewed the requested `57fac40..a9fe12caadcd` change and its commit message, and checked the recorded lead decision. The geometry output at the incremental baseline matches the previously reviewed output at `9758c822bc65`. This was a static review with independent arithmetic and committed-data inspection. I did not build the project or run ctest.

VERDICT: return
