SUBJECT: 48854b40f361a423325a78cf6e68b5d2103f74977985f7fa96435a3f812204fd

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Blocking findings

1. **The CPU-only device-buffer claim overstates what is exercised.** `research/claims/CLM-CUDA-PROTO-PARITY.yaml:30–31`, `foundation/prototypes/conformance/tests/parity_test.cc:85–88,125–128,139–142,301–312`.

   In a CPU-only build, `CreateBuffer(kDevice, ...)` returns `kUnavailable`. Consequently, both `RunA` and `RunB` return before invoking either prototype. The assertions at lines 301–302 would pass even if the prototype calls were removed from those paths. The subsequent labelled-host-memory cases genuinely exercise both prototypes.

   **Fix:** Distinguish device-buffer allocation refusal from prototype execution refusal in the claim and test comments. Retain the direct prototype assertions.

2. **The unchanged-output checks are weaker than the claim.** `research/claims/CLM-CUDA-PROTO-PARITY.yaml:27–29`, `foundation/prototypes/conformance/tests/parity_test.cc:244–259,267–285`.

   Each group of refusals shares an initially zero output and checks it only after the entire group. An implementation that clears the output on rejection would pass. An earlier erroneous write subsequently restored by another rejection would also escape detection.

   **Fix:** Initialize the output with distinct nonzero sentinels and compare it with its original contents immediately after each rejected call, including each invalid step. Apply the same pattern at lines 304–313 for consistency.

## Remaining review

- **ADR 0012 item 7:** Both prototypes implement the specified mathematics through public foundation interfaces. A uses `LinearCombination` on shifted subviews. B uses `ParallelFor` with an `IMCE_HOST_DEVICE` lambda and correct periodic indexing. Neither introduces vendor-specific code.
- **Numerical cases:** Both ADR oracles are independent and correct. The additional departure points reduce modulo four to `[0.5, 2, 1.25, 1.25]`, giving the stated `[1, 4, 2.5, 2.5]`. The successful paths preserve buffer lifetime through `Fence` and explicit copy-back. The CUDA comparison checks actual bit patterns.
- **Configuration:** The generated header carries the declared spaces, oracles, absolute tolerance and Boolean flag. The requested entries are type-checked, the JSON is a configuration dependency, and both CUDA registrations use the same test source and carry the GPU label.
- **Scope and invariants:** The committed changes stay within the node's outputs and bookkeeping. No existing test was weakened. The declared spaces and parity flag satisfy the applicable overlap requirements.

## Non-blocking

`foundation/prototypes/conformance/upper/prototypes.h:55–77` should document that the gather output must be disjoint from its input values. An in-place gather can overwrite values needed by later host iterations or race on the device. All stated numerical cases use separate buffers.

Source-only review of `a08c242863d7`. No configuration, compilation or test execution performed.

VERDICT: return
