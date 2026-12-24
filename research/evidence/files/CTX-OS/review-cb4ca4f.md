SUBJECT: b53fd5165512476da1f82f131e4e1f1062243deb192b16e1ab50309c9b02bc84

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
| F16. Excluded files affect the digest through tracked links | Fixed in production, regression coverage weakened in F57 |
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
| F52. Legacy-source exception accepts newly malformed records | **Open, new** |
| F53. Deletable raw output can enter material input hashes | **Open, new** |
| F54. Queue output can escape its required directory | **Open, new** |
| F55. Recording accepts tracked raw output | **Open, new** |
| F56. Decision documents can authorize whole-tree gates | **Open, new** |
| F57. Moved fixtures weaken existing exclusion regressions | **Open, new** |
| F58. Raw-output independence tests do not establish the full claimed behavior | **Open, new** |

## Blocking findings

### F52. Legacy-source exception accepts newly malformed records

`tools/imce_os/model.py:205–216,1367–1387`  
`tests/os/test_raw_output.py:167–203,247–258`  
`research/claims/CLM-OS-REFUSALS.yaml:92–98`

Validation distinguishes legacy records solely by their source directory. Any raw result naming `research/evidence/files/...` escapes the size and excerpt requirements. A missing file there also escapes the source-integrity check.

**Failing scenario:** Take a newly recorded test result, change its source path to `research/evidence/files/CTX-CORE/never-existed.log`, remove `size` and `excerpt` and retain its valid SHA-256. Validation accepts the source as an earlier result without establishing that it existed before migration.

The legacy fixture itself demonstrates the problem. It transforms a newly created record into the earlier form without changing its recording time or establishing historical provenance.

Validation also accepts `.imce-evidence` itself as a raw source path when supplied with otherwise valid metadata, because `is_under` includes equality. Recording explicitly refuses that case.

**Fix:** Restrict the legacy exception to identifiable pre-migration records and their original source bindings. A committed migration inventory keyed by evidence ID, source path and digest would suffice. Require normal-form, strict descendant paths for new sources and add negative validation cases for the bypasses.

A timestamp cutoff at the decision event alone would be incorrect. Four existing CTX-F-RANDOM raw records were recorded after that event and before migration.

### F53. Deletable raw output can enter material input hashes

`tools/imce_os/model.py:300–333,521–565,616–657`  
`tools/imce_os/ops.py:610–628,732–741,921–944,975–1009`

The new exclusion removes raw sources from the evidence-source traversal. It does not exclude raw output from ordinary input hashing.

`SKIP_ROOTS` applies to the non-checkout directory traversal. Named files are hashed directly, and links encountered in node content still follow their targets.

**Failing scenario:** Record a passing result with `core` and an existing `.imce-evidence/CTX-CORE/previous.log` as tested paths. The latter is a normal repository-relative path, is outside the bookkeeping exclusion and is accepted as a tested input. Seal the claim, then delete the raw output. The tested hash changes to verified absence and the seal becomes stale.

A second scenario requires no explicitly named raw input. A tracked `core/result` link pointing to `../.imce-evidence/CTX-CORE/previous.log` contributes the raw target's content to the hash of `core`. Changing or deleting the log changes the node's material content and run digest.

Both contradict the stated guarantee that raw output may be deleted at any time without changing the checks' answers.

**Fix:** Reserve the raw-output tree from claim inputs, tested inputs, references and other material bindings. Exclude routes into that tree from node and run hashes, including links inside otherwise valid directories. Add regressions for direct names, linked targets and deletion after sealing and gluing.

### F54. Queue output can escape its required directory

`tools/imce_os/queue.py:266–276`  
`tests/os/test_queue.py:310–325`

`queue.result` checks the spelling of the destination and whether the final component already exists. It follows existing symbolic links in parent directories when creating and writing the destination.

**Failing scenario:** Make `.imce-evidence/CTX-CORE` a symbolic link to `../core`. Request a finished result with `--save .imce-evidence/CTX-CORE/queue-1.log`. The path passes the prefix and normal-form checks. The output is written into `core/queue-1.log`, outside the ignored tree.

The later refusal by `evidence add` cannot undo the write.

The queue also performs no Git-ignore check before saving.

**Fix:** Reject linked destination components, verify the destination's containment and Git-ignore status before writing, and create the file exclusively. Add tests for a linked parent pointing into tracked content and a checkout whose ignore rule is absent. Assert that neither case creates a file.

