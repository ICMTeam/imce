SUBJECT: 1df64c3848dacc8236d5679c586bfb6ea26c745dee9cee1ba9143f8584587e6c

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

All seven round‑4 findings are fixed in `5d6655f..ab65828`. The earlier fixes remain intact. The checks support A1–A3 and the current claim wording. I found one non-blocking diagnostic regression.

1. **Evidence coverage.** `EVD-REFA-MUTATION-4` names both `benchmarks/references/A` and `research/interfaces/ref-A.json`. Every cited passing result names every input of the claim citing it. I verified the source hashes, tested-input hashes, claim specifications, and CTX-OS prerequisite manifest. A1 and A2 cite only `EVD-REFA-CHECK-5`. A3 also cites `EVD-REFA-MUTATION-4` and `EVD-REFA-DIGEST-5`.
2. **Table agreement.** All 12 stored cells are checked against the computation at relative `1e-12`. Each of the eight matching estimator cases is checked against both values. Moving a cell and its estimator effectivity in opposite directions by `8e-13` each kept both within tolerance of the computation and correctly failed their direct comparison.
3. **Interface fields.** Adding `"extra": null` failed `A3-interface`. The comparison checks the complete field set and JSON types apart from the separately verified directory digest.
4. **Method metadata.** Contradicting backward Euler’s explicit flag and Heun–Euler’s embedded order failed `A3-method-updates` after successful regeneration. The check compares the full declarations, including stability and embedded use.
5. **Counterexample wording.** Exactly one row has the claimed ID, and exactly one has the specified method, ε, step pair, and sampled-maximum observation. The revised claim accurately distinguishes the peaks in the documented block from the difference, fine error, and estimate in the estimator row.
6. **Boundary mutation.** Regeneration exited `0` before the perturbation. Forcing it to exit `1` made the harness reject the case even when the subsequent check reported the expected failure.
7. **Fine-error mutation.** Changing only the stored `2N` error failed `A3-estimator-split`. Removing just the comparison with that error in memory made this check pass, confirming that the mutation exercises the intended assertion.

The reference run passed all 21 checks and reproduced the recorded report byte for byte. I independently reproduced all 576 observation pairs, both counterexample values, all 12 table entries at the documented precision, and both endpoint errors. I checked the recorded baseline and all 42 mutation outcomes, and selectively replayed six mutations in memory. Their exit codes and failed-check lists matched the record. The non-finite diagnostic parsed as strict JSON. Repository validation passed, the diff stayed within the node’s outputs and records, and the working tree remained clean.

**Non-blocking diagnostic regression.** With an empty stored table row, the estimator lookup raises `IndexError`. The command correctly exits `1`, but its report replaces the specific A2 failure with a generic `check-raised` attributed to A3. A bounds-checked lookup would preserve the A2 diagnostic. Both downstream interface comparisons remain pending on their partner files. [reference_a.py:663](<repo>/benchmarks/references/A/reference_a.py:663)

VERDICT: accept
