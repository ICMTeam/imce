SUBJECT: 409868a4da2853a5c9d5ab67bc3127d70238ede341f434d962a267bb0243590f

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Rotated small-angle crossing | Withdrawn | The example remains below the angular threshold. |
| 2. Redundant constraint making a rectangle flat | Withdrawn | The former vertex-mean calculation remains absent. |
| 3. Aligned duplicate after replacement | Withdrawn | The former replacement algorithm remains absent. |
| 4. Infinity at an exact sphere pole | Withdrawn | The dimension exceeds A2. |
| 5. Loss of subnormal normalisation scale | Withdrawn | Outside the numeric domain. |
| 6. Out-of-range radial-map centre | Fixed | The distinguishing refusal and accepted control remain covered. |
| 7. Underflowed radial gauge | Withdrawn | The earlier examples exceed A2. |
| 8. Tightest-bound regression | Fixed | Selection and feasibility now use the same parallel offset difference. The eight diamond orderings have independent expected area 2. |
| 9. Mixed-scale segment crossing | Withdrawn | The former example exceeds A2. |
| 10. Overflow of segment parameters | Withdrawn | Outside the numeric domain. |
| 11. Radial gauge cancellation | Withdrawn | Outside the dimensional or shape scope. |
| 12. Subnormal perpendicular crossing | Withdrawn | Outside the numeric domain. |
| 13. Claimed origin-classification regression | Withdrawn | The former fixture and claim remain absent. |
| 14. Nearly parallel segments lose an exact shared endpoint | Fixed | The applicable collinear regression remains covered. |
| 15. Simplex facet cancellation | Withdrawn | The inverse-row algorithm remains absent. |
| 16. LU growth | Withdrawn | The former dimensions and factorisation remain absent. |
| 17. Nearly coincident facets produce inconsistent area | Withdrawn | The former algorithm is gone and the cited polygon remains ill-shaped. |
| 18. Polytope volume overflow and underflow | Withdrawn | The former inputs exceed A2. The magnitude-limit controls remain. |
| 19. Radial inverse overflow | Withdrawn | The cited inputs exceed A2. |
| 20. Index-order summation and dimension cap | Fixed | The dimensional restriction remains consistent with A2. |
| 21. Hyperplane normalised-offset refusal | Fixed | The distinguishing refusal and accepted limit remain covered. |
| 22. Additive predicate band | Fixed | The four shape families retain distinguishing cases. |
| 23. Backward-error checks | Withdrawn | A2 explicitly excludes this guarantee. |
| 24. Unbounded-polytope claim | Fixed | The unrestricted recursive subproblem and the slab and half-space regressions remain covered. |
| 25. Parallel-segment projection underflow | Withdrawn | The earlier inputs exceed A2. |
| 26. Simplex inverse scaling overflow | Withdrawn | The former inputs exceed A2 and the old scaling path is absent. |
| 27. Translated polytope scale | Withdrawn | The former flatness rule is absent and the cited prism remains ill-shaped. |
| 28. Elongated parallelogram loses vertices | Fixed | The former feasibility filter remains absent. |
| 29. Independent facet intersections rejected | Fixed | The cited diamond remains ill-shaped. The revised shape formula introduces a separate issue below. |
| 30. Untested vertex-cap refusal | Withdrawn | The vertex cap remains absent. Replacement capacity checks remain covered. |
| 31. Incorrect numeric-contract fixture descriptions | Withdrawn | The former fixtures and descriptions remain absent. |
| 32. Segment-plane endpoint snapping exceeds point tolerance | Fixed | Direction-based parallelism and the nonparallel contact branch resolve the rounded-zero example in both orientations. |
| 33. Projected collinear overlap loses a segment longer than the band | Fixed | The physical-length regression retains reversal and exchange. |
| 34. Signed zero changes the prescribed spherical azimuth | Fixed | Both poles and the circle cut remain covered. |
| 35. Forward-map accuracy is impossible with the documented call scale | Fixed | The extrapolation-aware scale and controls remain. |
| 36. Reference comparisons use enlarged or implementation-derived scales | Fixed | The barycentric comparison now uses the independent inverse coordinates. |
| 37. Unit-normal checks were removed | Fixed | Generated normal and offset comparisons remain in place. |
| 38. Radial-map reference cases are not scaled copies | Fixed | The committed triples retain their scaling relationships. |
| 39. Classification can return boundary strictly outside the band | Fixed | The inner comparison and band-edge regression remain. |
| 40. The per-function shape contract is incomplete | Fixed | The affected operations have explicit measures, including simplex conversion. |
| 41. Exactly coplanar segment becomes a single crossing point | Fixed | Parallelism is evaluated from the direction. The regression checks both endpoints exactly in both orientations. |
| 42. Level-rounding guarantee exceeds its checks | Fixed | The generated simplex, ball, sphere and polytope levels use the independent `2^-30` bound. The threshold triangle adds three analytical cases. |
| 43. Simplex conversion loses a nonzero normalised offset | Fixed | The revised vertex-scale contract covers cancellation. All 63 reference simplices and the two hand cases check the revised bound. |

