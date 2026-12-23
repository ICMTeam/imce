SUBJECT: 407927d4a85056b44953b1ce1acf6db4d79f6577483fc6ff8c0527fbdbeb3bc6

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Rotated small-angle crossing | Open | The reported midpoint crossings are fixed. Rounding the endpoint differences before evaluating the compensated determinants still produces an incorrect intersection at a shared endpoint. |
| 2. Redundant constraint making a rectangle flat | Fixed | The feasibility allowance now uses the terms of each individual constraint. The original rectangle and both redundant-bound variants have independent area checks. |
| 3. Aligned duplicate after replacement | Fixed | Connected-component merging establishes the pairwise alignment invariant. All six permutations of the three-normal chain are covered. |
| 4. Infinity at an exact sphere pole | Fixed | Zero is returned before the exponent checks. The ten-dimensional regression exercises the previously failing branch. |
| 5. Loss of subnormal normalisation scale | Open | The original equal-subnormal example is fixed. The new scaling order loses representable subnormal offsets and normal components on mixed-scale inputs. |
| 6. Out-of-range radial-map centre | Fixed | `InRange` is applied before the interior check. The diamond regression includes a valid in-range control. |
| 7. Underflowed radial gauge | Open | The large-interval regression is fixed. The scaled gauge can still overflow for a small positive facet distance, and scaling can erase a direction component that determines the boundary. |
| 8. Tightest-bound regression | Fixed | The new direct check requires exactly one retained constraint with offset exactly `1.0` in every permutation. |

| New finding | Assessment |
|---|---|
| 9. Mixed-scale segment crossing | Blocking. Scaling the displacement vector can erase the component determining the intersection parameter. |
| 10. Overflow of segment parameters | Blocking. Recovery of unrestricted line parameters can overflow despite the explicit intermediate-overflow guarantee. |

## Blocking findings

Header references are relative to `kernels/mesh/geometry/include/imce/kernels/mesh/`. Test references are relative to `kernels/mesh/geometry/`.

### 1. A shared endpoint can be returned as an interior crossing

**Previous finding 1.** `segment_intersection.h:421–432,457–460`, `tests/segment_intersection_test.cc:238–262`.

Let `d = 2^-30` and `a = d - 2^-53`. Use the segments

- `(0,0)–(1,1)`
- `(0,-a)–(1,1)`

at zero tolerance.

Their unique intersection is exactly `(1,1)`, with both parameters equal to `1`. The directions are well outside the parallel threshold.

In binary64, the second direction's vertical difference `1 + a` rounds to `1 + d`, by ties-to-even. The determinant calculation consequently uses `d` for the directional determinant and `a` for the numerator.

Both recovered parameters are

```text
a / d = 1 - 2^-23 = 0.9999998807907104
```

Both are interior. The evaluated points differ by approximately `1.11e-16`, within the rounding allowance, so the algorithm returns the point on the first segment with both coordinates approximately `0.9999998807907104`.

The coordinate error from the exact shared endpoint is approximately `1.19e-7`. Reversing both segments makes their common start immediately recoverable.

The FMA determinant compensates multiplication error, but cannot recover information already lost in the endpoint subtractions.

**Fix.** Handle exact shared endpoints explicitly in the nonparallel case and preserve subtraction residuals when constructing the determinants, or use an equivalent robust endpoint-based formulation. Add this example with reversal and exchange, checking both the parameter and coordinates against the exact endpoint.

### 2. Power-of-two normalisation can erase a representable offset or normal component

**Previous finding 5.** `shapes.h:125–129,145–159`, `polytope.h:181–184`, `segment_intersection.h:122–125`, `research/claims/CLM-GEOMETRY-SHAPES.yaml:17–18`.

Let `m = numeric_limits<double>::denorm_min()`.

Supply normal `(1,0)` and offset `m` to both factories. The normal already has unit length. The represented plane must be `x = m`, with normalised offset exactly `m`.

The new implementation obtains `e = 1`, scaled normal `(0.5,0)` and norm `0.5`. It evaluates

```text
ldexp(m, -1) / 0.5 = 0 / 0.5 = 0
```

The intermediate value `m/2` rounds to zero. The normalised offset should be representable exactly, but the stored plane is `x = 0`.

This also changes classification at zero tolerance. The origin lies strictly inside the intended half-space and on the stored boundary.

The same issue affects normal components. Normal `(1,m)` with offset zero becomes `(1,0)`, although the correctly rounded second component of the unit normal is `m`. At `(0,2^500)` this loses a signed distance of `2^-574`.

The new tests exercise `e < 0`. They do not exercise loss of data when `e > 0`.

**Fix.** Compute each quotient using separate mantissas and exponents, applying the final exponent adjustment after division. Avoid materialising underflowed scaled offsets or components when their final quotients are representable. Add exact subnormal assertions for both factories and a zero-tolerance classification check.

### 3. A small positive facet distance can overflow the scaled radial gauge

**Previous finding 7.** `polytope.h:716–723,739–743,776–784`, `research/claims/CLM-GEOMETRY-SHAPES.yaml:9–12,32–33`.

Take the one-dimensional polytope

```text
[-1, 2^-1050]
```

with centre zero.

The upper offset survives the new normalisation because `2^-1051` is representable. The interval has positive measure, its normals bound both directions, and its centre is strictly interior. The map factory accepts it.

For reference coordinate `y = 1`, the scaled direction is `0.5`. The positive gauge term is

```text
0.5 / 2^-1050 = 2^1049
```

which overflows binary64.

