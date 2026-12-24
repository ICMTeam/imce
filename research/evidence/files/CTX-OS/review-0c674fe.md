SUBJECT: 988ae987ee4b003cc3aeadf3886a983bd628fc392c029cf705cf220e91759c08

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State |
|---|---|
| F1. Historical manifest integrity | Fixed |
| F2. Legacy structural comparison | Fixed |
| F3. Legacy directory exports | Fixed |
| F4. Premature gate latches | Fixed |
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
| F37. A valid project-file edit can still invalidate CTX-OS claims | **Open, blocking** |
| F38. Context references can bind plan data through claim specifications | **Open, blocking** |
| F39. Tested symbolic links can bind plan data through their targets | **Open, blocking** |

## Blocking findings

### F37. A valid project-file edit can still invalidate CTX-OS claims

`tools/imce_os/ops.py:83–89,1020–1026`  
`tools/imce_os/model.py:768–771,1062–1064`  
`research/claims/CLM-OS-VALID.yaml:13`  
`research/evidence/EVD-OS-VALIDATE-98.yaml:28`  
`research/evidence/EVD-OS-TESTS-99.yaml:28`

The last lead decision at `research/runs/CTX-OS.jsonl:94` requires that a plan-data edit accepted by `validate` leave CTX-OS's claims fresh.

The implementation removes plan files from the tested directory contents, but the project file still controls which other files contribute to those hashes. `_not_owned_now` reads the current `shared_paths` on every fresh state.

**Failing scenario**

After sealing the proposed CTX-OS claims, append the following entry to `shared_paths` in `research/project.yaml`.

```yaml
- research/overlaps/OVL-AUDIT-RELEASE.yaml
```

No context declares that file or its enclosing directory as an output. The shared-path overlap validation therefore accepts this edit. The overlap file itself remains unchanged.

Both new results bind `research/overlaps`, and CLM-OS-VALID declares it directly. I independently calculated the directory digests from the committed files using the two exclusion sets.

| Exclusion set | SHA-256 |
|---|---|
| Committed project | `1f0f3cc425d3225277fa82a5b28c91f4bac740c5f03a0e6b7c9852a3d7068939` |
| With the additional shared path | `bc0cc5de30bd34d121c447047b34fe6fa012980fa4ae84c1b7b5b66817417b2e` |

The first matches both evidence records. The second makes the sealed claims stale through `claim_staleness`. This also changes the review subject because the directory is a declared input.

The date-change fixture at `tests/os/test_plan_data.py:73–76` does not exercise this dependency.

**Fix.** Prevent accepted plan-only changes from altering the effective ownership exclusions of CTX-OS's existing tested content. One approach is to reject ownership changes that would silently remove previously bound content from these checks, with an explicit migration path for intentional ownership changes. Preserve the existing shared-path and extension protections. Add a regression using an actual tested directory and an existing unowned file, checking validation, claim freshness, consumer health and scheduling.

### F38. Context references can bind plan data through claim specifications

`tools/imce_os/model.py:1080–1088,1196,1212–1216`  
`tools/imce_os/ops.py:228–255,963–969,1027–1031`  
`research/contexts/CTX-OS.yaml:30–34`

A1 requires validation to refuse research state in which a claim binds plan data. The new checks inspect declared inputs and sealed path keys. They overlook the independent binding through context references.

**Failing scenario**

Give a context with a claim over its own output the following reference.

```yaml
references:
- research/project.yaml
```

The file exists, and the reference has no section anchor. Context validation accepts it. The claim can declare and test only its ordinary output.

`reference_hashes` nevertheless reads the entire project file. `claim_spec` includes its digest, and passing evidence records that specification. Neither the new sealing check nor the verified-claim validation detects the binding because `research/project.yaml` is absent from the claim's material path keys.

A subsequent valid project-date edit changes the specification and makes the claim stale. The same mechanism works with a context manifest or cover file.

This contradicts both A1 and the new rule at `docs/OS.md:58–64`.

**Fix.** Reject plan-data references in context validation and prevent recording or sealing claims whose specifications would incorporate them. Apply the check to the file component before a section anchor and account for resolved paths. Keep the existing binding of legitimate reference documents. Add regressions for all three plan-data locations.

### F39. Tested symbolic links can bind plan data through their targets

`tools/imce_os/model.py:172–175,407–451,506–517`  
`tools/imce_os/ops.py:83–89,709–717,963–969`

`plan_data_paths` checks the spelling of a path. Unlike `bookkeeping_route`, it does not inspect the resolved target. Evidence may test links, and their hashes include the target content.

The exclusion added to `_not_owned_now` applies only when plan data lies lexically beneath the named path.

**Failing scenario**

In the existing fixture, create an ordinary output file and a link.

```text
core/api.json
core/plan -> ../research/project.yaml
```

Declare `core` as the claim input and record passing evidence testing `core`.

