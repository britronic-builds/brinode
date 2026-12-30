"""Writes the licenses of everything that is linked into the firmware into one text file.

MIT, BSD, Apache-2.0 and LGPL want their texts to accompany the binary files. The texts of
the libraries come from the packages that PlatformIO has actually used, so build first:

    python scripts/third_party_licenses.py <output file> <environment>...
"""

import re
import sys
from pathlib import Path

FIRMWARE = Path(__file__).resolve().parent.parent
LICENSE_NAME = re.compile(r"(.*licen[cs]e.*|copying.*|copyrights?|notice)(\.txt|\.md)?", re.I)
SUFFIXES = {"", ".txt", ".md"}
RULE = "=" * 88

INTRO = """\
Licenses of BriNode and of the third-party software in its firmware images

BriNode is free software under version 3 of the GNU General Public License. Source code
and build instructions: https://github.com/britronic-builds/brinode
The Arduino core, ESPAsyncWebServer and AsyncTCP are under the LGPL: with the source code
and PlatformIO the firmware can be rebuilt with changed versions of them.
"""


def license_files(folder):
    """The license files below a folder, those of the folder itself first."""
    files = [path for path in folder.rglob("*")
             if path.is_file() and path.suffix.lower() in SUFFIXES
             and LICENSE_NAME.fullmatch(path.name)]
    return sorted(files, key=lambda path: (len(path.relative_to(folder).parts), str(path)))


def collect(firmware, environments):
    """Pairs of heading and text. A package without a license file is an error."""
    found = [(f"BriNode: {name}", firmware.parent / name) for name in ("NOTICE", "LICENSE")]
    fonts = firmware / "lib/ui/src/ui/fonts"
    found += [(f"Fonts: {path.name}", path) for path in license_files(fonts)]
    packages = {}
    for environment in environments:
        for folder in sorted((firmware / ".pio/libdeps" / environment).iterdir()):
            if folder.is_dir():
                packages.setdefault(folder.name, folder)
    for name, folder in sorted(packages.items()):
        files = license_files(folder)
        if not files:
            raise SystemExit(f"{name}: no license file in the package")
        found += [(f"{name}: {path.relative_to(folder).as_posix()}", path) for path in files]
    found += [(f"ESP32 platform: {path.stem}", path)
              for path in sorted((firmware / "licenses").glob("*.txt"))]
    return [(heading, path.read_text(encoding="utf-8").strip()) for heading, path in found]


def render(sections):
    """One text; a license that occurs again is only referred to."""
    first = {}
    parts = [INTRO]
    for heading, text in sections:
        body = f'The same text as under "{first[text]}".' if text in first else text
        first.setdefault(text, heading)
        parts.append(f"{RULE}\n{heading}\n{RULE}\n\n{body}\n")
    return "\n".join(parts)


if __name__ == "__main__":
    output, *environments = sys.argv[1:]
    Path(output).write_text(render(collect(FIRMWARE, environments)), encoding="utf-8")