| New finding | Assessment |
|---|---|
| 44. The revised polytope shape formula does not imply its claimed minimum directional separation | Blocking |

## Blocking finding

### 44. An opposite-facet gap greater than one can conceal a subthreshold facet sine

`kernels/mesh/geometry/include/imce/kernels/mesh/polytope.h:40–53`, `research/claims/CLM-GEOMETRY-CONTRACT.yaml:23–26`, `kernels/mesh/geometry/tests/reference/make_reference.py:473–486,558–562`.

The header defines the shape measure as

\[
q=\sigma\delta\gamma\min(1,d/S_P)
\]

and states that \(q\geq\theta\) requires each of \(\sigma,\delta,\gamma\) to be at least \(\theta=2^{-16}\). The A2 claim repeats that implication.

The newly defined \(\gamma\) can exceed 1. Opposite facets with positive offsets have a gap given by their **sum** divided by \(S_P\), which can reach 2.

Consider the bounded two-dimensional parallelogram

\[
|x|\leq1,\qquad |x+ay|\leq1,\qquad a=3\cdot2^{-18}.
\]

Its four input normals are \((1,0),(-1,0),(1,a),(-1,-a)\), each with offset 1. All inputs are in the numeric domain. No intermediate overflow or underflow is involved.

Writing \(r=\sqrt{1+a^2}\), its exact shape factors under the header's definitions are

| Factor | Value |
|---|---|
| \(S_P\) | \(1\) |
| \(\sigma\) | \(a/r\) |
| \(\delta\) | \(1\) |
| \(\gamma\) | \(\min(2,2/r)=2/r\) |
| \(\min(1,d/S_P)\) | \(1\) |

The diameter factor is 1 because the parallelogram contains \((0,1/a)\) and \((0,-1/a)\).

Consequently,

\[
\sigma=\frac{a}{r}<0.75\theta<\theta,
\]

while

\[
q=\frac{2a}{1+a^2}\approx1.5\theta>\theta.
\]

This is a well-shaped input by the documented formula with a nonzero facet sine below the minimum explicitly asserted in the claim. The shortfall exceeds \(2^{-18}\), well beyond the documented \(2^{-24}\) tolerance.

The generator already partially reflects the intended restriction. `parallel_gap` initialises `gap` to 1 and takes successive minima, implicitly capping the factor. However, the generator subsequently checks the old shape product and the gap separately. Those two inequalities do not establish the newly documented product inequality either.

**Fix.** Define the parallel margin explicitly as the minimum of 1 and all nonzero normalised parallel or opposite gaps in both the header and claim. Use that capped value in the complete generator condition

```python
gamma = parallel_gap(normals, offsets, sp)
if sigma * delta * gamma * min(Dec(1), diam / sp) < D(THETA):
    continue
```

Add a regression for the parallelogram above that distinguishes the capped and uncapped shape measures. A second useful control is a case where the angular factor and gap separately exceed the threshold but their product falls below it.

This finding concerns a false quantitative implication in the revised A2 claim. I did not establish an excessive area error for this parallelogram.

## Non-blocking observations

- I independently compared the committed reference tables against `c6c03e6`. All prior values are preserved across the seven families after removing the two newly added fields. The counts remain 54 orthotope, 63 simplex, 45 round-shape, 57 polytope, 57 radial-map, 72 segment-plane and 90 segment-pair cases.
- Independent arithmetic on the committed data gave a minimum capped polytope shape product of approximately `0.00175890`, a minimum simplex conversion shape measure of approximately `0.0000419604`, and a minimum nonzero segment-plane endpoint margin of approximately `0.00662437`. All exceed `2^-16`. Finding 44 can therefore be repaired without replacing the committed cases.
- I independently recomputed the new simplex facet offsets and polytope query levels. Their maximum discrepancies relative to the respective documented scales were approximately `1.24e-16` and `1.02e-16`.
- `tests/shapes_test.cc:288–302` describes the threshold triangle's scale as 1 throughout. The query `(2,0)` has scale 2. Its assertion uses the stricter `kRho` allowance, so the discrepancy does not weaken the test.
- The previous review report has SHA-256 `76d4b9aa0743f7b1851cae618070aa305739876ffe3cda9503cb2062d5f33cd0`, matching `EVD-GEOMETRY-REVIEW-9.yaml`. The record identifies the prior subject, commit and both claims.
- The broader two-commit-tree diff contains intervening mainline work. Comparing the resumed branch against its updated mainline base confirms that its own changes are confined to the geometry output and node records. I found no introduced layer, dependency or engine-invariant conflict and no weakened existing test.
- Both claims remain proposed. Fresh passing results and aggregate integration evidence covering `kernels` and `kernels/mesh` remain necessary before gluing.

I verified the rebuilt brief's subject against HEAD `d2ac4988fbfe`, inspected the incremental diff and commit messages, and reviewed the code, tests and records using static inspection and independent arithmetic. I did not build the project or run ctest.

VERDICT: return
