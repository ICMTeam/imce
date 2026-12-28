SUBJECT: a98e8978185e2e17905e69fee0cf0ca9a4cc07274307e03f018d18c41229c0be

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. CUDA compilation | Fixed | Named capture and revised status handling. The subsequent device record reports a pass on this subject. |
| 2. Stale correction | Fixed | All four affected methods clear the correction before `StartB`. The regression checks the returned iterate. |
| 3. Solution overlapping report | Fixed | Explicit overlap refusal before work, tested against all three double members. |
| 4. Existing CG agreement | Open | The new regression explicitly requires the incompatible acceptance decision. |
| 5. Benchmark C inputs | Fixed | The replay reproduces the stage formulas, starts and budget tolerances for 4,608 solves. The synthetic cases are distinguished. |
| 6. Independent thresholds | Fixed | Host and device residual bounds use independently computed thresholds. Mixed tolerances exercise both winning terms. |
| 7. Last iterates and convergence override | Open | The breakdown and judged-convergence cases are substantially repaired. The one-iteration limit still lacks an independent expected iterate. |
| 8. Exact-rational reference | Open | TFQMR now has a decimal reference, but the exactness claim still exceeds the quantities verified. |
| 9. Fixed right preconditioning | Fixed | Positive application counts and outcome-changing systems exercise all six nonsymmetric methods. |
| 10. Stated test conditions | Fixed | The start, restart distinction, zero-cycle assertion and independently pinned range boundaries are addressed. |

No additional blocking finding identified in the incremental diff.

## Blocking findings

Paths below are relative to `kernels/algebra/krylov/` unless otherwise indicated.

### 4. A1 — Existing CG acceptance remains incompatible

`tests/existing_cg_test.cc:501–538`, `include/imce/kernels/algebra/krylov.h:2063–2074,2098–2100`, `research/claims/CLM-KRYLOV-METHODS.yaml:75–89`.

The new regression establishes the disagreement directly. For the identity stage system, `b = (3,3)`, zero start and `tau = sqrt(18)`, PCG accepts `(0,0)` while existing CG returns `(3,3)`.

This distinction has an observable consequence. `kernels/time/semidiscrete/include/imce/kernels/time/imex.h:500–521,676–683` recomputes the scaled residual of the PCG result as `3*sqrt(2) > tau` and would reject that stage with `kNumerical`. The existing test at `imex_test.cc:350–365` specifically requires the successful iteration. This behavior is also part of `research/claims/CLM-SEMIDISCRETE-ALGEBRA.yaml:7–11,49–50`.

The revised difference bound follows from the two residuals and the inverse bound. It permits a result the existing stage rejects.

**Fix:** Preserve the existing CG acceptance behavior on this input. Check the returned PCG solution with the existing stage residual evaluator and require acceptance, including the expected `(3,3)` result here. Retain the independent long-double comparisons.

### 7. A1 — The iteration-limit test still permits a discarded correction

`tests/breakdown_test.cc:103–106,189–202,436–465`, `research/claims/CLM-KRYLOV-METHODS.yaml:45–48,62–65`.

`IterationLimit` leaves `c.iterate` empty, bypassing the independent iterate comparison in `Run`. Its second solve checks the returned vector only when the limit is zero.

For example, PCG on the committed SPD system with `max_iterations = 1` must produce the nonzero first iterate

\[
x_1=\frac{b^Tb}{b^TAb}b.
\]

An implementation that discards this correction, returns the zero start, reports its residual `||b||`, and records one iteration and one cycle passes both checks. The residual exceeds the threshold and agrees with the incorrect returned vector.

**Fix:** Supply independently derived one-iteration iterates for the claimed methods, with appropriate rounding allowances. Check the returned vector and its residual against those references. Also assert the claimed cycle numbers in `LaterCycleBreakdownKeepsTheIterate` at lines 364–376, distinguishing the second-cycle failures from BiCGSTAB(2)'s first-cycle pivot.

### 8. A1 — Exactness remains overstated

`tests/references/breakdown_cases.py:54–61,95–117,135–148,217–265`, `tests/breakdown_test.cc:5–11`, `research/claims/CLM-KRYLOV-METHODS.yaml:49–55`.

The revised claim still says the script verifies **every quantity** of BiCGSTAB, BiCGSTAB(2) and CGS up to breakdown as dyadic with numerator and denominator below \(2^{20}\).

The committed CGS biorthogonality case has `b = (-1,-2)`. Its initial norm is \(\sqrt5\), and its first recursive residual is `(1,-1/2)`, with norm \(\sqrt5/2\). Neither is dyadic. Production evaluates these norms at `krylov.h:1034,1589,1620`. The script's CGS recurrence omits them. It also checks selected completed vector expressions without checking every intermediate product and partial sum.

The introductory comment in `breakdown_test.cc` still extends exactness to every coefficient, including TFQMR's now explicitly approximate quasi-minimization.

**Fix:** Restrict the claim and test documentation to the rational recurrence quantities actually verified. Explicitly exclude square-root norms, stopping targets and TFQMR's decimal calculations. If exactness of intermediate arithmetic is claimed, check the relevant products and partial sums independently.

## Non-blocking observations

- The TFQMR iteration-limit guard removes the unnecessary advance. The runtime view-list observation remains non-blocking given the read-only view interface and operand-space checks.
- The committed changes stay within the declared output and node records. I found no new layer violation, vendor dependency or production reference-data access.
- The three committed evidence records correctly identify the previous subject. `EVD-KRYLOV-DEVICE-2.yaml` appeared in the working tree during review and reports a pass against the requested subject. It is outside the committed diff.
- I ran the requested brief command and inspected the committed diff, history, tests and records. I ran no project build or ctest.

VERDICT: return
