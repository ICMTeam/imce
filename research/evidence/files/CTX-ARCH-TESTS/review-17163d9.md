SUBJECT: db1299cb2dce2355b106b1e97e344cf1cec30e4f30120468ecf82ea9f2a0d246

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

The six REVIEW-11 examples are addressed at `17163d9`. All four existing release consumers passed, all four mutants were rejected, and 25 parser cases passed read-only. The full 54-case suite requires a writable temporary directory. Three blockers remain.

1. **Path normalization can hide an unread producer.** In the foundation graph, I made the umbrella header a relative input and gave its logged absolute spelling a quoted producer command. Ninja 1.13.2 `-t missingdeps` identified the missing dependency on that producer. The judge passed because both spellings normalize to the same input path. Keep the original Ninja node names and require the producer of each matching output to be among the edges whose commands were read. [judge_consumer.py:526](<repo>/tests/architecture/judge_consumer.py:526)

2. **Consuming a secondary output can hide the primary output’s logged dependencies.** In the kernels graph, I made the foundation archive consume a secondary output of the `status.cc.o` edge. The primary output’s existing deps record names `status.h`. With a quoted producer for that header, the full judge passed, while Ninja’s dry run scheduled the quoted command. Check the primary output’s deps record for every traversed edge, including edges reached through a secondary output, or refuse that case. [judge_consumer.py:523](<repo>/tests/architecture/judge_consumer.py:523)

3. **The claim overstates the corrupt-log diagnostics.** The excess-padding fixture reports only `.ninja_deps` and a generic padding-or-checksum error. The test asserts only `Violation`, while the claim says each refusal names the node, binding, rule, line or validation. State that structural corruption identifies the log and assert that diagnostic in the fixture. [CLM-ARCH-CONSUMERS.yaml:56](<repo>/research/claims/CLM-ARCH-CONSUMERS.yaml:56) · [test_judge_consumer.py:233](<repo>/tests/architecture/test_judge_consumer.py:233)

VERDICT: return
