SUBJECT: cd75c3b3fef167d157575af0244af2f7e65d22cd3b02092544b9a6f048b387c9

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Stored reference allowance understates actual error | Fixed | The checker recomputes errors from stored amplitudes, checks equality and tolerance, and verifies their maximum. The new `5e-14` mutation fails `allowance`. |
| 2. Specification checks omit benchmark definitions | Fixed | Both benchmark sections now receive recursive, typed field comparisons. The formula and sampling mutations fail their respective specification checks. |

## New blocking findings

1. **The allowance check can associate a stored amplitude with the wrong ε.** `benchmarks/references/D/reference_d.py:443–445,669–680` permits relative `1e-13` changes to stored ε but recomputes the error against the fresh reference at the original ε by row position.

   Change `expected.json:15` from ε `0.1` to `0.100000000000005`, leaving the amplitude and reference unchanged, and refresh the hashes. The ε comparison passes, and the allowance calculation remains unchanged. The amplitude's relative error at the newly tabulated ε is approximately `4e-14`, exceeding `2e-15`. This defeats A2's agreement requirement at every tabulated ε.

   Require exact binary64 equality between stored and freshly generated ε values before associating their references. Add a mutation that changes only ε within the recomputation tolerance.

2. **The expanded field-for-field claims exceed the specification checks.** `benchmarks/references/D/reference_d.py:64–103,490–498` compares `digits`, `d1` and `d2`, leaving the top-level `comment`, `sources` and additional keys unchecked. Both revised claims explicitly assert field-for-field equality of `cases.json`.

   For example, replace the D2 source in `cases.json:5` with an unrelated section and refresh the checksums and interface digest. Neither specification check detects it.

   Compare the complete object against an independently fixed specification and add a mutation for the source list, or narrow both claims to the three fields actually checked.

## Non-blocking observations

- The round-two check, mutation and digest records bind `a903e7761f75` and the requested subject. Their raw-output hashes and tested-input digests agree.
- The recorded runs reproduce both D1 errors, report maximum D2 relative error `8.061182208259788e-16`, and confirm the three new mutations trigger their required failures. The mutation report contains 23 mutations plus the unmodified control.
- Python's `.30e` format retains 31 significant digits. The claim's description of 30 stored digits could be clarified.
- The incremental diff stays within the node's outputs and research records. Existing mutation cases remain intact. No layer or engine invariant violation was found.
- Review was read-only. No project build or tests were run independently.

VERDICT: return
