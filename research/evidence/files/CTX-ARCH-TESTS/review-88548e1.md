SUBJECT: 4bf57e3d3ff78610a6499b543a461a89e7a87f032d268578ed4906e74ceca193

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

The judge accepted all four existing release consumers and rejected all four mutants. REVIEW-10’s compact-keyword, required-source, consumer-self-dependency and escaped-dollar fixes hold. I found six remaining mismatches with CLM-ARCH-CONSUMERS using read-only checks on Ninja 1.13.2.

1. **Logged dependencies of leaf inputs are skipped.** With the existing foundation consumer object used as a prebuilt input, `ninja -t deps` still reported its valid umbrella-header dependency. I gave that header a quoted producer command. The full judge passed because it looks up records only for inputs that are also outputs. Look up records for the consumer and every `chain_inputs` entry. `tests/architecture/judge_consumer.py:503`

2. **Two spellings hide a generated header’s producer.** The real foundation log names its umbrella by absolute path. Adding a producer for the same file under its build-relative path also passed with the quoted command unread. Compare logged paths, graph outputs and consumer inputs in the same normalized absolute form. `tests/architecture/judge_consumer.py:507`

3. **Repeated loads are checked by spelling.** Including `CMakeFiles/cmake.check_cache` and `./CMakeFiles/cmake.check_cache` in the foundation manifest passed. Track the opened file’s identity and retain both spellings for the diagnostic. `tests/architecture/judge_consumer.py:397`

4. **Trailing whitespace changes the effective `deps` value.** On an unrelated edge with a depfile, Ninja preserved the final space in `deps = gcc `, while the full judge accepted it as `gcc`. Remove only the two indentation blanks and compare the complete binding value. `tests/architecture/judge_consumer.py:419`

5. **The binary reader strips path bytes beyond legal padding.** Adding four NUL bytes to an aligned `b.h` path record and increasing its length accordingly still returned `b.h`. Version 4 permits at most three padding bytes. Strip at most three, reject any remaining NUL, and check the minimum size before unpacking the checksum. A zero-length path record currently raises `struct.error`. `tests/architecture/judge_consumer.py:370`

6. **The carriage-return diagnostic omits the promised line.** A CR on line 811 produced only `build.ninja holds a carriage return`. Check for CR inside the numbered physical-line loop and assert the location in the fixture. `tests/architecture/judge_consumer.py:402`, `tests/architecture/test_judge_consumer.py:360`, `research/claims/CLM-ARCH-CONSUMERS.yaml:22`

VERDICT: return
