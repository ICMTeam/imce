SUBJECT: 4e343fc3e05d910da3190bd3dd564a4fefc27d52f6adad38b9439be2d34bed99

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Rotated small-angle crossing | Fixed | The nonparallel shared-endpoint shortcut and its reversal and exchange regressions remain intact. |
| 2. Redundant constraint making a rectangle flat | Fixed | The correction and independent area regressions remain intact. |
| 3. Aligned duplicate after replacement | Fixed | Connected-component merging and permutation checks remain intact. |
| 4. Infinity at an exact sphere pole | Fixed | Zero-factor handling and the ten-dimensional regression remain intact. |
| 5. Loss of subnormal normalisation scale | Withdrawn | A2 excludes the counterexample. Both factories now refuse subnormal inputs and have domain-limit controls. |
| 6. Out-of-range radial-map centre | Open | The implementation validates the centre, but the replacement upper-limit regression no longer isolates that validation. |
| 7. Underflowed radial gauge | Fixed | The previous subnormal examples are outside A2. The cancellation example involving a boundary centre is now refused. Independent diagonal controls cover the revised domain. A separate in-domain overflow appears below. |
| 8. Tightest-bound regression | Fixed | The direct exact-offset assertion remains intact. |
| 9. Mixed-scale segment crossing | Fixed | The revised contract requires a degenerate-segment refusal, checked in three orders. The above-band control checks the midpoint and coordinates. |
| 10. Overflow of segment parameters | Withdrawn | The former example is outside A2 and its short segment also violates the new length condition. The unrestricted-parameter qualification remains documented. |
| 11. Radial gauge cancellation | Fixed | The original centre is within the new facet band and is explicitly refused, with an interior control. |
| 12. Subnormal perpendicular crossing | Withdrawn | Its inputs are outside A2. The segment functions now check the numeric domain. |
| 13. Claimed origin-classification regression | Fixed | The test now classifies the origin in the single half-space and checks the tilted normal separately. |

| New finding | Assessment |
|---|---|
| 14. Nearly parallel segments lose an exact shared endpoint | Blocking |
| 15. Simplex facet cancellation misclassifies an actual vertex | Blocking |
| 16. LU growth violates the simplex backward-error and degeneracy guarantees | Blocking |
| 17. Nearly coincident facets produce an inconsistent polygon area | Blocking |
| 18. Polytope volume overflow and underflow misidentify bounded cells | Blocking |
| 19. Radial inverse overflows before forming representable components | Blocking |
| 20. Index-order summation exceeds the classification band | Blocking |
| 21. Hyperplane normalised-offset refusal lacks an effective regression | Blocking |
| 22. Predicate tests do not establish the claimed additive band | Blocking |
| 23. Forward-value checks do not establish the claimed backward-error bound | Blocking |
| 24. Unbounded-polytope claim contradicts a committed test | Blocking |

## Blocking findings

Header references are relative to `kernels/mesh/geometry/include/imce/kernels/mesh/`. Test references are relative to `kernels/mesh/geometry/`. Claim references are relative to `research/claims/`.

I use `ε = 2^-40` and `η(D) = (D+1)² 2^-49`, as specified in `shapes.h:21–33`. All numerical counterexamples below use public input numbers within A2.

### 6. The replacement centre regression can pass without upper-limit validation

`tests/polytope_test.cc:576–596,820–846`, `polytope.h:842–855`, `CLM-GEOMETRY-CONTRACT.yaml:6–13`.

The old regression deliberately placed the out-of-range centre **inside** a large diamond. The replacement uses the diamond `|x|+|y| ≤ 2^500` and centre `(2^501,0)`, outside the diamond as well as outside the numeric domain.

The other new centre tests use a unit box. All their excessively large finite centres are outside that box too.

A mutant that accepts finite centre coordinates above the upper limit while retaining the geometric interior check passes these cases. The new lower-limit regression is effective, but the prior upper-limit check has been weakened.

**Fix.** Restore the distinguishing geometry using permitted factory inputs. Put `M = 2^500` and supply the four normals `(±0.5,±0.5)` with offset `0.625M`. This defines the original diamond `|x|+|y| ≤ 1.25M`, with normalised offsets below `M`. Require rejection of `(1.125M,0)` and acceptance of `(M,0)`.

