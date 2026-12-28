SUBJECT: 9d38bdf8564c3493d97683b17674ae41384607f05c684d625ab6a47b9ebef49a

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State | Assessment |
|---|---|---|
| 1. Jacobi cancellation near −1 | Fixed | Interior limits, ordering checks and both reflected counterexamples are present. |
| 2. Adaptive stopping after cancellation | Fixed | An unsplittable piece stays in place. The final decision uses the returned totals. |
| 3. Richardson small orders | Fixed | The previous repair and independent Taylor reference remain intact. |
| 4. Jacobi shortfall and Hermite symmetry | Fixed | Existing numerical checks remain intact. |
| 5. Independent composite and embedded Gauss references | Fixed | Reference coverage is preserved. |
| 6. Smolyak coverage and sphere moments | Fixed | Previous fixes are preserved. |
| 7. Adaptive test assertions | Fixed | Previous checks remain, with stronger cancellation assertions. |
| 8a. Sobol refusal status | Fixed | Each sequence’s status is checked independently against the specified code. |
| 8b. Richardson and Romberg refusal side effects | Fixed | Each refusal uses fresh state and immediate field comparisons. |
| 9. Jacobi small parameter differences | Fixed | The recurrence uses unshifted numerators. The original counterexample and its reflection have independent regressions. |
| Earlier non-blocking 1. Numeric-domain minimum | Fixed | Lower-bound checks remain intact. |
| Earlier non-blocking 2. Newton–Cotes comments | Fixed | Previous correction remains intact. |
| Earlier non-blocking 3. Callback concepts | Fixed | Previous correction remains intact. |
| Review 2 non-blocking 1. Cancellation assertions | Fixed | Three intervals, 15 evaluations, estimate and value are asserted. |
| Review 2 non-blocking 2. Tensor dimension | Fixed | Dimension two is asserted before coordinate access. |
| New finding 10. Jacobi relative tolerance | Open | The new one-point assertion permits three times the claimed relative error. |

## Blocking finding

### 10. The third one-point Jacobi check is weaker than A2 claims

`kernels/quadrature/rules/tests/gauss_rules_test.cc:340–342`  
`research/claims/CLM-QUAD2-INDEPENDENT.yaml:53–55`

For \(\alpha=1/2\) and \(\beta=1/2+2^{-40}\), the claim specifies agreement with \(r=2^{-40}/3\) to \(10^{-12}\) relative.

The test supplies an absolute tolerance of `1e-12 * 0x1p-40`, which equals \(3\times10^{-12}|r|\).

**Failing scenario.** A returned node of \(r(1+2\times10^{-12})\) passes this assertion while violating the claimed tolerance. The grid’s absolute moment allowance also admits this discrepancy. All quantities are in domain, with no intermediate overflow or underflow.

**Fix.** Scale the tolerance by the independent expected node.

```cpp
constexpr double kExpected = 0x1p-40 / 3.0;
EXPECT_NEAR(Get(MakeGaussJacobiRule(1, 0.5, 0.5 + 0x1p-40), "J1")
                .node(0, 0),
            kExpected, 1e-12 * kExpected);
```

The analytic node \(2^{-40}/(3+2^{-40})\) differs from this reference by approximately \(3.03\times10^{-13}\) relative, so the claimed tolerance accommodates the reference approximation.

## Non-blocking observation

`kernels/quadrature/rules/include/imce/kernels/quadrature/gauss_rules.h:207–208`

The symmetrization comment gives an incorrect rounding example. For \(u=2^{-53}\), the difference \((1-u)-(-1+u)=2-2u\) is exactly representable in binary64, and halving it yields exactly \(1-u\). The defensive second clamp is harmless. Correct the explanation.

## Scope and records

I reviewed `fb85c9d..fb7d68bba034`, both commit messages, the generated brief, the changed implementations and tests, both claim revisions and the review evidence. The committed changes stay within the declared output and node records. The previous report’s SHA-256 matches its evidence record. I found no new layer or engine-invariant violation.

The remote test evidence remains pending in the reviewed tree. I ran no build or tests.

The previous numerical and refusal defects are resolved. Finding 10 remains blocking under the specified criterion for a check weaker than its claim.

VERDICT: return
