// Protection of POST /update against other web sites: a browser that is logged in here
// would send the password along with a request that a foreign page triggers.
#pragma once

#include <cstring>

namespace lpu {

// `origin` as sent by browsers ("http://train.local"), empty for other clients; `host` is
// the Host header of the same request.
inline bool isSameOrigin(const char* origin, const char* host) {
  if (origin[0] == '\0') return true;
  static constexpr char kScheme[] = "http://";
  if (strncmp(origin, kScheme, sizeof(kScheme) - 1) != 0) return false;
  return strcmp(origin + sizeof(kScheme) - 1, host) == 0;
}

}  // namespace lpu
