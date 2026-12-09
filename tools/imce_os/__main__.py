# SPDX-License-Identifier: Apache-2.0
"""Entry point for ``python3 -m imce_os``."""

import sys

from .cli import main

sys.exit(main())
