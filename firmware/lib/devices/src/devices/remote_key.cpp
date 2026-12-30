#include "devices/remote_key.h"

namespace lpu {

const char* remoteKeyName(RemoteKey key) {
  switch (key) {
    case RemoteKey::Green:
      return "green";
    case RemoteKey::APlus:
      return "a+";
    case RemoteKey::AStop:
      return "a.stop";
    case RemoteKey::AMinus:
      return "a-";
    case RemoteKey::BPlus:
      return "b+";
    case RemoteKey::BStop:
      return "b.stop";
    case RemoteKey::BMinus:
      return "b-";
  }
  return "?";
}

}  // namespace lpu
