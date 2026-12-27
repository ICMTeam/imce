SUBJECT: 4161dfc390b0aec468ca7ab2657b7d6e01df48960177589f2881cc8e83b73cbd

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
| F70. Historical dependency reconstruction omits versions introduced by merge commits | **Open — blocking. The direct merge case is fixed, but reachable history can still be pruned.** |
| F71. The merge regression does not exercise historical tested-input compatibility after the dependency edit | **New — blocking** |

## Blocking findings

### F70. Reachable dependency versions can still disappear from historical reconstruction

**Locations** — `tools/imce_os/history.py:87–119`, `tools/imce_os/ops.py:229–245`, `research/claims/CLM-OS-REFUSALS.yaml:120–125`, `docs/OS.md:114–117`.

Adding `-m` repairs the original example in which the merge resolution remains visible in the path's simplified history. It does not ensure enumeration of every relevant version reachable from HEAD.

The command still performs a path-limited `git log` using Git's default history simplification. When a merge has the same dependency file as one parent, Git can follow only that parent and omit the other parent's history. The `-m` option enables merge diffs. The separate `--full-history` option controls traversal of otherwise omitted parents.

I checked this distinction against the installed Git 2.53.0 manual's history-simplification section.

**Failing scenario**

1. Start with a dependency record containing providers for CTX-CORE and CTX-TIME.
2. On a side branch, create the merge resolution used by the new regression. Its dependency blob `D` occurs in neither parent.
3. Record an accepting review and results for CTX-CORE against `D`.
4. On the main branch, change only CTX-TIME's providers, producing a different dependency blob `E`.
5. Merge the reviewed side branch into main, keeping main's dependency file `E` and incorporating the side branch's other changes and records.
6. The final merge is identical to its main parent for `docs/dependencies.json`. Git's default path simplification can omit the side branch entirely.
7. `D` is reachable from HEAD, and its CTX-CORE view equals the current view. Nevertheless, `history.versions(..., merges=True)` does not supply `D`, so `_plain_dependency_digests` cannot reconstruct its digest.

The same omission affects an ordinary dependency-file commit on such a side branch. All three compatibility routes use this enumeration.

This contradicts the revised claim that every qualifying version in HEAD's history counts. It requires an ordinary full checkout and reachable commits.

**Fix.** Request full history together with merge diffs for dependency-record enumeration. Retain the HEAD restriction. Extend the regression with a subsequent merge whose dependency file equals its first parent's file and whose second parent contains the unique reviewed version. Check compatibility after that merge and rejection after a relevant provider edit.

### F71. The merge regression does not establish historical tested-input compatibility

**Locations** — `tests/os/test_decisions_2026_12_27.py:224–255`, `tools/imce_os/ops.py:1123–1134,1145–1169,1203–1218`, `research/claims/CLM-OS-REFUSALS.yaml:120–125`.

The fixture writes historical plain hashes into both the evidence records and the claim seal. It calls `seal_claim` at line 235, while the dependency file still has exactly the recorded ordinary hash.

After the unrelated provider edit, the assertions examine review blockers, claim staleness and context health. The claim-staleness calculation compares the recorded **seal** against current content. For the passing evidence in this fixture, it checks the specification and named-path coverage without comparing the evidence's individual tested digests against current content.

There is no failed result requiring the separate resolution check. The fixture therefore does not exercise the historical tested-digest comparison in `seal_claim` after the edit.

**Failing scenario**

A regression that changes the tested-input comparison at `ops.py:1133` to require either the current ordinary digest or the current per-node digest, while leaving seal freshness and review reconstruction intact, would still pass this fixture:

1. Initial sealing succeeds because the ordinary digest still matches.
2. After an unrelated provider edit, the historical seal and review continue to count.
3. All the fixture's positive assertions succeed.
4. Attempting to seal a claim against the historical passing result now incorrectly fails.
5. The fixture's negative assertions after the relevant provider edit also succeed.

The revised claim explicitly includes a result's tested inputs alongside seals and both subject formulas. The regression establishes the latter behaviors but misses this distinct operation.

**Fix.** Exercise sealing against the historical passing result after the unrelated provider edit and require success. After changing CTX-CORE's own provider, require refusal identifying the changed tested input. Preserve the existing historical-seal assertions, using a separate fixture or performing those assertions before resealing.

## Verification of the previous blockers

### F69 — fixed

`tools/imce_os/ops.py:442–470` now constructs the ordinary and qualifying exported-page variants before substituting the qualifying dependency digests into each variant.

The substitution uses the legacy material set, including paths contributed by cited non-review results. It preserves the structural-context calculation, result cutoff, output hashes and retirement exclusion.

`EarlierSubjectFormula` at `tests/os/test_decisions_2026_12_27.py:334–362` obtains the subject through the pinned earlier implementation. It exercises an unrelated provider change and a change to the reviewed node's own provider. The expected legacy subject is independently established.

### F70 — partially repaired

The new fixture establishes that the reviewed merge blob differs from both parents. The implementation requests merge diffs and distinguishes the merge-enabled cache entries.

This covers the original direct merge-resolution example. The additional reachable-history case above remains unresolved.

## Acceptance and evidence

| Item | Assessment |
|---|---|
| A1 | Existing uncovered-module and plan-data refusal coverage remains intact. No validation behavior changed in this range. |
| A2 | Existing refusal coverage remains intact. The expanded historical compatibility claim has the implementation and regression gaps identified above. |
| A3 | The unchanged CI workflow retains the required triggers, draft exclusion, validation, OS suite, overlap checks and stale-claim reporting. |

The committed evidence in the requested range records the preceding implementation at `b09e268caad0`.

| Record | Recorded outcome |
|---|---|
| EVD-OS-VALIDATE-127 | Pass, 1,749 evidence records |
| EVD-OS-TESTS-127 | Pass, 407 tests in 167.209 seconds |
| EVD-OS-REVIEW-128 | Return |

The previous report's SHA-256 matches its evidence record. Its subject and verdict agree with the record. The three committed run-log additions also agree with the corresponding records.

These records establish the preceding round's outcomes. They do not establish a passing test round for `2802c41e62f5`. I have not treated the pending round as a failure.

## Scope and invariants

The requested range contains two commits and ten changed paths. Four paths belong to CTX-OS's declared outputs. The remaining six are its own claim, evidence, report and run-log records.

The existing compatibility test has been expanded. The repository-level regression now checks review diagnostics and stale claims across the affected glued contexts, with four explicitly required contexts. I found no removed or loosened existing refusal assertion.

The change introduces no engine implementation, dependency, layer, vendor API or engine-invariant changes.

## Non-blocking observations

- `tools/imce_os/history.py:42,99` still annotates `_CACHE` with a three-component key. The implementation now uses four components, including the Boolean merge option. The annotation should be updated.
- The strengthened repository regression addresses the previous observation concerning an empty examined set and returned reviews.
- The previous qualifications concerning indirect path spellings and production queue configuration remain applicable.

I read `AGENTS.md` and `docs/OS.md`, ran the requested brief command, confirmed the supplied subject and HEAD, and inspected the committed diff, commit messages, relevant implementation, tests, historical helpers, CI workflow and evidence. I did not build the project, run CTest or execute the OS test suite.

VERDICT: return
