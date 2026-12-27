SUBJECT: b25edf443c13870d34c80a8777db745d55e4b01f75de8bdaddcedb7be14983f8

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Blocking findings

1. **R8 — A target can be established without a realised solve.** `engine/run/adapter/src/adapter.cc:436–463`. An estimator can return `Ok` and one `ErrorAssessment::Available(0, 0)` per target without calling `Require()` at all. The driver accepts the estimates and reports `target_met` with zero solves. It also accepts estimates when the delivered level was never solved. Check that the required levels were successfully realised before accepting numerical evidence, and add contract-breach tests for omitted solves.

2. **R11 and A2 — A callback can change the validated request.** `engine/run/adapter/src/adapter.cc:131,297–299,539`. `Runner` retains a reference to the caller's `FamilyRequest`. A sink can change `refinement_limit` from 1 to 4 at `selected`, allowing the midpoint fallback to run five attempts instead of two. Changing `memory_bytes` to 1 can also change the verdict. Snapshot the request before callbacks, and protect the descriptor's numerical data from callback mutation. Extend the meddling test to cover these inputs.

3. **R10 — The claimed accounting differs from RunOde's.** `engine/run/adapter/src/ode_family.cc:326–342` and `engine/run/adapter/src/adapter.cc:624–625,707–715`. Request-specific copying and descriptor validation precede the first clock reading. `engine/run/include/imce/engine/run/run.h:49–50` explicitly charges copying to selection. A large observation set can consume the budget during copying while the adapter still starts with the entire budget available. This contradicts CLM-ADAPTER-FAMILY's accounting claim. Start the request clock before request-specific preparation and carry that reading into the driver. Test that preparation time affects both charges and budget enforcement.

4. **A1 — ODE attempt state leaks across runs, and conversion can combine unrelated results.** `engine/run/adapter/src/ode_family.cc:374,483–488,630–665`. Running the same `OdeFamily` twice after a successful attempt returns `kInternal` on the second estimate because the retained attempt count is nonzero. Separately, two families with different epsilon values and equal candidate and attempt counts pass the conversion checks when supplied each other's results. The converted endpoint and selection then come from one run and the estimates and verdict from the other. Reset per-run state, bind conversion to the particular run that produced its values, and test reuse and mismatched results.

5. **A1 — Selection refusal parity is false as stated.** `engine/run/adapter/src/adapter.cc:69–79,707–710` and `engine/run/adapter/tests/ode_parity_test.cc:340–386`. An empty target list or zero tolerance is rejected before any adapter event. `RunOde()` publishes `request_started` before `SelectOde()` rejects the same input. The parity test exercises only invalid epsilon and missing devices among selection refusals. Preserve the ODE refusal sequence and test these cases, or explicitly narrow the refusal claim and document the difference.

6. **A2 — An unsupported method can displace an executable fallback.** `engine/run/adapter/src/ode_family.cc:387–390,494–498`. Give the family a valid forward-Euler card under a different valid identifier followed by the ordinary forward-Euler card, with initial value 1 and epsilon 1. Both lack predictions and tie on work. The first is marked admissible and selected, then `MethodOf()` fails with `kInternal` despite the executable alternative. Include method availability in ODE admissibility and test mixed and wholly unsupported catalogues.

7. **A2 — An unbounded prediction can pass the budget check.** `engine/run/adapter/src/adapter.cc:215–217,240–244,595–600`. With a stationary manual clock, positive realised work, a refinement level lacking predicted work and a finite budget of `1e10` seconds, the `kMaxNs` sentinel fits. The refinement runs despite its documented unbounded prediction. Represent an unbounded prediction separately from a finite duration and reject it when checking whether a refinement fits. Add a regression test with this clock and budget.

8. **A1 — The field-by-field parity check omits observable fields.** `engine/run/adapter/tests/adapter_test_util.h:335–339,347–349,397–398`. A changed card-filter decision, raw step-doubling difference, or status provider/native code passes the comparison. Compare each `CardDecision` field, `ErrorAssessment::difference()` bitwise, and both remaining status fields. Also, `ode_parity_test.cc:415–438` does not record and compare both sinks in the meddling case as the claim states. Record both streams or narrow that assertion in the claim.

9. **A2 — The joint fallback test skips an estimate it claims to verify.** `engine/run/adapter/tests/fallback_test.cc:224–232`. In `JointTargetsAndTheLimit`, the first forward-Euler attempt at N=10 has an endpoint estimate of approximately `0.00320456`, exceeding `1e-4`. The loop exits before comparing `sampled_max`. A corrupted sampled estimate can escape detection when it leaves the refinement decision unchanged. Iterate over every target and accumulate the conjunction of tolerance decisions independently.

10. **A1/A2 — Several explicit test claims exceed their assertions.**
    - `engine/run/adapter/tests/family_test.cc:590–622` tests a chosen candidate without levels, but never a refined candidate without levels. Add a valid initial candidate followed by an empty-level refinement.
    - `family_test.cc:718–722` checks only counter 5 after a negative addition. A partial update to an earlier counter passes. Supply a positive earlier addition and compare the entire saved sum.
    - `family_test.cc:495–505` omits the claimed infeasible verdict and absence of solve calls when nothing is admissible. Assert both. `fallback_test.cc:385–387` likewise accepts `kNotApplicable` where the claim specifies every candidate is unstable. Assert `kUnstable` directly.
    - `family_test.cc:170–188,357–405` never produces `assessment_unavailable`. Removing that refinement condition would leave the fallback suite passing. Add a realised attempt with unavailable evidence followed by a successful refinement, checking the recorded first verdict and limit.

## Non-blocking observations

- The committed changes stay within the permitted outputs and node records. Existing tests are untouched. The nested module is discoverable through the existing build machinery, and the descriptor accessor is consistent with the four-operation design.
- `family_test.cc:433,445` uses `1e-300`, outside the binding double-precision domain. An in-domain unreachable tolerance such as `1e-30` would exercise the same limits.
- `research/interfaces/adapter.json:46` should explicitly state the no-admissible-candidate exception to `no_prediction`. The implementation and header already distinguish it.
- Both claims remain proposed with empty evidence lists. The pending test round is consistent with the review pipeline. I reviewed the committed source and records without building or running tests.

VERDICT: return
