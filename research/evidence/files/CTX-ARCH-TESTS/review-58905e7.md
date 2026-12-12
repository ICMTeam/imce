SUBJECT: b998612e02da8f1b69090a776ee8390444722425914249ef912f2cd4856667e9

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**Review-5 findings 1, 2 and 4 are fixed. Finding 3 is fixed for ordinary files but remains open for phony Ninja inputs.** All 22 Python cases passed at `58905e7`. The judge accepted all four existing release consumers. I also reproduced two false acceptances and a false rejection using in-memory variants of the real foundation consumer’s Ninja manifest.

**Blocking findings**

1. **A phony input can still end the archive scan early.** Ninja 1.13.2 printed the explicit inputs `first.o`, `| extra.o` and `last.o` in `query`, but omitted `| extra.o` from `inputs -E -0` when that node was phony. `unambiguous()` therefore passed, and `archive_objects()` returned only `first.o`. In the foundation consumer’s graph, I put the marker-like phony before an existing object on the higher kernels archive edge. The judge accepted despite that object existing. Read the direct edge with dependency kinds preserved, or include phony nodes when resolving ambiguous query lines. Add a regression that exercises both Ninja tools together. [judge_consumer.py:272](<repo>/tests/architecture/judge_consumer.py:272) · [judge_consumer.py:126](<repo>/tests/architecture/judge_consumer.py:126)

2. **Quotes inside command substitution can hide a later literal path.** For `: "$(printf "%s" "a # b")" && test -d /repo/kernels`, with `/repo` standing for the checkout, `/bin/sh` executed the final `test`. The splitter treated `#` as a comment and discarded the rest of the line. The foundation judge accepted this post-build command. Recognize nested shell quoting while locating the end of `$(...)`, or explicitly refuse syntax whose word boundaries the judge cannot establish. Detecting the final literal path requires no expansion. [judge_consumer.py:173](<repo>/tests/architecture/judge_consumer.py:173) · [judge_consumer.py:160](<repo>/tests/architecture/judge_consumer.py:160)

3. **A terminal backslash can make a correct consumer fail.** For a post-build command ending in `: /repo/kernels\`, the local `/bin/sh` passed the trailing backslash literally. The splitter dropped it, and the foundation judge reported use of `/repo/kernels`. Preserve the terminal backslash for the shell used by the build and add a case asserting the complete final argument. [judge_consumer.py:163](<repo>/tests/architecture/judge_consumer.py:163)

4. **Splitting Ninja output at every newline can reject a valid quoted argument.** With the rule `command = : "$in_newline"` and inputs `a` and `b`, Ninja printed one command with a literal newline between `a` and `b` inside double quotes. The judge passed only the first physical line to the splitter, which raised `unterminated quote`. Preserve command boundaries when collecting Ninja commands and pass each complete command to the splitter. Add a case using the actual multiline Ninja output. [judge_consumer.py:261](<repo>/tests/architecture/judge_consumer.py:261)

**Regression coverage.** Of the nine new unit cases, four failed assertions against `61e503d`—shell words, comments, carriage return and backslashes. The unterminated-quote case errored because the old lexer already refused the input but raised `ValueError`. Both `unambiguous()` cases errored because the helper was absent. With the old behavior represented by a pass-through, the marker-like case failed and the plain-name control passed.

The root-spelling and order-only unit cases both passed against `61e503d`. Their coverage is independently demonstrable. On the existing include mutant, the old judge accepted `--source //…` while the new judge rejected both root spellings with the required include diagnostic. Removing only `|| ` recognition from the new judge failed exactly the new order-only case. No existing test was weakened.

**Acceptance and evidence.** A1 is supported by its eleven diagnostic fixtures and passing control. A2 has all four single-public-target consumers, but `CLM-ARCH-CONSUMERS` overstates what their judge enforces. Amended A3 is supported by suite registration, the milestone triggers, the draft guard and the CTest step in all four matrix jobs. The incremental diff stays within the node’s output and records. The GCC-15 and manually dispatched CI results for `58905e7` were unrecorded in the reviewed subject. I did not build or run CTest.

VERDICT: return
