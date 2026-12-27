SUBJECT: 3151f2a20b9fb1a1c4955d07121ac7240e7d49d8897a87349a64b26a4de171b3

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Rotated small-angle crossing | Withdrawn | The example remains below the angular threshold. |
| 2. Redundant constraint making a rectangle flat | Withdrawn | The vertex-mean flatness calculation remains absent. |
| 3. Aligned duplicate after replacement | Withdrawn | The former replacement algorithm remains absent. |
| 4. Infinity at an exact sphere pole | Withdrawn | The ten-dimensional example remains outside A2. |
| 5. Loss of subnormal normalisation scale | Withdrawn | Outside the numeric domain. |
| 6. Out-of-range radial-map centre | Fixed | The new interval distinguishes an excessive centre coordinate from an exterior centre. |
| 7. Underflowed radial gauge | Withdrawn | The earlier examples remain outside A2. |
| 8. Tightest-bound regression | Open | The six permutations now pass by construction, but the new selection and feasibility comparisons can count redundant oblique facets twice. |
| 9. Mixed-scale segment crossing | Withdrawn | The former example remains outside A2. |
| 10. Overflow of segment parameters | Withdrawn | Outside the numeric domain. |
| 11. Radial gauge cancellation | Withdrawn | The former example remains outside the dimensional or shape scope. |
| 12. Subnormal perpendicular crossing | Withdrawn | Outside the numeric domain. |
| 13. Claimed origin-classification regression | Withdrawn | The earlier fixture and claim remain absent. |
| 14. Nearly parallel segments lose an exact shared endpoint | Fixed | The applicable collinear regression remains covered. |
| 15. Simplex facet cancellation | Withdrawn | The inverse-row algorithm remains absent. |
| 16. LU growth | Withdrawn | The former dimensions and factorisation remain absent. |
| 17. Nearly coincident facets produce inconsistent area | Withdrawn | The former algorithm is gone and the cited polygon remains ill-shaped. |
| 18. Polytope volume overflow and underflow | Withdrawn | The former examples exceed A2. The revised magnitude-limit checks remain. |
| 19. Radial inverse overflow | Withdrawn | The cited inputs exceed A2. |
| 20. Index-order summation and dimension cap | Fixed | The documented dimensional restriction remains consistent with A2. |
| 21. Hyperplane normalised-offset refusal | Fixed | The distinguishing refusal and accepted limit remain covered. |
| 22. Additive predicate band | Fixed | The four shape families now have distinguishing inside and outside cases. |
| 23. Backward-error checks | Withdrawn | A2 explicitly excludes this guarantee. |
| 24. Unbounded-polytope claim | Fixed | The unrestricted recursive subproblem is detected. The genuine slab and half-space exercise both measure and map construction. |
| 25. Parallel-segment projection underflow | Withdrawn | The earlier inputs exceed A2. |
| 26. Simplex inverse scaling overflow | Withdrawn | The former inputs exceed A2 and the old scaling path is absent. |
| 27. Translated polytope scale | Withdrawn | The former flatness rule is absent and the cited prism remains ill-shaped. |
| 28. Elongated parallelogram loses vertices | Fixed | The former feasibility filter remains absent. |
| 29. Independent facet intersections rejected | Fixed | The revised shape measure bounds the nonzero directional separations. The old diamond is explicitly ill-shaped and exercised as such. |
| 30. Untested vertex-cap refusal | Withdrawn | The vertex cap remains absent. The replacement capacity checks remain covered. |
| 31. Incorrect numeric-contract fixture descriptions | Withdrawn | The former fixtures and descriptions remain absent. |
| 32. Segment-plane endpoint snapping exceeds point tolerance | Open | The cited examples are fixed, but a rounded zero distance still makes a genuine crossing return the whole segment. |
| 33. Projected collinear overlap loses a segment longer than the band | Fixed | The new physical-length comparison covers the original example with reversal and exchange. |
| 34. Signed zero changes the prescribed spherical azimuth | Fixed | The signed-zero combinations are covered at both poles and on the circle cut. |
| 35. Forward-map accuracy is impossible with the documented call scale | Fixed | The extrapolation-aware scale resolves the representability counterexample. |
| 36. Reference comparisons use enlarged or implementation-derived scales | Open | The cited forward-map and plane scales are repaired. The barycentric comparison still permits more error than the claim. |
| 37. Unit-normal checks were removed | Fixed | Generated normals and offsets are compared directly, with additional oblique hand cases. |
| 38. Radial-map reference cases are not scaled copies | Fixed | All 57 committed cases form the promised triples. |
| 39. Classification can return boundary strictly outside the band | Fixed | The inner comparison fixes the cited example. The new rounding-bound claim has a separate coverage defect below. |
| 40. The per-function shape contract is incomplete | Fixed | The previously omitted operations now have explicit shape measures. A new accuracy issue with simplex conversion appears below. |

