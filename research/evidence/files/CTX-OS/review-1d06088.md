SUBJECT: e1de6329a98b505867856d51ecc1c043626bd632a3d142c61362e1053ce99874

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
| F37. A valid project-file edit can still invalidate CTX-OS claims | Fixed under the documented ownership qualification |
| F38. Context references can bind plan data through claim specifications | **Open, blocking.** The reported spelling cases are repaired, but accepted reference mappings still bypass the check. |
| F39. Tested symbolic links can bind plan data through their targets | Fixed for the previously reported cases |
| F40. Export views can bind plan data through linked parents | Fixed for the reported regular-file case |
| F41. Validation overlooks non-normal plan-data seal keys | Fixed for verified claims |
| F42. The export regression does not establish route binding | **New, blocking** |
| F43. Intermediate links can conceal a plan-data reference | **New, blocking** |
| F44. Absolute plan-data references escape evidence and seal refusal | **New, blocking** |

## Blocking findings

### F38. Reference mappings still allow claims to bind plan data

`tools/imce_os/model.py:194–201,1110–1129`  
`tools/imce_os/ops.py:231–259,659–666,976–978`

The new normal-form checks repair the specific spellings reported in review 101. A separate disagreement between the reference validator and reader leaves the original acceptance failure open.

**Failing scenario**

Use the existing CTX-CORE fixture, with its ordinary `core` claim input, and specify its references as a YAML mapping.

```yaml
references:
  research/project.yaml: true
```

1. The context validator iterates the mapping's keys. The key is a normal repository path and its file exists.
2. `plan_data_references` returns an empty list because `references` is not a list.
3. No other context validation requires `references` to be a list.
4. Evidence recording and sealing use the same helper and therefore accept the reference.
5. `reference_hashes` iterates the mapping's keys, reads `research/project.yaml` and includes its contents in the claim specification.
6. A valid gate-date edit changes that specification and makes the claim stale through `ops.py:1033–1037`.

The brief reader also iterates the mapping's keys. This representation therefore survives the relevant readers and produces an actual plan-data binding.

**Fix.** Require references to be a list of strings consistently in validation, evidence recording and sealing. Use one shared parser for the reference file components consumed by those operations and by specification hashing. Add a mapping regression alongside the new path-spelling cases.

### F42. The export regression does not establish route binding

`tests/os/test_plan_data.py:223–243`  
`research/claims/CLM-OS-REFUSALS.yaml:78–80`  
`tools/imce_os/model.py:562–568`

The amended claim explicitly says the tests demonstrate that a path reached through a linked parent into plan data, including an export entry, binds its route.

The new test establishes three useful properties.

- Validation rejects the export.
- A project-date edit leaves the producer's exports and consumer's tested digest unchanged.
- Changing `core/api.json` changes the consumer's tested digest.

It never changes the route.

**Failing scenario**

Consider an implementation in which the new exclusion branch returns a constant digest for every excluded linked-parent target, discarding `lines[0]`.

Every assertion in the new test still passes. The project-date edit remains invisible and the separate API export still supplies the expected positive sensitivity.

The existing linked-parent test in `tests/os/test_imce_os.py:2030–2040` exercises ordinary files through `inputs_digest`, outside the new exclusion branch. The existing direct-link plan-data test changes link text inside an ordinary directory hash. Neither establishes the newly claimed export behavior.

This is a test weaker than its stated claim under the supplied blocking bar. The present implementation includes the resolved route in its digest, but the recorded suite does not establish that property for this branch.

**Fix.** Extend the export regression with two distinct excluded targets reached through the same export spelling. Keep their contents identical, retarget the linked parent, and assert that both the producer's export digest and the consumer's tested digest change. Keep the existing date-independence and API-sensitivity assertions.

### F43. Intermediate links can conceal a plan-data reference

`tools/imce_os/model.py:179–201,230–236,690–693,1110–1129`  
`tools/imce_os/ops.py:231–259`

`plan_data_paths` checks the normalized spelling and the final resolved destination. It does not check whether the resolution route traverses a plan-data file that is itself a symbolic link.

The loader accepts a symbolic link for `research/project.yaml` because `is_file()` follows it.

**Failing scenario**

Construct an otherwise valid fixture with the following files and links.

```text
core/api.json
core/plan -> ../research
research/project.yaml -> ../plans/first.yaml
plans/first.yaml
plans/second.yaml
```

Both project documents are valid and differ only in a gate date. Give CTX-CORE this ordinary list reference.

```yaml
references:
- core/plan/project.yaml
```

Keep the claim's declared and tested input as `core`.

1. The reference spelling is normal and outside the lexical plan-data paths.
2. Its final resolved destination is `plans/first.yaml`, also outside those paths.
3. Validation, evidence recording and sealing consequently miss the plan-data reference.
4. The unanchored reference reader follows the links and hashes the project document.
5. Retarget only `research/project.yaml` to `../plans/second.yaml`.

The project remains valid. No output, reference declaration, ownership or export declaration changes. The project's gate date changes and the claim specification changes with it.

The link route responsible for the change passes through the very plan-data file that A1 excludes. The implementation already recognizes the importance of intermediate routes in `_route_enters` at `model.py:406–430`, but the reference classification does not apply equivalent reasoning.

**Fix.** Reject paths whose resolution visits plan data, including intermediate symbolic links, or explicitly prohibit symbolic links at plan-data locations and enforce that restriction when loading and validating the research state. Add a regression that changes only the plan-data link while leaving the reference and both target documents in place.

