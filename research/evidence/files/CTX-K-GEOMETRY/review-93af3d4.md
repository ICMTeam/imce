SUBJECT: f9b72e1f16e4fe3619fe31c026abe70be732ed6fbc0b0959d8d88f2ae059e346

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Rotated small-angle crossing | Fixed | Exact shared endpoints now bypass the nonparallel parameter calculation. The regression checks reversal, exchange and both tolerances. The revised contract qualifies the accuracy of other crossings. |
| 2. Redundant constraint making a rectangle flat | Fixed | The previous correction and independent area regressions remain intact. |
| 3. Aligned duplicate after replacement | Fixed | Connected-component merging and its permutation tests remain intact. |
| 4. Infinity at an exact sphere pole | Fixed | The zero-factor handling and ten-dimensional regression remain intact. |
| 5. Loss of subnormal normalisation scale | Open | The reported unit-normal examples pass, but double rounding in the new division order still erases offsets and normal components that should round to the smallest positive subnormal. |
| 6. Out-of-range radial-map centre | Fixed | Range validation and its control case remain intact. |
| 7. Underflowed radial gauge | Open | Both previous failing inputs are now explicitly refused, and the threshold controls are appropriate. The replacement calculation introduces substantial errors for accepted subnormal reference coordinates. The new centre-distance condition can also be defeated by cancellation. |
| 8. Tightest-bound regression | Fixed | The direct exact-offset assertion remains intact. |
| 9. Mixed-scale segment crossing | Open | The original midpoint requirement is withdrawn under the narrower contract. The replacement regression does not establish that the returned point belongs to the first segment in all three orders. |
| 10. Overflow of segment parameters | Fixed | The revised contract permits infinite unrestricted parameters. The disjoint example is checked in three orders, and the fallback excludes infinities from the parameter box. |

| New finding | Assessment |
|---|---|
| 11. Radial gauge cancellation | Blocking. A valid boundary point can receive reference radius `0.25` instead of `1`. |
| 12. Subnormal perpendicular crossing | Blocking. A well-conditioned, exactly representable midpoint intersection can be reported as absent. |
| 13. Claimed origin-classification regression | Blocking. The polytope test checks a different point in a different intersection from the one stated in the claim. |

## Blocking findings

Header references below are relative to `kernels/mesh/geometry/include/imce/kernels/mesh/`. Test references are relative to `kernels/mesh/geometry/`. Let `m = std::numeric_limits<double>::denorm_min()`.

### 1. Double rounding still erases a subnormal quotient

**Previous finding 5.** `shapes.h:125–145,165–177`, `research/claims/CLM-GEOMETRY-SHAPES.yaml:17–20`.

Supply normal `(1.5, 0)` and offset `m` to either factory.

The normalisation exponent is `e = 1`, and the scaled norm is `N = 0.75`. The exact normalised offset is `2m/3`, whose nearest binary64 value is `m`.

The new branch computes

```text
round(m / 0.75) = m
round(m / 2)    = 0
```

Consequently the stored offset is zero. At zero tolerance the origin changes from strictly inside the intended half-space to on the boundary.

The same calculation applies to the second component of normal `(1.5, m)`.

The helper documents the possibility of a second rounding for subnormal results. The claim nevertheless says that subnormal offsets and components are kept. This example loses one entirely, with an observable classification change.

**Fix.** Split the numerator into a normal-range mantissa and exponent before division, then combine the exponents and round the final result. Add both examples to both factories, including an independent zero-tolerance classification check. Alternatively, explicitly narrow the preservation guarantee and define how inputs whose normalisation changes the represented half-space are handled.

### 2. The replacement radial map rounds the input norm too early

**Previous finding 7.** `polytope.h:716–729,737–750`, `shapes.h:94–107`, `research/claims/CLM-GEOMETRY-SHAPES.yaml:34–36,71–73,81–82`.

Consider the square `[-M, M]²` with `M = 2^500` and centre zero. Its area is `2^1002`, which is finite, and every facet distance exceeds the new minimum.

For reference coordinates `(m,m)`, the independent radial-map formula for a square gives

