#include "storage/device_config.h"

#include <cstdio>
#include <cstring>

namespace lpu {

namespace {

// First line. Another number stands for a format this firmware does not know.
constexpr char kHeader[] = "devices 1";
constexpr char kAutomatic[] = "*";
constexpr char kNone[] = "-";

template <size_t Size>
void copy(char (&out)[Size], const char* value) {
  snprintf(out, Size, "%s", value);
}

bool isId(const char* id) {
  const size_t length = strlen(id);
  if (length < 2 || length >= kStoredIdSize) return false;
  for (const char* c = id; *c; ++c) {
    const bool letter = (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z');
    if (!letter && !(*c >= '0' && *c <= '9') && *c != '-') return false;
  }
  return true;
}

const char* kindName(DeviceKind kind) { return kind == DeviceKind::Hub ? "train" : "remote"; }

const char* sideText(const SideTarget& side) {
  switch (side.mode) {
    case SideTarget::Mode::Automatic:
      return kAutomatic;
    case SideTarget::Mode::None:
      return kNone;
    case SideTarget::Mode::Device:
      return side.device;
  }
  return kNone;
}

bool parseSide(const char* text, SideTarget& side) {
  side = SideTarget();
  if (strcmp(text, kAutomatic) == 0) return true;
  if (strcmp(text, kNone) == 0) {
    side.mode = SideTarget::Mode::None;
    return true;
  }
  if (!isId(text)) return false;
  side.mode = SideTarget::Mode::Device;
  copy(side.device, text);
  return true;
}

bool isLimit(int percent) { return percent >= kMinMotorLimit && percent <= kMaxMotorLimit; }

}  // namespace

void copyDisplayName(char (&out)[kDisplayNameSize], const char* name) {
  size_t length = 0;
  for (; name[length] && length < kDisplayNameSize - 1; ++length) {
    const auto c = static_cast<unsigned char>(name[length]);
    out[length] = c < 0x20 || c == 0x7F ? ' ' : name[length];
  }
  // Cut off within a letter: remove its first bytes as well.
  while (length > 0 && (static_cast<unsigned char>(name[length]) & 0xC0) == 0x80) --length;
  out[length] = '\0';
}

bool belongsTo(const char* device, const char* owner) {
  const size_t length = strlen(owner);
  return length > 0 && strncmp(device, owner, length) == 0 &&
         (device[length] == '\0' || device[length] == '-');
}

PairedDevice* DeviceConfig::find(const char* id) {
  for (size_t i = 0; i < count_; ++i) {
    if (strcmp(devices_[i].id, id) == 0) return &devices_[i];
  }
  return nullptr;
}

const PairedDevice* DeviceConfig::find(const char* id) const {
  return const_cast<DeviceConfig*>(this)->find(id);
}

PairedDevice* DeviceConfig::add(const char* id, DeviceKind kind, const char* name) {
  if (PairedDevice* known = find(id)) return known;
  if (count_ >= kMaxDevices || !isId(id)) return nullptr;
  PairedDevice device;
  copy(device.id, id);
  device.kind = kind;
  copyDisplayName(device.name, name);
  device.symbol = kind == DeviceKind::Remote ? DeviceSymbol::Remote : DeviceSymbol::Train;
  for (unsigned number = 1; number <= kMaxDevices; ++number) {
    snprintf(device.role, sizeof(device.role), "%s%u", kindName(kind), number);
    bool used = false;
    for (size_t i = 0; i < count_; ++i) used = used || strcmp(devices_[i].role, device.role) == 0;
    if (!used) break;
  }
  devices_[count_] = device;
  return &devices_[count_++];
}

bool DeviceConfig::remove(const char* id) {
  if (!find(id)) return false;
  size_t kept = 0;
  for (size_t i = 0; i < count_; ++i) {
    if (strcmp(devices_[i].id, id) == 0) continue;
    if (kept != i) devices_[kept] = devices_[i];
    // Free for the device that replaces it.
    for (SideTarget& side : devices_[kept].sides) {
      if (side.mode == SideTarget::Mode::Device && belongsTo(side.device, id)) side = SideTarget();
    }
    ++kept;
  }
  count_ = kept;
  size_t keptLimits = 0;
  for (size_t i = 0; i < limitCount_; ++i) {
    if (!belongsTo(limits_[i].motor, id)) limits_[keptLimits++] = limits_[i];
  }
  limitCount_ = keptLimits;
  return true;
}

int DeviceConfig::motorLimit(const char* motor) const {
  for (size_t i = 0; i < limitCount_; ++i) {
    if (strcmp(limits_[i].motor, motor) == 0) return limits_[i].percent;
  }
  return kMaxMotorLimit;
}

bool DeviceConfig::setMotorLimit(const char* motor, int percent) {
  if (!isLimit(percent) || !isId(motor)) return false;
  size_t index = 0;
  while (index < limitCount_ && strcmp(limits_[index].motor, motor) != 0) ++index;
  if (index >= kMaxLimits) return false;
  if (index == limitCount_) {
    copy(limits_[index].motor, motor);
    ++limitCount_;
  }
  limits_[index].percent = static_cast<uint8_t>(percent);
  return true;
}

// Lines, separated by blanks. The name comes last because it may contain blanks itself:
//   device <id> <train|remote> <role> <symbol> <name>
//   remote <id> <step> <green stops: 0|1> <side A> <side B>   (ID, "*" automatic, "-" none)
//   speeds <id> <slow> <medium> <fast>   (percent, only if changed)
//   sound <id> <locomotive>   (only if it is not the first one)
//   limit <motor> <percent>
size_t DeviceConfig::format(char* out, size_t outSize) const {
  size_t used = 0;
  const auto add = [&](int length) {
    if (length > 0) used += static_cast<size_t>(length);
    if (used >= outSize) used = outSize - 1;
  };
  add(snprintf(out, outSize, "%s\n", kHeader));
  for (size_t i = 0; i < count_; ++i) {
    const PairedDevice& device = devices_[i];
    add(snprintf(out + used, outSize - used, "device %s %s %s %u %s\n", device.id,
                 kindName(device.kind), device.role, static_cast<unsigned>(device.symbol),
                 device.name));
    if (device.kind == DeviceKind::Hub) {
      if (!(device.speeds == SpeedTable())) {
        const uint8_t* percent = device.speeds.percent;
        add(snprintf(out + used, outSize - used, "speeds %s %u %u %u\n", device.id, percent[0],
                     percent[1], percent[2]));
      }
      if (device.locomotive != Locomotive::Diesel) {
        add(snprintf(out + used, outSize - used, "sound %s %u\n", device.id,
                     static_cast<unsigned>(device.locomotive)));
      }
      continue;
    }
    add(snprintf(out + used, outSize - used, "remote %s %u %u %s %s\n", device.id,
                 static_cast<unsigned>(device.stepPercent), device.greenStops ? 1u : 0u,
                 sideText(device.sides[0]), sideText(device.sides[1])));
  }
  for (size_t i = 0; i < limitCount_; ++i) {
    add(snprintf(out + used, outSize - used, "limit %s %u\n", limits_[i].motor,
                 static_cast<unsigned>(limits_[i].percent)));
  }
  return used;
}

bool DeviceConfig::parse(const char* text, size_t& damaged) {
  damaged = 0;
  count_ = limitCount_ = 0;
  bool first = true;
  while (*text) {
    const size_t length = strcspn(text, "\n");
    char line[128];
    const bool fits = length < sizeof(line);
    snprintf(line, sizeof(line), "%.*s", static_cast<int>(length), text);
    text += length;
    // A line without its end was cut off, so its last value may be wrong.
    const bool complete = *text == '\n';
    if (complete) ++text;
    if (first) {
      if (!complete || strcmp(line, kHeader) != 0) return false;
      first = false;
    } else if (!fits || !complete || !parseLine(line)) {
      ++damaged;
    }
  }
  return !first;
}

// Widths are the sizes of the fields without their terminator; numbers have up to three digits.
bool DeviceConfig::parseLine(const char* line) {
  static_assert(kStoredIdSize == 24 && kRoleSize == 12, "adjust the widths");
  char id[kStoredIdSize];
  int end = 0;

  char kind[8];
  char role[kRoleSize];
  unsigned symbol = 0;
  if (sscanf(line, "device %23s %7s %11s %3u%n", id, kind, role, &symbol, &end) == 4) {
    const bool isRemote = strcmp(kind, kindName(DeviceKind::Remote)) == 0;
    if (!isRemote && strcmp(kind, kindName(DeviceKind::Hub)) != 0) return false;
    if (symbol >= kDeviceSymbolCount || line[end] != ' ' || !isId(role) || find(id)) return false;
    for (size_t i = 0; i < count_; ++i) {
      if (strcmp(devices_[i].role, role) == 0) return false;
    }
    PairedDevice* device = add(id, isRemote ? DeviceKind::Remote : DeviceKind::Hub, line + end + 1);
    if (!device) return false;
    copy(device->role, role);
    device->symbol = static_cast<DeviceSymbol>(symbol);
    return true;
  }

  unsigned step = 0;
  unsigned greenStops = 0;
  char sides[PairedDevice::kSides][kStoredIdSize];
  if (sscanf(line, "remote %23s %3u %1u %23s %23s%n", id, &step, &greenStops, sides[0], sides[1],
             &end) == 5) {
    PairedDevice* device = find(id);
    SideTarget targets[PairedDevice::kSides];
    if (!device || device->kind != DeviceKind::Remote || step < 1 || step > 100 || greenStops > 1 ||
        line[end] || !parseSide(sides[0], targets[0]) || !parseSide(sides[1], targets[1])) {
      return false;
    }
    device->stepPercent = static_cast<uint8_t>(step);
    device->greenStops = greenStops == 1;
    for (int i = 0; i < PairedDevice::kSides; ++i) device->sides[i] = targets[i];
    return true;
  }

  unsigned speeds[SpeedTable::kCount];
  if (sscanf(line, "speeds %23s %3u %3u %3u%n", id, &speeds[0], &speeds[1], &speeds[2], &end) ==
      4) {
    PairedDevice* device = find(id);
    if (!device || device->kind != DeviceKind::Hub || line[end]) return false;
    for (const unsigned speed : speeds) {
      if (speed < 1 || speed > 100) return false;
    }
    for (int i = 0; i < SpeedTable::kCount; ++i) {
      device->speeds.percent[i] = static_cast<uint8_t>(speeds[i]);
    }
    return true;
  }

  unsigned locomotive = 0;
  if (sscanf(line, "sound %23s %3u%n", id, &locomotive, &end) == 2) {
    PairedDevice* device = find(id);
    if (!device || device->kind != DeviceKind::Hub || line[end] || locomotive >= kLocomotiveCount) {
      return false;
    }
    device->locomotive = static_cast<Locomotive>(locomotive);
    return true;
  }

  unsigned percent = 0;
  return sscanf(line, "limit %23s %3u%n", id, &percent, &end) == 2 && !line[end] &&
         percent <= kMaxMotorLimit && setMotorLimit(id, static_cast<int>(percent));
}

}  // namespace lpu
