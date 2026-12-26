SUBJECT: 4427f0f41eb47d1d63a7d6106ff1ea4c54384d52204390a04e23097fc0ffc93f

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Rotated small-angle crossing | Fixed | The nonparallel shared-endpoint shortcut and its regressions remain intact. |
| 2. Redundant constraint making a rectangle flat | Open | The original rectangle is now deliberately classified as flat. A repeated constraint can still turn an above-band rectangle into a flat one. |
| 3. Aligned duplicate after replacement | Fixed | Connected-component merging and permutation checks remain intact. |
| 4. Infinity at an exact sphere pole | Fixed | Zero-factor handling and the ten-dimensional regression remain intact. |
| 5. Loss of subnormal normalisation scale | Withdrawn | The counterexample is outside A2. |
| 6. Out-of-range radial-map centre | Fixed | The new diamond distinguishes numeric rejection from geometric rejection and includes the accepted limit. The claim needs a wording correction below. |
| 7. Underflowed radial gauge | Fixed | The earlier out-of-domain examples remain excluded and the cancellation example is refused. |
| 8. Tightest-bound regression | Fixed | The direct exact-offset assertion remains intact. |
| 9. Mixed-scale segment crossing | Fixed | The degenerate-segment refusals and above-band control remain intact. |
| 10. Overflow of segment parameters | Withdrawn | The previous example is outside A2 and violates the length condition. |
| 11. Radial gauge cancellation | Fixed | The boundary centre is refused, with an interior control. |
| 12. Subnormal perpendicular crossing | Withdrawn | Its inputs are outside A2. |
| 13. Claimed origin-classification regression | Fixed | The single-half-space classification and tilted-normal checks remain intact. |
| 14. Nearly parallel segments lose an exact shared endpoint | Open | The original example is repaired. The new projection clipping still loses exact endpoint incidences in other orientations. |
| 15. Simplex facet cancellation | Fixed | Facet-local Householder factorisation removes the inverse-row cancellation. The tetrahedron regression checks the plane, incident residuals and classifications. |
| 16. LU growth | Fixed | Householder QR removes the identified growth mechanism. The two 16-dimensional analogues have independent references. A separate inverse overflow appears below. |
| 17. Nearly coincident facets produce inconsistent area | Open | The original quadrilateral is repaired. Overlapping tight-vertex sets can now double-count a substantial part of a facet. |
| 18. Polytope volume overflow and underflow | Fixed | The scaled measure and map construction address both specified cubes, with independent regressions. |
| 19. Radial inverse overflow | Fixed | Direct displacement-component multiplication avoids forming the overflowing radius. The supplied square is tested. |
| 20. Index-order summation exceeds the classification band | Open | The new dimension cap excludes the earlier examples by removing previously supported dimensions and their tests. The node's acceptance has not been narrowed. |
| 21. Hyperplane normalised-offset refusal | Open | The asserted regression is absent from both reviewed commits. |
| 22. Additive predicate band | Fixed | The new gaps distinguish addition from maximum. The segment checks include both parameters and both points. |
| 23. Backward-error checks | Open | The new residuals and analytic bounds improve coverage, but the allowed perturbations are obtained from the implementation under test. |
| 24. Unbounded-polytope claim | Fixed | The claim, precedence rule and revised z-axis test now agree. |

| New finding | Assessment |
|---|---|
| 25. Parallel-segment projection underflows on valid endpoints | Blocking |
| 26. Simplex inverse scaling overflows before a finite solution | Blocking |
| 27. Translated polytope scale can exceed the call scale dramatically | Blocking |
| 28. Vertex feasibility loses genuine vertices of an elongated parallelogram | Blocking |
| 29. QR pivot threshold rejects independent facet intersections | Blocking |
| 30. The new vertex-cap refusal has no regression | Blocking |
| 31. Numeric-contract claim misstates two regression fixtures | Blocking |

## Blocking findings

Header references are relative to `kernels/mesh/geometry/include/imce/kernels/mesh/`, test references to `kernels/mesh/geometry/`, and claim references to `research/claims/`.

I use `ε = 2^-40` and `η(D) = (D+1)² 2^-49`. All numerical counterexamples below have public input numbers within A2.

### 2. Repeating a facet can turn a positive rectangle into a flat one

