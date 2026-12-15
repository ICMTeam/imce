SUBJECT: 60b6dfcd9250399da817e143672ee70693979520acfac66e389378696b75191b

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**Blocking findings**

1. `kernels/time/tests/step_test.cc:446–447`, `research/claims/CLM-TIME-ORDERS.yaml:26` — The “below a tie” case is below **−d/2**, with magnitude above d/2. The claimed case just below positive d/2 is missing. Add `dt=(1+2^-52)2^-500`, `a=0`, `b=(1-2^-52)2^-574`, expecting zero. The exact product is `(1-2^-104)d/2`.

2. `kernels/time/tests/step_test.cc:413,423,484`, `research/claims/CLM-TIME-ORDERS.yaml:24–27` — The random comparison does not establish bitwise equality. `ASSERT_EQ` equates signed zeros, and adding the increment to positive zero loses a negative zero. Compare `HalfStepTimesSum` directly with `ExactHalfProduct` using `std::bit_cast<std::uint64_t>` for every case, retaining the existing step assertions.

**Non-blocking**

Review 6’s underflow is fixed. The rounding correction and independent integer oracle appear sound. A1–A4 coverage, reference hashes, scope and layer dependencies are otherwise consistent. The compiler/configuration matrix remains unverified. No builds, configuration or tests were run.

VERDICT: return