### F55. Recording accepts tracked raw output

`tools/imce_os/ops.py:692–717`  
`tests/os/test_raw_output.py:152–164`

The check uses `git check-ignore --no-index`. That option deliberately disregards whether Git already tracks the file.

**Failing scenario:** Force-add `.imce-evidence/CTX-CORE/out.log` to the index in a checkout with the committed ignore rule. The ignore-pattern check still succeeds. `evidence add` accepts that file as raw output even though its bytes will enter the repository.

The repository regression named `test_the_repository_ignores_raw_output_and_tracks_none` checks the ignore pattern and inventories tracked files under `research/evidence/files`. It never inventories tracked files under `.imce-evidence`.

A tracked raw file also enters the checkout's whole-tree digest.

**Fix:** Check the Git index separately and refuse tracked raw sources. Extend the repository regression to require an empty tracked-file inventory under `.imce-evidence`. Include a force-added fixture demonstrating refusal.

### F56. Decision documents can authorize whole-tree gates

`tools/imce_os/model.py:169–171,1376–1387`  
`tools/imce_os/ops.py:649–654,704–728,1476–1482,1548–1556`

The new distinction between documents and raw results is incomplete at the gate boundary.

Recording rejects `review` as a gate result but permits `decision`. Decisions follow the tracked-document branch and retain the legacy gate-directory allowance in validation. Gate selection and latching count every type except `review`.

**Failing scenario:** With a sound cover, save a decision document under `research/evidence/files/gates/decision.md`. Supply it to `evidence add` as a passing `decision` with the gate's current begin token and no supported claims. The record can acquire current cover membership and satisfy `gate_latch`.

The document needs no raw-output size or excerpt. It can therefore stand in for the required whole-tree run.

**Fix:** Exclude both document types from whole-tree recording, validation and gate selection. Add a negative case using a valid decision document, a current begin token and a sound cover. Verify that no receipt is created and that the gate remains unlatched.

### F57. Moved fixtures weaken existing exclusion regressions

`tests/os/test_imce_os.py:1466–1471,1885–1891,1924–1929,2109–2118`  
`tests/os/test_repair.py:38–43,832–847`  
`tests/os/test_imce_os.py:103–106`

Several existing tests now modify a file outside the path or link they purport to exercise.

| Test location | Lost condition |
|---|---|
| `test_imce_os.py:1466–1471` | `examples/results` still points to `../research`, but the added file is under `.imce-evidence`. The directory link never reaches it. |
| `test_imce_os.py:1885–1891` | The run hashes `research`, while the new file is outside `research`. |
| `test_imce_os.py:1924–1929` | `catalog/research` still points to `../research`, while the added result is outside that target. |
| `test_imce_os.py:2109–2118` | The receipt exception is exercised with an ignored file that ordinary Git status already omits. |
| `test_repair.py:832–847` | The purported tracked excluded target is ignored by the fixture's new `.gitignore`. `git add -A` leaves it untracked. |

**Failing scenario:** Remove the special exclusion for tracked gate receipts behind links while retaining ordinary ignored-file handling. The replacement tests can continue to pass because they no longer create the relevant tracked target or reach it through the tested link.

The production whole-tree link handling remains unchanged. The regression coverage that previously protected it has weakened.

**Fix:** Retain the original receipt and bookkeeping cases using tracked reports or legacy receipt fixtures where appropriate. Add separate raw-output cases with links that actually reach the raw-output tree. Verify the fixture's tracked state explicitly before asserting whole-tree digest behavior.

### F58. Raw-output independence tests do not establish the full claimed behavior

`tests/os/test_raw_output.py:208–238,260–266`  
`research/claims/CLM-OS-REFUSALS.yaml:95–98`

The claim says the tests show that deleting **or changing** raw output changes no answer of validation, glue, status, next, gates or sealing.

The deletion test compares multiple answers, but its status assertion checks only whether the rendered page contains `CTX-CORE`. The changed-output test checks only validation and context health. The legacy deletion test merely checks that `cover_report` returns a non-`None` value.

**Failing scenario:** A regression that changes a gate's reported pass state, the scheduler's answer or the rendered progress totals only when a raw file is present with different bytes can satisfy the changed-output assertions. A status page that lists `CTX-CORE` as unsound can satisfy the deletion assertion.

