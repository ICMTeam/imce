SUBJECT: 6c807dfcc870b2a4d44e882186ab771879372810ae04a24a86fe7be8e97663cb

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
| 8. Tightest-bound regression | Fixed | Selection and feasibility retain the same offset difference. All eight diamond orderings retain expected area 2. |
| 9. Mixed-scale segment crossing | Withdrawn | The former example exceeds A2. |
| 10. Overflow of segment parameters | Withdrawn | Outside the numeric domain. |
| 11. Radial gauge cancellation | Withdrawn | Outside the dimensional or shape scope. |
| 12. Subnormal perpendicular crossing | Withdrawn | Outside the numeric domain. |
| 13. Claimed origin-classification regression | Withdrawn | The former fixture and claim remain absent. |
| 14. Nearly parallel segments lose an exact shared endpoint | Fixed | The applicable collinear regression remains covered. |
| 15. Simplex facet cancellation | Withdrawn | The inverse-row algorithm remains absent. |
| 16. LU growth | Withdrawn | The former dimensions and factorisation remain absent. |
| 17. Nearly coincident facets produce inconsistent area | Withdrawn | The former algorithm is gone and the cited polygon remains ill-shaped. |
| 18. Polytope volume overflow and underflow | Withdrawn | The former inputs exceed A2. Magnitude-limit controls remain. |
| 19. Radial inverse overflow | Withdrawn | The cited inputs exceed A2. |
| 20. Index-order summation and dimension cap | Fixed | The dimensional restriction remains consistent with A2. |
| 21. Hyperplane normalised-offset refusal | Fixed | The distinguishing refusal and accepted limit remain covered. |
| 22. Additive predicate band | Fixed | The four shape families retain distinguishing cases. |
| 23. Backward-error checks | Withdrawn | A2 explicitly excludes this guarantee. |
| 24. Unbounded-polytope claim | Fixed | The unrestricted recursive subproblem and slab and half-space regressions remain covered. |
| 25. Parallel-segment projection underflow | Withdrawn | The earlier inputs exceed A2. |
| 26. Simplex inverse scaling overflow | Withdrawn | The former inputs exceed A2 and the old scaling path remains absent. |
| 27. Translated polytope scale | Withdrawn | The former flatness rule is absent and the cited prism remains ill-shaped. |
| 28. Elongated parallelogram loses vertices | Fixed | The former feasibility filter remains absent. |
| 29. Independent facet intersections rejected | Fixed | The cited diamond remains ill-shaped. The subsequent shape-contract issue is resolved by finding 44. |
| 30. Untested vertex-cap refusal | Withdrawn | The vertex cap remains absent. Replacement capacity checks remain covered. |
| 31. Incorrect numeric-contract fixture descriptions | Withdrawn | The former fixtures and descriptions remain absent. |
| 32. Segment-plane endpoint snapping exceeds point tolerance | Fixed | Direction-based parallelism and the nonparallel contact regression remain in place. |
| 33. Projected collinear overlap loses a segment longer than the band | Fixed | The physical-length regression retains reversal and exchange. |
| 34. Signed zero changes the prescribed spherical azimuth | Fixed | Both poles and the circle cut remain covered. |
| 35. Forward-map accuracy is impossible with the documented call scale | Fixed | The extrapolation-aware scale and controls remain. |
| 36. Reference comparisons use enlarged or implementation-derived scales | Fixed | The barycentric comparison retains the independent inverse-coordinate scale. |
| 37. Unit-normal checks were removed | Fixed | Generated normal and offset comparisons remain in place. |
| 38. Radial-map reference cases are not scaled copies | Fixed | The committed triples and scaling checks are unchanged. |
| 39. Classification can return boundary strictly outside the band | Fixed | The inner comparison and band-edge regression remain. |
| 40. The per-function shape contract is incomplete | Fixed | The affected operations retain explicit measures, including simplex conversion. |
| 41. Exactly coplanar segment becomes a single crossing point | Fixed | The direction-based decision and exact endpoint checks in both orientations remain. |
| 42. Level-rounding guarantee exceeds its checks | Fixed | The independent `2^-30` checks remain. The threshold-triangle comment now correctly describes the query scales. |
| 43. Simplex conversion loses a nonzero normalised offset | Fixed | The vertex-scale contract and all 63 reference simplices plus the hand cases remain covered. |
| 44. The revised polytope shape formula does not imply its claimed minimum directional separation | Fixed | The header and claim cap the parallel margin at 1. The generator checks the entire product and includes both distinguishing controls. |

