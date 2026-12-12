SUBJECT: 80043fcb87bb3b7a8290dd9963867f92931a52746a8145a00fed24b39a2d2c80

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**Blocking findings**

1. `tests/architecture/run_consumer.cmake:63` guesses each archive and object directory. Line 64 accepts the archive basename anywhere in `build.ninja` as proof that the target exists. In the foundation consumer configuration, an extra dependency could build `imce_engine` in a different binary directory. Its basename would still appear in Ninja, both expected locations would be empty, and the driver would report `not built: engine`. Check that each named target exists, obtain its actual archive and object outputs from the configured build graph, and check those paths after building the consumer.

2. `tests/architecture/run_consumer.cmake:54` recursively finds executables by basename and passes the entire result list as a command. If a dependency produces `imce/helper/imce_layer_consumer`, that path sorts before the intended executable. A helper that exits zero can pass the test while the consumer itself would fail. Run the exact executable path for the consumer target. For the recorded single-config Ninja build, that is `${BINARY}/imce_layer_consumer`.

3. `research/claims/CLM-ARCH-CONSUMERS.yaml:9` says the executable returns the layer index. A successful kernels consumer exits **zero** after checking that `KernelsLayerIndex()` equals **one**. Solvers and engine make the same distinction. Amend the claim to say each executable checks its independently expected index and exits zero on a match. The existing assertion is correct.

4. `tests/architecture/check_includes.py:98` normalizes CRLF only, and line 339 retains a leading UTF-8 byte-order mark. An otherwise identical angle-bracket fixture saved with bare CR line endings is consumed entirely by its first `//` comment. A BOM immediately before a first-line `#include` also makes the lexer miss the directive. Both cases can produce a passing check for a literal upward include. Normalize source line endings and strip an initial BOM before lexing. Add fixtures for these cases. Also exercise the stated `#import` and `#if 0` behavior from `research/claims/CLM-ARCH-INCLUDES.yaml:16` with an upward `#import` inside `#if 0`. The current fixtures would still pass if support for either were removed.

5. `research/claims/CLM-ARCH-CI.yaml:12` says a push to any other branch runs no CI. Pushing a commit to the head branch of an open, non-draft PR triggers `pull_request.synchronize` under `.github/workflows/build.yml:13`. State that only `main` triggers the workflow **via the `push` event**, and that updates to eligible PRs trigger it via the PR event. The workflow itself follows the binding milestone policy in `docs/OS.md:304`. Literal every-branch push coverage in A3 is absent.

**Other review results**

The eight upward fixtures each contain the stated violation. Their expected diagnostics identify the file, physical line and both layers. The computed-include fixture requires a refusal diagnostic, and the passing control checks exact directive counts. The consumer sources include only their respective umbrellas, link only the selected public target directly, and use index constants independent of the implementation.

The consumer build-tree placement is sound. Each external project has a separate per-layer directory under the existing fixture root. The parent layering check still rejects parent-project targets built there or writing artifacts there. The net diff changes only `tests/architecture` and the node’s permitted research records. It preserves the workflow, existing tests, production layer relationships and engine invariants.

This was a static pre-review of `55cbfa1..fb4529f`. The manual four-job pass remains for evidence review. When recording A1, bind the four `tests/<layer>` paths with `--tested`, including their current verified absence. The declared inputs at `research/claims/CLM-ARCH-INCLUDES.yaml:22` alone would leave a later upward include added there outside the freshness check.

VERDICT: return
