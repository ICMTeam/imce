SUBJECT: 7010ace8ad6acc5a06c5b3a8390f1130d97f8ddf159c22f1d9ccf33b87adb653

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State |
|---|---|
| F1. Historical manifest integrity | Fixed |
| F2. Legacy structural comparison | Fixed |
| F3. Legacy directory exports | Fixed |
| F4. Premature gate latches | Fixed under the previous scope |
| F5. Historical cover identity | Fixed |
| F6. Untracked files through links | Fixed under the narrowed claim |
| F7. Legacy reviews after reruns | Fixed under the narrowed claim |
| F8. Integration evidence freshness | Fixed |
| F9. Independent compatibility expectations | Fixed |
| F10. Bookkeeping performance check | Fixed |
| F11. Export views discard extension content | Fixed |
| F12. Export views conceal missing inputs | Fixed |
| F13. Legacy subject reconstruction truncates valid candidates | Fixed |
| F14. Integration freshness tests conflate rejection reasons | Fixed for the claimed refusal behavior |
| F15. Review-subject regression coverage | Fixed |
| F16. Excluded files affect the digest through tracked links | Fixed |
| F17. Legacy reviews authorize unreviewed failure retirements | Fixed |
| F18. Invalid named successor accepted alongside an ordinary rerun | Fixed |
| F19. Incorrect count of affected contexts | Fixed by appended clarification |
| F20. Autodev runner shutdown | Fixed |
| F21. Clone-equivalence tests bypass affected health calculation | Fixed |
| F22. Runner lock scoped to a queue directory | Fixed under the documented production configuration |
| F23. Interrupted commands overlap retries | Fixed under the narrowed claim |
| F24. Distinct queued executions resolve the same failure | Fixed |
| F25. Release history accepts clone-local revision names | Fixed |
| F26. Ledger accepts malformed content | Fixed for the reported cases |
| F27. Retry records interrupted output | Fixed |
| F28. Unreachable annotated tag authorizes release history | Fixed |
| F29. Ledger accepts invalid repository paths | Fixed |
| F30. Cross-home runner submissions | Fixed |
| F31. Tag-object ledger entry authorizes historical review | Fixed |
| F32. Cross-home result discovery coverage | Fixed |
| F33. Unencodable commit crashes ledger handling | Fixed |
| F34. Conflicting duplicate ledger entries become usable | Fixed |
| F35. Malformed repeated ledger keys survive regeneration | Fixed |
| F36. Disproved ledger entries survive regeneration | Fixed |
| F37. Valid project-file edit invalidates CTX-OS claims | Fixed under the ownership qualification |
| F38. Context references bind plan data | Fixed under the narrowed contract |
| F39. Tested symbolic links bind plan data | Fixed by refusal at seal |
| F40. Export views bind plan data through linked parents | Fixed for declared exports |
| F41. Non-normal plan-data seal keys | Fixed |
| F42. Export route-binding regression | Withdrawn. The second lead decision excludes indirect spellings. |
| F43. Intermediate links conceal plan-data references | Fixed |
| F44. Absolute plan-data references escape refusal | Fixed |
| F45. Validation accepts linked exports | Fixed |
| F46. Prohibited default exports | Fixed |
| F47. Seal-key validation falls short of refusal rule | Fixed |
| F48. Export normal-form regression coverage | Fixed for declared exports |
| F49. Recording and sealing refusal coverage weakened | Fixed |
| F50. Positive control no longer exercises sealing | Fixed |
| F51. Declared-input sealing refusal coverage | Fixed |
| F52. Legacy-source exception accepts newly malformed records | Fixed |
| F53. Deletable output enters material input hashes | Fixed for both reported scenarios |
| F54. Queue output escapes its required directory | Fixed for the reported scenarios |
| F55. Recording accepts tracked raw output | Fixed |
| F56. Decision documents authorize whole-tree gates | Fixed |
| F57. Moved fixtures weaken exclusion regressions | Fixed |
| F58. Raw-output independence coverage | Fixed for the reported scenarios |
| F59. Gate-output directory accepted as a source | Fixed |
| F60. Overlap checks depend on deletable raw output | Fixed under the link-free operand contract |
| F61. Raw-output export test declares no export | Fixed |
| F62. Link regression omits link-text sensitivity | Fixed |
| F63. Unsupported overlap operand and missing digest control | Fixed |
| F64. Existing dependency-file reviews cease to count | Fixed for the reported version-2 subjects |
| F65. Missing providers list accepted | Fixed |
| F66. Dependency validation reads raw output through a link | Fixed |
| F67. Intermediate-counterexample prompt coverage | Fixed |
| F68. Unknown provider consumers accepted as known prefixes | Fixed |
| F69. Earlier review subjects lose dependency compatibility | Fixed |
| F70. Merge-introduced dependency versions omitted | Fixed under the narrowed history contract |
| F71. Merge regression omits historical tested-input compatibility | Fixed |
| F72. Git cleanliness does not establish tested-byte equality | Fixed |
| F73. Remote results bind different specifications or prerequisites | Fixed |
| F74. Remote commands change their own tested inputs | Fixed at the runner boundary |
| F75. Missing final newline loses command status | Fixed |
| F76. Parallelism omission contradicts claim | Fixed by revised contract and omission test |
| F77. Runner-failure expectations derived from implementation | Fixed |
| F78. PATH and parallelism coverage | Fixed |
| F79. Refusal regressions omit execution checks | Fixed for local refusals |
| F80. Dependency copy changes active cache outside lock | Fixed for the reported scenarios |
| F81. Runner launch failures escape failure protocol | Fixed for the reported launch errors |
| F82. Closing status indistinguishable from command output | Fixed |
| F83. Digest-mismatch tests omit execution checks | Fixed |
| F84. Failing-copy regression coverage | Fixed |
| F85. Diagnostic decoding escapes the 255 protocol | Fixed |
| F86. Existing positive and log assertions removed | Fixed |
| F87. Unstartable-copy regression coverage | Fixed |
| **F88. Round 141 records lack the required runner provenance** | **Open — blocking** |

