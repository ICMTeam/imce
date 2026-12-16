SUBJECT: 191c6ea386d412384b4e8b668b8a5907b1bd6f570708a7bdd814cf227141d9dc

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**Blocking findings**

1. `sample.h:150–154`, `CLM-OBSERVE-INTERPOLATION.yaml:11–12` — The general error bound fails for subnormals. Interpolating between zero and \(2^{-1074}\) at weight ½ returns zero, with error \(2^{-1075}\), exceeding the stated bound. Include an absolute underflow allowance or restrict the bound’s domain. Add a regression test.

2. `sample.h:194–198`, `sample_test.cc:250–253` — An invalid second value stops the scan after two reads but charges three. The test enforces this overcount. Complete the validation scan before charging all levels, preserving the documented contract and R10.

3. `norm.h:157,227`, `CLM-OBSERVE-NORMS.yaml:10–12` — Scaling can destroy a representable integral. With \(h=1\) and values \((2^{1023},-2^{1023},2^{-51})\), the last scaled operand rounds to zero. The integral returns zero instead of \(2^{-51}\). Preserve small cancellation residuals through scaling and test this case. Remove the unconditional intermediate-underflow guarantee unless established.

4. `norm.h:160,229–233` — Overflow detection can miss an overflowing exact norm. For `DBL_MAX` followed by four values of \(2^{969}\), each addition rounds away, returning `DBL_MAX` although the exact one-norm is \(2^{1024}\). Use reliable range detection or explicitly narrow the overflow contract and claim. Test the boundary.

5. `CLM-OBSERVE-NORMS.yaml:15–16,30–32`, `norm_test.cc:292–298` — The integral claim omits the header’s normal-result restriction. A single cell with \(h=0.75\) and value \(2^{-1074}\) violates the unrestricted bound. The integer-reference test also allows an additional \(2^{-63}|I|\) absent from the claimed check. State both qualifications or strengthen the arithmetic and comparison.

6. `work.h:44`, `sample.h:35`, `norm.h:56`, `norm_test.cc:276` — The shared internal namespace violates coding standard §3.5. The explicit `__int128` compiler extension conflicts with §3.1. Use file-specific internal namespaces and a portable integer reference.

**Non-blocking**

The random magnitude ranges describe generator exponents, not guaranteed actual magnitudes. Correct that wording. Name and justify inline tolerances under §3.11.

The bisection, pointwise distance, refusal ordering, output atomicity, mesh-only dependency and caller-supplied observation set are sound. A1 has independent references. No existing test was weakened. This was a read-only code review. Configuration evidence remains pending.

VERDICT: return