**New findings:** None.

## Verification of finding 44

`kernels/mesh/geometry/include/imce/kernels/mesh/polytope.h:40–58`, `research/claims/CLM-GEOMETRY-CONTRACT.yaml:23–30`, `kernels/mesh/geometry/tests/reference/make_reference.py:473–491,499–528,588–592`.

The revised definition gives

\[
q=\sigma\delta\gamma\min(1,d/S_P),
\qquad
\gamma=\min(1,\text{nonzero normalised parallel or opposite gaps}).
\]

Every factor is bounded above by 1. The asserted implication that \(q\geq\theta\) requires each of \(\sigma,\delta,\gamma\geq\theta\) follows directly. The header, claim and generator agree.

I independently checked both regression constructions.

- **Parallelogram.** For \(a=3\cdot2^{-18}\) and \(r=\sqrt{1+a^2}\), the capped product is \(a/r<0.75\theta\). The uncapped product is \(2a/(1+a^2)>\theta\). The new assertions distinguish the two definitions.
- **Interval with a redundant bound.** The scale is \(1025/1024\), the parallel margin is \(1/1025\), and the diameter factor is \(8/1025\). Both exceed \(\theta\), while their product \(8/1025^2\approx7.615\cdot10^{-6}\) falls below \(\theta=2^{-16}\). This distinguishes the full product from separate threshold comparisons.

The generator applies the full product before accepting each base polytope. The subsequent power-of-two scaling preserves all four dimensionless factors.

I independently recomputed the capped shape products from the committed facet data and listed diameters for all 57 polytope cases. The minimum was approximately `0.00175889766955819`, or `115.27` times the threshold. No committed case falls outside the revised contract.

The shape measure defines the accuracy domain of `PolytopeMeasure`. Its regression belongs in the independent reference generator because the C++ routine does not evaluate that measure.

## Acceptance, scope and records

- **A1.** The incremental change preserves the implementation and executable C++ checks for the shape families, maps, normals, classification and intersections.
- **A2.** The corrected product establishes the claimed directional and parallel-offset margins. Existing domain, accuracy and classification checks retain their previous assertions and tolerances.
- **Independent references.** `tests/reference_cases.h` has the same Git blob, `7cc1d2770fb1ef94a9bb5356c7a7ae5aa47425e0`, at both reviewed commits. No reference case was removed or altered.
- **Test strength.** The generator's selection condition is stronger. The change to `tests/shapes_test.cc:288–295` corrects a comment while retaining the stricter `kRho` assertion for the query `(2,0)`.
- **Ownership and architecture.** Both incremental commits are confined to `kernels/mesh/geometry` and the node's research records. No new dependency, layer violation or engine-invariant conflict was introduced.
- **Evidence integrity.** The previous report's SHA-256 is `4361211d3c2a3c01726b91bd5b33cedcc1ab37f45e3e54751956cf3325cee36c`, matching `EVD-GEOMETRY-REVIEW-10.yaml`. Its subject, reviewed commit, failing verdict and supported claims agree with the report and run log.

## Non-blocking observations

Both claims remain proposed in the reviewed brief. Fresh passing results and aggregate integration evidence covering `kernels` and `kernels/mesh` remain necessary before gluing. The pending evidence round does not invalidate this independent review.

I verified the rebuilt brief's subject against HEAD `5dceb6aefe75`, inspected both incremental commits and their messages, and reviewed the changed code, tests and records using static inspection and independent arithmetic. I did not build the project, run ctest or execute the reference generator.

VERDICT: accept
