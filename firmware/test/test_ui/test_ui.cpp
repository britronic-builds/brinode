// Renders the screens into memory and operates them with simulated touches.
//
// Set LPU_SCREENSHOT_DIR to an existing directory to write the screens as PPM images.
#include <lvgl.h>
#include <unity.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "../test_devices/fake_device.h"
#include "../test_storage/memory_store.h"
#include "core/touch_buffer.h"
#include "pairing/pairings.h"
#include "ui/device_view.h"
#include "ui/layout.h"
#include "ui/texts.h"
#include "ui/touch_input.h"
#include "ui/ui.h"

LV_FONT_DECLARE(lpu_font_14)
LV_FONT_DECLARE(lpu_font_20)
LV_FONT_DECLARE(lpu_icons_24)
LV_FONT_DECLARE(lpu_icons_40)

using namespace lpu;
using ui::Text;
using ui::Ui;

namespace {

uint16_t frame[ui::kScreenHeight][ui::kScreenWidth];
uint16_t drawBuffer[ui::kScreenWidth * 80];
uint32_t nowMs = 0;
bool pressed = false;
lv_point_t finger = {0, 0};
TouchBuffer touches;  // between panel and LVGL, as on the device

Ui screens;
SceneStage stage;

class FakeNetwork : public NetworkControl {
 public:
  NetworkStatus status() const override { return state; }
  void startScan() override { state.scanning = true; }
  const WifiNetworkList& networks() const override { return list; }
  void join(const char* ssid, const char* password) override {
    joined = std::string(ssid) + "/" + password;
    state.join = JoinResult::Pending;
  }
  bool setDeviceName(const char* name) override {
    if (strchr(name, '#')) return false;
    snprintf(state.name, sizeof(state.name), "%s", name);
    return true;
  }
  NetworkStatus state;
  WifiNetworkList list;
  std::string joined;
};

FakeNetwork network;

void flush(lv_display_t* display, const lv_area_t* area, uint8_t* pixels) {
  const uint16_t* source = reinterpret_cast<const uint16_t*>(pixels);
  for (int y = area->y1; y <= area->y2; ++y) {
    for (int x = area->x1; x <= area->x2; ++x) frame[y][x] = *source++;
  }
  lv_display_flush_ready(display);
}

void readTouch(lv_indev_t*, lv_indev_data_t* data) {
  const TouchState touch = touches.read(nowMs);
  data->point = {touch.x, touch.y};
  data->state = touch.pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

selftest::Status passCheck(selftest::Step&) { return selftest::Status::Pass; }
selftest::CheckStep checkStep("auto", passCheck);
selftest::QuestionStep questionStep("picture", selftest::Question::DisplayOk, 5000);
selftest::TouchTargetStep corners[] = {
    {"corner-0", ui::cornerRect(0), 5000},
    {"corner-1", ui::cornerRect(1), 5000},
    {"corner-2", ui::cornerRect(2), 5000},
    {"corner-3", ui::cornerRect(3), 5000},
};
selftest::Step* const steps[] = {&checkStep,  &questionStep, &corners[0],
                                 &corners[1], &corners[2],   &corners[3]};
// What the LEGO suite asks a person to do, without any devices.
class InstructionStep : public selftest::Step {
 public:
  InstructionStep(const char* id, selftest::Instruction instruction, int detail)
      : Step(id, 5000), instruction_(instruction), detail_(detail) {}
  selftest::Status begin(selftest::Prompt& prompt, uint32_t) override {
    prompt.showInstruction(instruction_, detail_);
    done = false;
    return selftest::Status::Running;
  }
  selftest::Status poll(selftest::Prompt&, uint32_t) override {
    return done ? selftest::Status::Pass : selftest::Status::Running;
  }
  bool done = false;

 private:
  selftest::Instruction instruction_;
  int detail_;
};
InstructionStep instructions[] = {
    {"connect", selftest::Instruction::SwitchOnDevices, 2},
    {"motor", selftest::Instruction::MotorRuns, 0},
    {"keys", selftest::Instruction::PressKey, static_cast<int>(RemoteKey::BPlus)},
    {"off", selftest::Instruction::SwitchOnHub, 0},
    {"times", selftest::Instruction::PressKeyTimes,
     selftest::keyTimes(static_cast<int>(RemoteKey::AMinus), 5)},
    {"unplug", selftest::Instruction::UnplugCable, 0},
    {"plug", selftest::Instruction::PlugCable, 0},
    {"dark", selftest::Instruction::DarkTap, 0},
    {"measure", selftest::Instruction::Measuring, 0},
};
selftest::QuestionStep legoQuestions[] = {
    {"hold", selftest::Question::HoldTrain, 5000},
    {"moved", selftest::Question::TrainMoved, 5000},
    {"lights", selftest::Question::LightsOk, 5000},
    {"reversed", selftest::Question::TrainReversed, 5000},
    {"color", selftest::Question::SameColor, 5000},
    {"feel", selftest::Question::TouchBetter, 5000},
    {"battery", selftest::Question::OnBattery, 5000},
};
selftest::Step* const legoSteps[] = {
    &instructions[0],  &instructions[1],  &instructions[2],  &instructions[3],
    &instructions[4],  &instructions[5],  &instructions[6],  &instructions[7],
    &instructions[8],  &legoQuestions[0], &legoQuestions[1], &legoQuestions[2],
    &legoQuestions[3], &legoQuestions[4], &legoQuestions[5], &legoQuestions[6]};
const selftest::Suite suites[] = {{"device", steps, 6}, {"lego", legoSteps, 16}};
selftest::Runner runner(suites, 2, screens);

// --- Devices ----------------------------------------------------------------------------

class FakeRgb : public RgbCapability {
 public:
  void setColor(Color color) override { value = color; }
  Color value = Color::Off;
};
class FakeBattery : public BatteryCapability {
 public:
  int level() const override { return value; }
  int value = 80;
};
class FakeLight : public LightCapability {
 public:
  void setBrightness(int percent) override { value = percent; }
  int brightness() const override { return value; }
  int value = 0;
};
class FakeDistance : public DistanceSensorCapability {
 public:
  int distance() const override { return value; }
  int value = 100;
};

class FakeHub : public Device {
 public:
  FakeHub(const char* id, const char* type, const char* name)
      : Device(id, type, type), name_(name) {
    addCapability(rgb);
    addCapability(battery);
  }
  const char* name() const override { return name_; }
  bool connected() const override { return isConnected; }
  FakeRgb rgb;
  FakeBattery battery;
  bool isConnected = true;

 private:
  const char* name_;
};

class FakePort : public Device {
 public:
  FakePort(const char* id, const char* name, FakeHub& hub, unsigned kinds)
      : Device(id, "port", "port", &hub), hub_(hub), name_(name) {
    if (kinds & 1) addCapability(motor);
    if (kinds & 2) addCapability(light);
    if (kinds & 4) {
      addCapability(color);
      addCapability(distance);
    }
  }
  const char* name() const override { return name_; }
  bool connected() const override { return hub_.isConnected; }
  FakeMotor motor;
  FakeLight light;
  FakeColorSensor color;
  FakeDistance distance;

 private:
  FakeHub& hub_;
  const char* name_;
};

class FakeDiscovery : public DeviceDiscovery {
 public:
  explicit FakeDiscovery(DeviceRegistry& registry) : registry_(registry) {}
  bool startScan() override {
    ++scans;
    isScanning = works;
    return works;
  }
  void stopScan() override { isScanning = false; }
  bool scanning() const override { return isScanning; }
  size_t foundCount() const override { return count; }
  const FoundDevice& found(size_t index) const override { return list[index]; }
  bool connect(size_t index) override {
    if (!room) return false;
    list[index].state = FoundDevice::State::Connecting;
    return true;
  }
  bool remember(const char*, FoundDevice::Kind, const char*) override { return true; }
  bool disconnect(Device& device) override { return registry_.remove(device); }

  FoundDevice list[4];
  size_t count = 0;
  int scans = 0;
  bool works = true;
  bool room = true;
  bool isScanning = false;

 private:
  DeviceRegistry& registry_;
};

class FakeShelf : public ProgramShelf {
 public:
  struct Program {
    const char* id;
    ProgramPreview preview;
  };
  size_t programSlots() const override { return 8; }
  const char* programId(size_t slot) const override { return programs[slot].id; }
  const ProgramPreview& programPreview(size_t slot) const override {
    return programs[slot].preview;
  }
  uint32_t programsRevision() const override { return revision; }
  StartResult startProgram(const char* id) override {
    if (result == StartResult::Started) running = id;
    return result;
  }
  const char* runningProgram() const override { return running; }
  bool programFailed() const override { return failed; }

  Program programs[8] = {};
  uint32_t revision = 0;
  StartResult result = StartResult::Started;
  const char* running = nullptr;
  bool failed = false;
};

// The emergency stop of the engine ends the program.
class FakeProgram : public ProgramControl {
 public:
  explicit FakeProgram(FakeShelf& shelf) : shelf_(shelf) {}
  void tickProgram(uint32_t) override {}
  void stopProgram() override {
    shelf_.running = nullptr;
    ++stops;
  }
  bool programRunning() const override { return shelf_.running != nullptr; }
  int stops = 0;

 private:
  FakeShelf& shelf_;
};

DeviceRegistry registry;
Engine engine(registry);
FakeShelf shelf;
FakeProgram program(shelf);
FakeDiscovery discovery(registry);
MemoryStore store;
RemoteBridge bridge(registry, engine);
Pairings pairings(store, registry, bridge);
FakeHub train("lego-1", kHubType, "zug");
FakePort trainMotor("lego-1-p1", "B", train, 1);
FakePort trainLight("lego-1-p0", "A", train, 2);
FakePort trainSensor("lego-1-p2", "C", train, 4);
FakePort trainUnknown("lego-1-p3", "D", train, 0);
FakeHub remoteControl("lego-2", kRemoteType, "Handset");

void run(uint32_t durationMs) {
  for (uint32_t end = nowMs + durationMs; nowMs < end;) {
    nowMs += 10;
    touches.sample(pressed, finger.x, finger.y, nowMs);
    runner.tick(nowMs);
    screens.tick(nowMs);
    lv_timer_handler();
  }
}

void tap(int x, int y) {
  finger = {x, y};
  pressed = true;
  run(100);
  pressed = false;
  run(100);
}

void tapCenter(const ui::Rect& rect) { tap(rect.x + rect.w / 2, rect.y + rect.h / 2); }

void screenshot(const char* name) {
  run(200);
  const char* directory = getenv("LPU_SCREENSHOT_DIR");
  if (!directory) return;
  FILE* file = fopen((std::string(directory) + "/" + name + ".ppm").c_str(), "wb");
  if (!file) return;
  fprintf(file, "P6 %d %d 255\n", ui::kScreenWidth, ui::kScreenHeight);
  for (const auto& row : frame) {
    for (uint16_t pixel : row) {
      const uint8_t rgb[3] = {static_cast<uint8_t>((pixel >> 11) * 255 / 31),
                              static_cast<uint8_t>(((pixel >> 5) & 63) * 255 / 63),
                              static_cast<uint8_t>((pixel & 31) * 255 / 31)};
      fwrite(rgb, 1, sizeof(rgb), file);
    }
  }
  fclose(file);
}

// Calls `visit` for every object of the active screen.
template <typename Visit>
void forEachObject(lv_obj_t* object, Visit visit) {
  visit(object);
  for (uint32_t i = 0; i < lv_obj_get_child_count(object); ++i) {
    forEachObject(lv_obj_get_child(object, static_cast<int32_t>(i)), visit);
  }
}

bool isLabel(lv_obj_t* object) { return lv_obj_check_type(object, &lv_label_class); }

bool showsText(const char* expected) {
  bool found = false;
  forEachObject(lv_screen_active(), [&](lv_obj_t* object) {
    if (isLabel(object) && strstr(lv_label_get_text(object), expected)) found = true;
  });
  return found;
}

// Next letter of a UTF-8 text with at most three bytes per letter, 0 at the end.
uint32_t nextLetter(const char*& cursor) {
  const uint8_t first = static_cast<uint8_t>(*cursor);
  if (first == 0) return 0;
  ++cursor;
  if (first < 0x80) return first;
  const int more = first >= 0xE0 ? 2 : 1;
  uint32_t letter = first & (more == 2 ? 0x0Fu : 0x1Fu);
  for (int i = 0; i < more; ++i) letter = letter << 6 | (static_cast<uint8_t>(*cursor++) & 0x3Fu);
  return letter;
}

void checkGlyphs(const lv_font_t* font, const char* value) {
  const char* cursor = value;
  while (const uint32_t letter = nextLetter(cursor)) {
    if (letter == '\n') continue;
    lv_font_glyph_dsc_t glyph;
    TEST_ASSERT_TRUE_MESSAGE(lv_font_get_glyph_dsc(font, &glyph, letter, 0), value);
  }
}

// Every button is big enough for a finger, everything is on the screen, no text is wider
// than the button around it, no two labels overlap and no letter or icon is missing.
// Areas that scroll may be higher than the display.
bool isScrolled(lv_obj_t* object) {
  for (lv_obj_t* area = lv_obj_get_parent(object); area; area = lv_obj_get_parent(area)) {
    if (lv_obj_get_scroll_dir(area) == LV_DIR_VER) return true;
  }
  return false;
}

// Every touch on or up to 12 px beside a button counts for the closest one, everywhere on the
// display, whatever lies in between.
void checkTouchAreas() {
  struct Control {
    lv_obj_t* object;
    lv_area_t area;
    bool isButton;
  };
  static Control controls[60];
  int count = 0;
  forEachObject(lv_screen_active(), [&](lv_obj_t* object) {
    if (!lv_obj_is_clickable(object) || lv_obj_check_type(object, &lv_obj_class)) return;
    Control& control = controls[count];
    control.object = object;
    control.isButton = lv_obj_check_type(object, &lv_button_class);
    lv_obj_get_click_area(object, &control.area);
    if (control.isButton) lv_obj_get_coords(object, &control.area);
    if (lv_obj_area_is_visible(object, &control.area)) ++count;
  });
  for (lv_point_t point = {0, 0}; point.y < ui::kScreenHeight; point.y += 3) {
    for (point.x = 0; point.x < ui::kScreenWidth; point.x += 3) {
      int closest = -1;
      int hit = -1;
      int distances[60];
      lv_obj_t* found = lv_indev_search_obj(lv_screen_active(), &point);
      for (int i = 0; i < count; ++i) {
        const lv_area_t& area = controls[i].area;
        const int x = LV_MAX(LV_MAX(area.x1 - point.x, point.x - area.x2), 0);
        const int y = LV_MAX(LV_MAX(area.y1 - point.y, point.y - area.y2), 0);
        lv_area_t page;
        lv_obj_get_coords(lv_obj_get_parent(controls[i].object), &page);
        const bool inReach = LV_MAX(x, y) <= (controls[i].isButton ? ui::kTouchMargin : 0) &&
                             point.x >= page.x1 && point.x <= page.x2 && point.y >= page.y1 &&
                             point.y <= page.y2;
        distances[i] = inReach ? x * x + y * y : 100000;
        if (inReach && (closest < 0 || distances[i] < distances[closest])) closest = i;
        if (controls[i].object == found) hit = i;
      }
      TEST_ASSERT_EQUAL(closest < 0, hit < 0);
      if (hit >= 0) TEST_ASSERT_EQUAL(distances[closest], distances[hit]);
    }
  }
}

void checkLayout() {
  lv_obj_update_layout(lv_screen_active());
  checkTouchAreas();
  lv_area_t labels[64];
  int labelCount = 0;
  forEachObject(lv_screen_active(), [&](lv_obj_t* object) {
    lv_area_t area;
    lv_obj_get_coords(object, &area);
    TEST_ASSERT_TRUE(area.x1 >= 0 && area.y1 >= 0);
    TEST_ASSERT_TRUE(area.x2 < ui::kScreenWidth);
    TEST_ASSERT_TRUE(area.y2 < ui::kScreenHeight || isScrolled(object));
    if (lv_obj_check_type(object, &lv_button_class)) {
      TEST_ASSERT_GREATER_OR_EQUAL(ui::kMinTouchSize, lv_area_get_width(&area));
      TEST_ASSERT_GREATER_OR_EQUAL(ui::kMinTouchSize, lv_area_get_height(&area));
    }
    if (isLabel(object)) {
      checkGlyphs(lv_obj_get_style_text_font(object, LV_PART_MAIN), lv_label_get_text(object));
      lv_area_t parent;
      lv_obj_get_coords(lv_obj_get_parent(object), &parent);
      TEST_ASSERT_TRUE_MESSAGE(area.x1 >= parent.x1 && area.x2 <= parent.x2,
                               lv_label_get_text(object));
      for (int i = 0; i < labelCount; ++i) {
        const bool apart = area.x1 > labels[i].x2 || area.x2 < labels[i].x1 ||
                           area.y1 > labels[i].y2 || area.y2 < labels[i].y1;
        TEST_ASSERT_TRUE_MESSAGE(apart, lv_label_get_text(object));
      }
      TEST_ASSERT_LESS_THAN(64, labelCount);
      labels[labelCount++] = area;
    }
  });
}

void test_home_shows_status() {
  screens.setBattery(80, false);
  screenshot("home");
  checkLayout();
  TEST_ASSERT_TRUE(showsText("BriNode"));
  TEST_ASSERT_TRUE(showsText("v0.1.0"));
  TEST_ASSERT_TRUE(showsText("0a1b2c3d-dirty"));
  TEST_ASSERT_TRUE(showsText("CoreS3 SE"));
  TEST_ASSERT_TRUE(showsText("80 %"));
  TEST_ASSERT_TRUE(showsText("Geräte"));

  screens.setBattery(100, true);
  run(50);
  checkLayout();
  TEST_ASSERT_TRUE(showsText(LV_SYMBOL_CHARGE));
  screens.setBattery(-1, false);
  TEST_ASSERT_FALSE(showsText("%"));
  screens.setBattery(55, false);
}

void test_tiles_navigate() {
  const Ui::Screen targets[] = {Ui::Screen::Devices, Ui::Screen::Programs, Ui::Screen::Settings};
  const char* names[] = {"devices", "programs", "settings"};
  for (int i = 0; i < ui::kTileCount; ++i) {
    tapCenter(ui::tileRect(i));
    TEST_ASSERT_TRUE(screens.screen() == targets[i]);
    screenshot(names[i]);
    checkLayout();
    tapCenter(ui::kBackButton);
    TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::Home);
  }
  // A finger beside a tile still hits it, up to the middle of the gap to the next one.
  const struct {
    int x;
    Ui::Screen screen;
  } gaps[] = {{105, targets[0]}, {110, targets[1]}, {209, targets[1]}, {214, targets[2]}};
  for (const auto& gap : gaps) {
    tap(gap.x, 120);
    TEST_ASSERT_TRUE(screens.screen() == gap.screen);
    tapCenter(ui::kBackButton);
  }
  tap(160, 225);  // far away from all
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::Home);
}

