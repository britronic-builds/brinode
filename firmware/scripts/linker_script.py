"""Frees instruction RAM on the ESP32: moves parts of the C library to flash.

Wi-Fi, Bluetooth and PSRAM support together need slightly more than the 128 kB there are. The
Arduino core is built with CONFIG_SPIRAM_CACHE_LIB{TIME,FILE,IO}_IN_IRAM, which keeps rarely used
functions of the C library in that memory. ESP-IDF allows them in flash as well; the options
cannot be changed here because the core is precompiled. So this script writes a copy of the
linker script without them. It affects only the functions listed below: dates and buffered files,
which nobody calls while the flash is not accessible.
"""

import re

MOVED = (
    # dates (LIBTIME)
    "asctime", "asctime_r", "ctime", "ctime_r", "gettzinfo", "gmtime", "gmtime_r", "lcltime",
    "lcltime_r", "mktime", "month_lengths", "strftime", "strptime", "timelocal", "tzcalc_limits",
    "tzlock", "tzset", "tzset_r", "tzvars",
    # FILE (LIBFILE, LIBIO)
    "fclose", "fflush", "findfp", "fvwrite", "fwalk", "makebuf", "refill", "sccl", "wbuf",
    "wsetup",
)


def move_to_flash(script):
    """Returns the changed linker script. Raises ValueError if it looks different than in the
    version of the Arduino core that is pinned in platformio.ini."""
    for name in MOVED:
        pattern = f"*libc.a:libc_a-{name}.*"
        script, removed = re.subn(
            r"^[ \t]*" + re.escape(pattern) + r"\(\.literal[^)]*\)\n", "", script, flags=re.MULTILINE)
        if removed != 1:
            raise ValueError(f"{removed} rules for the code of {name}, expected 1")

        # The rule that collects the rest of the code for the flash leaves them out by name.
        lines = script.split("\n")
        changed = 0
        for index, line in enumerate(lines):
            if "EXCLUDE_FILE(" in line and ".literal" in line and pattern in line:
                lines[index] = line.replace(" " + pattern, "")
                changed += 1
        if changed != 1 or any(".literal" in line and pattern in line for line in lines):
            raise ValueError(f"{changed} flash rules leave out {name}, expected 1")
        script = "\n".join(lines)
    return script