### 14. Nearly parallel segments can lose an exact shared endpoint

`segment_intersection.h:396–415,502–512,554–563`, `CLM-GEOMETRY-CONTRACT.yaml:17–19`, `CLM-GEOMETRY-SHAPES.yaml:33–35`.

At zero caller tolerance, take

```text
p0 = (-1, 0)
p1 = ( 1, 0)
q0 = (-1, 1.5ε)
q1 = ( 1, 0)
```

Here `S = 1`. Both lengths exceed the degeneracy threshold. The sine of the angle is approximately `0.75ε`, so the parallel branch runs.

The segments share `(1,0)` exactly. Their minimum distance is zero.

The parallel branch checks the distance of `q0` from the first line, obtains `1.5ε`, and returns `kNone`. The shared-endpoint shortcut runs only after this branch.

Reversing the second segment makes its starting distance zero and returns the entire projected overlap. That overlap includes `(-1,0)`, whose distance from the second segment exceeds the allowed band.

Thus both the absence and the extent of the reported intersection can be wrong. The implementation's special rule about `q0` does not discharge A2's intersection requirement.

**Fix.** Determine the portion of the projected overlap satisfying the distance condition, including both ends and any interior minimum. Preserve exact shared endpoints without discarding genuine collinear overlaps. Add reversal and exchange checks for this example and an exactly parallel control.

### 15. An accepted tetrahedron classifies its own vertex as outside

`shapes.h:901–963,968–974`, `CLM-GEOMETRY-CONTRACT.yaml:14–16,22–27`.

Take `h = 3 × 2^-31` and the tetrahedron

```text
v0 = (0,  0,    0)
v1 = (1,  0,    0)
v2 = (1,  1,    0.75)
v3 = (1, -0.5, -0.375 + h)
```

Its least height is approximately `7.45 × 10^-10`, comfortably above the band `2^-40`. The factory accepts it.

Facet zero is exactly the plane `x = 1`. Its outward unit normal is `(1,0,0)`.

The implementation constructs its gradient by adding the already rounded rows of the inverse. For the third inverse column, the values added, before sign reversal, are

```text
-1073741824
  357913941.3333333
  715827882.6666666
```

Their index-order sum is `-2^-23` instead of zero. The outward normal before normalisation is consequently `(1,0,-2^-23)`.

The averaged offset is approximately `0.9999999850988317`. At `v3`, the resulting signed distance to facet zero is approximately

```text
5.96046446 × 10^-8.
```

The classification band is `9.09494702 × 10^-13`. `Classify(v3,0)` therefore returns `kOutside` for an actual vertex, by more than 65,000 bands.

This also disproves the facet-normal and level-function accuracy guarantee independently of the classification result.

**Fix.** Compute facet gradients through stable transposed solves or directly from each facet's edge space. In particular, avoid recovering the zeroth gradient by cancellation of large inverse rows. Check the residuals at incident vertices. Add this tetrahedron with independently known facet-zero normal, offset and vertex classifications.

### 16. Partial-pivot LU growth defeats both the inverse and degeneracy guarantees

`shapes.h:400–433,444–461,830–836,999–1007,1031–1038`, `CLM-GEOMETRY-CONTRACT.yaml:22–28`.

The new height check does not bound element growth during factorisation or substitution.

Consider dimension 55, `v0 = 0`, and the remaining vertices equal to the columns of the following matrix `J`:

- In columns 1 through 54, put ones on the diagonal, minus ones below it and zeros above it.
- Put ones throughout column 55.

All coordinates are `-1`, `0` or `1`. Partial pivoting retains each diagonal pivot because the comparison at line 410 is strict. The last column of `U` grows through `1,2,4,…,2^54`.

The simplex is well away from degeneracy. The rows of the exact inverse have absolute row sums of one, and even bounding the zeroth gradient by the sum of those norms gives a least height of at least `1/55`.

For the query `b = e1 + e55`, forward substitution loses the extra unit when the final sum reaches `2^53 + 1`. Back substitution returns

```text
ξ = (0.5, 0, …, 0, 0.5).
```

But `Jξ = e1`. The last-coordinate residual is exactly one.