void test_language_switch() {
  tapCenter(ui::tileRect(2));
  tapCenter(ui::settingsRect(0));
  TEST_ASSERT_TRUE(ui::language() == ui::Language::English);
  TEST_ASSERT_TRUE(showsText("Self-test"));
  checkLayout();
  tapCenter(ui::kBackButton);
  TEST_ASSERT_TRUE(showsText("Devices"));
  screenshot("home_en");
  checkLayout();
  ui::setLanguage(ui::Language::German);
  screens.show(Ui::Screen::Home);
}

void test_fonts_contain_all_letters() {
  for (ui::Language language : {ui::Language::German, ui::Language::English}) {
    ui::setLanguage(language);
    for (int id = 0; id < static_cast<int>(Text::Count); ++id) {
      const char* value = ui::text(static_cast<Text>(id));
      TEST_ASSERT_TRUE(value[0] != '\0');
      checkGlyphs(&lpu_font_14, value);
      checkGlyphs(&lpu_font_20, value);
    }
  }
  ui::setLanguage(ui::Language::German);
}

void startSelfTestByTouch() {
  screens.show(Ui::Screen::Home);
  run(50);
  tapCenter(ui::tileRect(2));
  tapCenter(ui::settingsRect(2));
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::SelfTest);
}

void test_self_test_passes() {
  startSelfTestByTouch();
  TEST_ASSERT_EQUAL(1, runner.currentStep());
  screenshot("selftest_question");
  checkLayout();
  // Colors as announced in the question: red, green, blue.
  TEST_ASSERT_EQUAL_HEX16(0xF800, frame[40][56]);
  TEST_ASSERT_EQUAL_HEX16(0x07E0, frame[40][160]);
  TEST_ASSERT_EQUAL_HEX16(0x001F, frame[40][264]);
  tap(238, 200);  // yes
  for (int i = 0; i < ui::kCornerCount; ++i) {
    if (i == 1) screenshot("selftest_target");
    checkLayout();
    tapCenter(ui::cornerRect(i));
  }
  run(50);
  TEST_ASSERT_TRUE(runner.passed());
  TEST_ASSERT_TRUE(showsText("Bestanden"));
  screenshot("selftest_passed");
  checkLayout();
  tap(82, 200);
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::Home);
}

