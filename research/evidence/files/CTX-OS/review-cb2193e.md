SUBJECT: ec83a536572e770d90b0867d70ee989975147dc2376250a0082000c5c71895cd

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

Review 50 lists seven blocking items. **Items 1 and 7 are fixed. Items 2–6 still have counterexamples.** Moving a claim to another owner changes the specification stored in its evidence. The watchdog rejects invalid UTF-8, `NaN`, and both infinities.

**`CLM-OS-VALID` and `CLM-OS-CI` hold. `CLM-OS-REFUSALS` does not hold as stated.** Validation exited 0 at `19cce0f`, and all 27 baseline modules have a context owner. `EVD-OS-TESTS-57` records 213 passing tests. Both CI runs at `b413ca1` passed validation, OS tests, overlap checks, and stale-claim reporting. I verified the source hashes, tested-input hashes, claim specifications, and prerequisite manifests of all three cited records.

### BLOCKING

1. **Item 2 — damaged evidence can still leave a prerequisite sound.** I glued a node whose claim cited a passing test and review. A separate passing rerun resolved an earlier failure of the same command. After I changed the rerun’s source bytes in memory, `validate` reported the broken pin, but `context_health` returned `[]`, the downstream begin digest stayed equal, and `evidence add --dry-run` accepted a downstream pass. Health checks only sources listed in the glue manifest. Check the source pins of every record used to establish health, including a pass used to resolve a failure. [ops.py:780](<repo>/tools/imce_os/ops.py:780)

2. **Item 3 — an explicit YAML null still becomes an empty prerequisite list.** With `CTX-OS.inputs` set to `null`, validation returned no problems and `run begin` produced a digest. Changing the field to `[]` preserved the digest, and the recorder accepted the earlier pass. Apply the list-of-strings check to every present `inputs` field in both validation and `input_manifests`. Reserve the default for an omitted field. [ops.py:183](<repo>/tools/imce_os/ops.py:183) · [model.py:835](<repo>/tools/imce_os/model.py:835)

3. **Item 4 — sealing counts Git-listed files that the owner’s hash excludes.** I recorded a result testing `foundation` for a claim that declared `foundation/prototypes/adr0012/src/exec.cc`. The owner’s directory hash excluded the nested output. Changing the file left the recorded directory hash equal, but `covers` returned true and sealing adopted the new file hash. Make coverage use the same ownership exclusions and entry filters as `tested_hash`, or require the excluded input to be tested explicitly. [model.py:170](<repo>/tools/imce_os/model.py:170) · [ops.py:574](<repo>/tools/imce_os/ops.py:574)

4. **Item 4 — a directory pass can clear a failure on a file the pass omitted.** I recorded a failure testing an ignored file under `tools/imce_os/__pycache__`, followed by a pass of the same command and configuration testing `tools/imce_os`. `covers` correctly returned false, but `unresolved_failures` returned `[]`. Apply actual hash coverage to each failed path before allowing a pass to resolve it. [ops.py:735](<repo>/tools/imce_os/ops.py:735)

5. **Item 5 — correcting a claim input’s YAML type can preserve the begin digest.** Validation rejected `inputs: [7]`. Changing it to `inputs: ['7']` preserved the digest, and the recorder accepted the earlier pass. `map(str, inputs)` makes the invalid integer and valid path identical. Reject non-string entries before computing the begin digest, or preserve their types in the specification. [ops.py:152](<repo>/tools/imce_os/ops.py:152)

6. **Item 5 — persisted `tested_plain` paths bypass the NUL check.** I added a NUL-containing key to a resolving pass’s `tested_plain` map. Validation returned no problems. Evaluating `unresolved_failures` then raised `ValueError: stat: embedded null character in path`. Apply `_bad_path` to keys in both persisted tested-path maps. [model.py:998](<repo>/tools/imce_os/model.py:998)

7. **Item 6 — the runner can turn an indented verdict into a valid declaration.** For a report containing the subject, a blank line, and only `    VERDICT: accept`, the recorder’s parser rejected the text. `_finish` stripped the indentation, and the runner’s publication check accepted it. The existing runner fixture always inserts a prose paragraph before the verdict, which masks this case. Preserve leading indentation when normalizing trailing whitespace and test the minimal report through the runner. [review.py:173](<repo>/tools/imce_os/review.py:173) · [test_review.py:63](<repo>/tests/os/test_review.py:63)

8. **Item 6 — a form feed can manufacture a final verdict line.** The shared parser accepted a report whose last physical line was `Checked output.\fVERDICT: accept`, with `\f` a literal form-feed character. Python’s `splitlines()` treats it as a line boundary. Split on the file’s normalized newline, allow one terminal newline, and full-match the resulting final line. [model.py:659](<repo>/tools/imce_os/model.py:659)

### NON-BLOCKING

The documentation corrects the earlier link description. The previously reported concurrent default-filename collision remains. The committed delta stays within CTX-OS outputs and records and touches no engine layer. I used the recorded full-suite run, reran validation, and kept the counterexample probes in memory. I modified no files.

VERDICT: return
