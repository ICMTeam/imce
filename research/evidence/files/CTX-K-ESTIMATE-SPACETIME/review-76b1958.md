SUBJECT: d95bef892fefdd3f4f61677fb2d139cfa8c7d08a2eb4c83b4e32ac225b6d1008

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Blocking findings

1. **The observation adapters violate their callback contract.** `kernels/estimate/spacetime/include/imce/kernels/estimate/spacetime.h:474,526` pass both integer arguments as lvalues, although the concept at lines 97–102 checks prvalues. An observer accepting `std::int64_t&&` for both arguments satisfies the concept but fails to compile. An overloaded observer can instead select a throwing lvalue overload inside `noexcept`. Pass prvalue copies of both arguments, as the underlying mesh estimator does, and add an overload-sensitive regression test.

2. **Accepted mesh sizes can trigger signed overflow.** `kernels/estimate/spacetime/include/imce/kernels/estimate/spacetime.h:392–396,603,623` accept a coarse size of \(2^{60}\). With a valid one-value observation and positive orders, `kernels/estimate/space/include/imce/kernels/estimate/mesh_doubling.h:614` doubles the size after the third observation, computing \(2^{63}\) in signed `int64_t`. This is undefined behavior within the documented domain. Remove the unused final doubling in the prerequisite and reverify its owning node, or safely accommodate the full advertised range in this module. Add boundary coverage for both dimensions.

3. **The solve counter rejects a valid five-solve estimate.** `kernels/estimate/spacetime/include/imce/kernels/estimate/spacetime.h:440` reserves six solves. With `work.solves = UINT64_MAX - 5` and the ordinary valid request, all five solves fit exactly. `tests/spacetime_test.cc:518–519` incorrectly requires overflow for this case. Reserve five, test successful completion at that boundary, and require refusal with only four slots remaining.

4. **The benchmark does not check the claimed unavailable cases.** `kernels/estimate/spacetime/tests/reference_test.cc:275–287,342–348` checks aggregate counts by method and reason. Moving an unavailable classification to another time, delta or step count while preserving those totals and regime counts can pass. The claim explicitly identifies the affected cases. Assert the expected availability predicate and temporal reason for each parameter tuple.

5. **The request-copy test cannot detect removal of the copy.** `kernels/estimate/spacetime/tests/spacetime_test.cc:539–557` mutates `coarse_cells` and `safety`, both already captured before the first callback. Replacing the copy at `spacetime.h:581` with a reference still passes this test. Mutate `time_order`, `coarse_steps` or `time_floor`, which the temporal request reads after the spatial callbacks, and verify the original request's result.

6. **The unavailable and failure checks are weaker than the claim.** `kernels/estimate/spacetime/tests/spacetime_test.cc:374–418,426–445` checks sequence reasons or availability without consistently checking absence of the coupled number. The failure test checks only availability and the previous total estimate for preservation of the assessment. Returning a number for an invalid `Make` input, or replacing a failed assessment with different component data having the same total, can escape these checks. Assert empty numerical accessors for the unavailable cases and compare every observable assessment field against a distinctly seeded result after failure.

## Non-blocking findings

- `spacetime.h:315–316` documents `kInvalidArgument` for zero workspace length, while the delegated factory returns `kShape`.
- `tests/reference_test.cc:210,235–238` caps the reported calibration minimum at one. Initialize the minimum to infinity and apply the lower bound only when computing safety.
- `spacetime.h:695–696,757–759` overstates why refinement stops. The algebraic bound can change when the other dimension is refined. Describe this as the controller's stopping policy.
- The scalar checks omit the finite magnitude limits in `docs/OS.md`. Counterexamples outside that domain are non-blocking under the supplied review rule.

The committed changes stay within the declared output and node records. The frozen reference digest matches, calibration and test times are disjoint, and the control test separately counts false successes and failures against the closed-form solution. No existing test was weakened. The claim remains proposed, with the CPU evidence pending as disclosed. I did not build the project or run ctest.

VERDICT: return
