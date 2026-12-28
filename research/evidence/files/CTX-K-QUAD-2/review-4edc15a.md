SUBJECT: ba6950f89873159bf276103073a3320cb29ffcd6b752be7faed70c1e36777b30

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

Reviewed HEAD `4edc15a720bf` against A1 and A2. The diff stays within the declared output and node records. No existing test was weakened. The reference generator performs independent calculations using rational arithmetic and high-precision decimal arithmetic. The remote test round was pending, so this review judges committed content only. I ran no build or tests.

## Blocking findings

### 1. Gauss–Jacobi can produce nodes outside its interval for valid parameters

`kernels/quadrature/rules/include/imce/kernels/quadrature/gauss_rules.h:218–235`

Let \(u=2^{-53}\), \(n=2\), \(\alpha=-1+2u\) and \(\beta=-1+3u\). Both parameters are representable and within A1's range. The rounded sum `ab` is \(-2+4u\), so `ab + 2` gives \(4u\) instead of \(5u\). Consequently the Jacobi matrix has diagonal entries approximately \(0.25,-0.25\) and squared off-diagonal entry approximately \(1.5\). Its nodes are approximately \(\pm1.25\). Newton polishing uses the same erroneous recurrence. The zeroth moment is also wrong by approximately 20%.

This requires neither overflow nor underflow. The factory can return success for a rule that fails even the constant moment.

**Fix:** Form the small denominator as `(1 + alpha) + (1 + beta)` and use cancellation-safe expressions for all affected recurrence coefficients and the normalization. Add independent regression cases with both parameters close to −1, checking the nodes and moments.

### 2. Adaptive integration can report failure after satisfying its stopping criterion

`kernels/quadrature/rules/include/imce/kernels/quadrature/adaptive.h:225–232,255–256,306–309`

Use one Gauss point on `[0,1]`, absolute tolerance `0.75`, relative tolerance zero and an interval limit of three. Let the integrand equal \(2^{54}\) at \(1/4\), 2 at \(1/2\) and \(3/4\), and zero elsewhere.

The first estimate exceeds tolerance. After the first split, the left estimate is approximately \(5.004\times10^{15}\), with floating-point spacing 1, and the right estimate is approximately \(5/9\). Adding the right estimate rounds the running total upward by 1. Bisecting the left interval removes its large estimate and introduces two zero estimates. The running error remains 1, while `Totals()` gives approximately \(5/9\), including the rounding term.

`Met()` rejects the running estimate without recomputing it. `Refine()` returns `kNumerical` at the limit, although the reported estimate meets tolerance. This contradicts A1's global stopping rule independently of the estimator's accuracy as a predictor of true error.

**Fix:** Recompute the actual totals before declaring exhaustion or an unsplittable interval, and prevent accumulated subtraction errors from causing unnecessary refinement. Keep the sum's rounding allowance separate from the running sum of local estimates. Add this cancellation regression.

### 3. Richardson extrapolation loses the denominator for valid small orders

`kernels/quadrature/rules/include/imce/kernels/quadrature/richardson.h:74–79`

With values `{1,1}`, ratio 2, order \(2^{-60}\) and step 1, the exact extrapolate is 1. `pow(2, 2^-60)` rounds to 1, so subtraction produces zero and the update evaluates `0/0`, returning `kNumerical`. All inputs are in domain and the exact denominator is a normal double. With order \(2^{-52}\) and values `{0,1}`, the denominator instead incurs a large relative error and the routine returns a substantially incorrect finite result.

**Fix:** Compute the denominator using `std::expm1(exponent * std::log(ratio))`, with suitable treatment of large exponents. Test small positive orders against independent high-precision values.

### 4. A2 overstates the Jacobi shortfall accuracy and exact Hermite symmetry

`research/claims/CLM-QUAD2-INDEPENDENT.yaml:34–40`  
`kernels/quadrature/rules/tests/gauss_rules_test.cc:237–251,265–268`

The Jacobi assertion compares the shortfall against the monic squared norm using `1e-11 * exact`, where `exact` is the integral. The claim describes agreement with the norm to `1e-11` relative. For Legendre at \(n=8\), the norm is approximately \(6.04\times10^{-9}\) of the shifted moment. The assertion therefore allows approximately \(1.66\times10^{-3}\) relative error in the norm. It also checks one selected sign per parameter pair.

The Hermite test checks exact symmetry of nodes and positivity of weights. A small asymmetric perturbation of a paired weight can pass the moment tolerances while violating the claimed exact symmetry.

**Fix:** State explicitly that the shortfall tolerance is relative to the integral and identify the selected sign. Add exact equality assertions for mirrored Hermite weights at every tested size.

