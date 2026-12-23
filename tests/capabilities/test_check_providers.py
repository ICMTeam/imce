# SPDX-License-Identifier: Apache-2.0
"""Mutants of ADR 0016 and the manifest that check_providers.py must refuse.

Each case copies the repository's ADR 0016, docs/capabilities.yaml,
modules.csv and contexts into a temporary root, alters one fact and
expects the failure that names it; the unaltered copy passes.
"""

from __future__ import annotations

import shutil
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_providers as cp  # noqa: E402

REPO = Path(__file__).resolve().parents[2]
COPIED = [cp.ADR, "docs/capabilities.yaml", "docs/architecture/modules.csv", "research/contexts"]


class ProviderCheckTests(unittest.TestCase):
    def setUp(self) -> None:
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        for rel in COPIED:
            src, dst = REPO / rel, self.root / rel
            dst.parent.mkdir(parents=True, exist_ok=True)
            if src.is_dir():
                shutil.copytree(src, dst)
            else:
                shutil.copyfile(src, dst)

    def edit(self, rel: str, old: str, new: str) -> None:
        path = self.root / rel
        text = path.read_text(encoding="utf-8")
        self.assertIn(old, text)
        path.write_text(text.replace(old, new, 1), encoding="utf-8")

    def assertFails(self, needle: str) -> None:
        failures = cp.check(self.root)
        self.assertTrue(any(needle in f for f in failures), f"{needle!r} not in {failures}")

    def test_repository_copy_passes(self) -> None:
        self.assertEqual(cp.check(self.root), [])

    def test_status(self) -> None:
        self.edit(cp.ADR, "| Status | Accepted |", "| Status | Proposed |")
        self.assertFails("status is not Accepted")

    def test_missing_provider(self) -> None:
        text = (self.root / cp.ADR).read_text(encoding="utf-8")
        row = next(l for l in text.splitlines() if l.startswith("| HDF5 |"))
        self.edit(cp.ADR, row + "\n", "")
        self.assertFails("expected one row each of")

    def test_duplicate_provider(self) -> None:
        text = (self.root / cp.ADR).read_text(encoding="utf-8")
        row = next(l for l in text.splitlines() if l.startswith("| FFTW |"))
        self.edit(cp.ADR, row + "\n", row + "\n" + row + "\n")
        self.assertFails("expected one row each of")

    def test_default_on(self) -> None:
        self.edit(cp.ADR, "| `IMCE_WITH_LAPACK` | OFF |", "| `IMCE_WITH_LAPACK` | ON |")
        self.assertFails("LAPACK: default must be OFF")

    def test_option_name(self) -> None:
        self.edit(cp.ADR, "`IMCE_WITH_CUFFT`", "`IMCE_USE_CUFFT`")
        self.assertFails("cuFFT: option must be `IMCE_WITH_CUFFT`")

    def test_implementation_must_name_a_foundation_module(self) -> None:
        self.edit(cp.ADR, "`foundation.fft` transforms on the host", "transforms on the host")
        self.assertFails("FFTW: the IMCE implementation must name foundation modules")
        self.edit(cp.ADR, "`foundation.sparse` formats", "`foundation.nothing` formats")
        self.assertFails("cuSPARSE: the IMCE implementation must name foundation modules")

    def test_node_outside_foundation(self) -> None:
        self.edit(cp.ADR, "| CTX-F-DATAIO |", "| CTX-K-DIRECT |")
        self.assertFails("HDF5: node CTX-K-DIRECT must have an output under foundation/")

    def test_interface_only_node(self) -> None:
        # Review finding F8: interface files alone are no implementation.
        (self.root / "research/contexts/CTX-IFACE.yaml").write_text(
            "id: CTX-IFACE\nmodules: [foundation.fft]\n"
            "outputs:\n  paths: [research/interfaces/fft.json]\n", encoding="utf-8")
        self.edit(cp.ADR, "| `foundation.fft` transforms on the host | CTX-F-FFT |",
                  "| `foundation.fft` transforms on the host | CTX-IFACE |")
        self.assertFails("FFTW: node CTX-IFACE must have an output under foundation/")

    def test_node_must_build_the_named_module(self) -> None:
        # Review finding F8: OpenMP owned by a node that does not build foundation.runtime.
        self.edit(cp.ADR, "`ParallelReduce` | CTX-F-EXEC-2 |", "`ParallelReduce` | CTX-F-FFT |")
        self.assertFails("OpenMP: node CTX-F-FFT does not build foundation.runtime")

    def test_fftw_release_restriction(self) -> None:
        # Review finding F8: the restriction is checked, not only reviewed.
        self.edit(cp.ADR, "are built with FFTW OFF", "may be built with FFTW ON")
        self.assertFails("does not state that IMCE's release artifacts (H4) are built with FFTW OFF")

    def test_unknown_node(self) -> None:
        self.edit(cp.ADR, "| CTX-F-SPARSE |", "| CTX-NONE |")
        self.assertFails("cuSPARSE: node CTX-NONE is not a context")

    def test_columns(self) -> None:
        self.edit(cp.ADR, "| Provider | Kind |", "| Provider | Type |")
        self.assertFails("Decision table columns")

    def test_manifest_provider_of_another_node(self) -> None:
        self.edit("docs/capabilities.yaml", "  owner: CTX-K-DIRECT\n",
                  "  providers: [lapack]\n  owner: CTX-K-DIRECT\n")
        self.assertFails("kernels.direct-solves: provider lapack belongs to CTX-F-FACTOR")

    def test_manifest_must_name_every_provider(self) -> None:
        self.edit("docs/capabilities.yaml", "  providers: [hdf5]\n", "")
        self.assertFails("docs/capabilities.yaml: providers named")


if __name__ == "__main__":
    unittest.main()
