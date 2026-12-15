// Copyright 2019 Google LLC & Bastiaan Konings
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//     http://www.apache.org/licenses/LICENSE-2.0
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#ifndef _HPP_MANAGERS_USEREVENT
#define _HPP_MANAGERS_USEREVENT

#include <algorithm>
#include <atomic>
#include <map>
#include <string>
#include <vector>

#include <SDL3/SDL.h>

#include "base/math/vector3.hpp"
#include "defines.hpp"
#include "types/singleton.hpp"

namespace blunted {

class Properties;

enum class TouchControlsMode { Auto = 0, AlwaysOn = 1, AlwaysOff = 2 };

const int _JOYSTICK_MAX = 8;
const int _JOYSTICK_MAXBUTTONS = 32;
const int _JOYSTICK_MAXAXES = 8;

struct TimedKeyPress {
  unsigned long pressTime_ms = 0;
};

struct TouchControlLayout {
  float stickCx = 0.145f;
  float stickCy = 0.740f;
  float stickRx = 0.080f;
  float stickRy = 0.142f;
  float stickKnobW = 0.066f;
  float stickKnobH = 0.118f;
  float btnCx[7] = {0.790f, 0.720f, 0.855f, 0.915f, 0.920f, 0.650f, 0.805f};
  float btnCy[7] = {0.830f, 0.675f, 0.555f, 0.720f, 0.375f, 0.840f, 0.400f};
  float btnW[7] = {0.076f, 0.070f, 0.070f, 0.082f, 0.068f, 0.065f, 0.064f};
  float btnH[7] = {0.135f, 0.124f, 0.124f, 0.146f, 0.120f, 0.115f, 0.113f};
  float pauseX = 0.890f;
  float pauseY = 0.028f;
  float pauseW = 0.092f;
  float pauseH = 0.064f;
  float gkX = 0.690f;
  float gkY = 0.028f;
  float gkW = 0.185f;
  float gkH = 0.064f;
  float aspectScale = 1.0f;
};

class UserEventManager : public Singleton<UserEventManager> {
  friend class Singleton<UserEventManager>;

public:
  UserEventManager();
  ~UserEventManager();

  virtual void Exit();

  virtual void InputSDLEvent(const SDL_Event& event);

  bool GetKeyboardState(SDL_Keycode code) const;
  std::map<SDL_Keycode, TimedKeyPress> GetKeyboardState() const;
  void SetKeyboardState(SDL_Keycode key, bool newState);
  std::string ConsumeTextInput();
  std::vector<SDL_Keycode> ConsumePendingKeyDowns();
  unsigned long GetLastKeyPressDiff_ms();
  unsigned long GetLastKeyPressDiff_ms(SDL_Keycode key);

  bool GetMouseButtonState(int sdlButtonID) const;
  Vector3 GetMouseRelativePos() const;

  // Clamped to the slots this manager tracks; SDL may report more devices.
  int GetJoystickCount() {
    int count = 0;
    if (SDL_JoystickID* ids = SDL_GetJoysticks(&count)) {
      SDL_free(ids);
    }
    return std::min(count, _JOYSTICK_MAX);
  }
  // Clears held keys/buttons, e.g. when the window loses focus and the
  // matching release events will never arrive.
  void ReleaseAllInputs();
  // Incremented whenever SDL reports a keyboard layout change.
  int GetKeymapGeneration() const { return keymapGeneration.load(); }
  // The axis value SDL observed when the device was opened (a trigger rests
  // near -32768, a stick near 0). Returns false when unavailable.
  bool GetJoystickAxisInitialState(int joyID, int axisID, float* state) const;

  void SetTouchGameplayActive(bool active);
  bool IsTouchGameplayActive() const { return touchGameplayActive.load(); }
  void SetTouchMenuBarActive(bool active) { touchMenuBarActive.store(active); }
  bool IsTouchMenuBarActive() const { return touchMenuBarActive.load(); }
  bool HasSeenTouchInput() const { return seenTouchInput.load(); }
  bool HasPhysicalGamepadConnected() const;
  static TouchControlsMode ParseTouchControlsMode(const Properties& config);
  static void SaveTouchControlsMode(Properties& config, TouchControlsMode mode);
  bool ShouldShowTouchControls(const Properties& config) const;
  bool HasStandardGamepad(int joyID) const;
  float GetStandardGamepadValue(int joyID, int controllerButton) const;
  void RequestTextInput(bool enable);
  bool ConsumeTextInputRequest(bool& outEnable);
  void InjectVirtualKeyTap(SDL_Keycode key);
  bool PeekMenuTouchTap(float& outNormX, float& outNormY) const;
  bool ConsumeMenuTouchTap(float& outNormX, float& outNormY);
  void UpdateWindowMetrics(int winW, int winH, int safeX, int safeY, int safeW, int safeH);
  TouchControlLayout GetTouchControlLayout() const;
  Vector3 GetTouchDirection() const;
  bool GetTouchButton(int buttonFunction) const;
  bool ConsumeTouchPauseRequested();
  bool ConsumeTouchAcademyGkRequested();
  void GetTouchVisualState(float& outStickX, float& outStickY, bool& outStickActive,
                           bool outButtons[7]) const;
  bool GetJoyButtonState(int joyID, int sdlJoyButtonID) const;
  void SetJoyButtonState(int joyID, int sdlJoyButtonID, bool newState);