### F44. Absolute plan-data references escape evidence and seal refusal

`tools/imce_os/model.py:179–201,824–826,1110–1113`  
`tools/imce_os/ops.py:231–242,659–666,976–978`  
`tools/imce_os/cli.py:123–153`  
`research/claims/CLM-OS-REFUSALS.yaml:74–78`

Validation now rejects absolute reference paths. The evidence and sealing operations do not enforce the same restriction.

**Failing scenario**

Use an absolute reference to the fixture's existing project file.

```yaml
references:
- /absolute/path/to/fixture/research/project.yaml
```

1. `_bad_path` rejects the reference during context validation.
2. `plan_data_paths` explicitly skips resolution for absolute names.
3. Normalizing the absolute name produces a path beginning with the fixture's parent directories, so the lexical comparison misses `research/project.yaml`.
4. `plan_data_references` returns no problem.
5. `reference_hashes` reads the absolute file because joining a `Path` with an absolute component discards the preceding root.
6. `add_evidence` and `seal_claim` consequently accept and bind that reference when the other evidence conditions hold.

The CLI does not supply the missing protection. `cmd_claim` directly invokes sealing, and `cmd_evidence` filters its post-recording validation diagnostics to those containing the evidence ID. A context-only diagnostic does not meet that filter.

This contradicts the amended refusal claim and the documented evidence-recording guarantee. The new tests cover redundant relative components and linked references exclusively.

**Fix.** Apply reference syntax validation before evidence recording and sealing, including absolute paths. Add regression cases for an absolute reference to the fixture's project file at all three boundaries. Ensure a refused recording leaves no evidence record and a refused seal writes no new hashes.

## Confirmed repairs

**F38, reported spellings.** The previous `./research/project.yaml`, redundant-separator and traversable-parent examples now receive both the relevant validation diagnostics and the evidence refusal. The linked reference and legitimate Markdown section controls are appropriate.

**F40.** The new linked-parent exclusion runs before regular-file hashing. The reported `core/plan/project.yaml` export is rejected by validation, and its resolved regular-file target contributes no project-file bytes to the export digest. The consumer still responds to a change in the separate API export. F42 concerns the additional route-binding assertion in the amended claim.

**F41.** Verified claims now undergo separate seal-key syntax and plan-data checks. The new regression exercises all three requested redundant-component forms and restores clean validation after removing the offending keys.

The earlier repairs remain intact within the incremental range, subject to the qualifications carried forward in the ledger.

## Evidence integrity

I independently reconstructed the review subject from the context, claim specifications, material inputs and owned outputs. It matches the requested digest, the generated brief and both new passing records.

I independently recomputed the supporting claim specifications, source hashes and tested-input hashes for the cited passing records.

| Evidence | Tested paths | Assessment |
|---|---:|---|
| EVD-OS-VALIDATE-100 | 23 | Match |
| EVD-OS-TESTS-101 | 26 | Match |
| EVD-OS-CI-11 | 1 | Match against the unchanged workflow and specification |

The recorded source hash for EVD-OS-REVIEW-101 also matches the committed previous report.

Both new passing records identify `72ae9a22b438cb32bd2dd64741d20118a879d199`. The following commit updates evidence citations, result files, records and run bookkeeping.

The validation result reports 145 contexts, nine covers, 22 overlaps, 91 claims, 1,528 evidence records and 33 modules. I independently checked that all 33 baseline modules have a context assignment.

The completed suite reports **353 passing tests in 295.507 seconds**. All 350 previous test identities remain, with three additions. The test diff contains additions only. I found no weakened existing assertion or unexpected skip.

The recorded manual CI result remains consistent with the committed workflow.

## Acceptance

| Item | Assessment |
|---|---|
| A1 | **Return.** Repository validation and baseline module coverage are established. F38 and F43 demonstrate accepted research states in which a claim binds plan data. |
| A2 | **Return for the amended refusal claim.** The recorded suite passed and retains the original refusal cases. F42 identifies an untested claimed property, and F44 contradicts the claimed recording and sealing refusal. |
| A3 | Pass. The unchanged workflow retains the required triggers, draft exclusion, validation, OS tests, overlap checks and stale-claim report. |
| Lead decision of 2026-12-24 | The ordinary valid-edit fixture exercises health, freshness and scheduling for both glued nodes. The current CTX-OS evidence avoids the previously identified direct plan-data bindings. The broader exclusion remains incomplete through F38 and F43. |

## Scope and invariants

I reviewed `0d97e92f1da9..1d0608894dea`, including both commit messages and the changes in `72ae9a2` and `1d06088`.

All twelve changed paths belong to CTX-OS outputs or its own research records. The exported binding rules and coding standard remain unchanged. I found no engine-layer change, new dependency or engine-invariant violation.

## Non-blocking observations

- The completed suite retains two temporary-directory cleanup warnings. Neither caused a recorded failure.
- Material seal-key syntax validation remains conditional on `status: verified`. Applying it whenever `input_hashes` is present would make the structural check consistent across lifecycle states.
- The CTX-OS-specific plan-data regression still checks declared inputs and outputs only. Extending it to inspect the tested paths of cited passing results would provide additional protection against recurrence of F37.

I conducted this review read-only. I did not build the project, run CTest or execute the OS test suite. The blocking scenarios follow from the committed implementation and fixture behavior.

VERDICT: return
