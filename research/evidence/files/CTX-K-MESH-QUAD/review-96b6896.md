SUBJECT: 8b1a8fb84dcf26641df70108bed35347e422f68f08bd8c20e3a31c53fcc67909

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**Blocking findings**

1. `uniform_mesh.h:178–184` — Periodic reduction still loses an exactly representable image. On `[-0.75, 0.75]` with two cells, `x = -0.75 - 2^-53` belongs to cell 1. Adding the period to the negative offset rounds it to `1.5`, returning cell 0. Compute negative offsets relative to the upper endpoint to avoid this intermediate rounding. Add a regression.

2. `integrate.h:237–244` — Composite scaling can still underflow before the final `ldexp`. For Simpson on `[0, 2^960]` with one cell and sampled values `(-2^51, 2^49, 3 × 2^-1022)`, the first two weighted terms cancel exactly. The scaled third term is `denorm_min()`, which multiplication by `0.25` rounds to zero. Integration succeeds with zero instead of `2^-63`. Preserve the residual using exponent-aware arithmetic or report numerical failure upon intermediate loss. Add this regression.

**Non-blocking**

- `uniform_mesh.h:250–257` — Describe the spacing restriction as conservative. Narrower cells can still have distinct rounded nodes across a binade boundary.
- `CLM-QUADRATURE-RULES.yaml:45,49` — Qualify the geometric ratio as asymptotic and the single rounding as applying to the final rescaling.
- `integrate_test.cc:397–401` — Return NaN on an unexpected evaluation so a regression accepting `2^53 + 1` parts fails promptly without overflowing the test counter.

The specific review-2 examples are fixed. Review-1 findings 3, 5, 6 and 7 remain resolved. The Gauss construction, independent order evidence, signed wrapping, layer dependencies and R10 accounting otherwise look sound. No test was weakened. Review was read-only, without configuration, builds or test execution.

VERDICT: return
