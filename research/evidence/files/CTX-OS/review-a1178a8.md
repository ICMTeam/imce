SUBJECT: 2ae6ab646de218676dba58912ce22aecaa016f5608a2f67a4e9ff56a6e554d67

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State |
|---|---|
| F1. Historical manifest integrity | Fixed |
| F2. Legacy structural comparison | Fixed |
| F3. Legacy directory exports | Fixed |
| F4. Premature gate latches | Fixed under the previous finding's scope |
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
| F15. New review-subject behavior lacks the claimed regression coverage | Fixed |
| F16. Excluded files affect the digest through tracked links | Fixed |
| F17. Legacy reviews can authorize unreviewed failure retirements | Fixed |
| F18. An invalid named successor is accepted when an ordinary rerun exists | Fixed |
| F19. Incorrect count of affected contexts | Fixed by appended clarification |
| F20. Autodev cannot stop its runner on normal lane completion | Fixed |
| F21. Clone-equivalence tests bypass the affected node's health calculation | Fixed |
| F22. The runner lock is scoped to a queue directory | Fixed under the documented production configuration |
| F23. Interrupted commands can overlap their retries | Fixed under the narrowed claim |
| F24. Distinct queued executions can resolve the same recorded failure | Fixed |
| F25. Release history accepts clone-local revision names | Fixed |
| F26. Ledger validation accepts malformed content | Fixed for the previously reported cases |
| F27. A retry can record output from the interrupted attempt | Fixed |
| F28. An unreachable annotated tag object can authorize release history | Fixed |
| F29. Ledger validation accepts invalid repository paths | Fixed |
| F30. The machine-wide runner cannot service submissions from another home | Fixed |
| F31. A tag-object ledger entry can still authorize a historical review | Fixed |
| F32. The cross-home test does not establish that each home finds every result | Fixed |
| F33. An unencodable commit object crashes ledger validation and regeneration | Fixed |
| F34. Regeneration can turn conflicting duplicate ledger entries into usable evidence | Fixed |
| F35. Regeneration retains a repeated key when one occurrence is malformed | Fixed |
| F36. Regeneration retains a disproved entry and reports its objects missing | Fixed |
| F37. A valid project-file edit can still invalidate CTX-OS claims | Fixed under the existing ownership qualification |
| F38. Context references can bind plan data through claim specifications | Fixed under the narrowed reference contract |
| F39. Tested symbolic links can bind plan data through their targets | Fixed by refusal at seal |
| F40. Export views can bind plan data through linked parents | Fixed for declared exports by refusal |
| F41. Validation overlooks non-normal plan-data seal keys | Fixed |
| F42. The export regression does not establish route binding | Withdrawn. The second lead decision excludes indirect spellings. |
| F43. Intermediate links can conceal a plan-data reference | Fixed by link refusal |
| F44. Absolute plan-data references escape evidence and seal refusal | Fixed |
| F45. Validation accepts exports through symbolic links | Fixed |
| F46. Validation overlooks prohibited default exports | Fixed |
| F47. Seal-key validation falls short of the lead's refusal rule | Fixed |
| F48. The required export normal-form refusal lacks regression coverage | Fixed for declared exports |
| F49. The rewritten tests weaken the claimed recording and sealing refusal coverage | Fixed |
| F50. The revised positive control no longer exercises sealing | Fixed |
| F51. Declared-input sealing refusal lacks the coverage asserted by the revised claim | Fixed |
| F52. Legacy-source exception accepts newly malformed records | Fixed |
| F53. Deletable raw output can enter material input hashes | Fixed for both reported scenarios |
| F54. Queue output can escape its required directory | Fixed for the reported scenarios |
| F55. Recording accepts tracked raw output | Fixed |
| F56. Decision documents can authorize whole-tree gates | Fixed |
| F57. Moved fixtures weaken existing exclusion regressions | Fixed |
| F58. Raw-output independence tests do not establish the full claimed behavior | Fixed for the previous scenarios |
| F59. Validation accepts the gate-output directory as a source | Fixed |
| F60. Overlap checks can depend directly on deletable raw output | Fixed under the revised link-free operand contract |
| F61. The raw-output export refusal test never declares an export | Fixed |
| F62. The link regression establishes target independence without establishing that link text counts | Fixed |
| F63. The overlap regression uses an unsupported operand for `file_exists` and lacks an independent digest control | Fixed |
| F64. Existing dependency-file reviews cease to count | Fixed for the reported version-2 subjects |
| F65. Validation accepts a dependency record without a providers list | Fixed |
| F66. Dependency validation can read deletable raw output through a link | Fixed |
| F67. The intermediate-counterexample regression does not establish the claimed prompt behavior | Fixed |
| F68. Provider consumer parsing can accept unknown context IDs as known prefixes | Fixed |
| F69. Earlier review subjects still lose dependency compatibility | Fixed |
| F70. Historical dependency reconstruction omits versions introduced by merge commits | Fixed under the explicitly narrowed history contract |
| F71. The merge regression does not exercise historical tested-input compatibility after the dependency edit | Fixed |

