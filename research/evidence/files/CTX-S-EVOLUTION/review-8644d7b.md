SUBJECT: b5f0145bd5a4f4118ac5a673e7f425e333f1f21474bf809934a46652661fb8ae

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Blocking findings

1. **A1 — The numerical comparisons can discard NaNs.** `solvers/evolution/tests/parity_test.cc:115–121` checks only the device value for finiteness. `solvers/evolution/tests/evolution_test_support.h:149–153` checks neither operand. Both reductions use `std::fmax`, which discards a NaN when the other argument is finite. A regression returning success with a NaN at one host node can therefore pass parity and leave the convergence ratios unaffected. Require finite operands and differences before accumulating either maximum. Initialize solution buffers with NaNs to expose unwritten nodes.

2. **A1 — The refusal checks omit four work fields.** `solvers/evolution/tests/evolution_test_support.h:159–202` neither seeds nor compares `space.linear_solves`, `space.linear_unknowns`, `space.elliptic_solves` or `space.failed_elliptic_solves`, defined in `kernels/space/include/imce/kernels/space/work.h:42–50`. A refusal that increments any of these fields passes every preservation check despite the claim's explicit guarantee at `research/claims/CLM-EVOLUTION-PARITY.yaml:29–30,39–40`. Seed all four with distinct nonzero values and compare them in `ExpectSameWork`.

3. **A1 — The size-boundary tests derive their limits from production code.** `solvers/evolution/tests/problem_test.cc:280–298,370–377` uses `kMaxEvolutionCells` and `kMaxEvolutionSteps` to construct the expected boundaries. Changing the production cell limit to \(2^{19}\) moves both the acceptance and refusal tests with it. Changing the step limit to \(2^{29}\) likewise leaves its upper refusal test passing. Both contradict the fixed limits in the claim. Use independently stated \(2^{20}\) and \(2^{30}\) limits in the tests and assert the exported constants against them.

4. **A1 — Accumulated work can overflow on a valid request.** `solvers/evolution/include/imce/solvers/evolution/reaction_diffusion.h:213–238,507–520,574–575,839–858` accepts preloaded signed counters without checking available capacity. For example, a device solve with four cells, one step and `host_to_device_bytes = INT64_MAX - 7` overflows on the first upload. A host solve with `work.time.steps = INT64_MAX` likewise overflows on its first completed step. These are representable inputs, and signed overflow defeats the claimed accounting. Check capacity for all counters that can grow before assembly or transfers, return `kOverflow` without changing outputs, and test exact-fit and insufficient-capacity cases.

## Non-blocking findings

- `reaction_diffusion.h:737–748` and `research/interfaces/parity-evolution.json:17–22` count five `Copy` calls even for \(N=2\). The empty off-diagonal causes synchronization but no `cudaMemcpy` (`foundation/runtime/src/runtime.cc:267–274`). Clarify that the count measures runtime copy calls, including empty ones.
- `reaction_diffusion.h:510–521` charges the full requested bytes even when `Copy` fails before transferring data. Document attempted versus completed transfer accounting.
- `reaction_diffusion.h:835–865` permits a one-element solution view over `work.time.residual_sum` when \(N=2\). Successful copy-out overwrites the residual record. Reject overlap with `work` or explicitly establish a disjoint-storage precondition.

## Remaining review

A2 is supported by the actual assembly callback, coefficient-string comparisons, independent B integrals and frozen C source and initial-value checks. Both frozen reference digests match their interfaces. The existing overlap and the node's direct comparisons adequately establish coefficient reuse.

The committed diff stays within the declared outputs and node records. No existing test was weakened. The device implementation respects the foundation execution boundary and keeps the integration vectors resident across steps.

I reviewed HEAD `8644d7b91bd0` read-only. I did not build the project, run ctest or assess test-run results.

VERDICT: return