**Fix:** Capture the relevant answers from fresh states before and after each mutation, including the complete status rendering with a fixed date, gate outcome, scheduler result and persisted seal. Exercise both successful gluing and resealing with changed and deleted output. For legacy deletion, establish a passing gate before removal and require it to remain passed, or narrow that test's stated coverage.

## Confirmed repairs and migration integrity

I read the third lead decision before assessing the implementation. I also ran the requested brief command. Its review subject matches the requested digest and HEAD is `cb4ca4f82ab4a4f72d9232aa8a72bb3da3b5163a`.

I independently inventoried the committed evidence records and compared their named sources with the migration's changed paths, without inspecting the deleted logs' content.

| Check | Result |
|---|---:|
| Distinct raw source paths in existing records | 1,153 |
| Deleted paths in the repair | 1,153 |
| Difference between those sets | 0 |
| Distinct review and decision source paths | 426 |
| Tracked files remaining under `research/evidence/files` | 426 |
| Missing or unexpected retained documents | 0 |
| Retained document SHA-256 mismatches | 0 |
| Tracked files currently under `.imce-evidence` | 0 |

The committed migration itself preserves the intended documents and removes precisely the identified raw outputs.

The new excerpt tests independently calculate SHA-256 and size from fixture bytes. The expected excerpt content, line limit, width limit and path substitutions are independently specified.

The legacy compatibility fixtures continue to use the frozen earlier tool for their expectations. Their conversion to the earlier source layout is appropriate for reconstructing earlier fingerprints and subjects.

The F50 and F51 positive sealing and declared-input refusal assertions remain intact. The changes to their raw result paths preserve those assertions.

## Numeric domain and fetch timeout

The numeric-domain section contains the requested precision bounds, finite-input qualification, acceptance override, constant-cost refusals, array precondition, memory-safety requirement and backward-stability rule.

I independently compared the committed binding-rules section against `3c83b231f473`. Its bytes are unchanged. The generated brief includes the numeric domain, and the review prompt applies the new qualification to nodes started after the decision.

Both fetch sites in `tools/autodev.sh` now use the bounded helper. The new tests inspect the script and exercise a simulated hung fetch with an independently specified timeout and release-check outcome.

## Acceptance and evidence

| Item | Assessment |
|---|---|
| A1 | Existing baseline-module and plan-data refusal coverage remains intact. Current committed validation evidence is pending. |
| A2 | Return. F52–F58 identify weaker checks or regression coverage than the revised claim states. |
| A3 | The unchanged CI workflow retains the required triggers, draft exclusion, validation, OS suite, overlaps and stale-claim reporting. |
| Third lead decision, raw output | Migration inventory passes. The recording, validation, isolation and regression defects above remain. |
| Third lead decision, numeric domain | Pass on inspection. |
| Fetch timeout | Pass under the documented positive timeout configuration. |

At the requested commit, the three CTX-OS claims are proposed. Their earlier citations remain, including `EVD-OS-TESTS-105` and `EVD-OS-REVIEW-106`. The new implementation has no committed test-round record in this subject.

An uncommitted `EVD-OS-VALIDATE-107.yaml` and associated run-log update were present during review. I excluded them from the committed evidence assessment. Pending re-verification is consistent with the active lifecycle and is separate from the blocking findings.

## Scope and invariants

I inspected the requested commit range and its commit messages. It includes the earlier CTX-F-SPARSE integration, CTX-F-RANDOM integration and generated status updates on main.

The repair itself, from `2214406` through `cb4ca4f`, changes CTX-OS outputs, its lifecycle and research records, its shared `.gitignore` entry and the raw source files explicitly authorized for removal by the lead decision.

I found no engine-layer change introduced by the repair, new third-party dependency or engine-invariant violation. The migration does not rewrite main history.

## Non-blocking observations

- The generated brief displays the numeric-domain heading twice. The section extractor already includes the heading, and `build_context` adds another.
- A configured `IMCE_FETCH_TIMEOUT=0` disables GNU `timeout`'s duration limit. Validating that the configured duration is positive would make the operational guarantee clearer.
- The example CLI help for tracked sources mentions review reports but omits decision documents.
- The migration documentation should distinguish records existing at migration from records made before the decision's exact timestamp, given the four intervening CTX-F-RANDOM records.

I conducted this review independently and read-only. I did not build the project, run CTest or execute the OS test suite.

VERDICT: return
