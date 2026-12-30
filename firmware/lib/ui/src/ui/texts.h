// Texts of the touch interface in all supported languages.
#pragma once

#include <cstdint>

namespace lpu {
namespace ui {

enum class Language : uint8_t { German, English };

enum class Text : uint8_t {
  Devices,
  Programs,
  Settings,
  ComingSoon,
  SelfTest,
  LanguageName,  // name of the current language
  TouchTarget,
  Testing,
  QuestionDisplay,
  Yes,
  No,
  Passed,
  Failed,
  Again,
  Wifi,
  ChooseNetwork,
  ChangeName,
  Searching,
  NothingFound,
  OpenNetwork,
  Connecting,
  Password,
  UpdateAccess,
  WrongPassword,
  NetworkNotFound,
  JoinFailed,
  InvalidName,
  ShortPassword,
  Updating,
  Restarting,
  UpdateFailed,
  Search,
  NoDevice,
  PressGreen,
  ConnectingDevice,
  Connected,
  Lost,
  ConnectFailed,
  NoConnection,  // no free place for another device
  BluetoothFailed,
  Train,
  Remote,
  UnknownDevice,
  Motor,
  Light,
  Led,
  Sensor,
  LegoTest,
  PressGreenBoth,
  PressGreenTrain,
  PressLitKey,
  HoldTrain,
  MotorRuns,
  QuestionMoved,
  QuestionLights,
  MaxSpeed,
  Side,  // of the remote control, "A" or "B" follows
  NoTarget,
  StepSize,
  GreenButton,
  EmergencyStop,
  SwitchedOff,
  Forget,
  ReallyForget,
  PressTimes,  // with %d
  QuestionDirection,
  QuestionSameColor,
  QuestionBattery,
  QuestionTouch,
  NoPrograms,
  SwitchOnTrain,
  WrongTrain,
  QuestionHorn,
  QuestionTrainNoise,
  BatteryEmpty,
  UnplugCable,
  PlugCable,
  DarkTap,
  Measuring,
  QuestionLeds,
  HintPairFoundEachOther,
  Count,
};

void setLanguage(Language language);
Language language();
const char* text(Text id);

}  // namespace ui
}  // namespace lpu
