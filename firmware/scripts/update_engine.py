"""Copies the engine of BriCode to lib/bricode. That repository is private, so neither the
CI nor another PC could download it as a dependency. Do not change the copy, change the original.

Usage:  python scripts/update_engine.py ../../bricode
"""

import shutil
import sys
from pathlib import Path

from update_web import git

TARGET = Path(__file__).resolve().parent.parent / "lib" / "bricode"


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    source = Path(sys.argv[1]).resolve()
    if git(source, "status", "--porcelain"):
        sys.exit(f"{source} has changes that are not committed")
    commit = git(source, "rev-parse", "HEAD")
    shutil.rmtree(TARGET, ignore_errors=True)
    shutil.copytree(source / "src", TARGET / "src")
    for name in ("library.json", "LICENSE", "NOTICE"):
        shutil.copy(source / name, TARGET / name)
    # Formatted by the rules of BriCode.
    (TARGET / ".clang-format").write_text("DisableFormat: true\nSortIncludes: Never\n",
                                          newline="\n")
    (TARGET / "version.txt").write_text(f"bricode {commit}\n", newline="\n")
    print(f"{TARGET}: bricode {commit[:7]}")


if __name__ == "__main__":
    main()