## Blocking finding

### F88. Round 141 records lack the required runner provenance

**Locations**

- `research/evidence/EVD-OS-VALIDATE-141.yaml:3–14`
- `research/evidence/EVD-OS-TESTS-141.yaml:3–12`
- `docs/OS.md:426–456`
- `research/runs/CTX-OS.jsonl:172`

The lead decision of 2026-12-27 requires recorded test rounds to execute through the remote runner. Both new records are explicitly `type: test`.

I inspected both available raw files and independently verified their sizes and SHA-256 digests against the committed records.

| Record | Bytes | Observed content |
|---|---:|---|
| EVD-OS-VALIDATE-141 | 78 | Only the validation summary |
| EVD-OS-TESTS-141 | 62,074 | Unittest output ending with 433 tests and OK |

Neither file contains the runner's opening digest, host and commit header, or closing status and digest confirmation.

The committed implementation makes those distinctions observable.

- `tools/imce_os/remote.py:274–275` writes the opening commit and input digest.
- `tools/imce_os/remote.py:203–205` emits the remote header.
- `tools/imce_os/remote.py:313–318` checks the closing status and writes the digest confirmation.
- The alternative multi-lane queue also writes mandatory metadata at `tools/imce_os/queue.py:409–425`, and `queue.py:294–299` copies the resulting output intact.

The pinned files contain neither protocol's framing. Their exact bytes therefore cannot be the intact successful logs produced by either documented execution path.

**Failing scenario.** A direct execution of the two commands produces passing output that `evidence add` can record, despite lacking the prescribed runner's execution and input-equality checks. The present records exhibit that discrepancy. The successful unittest summary establishes the observed test outcome, but the records do not establish the required execution provenance.

This is an evidence defect independent of the correctness of section 3.4. The repository's explicit remote-execution decision provides no exception for CTX-OS's Python tests or validation.

**Fix.** Preserve both records. Produce fresh validation and suite results through the prescribed runner, retaining its complete output and recording the corresponding begin digests. Follow the environment-naming requirement in `docs/OS.md:454–455` for claims supported by those runs. If the lead intends a local exception for operating-system checks, record that decision and reconcile the execution contract before relying on such results.

## PLAN.md and reference handling

The substantive plan change is sound under the supplied lead decision.