void test_self_test_fails_and_repeats() {
  startSelfTestByTouch();
  tap(82, 200);                               // no
  for (int i = 0; i < 3; ++i) tap(160, 120);  // beside the first corner
  run(16000);                                 // the others time out
  TEST_ASSERT_TRUE(runner.finished());
  TEST_ASSERT_FALSE(runner.passed());
  TEST_ASSERT_TRUE(showsText("Fehler"));
  TEST_ASSERT_TRUE(showsText("picture: answered no"));
  screenshot("selftest_failed");
  checkLayout();
  tap(238, 200);  // again
  TEST_ASSERT_TRUE(runner.running());
}

void setText(char* out, size_t size, const char* value) { snprintf(out, size, "%s", value); }

void openNetworkScreen() {
  screens.show(Ui::Screen::Home);
  run(50);
  tapCenter(ui::tileRect(2));
  tapCenter(ui::settingsRect(1));
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::Network);
}

lv_obj_t* findKeyboard() {
  lv_obj_t* keyboard = nullptr;
  forEachObject(lv_screen_active(), [&](lv_obj_t* object) {
    if (lv_obj_check_type(object, &lv_keyboard_class)) keyboard = object;
  });
  TEST_ASSERT_NOT_NULL(keyboard);
  return keyboard;
}

// Types without a simulated touch: where LVGL draws a key is not ours to test.
void typeKey(const char* key) {
  lv_obj_t* keyboard = findKeyboard();
  for (uint32_t i = 0; const char* label = lv_buttonmatrix_get_button_text(keyboard, i); ++i) {
    if (strcmp(label, key) != 0) continue;
    lv_buttonmatrix_set_selected_button(keyboard, i);
    lv_obj_send_event(keyboard, LV_EVENT_VALUE_CHANGED, nullptr);
    run(20);
    return;
  }
  TEST_FAIL_MESSAGE(key);
}

// The keyboard fills the lower part of the screen and has a glyph for every key.
void checkKeyboard() {
  lv_obj_t* keyboard = findKeyboard();
  lv_area_t area;
  lv_obj_get_coords(keyboard, &area);
  TEST_ASSERT_EQUAL(0, area.x1);
  TEST_ASSERT_EQUAL(76, area.y1);
  TEST_ASSERT_EQUAL(ui::kScreenWidth - 1, area.x2);
  TEST_ASSERT_EQUAL(ui::kScreenHeight - 1, area.y2);
  for (uint32_t i = 0; const char* label = lv_buttonmatrix_get_button_text(keyboard, i); ++i) {
    checkGlyphs(&lpu_font_20, label);
  }
}

void test_network_screen() {
  network.state = {};
  network.state.mode = WifiMode::AccessPoint;
  setText(network.state.name, sizeof(network.state.name), "abcdefghijklmnopqrstuvwx");
  setText(network.state.ip, sizeof(network.state.ip), "192.168.4.1");
  setText(network.state.ownPassword, sizeof(network.state.ownPassword), "wwwwwwwwww");
  setText(network.state.updatePassword, sizeof(network.state.updatePassword), "mmmmmmmmmmmm");
  network.state.join = JoinResult::WrongPassword;
  openNetworkScreen();
  screenshot("network_own");
  checkLayout();
  TEST_ASSERT_TRUE(showsText("WLAN: abcdefghijklmnopqrstuvwx"));
  TEST_ASSERT_TRUE(showsText("wwwwwwwwww"));
  TEST_ASSERT_TRUE(showsText("mmmmmmmmmmmm"));
  TEST_ASSERT_TRUE(showsText("Passwort falsch"));
  TEST_ASSERT_FALSE(showsText("..."));  // nothing cut off

  // A name of wide letters takes two lines; the last line can be scrolled into view.
  setText(network.state.name, sizeof(network.state.name), "wwwwwwwwwwwwwwwwwwwwwwww");
  run(600);
  TEST_ASSERT_FALSE(showsText("..."));
  forEachObject(lv_screen_active(), [](lv_obj_t* object) {
    if (!isLabel(object) || !strstr(lv_label_get_text(object), "mmmmmmmmmmmm")) return;
    lv_obj_t* area = lv_obj_get_parent(object);
    TEST_ASSERT_GREATER_THAN(0, lv_obj_get_scroll_bottom(area));
    lv_obj_scroll_to_y(area, LV_COORD_MAX, LV_ANIM_OFF);
    lv_area_t label;
    lv_area_t visible;
    lv_obj_get_coords(object, &label);
    lv_obj_get_coords(area, &visible);
    TEST_ASSERT_LESS_OR_EQUAL(visible.y2, label.y2);
  });
  screenshot("network_long_name");
  setText(network.state.name, sizeof(network.state.name), "abcdefghijklmnopqrstuvwx");

  network.state.mode = WifiMode::Online;
  network.state.join = JoinResult::Joined;
  network.state.rssi = -61;
  setText(network.state.ssid, sizeof(network.state.ssid), "Home");
  setText(network.state.ip, sizeof(network.state.ip), "192.168.178.123");
  run(600);
  screenshot("network_online");
  checkLayout();
  TEST_ASSERT_TRUE(showsText("Home (-61 dBm)"));
  TEST_ASSERT_TRUE(showsText("abcdefghijklmnopqrstuvwx.local/diag"));
  TEST_ASSERT_FALSE(showsText("wwwwwwwwww"));

  tapCenter(ui::kBackButton);
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::Settings);
  tapCenter(ui::kBackButton);
  TEST_ASSERT_TRUE(showsText(LV_SYMBOL_WIFI));
  screens.setBattery(100, true);
  network.state.mode = WifiMode::AccessPoint;
  run(600);
  TEST_ASSERT_TRUE(showsText("AP"));
  screenshot("home_own_network");
  checkLayout();
}

void test_choose_network_and_type_password() {
  network.state = {};
  network.state.mode = WifiMode::AccessPoint;
  network.list.clear();
  openNetworkScreen();
  tapCenter(ui::bottomButton(1));
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::WifiList);
  TEST_ASSERT_TRUE(showsText("Suche"));
  network.state.scanning = false;
  run(600);
  TEST_ASSERT_TRUE(showsText("Kein Netz gefunden"));
  checkLayout();
  tapCenter(ui::kBackButton);

  tapCenter(ui::bottomButton(1));
  network.list.add("Home", -40, true);
  network.list.add("A very long network name, really!", -50, true);  // 33: ignored
  network.list.add("A very long network name, reall", -50, true);
  network.list.add("Guests", -60, false);
  network.list.add("Neighbour", -80, true);
  network.state.scanning = false;
  run(600);
  screenshot("wifi_list");
  TEST_ASSERT_TRUE(showsText("Neighbour"));

  tap(150, 90);
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::WifiPassword);
  TEST_ASSERT_TRUE(showsText("Home"));
  screenshot("wifi_password");
  checkLayout();
  checkKeyboard();
  tap(45, 96);  // touch reaches the keyboard: the "q" at its top left
  TEST_ASSERT_TRUE(showsText("q"));
  typeKey(LV_SYMBOL_BACKSPACE);
  typeKey("a");
  typeKey(LV_SYMBOL_OK);
  TEST_ASSERT_TRUE(showsText("Mindestens 8 Zeichen"));
  for (const char* key : {"b", "c", LV_SYMBOL_BACKSPACE, "d", "e", "f", "g", "h", "i"}) {
    typeKey(key);
  }
  typeKey(LV_SYMBOL_OK);
  TEST_ASSERT_EQUAL_STRING("Home/abdefghi", network.joined.c_str());
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::Network);
  TEST_ASSERT_TRUE(showsText("Verbinde mit"));

  // The open network needs no password.
  tapCenter(ui::bottomButton(1));
  network.state.scanning = false;
  run(600);
  tap(150, 60 + 2 * 64 + 25);
  TEST_ASSERT_EQUAL_STRING("Guests/", network.joined.c_str());
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::Network);
}

void test_change_name() {
  network.state = {};
  setText(network.state.name, sizeof(network.state.name), "train");
  openNetworkScreen();
  tapCenter(ui::bottomButton(0));
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::DeviceName);
  TEST_ASSERT_TRUE(showsText("train"));
  typeKey(LV_SYMBOL_KEYBOARD);  // closes the keyboard: leave without a change
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::Network);
  tapCenter(ui::bottomButton(0));
  typeKey("s");
  screenshot("device_name");
  checkLayout();
  typeKey(LV_SYMBOL_OK);
  TEST_ASSERT_EQUAL_STRING("trains", network.state.name);
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::Network);
}

lv_obj_t* updateOverlay() { return lv_obj_get_child(lv_layer_top(), 0); }

// Boards without touch: a keypad whose focus is on the first button of the screen.
bool enterPressed = false;

void addKeypad() {
  lv_group_t* group = lv_group_create();
  lv_group_set_default(group);
  lv_indev_t* keypad = lv_indev_create();
  lv_indev_set_type(keypad, LV_INDEV_TYPE_KEYPAD);
  lv_indev_set_read_cb(keypad, [](lv_indev_t*, lv_indev_data_t* data) {
    data->key = LV_KEY_ENTER;
    data->state = enterPressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
  });
  lv_indev_set_group(keypad, group);
}

void pressEnterKey() {
  enterPressed = true;
  run(100);
  enterPressed = false;
  run(100);
}

void test_low_battery() {
  screens.show(Ui::Screen::Home);
  screens.setBatteryLow(true);
  screens.setBatteryLow(true);
  screens.setBattery(18, false);
  screenshot("battery_low");
  TEST_ASSERT_EQUAL(1, lv_obj_get_child_count(lv_layer_top()));
  screens.show(Ui::Screen::Settings);
  screenshot("battery_low_settings");
  // It takes no touches away from what is below.
  tap(306, 218);
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::SelfTest);
  screens.show(Ui::Screen::Home);

  screens.showBatteryEmpty(true);
  screenshot("battery_empty");
  tapCenter(ui::tileRect(0));
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::Home);
  screens.showBatteryEmpty(false);  // plugged in just in time
  screens.setBatteryLow(false);
  TEST_ASSERT_EQUAL(0, lv_obj_get_child_count(lv_layer_top()));
  run(50);
  tapCenter(ui::tileRect(0));
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::Devices);
}

