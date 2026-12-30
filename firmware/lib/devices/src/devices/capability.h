// Capabilities a device can have (docs/architecture.md, "Geräte-Modell").
//
// The engine and the user interfaces only talk to these interfaces; they do not
// know whether a motor is a LEGO train or a servo module. Commands return quickly
// and are called from the app loop only.
#pragma once

#include <cstdint>

namespace lpu {

enum class CapabilityType : uint8_t {
  Motor,
  Light,
  Rgb,
  ColorSensor,
  DistanceSensor,
  Buttons,
  Servo,
  Stepper,
  Battery,
  Sound,
  LightShow,
};

// Name as used in the documentation and the device API, e.g. "colorSensor".
const char* capabilityName(CapabilityType type);

// Colors of the program format (docs/program-format.md). Adapters translate to
// whatever their hardware uses.
enum class Color : uint8_t {
  Black,
  Pink,
  Purple,
  Blue,
  LightBlue,
  Cyan,
  Green,
  Yellow,
  Orange,
  Red,
  White,
  Off,
};

const char* colorName(Color color);

class Capability {
 public:
  virtual ~Capability() = default;
  virtual CapabilityType type() const = 0;
};

// Binds an interface to its type tag, which replaces RTTI in Device::as<T>().
template <CapabilityType Type>
class TypedCapability : public Capability {
 public:
  static constexpr CapabilityType kType = Type;
  CapabilityType type() const final { return Type; }
};

class MotorCapability : public TypedCapability<CapabilityType::Motor> {
 public:
  static constexpr int kMaxSpeed = 100;

  // -100..100, cut off at maxSpeed() in both directions, whoever asks for it.
  void setSpeed(int percent);
  virtual void stop() = 0;
  virtual int speed() const = 0;  // requested last, 0 after stop() and a lost connection

  // Greatest speed, so that a train stays on its track. Slows a motor down that is faster.
  void setMaxSpeed(int percent);
  int maxSpeed() const { return maxSpeed_; }

  // Counts the calls of setSpeed(). Whoever remembers it after a call can tell later whether the
  // motor still runs because of that call; a new top speed does not count.
  uint32_t commandCount() const { return commandCount_; }

 protected:
  virtual void applySpeed(int percent) = 0;  // within the limit, 0 = stop()

 private:
  int limited(int percent) const;

  int maxSpeed_ = kMaxSpeed;
  uint32_t commandCount_ = 0;
};

class LightCapability : public TypedCapability<CapabilityType::Light> {
 public:
  virtual void setBrightness(int percent) = 0;  // 0..100
  virtual int brightness() const = 0;           // requested last
};

class RgbCapability : public TypedCapability<CapabilityType::Rgb> {
 public:
  virtual void setColor(Color color) = 0;
};

enum class LightEffect : uint8_t {
  Steady,
  Blink,
  Pulse,    // gets brighter and darker
  Chase,    // a point of light runs along
  Rainbow,  // all colors at once, whatever color was asked for
};

// Several lamps in a row that can do more than shine in one color.
class LightShowCapability : public TypedCapability<CapabilityType::LightShow> {
 public:
  // Goes on until the next effect or color.
  virtual void show(LightEffect effect, Color color) = 0;
  // Nothing moves any more, the light stays on.
  virtual void freeze() = 0;
};

class ColorSensorCapability : public TypedCapability<CapabilityType::ColorSensor> {
 public:
  virtual Color color() const = 0;  // Color::Off if nothing is detected
};

class DistanceSensorCapability : public TypedCapability<CapabilityType::DistanceSensor> {
 public:
  virtual int distance() const = 0;  // millimeters, -1 if unknown
};

// Reports through DeviceEvent::Type::ButtonPressed / ButtonReleased only. Every pressed
// button is released again, also when the connection is lost.
class ButtonsCapability : public TypedCapability<CapabilityType::Buttons> {};

class ServoCapability : public TypedCapability<CapabilityType::Servo> {
 public:
  virtual void setAngle(int degrees) = 0;  // 0..180
};

class StepperCapability : public TypedCapability<CapabilityType::Stepper> {
 public:
  virtual void moveSteps(int32_t steps) = 0;
  virtual void home() = 0;
  virtual void stop() = 0;  // halt immediately, needed for the emergency stop
};

class BatteryCapability : public TypedCapability<CapabilityType::Battery> {
 public:
  virtual int level() const = 0;  // 0..100, -1 if unknown
};

class Device;

class SoundCapability : public TypedCapability<CapabilityType::Sound> {
 public:
  // Starts at once and returns; replaces the sound that is playing. Names as in the device
  // manifest, e.g. "horn". False if there is no such sound. `train`: whose sound it is, a hub or
  // its motor; every train may have another horn.
  virtual bool play(const char* name, const Device* train = nullptr) = 0;
  virtual void stop() = 0;
};

}  // namespace lpu
