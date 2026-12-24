SUBJECT: 39cdbf4420947c9ed00318722ccf1daf2d21ad4159716b59959662fbbe2f6b52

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
| F16. Excluded files affect the digest through tracked links | Fixed, including the restored regression in F57 |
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
| F52. Legacy-source exception accepts newly malformed records | Fixed for the legacy exception and raw root. See F59 for the gate directory. |
| F53. Deletable raw output can enter material input hashes | **Open, partially fixed** |
| F54. Queue output can escape its required directory | Fixed for the reported scenarios |
| F55. Recording accepts tracked raw output | Fixed |
| F56. Decision documents can authorize whole-tree gates | Fixed |
| F57. Moved fixtures weaken existing exclusion regressions | Fixed |
| F58. Raw-output independence tests do not establish the full claimed behavior | **Open, partially fixed** |
| F59. Validation accepts the gate-output directory as a source | **Open, new** |
| F60. Overlap checks can depend directly on deletable raw output | **Open, new** |
| F61. The raw-output export refusal test never declares an export | **Open, new** |
| F62. The link regression establishes target independence without establishing that link text counts | **Open, new** |

## Blocking findings

### F53. Deletable raw output can still enter material hashes

`tools/imce_os/model.py:575–620,1243–1253,1266–1268`  
`tools/imce_os/ops.py:58–69,281–288,610–628`  
`tests/os/test_raw_output.py:317–345`

The direct tested-input refusal and the ordinary link-to-log case are repaired. Two remaining routes contradict the raw-output independence guarantee.

**Failing scenario 1 — a link traverses the deletable directory.** Create `core/result` pointing to `../.imce-evidence/../core/api.json`, with both the raw directory and `core/api.json` present.

The final resolved target is `core/api.json`. The new check at `model.py:595` therefore falls through to `os.stat(item)` and hashes the resolved content. Delete `.imce-evidence/`. The same link is now untraversable, and its digest changes to include `ENOENT`.

This is an otherwise ordinary `core` input containing a link. Neither the tested path nor the declared claim input needs an indirect spelling. The run digest, review subject and sealed input can change solely because the permitted deletion removed an intermediate directory.

The existing `_route_enters` helper already handles this distinction for excluded outputs. The raw-output exclusion checks only the final resolved target.

**Failing scenario 2 — a non-exported output names raw output.** Give a context outputs `[core, .imce-evidence/CTX-CORE/previous.log]` and explicit exports `[core]`.

The output path passes the normal-form and shared-path checks. The export check examines only `core`. The review subject hashes every output through `owned_hash`, which hashes an explicitly named regular file directly. Changing or deleting the log therefore changes the review subject. The output-existence check also changes its answer.

**Fix:** Apply the existing route-entry exclusion to `RAW_OUTPUT` in all relevant link-hashing modes. Refuse raw-output paths among all context outputs, including outputs omitted from explicit exports. Add regressions covering the intermediate-directory route and the non-exported output, including deletion after sealing and gluing for the link case.

### F58. The deletion regression lost its successful glue case

`tests/os/test_raw_output.py:260–282`  
`tests/os/test_imce_os.py:185–221`  
`research/claims/CLM-OS-REFUSALS.yaml:99–101`

The expanded before-and-after comparisons are a substantial improvement. They now cover complete status rendering, gate answers, scheduling, health, stale claims, digests and persisted input hashes.

However, the previous deletion test delivered CTX-TIME, removed the raw directory again, and then glued CTX-TIME. The replacement helper delivers CTX-TIME, **rewrites** its raw output, and glues it. Both callers use this same helper.

**Failing scenario:** Introduce a regression in glue that requires the node's own raw source to exist but ignores its bytes. The deletion test removes CTX-CORE's output, then `deliver` creates CTX-TIME's output before `glue`. Both new tests can pass despite the regression.

The successful glue after removal of the node's own raw output was an existing assertion. Its replacement weakens coverage under binding rule 3.

**Fix:** Parameterize the helper by mutation. After delivering CTX-TIME, remove the entire raw directory in the deletion case and change its files in the mutation case. Assert the intended source state immediately before each successful glue and retain the subsequent health check.