void test_screens_that_must_stay_visible() {
  screens.show(Ui::Screen::Home);
  TEST_ASSERT_FALSE(screens.keepsDisplayOn());
  screens.show(Ui::Screen::Search);
  TEST_ASSERT_TRUE(screens.keepsDisplayOn());
  screens.show(Ui::Screen::Settings);
  TEST_ASSERT_FALSE(screens.keepsDisplayOn());
  screens.show(Ui::Screen::Home);
  run(50);
}

void test_update_overlay() {
  addKeypad();
  screens.show(Ui::Screen::Home);
  screens.showUpdateProgress(0);
  screens.showUpdateProgress(42);
  screenshot("update");
  TEST_ASSERT_NOT_NULL(updateOverlay());
  TEST_ASSERT_EQUAL_STRING("Update läuft … 42 %",
                           lv_label_get_text(lv_obj_get_child(updateOverlay(), 0)));
  tapCenter(ui::tileRect(0));  // blocked
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::Home);
  pressEnterKey();
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::Home);

  screens.showUpdateResult(false, nowMs);
  screenshot("update_failed");
  run(5100);
  TEST_ASSERT_NULL(updateOverlay());
  pressEnterKey();  // works again
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::Devices);
  screens.show(Ui::Screen::Home);
  run(50);
  tapCenter(ui::tileRect(0));
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::Devices);

  // A new attempt right after a failure is not hidden by the old timer.
  screens.showUpdateResult(false, nowMs);
  screens.showUpdateProgress(1);
  run(6000);
  TEST_ASSERT_NOT_NULL(updateOverlay());
  screens.showUpdateResult(true, nowMs);
  run(6000);
  TEST_ASSERT_NOT_NULL(updateOverlay());
}

// Leaving a screen many times must not eat up the LVGL memory.
void test_navigation_does_not_leak() {
  auto usedAfterRound = [] {
    screens.show(Ui::Screen::Settings);
    run(50);
    screens.show(Ui::Screen::Home);
    run(50);
    lv_mem_monitor_t monitor;
    lv_mem_monitor(&monitor);
    return monitor.total_size - monitor.free_size;
  };
  usedAfterRound();
  const size_t before = usedAfterRound();
  for (int i = 0; i < 50; ++i) usedAfterRound();
  TEST_ASSERT_LESS_OR_EQUAL(before + 256, usedAfterRound());
}

// --- Logic of the device screens, without display ---------------------------------------

void test_device_rows() {
  ui::DeviceRows rows;
  DeviceRegistry devices;
  TEST_ASSERT_FALSE(rows.update(devices));
  FakeHub hub("h", kHubType, "zug");
  FakePort motor("h-p1", "B", hub, 1);
  devices.add(hub);
  devices.add(motor);
  TEST_ASSERT_TRUE(rows.update(devices));
  TEST_ASSERT_EQUAL(1, rows.count());  // children are part of the hub
  FakeDevice speaker("speaker");
  FakeSound sound;
  speaker.addCapability(sound);
  TEST_ASSERT_TRUE(devices.add(speaker));
  struct : LightShowCapability {
    void show(LightEffect, Color) override {}
    void freeze() override {}
  } show;
  FakeDevice lamps("lamps");
  lamps.addCapability(show);
  TEST_ASSERT_TRUE(devices.add(lamps));
  TEST_ASSERT_FALSE(rows.update(devices));  // cannot be tested or edited
  TEST_ASSERT_FALSE(rows.at(0).isRemote);
  TEST_ASSERT_FALSE(rows.update(devices));

  char state[40];
  ui::formatDeviceState(rows.at(0), state, sizeof(state));
  TEST_ASSERT_EQUAL_STRING("80 %", state);
  hub.isConnected = false;
  TEST_ASSERT_TRUE(rows.update(devices));
  ui::formatDeviceState(rows.at(0), state, sizeof(state));
  TEST_ASSERT_EQUAL_STRING("getrennt, suche …", state);
  hub.isConnected = true;
  hub.battery.value = -1;
  TEST_ASSERT_TRUE(rows.update(devices));
  ui::formatDeviceState(rows.at(0), state, sizeof(state));
  TEST_ASSERT_EQUAL_STRING("verbunden", state);
  devices.remove(hub);
  TEST_ASSERT_TRUE(rows.update(devices));
}

void test_motor_panel() {
  using Button = ui::MotorPanel::Button;
  ui::MotorPanel panel;
  FakeMotor motor;
  panel.setTempo(60, motor);
  TEST_ASSERT_EQUAL(0, motor.speed());  // the slider alone does not start it
  panel.press(Button::Backward, motor);
  TEST_ASSERT_EQUAL(-60, motor.speed());
  TEST_ASSERT_TRUE(ui::MotorPanel::active(motor) == Button::Backward);
  panel.setTempo(3, motor);
  TEST_ASSERT_EQUAL(-10, motor.speed());
  panel.press(Button::Forward, motor);
  TEST_ASSERT_EQUAL(10, motor.speed());
  motor.stop();  // by somebody else
  panel.setTempo(200, motor);
  TEST_ASSERT_EQUAL(0, motor.speed());
  TEST_ASSERT_EQUAL(100, panel.tempo());
  TEST_ASSERT_EQUAL(0, ui::distanceBar(-1));
  TEST_ASSERT_EQUAL(100, ui::distanceBar(0));
  TEST_ASSERT_EQUAL(60, ui::distanceBar(100));
}

void test_texts_of_found_devices() {
  FoundDevice found;
  TEST_ASSERT_EQUAL_STRING("Unbekannt", ui::foundName(found));
  found.kind = FoundDevice::Kind::Remote;
  TEST_ASSERT_EQUAL_STRING("Fernbedienung", ui::foundName(found));
  snprintf(found.name, sizeof(found.name), "Handset");
  TEST_ASSERT_EQUAL_STRING("Handset", ui::foundName(found));
  found.rssi = -50;
  char state[40];
  ui::formatFoundState(found, state, sizeof(state));
  TEST_ASSERT_EQUAL_STRING("-50 dBm", state);
}

void test_pressed_keys() {
  ui::PressedKeys keys;
  const auto send = [&](DeviceEvent::Type type, int value, Device& device) {
    return keys.onEvent({type, &device, CapabilityType::Buttons, value}, "lego-2");
  };
  TEST_ASSERT_TRUE(send(DeviceEvent::Type::ButtonPressed, 1, remoteControl));
  TEST_ASSERT_TRUE(send(DeviceEvent::Type::ButtonPressed, 6, remoteControl));
  TEST_ASSERT_TRUE(keys.isPressed(RemoteKey::APlus) && keys.isPressed(RemoteKey::BMinus));
  TEST_ASSERT_TRUE(send(DeviceEvent::Type::ButtonReleased, 1, remoteControl));
  TEST_ASSERT_FALSE(keys.isPressed(RemoteKey::APlus));
  TEST_ASSERT_FALSE(send(DeviceEvent::Type::ButtonReleased, 1, remoteControl));
  TEST_ASSERT_FALSE(send(DeviceEvent::Type::ButtonPressed, 1, train));
  TEST_ASSERT_FALSE(send(DeviceEvent::Type::ButtonPressed, 7, remoteControl));
  TEST_ASSERT_FALSE(send(DeviceEvent::Type::ValueChanged, 2, remoteControl));
}

// --- Device screens ---------------------------------------------------------------------

void openDevices() {
  screens.show(Ui::Screen::Home);
  run(50);
  tapCenter(ui::tileRect(0));
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::Devices);
}

// Position of an object of the device area on the display.
ui::Rect inArea(const ui::Rect& rect) { return ui::onDeviceArea(rect); }

uint32_t backgroundAt(int x, int y) {
  run(100);
  return frame[y][x];
}

void test_no_devices() {
  openDevices();
  screenshot("devices_empty");
  checkLayout();
  TEST_ASSERT_TRUE(showsText("Noch kein Gerät"));
}

void test_search_and_connect() {
  openDevices();
  const int scans = discovery.scans;
  tapCenter(ui::kHeaderButton);
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::Search);
  TEST_ASSERT_EQUAL(scans + 1, discovery.scans);
  TEST_ASSERT_TRUE(showsText("Grüne Taste am Gerät drücken"));
  screenshot("search_running");
  checkLayout();
  tapCenter(ui::kHeaderButton);  // no effect while it is running
  TEST_ASSERT_EQUAL(scans + 1, discovery.scans);

  discovery.list[0] = FoundDevice();
  snprintf(discovery.list[0].name, sizeof(discovery.list[0].name), "zug");
  discovery.list[0].kind = FoundDevice::Kind::Hub;
  discovery.list[0].rssi = -50;
  discovery.list[1] = FoundDevice();
  snprintf(discovery.list[1].name, sizeof(discovery.list[1].name), "Handset");
  discovery.list[1].kind = FoundDevice::Kind::Remote;
  discovery.list[1].rssi = -61;
  discovery.list[2] = FoundDevice();
  snprintf(discovery.list[2].name, sizeof(discovery.list[2].name), "%s",
           "A name of the greatest length!!");
  discovery.count = 3;
  run(200);
  TEST_ASSERT_TRUE(showsText("zug") && showsText("-50 dBm") && showsText("Handset"));
  screenshot("search_found");
  checkLayout();

  tap(160, 110);  // first row
  TEST_ASSERT_TRUE(discovery.list[0].state == FoundDevice::State::Connecting);
  run(200);
  TEST_ASSERT_TRUE(showsText("verbinde …"));
  discovery.list[0].state = FoundDevice::State::Connected;
  discovery.list[1].state = FoundDevice::State::Failed;
  discovery.stopScan();
  run(200);
  TEST_ASSERT_TRUE(showsText("verbunden") && showsText("fehlgeschlagen"));
  screenshot("search_connected");
  checkLayout();
  tapCenter(ui::kHeaderButton);
  TEST_ASSERT_EQUAL(scans + 2, discovery.scans);
  tap(160, 110);  // connected already
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::Devices);
  TEST_ASSERT_FALSE(discovery.isScanning);  // ends with the screen
}

void test_search_problems() {
  screens.show(Ui::Screen::Search);
  discovery.room = false;
  run(200);
  tap(160, 176);
  TEST_ASSERT_TRUE(showsText("Kein Platz"));
  checkLayout();
  discovery.room = true;
  discovery.works = false;
  discovery.count = 0;
  screens.show(Ui::Screen::Search);
  run(200);
  TEST_ASSERT_TRUE(showsText("Bluetooth startet nicht"));
  discovery.works = true;
}