The documented perturbation per input is `η(55) ≈ 5.57 × 10^-12`. The returned coordinates describe the midpoint of two vertices, so perturbing the vertices and the query within that bound can change this residual by at most twice the bound. It cannot explain a residual of one.

There is also a false-degeneracy example using the same growth mechanism. Form a 55-dimensional matrix whose first 53 columns follow the rule above, whose column 54 is all ones, and whose column 55 is all ones except for a final entry of two. The last two rows agree through column 54 and differ by one in column 55. After 53 elimination steps, the last two entries in column 55 are mathematically `2^53` and `2^53+1`. They round to the same value. The final pivot is zero.

The exact determinant is `2^53`, obtained by subtracting the penultimate row from the last. Solving this matrix reduces to the well-conditioned 54-dimensional matrix above and a final coordinate difference. Its heights are far above `2ε`.

**Fix.** Use a factorisation with controlled growth, or detect excessive growth and fall back to a stable factorisation such as Householder QR. Add independent residual and full-rank controls for both matrices. The assertion that only simplices near the band edge can be decided either way also needs support from the revised algorithm.

### 17. Two independently rounded restrictions create a spurious area error

`polytope.h:478–521,542–561,649–663`, `tests/polytope_test.cc:322–349`, `CLM-GEOMETRY-CONTRACT.yaml:26–31`.

Use the existing nearly coincident quadrilateral fixture in its stated order, with

```text
d = 5 × 2^-40
x ≥ 0
y ≥ 0
x + y ≤ 1
(1+d)x + (1-d)y ≤ 1
```

The difference of the corresponding unit-normal components is approximately `3.22 × 10^-12`, above the parallel threshold. The two facets must remain distinct.

The independent shoelace result is

```text
A = (1 + 1/(1+d))/4
  ≈ 0.49999999999886313.
```

Tracing the binary64 arithmetic with separate multiplication and subtraction gives the vertex mean approximately `(0.37499999999886313,0.375)`. Both translated slanted offsets round to `0.17677669529744078`.

Restricting each slanted facet onto the other then gives two different translated ordinates for their common vertex:

```text
0.12500647366513026
0.12500431585125850
```

The recursion consequently gives approximately `0.4999997302721292`, an area error of `2.70 × 10^-7`.

This is not explained by the ill-conditioning of the intersection point. The polygon remains in a unit-sized neighbourhood. Perturbing its defining normals and offsets by `η(2) ≈ 1.60 × 10^-14` moves each bounding line there by order `10^-14`. The resulting area change is bounded by the areas of four correspondingly thin strips, far below `10^-7`.

The two evaluations have effectively introduced a gap between adjacent facets. The existing test jumps from `d = 2^-20` to the merged regime and misses this case.

**Fix.** Use consistent shared intersections when restricting adjacent facets, or calculate the restrictions with a stable common determinant formulation. Add this above-band case in both orders, checking area against the independent shoelace formula with a tolerance justified by perturbations of the half-spaces.

### 18. Bounded cubes can be reported as unbounded or flat

`polytope.h:542–561,703–711,857–863`, `CLM-GEOMETRY-SHAPES.yaml:10–16`, `CLM-GEOMETRY-CONTRACT.yaml:26–28`.

Consider the three-dimensional cube `[0,2^341]^3`. Its exact volume is `2^1023`, a finite binary64 value. Every coordinate and offset is within the domain.

The six terms accumulated before the division by three are each approximately `2^1022`. Their sum is `3 × 2^1023`, beyond the binary64 range.

`Volume` therefore overflows, and `PolytopeMeasure` returns `kInvalidArgument` with the explanation that the polytope is unbounded. The centre of this cube also cannot obtain a radial map.

The opposite failure occurs for `[-2^-500,2^-500]^3`. This is a bounded, full-dimensional cube whose centre is much farther than `εS` from every facet. Its volume rounds to zero. `MakePolytopeMap` uses that rounded volume as a flatness test and refuses the map, even though its axis ray exits are exactly representable.

The first example has a representable measure. The second requires no representation of the volume to implement its coordinate map.

**Fix.** Carry a scaled volume through summation and division, including recursive results. Separate boundedness and geometric full dimensionality from the representability of the final measure. Add both cube examples, including exact axis mapping and inverse checks.

