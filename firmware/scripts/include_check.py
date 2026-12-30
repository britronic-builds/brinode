"""Finds headers of our libraries that have the same path as one of a downloaded library.

Windows and macOS ignore upper and lower case in file names: there, "devices/device.h" may
open "devices/Device.h" of another library, depending on the order of the include paths. Linux
does not notice. So every build compares the names without regard to case.
"""

from pathlib import Path

HEADERS = (".h", ".hpp", ".inl")


def include_root(library):
    """The directory whose content is on the include path, as PlatformIO chooses it."""
    return library / "src" if (library / "src").is_dir() else library


def headers(root):
    """Path below the root in lower case -> file."""
    return {path.relative_to(root).as_posix().lower(): path
            for path in sorted(root.rglob("*")) if path.suffix.lower() in HEADERS}


def roots(directory):
    """Include directories of all libraries in a directory."""
    if not directory.is_dir():
        return
    for library in sorted(directory.iterdir()):
        if library.is_dir():
            yield include_root(library)
            if (library / "include").is_dir():
                yield library / "include"


def collisions(own_roots, foreign_roots):
    """List of (our header, header of the other library)."""
    own = {}
    for root in own_roots:
        own.update(headers(root))
    return [(own[name], path) for root in foreign_roots
            for name, path in headers(root).items() if name in own]


def check(project_dir, libdeps_dir):
    project_dir = Path(project_dir)
    own = [*roots(project_dir / "lib"), project_dir / "src", project_dir / "include"]
    return collisions(own, roots(Path(libdeps_dir)))