// After a restart, while train and remote control are connected to each other.
void test_device_list_when_the_pair_is_missing() {
  openDevices();
  train.isConnected = false;
  remoteControl.isConnected = false;
  registry.add(train);
  run(200);
  TEST_ASSERT_FALSE(showsText("Dann die Fernbedienung"));  // no remote control known
  registry.add(remoteControl);
  run(200);
  TEST_ASSERT_TRUE(showsText("Dann die Fernbedienung"));
  screenshot("devices_pair_missing");
  checkLayout();
  train.isConnected = true;
  run(200);
  TEST_ASSERT_FALSE(showsText("Dann die Fernbedienung"));
  remoteControl.isConnected = true;
  registry.remove(train);
  registry.remove(remoteControl);
}

void test_device_list() {
  openDevices();
  registry.add(train);
  registry.add(trainMotor);
  remoteControl.isConnected = false;  // never connected, so there is nothing to edit
  registry.add(remoteControl);
  run(200);
  TEST_ASSERT_TRUE(showsText("zug") && showsText("80 %"));
  TEST_ASSERT_TRUE(showsText("Handset") && showsText("getrennt"));
  screenshot("devices");
  checkLayout();
  tap(280, 164);  // disconnect the second one
  TEST_ASSERT_EQUAL(2, registry.count());
  TEST_ASSERT_FALSE(showsText("Handset"));
  remoteControl.isConnected = true;
  registry.add(remoteControl);
  run(200);
  tap(120, 164);
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::RemoteTest);
  tapCenter(ui::kBackButton);
  tap(120, 98);
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::HubTest);
}

void openHubTest() {
  openDevices();
  tap(120, 98);
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::HubTest);
}

void dragSlider(const ui::Rect& zone, int fromPercent, int toPercent) {
  const int y = zone.y + zone.h / 2;
  finger = {zone.x + zone.w * fromPercent / 100, y};
  pressed = true;
  run(50);
  finger.x = zone.x + zone.w * toPercent / 100;
  run(100);
  pressed = false;
  run(100);
}

void test_hub_test_drives_the_train() {
  openHubTest();
  screenshot("hub_test");
  checkLayout();
  TEST_ASSERT_TRUE(showsText("zug") && showsText("Motor B") && showsText("40 %"));
  const uint32_t idleColor =
      backgroundAt(ui::motorButton(2).x + 8, inArea(ui::motorButton(2)).y + 36);
  tapCenter(inArea(ui::motorButton(2)));
  TEST_ASSERT_EQUAL(40, trainMotor.motor.speed());
  TEST_ASSERT_NOT_EQUAL(idleColor,
                        backgroundAt(ui::motorButton(2).x + 8, inArea(ui::motorButton(2)).y + 36));
  screenshot("hub_test_running");

  const ui::Rect slider = inArea(ui::motorSlider(ui::kSectionTitleHeight + 76));
  dragSlider(slider, 33, 100);
  TEST_ASSERT_GREATER_THAN(90, trainMotor.motor.speed());
  tapCenter(inArea(ui::motorButton(0)));
  TEST_ASSERT_LESS_THAN(-90, trainMotor.motor.speed());

  // The stop acts when it is touched, not when it is released.
  const int stops = trainMotor.motor.stops;
  finger = {ui::motorButton(1).x + 48, inArea(ui::motorButton(1)).y + 36};
  pressed = true;
  run(60);
  TEST_ASSERT_EQUAL(0, trainMotor.motor.speed());
  TEST_ASSERT_EQUAL(stops + 1, trainMotor.motor.stops);
  pressed = false;
  run(60);

  tapCenter(inArea(ui::motorButton(2)));
  finger = {ui::kEmergencyButton.x + 36, 30};
  pressed = true;
  run(60);
  TEST_ASSERT_EQUAL(0, trainMotor.motor.speed());
  pressed = false;
  run(60);

  // Nobody can stop the train on another screen.
  tapCenter(inArea(ui::motorButton(2)));
  TEST_ASSERT_NOT_EQUAL(0, trainMotor.motor.speed());
  tapCenter(ui::kBackButton);
  TEST_ASSERT_EQUAL(0, trainMotor.motor.speed());
}

void scrollDown(int pixels) {
  finger = {4, 230};
  pressed = true;
  run(30);
  for (int moved = 0; moved < pixels; moved += 10) {
    finger.y -= 10;
    if (finger.y < 70) break;
    run(30);
  }
  run(200);  // no momentum
  pressed = false;
  run(600);
}

void test_hub_test_shows_every_port() {
  openHubTest();
  registry.add(trainLight);
  registry.add(trainSensor);
  registry.add(trainUnknown);
  trainSensor.color.value = Color::Red;
  run(200);
  TEST_ASSERT_TRUE(showsText("Licht A") && showsText("Farbsensor C") && showsText("Unbekannt D"));
  checkLayout();
  scrollDown(160);
  screenshot("hub_test_ports");
  lv_obj_t* lightSlider = nullptr;
  forEachObject(lv_screen_active(), [&](lv_obj_t* object) {
    if (lv_obj_check_type(object, &lv_slider_class)) lightSlider = object;
  });
  lv_slider_set_value(lightSlider, 70, LV_ANIM_OFF);
  lv_obj_send_event(lightSlider, LV_EVENT_VALUE_CHANGED, nullptr);
  TEST_ASSERT_EQUAL(70, trainLight.light.brightness());

  registry.remove(trainLight);
  registry.remove(trainSensor);
  registry.remove(trainUnknown);
  run(200);
  TEST_ASSERT_FALSE(showsText("Licht A"));
  scrollDown(160);
  screenshot("hub_test_led");
  tap(160, 130);
  TEST_ASSERT_TRUE(train.rgb.value != Color::Off);
}

// Plugged in while the hub was off: same socket, same ID.
void test_hub_test_with_another_device_in_the_socket() {
  FakePort light("lego-1-p1", "B", train, 2);
  registry.remove(trainMotor);
  registry.add(light);
  openHubTest();
  TEST_ASSERT_TRUE(showsText("Licht B"));
  registry.remove(light);
  registry.add(trainMotor);
  trainMotor.motor.setSpeed(50);
  run(200);
  TEST_ASSERT_TRUE(showsText("Motor B"));
  tapCenter(inArea(ui::motorButton(1)));
  TEST_ASSERT_EQUAL(0, trainMotor.motor.speed());
}

void test_emergency_stop_in_the_self_test() {
  selftest::RunOptions options;
  options.suite = Ui::kLegoSuite;
  snprintf(options.skipGroups, sizeof(options.skipGroups), "connect");
  screens.startSelfTest(nowMs, options);
  run(50);
  trainMotor.motor.setSpeed(50);
  finger = {160, 180};
  pressed = true;
  run(60);
  TEST_ASSERT_EQUAL(0, trainMotor.motor.speed());
  TEST_ASSERT_TRUE(runner.finished());
  TEST_ASSERT_FALSE(runner.passed());
  pressed = false;
  run(60);
  TEST_ASSERT_TRUE(showsText("Fehler"));
}

void test_hub_test_when_the_connection_is_lost() {
  openHubTest();
  tapCenter(inArea(ui::motorButton(2)));
  train.isConnected = false;
  trainMotor.motor.stop();
  run(200);
  TEST_ASSERT_TRUE(showsText("getrennt"));
  screenshot("hub_test_lost");
  tapCenter(inArea(ui::motorButton(2)));
  dragSlider(inArea(ui::motorSlider(ui::kSectionTitleHeight + 76)), 33, 100);
  TEST_ASSERT_EQUAL(0, trainMotor.motor.speed());
  const int stops = trainMotor.motor.stops;
  tapCenter(ui::kEmergencyButton);  // always works
  TEST_ASSERT_EQUAL(stops + 1, trainMotor.motor.stops);

  train.isConnected = true;
  run(200);
  tapCenter(inArea(ui::motorButton(2)));
  TEST_ASSERT_EQUAL(40, trainMotor.motor.speed());

  registry.remove(train);  // together with the motor
  run(200);
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::Devices);
}

void test_remote_test() {
  openDevices();
  tap(120, 98);
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::RemoteTest);
  screenshot("remote_test");
  checkLayout();
  for (int key = 0; key < kRemoteKeyCount; ++key) {
    const ui::Rect rect = inArea(ui::remoteKeyRect(key));
    const int x = rect.x + rect.w / 2;
    const int y = rect.y + 6;
    const uint32_t dark = backgroundAt(x, y);
    registry.notify(
        {DeviceEvent::Type::ButtonPressed, &remoteControl, CapabilityType::Buttons, key});
    TEST_ASSERT_NOT_EQUAL(dark, backgroundAt(x, y));
    if (key == 1) screenshot("remote_test_pressed");
    registry.notify(
        {DeviceEvent::Type::ButtonReleased, &remoteControl, CapabilityType::Buttons, key});
    TEST_ASSERT_EQUAL(dark, backgroundAt(x, y));
  }
  for (int i = 0; i < ui::kLedColorCount; ++i) {
    tapCenter(inArea(ui::remoteColorRect(i)));
    TEST_ASSERT_TRUE(remoteControl.rgb.value == ui::kLedColors[i]);
  }
  registry.remove(remoteControl);
  run(200);
  // An event of a device that is not shown changes nothing.
  registry.notify({DeviceEvent::Type::ButtonPressed, &remoteControl, CapabilityType::Buttons, 1});
}

// --- Editing a device -------------------------------------------------------------------

// Buttons further down are pressed without scrolling.
void click(const ui::Rect& rect) {
  lv_obj_t* found = nullptr;
  lv_obj_update_layout(lv_screen_active());
  forEachObject(lv_screen_active(), [&](lv_obj_t* object) {
    if (!lv_obj_check_type(object, &lv_button_class)) return;
    if (lv_obj_get_x(object) == rect.x && lv_obj_get_y(object) == rect.y) found = object;
  });
  TEST_ASSERT_NOT_NULL(found);
  lv_obj_send_event(found, LV_EVENT_CLICKED, nullptr);
  run(150);
}

void openEdit(int row) {
  openDevices();
  tapCenter(inArea(ui::deviceRowButton(1, ui::kMargin + row * 66)));
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::DeviceEdit);
}