| New finding | Assessment |
|---|---|
| 41. A segment lying exactly in a hyperplane can become a single crossing point | Blocking |
| 42. The claimed level-rounding bound is substantially tighter than its checks | Blocking |
| 43. Simplex conversion can lose an entire nonzero normalised offset | Blocking |

## Blocking findings

Header references are relative to `kernels/mesh/geometry/include/imce/kernels/mesh/`, test references to `kernels/mesh/geometry/`, and claim references to `research/claims/`.

I use `τ = 2^-24`, `θ = 2^-16` and `ρ = 2^-30`. The numerical examples below use dimensions and inputs within A2.

### 8. Redundant oblique facets are counted twice at the coincidence threshold

`polytope.h:497–515,536–539,581–584,624–625,658–668`, `tests/polytope_test.cc:202–230`, `CLM-GEOMETRY-SHAPES.yaml:7–9`.

Consider the eight half-spaces obtained by taking each of the four normals

```text
(1,1), (1,-1), (-1,1), (-1,-1)
```

with both offsets

```text
1
1 + 2^-40
```

The exact polytope is the diamond `|x| + |y| ≤ 1`. Its area is 2, its diameter is 2, and its shape measure is 1.

The new algorithm uses two different calculations to decide whether the looser constraint contributes.

- Duplicate suppression uses the difference of the normalised offsets.
- Parallel feasibility uses the difference after multiplying one offset by the computed dot product of the two unit normals.

For these inputs, binary64 arithmetic gives

```text
c = 1 / sqrt(2)             = 0x1.6a09e667f3bccp-1
l = (1 + 2^-40) / sqrt(2)   = 0x1.6a09e667f526dp-1
B = 2^-40 l
z = 2 (1 / sqrt(2))²        = 0.9999999999999998
```

The two tests produce

```text
(l - c) / B       ≈ 1.0000658163
(l z - c) / B     ≈ 0.9998931828
```

Consequently the looser face survives duplicate suppression because `l-c > B`. It also survives the parallel feasibility check because `c-lz ≥ -B`.

Each loose face contributes essentially the full length of the corresponding tight face. The opposite copies preserve the symmetry of the vertex box, so recentering does not remove the discrepancy.

The returned area is approximately **4**, against exact area **2** and allowable error `4τ ≈ 2.38 × 10^-7`.

This also contradicts the A1 claim that each coincident group is counted once by its tightest member.

**Fix.** Use a consistent same-direction parallel comparison for both selection and feasibility. Once parallelism is established, a strictly looser constraint must be eliminated whenever a tighter one exists. In particular, avoid letting the rounded self-dot-product change that decision. Add the eight-constraint diamond with independently specified area 2, including reordered constraints.

### 32. A rounded zero signed distance can still discard a genuine crossing

`segment_intersection.h:20–32,47–50,261–298`, `tests/segment_intersection_test.cc:130–162`, `CLM-GEOMETRY-CONTRACT.yaml:49–52`.

Use the plane

```text
x + y = 1
```

and the segment

```text
p = (1, -2^-80)
q = (1 + 2^-11, -2^-11 + 2^-25)
```

The exact unnormalised signed distances are `-2^-80` and `2^-25`. The segment genuinely crosses the plane.

Its angular sine is approximately `2^-15`, above `θ`. The call scale is `1 + 2^-11`, so the band is approximately `5.96 × 10^-8`.

The exact intersection parameter is

```text
t = 2^-80 / (2^-80 + 2^-25)
  = 1 / (1 + 2^55).
```

The crossing is extremely close to `p`. Returning `p` would satisfy the point tolerance.

However, writing `u = 1/sqrt(2)`, the stored normal is `(u,u)` and the stored offset is `u`. The floating-point evaluation at `p` rounds `u - u 2^-80` to `u`. Thus `dp` is exactly zero.

The new `crossing` condition requires strictly opposite computed signs, so it fails. Both computed distances are within the band, which sends execution to `on_p && on_q`.

The result is `kSegment` with endpoints `p` and `q`. The second endpoint differs from the exact intersection in the first coordinate by approximately `2^-11`, **over 8,000 times the allowed error**.

