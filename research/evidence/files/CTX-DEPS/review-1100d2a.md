SUBJECT: 10561fa225b643e69439963a87df2192c4c752cead2f5a866366b46add4fb6a3

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

### Findings ledger

| Previous finding | State |
|---|---|
| Previous evidence uncommitted and GCC integration pending | Fixed. GCC-20 and CLANG-22 record 432/432 passing tests. The historical failure remains recorded. |
| Incorrect SSL failure attribution | Withdrawn. The historical records preserve the failures, and the new TLS check establishes a separate, controlled failure. |
| CUDA-11 log and record name different commits | Open, non-blocking. The historical discrepancy remains outside both claims’ cited evidence. |
| F1 — Unconditional dependency inventory | Fixed. The revised claim explicitly excludes system-discovered libraries from its scope. |
| F2 — CUDA consumer expects the wrong host compiler version | Fixed. CUDA mode uses `CMAKE_CUDA_HOST_COMPILER_ID` and `CMAKE_CUDA_HOST_COMPILER_VERSION`. CPU mode retains the C++ compiler expectations. Both assertions remain intact. |

### New blocking finding

**F3 — The harness can pass a request for an unstaged file, contrary to its stated guarantee.**

`cmake/dependencies/tests/loopback_source.py:103-122,174-180` records unexpected requests only in `do_GET` and `do_HEAD`. Other HTTP methods inherit `BaseHTTPRequestHandler`'s unsupported-method handling, which returns 501 without adding anything to `unexpected`.

`research/claims/CLM-DEPS-FETCH.yaml:24` says that the source fails the run on a request for any other file with a 404. The harness documentation makes the same unrestricted guarantee at `loopback_source.py:27-29`. The negative control at `check_loopback.py:55-63` exercises only GET.

**Failing scenario.** A client using the generated authority sends `POST /other.tar.gz`, consumes the 501 response and exits successfully. The harness sees an empty `unexpected` list and returns zero. The same unstaged path requested through GET produces the promised 404 and harness failure.

This counterexample requires no change to the host, certificates, archives or Python configuration.

**Fix.** Either restrict the guarantee explicitly to GET requests and describe the separate HEAD rule, or route unsupported methods through the unexpected-request handling and add a corresponding negative control. The narrower guarantee covers the download operations exercised by the current dependency tests.

### Incremental review

The generated brief matches the requested HEAD and subject. I reviewed the committed range `289b7681ab46..1100d2a5c69a`, including the CTX-DEPS commit messages, implementation, tests, claims and evidence records. The intervening changes attributed to other nodes are separate from this node's implementation.

**A1 — Dependency agreement.** ADR 0003 and the engine inventory remain unchanged. The manifest and mutant tests now read the checked-in manifest directly, preserving the independent comparison with the ADR and all 13 mutant cases.

**A2 — Pinned versions and offline caching.**

| Check | Assessment |
|---|---|
| Archive staging | The harness constructs the expected cache filenames, rejects missing archives and duplicate destination names, and serves the explicit staged mapping. The truncated copy removes exactly one byte from the first checked-in archive. |
| Manifest copies | The generator preserves the manifest fields other than URLs. The configure compares engine counts and SHA-256 values against the checked-in manifest. Consumer version expectations remain independent of the selected copy. |
| Offline operation | `check_cache.cmake:79-84,143-154` explicitly unsets both `no_proxy` and `NO_PROXY` in the offline probes. The harness's loopback exemption therefore does not defeat those probes. |
| TLS verification | The `no_ca` case requires a failed configure and the certificate-specific diagnostic from the loopback download. The trusted cases establish successful TLS connections to the same source. The independent Python client also requires `SSLCertVerificationError`. |
| Digest rejection | The wrong-pin and truncated cases reach the digest comparison with the generated authority supplied. Both inspect their initially empty caches for retained files. |
| Shutdown and status | The server runs inside the harness process. The `finally` block shuts down and closes the listener before reporting the result. Ordinary child exit codes and signal-derived statuses are propagated, subject to the unexpected-request override. |
| Unexpected requests | F3 limits the stated guarantee. The existing GET control correctly checks both the 404 and the harness's exit status. |
| CUDA compiler | The amended expectation addresses the GCC 15/GCC 14 split without removing the compiler-family, major-version or CUDA-compilation assertions. |

The production dependency module is unchanged. The reviewed CTX-DEPS implementation changes stay within its declared outputs. I found no weakening of the existing acceptance tests or violation of the layer rules or engine invariants.

### Non-blocking observations

- **Evidence remains pending.** `CLM-DEPS-FETCH.yaml:38-58` is proposed and still cites historical records. CUDA-19 covers CUDA 13.3 with GCC 15 as host compiler. The committed evidence does not yet establish the new loopback rounds, CUDA 12.9 toolkit round or dispatched CTX-DEPS workflow. I treated the reported trials as unrecorded trials. Under `docs/OS.md` §2, results can be recorded after review without changing the review subject.
- **CI evidence needs the individual download and cache messages.** The unchanged workflow has the four claimed CPU configurations. Its successful conclusion alone would not establish every observation in the claim table. The eventual record should preserve those observations for both libraries in each job.
- **Repeatability.** `check_loopback.py:74-89` reuses fixed case directories, while `loopback_source.py:76-78` refuses existing work directories. Repeating the loopback test in the same build tree fails unless those directories are removed or fresh directories are allocated. The specified clean rounds avoid this failure.
- **Shutdown coverage.** The status control checks the harness's completion message and exit code. An independent connection attempt after exit would strengthen the shutdown check. The current implementation closes the listener explicitly.
- **Host connectivity wording.** The reported inability to reach GitHub release downloads establishes a narrower limitation than the claim's statement that the host has no Internet access. Describing the demonstrated connectivity limitation would be more precise.

No project build, ctest or test harness was run during this review.

VERDICT: return