`polytope.h:613–666,958–987`, `tests/polytope_test.cc:524–545`, `CLM-GEOMETRY-CONTRACT.yaml:25–27`.

Consider the rectangle

```text
-1 ≤ x ≤ 1
 0 ≤ y ≤ 1.25ε
```

Its area is `2.5ε`. Its width exceeds the predicate band `εS = ε`.

With each constraint supplied once, the vertex mean is `(0,0.625ε)`. The translated scale is one, so the rectangle survives the flatness check.

Now supply four identical copies of `-x ≤ 1`, leaving the other three constraints unchanged.

`NearPoint` enumerates constraint combinations before merging. Each left vertex is counted four times and each right vertex once. The mean x coordinate becomes `-0.6`.

After merging, the translated right offset is `1.6`. The width `1.25ε` is below the resulting band `1.6ε`, so `FlatOrEmpty` returns true and the area becomes zero.

The cell and its input scale are unchanged. The discrepancy exceeds the prescribed band and cannot be explained by perturbations of size `η(2)`.

The replacement far-rectangle test also removes both original redundant-bound variants at width one. It exercises them only at the much larger width `2^70`.

**Fix.** Remove duplicate and dominated constraints before computing the translation, and compute the mean from distinct vertices. Add the above rectangle with repeated bounds in multiple orders. Preserve the original redundant-bound fixtures under the applicable flatness convention.

### 14. Projection clipping can turn an exact shared endpoint into a segment

`segment_intersection.h:470–477,551–561,603–611`, `tests/segment_intersection_test.cc:189–211,530–569`, `CLM-GEOMETRY-SHAPES.yaml:37–38`.

At zero tolerance, take

```text
p0 = (0,0)
p1 = (1,1)
q0 = (1,1)
q1 = (2,2)
```

The segments are collinear and their intersection is exactly the point `(1,1)`.

The new distance search includes the end of the first segment. However, the projected starting parameter of the second segment is computed as

```text
c0 = (1/√2 + 1/√2) / √2
   = 0.9999999999999999
```

in binary64 arithmetic.

The distance interval extends slightly below one, so clipping returns `[0.9999999999999999,1]`. `Common` reports `kSegment` because the parameters differ.

This contradicts the exact shared-endpoint and touching-point behavior. The five new orders all use a horizontal or almost horizontal direction, which misses this rounding mechanism.

**Fix.** Assign the projection parameters of equal endpoints directly as zero or one before clipping. Preserve genuine positive collinear overlaps. Add rotated touching and overlapping controls with reversal and exchange, checking the kind and exact shared point.

### 17. Tight-vertex masks can double-count a facet

`polytope.h:755–777,879–887,898–933`, `tests/polytope_test.cc:322–353`, `CLM-GEOMETRY-SHAPES.yaml:14–16`.

Take the unit square with an additional constraint

```text
y + 2ε x ≤ 1 + ε/4.
```

The two upper normals differ by `2ε`, outside the parallel band. Their intersection is `(1/8,1)`. The exact area is

```text
1 − 49ε/64.
```

The upper-left vertex `(0,1)` is within `ε/4` of the slanted line, so its tight mask contains both upper constraints. The crossing also has both constraints tight. The upper-right vertex of the clipped polygon has only the slanted upper constraint tight.

Consequently, the horizontal upper face contains the points at `x = 0` and approximately `1/8`. The slanted upper face contains those same two points **and** the point at `x = 1`.

`FaceVolume` rejects identical vertex sets only. It accepts both these sets. Its one-dimensional base case takes the greatest distance between vertices, so the slanted face spans approximately the entire width while the horizontal face contributes another approximately `1/8`.

The five retained vertices have mean y coordinate approximately `0.6`. The duplicated pyramid contribution is approximately

```text
½ × 0.4 × ⅛ = 0.025.
```

Thus the computed area is approximately `1.025` for a polygon contained in the unit square. This exceeds even a generous perturbation bound by many orders of magnitude.

**Fix.** Construct a consistent boundary decomposition of the computed hull. In particular, prevent overlapping face subsets from contributing independently. Add this polygon and reflected and reordered variants with a shoelace reference.

### 20. The dimension cap removes existing coverage and narrows the node

`research/contexts/CTX-K-GEOMETRY.yaml:10–11,15–32`, `shapes.h:21–24,110–116,1187–1189,1349–1351`, `tests/shapes_test.cc:479–499`, previous `tests/shapes_test.cc:391–409`, `docs/OS.md:491–495`.