### F59. Validation accepts the gate-output directory as a source

`tools/imce_os/model.py:1435–1439,1448–1453`  
`tools/imce_os/ops.py:705–712`  
`tests/os/test_raw_output.py:146–152,204–211`

Recording correctly requires a strict descendant of `.imce-evidence/gates/` for a whole-tree result. Validation requires a strict descendant of `.imce-evidence/` but then uses inclusive `is_under` for the gate-specific directory.

**Failing scenario:** Take a valid current gate record and replace its source path with `.imce-evidence/gates`, retaining the digest, size and excerpt.

The path is a normal strict descendant of `.imce-evidence`. It also satisfies `is_under(path, ".imce-evidence/gates")` by equality. Raw-source verification deliberately does not read the file, so no remaining check establishes that the path names a result below the gate directory.

The recorder would refuse this same path. The revised claim says validation refuses a record without the required form.

**Fix:** Use the same strict-descendant predicate for the gate-specific directory in recording and validation. Add a negative validation fixture using the directory itself, alongside a valid source below it.

### F60. Overlap checks can depend directly on deletable raw output

`tools/imce_os/model.py:1515–1528`  
`tools/imce_os/ops.py:824–843,855–875,1332–1339,1597–1614`

The new reservation covers claim inputs, references, effective exports and seal keys. Overlap operands remain unrestricted.

**Failing scenario:** In the two-context fixture, add a required overlap check of type `file_exists` naming `.imce-evidence/CTX-CORE/tests-1.json`. Deliver and glue CTX-CORE. With its result present, the additional overlap check passes. Delete the permitted raw directory before gluing CTX-TIME.

The check becomes pending, and `glue_blockers` refuses CTX-TIME because its partner is already glued. The required overlap also changes the cover's answer. The overlap definition passes structural validation throughout.

A `value_is` check on the fixture's JSON output similarly makes changing its bytes affect the answer.

This uses a direct, normal repository path and an existing supported check type. It conflicts with the lead decision that glue and gates must not need raw output.

**Fix:** Reject raw-output operands in overlap validation and evaluation. Cover the top-level `file` and `path` operands and nested `left.file` and `right.file` operands, including linked routes into the raw tree. Add negative fixtures for existence and content checks, with ordinary interface files as positive controls.

### F61. The raw-output export refusal test never declares an export

`tests/os/test_raw_output.py:304–315`  
`tools/imce_os/model.py:324–334`

The test is named `test_a_claim_input_reference_or_export_in_raw_output_is_refused`. It edits a claim input and then a context reference. Its last assertion checks that `path_problems(root, "core")` is empty.

It never edits `exports` or an output exported by default.

**Failing scenario:** Remove the raw-output refusal from effective-export validation while retaining the claim-input and reference checks. Every assertion in this new test still passes.

The production validator delegates effective export checks to `path_problems`, but this test does not establish its advertised behavior.

**Fix:** Add independent declared-export and default-export fixtures naming raw output. Require a diagnostic identifying the export and raw-output restriction. Restore a valid export and assert the corresponding diagnostic disappears.

### F62. The link regression does not establish that link text counts

`tests/os/test_raw_output.py:317–345`  
`research/claims/CLM-OS-REFUSALS.yaml:97–99`

The new test compares hashes before and after modifying and removing the target. It never changes the link text.

**Failing scenario:** Modify the raw-target branch of `_link_digest` to return a constant for every link into `.imce-evidence`. The new hash-equality assertions and the glued-node health test still pass. The hashes would no longer distinguish links pointing to different raw-output locations.

The restored whole-tree regression in `test_repair.py` does check retargeting. Its production path returns early under `tracked_only`, independently of the new raw-target branch.

**Fix:** Retarget `core/result` to a different raw-output path and require the affected run, tested-input and directory hashes to change. Using two targets with identical bytes, or two missing targets, isolates the effect of the link text.

## Confirmed repairs

### Migration inventory and evidence

I independently reconstructed the raw-source inventory from the evidence records present at `cb4ca4f`, using the committed evidence-file list and their unchanged contents.