**New findings:** None blocking.

## Verification of the previous blockers

### F70 — fixed under the narrowed contract

**Locations** — `docs/OS.md:114–120`, `research/claims/CLM-OS-REFUSALS.yaml:120–130`, `tools/imce_os/history.py:87–119`, `tools/imce_os/ops.py:229–246`.

The revised operating rule and claim explicitly limit historical dependency reconstruction to versions enumerated by Git's path-limited log of HEAD with merge diffs and default history simplification. The run log records the narrowing decision at `research/runs/CTX-OS.jsonl:164`.

The implementation uses the specified traversal, including `-m`, with an explicit HEAD restriction. `_plain_dependency_digests` considers the returned blobs and retains ordinary digests whose per-context view matches the current view.

The regression at `tests/os/test_decisions_2026_12_27.py:177–208` independently establishes that the reviewed merge resolution differs from both parents. Its subsequent compatibility checks require the historical version to remain usable after the dependency file changes.

The previous counterexample depends on a later merge pruning the relevant side branch. The revised claim expressly excludes that history. I also confirmed that both `origin/main` and the reviewed HEAD have zero reachable merge commits in this checkout.

The implementation still has the documented limitation. The revised claim accurately describes it, and the existing direct merge-resolution regression remains intact. No acceptance item independently requires reconstruction of pruned side branches.

### F71 — fixed

**Locations** — `tests/os/test_decisions_2026_12_27.py:225–264`, `tools/imce_os/ops.py:1123–1144`.

Both the linear and merge fixtures now exercise the historical tested-input comparison directly.

1. The fixture derives the historical ordinary digest independently using `hashlib.sha256` and writes it into the cited passing evidence.
2. It establishes that the unrelated provider edit changes the ordinary digest while preserving review validity, historical seal freshness and context health.
3. After changing CTX-CORE's own provider, it requires `seal_claim` to raise `StateError` identifying `docs/dependencies.json` and `EVD-CORE-TEST-1`.
4. It restores the unrelated provider edit, seals against the same historical passing result and requires the claim to remain fresh.

The pre-existing historical-seal assertions execute before resealing, preserving their coverage.

The regression described in the previous review, in which sealing accepts only current ordinary or per-node digests, would now fail at the final positive sealing operation. Conversely, accepting the changed relevant provider would fail the negative assertion.

The new assertions exercise the intended comparison and distinguish its refusal from an unrelated sealing failure.

## Acceptance and evidence

| Item | Assessment |
|---|---|
| A1 | Existing uncovered-module and plan-data refusal coverage remains intact. This range changes no validation behavior. |
| A2 | Existing refusal coverage remains intact. The historical dependency compatibility claim now matches the documented traversal, and the added assertions cover the previously missing sealing operation. |
| A3 | The unchanged CI workflow retains the required triggers, draft exclusion, validation, OS suite, overlap checks and stale-claim reporting. |

The committed evidence in this range records the preceding implementation at `2802c41e62f5`.

| Record | Recorded outcome |
|---|---|
| EVD-OS-VALIDATE-129 | Pass, 1,752 evidence records |
| EVD-OS-TESTS-129 | Pass, 409 tests in 183.689 seconds |
| EVD-OS-REVIEW-130 | Return |

The previous report's SHA-256 matches its evidence record. Its subject and verdict agree with that record. The three evidence events and the narrowing decision are present in the appended run log.

These results establish the preceding round's outcomes. The reviewed range contains no completed test round for `a1178a8803b6`. The new round must still supply current evidence before sealing and gluing. I have not treated that pending work as a review failure.

## Scope and invariants

The requested range contains two commits and ten changed paths. Four paths belong to CTX-OS's declared outputs. The remaining six are its own claim, evidence, report and run-log records.

The implementation changes are confined to a cache type annotation and a docstring. The test changes add assertions without removing or loosening existing checks. The documentation and claim changes consistently delimit the supported history traversal.

No engine implementation, dependency, layer, vendor API or engine-invariant changes appear in the range.

## Non-blocking observations

- `tools/imce_os/history.py:88–91` still describes `versions` as returning every committed version in HEAD's history. Its generic docstring would be more accurate if it mentioned default history simplification, consistently with the revised dependency-specific documentation.
- The previous cache annotation observation is resolved at `tools/imce_os/history.py:42`.
- The previously established qualifications concerning indirect path spellings and production queue configuration remain applicable.

I read `AGENTS.md` and `docs/OS.md`, ran the requested brief command, confirmed the supplied subject and HEAD, and inspected the committed diff, commit messages, relevant implementation, tests, workflow and evidence. I did not build the project, run CTest or execute the OS test suite.

VERDICT: accept