The node still asks for geometry in any dimension. Neither acceptance item introduces a maximum dimension.

The previous committed tests exercised a 344-dimensional ball and a 346-dimensional sphere, specifically checking that unrepresentable intermediate factorials did not spoil representable measures.

The replacement tests exercise dimension 16, where `8!` is readily representable, and assert that dimension 17 cannot be instantiated. These checks do not preserve the previous coverage.

The earlier high-dimensional classification counterexamples are likewise excluded solely by the new implementation restriction. Their numerical inputs remain within the acceptance domain.

**Fix.** Restore the previously supported dimensions and overflow regressions, and address predicate accumulation with a suitable summation method. If a dimension limit is an intended change in capability, obtain an explicit corresponding specification decision and reconcile the existing coverage with it. Changing the proposed claims alone does not establish that decision.

### 21. The hyperplane normalised-offset refusal remains untested

`segment_intersection.h:134–147`, `tests/segment_intersection_test.cc:63–80,161–166,478–481`, `tests/polytope_test.cc:159–171`, `CLM-GEOMETRY-SHAPES.yaml:40–42`.

I checked `Hyperplane.NormalisesDataAtTheDomainLimits` in both `8a55838fae8f` and `9758c822bc65`.

It uses `(a,a)` with offset `a` at both magnitude limits. The resulting offset is always `1/√2`. Its refusal examples supply subnormal raw inputs.

The other hyperplane refusals supply `1.6e308`, `2^501` or values from the outside-domain loop. These fail the raw-input check.

The `(0.5,0)` examples cited in the implementer's response occur in **the polytope test**, which exercises a different factory.

Removing the normalised-offset guard from `MakeHyperplane` still passes these checks.

**Fix.** Add the two missing hyperplane assertions. Normal `(0.5,0)` with raw offset `2^500` must return `kInvalidArgument`. Raw offset `2^499` must succeed with stored offset exactly `2^500`.

### 23. The backward-error test obtains its allowed error from the implementation

`tests/shapes_test.cc:411,897–940,960–962`, `shapes.h:125–128`, `CLM-GEOMETRY-CONTRACT.yaml:34–39`.

The test now derives useful independent geometric relationships. Its numerical perturbation budgets, however, come directly from `GeometryBackwardError`.

In particular, the interval check uses

```cpp
const double b1 = GeometryBackwardError(1) * 1.5;
```

The independent formula assertions elsewhere cover dimensions two and three only.

A mutant returning `2^-40` for `GeometryBackwardError(1)` and returning `3 + 2^-44` for this interval would pass both its existing forward check and the new backward-error check. The actual documented permissible length error remains approximately `2.132 × 10^-14`, smaller than `2^-44`.

This leaves the most direct example from the previous finding susceptible to a self-expanding tolerance.

**Fix.** Construct the reference perturbation budgets from the specification in the test, independently of `GeometryBackwardError`. Check the public helper against those independently constructed values, including dimension one. Retain the new geometric residuals.

### 25. The new parallel projection underflows on valid, nondegenerate segments

`segment_intersection.h:205–215,397–404,439–477`, `CLM-GEOMETRY-CONTRACT.yaml:21–25,32–34`.

Let

```text
m = 2^-500
d = 2^-538
p = q = [m, m+d]
```

in one dimension, with zero caller tolerance.

Both endpoints are valid, distinct binary64 inputs. Their difference is exactly `d`. The segment length is approximately four times the degeneracy threshold `ε(m+d)`.

The intersection must be the full segment.

In `DistanceToSecond`, the squared direction length is

```text
d² = 2^-1076.
```

It rounds to zero. The projection numerator also rounds to zero throughout the segment. The quotient is therefore `0/0`, and the `fmax`/`fmin` clamp selects zero.

The resulting distance is measured from the first end of the second segment throughout the search. The returned overlap ends near parameter `1/4` instead of one, losing roughly three quarters of the actual segment.

Only the intermediate difference is smaller than the input-domain limit. Both supplied endpoints are in the domain.

**Fix.** Scale the projection direction before forming its squared norm, carrying the scale into the parameter calculation as in the general segment branch. Add identical, reversed and touching segments at this scale with independent parameter and endpoint checks.

