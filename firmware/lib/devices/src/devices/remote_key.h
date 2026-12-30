// Buttons of a remote control and of a hub: the value of the button events.
#pragma once

#include <cstdint>

namespace lpu {

// Device::typeName() of devices that need a screen of their own.
constexpr char kHubType[] = "hub";
constexpr char kRemoteType[] = "remote";

// Side A is the left one, with the plus buttons at the top. A hub has only the green one.
enum class RemoteKey : uint8_t { Green, APlus, AStop, AMinus, BPlus, BStop, BMinus };
constexpr int kRemoteKeyCount = 7;

// Name in the program format (docs/program-format.md, trigger "button"), e.g. "a.stop".
const char* remoteKeyName(RemoteKey key);

}  // namespace lpu