### 19. A radial inverse overflows despite finite exact output components

`polytope.h:712–730,774–790,810–817`, `CLM-GEOMETRY-CONTRACT.yaml:26–31`.

Let each of the four supplied half-spaces of a square have a signed axis normal of magnitude `2^25` and offset `1.75 × 2^-500`. These are valid inputs.

After normalisation, the square is `[-a,a]^2` with

```text
a = 0.875 × 2^-524.
```

Its area is positive and representable, its normals bound both directions, and its centre zero passes the relative distance check. This map can be constructed.

Call `Inverse` at the permitted point `(2^500,2^500)`. The documented inverse applies to a point, including points outside the polytope.

The square's exact reference coordinates are both

```text
2^500 / (a sqrt(2))
= (8 / (7 sqrt(2))) × 2^1024
≈ 0.808122 × 2^1024.
```

Each is finite and representable. The intermediate reference radius, however, is `(8/7) × 2^1024`, which overflows at line 786. Both returned components become infinite.

The revised relative centre threshold allows these small normalised offsets. The earlier absolute threshold excluded them.

**Fix.** Form the components with scaled products or multiply the original displacement components by the gauge directly, avoiding the overflowing intermediate radius. Add this case with independent finite relative-value checks.

### 20. Index-order accumulation can exceed the predicate band

`shapes.h:123–129,139–152`, `polytope.h:137–147,171–178`, `CLM-GEOMETRY-CONTRACT.yaml:14–17`.

Take dimension 4096 and a half-space whose unit normal has every component equal to `1/64`. Set its offset to `2^-39`.

Choose the query vector with the following consecutive blocks:

```text
1024 components equal to  1
2048 components equal to  2^-44
1024 components equal to -1
```

All inputs are in the domain, `S = 1`, and the normal is exactly unit length.

The exact dot product is

```text
16 + 2048 × 2^-50 - 16 = 2^-39.
```

The point is exactly on the facet.

The index-order dot product reaches 16, then loses each separate addition of `2^-50`, which is less than half an ulp there. Subtracting the final block leaves zero. The computed level is `-2^-39`, twice the classification band, so the point is reported as `kInside`.

There is a corresponding norm example for balls and spheres. In dimension 32769, take a zero centre, radius `1 + 25 × 2^-44`, and a query whose first component is one and whose other 32768 components are `5 × 2^-29`. Each squared small component is below half an ulp of one. The norm calculation returns one, although the exact norm is within approximately `10^-24` of the radius. The computed inside distance exceeds the band.

A2 specifies a single predicate band across dimensions. The dimension-dependent backward-error allowance for other results does not enlarge that band.

**Fix.** Use a summation method with an error bound appropriate to the predicate threshold, or an accurate fallback when accumulation uncertainty can affect classification. Add the exact cancellation and norm fixtures.

### 21. The hyperplane normalised-offset refusal is no longer exercised

`tests/segment_intersection_test.cc:95–106,161–166,478–481`, `segment_intersection.h:136–146`, `CLM-GEOMETRY-SHAPES.yaml:36–39`.

The test purporting to check a normalised offset beyond `2^500` supplies raw offsets `1.6e308` and `2^501`. Both are rejected by the new domain guard before normalisation.

The numeric-contract loop also uses invalid raw numbers for this argument. Removing the normalised-offset limit from `MakeHyperplane` would leave these assertions passing.

The analogous polytope tests correctly distinguish raw and normalised limits.

**Fix.** Add a hyperplane with normal `(0.5,0)` and offset `2^500`. Its normalised offset is `2^501`, and it must be refused. Use raw offset `2^499` as the accepted control and check that its normalised offset is exactly `2^500`.

### 22. The claimed additive predicate band is insufficiently tested

`tests/shapes_test.cc:764–785`, `tests/polytope_test.cc:849–860`, `tests/segment_intersection_test.cc:123–144,502–528`, `CLM-GEOMETRY-CONTRACT.yaml:14–19`.

The new caller-tolerance assertion uses a gap of `2^-19` and a caller tolerance of `2^-19`. The caller tolerance alone already covers the gap.

