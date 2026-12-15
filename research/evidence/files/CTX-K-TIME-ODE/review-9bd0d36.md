SUBJECT: 0f8b47dd3b6c8d377683a066fce0989ee24635a837969c3da9d42766e0092cd5

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**Blocking findings**

1. `kernels/time/tests/control_test.cc:107–133,236–242` — A3’s replay calls production `StepOde`, `AcceptLocalStep`, `ProposeLocalStep` and `LargestStableExplicitStep`. Shared errors can pass both integrations. The growth test never checks accepted indicators. Independently compute the Heun stages, indicator, acceptance and step proposal, and verify the actual attempted steps and accepted indicators.

2. `kernels/time/tests/stability_test.cc:125–133`, `step_test.cc:102,336`, `reference_test.cc:248,288` — Expected stability decisions, factors and orders come from production functions, violating OS rule 2. Use test-side closed forms and frozen method metadata. At `step_test.cc:103`, scale the claimed relative tolerance by the expected result or correct the claim.

3. `kernels/time/include/imce/kernels/time/integrate.h:369–393` — With zero RHS, `t0=0.5`, `t1=1`, and `step=nextafter(0.5,0)`, addition rounds to `t1` while `last` remains false. The next attempt fails with zero remaining time. Also, `t+(t1-t)` need not equal `t1` for the final RHS evaluation. Recognize rounded arrival and explicitly supply the final stage time. Add both regressions.

4. `step.h:363–370`, `integrate.h:196–206` — Invalid Newton tolerances reach `SolveNewton` after workspace writes, level zero is stored, and a failed step is charged. Validate both tolerances before any writes or charges and test refusal atomicity.

5. `step.h:593–608`, `integrate.h:358–365` — Output aliasing breaks state guarantees. An indicator pointing into `u` overwrites the successful solution, and a state backed by `report.last_step` is destroyed before local integration. Reject overlapping outputs before mutation, including work and workspace overlaps.

6. `step.h:59–79,391,428,469,481` — The callback concepts permit throwing functions inside `noexcept` execution paths. A throw terminates the process. Require nonthrowing callbacks or translate exceptions to `Status` before entering nonthrowing solver paths. Document and test the contract.

7. `integrate.h:156` — `steps + 1` has signed overflow for `INT64_MAX` with supplied levels. Use checked addition and refuse before writing.

8. `method.h:114`, `step.h:523–536` — An unrecognized `OdeMethod` passes stability validation and skips every trial branch, potentially returning stale workspace data successfully. Reject unknown methods before work.

9. `step_test.cc:53–58,237–240,422–436` — The stability claim overstates refusal coverage. Three algebra counters, device-labelled backing memory and most supplied levels go unchecked. Snapshot and compare all claimed outputs, including workspace–levels aliasing cases.

**Non-blocking**

The A1 rounding filter and agreement rule are reasonable. A4’s digest and file hashes match the frozen interface. Scope, layer dependencies and E5’s production reporting are consistent. Name and justify test tolerances per CODING_STANDARD §3.11, and document workspace-view lifetimes. No builds or tests were run in this review.

VERDICT: return
