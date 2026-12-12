SUBJECT: 0e4368f96a074c428d9930659e9fc03b3e53919ad943543905f7c2d0acc3bc5a

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

`CLM-ARCH-INCLUDES` is supported. A2’s four consumers each link only their selected public target, but the judge can pass a consumer that violates `CLM-ARCH-CONSUMERS`.

Previous finding 1 is fixed for shell-escaped Ninja input names, including spaces. Finding 2 is partially fixed. Quoted spaces and the two forwarded options now work, and all four mutation controls reached their expected diagnostics in the implementer’s local log. Finding 3’s comparison now covers higher-layer archives, objects and compiled sources. Finding 4’s regular-file check rejects a directory wherever the judge has identified the required object or archive.

**Blocking findings**

1. **Shell operators can hide a forbidden argument.** A foundation build command containing `test -d /repo/kernels&& :` passes `/repo/kernels` to `test`. The judge’s `shlex.split` returns `/repo/kernels&&`, which passes the directory check. This needs no shell expansion or inspection of what a compiler reads. Tokenize unquoted shell operators and redirections separately while preserving quoted punctuation, or reject command syntax the judge cannot parse. Add this case alongside a quoted-path control. [tests/architecture/judge_consumer.py:163](<repo>/tests/architecture/judge_consumer.py:163)

2. **Recorded toolchain arguments can name a higher-layer file through an unhandled prefix.** For example, `g++-15 @/repo/kernels/compile.rsp` names the response file directly. The judge compares `/build/@/repo/kernels/compile.rsp` and misses it. A forwarded linker script such as `-Wl,-T/repo/engine/layout.ld` has the same defect. Neither case requires reading the file’s contents. Decode these forms and test them. If the intended guarantee covers a finite set of prefixes, enumerate that set in the claim. [tests/architecture/judge_consumer.py:45](<repo>/tests/architecture/judge_consumer.py:45)

3. **Two leading slashes defeat the directory comparison on Linux.** With `-I//repo/kernels`, the decoder finds `//repo/kernels`. Python’s `normpath` preserves the two leading slashes, so the comparison with `/repo/kernels` fails even though both name the same directory on Linux. Canonicalize the Linux root spelling consistently for decoded paths and forbidden locations, and add this spelling to the include-directory control. [tests/architecture/judge_consumer.py:87](<repo>/tests/architecture/judge_consumer.py:87)

4. **The archive query parser can omit explicit objects.** I queried a Ninja 1.13.2 edge with the explicit inputs `first.o`, `|extra.o` and `last.o`. Ninja returned all three. The parser returned only `first.o` because it treats any initial `|` as the end of explicit inputs. A post-build step could replace `last.o` with a directory and escape the regular-file check. Separately, `splitlines()` truncated an object name containing U+2028, which Ninja returned intact. Parse the actual Ninja record delimiters and dependency markers, preserve filesystem bytes through decoding, and reject ambiguous query output explicitly. Apply the same delimiter correction to command output at line 162. [tests/architecture/judge_consumer.py:103](<repo>/tests/architecture/judge_consumer.py:103) [tests/architecture/judge_consumer.py:110](<repo>/tests/architecture/judge_consumer.py:110)

5. **The rewrite regresses archives outside the build root.** For an external `ARCHIVE_OUTPUT_DIRECTORY` whose archive Ninja records by absolute path, the judge now always queries a `../…` spelling. Ninja 1.13.2 accepted the absolute node name and returned `unknown target` for its relative equivalent. This rejects a valid consumer before its archive can be judged. Restore the previous rule that queries an external archive by its absolute name and an internal archive by its build-relative name. [tests/architecture/judge_consumer.py:173](<repo>/tests/architecture/judge_consumer.py:173)

**Evidence and scope**

I ran the include checker directly. All eleven upward fixtures produced the specified file, line and layer diagnostic. The computed include was refused, the control produced its expected directive counts, and the repository passed with files judged in every layer. The fixture expectations and consumer index constants are independent of the implementation.

The three newly committed evidence sources match their recorded hashes. The four-job CI record covers `7bf6e60`, with 202 passing tests per job and two consumer mutation controls. The reported 28-test local pass covers the revised suite, including the two new controls. Current-subject CI evidence remains pending. The diff stays within the node’s output and permitted records. I did not configure, build or run CTest.

A3 remains blocked on the known lead-owned conflict between its every-push wording and the milestone policy in `docs/OS.md` §3.

VERDICT: return