The updated tests cover opposite computed signs, including two endpoints inside the band. They do not cover the loss of a sign through rounding.

**Fix.** Determine whether the segment is parallel using its direction. For a distinguishably nonparallel segment, resolve a zero or uncertain endpoint distance as a point-contact or crossing case before considering whole-segment coincidence. Add this example in both orientations, with a control having an exactly incident endpoint.

### 36. The barycentric test uses a larger scale than the claim

`tests/shapes_test.cc:117–125`, `tests/reference_cases.h:493–509`, `shapes.h:583–585,618–637`, `CLM-GEOMETRY-CONTRACT.yaml:37–39`.

The claim specifies the allowable error for reference and barycentric coordinates as

```text
τ max(1, |xi|∞).
```

The header defines `xi` as the inverse-map reference coordinates and distinguishes them from the barycentric vector `lambda`.

`CheckSimplex` computes the barycentric budget from all components of `c.barycentric`, including `lambda[0] = 1 - sum(xi)`.

For the committed one-dimensional case at `reference_cases.h:493–509`,

```text
xi       ≈ -6.4538934426
lambda   ≈ (7.4538934426, -6.4538934426)
```

The claimed allowance is approximately `6.45389τ`. The test permits approximately `7.45389τ`.

An implementation returning the correct inverse but introducing an error of `7τ` into the first barycentric component would pass this comparison and violate the claim.

The largest enlargement I found in the committed simplex table is approximately a factor of 1.696.

The expected values remain independent. The discrepancy is in the choice of error scale.

**Fix.** Use `max(1.0, MaxAbs(P<D>(c.inverse)))` for the barycentric comparison as well. If a separate barycentric scale is intended, define it explicitly and consistently in the header and claim, and retain a regression that distinguishes the two scales.

### 41. The new crossing branch can collapse an exactly coplanar segment

`segment_intersection.h:20–32,264–292`, `shapes.h:215–221`, `tests/segment_intersection_test.cc:101–116,130–162`.

Consider the plane

```text
x + 2y = 2
```

and define

```text
P(j) = (1/2 + j 2^-25, 3/4 - j 2^-26).
```

Take `p = P(5)` and `q = P(10)`.

Every point on this segment satisfies the plane equation exactly. The angular sine is zero, explicitly well-shaped. Its maximum-coordinate length is `5 × 2^-25`.

The stored plane has normal `(u,2u)` and offset `2u`, where `u = 1/sqrt(5)`. The scale is `2u ≈ 0.89442719`, giving

```text
β ≈ 5.3312 × 10^-8.
```

Evaluating the two products and additions in the documented index order with binary64 rounding gives

```text
dp =  2^-53
dq = -2^-53
```

The branch at lines 269–270 sees opposite signs and compares

```text
|dp - dq|       = 2^-52 ≈ 2.22045 × 10^-16
2^-30 |q - p|             ≈ 1.55158 × 10^-16.
```

It therefore reports a crossing at `t = 0.5`.

Neither endpoint is within `β/4` of that midpoint. The result is a single `kPoint`, whose first coordinate differs from each exact endpoint by `5 × 2^-26 ≈ 7.45 × 10^-8`, exceeding `β`.

The previous implementation's two-endpoint branch would have retained this coplanar segment.

The cause is using the difference between two independently rounded point-to-plane evaluations as a direction test. Their errors scale with the coordinates of the points, while the comparison threshold scales with the much smaller segment length.

**Fix.** Calculate the angular test directly from `Dot(plane.normal(), Sub(q,p))`. For this example the two direction-product terms cancel exactly. Preserve the whole-segment result for parallel, incident segments. Add the example and its reversal, checking both returned endpoints and the kind.

### 42. The new level-rounding guarantee is not tested at its claimed precision

`shapes.h:59–64,318–335`, `tests/shapes_test.cc:126–131,166–168,178–187,270–284`, `CLM-GEOMETRY-CONTRACT.yaml:42–45`.

The new classification argument depends on the explicit guarantee

```text
|computed level - exact level| ≤ ρ S
ρ = 2^-30.
```

The generated simplex and ball level comparisons permit `τ S = 2^-24 S`, which is **64 times larger**. The generated sphere cases check classification without directly checking the corresponding level.

The new hand regression establishes the desired classification for one orthotope cancellation example. It does not check the bound on which the stated justification depends.

For example, consider the unit triangle and the query `(0.25,0.25)`. The exact level is `-0.25` and `S = 1`. A level implementation with an additive error `2^-28` would:

