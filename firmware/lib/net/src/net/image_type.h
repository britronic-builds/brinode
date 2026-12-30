// Tells firmware and file system images apart by their first bytes, so that /update needs
// only one upload field and a wrong file cannot destroy anything.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace lpu {

enum class ImageType : uint8_t { Unknown, Firmware, FileSystem };

constexpr size_t kImageHeaderSize = 16;  // bytes detectImageType() needs

inline ImageType detectImageType(const uint8_t* data, size_t length) {
  if (length < kImageHeaderSize) return ImageType::Unknown;
  // ESP32 application image: magic byte (esp_image_header_t).
  if (data[0] == 0xE9) return ImageType::Firmware;
  // LittleFS superblock: revision, tag, then its name (littlefs SPEC.md).
  if (memcmp(data + 8, "littlefs", 8) == 0) return ImageType::FileSystem;
  return ImageType::Unknown;
}

}  // namespace lpu
