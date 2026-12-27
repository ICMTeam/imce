SUBJECT: 47a5c520990cc144a150a35b2715de5e748c8c76358d37ca38ac99c55f7c5b56

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Reversed small-angle crossing | Open | The axis-aligned regressions are fixed. Cancellation within the wedge components still loses a rotated crossing. |
| 2. Translated polytope measure | Open | The specified triangle is fixed. The vertex feasibility tolerance can admit distant, infeasible vertices and destroy a positive measure. |
| 3. Three parallel bounds | Open | Exactly parallel bounds are fixed. Replacing a retained normal can leave two retained constraints aligned, duplicating a facet contribution. |
| 4. Unbounded half-strip | Fixed | The repeated-bound half-strip is refused by both factories. The new boundedness check also has direct tests. |
| 5. Overflow during normalisation | Fixed | The original overflowing intermediate is avoided, and the original offset is outside the revised domain. A new small-scale normalisation defect appears below. |
| 6. Segment-plane distance overflow | Fixed | The revised domain excludes the counterexample, with explicit refusal tests. |
| 7. Simplex elimination overflow | Fixed | The original triangle is explicitly refused under the revised magnitude limit. |
| 8. Ball and sphere dimensional constants | Fixed | Both constants use scaled products, with independent logarithmic references in dimensions 344 and 346. |
| 9. Sphere area element | Open | The specified underflow case is fixed. An exact pole can still produce infinity in higher dimensions. |
| 10. No-exceptions template coverage | Fixed | `MakePolytope<Dim>` is directly instantiated and its result checked in both dimensions. |
| 11. Review provenance | Fixed | The run log explicitly corrects review 1. Review 2 binds the reviewed commit and subject, and its report hash matches. |

## Blocking findings

Header references are relative to `kernels/mesh/geometry/include/imce/kernels/mesh/`. Test references are relative to `kernels/mesh/geometry/`.

### 1. A rotated small-angle crossing still returns no intersection

**Previous finding 1.** `segment_intersection.h:287–297,379–387,411–415`, `tests/segment_intersection_test.cc:210–225`.

Let `d = 2^-30`. Use these segments at tolerance `1e-12`:

- `(0,0)–(1,1)`
- `(1,1+d)–(0,-d)`

They intersect exactly at `(0.5,0.5)`, with both parameters equal to `0.5`. Their squared sine is approximately `2^-60`, well above the parallel threshold.

Evaluating the committed expressions in double precision gives first and second unit-interval parameters approximately `0.4999999790983371` and `0.5000000629263779`. The resulting x coordinates differ by approximately `4.20e-8`, already exceeding the allowance of approximately `1.91e-12`.

Both parameters are interior, so the boundary candidates are never considered. `Skew` returns `kNone`.

The subtraction inside each wedge component still loses significant digits when both directions have large components on the same axes.

**Fix:** Evaluate the small determinants with compensated products and subtraction, or another robust construction preserving the relationship between the two parameters. Test this rotated example with segment reversal and exchange.

### 2. A redundant constraint can turn a positive rectangle into a flat set

**Previous finding 2.** `polytope.h:545–559,592–605,361–369`.

Take the following five constraints:

- `x >= 0`
- `x <= 1`
- `y >= 2^100`
- `y <= 2^101`
- `x <= 2^60`

The final constraint is redundant. The exact area is `2^100`. All offsets are in range and all normals are coordinate axes.

`NearPoint` accepts the intersections of `x = 2^60` with both horizontal boundaries. Their violation of `x <= 1` is less than the feasibility allowance `2^-40 sqrt(2) max |v_k|`, because of the unrelated large y coordinate.

Consequently, the mean x coordinate is approximately `2^60 / 3`. The two genuine x bounds acquire combined offset uncertainty of approximately `2 * 2^-48 * 2^60 / 3`, exceeding their separation of `1`.

`FlatOrEmpty` returns true. The computed area is zero.

This is a failure of the new translation algorithm on exact, orthogonal data. No nearly parallel facets are involved.

**Fix:** Base feasibility error on the actual terms of each constraint evaluation, accounting separately for solve error. Remove dominated parallel constraints before selecting vertices and validate the resulting translation against the surviving constraints. Add the rectangle with and without the redundant bound.

### 3. Replacing a merged constraint can introduce an aligned duplicate

**Previous finding 3.** `polytope.h:377–404,447–453,482–508`.

Let `a = 3 * 2^-42`. Start with `x >= 0` and `-0.5 <= y <= 0.5`. Supply these remaining bounds in order:

- `x + a y <= 1 + 2^-38`
- `x - a y <= 1`
- `x <= 1`

The first two normals differ by `2a > 2^-40`, so both are retained. The final normal is aligned with both. It replaces the first retained constraint because its translated offset is smaller. The loop then stops without reconsidering the second retained constraint.

The retained list therefore contains both `x <= 1` and `x - a y <= 1`, violating the documented pairwise alignment invariant. Their translated offsets agree for the symmetric vertex mean. Each drops the other during restriction, so both contribute a full right-hand facet.

The exact area is `1 - a/8`, essentially one. The duplicate contribution increases the computed area by approximately `1/6`.

The existing six permutations use identical normals and cannot expose this replacement defect.

**Fix:** Reconcile a replacement with every remaining representative, or construct consistent groups before selecting representatives. Ensure the final retained list satisfies its documented invariant. Test the three different normals in multiple orders.

### 4. An exact sphere pole can produce infinity

**Previous finding 9.** `shapes.h:174–190,1135–1144`, `tests/shapes_test.cc:621–630`.

Construct `MakeSphere<10>` with centre zero and radius `2^500`. Set all nine angles to zero.

