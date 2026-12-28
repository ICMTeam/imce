SUBJECT: f2ab3e411d362806e08dd61bf35db273ec96c82bfc9f89be005115b2ce513037

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Jacobi cancellation near −1 | Open | The original counterexample is fixed. Another valid parameter pair produces a node outside the interval. |
| 2. Adaptive stopping after cancellation | Open | The original regression is fixed. The unsplittable path can change the sums after deciding to fail. |
| 3. Richardson small orders | Fixed | `expm1` and `log1p` preserve the denominator. The Taylor reference is independent. |
| 4. Jacobi shortfall and Hermite symmetry | Fixed | The claim specifies the normalization and sign. Mirrored Hermite weights are checked exactly. |
| 5. Independent composite and embedded Gauss references | Fixed | The additional references cover the requested families and both members of the listed pairs. |
| 6. Smolyak coverage and sphere moments | Fixed | Dimension, containment, missed moment and level-zero assertions were added. The sphere formula distinguishes odd exponents. |
| 7. Adaptive test assertions | Fixed | The exponential configurations and unsplittable result fields are checked. |
| 8. Refusal side effects | Open | Callback and field coverage improved, but the revised helper discards Sobol’s status and the Romberg checks aggregate multiple refusals. |
| Non-blocking 1. Numeric-domain minimum | Fixed | Lower-bound checks and refusal tests were added. |
| Non-blocking 2. Newton–Cotes comments | Fixed | The comments distinguish the nine- and ten-point rules. |
| Non-blocking 3. Callback concepts | Fixed | The changed invocation expressions supply non-const lvalues. |
| New finding 9. Jacobi small parameter differences | Open | Forming the diagonal numerator from shifted parameters loses representable differences. |

I reviewed `4edc15a..fb85c9dc49e3`, both commit messages, the brief, the changed implementations, tests, reference generator and records. The diff stays within the declared output and node records. The previous failure record matches its report digest. The remote test round remains pending. I ran no build or tests.

## Blocking findings

### 1. Jacobi can still return a node outside its interval

`kernels/quadrature/rules/include/imce/kernels/quadrature/gauss_rules.h:225–233,174–192`

Let \(u=2^{-53}\), \(n=2\), \(\alpha=-1+u\), and \(\beta=1/8\). All inputs are in domain.

Here \(a_1=u\) and \(b_1=9/8\). Both `b1 - a1` and `a1 + b1` round to \(9/8\) by ties-to-even. The first diagonal entry therefore becomes exactly 1. The second is approximately \(-0.28\), and the squared off-diagonal entry is approximately \(1.6732u\).

The larger eigenvalue of this rounded matrix is consequently approximately \(1+1.3072u\), which rounds to \(1+2u\). Newton polishing uses the same recurrence. The factory checks ordering and weight positivity but permits this out-of-interval coordinate.

This matters even for a one-ulp excursion. An integrand such as \(\sqrt{1-t}\) is well-defined throughout the specified interval and fails at the returned node.

**Fix.** Preserve the endpoint distances when constructing the recurrence and enforce containment after polishing. Add this case and its reflection to the independent endpoint regressions. Check both containment and moments.

### 2. An unsplittable interval can change the reported stopping decision

`kernels/quadrature/rules/include/imce/kernels/quadrature/adaptive.h:236–245,366–376,447–449`

`Met()` decides using the current heap order. When the worst interval cannot be bisected, `PopWorst()` followed by `Account(worst, 0.0, true)` can permute the other intervals. The final `Totals()` then sums them in a different order.

For example, consider a three-piece heap with strictly decreasing local estimates and values \(A=1\), \(B=-1+2^{-11}\), \(C=-2^{-55}\). The original order gives

\[
\operatorname{fl}((A+B)+C)=2^{-11}-2^{-55}.
\]

Popping and reinserting the largest element changes the order to \(A,C,B\), giving

\[
\operatorname{fl}((A+C)+B)=2^{-11}.
\]

Such a configuration arises from one Gauss point on \([1,1+4h]\), \(h=2^{-52}\), with integrand values at the five consecutive doubles proportional to

\[
(1,\ 0,\ -2^{-55},\ -1/2+2^{-12},\ -1+2^{-11}).
\]

The left half is refined first. The resulting leftmost single-spacing interval has the largest rounding estimate, the right half has the next largest, and the other single-spacing interval has a negligible estimate. The two summation orders give different relative stopping thresholds. Choosing relative tolerance between the two resulting estimate-to-value ratios permits `kNumerical` with a reported estimate satisfying the tolerance.

**Fix.** Inspect the worst interval without removing it until its midpoint is known to be interior. Preserve the heap order on failure, or make the final status decision using exactly the totals returned to the caller. Add a cancellation regression covering an unsplittable heap with multiple pieces.

### 8a. The new sampling helper loses the Sobol refusal status

`kernels/quadrature/rules/tests/sampling_test.cc:225–250,269–273`  
`research/claims/CLM-QUAD2-RULES.yaml:51–56`

The helper assigns `code = status.code()` twice and returns only the Halton status. The previous test checked the Sobol status directly, so this also weakens an existing assertion.

A Sobol implementation returning `kOk` for zero points without invoking the callback or modifying the outputs would pass. The same applies to incorrect Sobol status codes for mismatched box dimensions and all other invalid boxes.

**Fix.** Pass the independently specified expected error code into the helper and assert it inside the sequence loop for each call. Check Monte Carlo separately against the same expected code.

### 8b. Romberg refusal checks can conceal changes between calls

`kernels/quadrature/rules/tests/richardson_test.cc:147–185`  
`research/claims/CLM-QUAD2-RULES.yaml:65–67`

The six counted refusals share `result` and `work`. Their fields are inspected only after the loop. The check therefore establishes the final aggregate state, while the claim says each refusal changes nothing.

For example, a refusal that negates `result.error_estimate` on every invalid level passes because both invalid levels are exercised consecutively. Each individual refusal violates the contract.

**Fix.** Initialize sentinel results and work counters separately for every refusal and compare every field immediately after that call. Apply the same pattern to the preceding Richardson refusal cases.

### 9. The revised Jacobi numerator loses small in-domain parameter differences

`kernels/quadrature/rules/include/imce/kernels/quadrature/gauss_rules.h:225–231`

For \(n=1\), \(\alpha=0\), \(\beta=2^{-60}\), the exact node is

\[
\frac{2^{-60}}{2+2^{-60}}\approx 2^{-61}.
\]

The revised code rounds both shifted parameters to 1 and returns exactly zero. The previous numerator `beta - alpha` preserved the difference. The new result loses the entire first moment, and obtaining zero requires eliminating the parameter difference entirely. No intermediate overflow or underflow occurs.

**Fix.** Retain `beta - alpha` as the numerator while keeping the cancellation-safe shifted denominator. Likewise use the original parameter sum where the unshifted sum is required in the higher diagonal coefficients. Add a one-point regression against the analytic weighted mean for small unequal parameters.

## Non-blocking observations

- `kernels/quadrature/rules/tests/adaptive_test.cc:128–131` could strengthen the new cancellation regression by asserting exactly three intervals, 15 evaluations and an estimate near \(5/9\). The current upper bounds permit premature success.
- `kernels/quadrature/rules/tests/product_rules_test.cc:221–239` should assert dimension two before accessing the two tensor coordinates, as the composite comparison helper already does.

The independent reference additions and the Richardson denominator repair are sound on inspection. The remaining numerical counterexamples and refusal-test gaps prevent acceptance of A1 and A2 as submitted.

VERDICT: return
