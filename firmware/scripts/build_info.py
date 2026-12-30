"""Version and Git commit of the firmware sources."""

import subprocess
from pathlib import Path

FIRMWARE_DIR = Path(__file__).resolve().parent.parent


def _git(*args):
    try:
        result = subprocess.run(
            ["git", *args], cwd=FIRMWARE_DIR, capture_output=True, text=True, check=True
        )
    except (OSError, subprocess.CalledProcessError):
        return None
    return result.stdout.strip()


def semver():
    return (FIRMWARE_DIR / "VERSION").read_text(encoding="utf-8").strip()


def git_commit():
    """Short hash, with "-dirty" if tracked files below firmware/ are modified."""
    commit = _git("rev-parse", "--short=8", "HEAD")
    if not commit:
        return "unknown"
    dirty = _git("status", "--porcelain", "--untracked-files=no", "--", ".")
    return commit + ("-dirty" if dirty else "")
