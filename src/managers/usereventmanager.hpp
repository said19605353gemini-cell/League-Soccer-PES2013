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
#include <cstdint>
#include <deque>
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

enum class TouchGameplayContext : int {
  Attack = 0,
  Defense = 1,
  SetPieceFreeKick = 2,
  SetPieceCorner = 3,
  SetPiecePenalty = 4
};

enum class TouchSwipeDir : int {
  None = 0,
  Up = 1,
  Right = 2,
  Down = 3,
  Left = 4
};

enum class TouchShotModifier : int {
  None = 0,
  Chip = 1,
  Finesse = 2,
  Power = 3,
  Fake = 4
};

struct TouchSetPieceKick {
  bool pending = false;
  float aimDx = 0.0f;   // normalized screen-right delta
  float aimDy = 0.0f;   // normalized screen-up delta
  float power = 0.6f;   // 0.25 .. 1.0
  float curve = 0.0f;   // -1.0 .. +1.0 (negative = bend left, positive = bend right)
  TouchGameplayContext context = TouchGameplayContext::SetPieceFreeKick;
};

struct TouchSwipeTrailPoint {
  float x = 0.0f;  // normalized 0..1 screen X
  float y = 0.0f;  // normalized 0..1 screen Y
};

struct TouchVisualSnapshot {
  TouchGameplayContext context = TouchGameplayContext::Attack;
  float stickAnchorX = 0.153f;
  float stickAnchorY = 0.745f;
  float stickX = 0.0f;
  float stickY = 0.0f;
  bool stickActive = false;
  bool btnActive[5] = {false, false, false, false, false};
  bool btnLocked[5] = {false, false, false, false, false};
  TouchSwipeDir btnSwipe[5] = {TouchSwipeDir::None, TouchSwipeDir::None, TouchSwipeDir::None,
                               TouchSwipeDir::None, TouchSwipeDir::None};
  bool swipeTrailActive = false;
  std::vector<TouchSwipeTrailPoint> swipeTrail;
};

const int _JOYSTICK_MAX = 8;
const int _JOYSTICK_MAXBUTTONS = 32;
const int _JOYSTICK_MAXAXES = 8;

struct TimedKeyPress {
  unsigned long pressTime_ms = 0;
};