  float GetJoystickAxis(int joyID, int axisID, bool deadzone = true) const;
  float GetJoystickAxisRaw(int joyID, int axisID) const;
  float GetJoystickAxisCalibrationMin(int joyID, int axisID);
  float GetJoystickAxisCalibrationMax(int joyID, int axisID);
  float GetJoystickAxisCalibrationRest(int joyID, int axisID);
  void SetJoystickAxisCalibration(int joyID, int axisID, float min, float max, float rest);

  bool SetJoystickRumble(int joyID, float low_frequency, float high_frequency,
                         unsigned int duration_ms);
  bool TriggerHapticRumble(int joyID, float low_frequency, float high_frequency,
                           unsigned int duration_ms) {
    return SetJoystickRumble(joyID, low_frequency, high_frequency, duration_ms);
  }
  void BroadcastRumble(float low_frequency, float high_frequency, unsigned int duration_ms);

protected:
  // may need to switch to the vectors below in the future. why? SDL_keysym also takes into account
  // unicode and modifier stuff, and contains the SDL_Keycodes. so basically, it's the parent
  // structure, and we are going to need that info at some point, and we can't make an array with
  // the max size (probably) since i guess it has a dynamic size.
  std::map<SDL_Keycode, TimedKeyPress> keyPressed;
  std::string pendingTextInput;
  std::vector<SDL_Keycode> pendingKeyDowns;
  unsigned long lastKeyTime_ms = 0;
  std::atomic<int> keymapGeneration{0};

  bool mousePressed[32];

  SDL_Joystick* joystick[_JOYSTICK_MAX];
  SDL_Gamepad* gameController[_JOYSTICK_MAX];
  // Stable mapping: joystickInstanceNow[slot] holds the SDL instance ID that
  // currently occupies each dense slot (see note below on why slots are used).
  SDL_JoystickID joystickInstanceNow[_JOYSTICK_MAX];
  bool joyButtonPressed[_JOYSTICK_MAX][_JOYSTICK_MAXBUTTONS];
  float joyAxis[_JOYSTICK_MAX][_JOYSTICK_MAXAXES];
  float joyAxisCalibration[_JOYSTICK_MAX][_JOYSTICK_MAXAXES][3];  // min, max, rest

  mutable std::mutex keyPressedMutex;
  mutable std::mutex mousePressedMutex;
  mutable std::mutex joyButtonPressedMutex;
  mutable std::mutex touchMutex;

  std::atomic<bool> touchGameplayActive{false};
  std::atomic<bool> touchMenuBarActive{false};
  std::atomic<bool> seenTouchInput{false};
  std::atomic<int> textInputRequestState{0};  // 0 = none, 1 = stop, 2 = start
  std::atomic<bool> touchPausePending{false};
  std::atomic<bool> touchAcademyGkPending{false};
  SDL_FingerID touchStickFinger = 0;
  float touchStickX = 0.0f;
  float touchStickY = 0.0f;
  SDL_FingerID touchBtnFingers[7] = {0, 0, 0, 0, 0, 0, 0};
  bool touchBtnStates[7] = {false, false, false, false, false, false, false};
  bool pendingMenuTap = false;
  float pendingMenuTapX = 0.0f;
  float pendingMenuTapY = 0.0f;
  int windowMetricsW = 1280;
  int windowMetricsH = 720;
  int safeAreaX = 0;
  int safeAreaY = 0;
  int safeAreaW = 1280;
  int safeAreaH = 720;

  void HandleTouchEvent(const SDL_Event& event);

  // Resolve the dense slot that currently owns the given SDL joystick instance
  // ID, or -1 if it is not tracked.
  int FindJoystickSlot(SDL_JoystickID instance) const;
  // First unused dense slot, or -1 when all slots are taken.
  int FindFreeJoystickSlot() const;
  // Shift every joystick above `removedSlot` down by one (both handles and
  // sampled state), keeping the slots densely packed 0..count-1. Must be called
  // after the removed joystick has been closed and its slot emptied.
  void CompactJoystickSlots(int removedSlot);
};

}  // namespace blunted

#endif
