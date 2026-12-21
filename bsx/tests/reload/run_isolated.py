# SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
"""Keep DLL fixtures alive through process exit, then remove them, even on failure."""
from pathlib import Path
import subprocess
import sys
import tempfile


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="reload-", dir=Path.cwd()) as root:
        # Windows locks the active plugin until the child exits. Leave time
        # before CTest's outer deadline to reap the child and clean up.
        result = subprocess.run(sys.argv[2:], cwd=root, timeout=int(sys.argv[1]))
    sys.exit(result.returncode)
