#include "core/network.h"

#include <cstdio>
#include <cstring>

namespace lpu {

void WifiNetworkList::add(const char* ssid, int8_t rssi, bool secured) {
  if (!ssid || ssid[0] == '\0' || strlen(ssid) >= kSsidSize) return;
  for (size_t i = 0; i < count_; ++i) {
    if (strcmp(networks_[i].ssid, ssid) != 0) continue;
    if (networks_[i].rssi >= rssi) return;
    // Stronger access point of a known network: remove, then insert at its new place.
    for (size_t j = i + 1; j < count_; ++j) networks_[j - 1] = networks_[j];
    --count_;
    break;
  }
  size_t position = count_;
  while (position > 0 && networks_[position - 1].rssi < rssi) --position;
  if (position >= kCapacity) return;
  if (count_ < kCapacity) ++count_;
  for (size_t i = count_ - 1; i > position; --i) networks_[i] = networks_[i - 1];
  WifiNetwork& entry = networks_[position];
  snprintf(entry.ssid, sizeof(entry.ssid), "%s", ssid);
  entry.rssi = rssi;
  entry.secured = secured;
}

}  // namespace lpu