void test_edit_hub() {
  registry.add(train);
  registry.add(trainMotor);
  run(200);
  openEdit(0);
  screenshot("edit_hub");
  checkLayout();
  TEST_ASSERT_TRUE(showsText("zug") && showsText("Höchsttempo Motor B") && showsText("100 %"));
  tapCenter(inArea(ui::editSymbol(2)));
  TEST_ASSERT_TRUE(pairings.find(train)->symbol == DeviceSymbol::Car);

  tapCenter(inArea(ui::kEditName));
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::DeviceLabel);
  screenshot("edit_name");
  lv_obj_t* input = nullptr;
  forEachObject(lv_screen_active(), [&](lv_obj_t* object) {
    if (lv_obj_check_type(object, &lv_textarea_class)) input = object;
  });
  TEST_ASSERT_EQUAL_STRING("zug", lv_textarea_get_text(input));
  lv_textarea_set_text(input, "Der lange Eisexpress nach Süden");
  lv_obj_send_event(input, LV_EVENT_READY, nullptr);
  run(100);
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::DeviceEdit);
  TEST_ASSERT_TRUE(showsText("Der lange Eisexpress"));

  trainMotor.motor.setSpeed(100);
  for (int i = 0; i < 6; ++i) click(ui::editStepper(0, 0));
  TEST_ASSERT_TRUE(showsText("40 %"));
  TEST_ASSERT_EQUAL(40, trainMotor.motor.speed());
  click(ui::editStepper(0, 1));
  TEST_ASSERT_EQUAL(50, trainMotor.motor.maxSpeed());
  for (int i = 0; i < 12; ++i) click(ui::editStepper(0, 0));
  TEST_ASSERT_EQUAL(10, trainMotor.motor.maxSpeed());
  scrollDown(160);
  screenshot("edit_hub_speed");

  // The slider of the hub test ends at the limit.
  tapCenter(ui::kBackButton);
  screenshot("devices_renamed");
  checkLayout();
  tapCenter(inArea(ui::deviceRowButton(0, ui::kMargin)));
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::HubTest);
  TEST_ASSERT_TRUE(showsText("10 %") && showsText("Der lange"));
  pairings.setMotorLimit("lego-1-p1", 100);
  trainMotor.motor.stop();
}

void test_edit_shows_motors_that_appear_later() {
  registry.remove(trainMotor);
  openEdit(0);
  TEST_ASSERT_FALSE(showsText("Höchsttempo"));
  registry.add(trainMotor);
  run(200);
  TEST_ASSERT_TRUE(showsText("Höchsttempo Motor B"));
  FakePort moved("lego-1-p0", "A", train, 1);  // the same number of motors
  registry.remove(trainMotor);
  registry.add(moved);
  run(200);
  TEST_ASSERT_TRUE(showsText("Höchsttempo Motor A"));
  click(ui::editStepper(0, 0));
  TEST_ASSERT_EQUAL(90, moved.motor.maxSpeed());
  registry.remove(moved);
  registry.add(trainMotor);
}

void test_edit_remote() {
  registry.add(trainLight);
  registry.add(remoteControl);
  run(200);
  openEdit(1);
  checkLayout();
  TEST_ASSERT_TRUE(showsText("Seite A") && showsText("Motor B") && showsText("Licht A"));
  scrollDown(160);
  screenshot("edit_remote");
  // Through all that can be operated, then to nothing.
  const auto sideA = [] { return pairings.find(remoteControl)->sides[0]; };
  TEST_ASSERT_EQUAL_STRING("lego-1-p1", sideA().device);
  click(ui::editWide(0));
  TEST_ASSERT_EQUAL_STRING("lego-1-p0", sideA().device);
  click(ui::editWide(0));
  TEST_ASSERT_TRUE(sideA().mode == SideTarget::Mode::None);
  TEST_ASSERT_TRUE(showsText("nichts"));
  click(ui::editWide(0));
  TEST_ASSERT_EQUAL_STRING("lego-1-p1", sideA().device);

  for (int expected : {20, 25, 5, 10}) {
    click(ui::editHalf(2, 0));
    TEST_ASSERT_EQUAL(expected, pairings.find(remoteControl)->stepPercent);
  }
  click(ui::editHalf(2, 1));
  TEST_ASSERT_FALSE(pairings.find(remoteControl)->greenStops);
  TEST_ASSERT_TRUE(showsText("aus"));
  click(ui::editHalf(2, 1));
  TEST_ASSERT_TRUE(pairings.find(remoteControl)->greenStops);

  // Changes behind the back of the screen are shown.
  pairings.setTarget("lego-2", 0, "");
  run(200);
  TEST_ASSERT_TRUE(showsText("nichts"));
  pairings.setTarget("lego-2", 0, "lego-1-p1");
  run(200);
  TEST_ASSERT_FALSE(showsText("nichts"));

  // A hub that is off since the last restart has no motors yet.
  registry.remove(train);
  screens.show(Ui::Screen::DeviceEdit);
  run(200);
  TEST_ASSERT_TRUE(showsText("Der lange"));
  TEST_ASSERT_FALSE(showsText("Motor B"));
  checkLayout();
  registry.add(train);
  registry.add(trainMotor);

  ui::setLanguage(ui::Language::English);
  screens.show(Ui::Screen::DeviceEdit);
  run(100);
  checkLayout();
  ui::setLanguage(ui::Language::German);
}

void test_status_shows_connected_devices() {
  screens.setBattery(100, true);
  network.state.mode = WifiMode::AccessPoint;
  train.isConnected = false;
  screens.show(Ui::Screen::Home);
  run(600);
  screenshot("home_devices");
  checkLayout();
  TEST_ASSERT_TRUE(showsText(LV_SYMBOL_BLUETOOTH " 1/2"));
  train.isConnected = true;
  run(200);
  TEST_ASSERT_TRUE(showsText(LV_SYMBOL_BLUETOOTH " 2/2"));
}

void test_programs() {
  using Kind = StepPicture::Kind;
  train.isConnected = true;
  screens.show(Ui::Screen::Home);
  run(50);
  tapCenter(ui::tileRect(1));
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::Programs);
  screenshot("programs_empty");
  checkLayout();
  TEST_ASSERT_TRUE(showsText("Noch kein Programm"));

  // Stored from the tablet while the screen is open; in no order.
  shelf.programs[0] = {"p3",
                       {{{Kind::Color, Color::Red}, {Kind::Wait}, {Kind::Blink}, {Kind::Sound}},
                        4,
                        true,
                        ProgramPreview::kForever}};
  shelf.programs[2] = {"other",
                       {{{Kind::LightOn}, {Kind::LightOff}, {Kind::Repeat}, {}}, 4, true, 1}};
  shelf.programs[3] = {
      "p1", {{{Kind::Forwards}, {Kind::Wait}, {Kind::Backwards}, {Kind::MotorStop}}, 4, true, 3}};
  shelf.programs[4] = {"p4",
                       {{{Kind::Scene, Color::Off, Scene::Board},
                         {Kind::Scene, Color::Off, Scene::Alight},
                         {Kind::Scene, Color::Off, Scene::Load},
                         {Kind::Scene, Color::Off, Scene::Unload}},
                        4,
                        false,
                        1}};
  shelf.programs[5] = {"p7", {}};
  ++shelf.revision;
  run(100);
  screenshot("programs_list");
  checkLayout();
  TEST_ASSERT_FALSE(showsText("Noch kein Programm"));

  const auto tapRow = [](int index) { tapCenter(ui::onDeviceArea(ui::programRow(index))); };
  tapRow(0);
  TEST_ASSERT_EQUAL_STRING("p1", shelf.running);
  screenshot("programs_running");
  checkLayout();
  TEST_ASSERT_TRUE(showsText(LV_SYMBOL_STOP));
  // Another one takes over, and everything stands still in between.
  program.stops = 0;
  tapRow(1);
  TEST_ASSERT_EQUAL_STRING("p3", shelf.running);
  TEST_ASSERT_EQUAL(1, program.stops);
  tapRow(1);
  TEST_ASSERT_NULL(shelf.running);
  run(50);
  TEST_ASSERT_TRUE(showsText("Programme"));
  tapRow(0);
  tapCenter(ui::kEmergencyButton);
  TEST_ASSERT_NULL(shelf.running);

  // Nothing moves: the display says why.
  shelf.result = ProgramShelf::StartResult::Refused;
  tapRow(0);
  TEST_ASSERT_TRUE(showsText("Passt nicht"));
  run(4100);
  TEST_ASSERT_FALSE(showsText("Passt nicht"));
  train.isConnected = false;
  tapRow(0);
  TEST_ASSERT_TRUE(showsText("Zug einschalten"));
  screenshot("programs_no_train");
  checkLayout();
  run(4100);
  shelf.result = ProgramShelf::StartResult::Started;
  shelf.failed = true;
  tapRow(0);
  run(5000);
  TEST_ASSERT_TRUE(showsText("Zug einschalten"));
  shelf.failed = false;
  train.isConnected = true;
  run(50);
  TEST_ASSERT_TRUE(showsText("Programme"));

  // Deleted while a finger is on its row: nothing starts.
  engine.stopAll();
  const ui::Rect row = ui::onDeviceArea(ui::programRow(0));
  finger = {row.x + 20, row.y + 20};
  pressed = true;
  run(50);
  shelf.programs[3] = {};
  ++shelf.revision;
  run(50);
  pressed = false;
  run(100);
  TEST_ASSERT_NULL(shelf.running);
  tapRow(0);
  TEST_ASSERT_EQUAL_STRING("p3", shelf.running);

  // Leaving the screen does not stop it.
  tapCenter(ui::kBackButton);
  TEST_ASSERT_EQUAL_STRING("p3", shelf.running);
  for (auto& stored : shelf.programs) stored = {};
  ++shelf.revision;
  engine.stopAll();
}

void test_forget_device() {
  openDevices();
  const int remoteRow = registry.at(0) == &remoteControl ? 0 : 1;
  openEdit(remoteRow);
  click(ui::editWide(3));
  TEST_ASSERT_TRUE(showsText("Wirklich löschen?"));
  TEST_ASSERT_NOT_NULL(pairings.find(remoteControl));
  tapCenter(ui::kBackButton);  // changed my mind
  openEdit(remoteRow);
  TEST_ASSERT_TRUE(showsText("Kopplung löschen"));
  click(ui::editWide(3));
  click(ui::editWide(3));
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::Devices);
  TEST_ASSERT_NULL(pairings.find(remoteControl));
  TEST_ASSERT_NULL(registry.find("lego-2"));
  openEdit(0);
  click(ui::editWide(1));
  click(ui::editWide(1));
  TEST_ASSERT_EQUAL(0, pairings.config().count());
  run(200);
  screens.show(Ui::Screen::Home);
  run(200);
  TEST_ASSERT_FALSE(showsText(LV_SYMBOL_BLUETOOTH " "));
}

