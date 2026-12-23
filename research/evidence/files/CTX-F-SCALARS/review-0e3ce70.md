SUBJECT: d9cc823a5cfa8d63597736674390d310c82200c36121160996c8961b140e2126

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Blocking findings

1. **Signed overflow when slicing an empty view.** `foundation/array/scalars/include/imce/foundation/array/scalars/view_operations.h:131-134`. An accepted layout with extents `{0,3}` and strides `{0,INT64_MAX}` permits `Slice(view, 1, 2)`. Computing `2 * INT64_MAX` invokes undefined behavior before `Over` handles the empty result. Return the empty view with start offset zero before multiplying. Add a regression covering writable and read-only views with this layout.

2. **The numerical tolerance exceeds the claimed four ULPs.** `foundation/array/scalars/tests/complex_test.cc:135-165`, `research/claims/CLM-SCALARS-TYPES-VIEWS.yaml:13-15`. For grid operands `(1+i)` and `(1+2.75i)`, the product scale is 3.75. The implemented tolerance of `4 * epsilon * 3.75` equals 7.5 ULPs at that scale, allowing a five-ULP error to pass. Compute the spacing at each scale using `std::nextafter` and enforce four times that spacing, or accurately state the existing relative tolerance in the claim and comments.

3. **Division exactness is overstated.** `research/claims/CLM-SCALARS-TYPES-VIEWS.yaml:12-16`, `foundation/array/scalars/include/imce/foundation/array/scalars/complex.h:174-185`. With double precision, `(2+4i)/(3+i)` has exact textbook result `1+i`, but Smith's rounded ratio gives real part `0.9999999999999999`. Also, for `M = numeric_limits<double>::max()`, `(M+iM)/(M+iM)` forms an infinite denominator and numerator. Restrict the exactness and overflow statements to the specific operands demonstrated by the tests, or implement and test the stronger guarantees.

4. **The expression reference depends on the implementation under review.** `foundation/array/scalars/tests/scalar_arrays_test.cc:190-193`. Both the input and reference pass through `Complex<double>` construction, and the reference additionally uses `ToStd()`. A constructor defect changing `(0.5,-1)` to `(0,-1)` changes the expected answer from 2.25 to 2 along with the input. Construct the reference `std::complex<double>` directly from the coordinate formulas and compare its parts with the result.

5. **Reshape coverage is weaker than the claim.** `foundation/array/scalars/tests/view_operations_test.cc:234-319`, `research/claims/CLM-SCALARS-TYPES-VIEWS.yaml:34-41`. Only the left-order tests exercise size mismatch, permuted and strided subviews, contiguous slices, arbitrary singleton strides and empty views. A right-order implementation rejecting every empty view would pass. Exercise these cases for both orders and include successful right-order read-only reshape and matching refusal checks, or narrow the claim.

6. **Double-precision accumulation is untested.** `foundation/array/scalars/tests/scalar_arrays_test.cc:129-149`. The complex sums and all intermediate values are exactly representable in float. Accumulating in float and widening the result would pass despite the claim at `research/claims/CLM-SCALARS-TYPES-VIEWS.yaml:17-18`. Add a `Complex<float>` case summing `(16777216,16777216)` and `(1,1)` with expected double parts `16777217`.

## Non-blocking observations

- `padding.h:132-144` accepts unsigned coordinates exceeding `index_t` and narrows them. Document the representable-coordinate requirement. For example, `UINT64_MAX` becomes `-1`, changing edge padding from the upper endpoint to the lower endpoint.
- `view_operations_test.cc:111-115` excludes the previously modified element from the post-Fill comparison. Assert that it remains `-5.0`.
- The CPU-only capability, existing writable-operand restrictions and absence of a new interface file are consistent with this node's declared scope.

The committed diff is confined to the declared output and node records. No existing test was weakened. The padding limit table agrees with independent integer arithmetic. I found no layer or engine-invariant violation. The claim remains proposed, with evidence pending as disclosed. I did not build the project or run ctest.

VERDICT: return
