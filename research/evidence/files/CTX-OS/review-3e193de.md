SUBJECT: d0c4aba126957ff54f57d29a0917a18b3546debcebdf4c34d954f3d01a2ed83f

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
| F58. Raw-output independence tests do not establish the full claimed behavior | Fixed |
| F59. Validation accepts the gate-output directory as a source | Fixed |
| F60. Overlap checks can depend directly on deletable raw output | **Open, partially fixed** |
| F61. The raw-output export refusal test never declares an export | Fixed |
| F62. The link regression establishes target independence without establishing that link text counts | Fixed |
| F63. The overlap regression uses an unsupported operand for `file_exists` | **Open, partially fixed. Operand forms corrected, independent digest control outstanding.** |

## Blocking findings

### F60. A linked parent can still conceal entry into raw output

`tools/imce_os/model.py:218–241,565–589,1566–1570`  
`tools/imce_os/ops.py:840–843,878–879`  
`research/claims/CLM-OS-REFUSALS.yaml:100–109`

The repair handles the previously reported `core/route` example. The additional component walk, however, only tests symbolic links for entry into raw output. It skips ordinary directory components encountered after resolving a linked parent.

**Failing scenario**

Use the two-context fixture with matching `core/api.json` and `time/api.json` precision values. Create these links relative to the repository root.

```text
alias -> .
.imce-evidence/exit -> ../core/api.json
```

Add this required overlap check.

```yaml
- id: extra
  type: value_equal
  left: {file: time/api.json, pointer: /precision}
  right: {file: alias/.imce-evidence/exit, pointer: /precision}
```

The operand is a normal repository-relative path. Its route enters raw output and leaves again.

With the raw directory present, `raw_in_repository` proceeds as follows.

1. The spelling begins with `alias`, so the initial raw-output prefix check returns false.
2. `_resolved` produces `core/api.json`, outside raw output.
3. The component walk resolves `alias` to the repository root. `_route_enters` sees only its target `.`.
4. The next component is the ordinary `.imce-evidence` directory. The loop performs no exclusion check because that component is not a symbolic link.
5. The final component `exit` is a link. `_route_enters` begins at its parent and processes `..` immediately, leaving the raw directory without checking that starting location.
6. `raw_in_repository` returns false. Validation accepts the operand and `run_check` reads the matching interface and passes.

Delete `.imce-evidence/`, as expressly permitted by `docs/OS.md`. The same operand now resolves non-strictly to `.imce-evidence/exit`. The resolved-path check identifies raw output, validation refuses it, and `run_check` fails.

Thus deleting raw output changes both validation and overlap evaluation. It can also change the required overlap answer used by glue and the cover report.

This falls within the revised claim's explicit `right.file` case involving a linked route that enters raw output and leaves again. It requires neither an absolute operand nor a redundant repository-path spelling.

**Fix**

In the component walk, check every constructed repository-relative `here` against `RAW_OUTPUT` immediately after appending the component and before branching on `here.is_symlink()`. Retain the link-target route inspection for transitions occurring inside link text.

Add the linked-parent scenario above to the regression. Require the raw-output diagnostic and evaluation failure with the directory present and absent. Keep the existing direct link and intermediate-directory scenarios.

### F63. The new digest control derives its expectation from the implementation under test

`tests/os/test_raw_output.py:388–395,410–418`  
`tools/imce_os/ops.py:23–25,865–871`  
`tools/imce_os/model.py:656–663`  
`docs/OS.md`, binding rule 2

The revised fixtures now use valid `file_exists.file` and `digest_of.file`/`pointer`/`path` operands. The positive `digest_of` control still violates the independent-reference requirement.

The fixture populates the expected interface digest using:

```python
"digest": model.hash_path(self.fx.root, "time/api.json")
```

`ops.run_check` computes the actual digest using the same `hash_path` function imported from `model`.

**Failing scenario**

Suppose a regression changes the digest of ordinary JSON files so that `hash_path` returns the SHA-256 of their normalized JSON representation instead of their exact file bytes.

Both the fixture and the evaluator obtain the same incorrect digest. The new positive control passes despite the ordinary interface file containing the wrong reference digest.

There is also a separate weakness in the negative `digest_of` case. Its stored digest belongs to `time/api.json`, while the raw file contains different bytes. If the evaluator accidentally permits an existing raw `digest_of.path`, the ordinary digest comparison still returns `FAIL`. The assertion at line 411 accepts that failure without establishing that raw-output refusal caused it.

The existing independent digest test at `tests/os/test_imce_os.py:2618–2632` is useful, but it does not supply an independent expected value to this new regression or establish the refusal reason for the raw operand.

