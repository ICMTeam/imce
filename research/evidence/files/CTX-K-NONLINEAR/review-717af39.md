SUBJECT: 57f3f93a82904349b4fae42a0e69eb38e11d095b4166455e024a2c5c102d4f18

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| # | Previous finding | State | Assessment |
|---|---|---|---|
| 1 | Forcing bounds | Fixed | Both parameters enforce the lower bound. The new regression exercises both forcing modes over multiple iterations. |
| 2 | Options aliasing | Fixed | All three vector solvers snapshot their options before iteration. The aliasing regression exercises each solver. |
| 3 | Preconditioner failure classification | Fixed | The wrapper preserves the callback failure independently of its error code. Both sides and both error codes are exercised. |
| 4 | Trust-radius equality | Fixed | The boundary predicate includes a full Newton step of length exactly Δ. The supplied counterexample is covered. |
| 5 | Anderson finite termination | Open | The revised header still omits the assumption that the required history survives the QR rank test. |
| 6 | Krylov work accounting | Open | The implementation retains the counts, but failed applications remain unchecked in the new regression. |
| 7 | Forcing-term coverage | Fixed | The residual inequality is checked for every recorded step. |
| 8 | Accuracy references | Fixed | The Jacobian reference is analytic. The solution error uses a Euclidean norm accumulated in long double and rejects non-finite elements. |
| 9 | Scale outcome agreement | Fixed | The fixed-point and Newton–Krylov tests now compare outcomes. |
| 10 | Refusal callback observation | Fixed | The preconditioners count applications, and the refusal cases require zero. |
| 11 | Final bracket | Open | Reference containment and termination are checked, but the test still accepts the worse endpoint as the reported best point. |
| 12 | Scaling function values | Fixed | The additional case scales both the function values and the interval, retaining the original case. |

## Blocking findings

Paths below are relative to `kernels/algebra/nonlinear/` unless otherwise indicated.

### 5. A1 — The Anderson guarantee still omits history truncation

`include/imce/kernels/algebra/fixed_point.h:22–26,172–177` and `tests/fixed_point_test.cc:115–117`.

The header still promises termination in at most \(n+1\) iterations in exact arithmetic whenever GMRES does not stagnate. The implemented positive QR threshold can discard linearly independent columns even in exact arithmetic.

Take \(A=\operatorname{diag}(1/2,1/4)\), \(b=(1,2^{-30})\), \(G(x)=(I-A)x+b\), \(x_0=0\), depth 2, relaxation 1 and zero tolerances. GMRES strictly improves at its first step and solves this SPD system at its second.

Write \(M=I-A\). The first two Anderson residual differences are proportional to \(Ab\) and \(MAb\). Their slopes are \(2^{-31}\) and \(3\cdot2^{-32}\), respectively. The sine of their angle is below \(2^{-32}\), so the QR test drops the first column. The remaining column cannot eliminate the second residual, which is \(M(b-cAb)\) for the first GMRES coefficient \(c\). Since \(M\) is invertible, the third Anderson iterate is not the fixed point.

**Fix:** State the equivalence and termination result for untruncated, full-rank history with the required GMRES non-stagnation assumptions. Explicitly exclude history discarded by the implementation's positive threshold. The revised YAML claim already confines its iteration bound to the demonstrated map.

### 6. A1 — Failed Krylov applications are still unverified

`tests/newton_krylov_test.cc:663–689,709–740`, `include/imce/kernels/algebra/newton_krylov.h:449–457`, and `research/claims/CLM-NONLINEAR-SOLVERS.yaml:33–36`.

The implementation now accumulates the inner report before handling callback failure. The regression checks that the failing preconditioner was called once and that one solve started, but never checks `report.preconditioner_applications` on that failure. The failing-product case similarly lacks an independent product count.

An implementation that increments `linear_solves` but discards application counts whenever `failure` is non-OK would pass the new successful-solve comparisons and both failing-preconditioner cases. It would lose the work of the failed applications.

**Fix:** Compare the reported preconditioner count with `applications` in each failure case. Instrument the failing product and compare its cumulative count with `report.jacobian_products`, including the failed application. Check the attempted solve count there as well.

### 11. A2 — The final-bracket test still accepts the worse endpoint

`tests/bracketing_test.cc:88–108` and `include/imce/kernels/algebra/bracketing.h:12–14,36–37`.

The test checks endpoint membership and equality with `report.best`, both supplied by the solver. It never independently establishes that the selected endpoint minimizes \(|f|\).

For \(f(x)=x^2-2\), let \(r\) be the nearest double to \(\sqrt2\). Return the bracket \([r-2^{-52},r+2^{-52}]\), the upper endpoint as both `root` and `best`, its correctly evaluated residual, and `kConvergedInterval`. The bracket contains the reference root, changes sign and satisfies the width bound. The upper endpoint has a larger absolute residual than the lower endpoint. All the revised assertions concerning the bracket and root nevertheless pass.

**Fix:** Require ordered endpoints and independently compare `abs(c.f(s.root))` with the minimum of the two endpoint residual magnitudes. Permit either endpoint on a tie.

### 13. A1 — The revised trust-region claim omits the radius cap

`research/claims/CLM-NONLINEAR-SOLVERS.yaml:10–12` and `include/imce/kernels/algebra/nonlinear_newton.h:43–46,551–555`.

The revised claim says that the radius doubles after a good boundary step. The implementation and header cap it at \(2^{500}\).

For example, set \(D=2^{500}\), initial radius \(D\), \(x_0=-D\), and \(F(x)=x/2-D/4\) with analytic Jacobian \(1/2\). The first dogleg step has length \(D\), reaches zero and has reduction ratio 1. The updated radius remains \(D\). All supplied numerical inputs are in domain, and this calculation requires no intermediate overflow or underflow.

**Fix:** State the actual update \(\min(2\Delta,2^{500})\) in the claim, consistent with the header.

### 14. A1 — The lower-bound regression does not establish twenty exact steps

`tests/newton_krylov_test.cc:429–457` and `research/claims/CLM-NONLINEAR-SOLVERS.yaml:63–64`.

The claim says the solve takes twenty exact steps to \(2^{-20}\). The regression checks the final value and counts only.

For example, a sequence beginning \(1,3/4,1/4,1/8,\ldots,2^{-20}\) has the asserted terminal value and iteration count without taking the specified exact Newton steps. The test does not observe the intermediate iterates.

**Fix:** Record the residual callback's evaluation points and compare the accepted sequence against the independently derived \(x_k=2^{-k}\) for both forcing modes, or restrict the claim to the final value and iteration count actually checked.

## Non-blocking observations

- The previous FMA concern is addressed by the target-specific `-ffp-contract=off` setting and the corresponding qualification in the agreement claim. The CTest names have also been corrected.
- `tests/refusals_test.cc:457–464` still exercises the additional Krylov method enumerators at an initial root. Nontrivial forwarding cases would improve coverage.
- The incremental diff respects output ownership and introduces no upward layer dependency or device-code addition. The previous failed review is retained, and its report digest matches the evidence record.
- Both claims remain proposed. The brief identifies outstanding test and integration evidence. This review was static only, as requested. I did not build the project or run CTest.

VERDICT: return
