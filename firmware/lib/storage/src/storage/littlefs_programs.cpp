#include "storage/littlefs_programs.h"

#if defined(ESP_PLATFORM)

#include <LittleFS.h>

#include <cstdio>
#include <cstring>

#include "core/slow_call.h"

namespace lpu {

namespace {

constexpr char kFolder[] = "/programs";
constexpr char kTemporary[] = "/programs/new.tmp";
constexpr char kSuffix[] = ".json";
constexpr size_t kPathSize = sizeof(kFolder) + ProgramId::kSize + sizeof(kSuffix);

struct Path {
  explicit Path(const char* id) { snprintf(text, sizeof(text), "%s/%s%s", kFolder, id, kSuffix); }
  char text[kPathSize];
};

// Saves the flash if the program is started again without a change.
bool isStored(const char* path, const char* text, size_t length) {
  File file = LittleFS.exists(path) ? LittleFS.open(path, "r") : File();
  if (!file || file.size() != length) return false;
  uint8_t part[64];
  for (size_t done = 0; done < length;) {
    const size_t count = file.read(part, sizeof(part));
    if (count == 0 || count > length - done || memcmp(part, text + done, count) != 0) return false;
    done += count;
  }
  return true;
}

}  // namespace

size_t LittleFsPrograms::list(ProgramId* out, size_t max) {
  if (!LittleFS.exists(kFolder)) return 0;
  File folder = LittleFS.open(kFolder);
  size_t count = 0;
  while (count < max) {
    File file = folder.openNextFile();
    if (!file) break;
    const char* name = file.name();
    const size_t length = strlen(name);
    const size_t suffix = sizeof(kSuffix) - 1;
    if (length <= suffix || length - suffix >= ProgramId::kSize) continue;
    if (strcmp(name + length - suffix, kSuffix) != 0) continue;
    snprintf(out[count++].text, ProgramId::kSize, "%.*s", static_cast<int>(length - suffix), name);
  }
  return count;
}

size_t LittleFsPrograms::read(const char* id, char* out, size_t size) {
  const Path path(id);
  if (!LittleFS.exists(path.text)) return 0;
  File file = LittleFS.open(path.text, "r");
  if (!file || file.size() > size) return 0;
  const size_t length = file.size();
  return file.read(reinterpret_cast<uint8_t*>(out), length) == length ? length : 0;
}

bool LittleFsPrograms::write(const char* id, const char* text, size_t length) {
  SlowCall watch("storing a program");
  const Path path(id);
  if (isStored(path.text, text, length)) return true;
  if (!LittleFS.exists(kFolder) && !LittleFS.mkdir(kFolder)) return false;
  File file = LittleFS.open(kTemporary, "w");
  if (!file) return false;
  const bool written = file.write(reinterpret_cast<const uint8_t*>(text), length) == length;
  file.close();
  // Renaming replaces the former program in one step, even if the power fails.
  if (written && LittleFS.rename(kTemporary, path.text)) return true;
  LittleFS.remove(kTemporary);
  return false;
}

bool LittleFsPrograms::remove(const char* id) {
  SlowCall watch("removing a program");
  return LittleFS.remove(Path(id).text);
}

}  // namespace lpu

#endif  // ESP_PLATFORM
