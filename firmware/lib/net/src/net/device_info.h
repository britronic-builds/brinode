// Content of GET /api/info (docs/device-api.md).
#pragma once

#include <cstddef>
#include <cstdint>

#include "core/network.h"
#include "core/version.h"

namespace lpu {

struct DeviceInfo {
  Version version = {"", "", ""};
  const char* board = "";
  const char* name = "";
  uint32_t bootId = 0;  // random, tells clients that the device has restarted
  uint32_t uptimeMs = 0;
  const char* resetReason = "";
  const char* partition = "";   // running app slot
  const char* lastUpdate = "";  // outcomeName()
  int updateProgress = -1;      // percent while an update is running, otherwise -1
  uint32_t heapFree = 0;        // internal RAM, bytes
  uint32_t heapMinimum = 0;
  uint32_t heapLargestBlock = 0;
  uint32_t psramFree = 0;
  bool webFiles = false;  // the file system contains the web interface
  WifiMode wifiMode = WifiMode::Off;
  const char* ssid = "";
  const char* ip = "";
  int rssi = 0;
  const char* accessPoint = "";  // BSSID
  int channel = 0;
};

constexpr size_t kDeviceInfoJsonSize = 900;

// Returns the length, 0 if `out` is too small.
size_t formatDeviceInfo(const DeviceInfo& info, char* out, size_t outSize);

const char* wifiModeName(WifiMode mode);  // as in GET /api/info

}  // namespace lpu