Consequently, `Map({1})` returns zero instead of the representable boundary point `2^-1050`. `Inverse({2^-1050})` returns infinity instead of `1`.

This contradicts both the radial-map contract and the new comment that the direction scaling prevents gauge overflow.

**Fix.** Represent the gauge or reciprocal ray length using a mantissa and exponent, comparing candidate ratios without materialising overflowing quotients. Combine that representation with the input coordinate before final rounding. Add exact forward and inverse boundary checks on this interval.

### 4. Direction scaling can erase the facet that determines the radial exit

**Previous finding 7.** `polytope.h:716–723,739–743,763–784`.

This is a distinct failure from overflowing a gauge quotient.

Let `m` be the smallest positive subnormal and use the rectangle

```text
-4 <= x <= 4
-1 <= y <= 2m
```

with centre `(0,0)`.

All four stored offsets survive normalisation. The rectangle has ordinary positive area, and the centre is strictly interior.

Consider the reference direction `(1,m)`. Its norm rounds to `1`. The ray reaches the upper boundary at `(2,2m)`, before reaching the right boundary. The correct rounded mapped point is therefore `(2,2m)`.

`Scaled()` divides both components by two, producing `(0.5,0)` because `m/2` rounds to zero. The upper facet contributes zero to the gauge, leaving the right facet to determine the factor `4`.

The returned point is `(4,4m)`, outside the rectangle. This is a factor-of-two error in an ordinary-sized coordinate.

The inverse fails independently at the exact boundary point `(2,2m)`. Scaling by `2^-2` erases its second component, producing the wrong reference radius.

**Fix.** Preserve direction components across the full supported exponent range when evaluating facet ratios. A common binary64 rescaling is insufficient. Add the rectangle regression with an independent ray-exit calculation, an explicit upper-bound incidence check, and the inverse boundary check.

### 5. A mixed-scale perpendicular crossing loses its midpoint parameter

**New finding 9.** `segment_intersection.h:300–317,421–430,457–460`, `research/claims/CLM-GEOMETRY-SHAPES.yaml:33–38`.

Use the segments

```text
p0 = (0, 0)
p1 = (2^-600, 0)
q0 = (2^-601, -2^500)
q1 = (2^-601,  2^500)
```

at zero tolerance.

They cross perpendicularly at `(2^-601,0)`, with both parameters exactly `0.5`. All endpoints satisfy the magnitude restriction.

The displacement `w = q0 - p0` has largest component `2^500`. Scaling it by `2^-501` produces

```text
(2^-1102, -0.5) -> (0, -0.5)
```

The first parameter's wedge numerator is consequently zero. The algorithm obtains `s = 0`, `t = 0.5`. Both parameters pass the interior check.

The distance between the resulting points is `2^-601`, within the global rounding allowance. The routine returns the first segment's start and parameter zero.

The nearest pair is unique and has zero distance. The returned parameter has an absolute error of `0.5`. The existing extreme-scale perpendicular tests scale both segments together and cannot expose this failure.

**Fix.** Preserve the displacement components required by each determinant, using exponent-aware determinant evaluation or an equivalent robust construction. Add this mixed-scale crossing with exact parameter assertions under reversal and exchange.

### 6. Unrestricted line parameters can overflow before clamping

**New finding 10.** `segment_intersection.h:13–20,426–439`.

The public header states that the endpoint magnitude restriction prevents intermediate overflow.

Take the perpendicular, disjoint segments

```text
p0 = (0, 0)
p1 = (2^-600, 0)
q0 = (2^500, -1)
q1 = (2^500,  1)
```

Their infinite lines intersect at first parameter `2^1100` and second parameter `0.5`.

The scaled wedge computation recovers the first parameter with `std::ldexp` at line 427. The result overflows to infinity. The edge projection at line 438 can likewise materialise an overflowing parameter before clamping it.

The fallback can still recover the correct `kNone` result in the ordinary non-trapping environment. The explicit intermediate-overflow guarantee is nevertheless false, and this calculation introduces an overflow on permitted finite data.

**Fix.** Compare scaled numerators and denominators against the parameter bounds before reconstructing unrestricted parameters. Saturate out-of-range projections without materialising the overflowing quotient. Check the disjoint example and its reversed forms, including the floating-point overflow flag if retaining the stated guarantee.

## Non-blocking observations

- `polytope.h:636–653` still describes the polar measure as evaluated about the origin. `NormalsBound` calls `TranslatedVolume`, including vertex enumeration and translation.
- `polytope.h:500–505` handles one-dimensional restrictions directly through `IntervalLength`. The claim's description of connected-component merging and uncertainty-based flatness at every level would be clearer with the interval base case stated separately.
- The approximate-parallel grouping convention is now documented. The previous allowance comment and measure-scale wording have been corrected.
- The independently computed ray exits remain useful. Supplementary classification assertions would help detect mapped points outside their polytopes.
- The previous review's evidence record binds commit `45375db3aa03` and its stated subject. Its recorded report SHA-256 matches the committed file.
- The incremental changes are confined to `kernels/mesh/geometry` and the node's research records. I found no weakened existing assertion, new dependency, layer violation or engine-invariant conflict.
- The brief still requires fresh passing test evidence and aggregate integration evidence naming `kernels` and `kernels/mesh` before gluing. The reported local mutation and toolchain runs are not independently established by the committed evidence.

I verified the requested subject against HEAD `49ce04876234`, reviewed both commit messages and the incremental diff from `45375db`, and checked the changed tests and records against A1 and the proposed claim. This was a static review with independent arithmetic checks. I did not build the project or run ctest.

VERDICT: return
