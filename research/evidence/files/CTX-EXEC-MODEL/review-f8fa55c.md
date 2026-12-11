SUBJECT: 6b2897ce97af9ea2a0cb1d1d114afe86f42651e3e4d958d95ece79baf096349e

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**Item 1 is fixed.** REVIEW-3 is unchanged. For REVIEW-8, I recomputed all five tested-input hashes, all three claim specifications, the prerequisite manifest binding and the review subject from `d8432d5`. They match the record. The distinct report’s hash and return verdict also match, and the run log identifies the historical checkout. [REVIEW-8](<repo>/research/evidence/EVD-EXEC-REVIEW-8.yaml:6) · [Run log](<repo>/research/runs/2026-12.jsonl:810)

**Item 3 remains open.** The bare heading, two-space indentation, fenced heading before the real section and rewrapped item 3 all produced the expected results. Two ordinary edits inside the Decision section still break the mutants. In both cases the edited ADR passes the interface checker before mutation.

1. **The mutant can change a numbered example instead of the accepted rule.** I placed a fenced three-step build example (`1. Configure`, `2. Build`, `3. Test`) immediately below the Decision heading. `semicolon_heading` changed the example to `3. Optionally, Test` and left the CPU-only rule intact. Both the heading-only control and the mutant were accepted. Locate the item markers outside fences during the same physical-line scan that locates the heading, and use the real item 3 offset for insertion. [check_interface_mutant.cmake:176](<repo>/foundation/prototypes/adr0012/check_interface_mutant.cmake:176)

2. **A fenced command in item 3 breaks the fenced-history fixtures.** I added a three-space-indented `sh` block containing `cmake --preset cpu-debug` immediately after item 3’s CI sentence. `fenced_history` and `indented_history` copied that block into their own backtick fences. The copied closing fence ended the generated example early, and the checker reported `ADR item 1 not found` through `ADR item 3 not found`. Both tests require `rule item 3 differs`. Build the example from the unfenced text of items 1–3, preserving the original ADR body separately. [Item copy, line 191](<repo>/foundation/prototypes/adr0012/check_interface_mutant.cmake:191) · [Fence construction, line 217](<repo>/foundation/prototypes/adr0012/check_interface_mutant.cmake:217)

`CLM-EXEC-PROTOTYPE` and `CLM-EXEC-ADR` stand on the prior review, subject to round 3 CPU and device evidence. The committed JSON satisfies A3, but the mutant-test portion of `CLM-EXEC-INTERFACE` remains blocked by the two reproductions above. The previously noted `##  Decision` and `## Decision ##` spellings remain non-blocking later-node cases.

I ran the ADR checks in memory and modified no files. I did not independently rerun the reported 181-test suite or the device build.

VERDICT: return