**Fix**

Calculate the control digest independently using the exact bytes of the ordinary interface file.

```python
digest = hashlib.sha256(
    (self.fx.root / "time/api.json").read_bytes()
).hexdigest()
```

For the negative `digest_of` fixture, use raw bytes whose independently calculated digest matches the declared digest, so an evaluator that incorrectly reads them would pass. Alternatively, assert the specific raw-output refusal detail returned by `run_check`, alongside `FAIL`. Applying both checks would make the intended distinction explicit.

The previous request for valid operand forms is satisfied. Its independent-reference requirement remains outstanding.

## Confirmed repairs

### Original F60 route

`tools/imce_os/model.py:230–240`  
`tools/imce_os/ops.py:840–843`  
`tests/os/test_raw_output.py:367,383–386,399–411`

The original link:

```text
core/route -> ../.imce-evidence/../core/api.json
```

is now caught by `_route_enters` while inspecting its target text, regardless of whether the raw directory exists.

The new early check in `run_check` also prevents a caller that bypasses structural validation from evaluating this prohibited operand. The regression exercises both entry points in both directory states.

The remaining F60 defect concerns the separate transition between a resolved linked parent and subsequent ordinary path components.

### Supported overlap operands

`tests/os/test_raw_output.py:368–418`

The revised cases correctly construct all six advertised operand scenarios.

| Scenario | Assessment |
|---|---|
| `file_exists.file` | Corrected |
| `digest_of.path` | Correct operand structure, F63 remains |
| `value_is.file` | Retained |
| `value_equal.left.file` | Retained |
| `value_equal.right.file` through a linked parent into raw output | Retained |
| `value_equal.right.file` through the original intermediate-directory route | Added |

The direct `file_exists` and `value_is` controls now demonstrate successful evaluation on ordinary interface files. Existing compatible-overlap and typed-equality tests continue to exercise successful `value_equal` evaluation.

## Acceptance and evidence

| Item | Assessment |
|---|---|
| A1 | Existing baseline-module and plan-data refusal coverage remains intact. |
| A2 | Return. F60 leaves a claimed raw-output dependency, and F63 leaves an independent-reference defect in the revised regression. |
| A3 | The unchanged CI workflow retains the required triggers, draft exclusion, validation, OS suite, overlap checks and stale-claim reporting. |
| Third lead decision, raw output | Original intermediate-directory example repaired. Linked-parent route independence remains incomplete. |
| Numeric domain and fetch timeout | Unchanged in this range. Previous assessment stands. |

The three newly committed evidence records identify the preceding implementation at `4c44e8562625c7e23aec629679e6a66a47849024` and its previous review subject.

| Record | Recorded outcome |
|---|---|
| EVD-OS-VALIDATE-113 | Pass |
| EVD-OS-TESTS-114 | 391 tests passed |
| EVD-OS-REVIEW-115 | Return |

The committed review report's SHA-256 matches its evidence record. The three appended run-log entries agree with the corresponding records.

The CI workflow's SHA-256 matches the tested input recorded in EVD-OS-CI-11. Git lists no tracked paths under `.imce-evidence`.

All three claims remain proposed. I excluded the uncommitted EVD-OS-VALIDATE-116 and associated run-log modification from the committed-diff assessment. The absence of committed results for the current repair is consistent with the active lifecycle.

## Scope and invariants

The requested range contains one commit, `3e193ded4695`, with nine changed paths. Its implementation and tests are within CTX-OS outputs. The remaining changes are its own claim, evidence and run records.

I found no engine-layer changes, engine-invariant violations, new third-party dependencies, changes to another node's evidence or removal of an existing substantive assertion.

## Non-blocking observations

- `tools/imce_os/model.py:1538–1551` recursively collects `file` and `path` keys inside literal comparison values. The new `run_check` guard extends that existing validation behavior to evaluation. An interface object legitimately containing such a literal can receive a spurious refusal. Extracting operands according to check type would avoid this.
- `tests/os/test_raw_output.py:406` suppresses directory-removal errors without asserting subsequent absence. An explicit absence assertion would make the two directory states more conclusive.
- `git diff --check` reports trailing spaces in the preserved review report. These are Markdown line breaks in the pinned historical document.

I read `AGENTS.md` and `docs/OS.md`, ran the requested brief command, and confirmed the subject and HEAD. I independently reviewed the committed incremental diff, commit message, relevant implementation, fixtures and records. Previously closed findings retain their prior dispositions where the incremental change does not affect them. The failure scenarios above follow from static inspection. I did not build the project, run CTest or execute the OS test suite.

VERDICT: return
