SUBJECT: 206fca82a822d56bebdf5682e5610e6b1ed5b41127d6cc9fd933f6d0787d9a82

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

REVIEW-8 findings 2, 3 and 5 are fixed. Findings 1 and 4 remain open. The judge accepted all four existing release consumers and rejected all four mutants with their expected diagnostics. I ran no build, configure or CTest.

1. **A valid dyndep binding escapes the scan.** After `description = trailing$$`, Ninja starts a new line, but the judge joins the next `dyndep = …` binding to the description. In a read-only variant of the foundation graph, `ninja -t query` showed the dyndep-added input and the full judge passed despite its producer’s quoted command. The scan also misses an `include` or `subninja` immediately followed by a `$` continuation before the filename. Recognize Ninja’s token boundaries, escaped dollars and comments when scanning manifests. [judge_consumer.py:342](tests/architecture/judge_consumer.py#L342)

2. **Discovered dependencies can hide producer commands.** I gave the foundation header already in the real deps log a producer with a quoted command. `ninja -t missingdeps` identified two consumer-chain objects using that generated header, yet the judge passed. It also passed with an unlogged `depfile` containing a generated input and `strange\ name.h`. Preserve target-to-dependency relationships and inspect or refuse producers outside the inspected chain. Read or refuse effective unlogged depfiles as well. [judge_consumer.py:372](tests/architecture/judge_consumer.py#L372) · [judge_consumer.py:383](tests/architecture/judge_consumer.py#L383)

3. **The deps parser can turn one non-plain name into two plain names.** For a `#deps 1` record whose dependency is `a.h\n    b.h`, `deps_names()` accepts both `a.h` and `b.h`. It ignores the declared count and loses the filename boundary. Validate names from the length-delimited deps log and add this regression. [judge_consumer.py:318](tests/architecture/judge_consumer.py#L318)

4. **The validation-only regression lost its exact-name assertion.** Ninja’s query names `| extra.o`, but the diagnostic reports only `validations:`. The revised test accepts that generic message despite the claim that refusal names the offending node or validation. Include the queried target and validation name in the diagnostic and restore the assertion. [judge_consumer.py:295](tests/architecture/judge_consumer.py#L295) · [test_judge_consumer.py:305](tests/architecture/test_judge_consumer.py#L305)

5. **The split-binding fixture is invalid Ninja syntax.** Ninja 1.13.2 rejects `dyn$\n    dep = x.dd` with `expected '=', got identifier`. The test passes before Ninja reads it. Split after the complete `dyndep` keyword, declare `x.dd` as an input, and verify that Ninja’s query shows the added dependency before asserting refusal. [test_judge_consumer.py:257](tests/architecture/test_judge_consumer.py#L257)

VERDICT: return
