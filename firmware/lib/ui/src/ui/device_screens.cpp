// Screens to find, connect and test LEGO devices, and what the self-test asks a person to do
// with them. The devices are only reached through lib/devices.
#include <cstdio>
#include <cstring>

#include "core/log.h"
#include "ui/touch_input.h"
#include "ui/ui.h"
#include "ui/widgets.h"

namespace lpu {
namespace ui {

namespace {

constexpr uint32_t kRefreshMs = 100;
constexpr int kRowHeight = kMinTouchSize;
constexpr int kRowStep = kRowHeight + 6;
constexpr int kHintHeight = 58;  // three lines above the devices
constexpr int kListTop = 84;     // of the devices found, below the hint
constexpr uint32_t kLitColor = 0xFFC400;
constexpr uint32_t kDarkRed = 0x9E4B4B;

// Which controls a port gets. Another device in the same socket has the same ID.
unsigned controlsOf(const Device& port) {
  return (port.has(CapabilityType::Motor) ? 1u : 0u) | (port.has(CapabilityType::Light) ? 2u : 0u) |
         (port.has(CapabilityType::ColorSensor) ? 4u : 0u) |
         (port.has(CapabilityType::DistanceSensor) ? 8u : 0u);
}

constexpr const char* kSymbolIcons[] = {kIconTrain, kIconRemote, kIconCar,    kIconTruck,
                                        kIconShip,  kIconPlane,  kIconRocket, kIconRobot};
static_assert(sizeof(kSymbolIcons) / sizeof(kSymbolIcons[0]) == kDeviceSymbolCount,
              "every picture needs an icon");

const char* foundIcon(FoundDevice::Kind kind) {
  switch (kind) {
    case FoundDevice::Kind::Hub:
      return kIconTrain;
    case FoundDevice::Kind::Remote:
      return kIconRemote;
    case FoundDevice::Kind::Unknown:
      break;
  }
  return kIconUnknown;
}

// Icon, name and state side by side.
void fillRow(lv_obj_t* row, const char* icon, const char* name, const char* state) {
  lv_obj_t* picture = addLabel(row, icon, &lpu_icons_40);
  lv_obj_align(picture, LV_ALIGN_CENTER, 34 - lv_obj_get_style_width(row, LV_PART_MAIN) / 2, 0);
  const int width = lv_obj_get_style_width(row, LV_PART_MAIN) - 72;
  lv_obj_t* title = addLabel(row, name, &lpu_font_20);
  lv_label_set_long_mode(title, LV_LABEL_LONG_MODE_DOTS);
  place(title, Rect{66, 8, static_cast<int16_t>(width), 24});
  lv_obj_t* details = addLabel(row, state, &lpu_font_14);
  lv_label_set_long_mode(details, LV_LABEL_LONG_MODE_DOTS);
  place(details, Rect{66, 34, static_cast<int16_t>(width), 18});
}

uint32_t keyColor(int key, bool lit) {
  if (lit) return kLitColor;
  const auto id = static_cast<RemoteKey>(key);
  if (id == RemoteKey::Green) return 0x5F8F63;
  return id == RemoteKey::AStop || id == RemoteKey::BStop ? kDarkRed : kLight;
}

void addRemoteKeys(lv_obj_t* parent, int top, lv_obj_t** shapes) {
  for (int key = 0; key < kRemoteKeyCount; ++key) {
    Rect rect = remoteKeyRect(key);
    rect.y = static_cast<int16_t>(rect.y + top);
    shapes[key] = addShape(parent, rect, keyColor(key, false));
    const auto id = static_cast<RemoteKey>(key);
    const char* sign = id == RemoteKey::APlus || id == RemoteKey::BPlus     ? "+"
                       : id == RemoteKey::AMinus || id == RemoteKey::BMinus ? "-"
                                                                            : nullptr;
    if (sign) lv_obj_center(addLabel(shapes[key], sign, &lpu_font_20));
    if (id == RemoteKey::Green) lv_obj_set_style_radius(shapes[key], LV_RADIUS_CIRCLE, 0);
  }
}

}  // namespace

const char* symbolIcon(DeviceSymbol symbol) { return kSymbolIcons[static_cast<int>(symbol)]; }

const char* Ui::nameOf(const Device& device) const {
  return pairings_ ? pairings_->nameOf(device) : device.name();
}

const char* Ui::iconOf(const Device& device) const {
  if (const PairedDevice* paired = pairings_ ? pairings_->find(device) : nullptr) {
    return symbolIcon(paired->symbol);
  }
  return strcmp(device.typeName(), kRemoteType) == 0 ? kIconRemote : kIconTrain;
}

void Ui::attachDevices(DeviceRegistry& registry, DeviceDiscovery& discovery, Engine& engine) {
  registry_ = &registry;
  discovery_ = &discovery;
  engine_ = &engine;
  registry.addListener(*this);
}

// --- Connected devices ------------------------------------------------------------------

void Ui::buildDevices(lv_obj_t* root) {
  addHeader(root, text(Text::Devices));
  lv_obj_t* search = addTextButton(root, kHeaderButton, kBlue, text(Text::Search));
  setValue(search, Screen::Search);
  lv_obj_add_event_cb(search, onNavigate, LV_EVENT_CLICKED, this);
  deviceList_ = addScrollArea(root, kDeviceArea);
  rows_.update(*registry_);
  fillDeviceList();
}

void Ui::fillDeviceList() {
  lv_obj_clean(deviceList_);
  if (rows_.count() == 0) {
    lv_obj_t* label = addLabel(deviceList_, text(Text::NoDevice), &lpu_font_20);
    lv_obj_set_style_text_color(label, lv_color_hex(kMutedColor), 0);
    lv_obj_center(label);
    return;
  }
  int firstTop = kMargin;
  if (rows_.pairMissing()) {
    lv_obj_t* hint = addLabel(deviceList_, text(Text::HintPairFoundEachOther), &lpu_font_14);
    lv_obj_set_pos(hint, kMargin, 0);
    firstTop = kHintHeight;
  }
  for (size_t i = 0; i < rows_.count(); ++i) {
    const DeviceRow& row = rows_.at(i);
    const int16_t top = static_cast<int16_t>(firstTop + static_cast<int>(i) * kRowStep);
    lv_obj_t* open =
        addButton(deviceList_, deviceRowButton(0, top), row.connected ? kBlue : kMutedColor);
    char state[40];
    formatDeviceState(row, state, sizeof(state));
    fillRow(open, iconOf(*row.device), nameOf(*row.device), state);
    setValue(open, i);
    lv_obj_add_event_cb(open, onOpenDevice, LV_EVENT_CLICKED, this);

    if (pairings_ && pairings_->find(*row.device)) {
      lv_obj_t* edit = addButton(deviceList_, deviceRowButton(1, top), kOrange);
      lv_obj_center(addLabel(edit, kIconPen, &lpu_icons_40));
      setValue(edit, i);
      lv_obj_add_event_cb(edit, onEditDevice, LV_EVENT_CLICKED, this);
      continue;
    }
    lv_obj_t* disconnect = addButton(deviceList_, deviceRowButton(1, top), kRed);
    lv_obj_center(addLabel(disconnect, kIconUnlink, &lpu_icons_40));
    setValue(disconnect, i);
    lv_obj_add_event_cb(disconnect, onDisconnectDevice, LV_EVENT_CLICKED, this);
  }
}

void Ui::onOpenDevice(lv_event_t* event) {
  Ui& ui = self(event);
  const size_t index = getValue<size_t>(event);
  // Something may have changed since the list was drawn; another state of the same device
  // does not matter.
  const Device* drawn = index < ui.rows_.count() ? ui.rows_.at(index).device : nullptr;
  ui.rows_.update(*ui.registry_);
  if (index >= ui.rows_.count() || ui.rows_.at(index).device != drawn) {
    return ui.show(Screen::Devices);
  }
  const DeviceRow& row = ui.rows_.at(index);
  snprintf(ui.deviceId_, sizeof(ui.deviceId_), "%s", row.device->id());
  ui.show(row.isRemote ? Screen::RemoteTest : Screen::HubTest);
}

void Ui::onEditDevice(lv_event_t* event) {
  Ui& ui = self(event);
  const size_t index = getValue<size_t>(event);
  const Device* drawn = index < ui.rows_.count() ? ui.rows_.at(index).device : nullptr;
  ui.rows_.update(*ui.registry_);
  if (index >= ui.rows_.count() || ui.rows_.at(index).device != drawn) {
    return ui.show(Screen::Devices);
  }
  snprintf(ui.deviceId_, sizeof(ui.deviceId_), "%s", ui.rows_.at(index).device->id());
  ui.show(Screen::DeviceEdit);
}

void Ui::onDisconnectDevice(lv_event_t* event) {
  Ui& ui = self(event);
  const size_t index = getValue<size_t>(event);
  const Device* drawn = index < ui.rows_.count() ? ui.rows_.at(index).device : nullptr;
  ui.rows_.update(*ui.registry_);
  if (index < ui.rows_.count() && ui.rows_.at(index).device == drawn) {
    ui.discovery_->disconnect(*ui.rows_.at(index).device);
  }
  ui.rows_.update(*ui.registry_);
  ui.show(Screen::Devices);
}

// --- Search -----------------------------------------------------------------------------

void Ui::buildSearch(lv_obj_t* root) {
  addHeader(root, nullptr, Screen::Devices);
  searchButton_ = addTextButton(root, kHeaderButton, kBlue, text(Text::Search));
  lv_obj_add_event_cb(searchButton_, onSearch, LV_EVENT_CLICKED, this);
  searchHint_ = addLabel(root, "", &lpu_font_14);
  lv_obj_set_style_text_align(searchHint_, LV_TEXT_ALIGN_CENTER, 0);
  place(searchHint_, Rect{kMargin, 64, kScreenWidth - 2 * kMargin, 18});
  deviceList_ = addScrollArea(root, Rect{0, kListTop, kScreenWidth, kScreenHeight - kListTop});
  startSearch();
}

void Ui::startSearch() {
  lv_label_set_text(searchHint_, text(Text::PressGreen));
  lv_obj_set_style_text_color(searchHint_, lv_color_hex(kTextColor), 0);
  if (!discovery_->startScan()) showSearchProblem(Text::BluetoothFailed);
  fillFoundList();
}

void Ui::showSearchProblem(Text problem) {
  lv_label_set_text(searchHint_, text(problem));
  lv_obj_set_style_text_color(searchHint_, lv_color_hex(kRed), 0);
}

void Ui::fillFoundList() {
  foundFingerprint_ = foundFingerprint(*discovery_);
  const bool scanning = discovery_->scanning();
  setDisabled(searchButton_, scanning);
  lv_label_set_text(lv_obj_get_child(searchButton_, 0),
                    text(scanning ? Text::Searching : Text::Search));
  lv_obj_clean(deviceList_);
  if (discovery_->foundCount() == 0) {
    lv_obj_t* icon = addLabel(deviceList_, LV_SYMBOL_BLUETOOTH, &lpu_icons_40);
    lv_obj_set_style_text_color(icon, lv_color_hex(scanning ? kBlue : kMutedColor), 0);
    lv_obj_center(icon);
    return;
  }
  for (size_t i = 0; i < discovery_->foundCount(); ++i) {
    const FoundDevice& found = discovery_->found(i);
    const int16_t top = static_cast<int16_t>(static_cast<int>(i) * kRowStep);
    const uint32_t color = found.state == FoundDevice::State::Connected    ? kGreen
                           : found.state == FoundDevice::State::Connecting ? kMutedColor
                           : found.state == FoundDevice::State::Failed     ? kRed
                                                                           : kBlue;
    lv_obj_t* row =
        addButton(deviceList_, Rect{kMargin, top, kScreenWidth - 2 * kMargin, kRowHeight}, color);
    char state[40];
    formatFoundState(found, state, sizeof(state));
    fillRow(row, foundIcon(found.kind), foundName(found), state);
    setValue(row, i);
    lv_obj_add_event_cb(row, onConnectFound, LV_EVENT_CLICKED, this);
  }
}

void Ui::onSearch(lv_event_t* event) { self(event).startSearch(); }

void Ui::onConnectFound(lv_event_t* event) {
  Ui& ui = self(event);
  const size_t index = getValue<size_t>(event);
  if (index >= ui.discovery_->foundCount()) return;
  if (ui.discovery_->found(index).state == FoundDevice::State::Connected) {
    return ui.show(Screen::Devices);
  }
  if (!ui.discovery_->connect(index)) ui.showSearchProblem(Text::NoConnection);
}

// --- Test screens -----------------------------------------------------------------------

void Ui::addTestHeader(lv_obj_t* root, const Device& device) {
  addHeader(root, nullptr, byHand_ ? Screen::Programs : Screen::Devices);
  const bool several = byHand_ && trainCount() > 1;
  if (several) {
    // The name goes on to the next train.
    lv_obj_t* next = addButton(root, Rect{64, 0, 180, 60}, 0xFFFFFF);
    lv_obj_set_style_border_width(next, 2, 0);
    lv_obj_set_style_border_color(next, lv_color_hex(kLight), 0);
    lv_obj_add_event_cb(next, onNextTrain, LV_EVENT_CLICKED, this);
  }
  lv_obj_t* name = addLabel(root, nameOf(device), &lpu_font_20);
  lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
  const auto left = static_cast<int16_t>(several ? 78 : 66);
  const auto width = static_cast<int16_t>(several ? 154 : 176);
  place(name, Rect{left, 8, width, 24});
  stateLabel_ = addLabel(root, "", &lpu_font_14);
  lv_label_set_long_mode(stateLabel_, LV_LABEL_LONG_MODE_DOTS);
  place(stateLabel_, Rect{left, 34, width, 18});
  lv_obj_t* stop = addButton(root, kEmergencyButton, kRed);
  lv_obj_center(addLabel(stop, kIconStopHand, &lpu_icons_40));
  // On touch, not on release: every moment counts.
  lv_obj_add_event_cb(stop, onEmergencyStop, LV_EVENT_PRESSED, this);
  testArea_ = addScrollArea(root, kDeviceArea);
  shownState_ = DeviceRow();  // everything is set with the next update
}

void Ui::onEmergencyStop(lv_event_t* event) {
  if (Engine* engine = self(event).engine_) engine->stopAll();
  LOG_W("ui", "emergency stop");
}

void Ui::onAbortSelfTest(lv_event_t* event) {
  onEmergencyStop(event);
  self(event).runner_->abort();
}

void Ui::buildHubTest(lv_obj_t* root) {
  Device& hub = *shownDevice();
  addTestHeader(root, hub);
  panelCount_ = 0;
  int top = 0;
  for (size_t i = 0; i < registry_->count() && panelCount_ < kMaxPanels; ++i) {
    Device& port = *registry_->at(i);
    if (port.parent() != &hub) continue;
    PortPanel& panel = panels_[panelCount_++];
    panel = PortPanel();
    snprintf(panel.id, sizeof(panel.id), "%s", port.id());
    panel.controls = controlsOf(port);
    top = addPortSection(panel, port, top);
  }
  if (hub.has(CapabilityType::Rgb)) {
    lv_obj_t* title = addLabel(testArea_, text(Text::Led), &lpu_font_14);
    lv_obj_set_pos(title, kMargin, top + 1);
    for (int i = 0; i < kLedColorCount; ++i) {
      Rect rect = ledButton(i);
      rect.y = static_cast<int16_t>(rect.y + top);
      addColorButton(rect, i);
    }
    // Room below the last row, so that it does not end at the edge of the display.
    addShape(testArea_, Rect{0, static_cast<int16_t>(top + 156), 1, 1}, kBackground);
  }
  updateTestScreen(hub);
}

// Returns where the next section starts.
int Ui::addPortSection(PortPanel& panel, Device& port, int top) {
  const bool isMotor = port.has(CapabilityType::Motor);
  const bool isLight = port.has(CapabilityType::Light);
  const bool isSensor =
      port.has(CapabilityType::ColorSensor) || port.has(CapabilityType::DistanceSensor);
  lv_obj_t* title = lv_label_create(testArea_);
  lv_label_set_text_fmt(title, "%s %s",
                        text(isMotor    ? Text::Motor
                             : isLight  ? Text::Light
                             : isSensor ? Text::Sensor
                                        : Text::UnknownDevice),
                        port.name());
  lv_obj_set_pos(title, kMargin, top + 1);
  const int content = top + kSectionTitleHeight;
  if (isMotor) {
    addMotorSection(panel, port, top);
    return top + kMotorSectionHeight;
  }
  if (isLight) {
    const int brightness = port.as<LightCapability>()->brightness();
    panel.slider = addSlider(panel, content, 0, brightness);
    setPercent(panel, brightness);
    return content + 68;
  }
  if (isSensor) {
    panel.swatch = addShape(testArea_, Rect{kMargin, static_cast<int16_t>(content), 96, 60}, 0);
    panel.bar = lv_bar_create(testArea_);
    place(panel.bar, Rect{120, static_cast<int16_t>(content + 18), 184, 24});
    return content + 68;
  }
  return content + 8;
}

void Ui::addMotorSection(PortPanel& panel, const Device& port, int top) {
  static constexpr const char* kIcons[] = {LV_SYMBOL_LEFT, LV_SYMBOL_STOP, LV_SYMBOL_RIGHT};
  // Keep going at the present speed if the screen is opened again.
  MotorCapability& motor = *port.as<MotorCapability>();
  const int speed = motor.speed();
  if (speed != 0) panel.motor.setTempo(speed < 0 ? -speed : speed, motor);
  if (panel.motor.tempo() > motor.maxSpeed()) panel.motor.setTempo(motor.maxSpeed(), motor);
  const size_t panelIndex = static_cast<size_t>(&panel - panels_);
  for (int i = 0; i < 3; ++i) {
    Rect rect = motorButton(i);
    rect.y = static_cast<int16_t>(rect.y + top);
    panel.buttons[i] = addButton(testArea_, rect, i == 1 ? kRed : kBlue);
    lv_obj_center(addLabel(panel.buttons[i], kIcons[i], &lpu_icons_40));
    setValue(panel.buttons[i], panelIndex * 3 + static_cast<size_t>(i));
    lv_obj_add_event_cb(panel.buttons[i], onMotorButton,
                        i == 1 ? LV_EVENT_PRESSED : LV_EVENT_CLICKED, this);
  }
  panel.slider = addSlider(panel, top + kSectionTitleHeight + 72 + 4, MotorPanel::kMinTempo,
                           panel.motor.tempo());
  // A range of one value is not possible.
  const int fastest =
      motor.maxSpeed() > MotorPanel::kMinTempo ? motor.maxSpeed() : MotorPanel::kMinTempo + 1;
  lv_slider_set_range(panel.slider, MotorPanel::kMinTempo, fastest);
  setPercent(panel, panel.motor.tempo());
}

lv_obj_t* Ui::addSlider(PortPanel& panel, int top, int low, int value) {
  constexpr int kTrackHeight = 24;
  const Rect zone = motorSlider(top);
  lv_obj_t* slider = lv_slider_create(testArea_);
  lv_obj_set_pos(slider, zone.x, zone.y + (zone.h - kTrackHeight) / 2);
  lv_obj_set_size(slider, zone.w, kTrackHeight);
  lv_obj_set_ext_click_area(slider, (zone.h - kTrackHeight) / 2);
  lv_slider_set_range(slider, low, 100);
  lv_slider_set_value(slider, value, LV_ANIM_OFF);
  setValue(slider, static_cast<size_t>(&panel - panels_));
  lv_obj_add_event_cb(slider, onSlider, LV_EVENT_VALUE_CHANGED, this);
  panel.percent = addLabel(testArea_, "", &lpu_font_20);
  place(panel.percent, Rect{252, static_cast<int16_t>(top + 18), 64, 24});
  return slider;
}

void Ui::setPercent(PortPanel& panel, int value) {
  lv_label_set_text_fmt(panel.percent, "%d %%", value);
}

void Ui::onMotorButton(lv_event_t* event) {
  Ui& ui = self(event);
  const size_t value = getValue<size_t>(event);
  if (value / 3 >= ui.panelCount_) return;
  PortPanel& panel = ui.panels_[value / 3];
  Device* port = ui.registry_->find(panel.id);
  auto* motor = port ? port->as<MotorCapability>() : nullptr;
  if (!motor) return;
  ui.takeOver();
  panel.motor.press(static_cast<MotorPanel::Button>(value % 3), *motor);
}

void Ui::onSlider(lv_event_t* event) {
  Ui& ui = self(event);
  const size_t index = getValue<size_t>(event);
  if (index >= ui.panelCount_) return;
  PortPanel& panel = ui.panels_[index];
  Device* port = ui.registry_->find(panel.id);
  if (!port) return;
  const int value = lv_slider_get_value(panel.slider);
  if (auto* motor = port->as<MotorCapability>()) {
    const MotorPanel::Button active = MotorPanel::active(*motor);
    const bool stopped = ui.takeOver();
    panel.motor.setTempo(value, *motor);
    if (stopped && active != MotorPanel::Button::Stop) panel.motor.press(active, *motor);
  }
  if (auto* light = port->as<LightCapability>()) light->setBrightness(value);
  setPercent(panel, value);
}

void Ui::addColorButton(const Rect& rect, int index) {
  lv_obj_t* button = addButton(testArea_, rect, displayColor(kLedColors[index]));
  lv_obj_set_style_border_width(button, 2, 0);
  lv_obj_set_style_border_color(button, lv_color_hex(kMutedColor), 0);
  setValue(button, index);
  lv_obj_add_event_cb(button, onColor, LV_EVENT_CLICKED, this);
}

void Ui::onColor(lv_event_t* event) {
  Ui& ui = self(event);
  Device* device = ui.shownDevice();
  auto* light = device ? device->as<RgbCapability>() : nullptr;
  if (light) light->setColor(kLedColors[getValue<int>(event)]);
}

void Ui::buildRemoteTest(lv_obj_t* root) {
  Device& remote = *shownDevice();
  addTestHeader(root, remote);
  pressedKeys_.clear();
  addRemoteKeys(testArea_, 0, keyShapes_);
  for (int i = 0; i < kLedColorCount; ++i) addColorButton(remoteColorRect(i), i);
  updateTestScreen(remote);
}

void Ui::onDeviceEvent(const DeviceEvent& event) {
  if (screen_ != Screen::RemoteTest || !pressedKeys_.onEvent(event, deviceId_)) return;
  for (int key = 0; key < kRemoteKeyCount; ++key) {
    const bool lit = pressedKeys_.isPressed(static_cast<RemoteKey>(key));
    lv_obj_set_style_bg_color(keyShapes_[key], lv_color_hex(keyColor(key, lit)), 0);
  }
}

// --- Keeping the screens up to date -----------------------------------------------------

void Ui::tickDevices(uint32_t nowMs) {
  if (!registry_ || static_cast<int32_t>(nowMs - nextDevicesMs_) < 0) return;
  nextDevicesMs_ = nowMs + kRefreshMs;
  if (pairings_) {
    const size_t known = pairings_->config().count();
    const size_t connected = pairings_->connectedCount();
    if (known != knownDevices_ || connected != connectedDevices_) {
      knownDevices_ = known;
      connectedDevices_ = connected;
      updateStatusLabel();
    }
  }
  switch (screen_) {
    case Screen::Devices:
      if (!isTouched() && rows_.update(*registry_)) fillDeviceList();
      break;
    case Screen::Search:
      // During a search this happens many times a second.
      if (!isTouched() && foundFingerprint(*discovery_) != foundFingerprint_) fillFoundList();
      break;
    case Screen::HubTest:
    case Screen::RemoteTest: {
      Device* device = shownDevice();
      if (!device) {
        show(byHand_ ? Screen::Programs : Screen::Devices);
      } else if (screen_ == Screen::HubTest && portsChanged(*device)) {
        show(Screen::HubTest);
      } else {
        updateTestScreen(*device);
      }
      break;
    }
    case Screen::DeviceEdit:
      tickDeviceEdit();
      break;
    default:
      break;
  }
}

bool Ui::portsChanged(const Device& hub) const {
  size_t index = 0;
  for (size_t i = 0; i < registry_->count(); ++i) {
    const Device& port = *registry_->at(i);
    if (port.parent() != &hub || index >= kMaxPanels) continue;
    if (index >= panelCount_ || strcmp(panels_[index].id, port.id()) != 0 ||
        panels_[index].controls != controlsOf(port)) {
      return true;
    }
    ++index;
  }
  return index != panelCount_;
}

// Only touches what has changed: every change is drawn again.
void Ui::updateTestScreen(Device& device) {
  const DeviceRow state = deviceRow(device);
  if (!(state == shownState_)) {
    char line[40];
    formatDeviceState(state, line, sizeof(line));
    lv_label_set_text(stateLabel_, line);
    lv_obj_set_style_text_color(stateLabel_, lv_color_hex(state.connected ? kMutedColor : kRed), 0);
    shownState_ = state;
    // The emergency stop is outside of this area and always works.
    for (uint32_t i = 0; i < lv_obj_get_child_count(testArea_); ++i) {
      lv_obj_t* child = lv_obj_get_child(testArea_, static_cast<int32_t>(i));
      if (lv_obj_check_type(child, &lv_button_class) || lv_obj_check_type(child, &lv_slider_class))
        setDisabled(child, !state.connected);
    }
  }
  if (screen_ != Screen::HubTest) return;

  for (size_t i = 0; i < panelCount_; ++i) {
    PortPanel& panel = panels_[i];
    Device* port = registry_->find(panel.id);
    if (!port) continue;
    if (auto* motor = port->as<MotorCapability>()) {
      const MotorPanel::Button active = MotorPanel::active(*motor);
      if (active != panel.active) {
        panel.active = active;
        for (int b = 0; b <= 2; b += 2) {
          const bool lit = static_cast<int>(active) == b;
          lv_obj_set_style_bg_color(panel.buttons[b], lv_color_hex(lit ? kGreen : kBlue), 0);
        }
      }
    }
    if (panel.swatch) {
      const auto* color = port->as<ColorSensorCapability>();
      const lv_color_t shown = lv_color_hex(displayColor(color ? color->color() : Color::Off));
      if (!lv_color_eq(lv_obj_get_style_bg_color(panel.swatch, LV_PART_MAIN), shown)) {
        lv_obj_set_style_bg_color(panel.swatch, shown, 0);
      }
      const auto* distance = port->as<DistanceSensorCapability>();
      const int filled = distanceBar(distance ? distance->distance() : -1);
      if (lv_bar_get_value(panel.bar) != filled) lv_bar_set_value(panel.bar, filled, LV_ANIM_OFF);
    }
  }
}

void Ui::stopShownMotors() {
  const Device* hub = shownDevice();
  for (size_t i = 0; hub && i < registry_->count(); ++i) {
    Device& port = *registry_->at(i);
    if (port.parent() != hub) continue;
    if (auto* motor = port.as<MotorCapability>()) motor->stop();
  }
}

// --- Driving by hand ----------------------------------------------------------------------

// Whoever drives takes over: the next step of a running program would overrule the hand at once.
// Returns whether a program was ended, which also stops the motors.
bool Ui::takeOver() {
  if (!programs_ || !engine_ || !programs_->runningProgram()) return false;
  engine_->stopAll();
  return true;
}

bool Ui::isTrain(const Device& hub) const {
  if (hub.parent() || !hub.connected()) return false;
  for (size_t i = 0; i < registry_->count(); ++i) {
    const Device& port = *registry_->at(i);
    if (port.parent() == &hub && port.has(CapabilityType::Motor)) return true;
  }
  return false;
}

// The connected hub with a motor that follows `after`; the first one if there is none behind it.
Device* Ui::nextTrain(const Device* after) const {
  Device* first = nullptr;
  bool passed = false;
  for (size_t i = 0; registry_ && i < registry_->count(); ++i) {
    Device& hub = *registry_->at(i);
    if (&hub == after) passed = true;
    if (&hub == after || !isTrain(hub)) continue;
    if (passed) return &hub;
    if (!first) first = &hub;
  }
  return first;
}

size_t Ui::trainCount() const {
  size_t count = 0;
  for (size_t i = 0; i < registry_->count(); ++i) count += isTrain(*registry_->at(i)) ? 1 : 0;
  return count;
}

void Ui::onByHand(lv_event_t* event) {
  Ui& ui = self(event);
  Device* train = ui.nextTrain(nullptr);
  // The one that is moving is the one that is meant.
  for (size_t i = 0; i < ui.registry_->count(); ++i) {
    Device& port = *ui.registry_->at(i);
    const auto* motor = port.as<MotorCapability>();
    if (motor && motor->speed() != 0 && port.connected() && port.parent()) train = port.parent();
  }
  if (!train) {
    ui.startRefused_ = true;  // says that the train is to be switched on
    ui.refusedMs_ = 0;
    return;
  }
  snprintf(ui.deviceId_, sizeof(ui.deviceId_), "%s", train->id());
  ui.byHand_ = true;
  ui.show(Screen::HubTest);
}

void Ui::onNextTrain(lv_event_t* event) {
  Ui& ui = self(event);
  Device* train = ui.nextTrain(ui.shownDevice());
  if (!train) return;
  if (!ui.programs_->runningProgram()) ui.stopShownMotors();
  snprintf(ui.deviceId_, sizeof(ui.deviceId_), "%s", train->id());
  ui.show(Screen::HubTest);
}

// --- Self-test --------------------------------------------------------------------------

void Ui::showInstruction(selftest::Instruction instruction, int detail) {
  if (!testContent_) return;
  lv_obj_clean(testContent_);
  Text request = Text::MotorRuns;
  int pictureTop = 0;
  int times = 0;
  switch (instruction) {
    case selftest::Instruction::SwitchOnDevices: {
      request = Text::PressGreenBoth;
      constexpr int kMissing[] = {1, 2};
      for (int i = 0; i < 2; ++i) {
        const bool missing = (detail & kMissing[i]) != 0;
        lv_obj_t* icon = addLabel(testContent_, i ? kIconRemote : kIconTrain, &lpu_icons_40);
        lv_obj_set_style_text_color(icon, lv_color_hex(missing ? kMutedColor : kGreen), 0);
        lv_obj_align(icon, LV_ALIGN_CENTER, i ? 60 : -60, 40);
        lv_obj_t* mark = addLabel(testContent_, missing ? "…" : LV_SYMBOL_OK, &lpu_font_20);
        lv_obj_align(mark, LV_ALIGN_CENTER, i ? 60 : -60, 80);
      }
      break;
    }
    case selftest::Instruction::SwitchOnHub: {
      request = Text::PressGreenTrain;
      lv_obj_t* icon = addLabel(testContent_, kIconTrain, &lpu_icons_40);
      lv_obj_set_style_text_color(icon, lv_color_hex(kGreen), 0);
      lv_obj_align(icon, LV_ALIGN_CENTER, 0, 40);
      break;
    }
    case selftest::Instruction::PressKeyTimes:
    case selftest::Instruction::PressKey: {
      request = Text::PressLitKey;
      if (instruction == selftest::Instruction::PressKeyTimes) {
        request = Text::PressTimes;
        times = selftest::timesOf(detail);
        detail = selftest::keyOf(detail);
      }
      pictureTop = kDeviceArea.y;
      lv_obj_t* shapes[kRemoteKeyCount];
      addRemoteKeys(testContent_, pictureTop, shapes);
      if (detail >= 0 && detail < kRemoteKeyCount) {
        lv_obj_set_style_bg_color(shapes[detail], lv_color_hex(kLitColor), 0);
        lv_obj_set_style_border_width(shapes[detail], 4, 0);
        lv_obj_set_style_border_color(shapes[detail], lv_color_hex(kTextColor), 0);
      }
      break;
    }
    case selftest::Instruction::MotorRuns: {
      lv_obj_t* stop =
          addButton(testContent_, Rect{kMargin, 128, kScreenWidth - 2 * kMargin, 104}, kRed);
      lv_obj_center(addLabel(stop, kIconStopHand, &lpu_icons_40));
      lv_obj_add_event_cb(stop, onAbortSelfTest, LV_EVENT_PRESSED, this);
      break;
    }
    case selftest::Instruction::UnplugCable:
      request = Text::UnplugCable;
      break;
    case selftest::Instruction::PlugCable:
      request = Text::PlugCable;
      break;
    case selftest::Instruction::DarkTap:
      request = Text::DarkTap;
      break;
    case selftest::Instruction::Measuring:
      request = Text::Measuring;
      break;
  }
  lv_obj_t* label =
      addLabel(testContent_, text(request),
               instruction == selftest::Instruction::SwitchOnDevices ? &lpu_font_14 : &lpu_font_20);
  if (request == Text::PressTimes) lv_label_set_text_fmt(label, text(request), times);
  lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_width(label, kScreenWidth - 2 * kMargin);
  lv_obj_align(label, LV_ALIGN_TOP_MID, 0, pictureTop ? 18 : 50);
}

}  // namespace ui
}  // namespace lpu
