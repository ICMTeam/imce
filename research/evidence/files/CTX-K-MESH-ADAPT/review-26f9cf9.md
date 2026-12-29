SUBJECT: 1847a1e2cb5a0ab68ee9a5be6f5ff09d184b60f96fe35fd1ae0e3c1047642034

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State | Assessment |
|---|---|---|
| 1. Overlapping transfer spans | Fixed | Temporary storage and overlap regressions remain intact. |
| 2. Degenerate simplices after refinement | Fixed | Resolution screening and result validation remain intact. |
| 3. Conservation on unequal children | Fixed | Computed measure ratios remain in use, with distinguishing regressions added. |
| 4. Undocumented initial conformity requirement | Fixed | Both headers and claims retain the precondition. |
| 5. Overflow in the 3D conformity oracle | Fixed | The bounded orientation predicates remain intact. |
| 6. Indistinguishable sibling values | Fixed | Independent current-cell values and unequal-merge assertions remain intact. |
| 7. Circular constraint oracle | Fixed | The independent hanging-node oracle remains intact. |
| 8. Tree containment and marked splits | Fixed | Existing containment and expected-child checks remain intact. |
| 9. Bit-for-bit coordinates | Fixed | Independent bit-pattern comparisons remain intact. |
| 10. Vacuous 1D and 3D bisection checks | Fixed | Hand-derived subdivisions and depth checks remain intact. |
| 11. Incomplete refusal checks | Fixed | Existing comparisons remain intact, with additional coarsening refusals. |
| 12. Degenerate green triangle after coarsening | Fixed | Earlier resolution screening and compacted-result validation remain intact. |
| 13. Hanging vertex introduced by rounding | Fixed | The resolution condition and closed-cell predicate remain intact. |
| 14. Loosened tree constraint tolerance | Fixed | Both independent residual assertions retain `1e-15`. |
| 15. Restriction regressions cannot distinguish equal weights | Fixed | The new 1D exact-ratio and 2D conservation regressions distinguish equal weights. |
| 16. Missing level-20 non-dyadic corner check | Open | The final corner is now checked correctly. The revised claim also promises area conservation at every level, which remains unchecked at levels 0–19. |
| 17. Coordinates assigned to the wrong lattice points | Fixed | The test now checks all 64 distinct level-3 anchors and each corresponding corner offset. A separate reference-precision issue remains below. |
| 18. Incorrect \(M\) in the 1D resolution fixture | Fixed | The interval `[1-t,1]` has \(M=1\) and exact computed \(\rho=t\). |
| 19. Resolution-dependent bounds identified with fixed bounds | New, blocking | The asserted relationship fails even for an exactly representable interval at the resolution threshold. |
| 20. Rounded reference weakens the uniform tree coordinate check | New, blocking | The reference rounds the extent before evaluating the claimed coordinate expression. |

## Blocking findings

### 16. The non-dyadic tree area is checked only after the final refinement

`kernels/mesh/adapt/tests/tree_mesh_test.cc:1064–1096`  
`research/claims/CLM-MESH-ADAPT-TREE.yaml:45–48`

The revised claim explicitly covers levels 0 through 20, including the corner coordinates and the sum of leaf measures.

The loop checks the corner at levels 0 through 19. The added code checks it at level 20. However, the only evaluation of `area_of(corner)` occurs after the loop.

**Failing scenario.** An implementation produces an incorrect coordinate for a non-corner boundary vertex at level 10, changing the total area beyond the claimed tolerance. The following refinement reconstructs the coordinates correctly. Every corner assertion and the final area assertion pass.

**Fix.** Check the area inside the loop before each refinement and retain the final assertion. Alternatively, state explicitly that the area assertion applies only to the final mesh.

### 19. Bound 6 does not reduce to the stated fixed numbers at the resolution limit

`kernels/mesh/adapt/include/imce/kernels/mesh/adapt_transfer.h:77–104`  
`kernels/mesh/adapt/include/imce/kernels/mesh/bisection_mesh.h:81–85`  
`research/claims/CLM-MESH-ADAPT-BISECTION.yaml:47–49`