The exact area element is zero because the sine factors include zero. After multiplying a zero, `ScaledProduct::mantissa` is zero. Subsequent radius multiplications nevertheless accumulate nine factors with `frexp` exponent `501`, making the stored exponent `4509`.

`Value()` checks `exponent > 4096` before inspecting the zero mantissa and returns infinity.

The new pole test uses only three radius factors of `2^300`, so it never reaches that branch.

**Fix:** Preserve zero as an absorbing state in `Multiply`, or return zero before the exponent checks in `Value`. Add an exact pole regression whose accumulated radius exponent exceeds 4096.

### 5. The revised normalisation order loses subnormal scale information

**New.** `shapes.h:135–159`, `polytope.h:173–185`, `segment_intersection.h:119–127`.

Let `m = numeric_limits<double>::denorm_min()`. Supply normal `(m,m)` and offset `m` to both factories.

This represents the plane `x+y=1`. Its unit normal is `(1/sqrt(2),1/sqrt(2))` and its normalised offset is `1/sqrt(2)`.

The new branch for `scale < 1` evaluates `scale * norm` first. The exact product `m sqrt(2)` rounds to `m`, and the computed offset becomes `1`. The normal is still correct, so the stored plane is now `x+y=sqrt(2)`.

The previous division order gave the correct offset for this input. The magnitude restriction supplies no positive lower bound excluding it.

**Fix:** Use exponent-scaled division, or choose the division order using both the offset and normal scale so neither intermediate loses the representable quotient. Test both factories against `1/sqrt(2)` and check incidence of `(1,0)`.

### 6. The radial-map factory accepts centres beyond the claimed limit

**New.** `polytope.h:763–782`, `research/claims/CLM-GEOMETRY-SHAPES.yaml:14–16,63–65`.

Let `M = 2^500`. Construct the diamond defined by all four sign combinations of

`±x ±y <= 1.25M`.

The normalised offsets are approximately `0.884M`, so the polytope is permitted. Its area is representable. The point `(1.125M,0)` lies strictly inside it.

`MakePolytopeMap` checks only `Finite(centre)` and strict interior membership before checking the measure and boundedness. It accepts this centre despite the claim that centres beyond `M` are refused.

The new centre refusal tests exercise balls and spheres, leaving this factory uncovered.

**Fix:** Apply `InRange(centre)` in `MakePolytopeMap`, document its refusal and add this bounded diamond as a regression. If map centres intentionally have a different domain, state that exception explicitly in the claim and public contract.

### 7. The radial coordinate map can divide by an underflowed gauge

**New.** `polytope.h:684–695,735–742`, `research/claims/CLM-GEOMETRY-SHAPES.yaml:9–12,57–58`.

Use the one-dimensional polytope `[-2^500,2^500]`, centre zero and reference coordinate `y = 2^-600`.

The correct mapped coordinate is `2^-100`. Both the input and result are representable, and the polytope satisfies the revised magnitude restriction.

The positive gauge term is `2^-600 / 2^500 = 2^-1100`, which rounds to zero. `Map` then divides the nonzero length by zero and returns infinity.

The new boundedness requirement establishes a geometric property of the normals but cannot ensure the computed gauge is nonzero for arbitrary reference radii.

**Fix:** Evaluate the gauge on a scaled direction, using its homogeneity to recover the mapped radius without materialising a vanishing gauge. Check the inverse in the same scaling regime and add a reference-coordinate round trip against the exact dyadic result.

### 8. The tightest-bound regression cannot distinguish the tightest bound from the loosest

**New.** `tests/polytope_test.cc:30–33,396–410`, `research/claims/CLM-GEOMETRY-SHAPES.yaml:23–24,53–54`.

`ThreeNearlyCoincidentBoundsKeepTheTightest` compares the area against `1` using `kVolume = 1e-12`. The difference between the tightest and loosest supplied bounds is only `6 * 2^-49`, approximately `1.07e-14`.

A mutation that keeps the first bound of each group, regardless of which offset is smaller, therefore passes all six orders of this regression. Removing `Merge` entirely exercises a different failure.

The test detects a missing facet, but its stated tightest-bound property is unchecked.

**Fix:** Directly assert the retained offset against `1.0` for all six permutations, using these exact dyadic data, or add a sufficiently discriminating independent measure assertion. Retain the public measure regression for the missing-facet failure.

## Non-blocking observations

- `tests/segment_intersection_test.cc:197–201` still describes the allowance as `2^-40 * 9`. The stored offset is `1.8`, making the actual scale `3`.
- `research/claims/CLM-GEOMETRY-SHAPES.yaml:49–50` still conflates an input side of `2^-500` with the resulting extreme-product measure. The new five-dimensional box has measure `2^500`.
- `polytope.h:609–626` describes the polar measure as evaluated about the origin. `NormalsBound` actually calls `TranslatedVolume`, including vertex enumeration and translation.
- The approximate-parallel rule is not transitive. The public description would benefit from specifying a deterministic grouping convention once finding 3 is addressed.
- The previous supplementary radial classification assertions remain absent. The independent ray-exit references are valuable and should be retained.
- The incremental changes stay within the geometry output and the node's research records. I found no new dependency, layer violation or engine-invariant conflict.
- The brief still requires passing test evidence and aggregate integration evidence covering `kernels` and `kernels/mesh` before gluing.

I verified the brief's subject against HEAD `45375db3aa03`, reviewed the incremental diff and both commit messages since `c53f50d`, and checked the review provenance correction. This was a static review with independent arithmetic checks. I did not build the project or run ctest.

VERDICT: return
