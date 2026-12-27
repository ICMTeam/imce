SUBJECT: 11c30f41cfc53b5577516626538b53faf356e02bf9618fcd6d67468e222b7049

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Zero-tolerance incidences | Fixed | Both original counterexamples have regressions and are covered by the documented rounding allowance. |
| 2. Segment parallel predicate and scaling | Open | The squared sine is improved, but cancellation in the closest-point numerator still loses genuine crossings. |
| 3. Parallel gaps | Fixed | Disjoint projections use the Euclidean distance between the nearest ends. Both directions are tested. |
| 4. Translated polytope measure | Open | The original triangle is covered, but the fixed projection budget can leave the recursion far from the cell. |
| 5. Repeated facets | Open | The original pair is fixed. Three nearly coincident constraints can still eliminate every contribution from a facet. |
| 6. Redundant constraints and boundedness | Open | The original strip and square are fixed. Positive computed measure remains insufficient to establish boundedness. |
| 7. Extreme normals and aborting conversion | Fixed | Scaled normalisation, facet validation and direct adoption address the original failures. A separate offset-scaling defect remains. |
| 8. Representable measures | Open | The supplied regressions are addressed, but intermediate overflow remains in the simplex factorisation and dimensional constants. |
| 9. Exact simplex vertex maps | Fixed | The barycentric evaluation returns stored vertices exactly, with equality assertions for all five fixture vertices. |
| 10. Independent expected values | Fixed | The sphere parametrisation and ray exits are independently calculated. Two previous consistency assertions were removed, discussed below. |
| 11. Refusal coverage | Fixed | The missing sphere assertions and genuine two-plane slab are present. |

## Blocking findings

File references are relative to `kernels/mesh/geometry/`. Header names refer to `include/imce/kernels/mesh/`.

### 1. Reversing the small-angle segment loses the crossing

**Previous finding 2.** `segment_intersection.h:347–365`, `tests/segment_intersection_test.cc:207–213`.

Reverse the second segment of the new regression. Use `(0,0)–(1,0)` and `(1,2^-30)–(0,-2^-30)` with tolerance `1e-12`.

The squared sine is correctly computed as `2^-58`. However, the unit-direction computation gives rounded values `b = -1`, `c = -1`, `f = 1`. Consequently, `b*f-c` is zero. The selected parameters give points separated by `2^-30`, exceeding the allowance, and the function returns `kNone`. The exact crossing remains `(0.5,0)`.

Compute the numerator using a cancellation-resistant perpendicular decomposition or the corresponding exterior-product formula. Add regressions reversing either segment and exchanging their order.

### 2. Cyclic projections can leave the entire translated area lost

**Previous finding 4.** `polytope.h:411–454,474–496,509–532,553–573`.

Use `C = 2^29` and these constraints, in order, for a right triangle:

- `-y <= 0`
- `-0.01x + y <= -0.01C`
- `x <= C + 1`

Its legs are `1` and `0.01`, and its area is `0.005`. Its smallest angle is approximately `0.01`, comfortably above the parallel threshold.

After 256 sweeps the projection point is approximately `(13568795.35,-5233021.17)`, still hundreds of millions of units from the triangle. Evaluating the committed arithmetic in ordinary double precision gives projected lengths approximately `1`, `1`, and `0.00999999977648`. The signed contributions produce an area of approximately `-0.05348`, which is clamped to zero.

Check convergence or the residual relative to local cell dimensions. Provide a reliable fallback for obtaining a nearby origin or evaluating the contributions with controlled cancellation. Add this translated triangle and its untranslated counterpart.

### 3. Three parallel bounds can remove an entire facet

**Previous finding 5.** `polytope.h:380–390,430–439,475–489`.

Let `d = 3 * 2^-49`. Start with `x >= 0`, `0 <= y <= 1`, then supply the following upper bounds in order:

- `x <= 1 + 2d`
- `x <= 1 + d`
- `x <= 1`

The feasible set is the unit square. The origin is feasible, and each upper bound has uncertainty approximately `2^-48`. Adjacent offsets differ by less than the sum of their uncertainties. The first and last differ by more.

`Restrict` therefore empties the first upper facet using the last bound. `Repeats` skips the middle bound because of the first and skips the last because of the middle. No upper-x facet contributes. The computed area is `0.5` instead of `1`.

Resolve parallel constraints before recursion, retaining a consistent representative among surviving bounds. A discarded or dominated constraint must never suppress a surviving facet. Test the three bounds in multiple orders.

### 4. An unbounded half-strip can still acquire a radial map

**Previous finding 6.** `polytope.h:474–496,569–573,610–614,655–662,691–698`.

Use the same `d` as finding 3. For each of the normals `(1,0)` and `(-1,0)`, supply offsets `1+2d`, `1+d`, `1` in that order. Add `-y <= 1`.

This describes the unbounded half-strip `-1 <= x <= 1`, `y >= -1`. Both vertical facets disappear through the repeated-facet defect. The bottom facet has length `2` and offset `1`, giving a finite positive computed area of `1`.

`MakePolytopeMap` consequently accepts `(0,0)`. The gauge of `(0,1)` is zero, and mapping that direction divides by zero.

Correct the facet selection and establish boundedness independently of a positive floating-point volume, for example by checking that the recession cone contains only zero. Add the half-strip regression for both public factories.

### 5. Normalisation can overflow before a representable division

**New.** `shapes.h:129–145`, `polytope.h:154–181`, `segment_intersection.h:103–123`.

Use normal `(0.75,0.75)` and offset `M = numeric_limits<double>::max()`. The norm is approximately `1.06066`, so the normalised offset is approximately `0.942809M`, which is representable.