### 5. A2's independent node and weight comparisons are incomplete

`kernels/quadrature/rules/tests/product_rules_test.cc:150–163,212–244,257–311`  
`kernels/quadrature/rules/tests/interval_rules_test.cc:154–160`  
`kernels/quadrature/rules/tests/reference/make_reference.py:547–549`

The tensor comparison takes its expected coordinates and weights directly from `MakeGaussJacobiRule`, another implementation in this node. It establishes multiplication consistency, but supplies no independent numerical reference for those factors. Smolyak, simplex and sphere-product tests check moments and selected geometric properties without independently comparing representative node and weight sets. For example, rotating every sphere-product azimuth by a fixed angle preserves the tested exactness and sphere membership while changing the specified nodes.

The Gauss–Kronrod reference comparison examines only `pair->kronrod`. The generator discards the separate Gauss nodes and supplies no corresponding Gauss weights. An embedded Gauss weight perturbation exceeding `1e-13` relative can escape the less precise absolute moment checks.

**Fix:** Supply independent analytic or generated node and weight references for representative composite rules and both members of the listed Gauss–Kronrod pairs. Retain the structural and moment tests.

### 6. The Smolyak coverage and sphere moment statement exceed their checks

`research/claims/CLM-QUAD2-INDEPENDENT.yaml:56–69`  
`kernels/quadrature/rules/tests/product_rules_test.cc:99–108,212–244`

For dimension 8 at level 2, the test calls only `ExpectDegree()`. It never asserts dimension 8, node containment or the specific missed monomial \(x_1^6\). A lower-dimensional degree-five rule could pass because `ExpectDegree()` enumerates monomials using the returned dimension. The one-point, weight-\(2^d\) level-zero check runs only for dimension 3.

The sphere claim also gives the Gamma expression for every monomial without restricting it to even exponents. For \(x\), that expression yields \(2\pi\), whereas the correct integral and the test's expected value are zero.

**Fix:** Apply the dimension, containment and specified next-moment checks to the dimension-eight case. Check the level-zero structure for each claimed dimension or narrow the statement. State the sphere moment's odd-exponent zero case explicitly.

### 7. A1's adaptive test claims exceed the assertions

`research/claims/CLM-QUAD2-RULES.yaml:27–35`  
`kernels/quadrature/rules/tests/adaptive_test.cc:50–87,123–137`

The exponential test at relative tolerance `1e-12` permits any positive interval count for each of 7, 10 and 15 Gauss points. The one-interval assertion uses default options, which select 7 points and relative tolerance `1e-10`. An implementation requiring two intervals at the claimed tolerance would pass.

The unsplittable-interval test never examines `result.error_estimate`. Returning zero or leaving that field unchanged would pass despite the claim that the estimate is reported.

**Fix:** Assert one interval for each claimed exponential configuration, or identify the default-only check in the claim. Check that the unsplittable case reports a finite estimate above tolerance and the appropriate integral value.

### 8. Refusal tests incompletely establish the claimed side effects

`research/claims/CLM-QUAD2-RULES.yaml:50–54,61–63`  
`kernels/quadrature/rules/tests/sampling_test.cc:196–242`  
`kernels/quadrature/rules/tests/richardson_test.cc:141–156`

The sampling refusal helpers inspect work counters but never count actual callback invocations. Calling the integrand before validation without charging it would pass. The invalid-box cases exercise Monte Carlo only.

The Romberg refusal checks omit `result.error_estimate` and `work.failed_integrals`. A refusal that clears the estimate or charges a failed integral would satisfy the assertions despite the claim that refusals change nothing.

**Fix:** Count callback invocations independently, exercise invalid boxes through both sampling entry points, and compare every result field and work counter against its initial value after each refusal.

## Non-blocking findings

- `gauss_rules.h:246–249` and `richardson.h:114–115` accept some nonzero scalar parameters below the OS numeric-domain minimum. Add the prescribed refusal checks and tests. These outside-domain cases are non-blocking under the supplied review rule.
- `interval_rules.h:12` and `interval_rules_test.cc:35–36` incorrectly suggest that the ten-point closed Newton–Cotes rule has negative weights. The committed independent table at `tests/reference_rules.h:594–605` shows ten positive weights. The actual claim correctly identifies a negative weight at nine points.
- `adaptive.h:142–146` passes a const coordinate to the integrand, although the inherited `Integrand` concept accepts callbacks requiring `double&`. Likewise, `sampling.h:86–88,209,290` checks an lvalue span and invokes the callback with a temporary. Align the invocation expressions with their concepts.

VERDICT: return