```text
x = y |y| M / max(|y₁|, |y₂|)
  = (sqrt(2) m M, sqrt(2) m M).
```

Both coordinates are ordinary representable normal-range values of approximately `sqrt(2) × 2^-574`.

`Normalise` obtains the diagonal unit direction correctly. However, `Norm(y)` at line 724 computes `m × sqrt(2)`, which rounds to `m` before division by the gauge.

The resulting coordinates are approximately `2^-574` each. The relative error is approximately **29.3%**.

The inverse has the corresponding problem. On the square `[-2^-500, 2^-500]²`, the accepted point `(m,m)` should map to reference coordinates approximately `2^-574 / sqrt(2)` each. The premature norm rounding again changes the result substantially.

The earlier homogeneous implementation avoided forming the unscaled input norm here. The replacement introduces this failure within the newly stated domain.

**Fix.** Retain the norm as a mantissa and exponent through the gauge division or multiplication and coordinate reconstruction. Add independent forward and inverse diagonal checks with relative tolerances on these two squares. An ordinary absolute tolerance would conceal the error.

### 3. The new minimum-distance check accepts a centre exactly on a facet

**Previous finding 7.** `polytope.h:115–120,759–766,815–835`, `shapes.h:77–84`, `research/claims/CLM-GEOMETRY-SHAPES.yaml:34–36,98–99`.

Take the four-dimensional box `[-1,1]^4` intersected with the half-space

```text
n = (0.5, 0.5, -0.5, 0.5)
c = 2^-60
n · x <= c
```

The normal has unit length exactly. The cell is bounded and full-dimensional.

Choose centre

```text
p = (0.5, 2^-59, 0.5, 0).
```

Its exact dot product is

```text
n · p = 0.25 + 2^-60 - 0.25 = 2^-60.
```

The centre is on the facet, so it must be refused.

The index-order binary64 dot product instead evaluates

```text
round(0.25 + 2^-60) = 0.25
0.25 - 0.25         = 0.
```

Both `Level` and the map constructor use that dot product. The computed facet distance is `2^-60`, comfortably above `2^-500`. All box distances are positive too.

The factory therefore accepts a boundary centre. The claimed strictly interior radial-map domain and minimum-distance condition both fail.

**Fix.** Use a sufficiently accurate or error-bounded evaluation of the facet residual. Refuse uncertain centres when the residual cannot establish the required positive separation. Add this cancellation example and a genuinely interior control.

### 4. The gauge can lose the facet determining the ray exit

**New finding 11.** `polytope.h:737–750,769–777`, `shapes.h:77–84`, `research/claims/CLM-GEOMETRY-SHAPES.yaml:34–36,81–82`.

Use the same clipped four-dimensional box as in finding 3, this time with centre zero. Every facet distance satisfies the new requirement.

Take the point

```text
x = (0.25, 2^-59, 0.25, 0).
```

It lies exactly on the added facet because

```text
n · x = 0.125 + 2^-60 - 0.125 = 2^-60.
```

Its other coordinates are strictly inside the box. Its inverse must have Euclidean norm `1`.

Normalising `x` produces equal first and third components of approximately `1/sqrt(2)`. The second component is too small to affect the first partial sum of the gauge dot product. The equal and opposite terms then cancel, leaving zero for the active facet.

The box determines the computed gauge instead. The returned reference radius is approximately

```text
|x| max_k |x_k / |x|| = 0.25.
```

This is a factor-of-four error at an ordinary-sized boundary point. The new lower bound on facet distances protects the quotient against overflow but does not protect its numerator against cancellation.

**Fix.** Evaluate gauge numerators with compensated or otherwise robust dot products, accounting for direction normalisation error where necessary. Test the inverse radius against the independent boundary value `1` and the corresponding forward ray exit against the analytically derived point.

### 5. The mixed-scale regression does not establish segment membership

**Previous finding 9.** `tests/segment_intersection_test.cc:393–417`, `research/claims/CLM-GEOMETRY-SHAPES.yaml:42–47,89–90`.

The revised definition requires a point of the first segment within the allowance of a point of the second.

