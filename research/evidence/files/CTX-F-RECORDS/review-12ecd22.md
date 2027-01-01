SUBJECT: 3010e08ef333d0b5de27ace063ef9b304e4b53a23831f214207dc5959aaac661

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State | Assessment |
|---|---|---|
| Previous — begin-digest timing | Open, non-blocking | The earlier records still lack independently verifiable begin timestamps. |
| F1 — 1 MiB stack bound | New, blocking | The test establishes only successful execution on a 2 MiB stack. |
| F2 — maximum observed nesting | New, blocking | The stated maximum of 10 contradicts the new records test. |
| F3 — applicator coverage | New, blocking | The public header promises broader coverage than the test provides. |

## Blocking findings

**F1 — `research/claims/CLM-RECORDS-INTERFACE.yaml:16`, `foundation/records/include/imce/foundation/records/schema.h:64`, `foundation/records/tests/schema_test.cc:190`.** The claim states that the limit bounds recursive validator stack use to 1 MiB. The test allocates 2 MiB and checks successful validation without measuring stack consumption. A chain consuming 1.5 MiB could pass every assertion while violating the claim. The reported `$ref` measurements establish no upper bound for other applicators.

**Fix:** Describe 1 MiB as a design target and limit the guarantee to the tested 2 MiB stack, or enforce the claimed 1 MiB bound with an appropriate check.

**F2 — `research/claims/CLM-RECORDS-INTERFACE.yaml:23–25`, `foundation/records/include/imce/foundation/records/schema.h:70–72`.** Both state that the deepest nesting reached by the records and engine tests is 10 applications. `NestingLimitFitsTheStackBudget` at `foundation/records/tests/schema_test.cc:212–234` deliberately reaches 256. The statement is false for the current test suite.

**Fix:** Restrict the observation explicitly to validations of shipped schemas and specification files, excluding synthetic stress cases. Identify the measurement basis or remove the exact maximum.

**F3 — `foundation/records/include/imce/foundation/records/schema.h:65–66`, `foundation/records/tests/schema_test.cc:144–153`.** The header says the stack test covers each applicator keyword. The table omits `contains` and `additionalProperties`, both of which recursively apply schemas (`schema.cc:717–725,749–763`). The empty `then` branch also does not exercise deep recursion through `then` or `else`. A stack regression specific to `contains` could escape the test.

**Fix:** Enumerate the eight tested paths in the header, matching the interface claim, or extend the test to cover the remaining recursive paths.

## Chain arithmetic

The eight implemented chains have the correct nesting depths. `Validator::Apply` increments depth once per application, and `Valid` copies the current depth into its probe (`schema.cc:430–440,453–461`).

| Path | 256 applications | 257 applications |
|---|---:|---:|
| `$ref` | 2 + 254 | 2 + 255 |
| `allOf`, `anyOf`, `oneOf`, `if`, `properties`, `items` | 2 + 127 × 2 | 2 + 1 + 127 × 2 |
| Double `not` | 2 + 2 + 84 × 3 | 2 + 85 × 3 |

The `then` application follows the completed condition probe and does not increase peak nesting. The depth guard rejects application 257, and the test checks the exact status and message for each over-limit chain and the cycle.

## Other checks

A1 and A2 retain their existing independent reference and interface checks. No existing test was weakened. Commit `69a85be` stays within the node's outputs and claim records. No new layer or engine-invariant violation was found.

The replacement CPU and device evidence rounds and claim repointing remain deferred to phase 2 as instructed. I have not counted their absence as a defect.

Read-only review. No configuration, compilation or tests were run.

VERDICT: return