Replacing the documented addition with `max(tolerance, εS)` passes this check and the ordinary classification cases. The new polytope-box and disc band fixtures use zero caller tolerance exclusively. The segment-plane tests also fail to distinguish addition from taking the maximum.

Likewise, the new parallelism test says that the entire first segment is covered but checks only `kSegment`. An incorrect proper subinterval passes.

**Fix.** Use a gap strictly between the maximum and sum of the two allowances. For example, on a unit-scale horizontal facet take `τ = ε` and gap `1.5ε`, with an outside control at `2.5ε`. Exercise classification and both intersection APIs. Check both parameters and both points for the claimed full parallel overlap.

### 23. The tests described as consistent with the backward-error guarantee allow materially larger errors

`tests/shapes_test.cc:39–41,476–485,804–806`, `tests/polytope_test.cc:40–46,322–349`, `CLM-GEOMETRY-CONTRACT.yaml:26–31`.

The new contract test verifies the formula returned by `GeometryBackwardError` for two dimensions. It never uses an independent perturbation or residual calculation to check the advertised guarantee.

A simple example shows the difference. The one-dimensional ball test has radius `1.5` and expects length `3` with absolute tolerance `1e-13`. Here

```text
η(1) S = 4 × 2^-49 × 1.5 ≈ 1.066 × 10^-14.
```

The exact length is twice the radius and is independent of the centre. Any admissible perturbation can therefore change it by at most `2.132 × 10^-14`.

A result of `3 + 2^-44` differs by approximately `5.684 × 10^-14`. It passes the committed test and violates the claimed bound.

The nearly coincident polygon test is more consequential. Its `1e-9` tolerance permits errors orders of magnitude larger than the area change obtainable by perturbing its unit-scale half-spaces within the documented bound.

**Fix.** Add independent backward-error checks for representative operations, using analytic perturbation bounds for scalar measures and residuals for inverse maps and facet equations. Retain the independent forward-value tests. Revise the claim's description of what those tests establish wherever their tolerances are deliberately looser.

### 24. The unbounded-polytope claim contradicts an existing test

`CLM-GEOMETRY-SHAPES.yaml:14–16,31–32`, `polytope.h:695–711`, `tests/polytope_test.cc:386–391`.

The rewritten claim says unbounded polytopes are refused.

The committed test explicitly requires successful measure zero for

```text
x ≥ 0
y ≥ 0
x + y ≤ 0
```

in three dimensions. Its feasible set is the entire `z` axis. The test itself calls this set unbounded.

The implementation can return zero because the recursion finds zero cross-sectional measure and no isolated vertex triggers the polar check. This is a direct exception to the new unconditional refusal claim.

**Fix.** Specify the intended precedence between flatness and unboundedness and make the claim, public documentation, implementation and tests agree. If unbounded nonempty sets must always be refused, distinguish this line from an empty set before returning zero.

## Non-blocking observations

- The Doxygen escapes for `\tau` and `\theta` have been repaired.
- The one-dimensional `IntervalLength` base case still differs from the general description of uncertainty-based flatness. The rewritten A1 claim no longer promises that operation at every level.
- `shapes.h:32–33` and `CLM-GEOMETRY-CONTRACT.yaml:27` describe the absence of compensated arithmetic too broadly. `segment_intersection.h:310–325` explicitly uses a fused multiply-add to recover a product error. A2 permits this.
- The above-band mixed-scale control would be stronger with equal begin/end parameters and equal point fields checked explicitly.
- Review 5's committed report has SHA-256 `2f30a3a832c2c863de803edc19b11dd3098cf988036160aa617dc3f0c77b7b9a`, matching its evidence record. The record names the previous reviewed commit and subject.
- The full incremental range includes intervening main-branch work and the merge resuming the blocked branch. The geometry-specific implementation changes are confined to the declared output and its research records. I found no additional dependency, layer violation or engine-invariant conflict.
- Both claims remain proposed. Fresh passing results and the aggregate integration evidence remain necessary before gluing. The separately running test round is outside this review.

I verified the brief's subject against HEAD `8a55838fae8f`, read the incremental history and reviewed the implementation, tests, acceptance changes, claims and records. This was a static review with independent arithmetic checks. I did not build the project or run ctest.

VERDICT: return