For the first two orders, the test accepts a result with an in-range parameter and `begin_point = (1,0)`. Its horizontal distance from the second segment is less than `2^460`, but it is nowhere on the first segment, whose horizontal extent is only `2^-600`.

For the exchanged order, a result with `begin_point = (2^500,0)` passes the only coordinate assertion. That point is neither on the long vertical segment nor within the allowance of the short segment. There is also no exchanged-order parameter check.

These are concrete incorrect results that the regression accepts under its current assertions. The independent allowance is appropriate, but it does not establish membership.

**Fix.** Check the short segment's horizontal bounds and its coordinate relationship to the returned parameter in both orientations. For the exchanged order, check `x = 2^-601`, the parameter bounds, and the vertical coordinate against the parameter and allowance. Check the equal begin/end fields required for a point result.

### 6. A well-conditioned perpendicular intersection can disappear

**New finding 12.** `segment_intersection.h:157–164,438–443,468–471,524–527`, `research/claims/CLM-GEOMETRY-SHAPES.yaml:36–47`.

At zero tolerance, use

```text
p0 = (0, 0)
p1 = (2m, 0)
q0 = (m, -m)
q1 = (m,  m).
```

The segments are perpendicular, have equal positive lengths, and cross exactly at `(m,0)` with both parameters `0.5`. Every input and the correct result are representable.

The scaled determinant calculations recover both midpoint parameters. Evaluating the points then gives

```text
At(p0, p1, 0.5) = (m, 0)
At(q0, q1, 0.5) = (0, 0)
```

The second horizontal coordinate uses two separately rounded products `0.5 × m`, both zero under round-to-nearest-even.

Their computed distance is `m`. The rounding allowance `2^-40 × 2m` rounds to zero. `Skew` therefore returns `kNone`.

This is a well-conditioned crossing with an exactly representable answer. The qualification concerning ill-conditioned parameters and segments shorter than the allowance does not cover it.

**Fix.** Evaluate interpolated coordinates using scale-aware arithmetic that preserves representable midpoint results, including constant coordinates. Add the example with reversal and exchange. If this scale is outside the intended domain, define and test an explicit refusal instead.

### 7. The claimed origin-classification test checks a different point

**New finding 13.** `tests/polytope_test.cc:132–137`, `research/claims/CLM-GEOMETRY-SHAPES.yaml:68–70`.

The claim and test comment say the polytope factory checks that the origin is strictly inside `x <= m` at zero tolerance.

The test constructs the intersection

```text
x <= m
x + m y <= 0
```

and classifies `(0,-1)`.

The origin is on the second constraint's boundary. Classifying the origin in this actual fixture would correctly produce `kBoundary`, contradicting the described expected result.

The hyperplane test does check the signed distance at the origin. That does not establish the separate polytope-classification assertion claimed for both factories.

**Fix.** Construct the single-half-space polytope `x <= m` and classify `(0,0)` at zero tolerance. Use a separate fixture for the tilted normal's component check.

## Non-blocking observations

- `segment_intersection.h:28–29` contains literal tab characters where the Doxygen mathematics should contain `\tau` and `\theta`.
- `shapes.h:148–151` and `segment_intersection.h:306–308` still describe power-of-two vector scaling as exact. Individual small components can underflow during that scaling.
- The polar-set documentation now correctly names `TranslatedVolume`.
- The one-dimensional `IntervalLength` base case remains an exception to the claim's description of connected-component merging and uncertainty-based flatness at every level.
- I found no weakened existing assertion, additional dependency, layer violation or engine-invariant conflict in the incremental diff.
- Review 4's evidence record names commit `49ce04876234`, the quoted subject and the geometry output. The committed report's SHA-256 matches the record.
- Fresh passing test evidence and aggregate integration evidence naming `kernels` and `kernels/mesh` remain required before gluing. The reported local mutation and toolchain results are not independently established by the committed records.

I verified the brief's subject against HEAD `93af3d4bda00`, read both incremental commit messages, and reviewed the changed implementation, tests, claim and evidence against A1. The changes are confined to the declared geometry output and the node's research records. This was a static review with independent arithmetic checks. I did not build the project or run ctest.

VERDICT: return