| Check | Result |
|---|---:|
| Historical non-document records | 1,125 |
| Historical source entries | 1,157 |
| Distinct historical source paths | 1,153 |
| Inventory differences | 0 |
| Currently tracked paths under `.imce-evidence` | 0 |

The inventory exactly matches the historical record-to-source mappings, including their SHA-256 values. The previous report's 1,153 count concerned distinct paths. The 1,157 entries include repeated source bindings.

The new inventory lookup requires the evidence ID, source path and digest together. The unlisted legacy-source fixture and changed-inventory-digest fixture address the principal F52 bypass.

### Queue containment and tracked output

`tools/imce_os/queue.py:269–291` checks existing parent components, verifies ignore and index state, rechecks parent resolution, and uses exclusive creation.

`tests/os/test_queue.py:325–346` exercises a linked parent and a checkout without the ignore rule, verifies that neither writes the destination, and then demonstrates a successful save after restoring the rule.

The force-added fixture in `tests/os/test_raw_output.py:356–374` exercises recording and validation refusal, removes the index entry and demonstrates that recording succeeds afterward. The separate repository inventory assertion at lines 376–379 covers the previously omitted index check.

These address F54 and F55 in the reported environment.

### Document gates and exclusion regressions

Recording, validation, current-tree result selection and latch selection now exclude decision documents as well as reviews.

The new document-gate fixture uses a glued member and current begin token, checks refusal without a record, and checks latch and result selection after changing a receipt's type.

The five F57 fixtures again place their files inside the directories or link targets under examination. The tracked excluded-target fixture uses `research/evidence/files/gates/future.json`, which the fixture's ignore rule leaves available for `git add -A`.

The legacy deletion fixture now establishes a passing cover both before and after removing its output.

### Other changes

The generated brief contains the numeric-domain heading once. The binding-rules section is unchanged by this incremental commit.

The fetch timeout falls back to 120 seconds for zero and non-positive or malformed integer settings. The CLI help names both review and decision reports. The updated migration documentation describes the inventory and the intervening CTX-F-RANDOM records.

## Acceptance and evidence

| Item | Assessment |
|---|---|
| A1 | Existing baseline-module and plan-data refusal coverage remains intact. Current committed validation evidence is pending. |
| A2 | Return. F53 and F58–F62 leave checks or regression coverage weaker than the stated behavior. |
| A3 | The unchanged CI workflow retains the required triggers, draft exclusion, validation, OS suite, overlap checks and stale-claim reporting. |
| Third lead decision, raw output | Inventory and principal recording repairs confirmed. Material dependency and test-coverage defects remain. |
| Third lead decision, numeric domain | Pass on inspection. |
| Fetch timeout | Pass on inspection for the documented configuration. |

The three newly committed evidence records correctly identify `cb4ca4f82ab4a4f72d9232aa8a72bb3da3b5163a` and the previous subject. `EVD-OS-TESTS-108` records 373 tests passing, and `EVD-OS-REVIEW-109` records the return verdict. The committed review report's SHA-256 matches its evidence record.

These records concern the preceding implementation. All three CTX-OS claims remain proposed. The current uncommitted `EVD-OS-VALIDATE-110.yaml` and associated run-log update were excluded from the committed evidence assessment. Pending re-verification is consistent with the active lifecycle.

## Scope and invariants

The requested range contains one commit, `532aa60b89ba`, whose message describes the F52–F58 repairs. Its 17 changed paths fall within CTX-OS outputs and its own research records.

I found no engine-layer changes, new third-party dependencies, engine-invariant violations or edits to another node's evidence in this incremental range.

## Non-blocking observations

- The tracked receipt regression would be more explicit with a `git ls-files --error-unmatch` assertion immediately after committing the receipt. The restored location is sufficient under the fixture's current ignore rules.
- The migration inventory parser accepts empty entry lists and does not check the spelling of inventory IDs. The committed inventory itself is exact.
- `git diff --check` reports trailing spaces in the preserved previous review report. They are Markdown line breaks in a pinned historical document.

I read `AGENTS.md` and `docs/OS.md`, ran the requested brief command, and confirmed the subject and HEAD. I reviewed the committed incremental diff, commit message, tests and records independently and read-only. I did not build the project, run CTest or execute the OS test suite.

VERDICT: return
