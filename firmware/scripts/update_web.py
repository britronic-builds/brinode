"""Puts the web interface of BriCode and our own pages for its parent area (web/) into data/www,
from where they go into the file system image. Needs a checkout of britronic-builds/bricode and Node.js; the result is committed, so that
nobody else needs either.

Usage:  python scripts/update_web.py ../../bricode
        python scripts/update_web.py --own-pages      only what is in web/, needs neither
"""

import gzip
import hashlib
import json
import re
import shutil
import subprocess
import sys
from pathlib import Path

TARGET = Path(__file__).resolve().parent.parent / "data" / "www"
OWN_PAGES = Path(__file__).resolve().parent.parent.parent / "web"
OWN_FILES = ("brinode.js", "parent/devices.js", "parent/texts.js")
# Name and picture on the home screen of a tablet, in place of those of BriCode.
APP_FILES = ("app.json", "app-icon.png")
ICON_SET = "example-train"  # project.iconset in lib/play/src/play/trains.cpp


def git(source, *args):
    return subprocess.run(["git", "-C", str(source), *args], check=True, capture_output=True,
                          text=True).stdout.strip()


def pack(source, target):
    """Copies a directory with every file compressed, always to the same bytes."""
    for path in sorted(source.rglob("*")):
        if path.is_file():
            write(target / path.relative_to(source), path.read_bytes())


def write(path, content):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.with_name(path.name + ".gz").write_bytes(
        gzip.compress(content, compresslevel=9, mtime=0))


def add_own_pages(target=TARGET):
    """Our start script takes the place of the one of BriCode. The second line of version.txt
    tells whether a device has these pages."""
    digest = hashlib.sha256()
    for name in OWN_FILES:
        # The same bytes on Windows, where Git may have changed the line ends.
        content = (OWN_PAGES / name).read_bytes().replace(b"\r\n", b"\n")
        digest.update(content)
        write(target / name, content)
    for name in APP_FILES:
        content = (OWN_PAGES / "app" / name).read_bytes()
        if not name.endswith(".png"):
            content = content.replace(b"\r\n", b"\n")
        digest.update(content)
        write(target / name, content)
    title = json.loads((OWN_PAGES / "app" / "app.json").read_text(encoding="utf-8"))["name"]
    page = gzip.decompress((target / "index.html.gz").read_bytes()).decode()
    if "./brinode.js" not in page:
        if page.count('src="./index.js"') != 1:
            sys.exit("the start page of BriCode has changed, see add_own_pages()")
        page = page.replace('src="./index.js"', 'src="./brinode.js"')
        (target / "index.js.gz").unlink()
    page = re.sub(r"<title>.*?</title>", lambda _: f"<title>{title}</title>", page)
    write(target / "index.html", page.encode())
    version = target / "version.txt"
    engine = re.match(r"bricode \w+", version.read_text(encoding="utf-8")).group()
    version.write_text(f"{engine}\npages {digest.hexdigest()[:12]}\n", encoding="utf-8",
                       newline="\n")


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    if sys.argv[1] == "--own-pages":
        return add_own_pages()
    source = Path(sys.argv[1]).resolve()
    if git(source, "status", "--porcelain"):
        sys.exit(f"{source} has changes that are not committed")
    npm = shutil.which("npm") or sys.exit("npm not found")
    for command in (["ci"], ["run", "build"]):
        subprocess.run([npm, *command], cwd=source / "web", check=True)
    shutil.rmtree(TARGET, ignore_errors=True)
    pack(source / "web" / "dist", TARGET)
    pack(source / "web" / "iconsets" / ICON_SET, TARGET / "iconsets" / ICON_SET)
    commit = git(source, "rev-parse", "HEAD")
    (TARGET / "version.txt").write_text(f"bricode {commit}\n", encoding="utf-8", newline="\n")
    add_own_pages()
    size = sum(path.stat().st_size for path in TARGET.rglob("*") if path.is_file())
    print(f"{TARGET}: {size / 1024:.0f} kB, bricode {commit[:7]}")


if __name__ == "__main__":
    main()
