#ifndef _HPP_HID_UNIVERSAL_PAD
#define _HPP_HID_UNIVERSAL_PAD

#include <SDL2/SDL.h>

#include <algorithm>
#include <cctype>
#include <string>

#include "gamedefines.hpp"
#include "hid/ihidevice.hpp"
#include "hid/stickinput.hpp"

namespace universalpad {

inline constexpr int kMaxPadAxes = 16;
inline constexpr int kMaxPadButtons = 32;

inline bool NameIndicatesDirectInputPad(const char* name) {
  if (!name)
    return false;
  std::string lower(name);
  for (char& c : lower) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  return lower.find("dualshock") != std::string::npos ||
         lower.find("dualsense") != std::string::npos ||
         lower.find("playstation") != std::string::npos ||
         lower.find("ps3") != std::string::npos ||
         lower.find("ps4") != std::string::npos ||
         lower.find("ps5") != std::string::npos ||
         lower.find("switch") != std::string::npos ||
         lower.find("pro controller") != std::string::npos ||
         lower.find("joy-con") != std::string::npos ||
         lower.find("logitech dual") != std::string::npos ||
         lower.find("f310") != std::string::npos ||
         lower.find("rumblepad") != std::string::npos ||
         lower.find("usb joystick") != std::string::npos ||
         lower.find("generic") != std::string::npos;
}

// Resolves universal physical raw button/axis bindings for any connected gamepad.
// 1) Queries SDL_GameController mappings when recognized (Xbox, DualShock, DualSense, Switch, etc.).
// 2) Falls back cleanly to standard XInput (6 axes) or standard DirectInput USB gamepad defaults.
inline void ResolveUniversalGamepadRawDefaults(int deviceIndex, const char* deviceName,
                                               int numAxes, int numButtons,
                                               int outRaw[e_ControllerButton_Size],
                                               bool forceDirectInput = false) {
  const int xinputDefaults[e_ControllerButton_Size] = {
      stickinput::EncodeAxisBinding(1, -1),  // Up (Y-)
      stickinput::EncodeAxisBinding(0, 1),   // Right (X+)
      stickinput::EncodeAxisBinding(1, 1),   // Down (Y+)
      stickinput::EncodeAxisBinding(0, -1),  // Left (X-)
      3,                                     // Y (Top)
      1,                                     // B (Right)
      0,                                     // A (Bottom)
      2,                                     // X (Left)
      4,                                     // L1 / LB
      stickinput::EncodeAxisBinding(4, 1),   // L2 / LT
      5,                                     // R1 / RB
      stickinput::EncodeAxisBinding(5, 1),   // R2 / RT
      6,                                     // Select / Back
      7                                      // Start
  };

  const int directInputDefaults[e_ControllerButton_Size] = {
      stickinput::EncodeAxisBinding(1, -1),  // Up (Y-)
      stickinput::EncodeAxisBinding(0, 1),   // Right (X+)
      stickinput::EncodeAxisBinding(1, 1),   // Down (Y+)
      stickinput::EncodeAxisBinding(0, -1),  // Left (X-)
      0,                                     // Y / Triangle (Top)
      1,                                     // B / Circle (Right)
      2,                                     // A / Cross (Bottom)
      3,                                     // X / Square (Left)
      4,                                     // L1
      6,                                     // L2
      5,                                     // R1
      7,                                     // R2
      8,                                     // Select
      9                                      // Start
  };

  if ((numAxes <= 0 || numButtons <= 0) && deviceIndex >= 0) {
    if (SDL_Joystick* tmpJoy = SDL_JoystickOpen(deviceIndex)) {
      if (numAxes <= 0)
        numAxes = SDL_JoystickNumAxes(tmpJoy);
      if (numButtons <= 0)
        numButtons = SDL_JoystickNumButtons(tmpJoy);
      SDL_JoystickClose(tmpJoy);
    }
  }

  const bool preferDirectInput =
      forceDirectInput ||
      NameIndicatesDirectInputPad(deviceName) ||
      (numButtons >= 10 && numAxes > 0 && numAxes <= 4);

  const int* base = preferDirectInput ? directInputDefaults : xinputDefaults;
  for (int i = 0; i < e_ControllerButton_Size; ++i) {
    outRaw[i] = base[i];
  }

  if (forceDirectInput || deviceIndex < 0 || !SDL_IsGameController(deviceIndex)) {
    return;
  }

  SDL_GameController* gc = SDL_GameControllerOpen(deviceIndex);
  if (!gc) {
    return;
  }

  auto mapAxis = [&](SDL_GameControllerAxis gcAxis, int sign, int slot) {
    SDL_GameControllerButtonBind bind = SDL_GameControllerGetBindForAxis(gc, gcAxis);
    if (bind.bindType == SDL_CONTROLLER_BINDTYPE_AXIS && bind.value.axis >= 0 &&
        bind.value.axis < kMaxPadAxes) {
      outRaw[slot] = stickinput::EncodeAxisBinding(bind.value.axis, sign);
    }
  };
  auto mapBtn = [&](SDL_GameControllerButton gcBtn, int slot) {
    SDL_GameControllerButtonBind bind = SDL_GameControllerGetBindForButton(gc, gcBtn);
    if (bind.bindType == SDL_CONTROLLER_BINDTYPE_BUTTON && bind.value.button >= 0 &&
        bind.value.button < kMaxPadButtons) {
      outRaw[slot] = bind.value.button;
    } else if (bind.bindType == SDL_CONTROLLER_BINDTYPE_AXIS && bind.value.axis >= 0 &&
               bind.value.axis < kMaxPadAxes) {
      outRaw[slot] = stickinput::EncodeAxisBinding(bind.value.axis, 1);
    }
  };

  mapAxis(SDL_CONTROLLER_AXIS_LEFTY, -1, e_ControllerButton_Up);
  mapAxis(SDL_CONTROLLER_AXIS_LEFTX, 1, e_ControllerButton_Right);
  mapAxis(SDL_CONTROLLER_AXIS_LEFTY, 1, e_ControllerButton_Down);
  mapAxis(SDL_CONTROLLER_AXIS_LEFTX, -1, e_ControllerButton_Left);
  mapBtn(SDL_CONTROLLER_BUTTON_Y, e_ControllerButton_Y);
  mapBtn(SDL_CONTROLLER_BUTTON_B, e_ControllerButton_B);
  mapBtn(SDL_CONTROLLER_BUTTON_A, e_ControllerButton_A);
  mapBtn(SDL_CONTROLLER_BUTTON_X, e_ControllerButton_X);
  mapBtn(SDL_CONTROLLER_BUTTON_LEFTSHOULDER, e_ControllerButton_L1);
  mapAxis(SDL_CONTROLLER_AXIS_TRIGGERLEFT, 1, e_ControllerButton_L2);
  mapBtn(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, e_ControllerButton_R1);
  mapAxis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT, 1, e_ControllerButton_R2);
  mapBtn(SDL_CONTROLLER_BUTTON_BACK, e_ControllerButton_Select);
  mapBtn(SDL_CONTROLLER_BUTTON_START, e_ControllerButton_Start);

  SDL_GameControllerClose(gc);
}

}  // namespace universalpad

#endif
