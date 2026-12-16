#ifndef _HPP_HID_UNIVERSAL_PAD
#define _HPP_HID_UNIVERSAL_PAD

#include <SDL3/SDL.h>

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
         lower.find("dragonrise") != std::string::npos ||
         lower.find("twin usb") != std::string::npos ||
         lower.find("0079") != std::string::npos ||
         lower.find("generic") != std::string::npos;
}

// Resolves universal physical raw button/axis bindings for any connected gamepad.
// Uses SDL3 Joystick/Gamepad instance ID.
inline void ResolveUniversalGamepadRawDefaults(int instanceIdInt, const char* deviceName,
                                               int numAxes, int numButtons,
                                               int outRaw[e_ControllerButton_Size],
                                               bool forceDirectInput = false) {
  const SDL_JoystickID joyId = static_cast<SDL_JoystickID>(instanceIdInt);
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

  if ((numAxes <= 0 || numButtons <= 0) && joyId != 0) {
    if (SDL_Joystick* tmpJoy = SDL_OpenJoystick(joyId)) {
      if (numAxes <= 0)
        numAxes = SDL_GetNumJoystickAxes(tmpJoy);
      if (numButtons <= 0)
        numButtons = SDL_GetNumJoystickButtons(tmpJoy);
      SDL_CloseJoystick(tmpJoy);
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

  const bool isGenericUsbDirectInput =
      deviceName != nullptr &&
      (std::string(deviceName).find("0079") != std::string::npos ||
       std::string(deviceName).find("USB Joystick") != std::string::npos ||
       std::string(deviceName).find("usb joystick") != std::string::npos ||
       std::string(deviceName).find("DragonRise") != std::string::npos ||
       std::string(deviceName).find("Twin USB") != std::string::npos);

  if (forceDirectInput || isGenericUsbDirectInput || joyId == 0 || !SDL_IsGamepad(joyId)) {
    return;
  }

  SDL_Gamepad* gp = SDL_OpenGamepad(joyId);
  if (!gp) {
    return;
  }

  int bindCount = 0;
  SDL_GamepadBinding** bindings = SDL_GetGamepadBindings(gp, &bindCount);
  if (bindings) {
    auto applySlot = [&](const SDL_GamepadBinding* b, int raw) {
      if (b->output_type == SDL_GAMEPAD_BINDTYPE_AXIS) {
        switch (b->output.axis.axis) {
          case SDL_GAMEPAD_AXIS_LEFTY:
            if (b->input_type == SDL_GAMEPAD_BINDTYPE_AXIS) {
              const int ax = b->input.axis.axis;
              if (ax >= 0 && ax < kMaxPadAxes) {
                outRaw[e_ControllerButton_Up] = stickinput::EncodeAxisBinding(ax, -1);
                outRaw[e_ControllerButton_Down] = stickinput::EncodeAxisBinding(ax, 1);
              }
            }
            break;
          case SDL_GAMEPAD_AXIS_LEFTX:
            if (b->input_type == SDL_GAMEPAD_BINDTYPE_AXIS) {
              const int ax = b->input.axis.axis;
              if (ax >= 0 && ax < kMaxPadAxes) {
                outRaw[e_ControllerButton_Left] = stickinput::EncodeAxisBinding(ax, -1);
                outRaw[e_ControllerButton_Right] = stickinput::EncodeAxisBinding(ax, 1);
              }
            }
            break;
          case SDL_GAMEPAD_AXIS_LEFT_TRIGGER:
            outRaw[e_ControllerButton_L2] = raw;
            break;
          case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER:
            outRaw[e_ControllerButton_R2] = raw;
            break;
          default:
            break;
        }
      } else if (b->output_type == SDL_GAMEPAD_BINDTYPE_BUTTON) {
        switch (b->output.button) {
          case SDL_GAMEPAD_BUTTON_NORTH:
            outRaw[e_ControllerButton_Y] = raw;
            break;
          case SDL_GAMEPAD_BUTTON_EAST:
            outRaw[e_ControllerButton_B] = raw;
            break;
          case SDL_GAMEPAD_BUTTON_SOUTH:
            outRaw[e_ControllerButton_A] = raw;
            break;
          case SDL_GAMEPAD_BUTTON_WEST:
            outRaw[e_ControllerButton_X] = raw;
            break;
          case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
            outRaw[e_ControllerButton_L1] = raw;
            break;
          case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:
            outRaw[e_ControllerButton_R1] = raw;
            break;
          case SDL_GAMEPAD_BUTTON_BACK:
            outRaw[e_ControllerButton_Select] = raw;
            break;
          case SDL_GAMEPAD_BUTTON_START:
            outRaw[e_ControllerButton_Start] = raw;
            break;
          default:
            break;
        }
      }
    };

    for (int i = 0; i < bindCount; ++i) {
      const SDL_GamepadBinding* b = bindings[i];
      if (!b) continue;
      if (b->input_type == SDL_GAMEPAD_BINDTYPE_BUTTON && b->input.button >= 0 &&
          b->input.button < kMaxPadButtons) {
        applySlot(b, b->input.button);
      } else if (b->input_type == SDL_GAMEPAD_BINDTYPE_AXIS && b->input.axis.axis >= 0 &&
                 b->input.axis.axis < kMaxPadAxes) {
        applySlot(b, stickinput::EncodeAxisBinding(b->input.axis.axis, 1));
      }
    }
    SDL_free(bindings);
  }

  SDL_CloseGamepad(gp);
}

}  // namespace universalpad

#endif