void test_lego_self_test_prompts() {
  screens.show(Ui::Screen::Settings);
  run(50);
  tapCenter(ui::settingsRect(3));
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::SelfTest);
  TEST_ASSERT_EQUAL(Ui::kLegoSuite, runner.options().suite);
  const char* names[] = {"lego_connect",   "lego_motor",     "lego_key",
                         "lego_switch_on", "lego_key_times", "power_unplug",
                         "power_plug",     "power_dark",     "power_measure"};
  for (size_t i = 0; i < 9; ++i) {
    TEST_ASSERT_EQUAL(i, runner.currentStep());
    screenshot(names[i]);
    checkLayout();
    instructions[i].done = true;
    run(50);
  }
  const char* questions[] = {"lego_question_hold",   "lego_question_moved",
                             "lego_question_lights", "lego_question_reversed",
                             "lego_question_color",  "touch_question",
                             "battery_question"};
  for (const char* name : questions) {
    screenshot(name);
    checkLayout();
    tap(238, 200);
  }
  run(50);
  TEST_ASSERT_TRUE(runner.passed());

  // The same in the other language.
  ui::setLanguage(ui::Language::English);
  tap(238, 200);  // again: the same suite
  TEST_ASSERT_EQUAL(Ui::kLegoSuite, runner.options().suite);
  for (InstructionStep& step : instructions) {
    run(50);
    checkLayout();
    step.done = true;
    run(50);
  }
  for (int i = 0; i < 7; ++i) {
    checkLayout();
    tap(238, 200);
  }
  ui::setLanguage(ui::Language::German);
  screens.show(Ui::Screen::Home);
}

selftest::TapOutcome takeOnlyTap() {
  selftest::TapOutcome tap;
  selftest::TapOutcome another;
  TEST_ASSERT_TRUE(screens.takeTap(tap));
  TEST_ASSERT_FALSE(screens.takeTap(another));
  return tap;
}
using TapKind = selftest::TapOutcome::Kind;

void test_short_taps_are_not_lost() {
  screens.show(Ui::Screen::Home);
  run(50);
  // Over before LVGL asks, because the app loop was busy with something else.
  const ui::Rect tile = ui::tileRect(2);
  touches.sample(true, tile.x + 40, tile.y + 40, nowMs);
  touches.sample(false, 0, 0, nowMs);
  run(50);
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::Settings);
  // A long press is a tap as well.
  finger = {30, 30};
  pressed = true;
  run(1500);
  pressed = false;
  run(50);
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::Home);
}

void slide(int x, int y, int dx, int dy) {
  finger = {x, y};
  pressed = true;
  run(30);
  finger = {x + dx, y + dy};
  run(30);
  pressed = false;
  run(100);
}

void test_sliding_finger_is_still_a_tap() {
  screens.startSelfTest(nowMs, selftest::RunOptions());
  run(50);
  screens.showTapTarget(ui::tileRect(1), 1, 30);
  run(100);
  slide(160, 120, 0, -(ui::kScrollStart - 1));
  TEST_ASSERT_TRUE(takeOnlyTap().kind == TapKind::Click);
  slide(160, 120, 0, -(ui::kScrollStart + 10));
  TEST_ASSERT_TRUE(takeOnlyTap().kind == TapKind::Scrolled);

  // Where everything fits on the display, nothing scrolls and every slide on a button is a tap.
  registry.add(train);
  screens.show(Ui::Screen::Devices);
  run(50);
  slide(120, 80, 0, 40);
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::HubTest);
  screens.show(Ui::Screen::Home);
  registry.remove(train);
  run(50);
}

void test_button_shows_the_touch_at_once() {
  screens.show(Ui::Screen::Home);
  run(200);
  const ui::Rect tile = ui::tileRect(1);
  const uint16_t before = frame[tile.y + 70][tile.x - 2];
  finger = {tile.x + 48, tile.y + 68};
  pressed = true;
  run(50);
  TEST_ASSERT_NOT_EQUAL(before, frame[tile.y + 70][tile.x - 2]);  // the frame around it
  run(100);
  screenshot("home_pressed");
  pressed = false;
  run(300);
  screens.show(Ui::Screen::Home);
  run(50);
}

// The signal strength changes many times a second and is drawn in every row. That must not take
// the row away from under the finger.
void test_lists_wait_for_the_finger() {
  discovery.list[0] = FoundDevice();
  discovery.list[0].kind = FoundDevice::Kind::Hub;
  discovery.list[0].rssi = -50;
  discovery.count = 1;
  screens.show(Ui::Screen::Search);
  run(150);
  finger = {160, 110};
  pressed = true;
  run(50);
  discovery.list[0].rssi = -61;
  run(250);
  TEST_ASSERT_TRUE(showsText("-50 dBm"));
  pressed = false;
  run(30);
  TEST_ASSERT_TRUE(discovery.list[0].state == FoundDevice::State::Connecting);
  run(150);
  TEST_ASSERT_TRUE(showsText("verbinde"));
  discovery.count = 0;

  // The same for the list of connected devices, whose battery level changes.
  registry.add(train);
  screens.show(Ui::Screen::Devices);
  run(150);
  finger = {120, 98};
  pressed = true;
  run(50);
  train.battery.value = 79;
  run(250);
  pressed = false;
  run(30);
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::HubTest);
  train.battery.value = 80;
  screens.show(Ui::Screen::Home);
  registry.remove(train);
  run(50);
}

// The target of the measurement behaves like the buttons of the screens.
void test_tap_target_reports_what_happened() {
  screens.startSelfTest(nowMs, selftest::RunOptions());
  run(50);
  for (int i = 0; i < ui::kTapTargetCount; ++i) {
    screens.showTapTarget(ui::kTapTargets[i], i + 1, 30);
    run(100);
    if (i == 0) screenshot("tap_target");
    checkLayout();
    const uint32_t start = nowMs;
    tapCenter(ui::kTapTargets[i]);
    const selftest::TapOutcome tapped = takeOnlyTap();
    TEST_ASSERT_TRUE(tapped.kind == TapKind::Click);
    TEST_ASSERT_TRUE(tapped.pressMs > start && tapped.pressMs - start <= 20);
    TEST_ASSERT_TRUE(tapped.drawn && tapped.drawnMs >= tapped.pressMs &&
                     tapped.drawnMs - start < 100);
  }
  screens.showTapTarget(ui::cornerRect(0), 1, 30);
  run(100);
  tap(59 + ui::kTouchMargin, 30);  // beside the edge, but it counts
  selftest::TapOutcome atTheEdge = takeOnlyTap();
  TEST_ASSERT_TRUE(atTheEdge.kind == TapKind::Click);
  TEST_ASSERT_EQUAL(ui::kTouchMargin, atTheEdge.beyondX);
  TEST_ASSERT_EQUAL(0, atTheEdge.beyondY);
  tap(200, 120);
  atTheEdge = takeOnlyTap();
  TEST_ASSERT_TRUE(atTheEdge.kind == TapKind::Beside);
  TEST_ASSERT_EQUAL(141, atTheEdge.beyondX);
  TEST_ASSERT_EQUAL(61, atTheEdge.beyondY);

  // Pressed and released between two pictures: a click, but nobody saw the button react.
  lv_timer_t* drawing = lv_display_get_refr_timer(lv_display_get_default());
  screens.showTapTarget(ui::tileRect(1), 1, 30);
  run(100);
  lv_timer_set_period(drawing, 1000);
  touches.sample(true, 160, 120, nowMs);
  touches.sample(false, 0, 0, nowMs);
  run(50);
  lv_timer_set_period(drawing, LV_DEF_REFR_PERIOD);
  run(100);
  const selftest::TapOutcome unseen = takeOnlyTap();
  TEST_ASSERT_TRUE(unseen.kind == TapKind::Click);
  TEST_ASSERT_FALSE(unseen.drawn);

  // A finger that slides far enough scrolls, and there is no click.
  screens.showTapTarget(ui::tileRect(1), 1, 30);
  run(100);
  finger = {160, 150};
  pressed = true;
  run(100);
  finger.y = 90;
  run(100);
  pressed = false;
  run(100);
  TEST_ASSERT_TRUE(takeOnlyTap().kind == TapKind::Scrolled);
  screens.show(Ui::Screen::Home);
  run(500);
}

void test_driving_by_hand_from_the_programs() {
  FakeHub second("lego-9", kHubType, "Dampflok");
  FakePort secondMotor("lego-9-p1", "A", second, 1);
  train.isConnected = false;
  screens.show(Ui::Screen::Programs);
  run(50);
  tapCenter(ui::kByHandButton);
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::Programs);
  TEST_ASSERT_TRUE(showsText("Zug einschalten"));
  train.isConnected = true;
  run(4100);

  tapCenter(ui::kByHandButton);
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::HubTest);
  TEST_ASSERT_TRUE(showsText("Motor B"));
  // Leads back to the programs, and nothing goes on without a button for it.
  tapCenter(inArea(ui::motorButton(2)));
  TEST_ASSERT_GREATER_THAN(0, trainMotor.motor.speed());
  tapCenter(ui::kBackButton);
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::Programs);
  TEST_ASSERT_EQUAL(0, trainMotor.motor.speed());

  // A running program goes on, there and back.
  TEST_ASSERT_FALSE(screens.keepsDisplayOn());
  shelf.running = "p1";
  TEST_ASSERT_TRUE(screens.keepsDisplayOn());  // the emergency stop has to work at the first tap
  trainMotor.motor.setSpeed(50);
  program.stops = 0;
  tapCenter(ui::kByHandButton);
  tapCenter(ui::kBackButton);
  TEST_ASSERT_EQUAL(50, trainMotor.motor.speed());
  TEST_ASSERT_EQUAL(0, program.stops);
  // Until a hand takes the train: moving the slider keeps it going.
  tapCenter(ui::kByHandButton);
  dragSlider(inArea(ui::motorSlider(ui::kSectionTitleHeight + 76)), 45, 100);
  TEST_ASSERT_NULL(shelf.running);
  TEST_ASSERT_EQUAL(1, program.stops);
  TEST_ASSERT_GREATER_THAN(90, trainMotor.motor.speed());
  shelf.running = "p1";
  tapCenter(inArea(ui::motorButton(0)));
  TEST_ASSERT_NULL(shelf.running);
  TEST_ASSERT_LESS_THAN(0, trainMotor.motor.speed());

  // With several trains the name goes on to the next one; the moving one comes first.
  TEST_ASSERT_TRUE(registry.add(second));
  TEST_ASSERT_TRUE(registry.add(secondMotor));
  tapCenter(ui::kBackButton);
  secondMotor.motor.setSpeed(30);
  tapCenter(ui::kByHandButton);
  TEST_ASSERT_TRUE(showsText("Dampflok"));
  screenshot("by_hand_two_trains");
  checkLayout();
  tap(150, 30);
  TEST_ASSERT_TRUE(showsText("Motor B"));
  TEST_ASSERT_EQUAL(0, secondMotor.motor.speed());
  tap(150, 30);
  TEST_ASSERT_TRUE(showsText("Dampflok"));
  // Switched off for good: back to the programs.
  pairings.forget(second.id(), discovery);
  run(600);
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::Programs);

  // From the devices nothing has changed.
  openDevices();
  tap(120, registry.at(0) == &train ? 98 : 164);
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::HubTest);
  tapCenter(ui::kBackButton);
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::Devices);
}