The claim says that the resolution-dependent expressions have the previously stated fixed numbers as their values at the resolution limit. That identification is false.

**Failing scenario.** Bisect the interval

\[
[1-2^{-32},1].
\]

Every relevant coordinate and measure is exactly representable. The parent satisfies the resolution condition with equality. The children have length \(2^{-33}\). Consequently,

\[
M=1,\qquad \rho_{\min}=2^{-33},\qquad l=1.
\]

Bound 6 gives the refinement tolerance

\[
(l+1)2^{-48}M/\rho_{\min}=2^{-14}.
\]

The fixed single-bisection subdivision bound is \(2^{-18}\). The previous refinement integral tolerance at this level was \(2^{-17}\). Neither equals \(2^{-14}\).

For the reverse coarsening, every interval has shape factor exactly one. The new coarsening expression is therefore

\[
2^{-46}+2^{-50}=17\cdot2^{-50},
\]

far below \(2^{-9}\).

There is a second problem with the global shape-factor qualification. The resolution check applies to cells being subdivided. An untouched initial cell can have a much larger shape factor than \(2^{37}\).

For example, include the disjoint triangle

\[
(0,0),\quad(1,0),\quad(0,2^{-40})
\]

alongside a well-resolved triangle elsewhere. Refine and restore the latter. The untouched triangle contributes \(\sigma\ge2^{40}\) to the maximum over both meshes. The expression \(2^{-46}\sigma+2^{-50}\) then exceeds \(2^{-9}\), despite the successful adaptation.

These examples do not invalidate the actual conservation guarantee on the restored family. They invalidate the asserted relationship between the global expressions and the fixed bounds.

**Fix.** Describe the fixed bounds as separate conservative estimates, specify which cells satisfy the resolution-derived shape restriction, and remove the equality assertion from the claim. If a global cap is desired, derive it separately using only the cells whose contributions change. Preserve the existing resolution-dependent test thresholds.

### 20. The uniform tree coordinate reference rounds the extent too early

`kernels/mesh/adapt/tests/tree_mesh_test.cc:1124–1129`  
`research/claims/CLM-MESH-ADAPT-TREE.yaml:48–50`

The revised test correctly identifies the expected lattice point. Its reference expression nevertheless evaluates `hi[a] - lo[a]` in double precision before converting the result to `long double`.

The claimed coordinate is \(lo+(hi-lo)k/8\), with an absolute tolerance of \(2^{-52}\). Rounding the extent first can make the check weaker than that tolerance against the exact expression on the supplied binary64 endpoints.

**Failing scenario.** On axis 1, use the existing endpoints `0.1` and `0.7`, with lattice index \(k=5\). Consider a returned coordinate equal to the binary64 value `0.4750000000000002`.

Measured in units of \(2^{-52}\), its distance is

| Reference | Distance |
|---|---:|
| Current test, extent rounded in double | 0.9375 |
| Exact expression on the supplied endpoints | 1.015625 |

The current check accepts that coordinate. The claimed tolerance rejects it. A consistent displacement of the interior lattice line also preserves the total area, so the aggregate assertion need not expose the error.

**Fix.** Promote both endpoints before subtraction.

```cpp
const long double lower = lo[a];
const long double upper = hi[a];
const long double want =
    lower + (upper - lower) *
                static_cast<long double>(ij[a] + ((k >> a) & 1)) / 8;
EXPECT_LE(std::fabs(static_cast<long double>(x[a]) - want), 0x1p-52L);
```

Apply the same promotion order to the rectangle-area reference at lines 1106–1107.

## Numerical assessment of bound 6

### Computed measures and restriction

The proposed coefficients have sufficient arithmetic margin for the cells involved in a successful merge.

With \(u=2^{-53}\), the determinant estimate gives a relative error bounded by \(49u\sigma_c\). Including the factorial division fits within

\[
64u\sigma_c+u=2^{-47}\sigma_c+2^{-53}.
\]