### 26. Simplex inverse scaling can overflow before forming representable coordinates

`shapes.h:492–505,542–553,955–965,1034–1046`, `CLM-GEOMETRY-CONTRACT.yaml:34–39`.

Let

```text
m = 2^-500
M = 2^500
d = 0.75 × 2^-524

v0 = (2m,   2m)
v1 = (2m+d, 2m+d)
v2 = (2m-d, 2m+d)
x  = (M,    2m)
```

All coordinates are representable and within A2. The triangle's least height is `d`, far above its degeneracy threshold.

Its Jacobian has columns `(d,d)` and `(-d,d)`. The exact inverse coordinates are

```text
ξ1 =  (M−2m)/(2d)
ξ2 = −(M−2m)/(2d).
```

Both magnitudes are approximately `(2/3) × 2^1024`, finite binary64 values.

The largest Jacobian entry is `d`, whose `frexp` exponent is `-524`. `Inverse` scales the first right-hand-side component by `2^524` before solving. Subtracting `2m` from `M` rounds to `M`, and the scaled component becomes `2^1024`, overflowing.

The Householder applications subsequently receive infinity. They cannot recover the finite reference coordinates.

**Fix.** Scale the right-hand side independently, solve at a safe magnitude, and combine the Jacobian and right-hand-side exponents on the final components. Add this triangle with finite, scaled analytic inverse checks.

### 27. The translated measure scale can exceed the call scale by orders of magnitude

`polytope.h:23–34,943–950,964–987,1175–1182`, `shapes.h:25–33`, `CLM-GEOMETRY-CONTRACT.yaml:15–17,25–27`.

Consider the three-dimensional prism

```text
x ≥ 0
2^-30 x + y ≤ 1
2^-30 x − y ≤ 1
−2^-15 ≤ z ≤ 2^-15
```

The largest stored offset is one to rounding. The input predicate band is approximately `2^-40`.

The triangular base has vertices `(0,1)`, `(0,-1)` and `(2^30,0)`. Its area is `2^30`, giving exact volume `2^16`.

The vertex mean has x coordinate `2^30/3`. The translated offset of the constraint `-x ≤ 0` is consequently `2^30/3`. The implementation uses this to set a band of at least

```text
ε S_z = 2^-10 / 3 ≈ 0.00032552.
```

The z width is `2^-14 ≈ 0.00006104`. It exceeds the input band by a factor of `2^26`, yet the translated band declares the prism flat.

The measure is zero. The radial map about `(1,0,0)`, well inside every facet by the prescribed input band, is also refused.

This directly disproves the documented assertion `S_z ≤ S`. The example has no redundant constraint.

**Fix.** Separate computational translation and rescaling from the specified predicate scale. Preserve the original input scale through the calculation and test the prism's volume and map independently.

### 28. The vertex feasibility check can discard the two distant vertices of a parallelogram

`polytope.h:581–598,636–645,755–777,876–878,974–999`.

In this order, supply the four half-spaces

```text
 x + y              ≤ 1
−x − y              ≤ 1
 x + (1+2^-20)y     ≤ 1
−x − (1+2^-20)y     ≤ 1
```

The linear transformation to the two bounded expressions has determinant `2^-20`, so the exact area is `4 × 2^20 = 2^22`.

The two distant vertices have coordinates near `(2097153,-2097152)` and its negative. Both slopes are well separated relative to the parallel threshold.

`NearPoint` allows error proportional to the sum of magnitudes of the terms in each equation. `Enumerate` instead checks the rounded dot-product residual against the translated offset band alone.

Tracing the committed binary64 operations with separate multiplication and subtraction gives a band of approximately `6.43 × 10^-13`. For the two distant signed combinations, the positive violations of their defining second-direction constraints are approximately `4.87 × 10^-10` and `7.61 × 10^-10`.

Both candidates are consequently discarded. Only the two nearby vertices remain, so `FaceVolume` returns zero.

The exact cell contains a substantial neighbourhood of the origin. Perturbing its normals and offsets by `η(2)` cannot make it flat. The rejection is caused by cancellation when verifying coordinates of order `2^21` against offsets of order one.

**Fix.** Account separately for the numerical error of the solve and the evaluation of each defining equation. Preserve incidence information for the selected constraints and use stable residual checks. Add the parallelogram with the determinant-based area reference and reordered controls.