The implementation evaluates `(M / 0.75) / sqrt(2)`. The first division overflows, and both factories refuse valid input. This contradicts the documented guarantee that normalisation avoids intermediate overflow.

Use exponent-scaled division or an ordering that preserves the representable quotient across both large and small scales. Add independent expected-offset assertions for both factories.

### 6. Segment-plane distances still overflow for a representable crossing

**New.** `segment_intersection.h:13–19,81–84,230–250`, `shapes.h:69–75`.

Take the plane `x+y = 1.6e308` and segment `(1.5e308,1.5e308)–(0.5e308,0.5e308)` at zero tolerance.

The segment differences and length are finite. The crossing is `(0.8e308,0.8e308)` at `s = 0.7`. The first normalised dot product overflows before the offset is subtracted. The parameter calculation consequently encounters infinity divided by infinity and the clamping operations select an endpoint.

Evaluate the signed distances and their ratio in a common scaled coordinate system. Add this finite-data regression with independent parameter and coordinate checks.

### 7. Scaling the determinant product does not protect Gaussian elimination

**Previous finding 8.** `shapes.h:299–305,757–773,843–870`.

Consider the triangle with vertices `(0,0)`, `(0.5,0.5)`, `(1e308,-1e308)`. Both edge lengths are finite. Its determinant is `-1e308`, its area is `5e307`, and its two edges are perpendicular.

The first elimination multiplier is `1`. The second pivot becomes `-1e308 - 1e308`, overflowing before `ScaledProduct` receives it. The resulting factorisation cannot supply the valid inverse gradients, and the simplex is refused.

Scale the Jacobian columns before elimination, retain their exponents in the determinant and account for the scaling in solves. Test both orientations of this triangle.

### 8. Ball and sphere dimensional constants still overflow

**Previous finding 8.** `shapes.h:346–374,412–419,897–901,1039–1044`, `research/claims/CLM-GEOMETRY-SHAPES.yaml:17–19`.

For `MakeBall<344>` with radius `1`, the exact volume is `pi^172 / 172!`, approximately `10^-226` and well inside double range. The denominator `172!` overflows during `GammaHalfPlusOne`, so the returned volume is zero. `MakeSphere<346>` at unit radius has the corresponding failure.

Accumulate the dimensional coefficient using scaled products or a stable recurrence alongside the radius factors. Add high-dimensional reference cases, or explicitly bound the supported dimension and corresponding claim.

### 9. The revised sphere area element loses representable values

**New.** `shapes.h:1120–1125`.

For a four-dimensional sphere of radius `2^300`, use angles `(2^-400,2^-400,0)`. The area element is approximately

\[
2^{900}\sin^2(2^{-400})\sin(2^{-400}) \approx 2^{-300}.
\]

The accumulated `sines` underflows to zero before `ScaledPower` applies the radius. The previous evaluation order retained this particular representable result.

Accumulate the radius and individual sine factors in the same scaled product, including repeated sine factors. Test this case and a pole where the expected area element is exactly zero.

### 10. The no-exceptions check no longer instantiates every public template

**New.** `tests/no_exceptions.cc:47–57`, `polytope.h:222–231,244–252,266–280`, `research/claims/CLM-GEOMETRY-SHAPES.yaml:65–66`.

The previous conversion and intersection implementations instantiated `MakePolytope` indirectly. They now use `PolytopeAccess::Adopt`. The no-exceptions translation unit contains no direct call to `MakePolytope`.

A dependent compilation error confined to the body of `MakePolytope<2>` or `MakePolytope<3>` can therefore escape this check despite the explicit claim of complete public-template coverage.

Directly instantiate `MakePolytope<Dim>` with a valid half-space array in `UsesEveryFunction`, and check its result.

### 11. The previous review record binds two different revisions

**New.** `research/evidence/EVD-GEOMETRY-REVIEW-1.yaml:6,12–17,20`, `research/evidence/files/CTX-K-GEOMETRY/review-0857eaa.md:1,38`.

The report and its subject identify `0857eaa`. The evidence commit is `67d6e6dc338c`, which already contains the robustness changes. I independently checked that the recorded geometry hash `b8118c5f…` and claim specification `508d51cb…` equal those of the revised implementation and claim at the current HEAD.

The record therefore attributes the old review's failure to code and a claim specification that the reviewer did not examine. The fact that the recording tool accepts the report subject separately does not establish that the other recorded fields describe the reviewed revision.

Preserve the immutable failed record. Record an explicit provenance correction through the repository's evidence process and ensure subsequent reviews are recorded against their reviewed content before further implementation changes. If the tooling cannot express that correction, record the discrepancy for the OS owner.

## Non-blocking observations

- `tests/polytope_test.cc:488–500` introduces stronger independent ray-exit references, but removes the previous `Level(boundary)` and `Classify(x)` assertions. Restore these as supplementary consistency checks. Their independent replacements establish the radial coordinates, while the removed assertions exercised additional classification behavior.
- `tests/segment_intersection_test.cc:193–198` describes the allowance as `2^-40 * 9`. The stored plane offset is `1.8`, making the actual scale `3`. The regression remains valid.
- `research/claims/CLM-GEOMETRY-SHAPES.yaml:45` describes measures at scales starting at `2^-600`. The new extreme-product fixture uses `2^-600` as an input side, with a resulting volume of `2^600`. Clarifying this distinction would make the coverage description more precise.
- The incremental diff stays within the declared geometry output and the node's research records. I found no new dependency, layer violation or engine-invariant conflict.
- The proposed claim still requires recorded passing tests and aggregate integration evidence covering `kernels` and `kernels/mesh` before gluing.

I verified the brief's subject and reviewed the committed incremental diff and commit messages through `c53f50d89402`. This was a static review with independent arithmetic checks. I did not build the project or run ctest.

VERDICT: return
