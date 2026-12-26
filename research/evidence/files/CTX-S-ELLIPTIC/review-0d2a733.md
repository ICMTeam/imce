SUBJECT: 35703ca2586a44f533b39343e28ee9d22aadce3a8f4227ea5ef2dc282e8212bb

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

First independent review of `21fe52e..0d2a73392fbf`, covering A1 and CLM-ELLIPTIC-B. No previous findings to reconcile. No build or test was run.

## Blocking findings

1. **Successful solves can overwrite delivered results.** `solvers/elliptic/include/imce/solvers/elliptic/periodic_diffusion.h:468–477,927–933,1030` checks overlap among the four views only. With one observation at zero, a fine solve on `[0,1]`, `a=1`, `f=0`, end values 0 and 1, and `solution.solution` backed by `&solution.mean`, the checks pass. `Commit` writes the correct observation 0, then overwrites it with the mean 0.5. The call returns success with evidence for a different observation. Reject output views overlapping the solution's own result storage before work and add a regression test.

2. **The fine decision count does not establish the claimed 31 of 54.** `solvers/elliptic/tests/reference_test.cc:205–248,259–262` counts all 108 decisions across four QoIs. Derivative decisions are checked for unavailability only at `1e-6`. Losing a legitimate solution success and incorrectly marking one flux decision met at `1e-8` could preserve both asserted totals. Count the solution and mean separately, assert exactly 54 decisions in that population, and require unavailable derivative decisions at every tolerance. Assert that the decision optional is populated before dereferencing it here and at line 324.

3. **The reference comparison silently discards NaNs.** `solvers/elliptic/tests/elliptic_test_support.h:238–245` uses `std::fmax` with a finite accumulator. A returned fine gradient containing NaNs, even at every point, can produce zero maximum error and pass the claimed `1e-10` agreement. Require finite operands and differences before accumulating the maximum. A non-finite value must fail the comparison.

4. **The unchanged-result checks are weaker than the claim.** `solvers/elliptic/tests/solve_test.cc:387–419,513–525,581–602,606–655` starts with default evidence, zero counters and zero output vectors. Clearing an existing successful solution on refusal would pass these checks. The six view cases also omit cells, effective coefficient, model evidence and per-QoI evidence. Seed nondefault results and counters, snapshot all observable fields and backing storage, and compare them after each refusal and post-check failure.

5. **The failure-work assertions do not establish R10 as claimed.** `solvers/elliptic/tests/solve_test.cc:350–368,606–655` checks selected counters only. For example, the bad-point case could discard every recorded evaluation while retaining one elliptic solve and still pass. It should charge 266 coefficient evaluations and 584 source evaluations for the first 64-cell solve and ten successful recoveries. Check every counter against independently derived increments and callback counts for all four failures. On success, check `assessments` and `unavailable` separately and check the failed-effective-coefficient counter.

6. **Estimator reporting is incomplete under E3 and E4.** `solvers/elliptic/tests/reference_test.cc:189–199,254–262,317–330` reports fine effectivity extrema without the median, reports no coarse effectivity distribution, and never counts fine false failures. A fine decision can miss a tolerance despite a sufficiently accurate result without entering any false-failure statistic. Report minimum, median and maximum effectivity per applicable QoI and regime, and separately count false successes and false failures for the fine decisions.

7. **The effective-coefficient tolerance exceeds the stated claim.** `research/claims/CLM-ELLIPTIC-B.yaml:28` states agreement within `66 × 2^-53` of √3. `solvers/elliptic/tests/reference_test.cc:290–291` multiplies this allowance by √3. An absolute error of `1e-14` passes the test but exceeds the stated allowance. Specify relative error in the claim, consistent with the test's derivation, or enforce the stated absolute tolerance.

## Non-blocking observations

- `research/claims/CLM-ELLIPTIC-B.yaml:16–17` should qualify the pre-work refusal statement as applying to active scalar inputs. The documented observation-point precondition is checked during recovery.
- `solvers/elliptic/tests/reference_test.cc:14` gives `j=0..64` for all periods. The frozen grids actually end at 64, 256 and 1024 respectively.
- `catalog/methods/elliptic/README.md:9–16` correctly identifies the ODE-only schema constraint. Document the mesh-doubling applicability predicate there pending elliptic method-card support.

The reassembly formulas agree with the space kernel, and the proposed coarse-flux bound follows from the stated hypotheses. The frozen reference digests match. The diff respects ownership and layer boundaries, and no existing test was weakened. The claim remains proposed, with the four-configuration test evidence pending.

VERDICT: return
