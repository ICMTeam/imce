# SPDX-License-Identifier: Apache-2.0
"""Writes the include fixtures whose bytes Git would not keep as written.

    python3 -I write_fixtures.py <directory>

Creates <directory>/cr_only (lines ended by a lone CR) and
<directory>/bom (a UTF-8 byte order mark before a first-line directive),
each with one upward include of foundation into kernels in
foundation/src/a.cc, replacing what was there.
"""

import os
import shutil
import sys

FIXTURES = {
    "cr_only": (b"// SPDX-License-Identifier: Apache-2.0\r"
                b"// Fixture: lines ended by a lone CR.\r"
                b"#include <imce/kernels/layer.h>\r"),
    "bom": (b"\xef\xbb\xbf#include <imce/kernels/layer.h>\n"
            b"// SPDX-License-Identifier: Apache-2.0\n"
            b"// Fixture: a byte order mark before the directive.\n"),
}


def main(argv):
    if len(argv) != 1:
        print(__doc__, file=sys.stderr)
        return 2
    for name, data in FIXTURES.items():
        root = os.path.join(argv[0], name)
        shutil.rmtree(root, ignore_errors=True)
        os.makedirs(os.path.join(root, "foundation", "src"))
        with open(os.path.join(root, "foundation", "src", "a.cc"), "wb") as f:
            f.write(data)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
