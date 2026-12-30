SUBJECT: e8ccc3e3c273c27dc878067c48fabfd8b07f36ef74b98e855c617f3e7fb69c23

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Review result |
|---|---|---|
| 1. Generalised Arnoldi missing | Fixed | Generalised Arnoldi, power and inverse iteration are implemented and tested against independently constructed spectra. |
| 2. Incomplete Lanczos success and invalid locked-vector access | Fixed | Complete-pair checks, bounded invariance threshold and coordinate fallback address both failure mechanisms. The large-order regression remains absent. |
| 3. Absolute Arnoldi pivot floor | Fixed | The floor now scales with the projected problem. The original counterexample and rescalings are covered. |
| 4. LU permutation order | Fixed | All permutations precede forward substitution. The independent nonsingular regression distinguishes the two implementations. |
| 5. Shift-and-invert ordering | Open | The original two examples are addressed, but Arnoldi still truncates before assessment can determine the correct conjugate member. |
| 6. Conjugate grouping and assessment | Open | Partners are reassessed, and distinct imaginary magnitudes are handled. Repeated conjugate pairs remain incorrectly grouped. The operator-application regression is missing. |
| 7. Numerical operator failure propagation | Fixed | The wrapper preserves the original failure, with regressions for both A and B. |
| 8. Zero iterate classified as indefinite | Fixed | `kZeroVector` distinguishes both reported cases. |
| 9. Exact convergence decision | Fixed | Independent boundary cases and mixed-convergence checks cover the reported decision errors. |
| 10. Assertions weaker than the proposed claim | Fixed | The previously identified assertions were strengthened or the corresponding claim was delimited. A separate remaining coverage issue is identified below. |
| 11. Refusal snapshots and counters | Fixed | Actual supplied spans are captured, overlapping storage is initialized, and counting operators forward overlap detection. |
| 12. Empty imaginary matrix views | Fixed | Both zero-extent orientations are accepted and tested. |
| Previous observation on count arithmetic and default subspace | Fixed | The invalid-count arithmetic is guarded and the default-subspace exception is documented. |
| Previous observation on power-vector distance | Open, non-blocking | The indirect inner-product check remains. |
| Previous observation on clustered eigenvalues | Open, non-blocking | The float test still lacks an explicit separation check. |
| New finding 13. Generalised nonsymmetric accuracy statement | Open | The public accuracy statement extends a symmetric bound to a problem class for which it is false. |
| New finding 14. Claimed pair coverage and missing-slot handling | Open | Some new checks do not establish the stated guarantees. |

## Blocking findings

Paths below are relative to `kernels/algebra/eigen/` unless otherwise indicated. `eigen.h` denotes `include/imce/kernels/algebra/eigen.h`.

### 5. Arnoldi still truncates a conjugate pair before assessment

**`eigen.h:104–110,1171–1182,1938–1944,1995–2032`**

`Mapped` correctly reverses the imaginary sign for shift-and-invert. However, `ArnoldiPairs` assesses only the first `count` transformed candidates. The original-problem Rayleigh quotient of an approximate Ritz vector can have the opposite imaginary sign from its mapped Ritz value.

For example, use double precision, Arnoldi, nearest shift zero, start \(e_1\), subspace 3, count 1, zero restarts, and a sufficiently permissive absolute tolerance such as 100. Take

\[
A=\begin{pmatrix}
10&1&10&-5\\
-1&0&0&0\\
0&0&0&1\\
1&0&1&-1/2
\end{pmatrix}.
\]

The first three Arnoldi basis vectors of \(A^{-1}\) are \(e_1,e_2,e_3\), giving

\[
H=\begin{pmatrix}
0&-1&0\\
1&0&0\\
0&1&1/2
\end{pmatrix}.
\]

The preferred transformed value is \(-i\), mapped to \(+i\). Its Ritz vector is proportional to

\[
x=(1,i,-4/5-2i/5,0)^T.
\]

But the assessed original-problem Rayleigh quotient has imaginary part

\[
\operatorname{Im}\frac{x^HAx}{x^Hx}=-5/7.
\]

The partner has the positive imaginary part required by the documented order. It is never assessed. Sorting the singleton cannot correct the choice. This example has a substantial sign difference and requires no intermediate range exception.

**Fix:** Retain both members when the requested boundary cuts a conjugate pair, assess both in the original problem, order the assessed group, and truncate afterward. Add a regression where the mapped and assessed imaginary signs disagree.

### 6. Repeated conjugate pairs are still split, and reassessment is untested

**`eigen.h:1116–1150,1184–1190,1938–1944,1995–2012,2238–2248`; `tests/decisions_test.cc:186–270`; `tests/failures_test.cc:215–273`**

The comparator groups equal real parts by imaginary magnitude and then imaginary sign. For two copies of the same complex pair, this yields

\[
+i,\quad+i,\quad-i,\quad-i.
\]

For example, consider two identical rotation blocks, with a start confined to one block and subsequent invariant-subspace replacement. When the projected blocks supply identical conjugate values, count 2 selects both positive members. Count 4 also violates the claimed adjacency. The partner check against the immediately preceding transformed value cannot repair this ordering. `Kept` can also split the repeated groups at a restart.

This is an ordering defect even without a guarantee that Arnoldi discovers every multiplicity. Once the candidates contain both copies, the claim promises adjacent conjugates.