For a restriction contribution, the child and parent measure errors enter through a ratio. Including weight division, multiplication and summation, the proposed coefficient

\[
128u\sigma+8u
\]

has sufficient margin over the underlying \(98u\sigma\) first-order measure contribution, including the denominator correction under the subdivision resolution assumptions.

The coarsening integral estimate is supported. Finding 19 concerns the additional assertion about its relationship to the fixed bound.

### Refinement and total measure

The displacement argument has sufficient first-order margin. Put

\[
\delta=(l+1)2^{-52}M.
\]

The first-order relative measure variation from moving the corners of a simplex is bounded by

\[
(D+1)\delta/\rho_c.
\]

Counting both meshes and allowing another factor of two gives \(4(D+1)\delta/\rho_{\min}\), which reaches the proposed coefficient \(2^{-48}(l+1)M/\rho_{\min}\) in 3D.

The repository's depth and resolution limits leave sufficient margin for higher-order terms on the affected cells. The global ratio can be much larger because of unrelated cells, as described in finding 19.

The proof's wording about partitioning should be corrected. On coarsening, the old children partition the restored parent at recursive positions. For red-green replacement, the old and new subdivisions partition the same red region, although individual new cells need not partition each old green cell. Summing over the common region supports the total-measure comparison.

### Test tolerances

`kernels/mesh/adapt/tests/adapt_test_support.h:443–509`  
`kernels/mesh/adapt/tests/bisection_mesh_test.cc:769–839,842–939`  
`kernels/mesh/adapt/tests/red_green_mesh_test.cc:532–589`

The conservation helpers use independent determinant calculations, longest-edge calculations and extrema over both meshes. The dimensional factorial and power of \(L\) are correct in all three dimensions.

| Check | Assessment |
|---|---|
| Bisection refinement integral | Matches \((l+1)2^{-48}M/\rho_{\min}\) times the old absolute integral. |
| Bisection coarsening integral | Matches \((2^{-46}\sigma+2^{-50})\) times the old absolute integral. |
| Red-green total measure | Matches the refinement expression on both refinement and coarsening calls. |
| Linear-field reproduction | Retains the claimed level and completed-transfer count. |
| Unequal 1D restriction | Correct independently specified midpoint and once-rounded ratio. |
| Unequal 2D restriction | Correct old absolute-integral scale and distinguishing assertion. |

I independently evaluated the hexadecimal triangle coordinates as exact rationals. The first child's measure divided by the parent's is approximately `0.49999999999405237`. Its absolute departure from one half is approximately \(2^{-37.291}\). Equal weights would miss the conservation tolerance by approximately **326.7 times**, comfortably exceeding the required factor of eight.

The resolution extrema are computed in `long double`. The helpers subsequently convert them to `double` for the final tolerance calculation. This matches the expressions to ordinary floating-point rounding, although the implementer's description of the entire tolerance evaluation as long double is imprecise.

## Non-blocking observations

- The new coarsening-refusal fixtures exercise the previously identified shape-regular case in both implementations. They check the numerical status, diagnostic, unchanged mesh and sentinel transfer.
- The documentation now acknowledges conservative refusals between nearby components and the limitation of the 3D vertex-in-cell predicate.
- Bound 6 would be clearer if it distinguished the common-region argument for red-green total measure from the old-cell partition argument for bisection refinement.
- The earlier observations concerning moved-from meshes, the complete 13-cell green flag vector and explicit interface ownership remain applicable.

## Scope and evidence

I reviewed `46026d39c4e0..26f9cf94ce7e`, both commit messages, the generated brief, acceptance A1, the three revised claims, the changed headers and tests, and the review-4 evidence record.

The review-4 report's SHA-256 agrees with its evidence record. The changes remain within `kernels/mesh/adapt` and the node's research records. I found no new layer, dependency or engine-invariant violation.

All three claims remain proposed. The brief reports outstanding test and integration evidence. I did not build the project or run tests.

VERDICT: return
