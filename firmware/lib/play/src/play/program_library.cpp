#include "play/program_library.h"

#include <cstdio>
#include <cstring>

#include "core/log.h"
#include "play/trains.h"

namespace lpu {

namespace {

constexpr char kTag[] = "library";

size_t lettersOf(const char* text) {
  size_t letters = 0;
  for (; *text; ++text) letters += (static_cast<uint8_t>(*text) & 0xC0) != 0x80;
  return letters;
}

bool is(const char* a, const char* b) { return strcmp(a, b) == 0; }

StepPicture pictureOf(JsonObjectConst step) {
  using Kind = StepPicture::Kind;
  const char* op = step["op"] | "";
  if (is(op, "motor.run")) {
    // A number can be negative, and "rev" turns it around.
    const bool backwards = (step["speed"] | 0) < 0;
    return {backwards != is(step["dir"] | "", "rev") ? Kind::Backwards : Kind::Forwards};
  }
  if (is(op, "motor.stop") || is(op, "stop.all")) return {Kind::MotorStop};
  if (is(op, "wait")) return {Kind::Wait};
  if (is(op, "light.set")) {
    const bool off = is(step["level"] | "", "off") || (step["level"] | 1) == 0;
    return {off ? Kind::LightOff : Kind::LightOn};
  }
  if (is(op, "rgb.set")) {
    for (const Color color : kPlayColors) {
      if (is(step["color"] | "", colorName(color))) return {Kind::Color, color};
    }
  }
  if (is(op, "sound.play")) return {Kind::Sound};
  if (is(op, "repeat")) return {Kind::Repeat};
  if (is(op, "act")) {
    const char* name = step["name"] | "";
    if (effectOf(name)) return {Kind::Blink};
    const Scene scene = sceneOf(name);
    if (scene != Scene::None) return {Kind::Scene, Color::Off, scene};
  }
  return {};
}

}  // namespace

ProgramPreview previewOf(JsonObjectConst program) {
  ProgramPreview preview;
  const JsonArrayConst rules = program["rules"];
  JsonArrayConst steps = rules[0]["do"];
  if (steps.size() == 1 && is(steps[0]["op"] | "", "repeat")) {
    const JsonVariantConst count = steps[0]["count"];
    const int number = count | 0;
    // Without a readable number at least the arrow is there.
    preview.repeats = is(count | "", "forever") ? ProgramPreview::kForever
                      : number < 1              ? 1
                      : number > 254            ? 254
                                                : static_cast<uint8_t>(number);
    steps = steps[0]["do"];
  }
  for (const JsonObjectConst step : steps) {
    if (preview.count == ProgramPreview::kMaxPictures) {
      preview.more = true;
      break;
    }
    preview.pictures[preview.count++] = pictureOf(step);
  }
  preview.more = preview.more || rules.size() > 1;
  return preview;
}

bool ProgramLibrary::isValidId(const char* id) {
  const size_t length = strlen(id);
  if (length == 0 || length >= ProgramId::kSize) return false;
  for (; *id; ++id) {
    const bool letter = (*id >= 'a' && *id <= 'z') || (*id >= 'A' && *id <= 'Z');
    if (!letter && !(*id >= '0' && *id <= '9') && *id != '_' && *id != '-') return false;
  }
  return true;
}

const ProgramLibrary::Entry* ProgramLibrary::find(const char* id) const {
  for (const Entry& entry : entries_) {
    if (strcmp(entry.id.text, id) == 0) return &entry;
  }
  return nullptr;
}

void ProgramLibrary::describe(Entry& entry, JsonObjectConst program) {
  const char* name = program["name"] | "";
  const bool fits = strlen(name) < sizeof(entry.name) && lettersOf(name) <= 40;
  snprintf(entry.name, sizeof(entry.name), "%s", fits ? name : "");
  const int level = program["level"] | 0;
  entry.level = level >= 1 && level <= 3 ? static_cast<uint8_t>(level) : 0;
  entry.preview = previewOf(program);
}

void ProgramLibrary::begin(char* buffer, size_t size) {
  ProgramId ids[kMaxPrograms];
  const size_t count = store_.list(ids, kMaxPrograms);
  size_t used = 0;
  for (size_t i = 0; i < count; ++i) {
    const size_t length = isValidId(ids[i].text) ? store_.read(ids[i].text, buffer, size) : 0;
    JsonDocument document;
    if (length == 0 || deserializeJson(document, static_cast<const char*>(buffer), length,
                                       DeserializationOption::NestingLimit(16))) {
      LOG_W(kTag, "\"%s\" not readable", ids[i].text);
      continue;
    }
    entries_[used].id = ids[i];
    describe(entries_[used++], document.as<JsonObjectConst>());
  }
  ++revision_;
  LOG_I(kTag, "%u programs stored", static_cast<unsigned>(used));
}

const char* ProgramLibrary::idAt(size_t slot) const {
  return slot < kMaxPrograms && entries_[slot].id.text[0] ? entries_[slot].id.text : nullptr;
}

ProgramId ProgramLibrary::newId() const {
  ProgramId id;
  for (unsigned number = 1; number <= kMaxPrograms + 1; ++number) {
    snprintf(id.text, sizeof(id.text), "p%u", number);
    if (!contains(id.text)) break;
  }
  return id;
}

size_t ProgramLibrary::read(const char* id, char* out, size_t size) {
  return id[0] && contains(id) ? store_.read(id, out, size) : 0;
}

bool ProgramLibrary::write(const char* id, JsonObjectConst program, const char* text,
                           size_t length) {
  auto* entry = const_cast<Entry*>(find(id));
  if (!entry) entry = const_cast<Entry*>(find(""));
  if (!entry || !store_.write(id, text, length)) return false;
  snprintf(entry->id.text, sizeof(entry->id.text), "%s", id);
  describe(*entry, program);
  ++revision_;
  return true;
}

bool ProgramLibrary::remove(const char* id) {
  auto* entry = const_cast<Entry*>(find(id));
  if (!entry || !store_.remove(id)) return false;
  *entry = Entry();
  ++revision_;
  return true;
}

void ProgramLibrary::writeList(JsonArray out) const {
  for (const Entry& entry : entries_) {
    if (!entry.id.text[0]) continue;
    JsonObject item = out.add<JsonObject>();
    item["program"] = entry.id.text;
    if (entry.name[0]) item["name"] = entry.name;
    if (entry.level) item["level"] = entry.level;
  }
}

}  // namespace lpu