The new regressions cover a rotation beside zero and pairs with distinct imaginary magnitudes. Neither exercises repeated identical conjugates. Additionally, `Conjugates` checks output equality only. Replacing the second assessment with a copied residual and convergence flag would still satisfy these checks. The Arnoldi counting fixture uses a real symmetric Laplacian and does not establish complex partner assessment.

**Fix:** Construct conjugate groups before sorting, order groups as units, and preserve group identity through restart selection and final ordering. Add repeated-identical-pair coverage. Add a counting or selectively failing complex-vector application fixture that distinguishes reassessment from copying the first member's result.

### 13. The accuracy documentation is false for the newly supported generalised nonsymmetric class

**`eigen.h:14–21,227–233`; `research/claims/CLM-EIGEN-METHODS.yaml:7–11,48–51`**

The accuracy paragraph states the bound \(\rho/\sqrt{\lambda_{\min}(B)}\) for a generalised problem. The newly supported generalised nonsymmetric class does not satisfy this bound in general.

Take

\[
B=2I,\qquad A=\begin{pmatrix}2&2\\0&2\end{pmatrix},
\qquad x=\frac{(4,1)^T}{\sqrt{34}}.
\]

Power iteration with this start, zero iterations and absolute tolerance 1 accepts the assessed pair. Its eigenvalue is \(1+4/17\), the only exact pencil eigenvalue is 1, and its residual is \(\sqrt{2}/17\). The claimed bound is \(1/17\), while the actual eigenvalue distance is \(4/17\).

The proposed claim correctly distinguishes the symmetric and nonsymmetric test bounds. The public header has not made the corresponding distinction.

**Fix:** Restrict the generalised residual-to-eigenvalue bound explicitly to symmetric pencils. For diagonalisable nonsymmetric pencils, state an appropriate bound involving the conditioning of the eigenvectors of \(B^{-1}A\), the mass-matrix inverse and the vector normalization. Avoid a general linear eigenvalue-error guarantee for defective pencils.

### 14. The proposed coverage exceeds what the revised tests establish

**`research/claims/CLM-EIGEN-METHODS.yaml:34–56,100–105`; `tests/multiplicity_test.cc:320–343,351–372`; `tests/eigen_test_support.h:688–725`; `eigen.h:163–168,694–719`**

There are three remaining discrepancies.

- **Determinism calls.** The two calls per method compare bit patterns and successful status, without independently validating the returned pair. Identical incorrect outputs, including identical invalid residuals, satisfy the bit-pattern assertions. The claim says every returned pair receives the independent checks.
- **Badly scaled B fixture.** The claim identifies the two specific vectors. The regression checks only one component of each. For example, an unwanted nonzero component of the second vector can pass the normalization and residual allowances if sufficiently small. The claimed exact coordinate vectors should be checked in full.
- **Incomplete output.** The new claim explicitly covers fewer than `count` pairs, the converged count and NaN slots. No regression exercises that outcome. `CheckCall` requires every slot to contain a finite pair, so it cannot validate this branch. Moreover, `Write` writes NaN to a missing `values_imag` element, whereas the header says missing imaginary parts are zero.

A concrete incomplete-basis fixture can use \(A=0\), count 2, start \(e_1\), and an SPD mass operator evaluated in factored form,

\[
Bx=(s,\ s+\epsilon x_2)^T,\qquad s=x_1+x_2,
\]

with \(\epsilon=2^{-120}\) in double. The complement of \(e_1\) has B-norm proportional to \(\sqrt{\epsilon}\), so the coordinate replacement can fail the relative acceptance threshold. This exercises the missing-pair path without underflow. A symmetric call supplying imaginary outputs can check the documented imaginary-slot behavior directly.

**Fix:** Apply the independent pair checks to the determinism calls, check every component of both coordinate vectors, and add an incomplete-basis regression covering status, outcome, count, retained pairs and every missing output field. Make the imaginary-slot implementation and documentation agree. Alternatively, delimit the test-coverage statement precisely where the stronger checks are intentionally omitted.

## Non-blocking observations

- `eigen.h:1524–1536` tries only two pseudo-random replacements after a supplied start fails, although the documentation describes three. The coordinate fallback still follows.
- `tests/multiplicity_test.cc:351–372` covers the small badly scaled example. The separate large-float-order regression from finding 2 is absent. A focused test of the invariance cap would provide inexpensive protection against its removal.
- `tests/methods_test.cc:195–201` still expresses vector proximity through the absolute inner product. A direct sign-adjusted distance check would match the stated metric more clearly.
- `tests/multiplicity_test.cc:149–191` would benefit from a separate check that all three clustered float eigenvalues are resolved.
- `tests/decisions_test.cc:98` refers to the eigenvector of \(3a\) in the unrelated zero-iteration convergence fixture.

## Scope and records

I reviewed the committed range `aab8a60..8c3d8a71c73d`, including both commit messages, the node brief, the proposed claim, the implementation, tests and previous review record. The brief's subject matches the requested digest. The previous report's recorded SHA-256 matches its committed contents.

The changes are confined to the declared output and the node's own research records. Replacing the former generalised nonsymmetric refusal with supported calls is consistent with A1. I found no unrelated test weakening, layer violation or new dependency. The independent spectral constructions and long-double residual calculations remain appropriate.

The claim remains proposed with no passing test evidence attached. The described development and mutation runs are unrecorded and were not treated as passing evidence. I did not build the project or run ctest.

VERDICT: return
