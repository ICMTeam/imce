SUBJECT: e97790cfa17f427913285538d3a058aa084d819abcd443a8166da76c0cec8b49

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**Blocking findings**

1. `uniform_mesh.h:164–179` — Periodic `Locate` still loses in-range coordinates. On `[-1,1]` with two cells, `Locate(-2^-55)` returns 1 because the offset rounds to 1, although the point lies in cell 0. Preserve coordinates already in `[a,b)`, map `b` explicitly to cell 0, and add regressions for both boundaries.

2. `uniform_mesh.h:277–281`, `integrate.h:118–123` — The spacing comparison is still inexact for 64-bit counts. On `[0,1]`, `N = 2^53 + 1` rounds to `2^53` when converted to `double`, so both checks accept subdivisions narrower than the required spacing. Compare the integer count against the integer capacity derived from `length / spacing`. Test both factories and verify integration refuses before charging work.

3. `integrate.h:214–220` — Composite scaling still silently loses representable integrals. With `d = denorm_min()`, Simpson’s rule for constant `d` over `[0,2^1022]` rounds the weighted terms to `0,d,0`, then halves the sum to zero. The exact integral is `2^-52`. Scale the weighted accumulation to preserve tiny values, or report a numerical failure when this loss occurs. Add the reciprocal-scale regression.

**Non-blocking**

- `rule_test.cc:137,193,220` — Pin the specified maximum of 64 independently so lowering the implementation limit cannot silently reduce coverage.
- `rule.h:50`, `integrate.h:90` — Use file-specific internal namespaces as required by coding standard §3.5.

Review 1 findings 3, 5, 6 and 7 are resolved. Findings 1, 2 and 4 remain partially resolved. The Gauss construction, signed index wrapping, independent order formulas, layer dependencies and integration accounting otherwise look sound. No existing test was weakened. Review was read-only, without configuration, builds or test execution.

VERDICT: return
