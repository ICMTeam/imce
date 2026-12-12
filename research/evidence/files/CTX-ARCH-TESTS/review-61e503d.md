SUBJECT: 03b57d2e96b2e2ace4b07a93870597d213693d032959a31c048179738aa3cc48

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**A1 and amended A3 are supported. A2 has all four required consumers, but its judge can accept a consumer that violates `CLM-ARCH-CONSUMERS`.** I independently reviewed `18c24b0..61e503d` on `ctx/ctx-arch-tests`.

**Blocking findings**

1. **The new shell lexer discards real arguments after a literal `#`.** For `: tag#1 && test -d /repo/kernels`, the shell executes `test` with the forbidden directory. The judge returns only `:` and `tag`. The old lexer retained the directory. I also confirmed that the new lexer treats a literal carriage return inside a word as whitespace and retains the backslash in `"/else/lib\$x.a"` where `/bin/sh` passes `/else/lib$x.a`. The latter can hide a higher-layer archive outside its usual directory. Apply shell word-boundary, whitespace and double-quote escape rules, or reject syntax the judge cannot interpret. Add cases with hand-stated arguments. [tests/architecture/judge_consumer.py:132](<repo>/tests/architecture/judge_consumer.py:132)

2. **The `//` fix covers the argument side of the comparison only.** I ran the judge against the existing built `mutant-include_above`. It rejected the kernels include with `--source /home/…` and accepted the same mutant with `--source //home/…`. Both spellings identify the same checkout on Linux. Normalize the source root and every forbidden location with the same `absolute()` helper used for candidate paths. Exercise both root spellings against the mutant. [tests/architecture/judge_consumer.py:168](<repo>/tests/architecture/judge_consumer.py:168)

3. **An explicit Ninja input can still end the archive scan early.** I queried a Ninja 1.13.2 edge with explicit inputs `first.o`, `| extra.o` and `last.o`. Ninja printed `    | extra.o`, and the judge returned only `first.o`. The required regular-file check therefore never examines `last.o`. Use graph information that distinguishes the filename from the dependency marker, or detect the ambiguity against Ninja’s NUL-delimited input names and reject the query. Add a case with a literal space after the pipe. [tests/architecture/judge_consumer.py:122](<repo>/tests/architecture/judge_consumer.py:122)

4. **The unit case does not exercise the order-only marker it claims to check.** The preceding `| implicit.o` already ends the scan. I removed recognition of `|| ` in memory and all 13 cases still passed. Add a reply where an explicit object is followed directly by `|| order.o` and assert that only the explicit object is returned. [tests/architecture/test_judge_consumer.py:86](<repo>/tests/architecture/test_judge_consumer.py:86)

**Regression coverage.** All 13 cases passed at HEAD. Seven failed against the old parsing behavior, using its original inline operations for the two newly factored helpers. Those failures cover glued `&&`, redirection, `@`, `-Wl,-T`, a `//` candidate, the archive reply and the external archive name. Reverting either the `|extra.o` fix or the U+2028 delimiter fix independently failed the archive case. Thus all five original examples have genuine regression coverage. Findings 2 and 3 above identify the remaining gaps in REVIEW-4 findings 3 and 4.

**Evidence and scope.** GCC-4 and CI-3 match their recorded source SHA-256 values, tested-input hashes, claim specifications and glued CTX-BUILD manifest. I counted 213 distinct passing tests locally and 211 in each of the four successful jobs of manual run `49000217395` at `2d78d20`. Every run passed the same 24 architecture tests, with zero registered tests skipped. The two local-only tests are the conditionally registered foundation Doxygen checks. A1 retains its eleven diagnostic fixtures and passing control. The workflow triggers, draft guard, matrix and CTest step match amended A3. The diff stays within the permitted output and records. I ran the Python parser suite and read-only probes without building or running CTest.

VERDICT: return
