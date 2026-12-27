SUBJECT: b0b3ca36fda85e2bf6c4095a22012b4085977c604d09d3a3abbffd8d82ea8519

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
| F69. Earlier review subjects still lose dependency compatibility | **New — blocking** |
| F70. Historical dependency reconstruction omits versions introduced by merge commits | **New — blocking** |

## Blocking findings

### F69. Earlier review subjects still lose dependency compatibility

**Locations** — `tools/imce_os/ops.py:393–412,428–456,1025–1035`, `research/claims/CLM-OS-REFUSALS.yaml:119–123`, `tests/os/test_decisions_2026_12_27.py:167–213`.

The revised claim covers a review subject made before the decision that holds the plain hash of a committed dependency file. The reconstruction added in this round handles version-2 subjects only.

The earlier, pre-2026-12-23 subject formula also hashes the dependency file plainly. I checked the historical implementation at `29a22dbd6f8c` and the existing independent reconstruction fixture at `tests/os/test_repair.py:129–136,514–548`.

That formula includes paths supplied by cited non-review results as well as declared claim inputs. `_legacy_subject` reconstructs those paths using their current ordinary hashes. Its historical substitution applies only to paths belonging to an exporting owner. The shared dependency file has no such owner.

**Failing scenario**

1. Use the existing legacy fixture with a committed dependency record containing providers for CTX-CORE and CTX-TIME.
2. Give CTX-CORE a cited result testing `core` and `docs/dependencies.json`. Construct the accepting subject with the pre-repair tool and establish that the node is sound.
3. Commit a change confined to CTX-TIME's provider.
4. The recorded dependency hash still qualifies through `tested_matches`. The reconstructed legacy subject nevertheless contains the changed whole-file hash.
5. The decisive review ceases to count, although the reviewed node's dependency view is unchanged.

Declaring the dependency file explicitly does not cure this case. The additional candidates constructed at lines 397–402 use the version-2 formula, which cannot reproduce the earlier subject containing structural context and results.

The new regression independently writes out a version-2 expectation. It does not exercise this earlier formula.

**Fix.** Extend `_legacy_subject` to consider qualifying historical plain dependency digests whenever the dependency record occurs in its material set. Preserve the existing structural-context, result-cutoff, exported-page and retirement restrictions. Add a regression using the pinned pre-repair implementation, with both an unrelated provider edit and an edit affecting the reviewed node.

### F70. Historical dependency reconstruction omits versions introduced by merge commits

**Locations** — `tools/imce_os/ops.py:229–243,397–402`, `tools/imce_os/history.py:87–117`, `research/claims/CLM-OS-REFUSALS.yaml:119–123`.

The new reconstruction obtains historical candidates through `history.versions`. That function uses a path-limited `git log --raw` without requesting merge diffs. Git's default merge-diff behavior omits the raw file-change records of merge commits. The reader collects blobs exclusively from those raw records.

Consequently, a dependency file created by resolving a merge conflict can be present in a commit reachable from HEAD and absent from the reconstruction candidates.

**Failing scenario**

1. Two branches independently add different providers to the dependency file.
2. Resolve their merge by retaining both providers. The merged file has a new blob present in neither parent.
3. Record a pre-decision version-2 review and results on that merged version.
4. Commit a later change affecting only another consumer's provider.
5. The current plain hash differs from the recorded hash. Neither parent contains the merged blob, and `history.versions` does not collect the merge's raw file change.
6. `_plain_dependency_digests` cannot supply the qualifying historical digest. The earlier review and results lose compatibility despite their unchanged per-node view.

This uses an ordinary full Git checkout and reachable commits. It requires no unreachable objects, abbreviated revision names or unsupported path spellings.

The existing regression creates a linear history, so it cannot detect the omission.

**Fix.** Enumerate the relevant file versions across reachable history with merge changes included. Preserve the existing restriction to the history of HEAD. Add a fixture whose relevant dependency blob first occurs in a merge resolution, followed by an unrelated provider edit and a relevant provider edit. Check both tested-input compatibility and decisive review acceptance.

## Verification of the five previous blockers

| Finding | Assessment |
|---|---|
| F64 | The repair supplies ordinary dependency digests to the version-2 formula while preserving retirement declarations and all other subject components. The explicit-input regression exercises the previously missing route. |
| F65 | Current validation requires an explicit list-valued `providers` property. The missing-property cases are covered. |
| F66 | Validation refuses file and parent symbolic links before reading dependency content. The regression checks valid, malformed and absent targets and a linked parent. |
| F67 | The regression constructs the actual prompt and checks the relationship between intermediate overflow or underflow and the non-blocking disposition, together with the scaled-evaluation qualification. |
| F68 | The extractor now follows the context-ID grammar and consumes consecutive hyphens and longer identifiers. The regression includes the reported unknown-prefix cases and a valid positive control. |

I also inspected the current blocker reports for CTX-DEPS, CTX-F-BLAS23 and CTX-F-FACTOR. None reports a missing independent accepting review of the current subject. Their remaining prerequisite blockers are separate from F64.

## Acceptance and evidence

| Item | Assessment |
|---|---|
| A1 | Existing uncovered-module and plan-data refusal coverage remains intact. The dependency validation repairs address F65, F66 and F68. |
| A2 | Existing refusal coverage remains intact. The expanded historical compatibility claim has the two gaps described above. |
| A3 | The unchanged CI workflow retains the required triggers, draft exclusion, validation, OS suite, overlap checks and stale-claim reporting. |

The committed evidence in the requested range records the preceding implementation at `1bcd7cb54607`.

| Record | Recorded outcome |
|---|---|
| EVD-OS-VALIDATE-125 | Pass, 1,746 evidence records |
| EVD-OS-TESTS-125 | Pass, 404 tests in 139.176 seconds |
| EVD-OS-REVIEW-126 | Return |

The previous report's SHA-256 matches its evidence record. Its subject and verdict also agree with that record.

These records establish the preceding round's outcomes. They do not establish a passing test round for `b09e268caad0`. The brief correctly identifies the outstanding verification and sealing work.

## Scope and invariants

The requested range contains two commits and nine changed paths. Three paths belong to CTX-OS's declared outputs. The remaining six are its own claim, evidence, report and run-log records.

No existing refusal assertion was removed or loosened. The new provider-validation expectations and prompt wording are independently specified. The historical version-2 regression independently supplies the ordinary file digest and subject structure.

The change introduces no engine implementation, dependency, layer, vendor API or engine-invariant changes.

## Non-blocking observations

- The revised claim's reference to parsed content resolves the previous ambiguity concerning JSON formatting and object-key ordering.
- The repository compatibility regression checks the absence of a particular accepting-review diagnostic. It would be more robust to distinguish a returned review or an absent review explicitly and assert that at least one glued context was examined. The three intended contexts are present and exercised in the reviewed checkout.
- The qualifications from previous rounds concerning indirect spellings and production queue configuration remain applicable.

I read `AGENTS.md` and `docs/OS.md`, ran the requested brief command, confirmed the supplied subject and HEAD, and inspected the committed diff, commit messages, relevant historical implementations, tests, evidence and blocker reports. I did not build the project, run CTest or execute the OS test suite.

VERDICT: return
