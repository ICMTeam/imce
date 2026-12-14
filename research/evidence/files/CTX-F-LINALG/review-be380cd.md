SUBJECT: add42a1481324ba9924eaeb435fc878b96152142882c54d0df7c1fe4460454ca

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

1. **The generator uses floating-point arithmetic.** `rng.uniform`, exponentiation and multiplication construct the inputs, and `Decimal.sqrt()` and division use 80-digit decimal arithmetic for `Nrm2`. Narrow the claim and generator docstring to describe those steps separately from the exact rational calculations. For magnitude coverage, `1e-3` to `1e3` describes the scale factors. The committed scaled vector’s absolute values range from `3.036e-4` to `648.93`. [CLM-LINALG-NUMPY.yaml:11](research/claims/CLM-LINALG-NUMPY.yaml#L11) · [CLM-LINALG-NUMPY.yaml:23](research/claims/CLM-LINALG-NUMPY.yaml#L23) · [exact_reference.py:8](foundation/linalg/tests/references/exact_reference.py#L8) · [exact_reference.py:67](foundation/linalg/tests/references/exact_reference.py#L67) · [exact_reference.py:80](foundation/linalg/tests/references/exact_reference.py#L80)
2. **`--check` accepts a byte-different header.** `read_text()` normalizes CRLF to LF, so changing only the header’s line endings still passes the claimed byte-for-byte check. Encode the generated text as UTF-8 once, compare with `HEADER.read_bytes()`, and use `write_bytes()` when generating. [exact_reference.py:256](foundation/linalg/tests/references/exact_reference.py#L256) · [CLM-LINALG-NUMPY.yaml:18](research/claims/CLM-LINALG-NUMPY.yaml#L18)

Rule 8 and review 5’s Python configuration finding are resolved. CTest now registers regeneration, and the permitted `--check` passed here. The expected values are independent, all nine stored norms round to the nearest double, and the solver generator checks every row’s exact residual. The six system cases, CPU/CUDA comparisons and `1e-14` tolerance are intact. Fresh run evidence remains pending for the proposed claims.

VERDICT: return
