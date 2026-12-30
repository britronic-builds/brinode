// The stored programs with what the editor wants to know of all of them, without reading them
// again each time. App loop only.
#pragma once

#include <ArduinoJson.h>

#include <cstddef>
#include <cstdint>

#include "engine/program_shelf.h"
#include "storage/program_store.h"

namespace lpu {

class ProgramLibrary {
 public:
  static constexpr size_t kMaxPrograms = 8;

  explicit ProgramLibrary(ProgramStore& store) : store_(store) {}

  // Reads all programs once. `buffer` is only used during the call.
  void begin(char* buffer, size_t size);

  static bool isValidId(const char* id);
  bool contains(const char* id) const { return find(id) != nullptr; }
  // The smallest free one: "p1", "p2" …
  ProgramId newId() const;

  // As in ProgramStore.
  size_t read(const char* id, char* out, size_t size);
  // `program` is the same as `text`. false: no room.
  bool write(const char* id, JsonObjectConst program, const char* text, size_t length);
  bool remove(const char* id);

  // nullptr if there is none in this slot, 0 to kMaxPrograms - 1.
  const char* idAt(size_t slot) const;
  const ProgramPreview& previewAt(size_t slot) const { return entries_[slot].preview; }
  // Changes with every write() and remove().
  uint32_t revision() const { return revision_; }

  // Entries of the message "programs" of the runtime API.
  void writeList(JsonArray out) const;

 private:
  static constexpr size_t kNameSize = 161;  // 40 letters of UTF-8

  struct Entry {
    ProgramId id;  // empty = free
    char name[kNameSize] = "";
    uint8_t level = 0;  // 0 = not known
    ProgramPreview preview;
  };

  const Entry* find(const char* id) const;
  static void describe(Entry& entry, JsonObjectConst program);

  ProgramStore& store_;
  Entry entries_[kMaxPrograms];
  uint32_t revision_ = 0;
};

// The first steps of the first rule. A program that is one single "repeat" shows what is in it.
ProgramPreview previewOf(JsonObjectConst program);

}  // namespace lpu