struct TouchControlLayout {
  float stickCx = 0.153f;
  float stickCy = 0.745f;
  float stickRx = 0.078f;
  float stickRy = 0.138f;
  float stickKnobW = 0.076f;
  float stickKnobH = 0.135f;
  // 5 ergonomic Football League-style action buttons (4 arc buttons around KOSU):
  // Slot 0 (bottom-left green):   PAS / DEGIS
  // Slot 1 (upper-left yellow):   ORTA AC / KOSARAK BASKI
  // Slot 2 (upper-right red):     SUT / KAYARAK MUDAHALE
  // Slot 3 (bottom-right cyan):   KOSU & TEKNIK BECERILER / KOSU (largest)
  // Slot 4 (mid-left purple):     ARA PAS / TAKIM BASKISI
  float btnCx[5] = {0.765f, 0.825f, 0.925f, 0.900f, 0.755f};
  float btnCy[5] = {0.865f, 0.515f, 0.555f, 0.815f, 0.675f};
  float btnW[5] = {0.082f, 0.082f, 0.086f, 0.112f, 0.082f};
  float btnH[5] = {0.146f, 0.146f, 0.153f, 0.199f, 0.146f};
  float pauseX = 0.928f;
  float pauseY = 0.022f;
  float pauseW = 0.052f;
  float pauseH = 0.082f;
  float gkX = 0.728f;
  float gkY = 0.022f;
  float gkW = 0.180f;
  float gkH = 0.082f;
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
  void RequestTextInput(bool enable, const SDL_Rect* area = nullptr);
  bool ConsumeTextInputRequest(bool& outEnable, SDL_Rect* outArea = nullptr);
  bool IsTextInputRequested() const { return textInputActive.load(); }
  void SyncPlatformTextInputActive(bool active) { textInputActive.store(active); }
  void InjectVirtualKeyTap(SDL_Keycode key);
  bool PeekMenuTouchTap(float& outNormX, float& outNormY, uint64_t* outSeq = nullptr) const;
  bool ConsumeMenuTouchTap(float& outNormX, float& outNormY);
  void ClearPendingMenuTouchTap(uint64_t maxSeq = UINT64_MAX);
  bool PeekMenuMouseClick(float& outNormX, float& outNormY, uint64_t* outSeq = nullptr) const;
  bool ConsumeMenuMouseClick(float& outNormX, float& outNormY);
  void ClearPendingMenuMouseClick(uint64_t maxSeq = UINT64_MAX);
  bool GetMouseWindowPosNormalized(float& outNormX, float& outNormY, bool& outLeftDown) const;
  void UpdateWindowMetrics(int winW, int winH, int safeX, int safeY, int safeW, int safeH);
  TouchControlLayout GetTouchControlLayout() const;
  void SetTouchGameplayContext(TouchGameplayContext ctx);
  TouchGameplayContext GetTouchGameplayContext() const;
  Vector3 GetTouchDirection() const;
  bool GetTouchButton(int buttonFunction) const;
  TouchShotModifier PeekTouchShotModifier() const;
  TouchShotModifier ConsumeTouchShotModifier();
  bool PeekTouchLobThrough() const;
  bool ConsumeTouchLobThrough();
  bool ConsumeTouchSkillMove();
  bool ConsumeTouchSetPieceKick(TouchSetPieceKick& outKick);
  bool ConsumeTouchPauseRequested();
  bool ConsumeTouchAcademyGkRequested();
  TouchVisualSnapshot GetTouchVisualSnapshot() const;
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
  std::atomic<bool> textInputActive{false};
  SDL_Rect textInputArea{0, 0, 0, 0};
  bool hasTextInputArea = false;
  std::atomic<bool> touchPausePending{false};
  std::atomic<bool> touchAcademyGkPending{false};
  TouchGameplayContext touchContext = TouchGameplayContext::Attack;
  SDL_FingerID touchStickFinger = 0;
  float touchStickAnchorX = 0.153f;
  float touchStickAnchorY = 0.745f;
  float touchStickX = 0.0f;
  float touchStickY = 0.0f;
  SDL_FingerID touchBtnFingers[5] = {0, 0, 0, 0, 0};
  bool touchBtnStates[5] = {false, false, false, false, false};
  bool touchBtnLockedUntilRelease[5] = {false, false, false, false, false};
  float touchBtnStartX[5] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
  float touchBtnStartY[5] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
  uint64_t touchBtnDownTicks_ms[5] = {0, 0, 0, 0, 0};
  uint64_t touchBtnMinHoldUntil_ms[5] = {0, 0, 0, 0, 0};
  TouchSwipeDir touchBtnSwipe[5] = {TouchSwipeDir::None, TouchSwipeDir::None, TouchSwipeDir::None,
                                    TouchSwipeDir::None, TouchSwipeDir::None};
  TouchShotModifier touchShotModifier = TouchShotModifier::None;
  bool touchLobThroughActive = false;
  bool touchSkillMovePending = false;
  uint64_t touchPulseUntil_ms[18] = {};
  SDL_FingerID setPieceSwipeFinger = 0;
  std::vector<TouchSwipeTrailPoint> setPieceSwipeTrail;
  TouchSetPieceKick pendingSetPieceKick;
  struct PendingMenuTap {
    float x = 0.0f;
    float y = 0.0f;
    uint64_t ticksMs = 0;
    uint64_t seq = 0;
  };
  mutable std::deque<PendingMenuTap> pendingMenuTaps;
  uint64_t nextMenuTapSeq = 0;
  mutable std::deque<PendingMenuTap> pendingMenuMouseClicks;
  uint64_t nextMenuMouseClickSeq = 0;
  float lastMouseNormX = -1.0f;
  float lastMouseNormY = -1.0f;
  bool hasLastMouseNorm = false;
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