The declared input is a real directory, so the existing prohibition on declaring links does not apply. The plan-data exclusions computed for `core` are empty because `research/project.yaml` is outside `core`. The directory hash follows `core/plan` and incorporates the project file's bytes.

The claim seals with `core` as its material path. Validation finds no plan-data key. Changing only a valid project date subsequently changes the directory hash and makes the claim stale.

A result explicitly testing an alias of the project file alongside its ordinary declared input also escapes the new material-path check.

**Fix.** Apply plan-data exclusions to resolved link targets and routes in claim-owned hashing, including links inside otherwise ordinary directories. Refuse directly tested aliases that resolve into plan data when sealing or validating the binding. Preserve raw run and whole-tree digest behavior. Add regressions for a directory containing a link, a directly named link and a path behind a linked parent.

## Confirmed repairs and retained behavior

F19 is resolved by the appended clarification at `research/runs/CTX-OS.jsonl:93`. I independently counted 89 matching context manifests at `e9805c195a8d`, consistent with that clarification.

The incremental implementation leaves the previous history, queue, legacy-review, release-history and failure-retirement repairs intact. The existing OS test files are unchanged. The new test file adds coverage without removing prior assertions.

The following parts of the plan-data repair are correctly implemented for ordinary paths.

- Declared plan-data inputs are refused by validation and evidence recording.
- Sealing refuses directly named plan-data paths contributed by cited results.
- Validation refuses verified claims with directly named plan-data seal keys.
- Hashing `research` excludes the three plan-data locations while retaining ordinary interface content.
- The valid acceptance-text, cover-target and project-date edits in the fixture preserve both glued nodes' health.
- The corresponding invalid fixture edits produce independently specified validation diagnostics.

The three blocking findings concern additional ways the stated rules can fail.

## Evidence integrity

I independently reconstructed the requested review subject from the committed context, claim specifications, declared material and owned outputs. It matches the brief and both new evidence records.

I also independently recomputed the evidence source digests, tested-input hashes and supporting claim specifications.

| Evidence | Tested paths | Assessment |
|---|---:|---|
| EVD-OS-VALIDATE-98 | 26 | Match |
| EVD-OS-TESTS-99 | 29 | Match |
| EVD-OS-CI-11 | 1 | Match against unchanged workflow and specification |

The two new records identify `273f6ea04f014e3a1945cc9b0f4df1f75dc9919e`. The following commit changes evidence, citations and bookkeeping only.

The validation output reports 145 contexts, nine covers, 22 overlaps, 91 claims, 1,522 evidence records and 33 modules. I independently checked that all 33 baseline modules have a context assignment.

The completed suite reports **344 passing tests in 139.678 seconds**. All 333 previous test identities remain. The eleven additions are the new plan-data tests. I found no unexpected skip or weakened existing test.

The recorded CI result identifies a successful manual `research-state` run, and the workflow digest remains current.

## Acceptance

| Item | Assessment |
|---|---|
| A1 | **Return.** Recorded validation succeeded and baseline module coverage is established. F38 and F39 show accepted claim bindings to plan data. |
| A2 | Pass for the recorded suite and its explicitly demonstrated refusal cases. The new tests do not establish the full lead-decision requirement, as shown by F37–F39. |
| A3 | Pass. The unchanged workflow retains the required triggers, draft exclusion, validation, OS tests, overlap checks and stale-claim report. |
| Lead decision of 2026-12-24 | **Return.** F37 demonstrates that an accepted project-only edit can still reopen CTX-OS through its existing recorded material. |

## Scope and invariants

I reviewed the requested range `b3c3818b484c..0c674fea5307`, its commit messages, and the CTX-OS-specific changes in `cbf76be`, `273f6ea` and `0c674fe`. I excluded the unrelated foundation work and merged main changes from the node judgment as instructed.

The fourteen paths changed by those three commits belong to CTX-OS outputs or its own research records. The binding-rule export and coding standard remain unchanged. No engine-layer change, new dependency or engine-invariant violation is introduced.

The current lifecycle is active and all three claims are proposed. Consequently, the reported absence of other stale claims before sealing does not independently establish the required post-glue scheduling outcome.

## Non-blocking observations

- `tests/os/test_plan_data.py:112,164–170` obtains the prohibited path set from production `PLAN_DATA`. Independently spelling out all three expected paths would protect these assertions against accidental removal of a constant entry.
- `tests/os/test_plan_data.py:129` derives evidence identifiers from randomized Python hashes modulo 1,000. Distinct paths can collide, producing an unrelated evidence-recording refusal. Deterministic enumeration would remove this source of intermittent failures.
- The completed suite retains two temporary-directory cleanup warnings. Neither caused a recorded failure.

I conducted this review read-only. I did not build the project, run CTest or execute the OS test suite. The failing scenarios above follow from the committed code and independently calculated hashes.

VERDICT: return
