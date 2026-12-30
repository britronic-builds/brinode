#include "devices/capability.h"

namespace lpu {

const char* capabilityName(CapabilityType type) {
  switch (type) {
    case CapabilityType::Motor:
      return "motor";
    case CapabilityType::Light:
      return "light";
    case CapabilityType::Rgb:
      return "rgb";
    case CapabilityType::ColorSensor:
      return "colorSensor";
    case CapabilityType::DistanceSensor:
      return "distanceSensor";
    case CapabilityType::Buttons:
      return "buttons";
    case CapabilityType::Servo:
      return "servo";
    case CapabilityType::Stepper:
      return "stepper";
    case CapabilityType::Battery:
      return "battery";
    case CapabilityType::Sound:
      return "sound";
    case CapabilityType::LightShow:
      return "lightShow";
  }
  return "?";
}

int MotorCapability::limited(int percent) const {
  return percent > maxSpeed_ ? maxSpeed_ : percent < -maxSpeed_ ? -maxSpeed_ : percent;
}

void MotorCapability::setSpeed(int percent) {
  ++commandCount_;
  applySpeed(limited(percent));
}

void MotorCapability::setMaxSpeed(int percent) {
  maxSpeed_ = percent < 0 ? 0 : percent > kMaxSpeed ? kMaxSpeed : percent;
  if (limited(speed()) != speed()) applySpeed(limited(speed()));
}

const char* colorName(Color color) {
  switch (color) {
    case Color::Black:
      return "black";
    case Color::Pink:
      return "pink";
    case Color::Purple:
      return "purple";
    case Color::Blue:
      return "blue";
    case Color::LightBlue:
      return "lightblue";
    case Color::Cyan:
      return "cyan";
    case Color::Green:
      return "green";
    case Color::Yellow:
      return "yellow";
    case Color::Orange:
      return "orange";
    case Color::Red:
      return "red";
    case Color::White:
      return "white";
    case Color::Off:
      return "off";
  }
  return "?";
}

}  // namespace lpu