- Exceed the claimed `2^-30` bound by a factor of four.
- Satisfy the existing `2^-24` level comparison.
- Preserve the inside classification.
- Be undetected by the orthotope rounding regression.

The same discrepancy is possible on generated cases selected to be more than twice the classification band from the boundary. Their classifications cannot distinguish these two precision requirements.

This is a coverage defect in a newly added quantitative claim. I did not establish that the current level calculation actually exceeds `ρ S`.

**Fix.** Independently specify `ρ` in the test support and check generated simplex, ball and sphere levels against `ρ S`. Add independent oblique polytope level comparisons and examples near the simplex shape threshold, where the claimed amplification allowance matters. Retain the band-edge classification regression.

### 43. `ToPolytope(Simplex)` can lose an entire nonzero normalised offset

`polytope.h:21–29,277–284`, `shapes.h:38–40,759–772`, `tests/polytope_test.cc:146–159`, `CLM-GEOMETRY-CONTRACT.yaml:18–20,33–35`.

The new documentation assigns `ToPolytope` shape measure 1 and specifies relative accuracy for stored normalised offsets.

Take the triangle

```text
v0 = (1, 1)
v1 = (-2^-80, 0)
v2 = (0, 1)
```

Write `e = 2^-80`. The triangle has determinant magnitude 1 and squared longest edge `(1+e)² + 1`. Its shape measure is approximately `1/2`. It is well-shaped even under the simplex criterion.

Facet 2 connects `v0` and `v1`. Its exact supporting line is

```text
x - (1+e)y = -e.
```

The exact normalised offset has magnitude

```text
e / sqrt(1 + (1+e)²) > 0.
```

The sign depends on the outward orientation and does not affect the error calculation.

In `MakeSimplex`, the first coordinate of `v1-v0` rounds from `-1-e` to `-1`. The computed unit normal therefore has exactly opposite components.

`ToPolytope` calculates the offset with the dot product against `v0 = (1,1)`. It obtains exactly zero.

The resulting relative offset error is **1**, exceeding the claimed `2^-24` by a factor of `2^24`.

The new direct offset comparisons exercise `MakePolytope` and `MakeHyperplane`. The simplex conversion hand case checks the tetrahedron's measure, which cannot establish the newly documented relative offset guarantee.

**Fix.** Give the conversion an achievable, explicit accuracy contract for offsets constructed from simplex vertices, accounting for cancellation relative to the vertex scale. Alternatively, calculate the offsets with sufficient robustness to satisfy the existing relative requirement. Add an independent facet-offset regression for the triangle above and a control with a genuinely zero offset.

## Non-blocking observations

- The committed reference tables contain the claimed 54 orthotope, 63 simplex, 45 round-shape, 57 polytope, 57 radial-map, 72 segment-plane and 90 segment-pair cases. I independently checked the radial-map scaling relationships and the generated polytope normalisation data.
- The generator's boundedness check is appropriate for the generated families, which have a known feasible region within the clipping box. Its helper's description would be too broad for arbitrary polyhedra wholly outside that box.
- The revised upper-end orthotope control at `tests/shapes_test.cc:280–283` uses a query whose magnitude exceeds 1. Its actual scale is the query magnitude. The asserted outside result follows from the inner comparison, although the exact distance is within the outer band. The lower-end example remains a valid distinguishing regression.
- `shapes.h:71–72` says every constructed simplex is well-shaped, while the implementation intentionally accepts the narrow interval between `(1-τ)θ` and `θ`. The requested numerical blocking criterion excludes counterexamples below `θ`.
- The new mixed-invalid-segment check correctly establishes domain-error precedence for the previously reported case.
- The recorded review-8 report has SHA-256 `7c944afb69a1bf3c830f9558fe6008ddaa0bd0462a1b3b52828658ddc9ed54c7`, matching `research/evidence/EVD-GEOMETRY-REVIEW-8.yaml`. The record identifies the previous subject, commit and both claims.
- The incremental changes are confined to the declared geometry output and the node's research records. I found no additional layer, dependency or engine-invariant conflict.
- Both claims remain proposed. Fresh passing results and the aggregate integration evidence covering `kernels` and `kernels/mesh` remain necessary before gluing.

I verified the rebuilt brief's subject against HEAD `c6c03e6345f2`, inspected the incremental diff and both commit messages, and checked the committed fixtures and records. This was a static review with independent arithmetic. I did not build the project or run ctest.

VERDICT: return
