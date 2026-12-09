# SPDX-License-Identifier: Apache-2.0
"""Exercise the lane's first-match branch table in the imce-dev skill."""

import fnmatch
import re
import unittest
from pathlib import Path


class GateResumeTests(unittest.TestCase):
    def test_interrupted_lane_uses_its_reserved_action(self) -> None:
        root = Path(__file__).resolve().parents[2]
        skill = (root / ".claude/skills/imce-dev/SKILL.md").read_text(encoding="utf-8")
        rules = re.findall(r"^\| `([^`]+)` \| `([^`]+)` \|$", skill, re.MULTILINE)
        for branch, expected in [
            ("ctx/gate-M5-2027-03-07", "gate"),
            ("ctx/gate-repair-M5-2027-03-07", "gate-repair"),
            ("ctx/gate-repair-2027-03-07", "gate-repair"),
            ("ctx/repair-2026-12-09", "repair"),
            ("ctx/gate-m1", "resume"),
            ("ctx/h4-release", "resume"),
            ("main", "choose"),
            ("", "choose"),  # detached worker
        ]:
            with self.subTest(branch=branch):
                action = next((a for pattern, a in rules if fnmatch.fnmatchcase(branch, pattern)), None)
                self.assertEqual(action, expected)