### 29. A QR column pivot can be below the threshold although the facets are distinct

`polytope.h:348–365,569–598,755–777,989–999`, `CLM-GEOMETRY-CONTRACT.yaml:25–27`.

Put `a = 0.625ε` and use the four half-spaces defining

```text
|a x + y| ≤ 1
|a x − y| ≤ 1.
```

This is a full-dimensional diamond of area `2/a`. The normalisation rounds the norm of `(a,±1)` to one.

The distinct directions differ, after choosing the appropriate signs, by `2a = 1.25ε` in their first component. Accordingly, `Aligned` does not merge them. Their determinant magnitude is also `1.25ε`.

For every independent pair, however, the first column of the equation matrix has norm

```text
√2 a ≈ 0.884ε.
```

`LeastPivot` rejects every such solve. There are no enumerated vertices, and the algorithm cannot return the positive area.

Exchanging x and y changes the first pivot to approximately `√2`, demonstrating the coordinate dependence of this rank decision.

**Fix.** Use a rank criterion consistent with the documented directional predicate and independent of coordinate ordering. Add the diamond and its coordinate permutation, checking both the area and axial ray exits.

### 30. The new 1024-vertex refusal is untested

`polytope.h:715–725,770–774,994–998`, `tests/polytope_test.cc:111–125,547–552`, `CLM-GEOMETRY-SHAPES.yaml:16–18`.

The claim promises `kShape` for more than 1024 vertices and acknowledges that this is untested. The existing capacity checks exercise the 64-half-space limit only.

A mutant that silently drops all vertices beyond 1024, or returns zero instead of `kShape`, passes those checks.

An eleven-dimensional cube is unnecessary. For example, the polar of a four-dimensional cyclic polytope with 47 vertices has 47 defining half-spaces and

```text
47 × (47−3) / 2 = 1034
```

vertices. With 46 generating points the corresponding count is 989. The moment-curve construction can be translated by its interior vertex mean before taking the polar.

**Fix.** Exercise the public refusal and a below-limit control using independently known vertex counts. A focused capacity test of `Enumerate` can supplement the end-to-end checks.

### 31. The numeric-contract claim misstates two fixtures

`CLM-GEOMETRY-CONTRACT.yaml:12–15,40–42`, `tests/polytope_test.cc:722–758`.

The claim describes acceptance at the limits with a parenthetical example of the radial-map centre `(1.125 × 2^500,0)`. That centre is beyond the limit. The new test correctly requires its rejection and accepts `(2^500,0)`.

The claim also describes the far-point inverse test as a square of side `2^-523`. Its actual half-width is `0.875 × 2^-524`, so its side is `0.875 × 2^-523`. The factor is essential to the overflowing intermediate-radius example.

**Fix.** State the rejected and accepted centres explicitly and correct the square's side length. The committed test fixtures themselves should remain unchanged.

## Non-blocking observations

- `segment_intersection.h:551–557` still describes the former parallel rule based on the distance of `q0`. The implementation now uses distance minimisation and clipping.
- `shapes.h:21–24` and `tests/polytope_test.cc:950–956` use `2^-49 S` as a general summation bound. The sum of magnitudes of a unit-normal dot product can exceed `S`. The more conservative dimension-dependent estimate at `shapes.h:110–113` accounts for this distinction and remains comfortably inside the predicate band at dimension 16.
- `polytope.h:1152–1155` still describes a zero public measure as grounds for refusing a map. The new underflow regression correctly distinguishes this from geometric flatness. The documentation should also mention propagation of the new vertex-cap status.
- The six implementation and test files are confined to `kernels/mesh/geometry`. The other changes are the node's two claims, previous review evidence, report and run-log entry. I found no additional layer, dependency or engine-invariant conflict.
- The committed review-6 report has SHA-256 `7d0f8e39711961a507198bb9aac6a9e3205339f0b45b5c7c30f5252dedade253`, matching its evidence record. The record identifies the previous reviewed commit and subject.
- Both claims remain proposed. Fresh passing results and aggregate integration evidence are still required before gluing.

I verified the brief's subject against HEAD `9758c822bc65`, reviewed both incremental commits and their messages, and inspected the changed implementation, tests, claims and records. This was a static review with independent arithmetic checks. I did not build the project or run ctest.

VERDICT: return