// --- Child lock (last but for the update: from here on the screens have one) -----------------

void hold(const ui::Rect& rect, uint32_t durationMs) {
  finger = {rect.x + rect.w / 2, rect.y + rect.h / 2};
  pressed = true;
  run(durationMs);
  pressed = false;
  run(100);
}

void test_child_lock() {
  screens.enableLock();
  screens.show(Ui::Screen::Settings);
  run(50);
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::Home);
  TEST_ASSERT_FALSE(showsText(ui::text(Text::Settings)));
  TEST_ASSERT_FALSE(showsText(ui::text(Text::Devices)));
  checkLayout();
  screenshot("home_locked");

  // Wherever a child taps, it does not get further than to the programs.
  for (int y = 5; y < ui::kScreenHeight; y += 23) {
    for (int x = 5; x < ui::kScreenWidth; x += 31) {
      tap(x, y);
      const bool allowed =
          screens.screen() == Ui::Screen::Home || screens.screen() == Ui::Screen::Programs;
      TEST_ASSERT_TRUE(allowed && screens.locked());
      screens.show(Ui::Screen::Home);
      run(50);  // drawn once, otherwise a touch does not find the buttons
    }
  }

  // The emergency stop works while locked.
  TEST_ASSERT_TRUE(registry.add(train));
  TEST_ASSERT_TRUE(registry.add(trainMotor));
  trainMotor.motor.setSpeed(50);
  tapCenter(ui::lockedTileRect(1));
  TEST_ASSERT_EQUAL(0, trainMotor.motor.speed());

  // So does driving by hand, but nothing behind it.
  tapCenter(ui::lockedTileRect(0));
  tapCenter(ui::kByHandButton);
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::HubTest && screens.locked());
  screenshot("by_hand_locked");
  tapCenter(inArea(ui::motorButton(2)));
  run(Ui::kRelockMs + 1000);
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::HubTest);
  TEST_ASSERT_GREATER_THAN(0, trainMotor.motor.speed());
  tapCenter(ui::kBackButton);
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::Programs && screens.locked());
  tapCenter(ui::kBackButton);
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::Home && screens.locked());
  registry.remove(train);

  hold(ui::kLockButton, 2000);
  TEST_ASSERT_TRUE(screens.locked());
  // Several short ones do not add up.
  hold(ui::kLockButton, 2000);
  TEST_ASSERT_TRUE(screens.locked());
  hold(ui::kLockButton, Ui::kUnlockMs + 100);
  TEST_ASSERT_FALSE(screens.locked());
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::Home);
  tapCenter(ui::tileRect(2));
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::Settings);
}

void test_child_lock_comes_back() {
  run(Ui::kRelockMs - 5000);
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::Settings);
  run(6000);
  TEST_ASSERT_TRUE(screens.locked());
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::Home);
  // A self-test can be started from the PC, and is not disturbed.
  screens.startSelfTest(nowMs, selftest::RunOptions());
  run(100);
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::SelfTest);
  runner.abort();
  screens.show(Ui::Screen::Home);
  TEST_ASSERT_TRUE(screens.locked());

  // Locked, a picture of a program can still be tapped.
  stage.show(Scene::Board);
  run(50);
  tapCenter(ui::kLockButton);
  TEST_ASSERT_TRUE(stage.tapped());
  stage.close();
  run(50);
  hold(ui::kLockButton, Ui::kUnlockMs + 100);
  TEST_ASSERT_FALSE(screens.locked());

  // Driving by hand goes on when the lock comes back.
  TEST_ASSERT_TRUE(registry.add(train));
  TEST_ASSERT_TRUE(registry.add(trainMotor));
  screens.show(Ui::Screen::Programs);
  run(50);
  tapCenter(ui::kByHandButton);
  tapCenter(inArea(ui::motorButton(2)));
  run(Ui::kRelockMs + 1000);
  TEST_ASSERT_TRUE(screens.locked());
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::HubTest);
  TEST_ASSERT_GREATER_THAN(0, trainMotor.motor.speed());
  tapCenter(ui::kBackButton);
  tapCenter(ui::kBackButton);
  registry.remove(train);
  run(50);
  hold(ui::kLockButton, Ui::kUnlockMs + 100);
  TEST_ASSERT_FALSE(screens.locked());

  // The programs stay on the screen: children may use them.
  screens.show(Ui::Screen::Programs);
  run(Ui::kRelockMs + 1000);
  TEST_ASSERT_TRUE(screens.locked());
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::Programs);
  tapCenter(ui::kBackButton);
  TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::Home);
  run(50);
  hold(ui::kLockButton, Ui::kUnlockMs + 100);
  TEST_ASSERT_FALSE(screens.locked());
}

}  // namespace

void setUp() {}
void tearDown() {}

// Every scene covers the screen below, takes a tap anywhere and disappears after the animation.
void test_scenes() {
  screens.show(Ui::Screen::Settings);
  run(50);
  const auto runScene = [](uint32_t ms) {
    for (uint32_t end = nowMs + ms; nowMs < end;) {
      run(10);
      stage.update(nowMs);
    }
  };
  lv_mem_monitor_t before;
  lv_mem_monitor(&before);
  const char* names[] = {"", "board", "alight", "load", "unload"};
  for (int round = 0; round < 3; ++round) {
    for (int i = 1; i <= 4; ++i) {
      stage.show(static_cast<Scene>(i));
      runScene(500);
      TEST_ASSERT_EQUAL(1, lv_obj_get_child_count(lv_layer_top()));
      if (round == 0) screenshot((std::string("scene_") + names[i]).c_str());
      // Where the buttons of the settings are.
      finger = {i % 2 ? 80 : 240, i > 2 ? 100 : 190};
      pressed = true;
      runScene(40);
      pressed = false;
      TEST_ASSERT_TRUE(stage.tapped());
      runScene(600);
      if (round == 0) screenshot((std::string("scene_") + names[i] + "_tapped").c_str());
      runScene(1000);
      TEST_ASSERT_TRUE(stage.scene() == Scene::None);
      TEST_ASSERT_EQUAL(0, lv_obj_get_child_count(lv_layer_top()));
      TEST_ASSERT_TRUE(screens.screen() == Ui::Screen::Settings);
    }
  }
  lv_mem_monitor_t after;
  lv_mem_monitor(&after);
  TEST_ASSERT_INT_WITHIN(200, static_cast<int>(before.free_size),
                         static_cast<int>(after.free_size));

  stage.show(Scene::Load);
  runScene(100);
  stage.show(Scene::Load);  // the same once more is a new one
  runScene(50);
  TEST_ASSERT_EQUAL(1, lv_obj_get_child_count(lv_layer_top()));
  stage.close();
  runScene(50);
  TEST_ASSERT_EQUAL(0, lv_obj_get_child_count(lv_layer_top()));
  screens.show(Ui::Screen::Home);
  run(50);
}

int main() {
  lv_init();
  lv_tick_set_cb([]() -> uint32_t { return nowMs; });
  lv_display_t* display = lv_display_create(ui::kScreenWidth, ui::kScreenHeight);
  lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
  lv_display_set_flush_cb(display, flush);
  lv_display_set_buffers(display, drawBuffer, nullptr, sizeof(drawBuffer),
                         LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_indev_t* touch = lv_indev_create();
  lv_indev_set_type(touch, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(touch, readTouch);
  ui::configureTouch(touch);

  screens.attachSelfTest(runner);
  screens.attachNetwork(network);
  screens.attachDevices(registry, discovery, engine);
  bridge.begin();
  pairings.begin();
  screens.attachPairings(pairings);
  engine.setProgram(program);
  screens.attachPrograms(shelf);
  screens.attachScenes(stage);
  // The longest texts that can occur in the footer.
  screens.begin({"0.1.0", "0a1b2c3d-dirty", "CoreS3 SE"}, true);

  UNITY_BEGIN();
  RUN_TEST(test_home_shows_status);
  RUN_TEST(test_tiles_navigate);
  RUN_TEST(test_language_switch);
  RUN_TEST(test_fonts_contain_all_letters);
  RUN_TEST(test_self_test_passes);
  RUN_TEST(test_self_test_fails_and_repeats);
  RUN_TEST(test_network_screen);
  RUN_TEST(test_choose_network_and_type_password);
  RUN_TEST(test_change_name);
  RUN_TEST(test_device_rows);
  RUN_TEST(test_motor_panel);
  RUN_TEST(test_texts_of_found_devices);
  RUN_TEST(test_pressed_keys);
  RUN_TEST(test_no_devices);
  RUN_TEST(test_search_and_connect);
  RUN_TEST(test_search_problems);
  RUN_TEST(test_device_list_when_the_pair_is_missing);
  RUN_TEST(test_device_list);
  RUN_TEST(test_hub_test_drives_the_train);
  RUN_TEST(test_hub_test_shows_every_port);
  RUN_TEST(test_hub_test_with_another_device_in_the_socket);
  RUN_TEST(test_emergency_stop_in_the_self_test);
  RUN_TEST(test_hub_test_when_the_connection_is_lost);
  RUN_TEST(test_remote_test);
  RUN_TEST(test_edit_hub);
  RUN_TEST(test_edit_shows_motors_that_appear_later);
  RUN_TEST(test_edit_remote);
  RUN_TEST(test_status_shows_connected_devices);
  RUN_TEST(test_programs);
  RUN_TEST(test_driving_by_hand_from_the_programs);
  RUN_TEST(test_forget_device);
  RUN_TEST(test_lego_self_test_prompts);
  RUN_TEST(test_tap_target_reports_what_happened);
  RUN_TEST(test_short_taps_are_not_lost);
  RUN_TEST(test_sliding_finger_is_still_a_tap);
  RUN_TEST(test_button_shows_the_touch_at_once);
  RUN_TEST(test_lists_wait_for_the_finger);
  RUN_TEST(test_navigation_does_not_leak);
  RUN_TEST(test_scenes);
  RUN_TEST(test_child_lock);
  RUN_TEST(test_child_lock_comes_back);
  RUN_TEST(test_low_battery);
  RUN_TEST(test_screens_that_must_stay_visible);
  RUN_TEST(test_update_overlay);  // last: the screens stay covered
  return UNITY_END();
}
