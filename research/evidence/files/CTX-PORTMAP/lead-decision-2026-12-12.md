# Lead decision: rights in MdeCpp

Date: 2026-12-12
By: the IMCE project lead, who is the owner of the MdeCpp repository on
GitHub (`escapetiger`, https://github.com/escapetiger/MdeCpp)
Recorded by: the CTX-PORTMAP lane (claude), from the lead's instructions of
2026-12-12, which quote the statement verbatim
Node: CTX-PORTMAP, acceptance item A2

## Statement

Verbatim, as the lead wrote it on 2026-12-12:

> MdeCpp所有权利都是我自己的。

Translation: "All rights in MdeCpp are my own."

## Context

On 2026-12-12 the lead re-pinned MdeCpp in `docs/references.lock` to
commit `29ceef487397beb5d65022a3757cd20f03abf60e`, which adds an Apache
License 2.0 `LICENSE` file to MdeCpp (PR #23 of IMCE). At that commit 195
MdeCpp files carry a copyright line followed by "All rights reserved. See
files LICENSE for details.": 182 with "Copyright (C) 2025, MdeCpp team."
and 13 with "Copyright (C) 2025, Xiamen University, School of Mathematical
Sciences.".

The lead's statement covers those 195 files, the 13 with the Xiamen
University line included: their rights are the lead's, and the lead
licenses them under the Apache-2.0 `LICENSE` at `29ceef4`. Together with
that `LICENSE`, this statement is the evidence that MdeCpp is Apache-2.0
(acceptance item A2 of CTX-PORTMAP). It also backs the sentence of ADR 0001,
decision 1, that "All MdeCpp authors have agreed to Apache-2.0".

## What it does not cover

Third-party material inside MdeCpp is not the lead's and is not covered by
the statement. It keeps its own terms and is handled file by file in
`docs/port-map.md`, section 3, item 5:

- `CMakeLists.txt` and `config/cmake/modules/MdeCppCmakeUtilities.cmake`,
  modified from MFEM;
- `config/test.mk`, Lawrence Livermore National Security, BSD-3;
- `config/cmake/modules/FindMKL.cmake`, CMake's BSD 3-Clause licence;
- the PCG32 implementation in `random/generator.h`, by Melissa O'Neill,
  Apache-2.0;
- `random/data/sobol.txt` and `random/data/sobol.bin`, Sobol direction
  numbers with no stated origin.

## Decision

MdeCpp at `29ceef487397beb5d65022a3757cd20f03abf60e` is Apache-2.0 and is
cleared for copying, except the third-party material above, which is
excluded or cleared under its own licence as `docs/port-map.md` and
`NOTICE` state.