`docs/PLAN.md:133–142` explicitly supersedes the migration timing of section 3.3, establishes agreement through exact conversion or comparison, and schedules migration before the layer's gate.

I independently compared the bytes of section 3.3 before and after the insertion. They are identical.

The reference reader at `tools/imce_os/ops.py:1851–1878` terminates a section at the next heading of equal or higher rank. The new level-three heading therefore ends section 3.3 at precisely the intended boundary. Its generated slug matches the five newly declared references.

The downstream paths use that same extraction behavior.

| Reader | Assessment |
|---|---|
| `ops.py:301–313` | Existing section 3.3 reference hashes remain unchanged. |
| `model.py:1277–1284,1348` | The new reference resolves correctly during validation. |
| `ops.py:1946` | Context briefs can include the new section independently. |
| `tests/capabilities/check_capabilities.py:88–111` | The unchanged section 3.3 capability table remains readable. |

There are 89 section 3.3 references and five section 3.4 references in the committed contexts. The five revised contexts retain their original section 3.3 references.

I found no operating-system check whose interpretation of the committed PLAN.md is broken by this insertion.

## Acceptance and claims

| Item | Assessment |
|---|---|
| A1 — CLM-OS-VALID | The validation output reports success with 145 contexts, 9 covers, 22 overlaps, 115 claims, 1,841 evidence records and 33 modules. Existing refusal coverage remains intact. F88 prevents accepting the new evidence as compliant. |
| A2 — CLM-OS-REFUSALS | The raw suite reports 433 tests in 211.364 seconds, OK. The five required refusal scenarios remain covered. F88 applies to the recorded run. |
| A3 — CLM-OS-CI | Supported. The workflow, its tested digest and the milestone-trigger regression remain unchanged. |

The five A2 scenarios remain independently exercised in `tests/os/test_imce_os.py`, including the uncovered-module fixture at line 233, self-review at line 474, incompatible overlap at line 522, changed-output staleness at line 537 and oversized brief at line 2651.

The plan-data refusal fixtures in `tests/os/test_plan_data.py:166–283` remain unchanged.

The CI workflow retains the required triggers, draft exclusion, full-history checkout, validation, OS suite, overlap checks and stale-claim reporting. Its trigger expectations remain independently specified at `tests/os/test_imce_os.py:2839–2861`.

I compared the parsed claim records against `fbe06b7dec7e`. All three statements, acceptance mappings and declared inputs are unchanged. The differences concern lifecycle, evidence citations and sealing.

The new PLAN.md digest is `b3548904b3ce651f13a3e1e2cdfa5d1256464c08304dcf22b6d78c91b103f442`. Both round 141 records bind it and name the requested review subject. The previous seals still bind the earlier PLAN.md, as expected during re-verification.

## Scope and previous findings

The requested range includes the previous CTX-OS integration, intervening independently integrated nodes and generated status changes. The current repair itself consists of `370bdfc` and `4b0803d`.

The repair changes PLAN.md, the five authorized acceptance clauses and references, lifecycle and run records, and round 141 evidence. CTX-OS and CTX-SCOPE-2 are reopened. The latter's re-verification remains separate work.

Across the full incremental range, there are no changes to `tools/`, `tests/os`, `docs/OS.md` or the CI workflows. No existing test assertion or independent expectation was weakened. The previous findings retain their dispositions.

The current repair introduces no engine implementation, dependency, layer violation or numerical change. The numeric-domain exceptions do not affect this review.

## Non-blocking observations

- `research/contexts/CTX-K-NONLINEAR.yaml:23–24` uses an ambiguous pronoun following “Scalar bracketing root finders.” Naming the generalised Newton implementation explicitly would make the intended comparison clearer.
- The round 141 suite contains temporary-directory cleanup warnings. The affected test completed successfully.
- The earlier concurrency-fixture and parallelism-documentation observations remain unchanged.

I read `AGENTS.md` first, read `docs/OS.md`, generated the requested brief, confirmed HEAD `4b0803d43359` and the supplied subject, and inspected the committed incremental changes, relevant tests, implementation, workflow, records and available raw logs. I wrote none of this node. I did not build the project, run CTest or execute the OS suite.

The return is solely for F88. I found no blocking defect in the per-layer migration decision or its Markdown and context-reference implementation.

VERDICT: return
