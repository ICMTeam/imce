SUBJECT: f9727920a42e4774efc2065b0501c5a86fd9982254713d6e09aba50028033fbe

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

At `e6a8ce7`, review 2 findings 1, 2, 4, 5, 6 and 7 are resolved. Finding 3 remains incomplete, and the coordinate-test rewrite dropped a separate regression check.

1. [element_wise.h:199](foundation/array/include/imce/foundation/array/element_wise.h#L199) — A `BufferElement` can have defaulted copy assignment and a deleted copy constructor. `Fill(out, T{})` then passes the signature but fails when the lambda copies `value`. `Transform` and `TransformReduce` likewise accept a move-only functor passed as a temporary, then fail when copying `f`. Constrain and document the copies these bodies require. Test the refusals with rvalues so parameter passing cannot mask the defect.
2. [element_wise.h:286](foundation/array/include/imce/foundation/array/element_wise.h#L286) — `Assign(out, in)` accepts a same-type element with defaulted copy construction and copy assignment but an explicitly deleted move constructor. Its call to `Transform` then fails `std::convertible_to<T, T>`, although assigning the `T` prvalue returned by `ConvertTo` is valid. Check the actual cast-and-assignment expression in `Transform` and instantiate this `Assign` case in a test.
3. [element_wise.h:262](foundation/array/include/imce/foundation/array/element_wise.h#L262) and [element_wise.h:325](foundation/array/include/imce/foundation/array/element_wise.h#L325) — Passing an `IMCE_HOST_DEVICE` free function by name deduces a function pointer. The closure copies its host address into CUDA work, where the indirect call is invalid. Require a device-callable function object for this path and cover the raw-pointer refusal for both operations.
4. [array_test.cc:245](foundation/array/tests/array_test.cc#L245) — The new six-value check verifies both coordinate writes, but it drops the previous `right.AtLinear(1) == 4` assertion. An `AtLinear` that reverses linear numbering would now pass because the element-wise operations visit every coordinate through the same permutation. Keep the new storage check and restore the independent linear read. This restores coverage required by binding rule 3.

**Non-blocking.** The interface probe and mutants match their claim. The port attribution, notice, changed paths and layer dependencies are in scope. Correct “It result” to “Its result” at `element_wise.h:219`. This was a read-only review. The evidence runs remain pending.

VERDICT: return
