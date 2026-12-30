// Firmware version, embedded at build time by scripts/pre_build.py.
#pragma once

namespace lpu {

struct Version {
  const char* semver;  // content of firmware/VERSION, e.g. "0.1.0"
  const char* commit;  // short Git hash, "-dirty" appended for modified sources
  const char* env;     // PlatformIO environment, e.g. "core2"
};

const Version& firmwareVersion();

}  // namespace lpu
