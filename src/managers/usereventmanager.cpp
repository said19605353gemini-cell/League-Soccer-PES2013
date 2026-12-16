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

#include "usereventmanager.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>
#ifdef __APPLE__
#include <TargetConditionals.h>
#endif
#if defined(__ANDROID__)
#include <SDL3/SDL_system.h>
#endif
#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#endif

#include "base/properties.hpp"
#include "environmentmanager.hpp"
#ifdef GF_USE_RMLUI
#include "systems/graphics/ui/rml_ui_manager.hpp"
#endif

extern void AddGamepad(int deviceIndex, int gamepadID);
extern void RemoveGamepad(int gamepadID);

namespace {

bool IsSensorOrNonGamepadJoystick(SDL_JoystickID joyId, SDL_Joystick* joy) {
  const char* rawName = SDL_GetJoystickNameForID(joyId);
  if (rawName) {
    std::string lower(rawName);
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (lower.find("accelerometer") != std::string::npos ||
        lower.find("sensor") != std::string::npos ||
        lower.find("gyro") != std::string::npos ||
        lower.find("orientation") != std::string::npos) {
      return true;
    }
  }
  if (!SDL_IsGamepad(joyId) && joy != nullptr && SDL_GetNumJoystickButtons(joy) < 4) {
    return true;
  }
  return false;
}

}  // namespace

namespace blunted {

template <>
UserEventManager* Singleton<UserEventManager>::singleton = 0;

UserEventManager::UserEventManager() {
  lastKeyTime_ms = 0;

  // SDL_EnableKeyRepeat(0, SDL_DEFAULT_REPEAT_INTERVAL);

  // yes, SDL starts mousebuttons at 1...
  for (int i = 1; i < 32; i++) {
    mousePressed[i] = false;
  }

  for (int j = 0; j < _JOYSTICK_MAX; j++) {
    joystick[j] = nullptr;
    gameController[j] = nullptr;
    joystickInstanceNow[j] = 0;
    for (int i = 0; i < _JOYSTICK_MAXBUTTONS; i++) {
      joyButtonPressed[j][i] = false;
    }
  }

  for (int j = 0; j < _JOYSTICK_MAX; j++) {
    for (int i = 0; i < _JOYSTICK_MAXAXES; i++) {
      joyAxis[j][i] = 0.0;
      joyAxisCalibration[j][i][0] = -32768.0;
      joyAxisCalibration[j][i][1] = 32767.0;
      joyAxisCalibration[j][i][2] = 0.0;
    }
  }

#ifndef __EMSCRIPTEN__
  // init the joy and gamepad subsystems!
  SDL_Init(SDL_INIT_JOYSTICK | SDL_INIT_GAMEPAD);
#endif

  // Load community gamepad mappings if present (zlib / permissive license)
  int numMappings = SDL_AddGamepadMappingsFromFile("data/gamecontrollerdb.txt");
  if (numMappings <= 0) {
    numMappings = SDL_AddGamepadMappingsFromFile("gamecontrollerdb.txt");
  }
  if (numMappings > 0) {
    printf("[userevent] Loaded %d gamecontroller mappings\n", numMappings);
  }

  int joyCount = 0;
  if (SDL_JoystickID* joyIds = SDL_GetJoysticks(&joyCount)) {
    int slot = 0;
    for (int i = 0; i < joyCount && slot < _JOYSTICK_MAX; i++) {
      const SDL_JoystickID joyId = joyIds[i];
      if (IsSensorOrNonGamepadJoystick(joyId, nullptr)) {
        continue;
      }
      SDL_Joystick* opened = SDL_OpenJoystick(joyId);
      if (!opened) {
        continue;
      }
      if (IsSensorOrNonGamepadJoystick(joyId, opened)) {
        SDL_CloseJoystick(opened);
        continue;
      }
      joystick[slot] = opened;
      if (SDL_IsGamepad(joyId)) {
        gameController[slot] = SDL_OpenGamepad(joyId);
      }
      joystickInstanceNow[slot] = joyId;
      AddGamepad(static_cast<int>(joyId), slot);
      ++slot;
    }
    SDL_free(joyIds);
  }
  SDL_SetJoystickEventsEnabled(true);
}

UserEventManager::~UserEventManager() {
  for (int i = 0; i < _JOYSTICK_MAX; i++) {
    if (gameController[i]) {
      SDL_CloseGamepad(gameController[i]);
      gameController[i] = nullptr;
    }
    if (joystick[i]) {
      SDL_CloseJoystick(joystick[i]);
      joystick[i] = nullptr;
    }
  }
}

void UserEventManager::Exit() {}

void UserEventManager::InputSDLEvent(const SDL_Event& event) {
  switch (event.type) {
    case SDL_EVENT_JOYSTICK_ADDED: {
      const SDL_JoystickID joyId = event.jdevice.which;
      if (FindJoystickSlot(joyId) >= 0)
        break;
      if (IsSensorOrNonGamepadJoystick(joyId, nullptr))
        break;

      SDL_Joystick* joy = SDL_OpenJoystick(joyId);
      if (!joy)
        break;
      if (IsSensorOrNonGamepadJoystick(joyId, joy)) {
        SDL_CloseJoystick(joy);
        break;
      }
      printf("[userevent] Gamepad connected: %u\n", static_cast<unsigned int>(joyId));
      std::unique_lock<std::mutex> lock(joyButtonPressedMutex);
      int slot = FindFreeJoystickSlot();
      if (slot < 0) {
        SDL_CloseJoystick(joy);
        break;
      }
      joystick[slot] = joy;
      gameController[slot] = SDL_IsGamepad(joyId) ? SDL_OpenGamepad(joyId) : nullptr;
      joystickInstanceNow[slot] = joyId;
      for (int i = 0; i < _JOYSTICK_MAXBUTTONS; i++)
        joyButtonPressed[slot][i] = false;
      for (int i = 0; i < _JOYSTICK_MAXAXES; i++) {
        joyAxis[slot][i] = 0.0;
        joyAxisCalibration[slot][i][0] = -32768.0;
        joyAxisCalibration[slot][i][1] = 32767.0;
        joyAxisCalibration[slot][i][2] = 0.0;
      }
      lock.unlock();
      // Constructing the HIDGamepad reloads its config, which re-enters the
      // UserEventManager (SetJoystickAxisCalibration), so add it unlocked.
      AddGamepad(static_cast<int>(joyId), slot);
      break;
    }
    case SDL_EVENT_JOYSTICK_REMOVED: {
      printf("[userevent] Gamepad disconnected: %u\n",
             static_cast<unsigned int>(event.jdevice.which));
      std::unique_lock<std::mutex> lock(joyButtonPressedMutex);
      int slot = FindJoystickSlot(event.jdevice.which);
      if (slot < 0)
        break;
      if (gameController[slot]) {
        SDL_CloseGamepad(gameController[slot]);
        gameController[slot] = nullptr;
      }
      if (joystick[slot]) {
        SDL_CloseJoystick(joystick[slot]);
        joystick[slot] = nullptr;
      }
      joystickInstanceNow[slot] = 0;
      lock.unlock();
      RemoveGamepad(slot);
      lock.lock();
      CompactJoystickSlots(slot);
      break;
    }
    case SDL_EVENT_KEY_DOWN: {
      // OS auto-repeat must not refresh the press time: menus implement their
      // own repeat from the moment the key first went down.
      if (event.key.repeat)
        break;
      SDL_Keycode keyCode = event.key.key;
#ifdef __ANDROID__
      if (keyCode == SDLK_AC_BACK) {
        keyCode = SDLK_ESCAPE;
      } else if (keyCode == SDLK_SELECT || keyCode == SDLK_KP_ENTER) {
        keyCode = SDLK_RETURN;
      }
#endif
      keyPressedMutex.lock();
      keyPressed[keyCode].pressTime_ms =
          EnvironmentManager::GetInstance().GetTime_ms();
      lastKeyTime_ms = keyPressed[keyCode].pressTime_ms;
      pendingKeyDowns.push_back(keyCode);
      keyPressedMutex.unlock();
      break;
    }
    case SDL_EVENT_TEXT_INPUT:
      if (event.text.text && event.text.text[0] != '\0') {
        keyPressedMutex.lock();
        if (pendingTextInput.size() < 4096) {
          pendingTextInput.append(event.text.text);
        }
        keyPressedMutex.unlock();
      }
      break;
    case SDL_EVENT_KEYMAP_CHANGED:
      keymapGeneration++;
      break;
    case SDL_EVENT_KEY_UP: {
      SDL_Keycode keyCode = event.key.key;
#ifdef __ANDROID__
      if (keyCode == SDLK_AC_BACK) {
        keyCode = SDLK_ESCAPE;
      } else if (keyCode == SDLK_SELECT || keyCode == SDLK_KP_ENTER) {
        keyCode = SDLK_RETURN;
      }
#endif
      keyPressedMutex.lock();
      keyPressed.erase(keyCode);
      keyPressedMutex.unlock();
      break;
    }
    case SDL_EVENT_MOUSE_MOTION:
      if (event.motion.which == SDL_TOUCH_MOUSEID)
        break;
      {
        std::lock_guard<std::mutex> lock(touchMutex);
        const float w = static_cast<float>(std::max(1, windowMetricsW));
        const float h = static_cast<float>(std::max(1, windowMetricsH));
        lastMouseNormX = std::clamp(event.motion.x / w, 0.0f, 1.0f);
        lastMouseNormY = std::clamp(event.motion.y / h, 0.0f, 1.0f);
        hasLastMouseNorm = true;
      }
      break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
      if (event.button.which == SDL_TOUCH_MOUSEID)
        break;
      mousePressedMutex.lock();
      if (event.button.button >= 0 && event.button.button < 32)
        mousePressed[event.button.button] = true;
      mousePressedMutex.unlock();
      if (event.button.button == SDL_BUTTON_LEFT) {
        std::lock_guard<std::mutex> lock(touchMutex);
        const float w = static_cast<float>(std::max(1, windowMetricsW));
        const float h = static_cast<float>(std::max(1, windowMetricsH));
        const float nx = std::clamp(event.button.x / w, 0.0f, 1.0f);
        const float ny = std::clamp(event.button.y / h, 0.0f, 1.0f);
        lastMouseNormX = nx;
        lastMouseNormY = ny;
        hasLastMouseNorm = true;
        if (pendingMenuMouseClicks.size() >= 8) {
          pendingMenuMouseClicks.pop_front();
        }
        pendingMenuMouseClicks.push_back(
            PendingMenuTap{nx, ny, SDL_GetTicks(), ++nextMenuMouseClickSeq});
      }
      break;
    case SDL_EVENT_MOUSE_BUTTON_UP:
      if (event.button.which == SDL_TOUCH_MOUSEID)
        break;
      mousePressedMutex.lock();
      if (event.button.button >= 0 && event.button.button < 32)
        mousePressed[event.button.button] = false;
      mousePressedMutex.unlock();
      break;
    case SDL_EVENT_FINGER_DOWN:
    case SDL_EVENT_FINGER_MOTION:
    case SDL_EVENT_FINGER_UP:
    case SDL_EVENT_FINGER_CANCELED:
      seenTouchInput.store(true);
      HandleTouchEvent(event);
      break;
    case SDL_EVENT_JOYSTICK_AXIS_MOTION: {
      std::unique_lock<std::mutex> lock(joyButtonPressedMutex);
      int joyID = FindJoystickSlot(event.jaxis.which);
      if (joyID >= 0 && event.jaxis.axis < _JOYSTICK_MAXAXES)
        joyAxis[joyID][event.jaxis.axis] = event.jaxis.value;
      break;
    }
    case SDL_EVENT_JOYSTICK_HAT_MOTION: {
      std::unique_lock<std::mutex> lock(joyButtonPressedMutex);
      int joyID = FindJoystickSlot(event.jhat.which);
      if (joyID >= 0 && event.jhat.hat == 0) {
        // Map D-pad hat states to virtual button indices (16..19):
        // Button 16: Up, 17: Right, 18: Down, 19: Left
        joyButtonPressed[joyID][16] = (event.jhat.value & SDL_HAT_UP) != 0;
        joyButtonPressed[joyID][17] = (event.jhat.value & SDL_HAT_RIGHT) != 0;
        joyButtonPressed[joyID][18] = (event.jhat.value & SDL_HAT_DOWN) != 0;
        joyButtonPressed[joyID][19] = (event.jhat.value & SDL_HAT_LEFT) != 0;
      }
      break;
    }
    case SDL_EVENT_JOYSTICK_BUTTON_DOWN: {
      std::unique_lock<std::mutex> lock(joyButtonPressedMutex);
      int joyID = FindJoystickSlot(event.jbutton.which);
      if (joyID >= 0 && event.jbutton.button < _JOYSTICK_MAXBUTTONS)
        joyButtonPressed[joyID][event.jbutton.button] = true;
      break;
    }
    case SDL_EVENT_JOYSTICK_BUTTON_UP: {
      std::unique_lock<std::mutex> lock(joyButtonPressedMutex);
      int joyID = FindJoystickSlot(event.jbutton.which);
      if (joyID >= 0 && event.jbutton.button < _JOYSTICK_MAXBUTTONS)
        joyButtonPressed[joyID][event.jbutton.button] = false;
      break;
    }
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP: {
      std::unique_lock<std::mutex> lock(joyButtonPressedMutex);
      const int joyID = FindJoystickSlot(event.gbutton.which);
      if (joyID >= 0) {
        const bool down = (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN);
        switch (event.gbutton.button) {
          case SDL_GAMEPAD_BUTTON_DPAD_UP:
            joyButtonPressed[joyID][16] = down;
            break;
          case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
            joyButtonPressed[joyID][17] = down;
            break;
          case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
            joyButtonPressed[joyID][18] = down;
            break;
          case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
            joyButtonPressed[joyID][19] = down;
            break;
          case SDL_GAMEPAD_BUTTON_SOUTH:
            joyButtonPressed[joyID][0] = down;
            break;
          case SDL_GAMEPAD_BUTTON_EAST:
            joyButtonPressed[joyID][1] = down;
            break;
          case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
            joyButtonPressed[joyID][4] = down;
            break;
          case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:
            joyButtonPressed[joyID][5] = down;
            break;
          default:
            break;
        }
      }
      break;
    }
  }
}

int UserEventManager::FindJoystickSlot(SDL_JoystickID instance) const {
  for (int s = 0; s < _JOYSTICK_MAX; s++) {
    if (joystickInstanceNow[s] == instance)
      return s;
  }
  return -1;
}

int UserEventManager::FindFreeJoystickSlot() const {
  for (int s = 0; s < _JOYSTICK_MAX; s++) {
    if (joystickInstanceNow[s] == 0)
      return s;
  }
  return -1;
}

void UserEventManager::CompactJoystickSlots(int removedSlot) {
  for (int s = removedSlot; s + 1 < _JOYSTICK_MAX; s++) {
    joystick[s] = joystick[s + 1];
    gameController[s] = gameController[s + 1];
    joystickInstanceNow[s] = joystickInstanceNow[s + 1];
    for (int i = 0; i < _JOYSTICK_MAXBUTTONS; i++)
      joyButtonPressed[s][i] = joyButtonPressed[s + 1][i];
    for (int i = 0; i < _JOYSTICK_MAXAXES; i++) {
      joyAxis[s][i] = joyAxis[s + 1][i];
      joyAxisCalibration[s][i][0] = joyAxisCalibration[s + 1][i][0];
      joyAxisCalibration[s][i][1] = joyAxisCalibration[s + 1][i][1];
      joyAxisCalibration[s][i][2] = joyAxisCalibration[s + 1][i][2];
    }
  }
  int top = _JOYSTICK_MAX - 1;
  joystick[top] = nullptr;
  gameController[top] = nullptr;
  joystickInstanceNow[top] = 0;
  for (int i = 0; i < _JOYSTICK_MAXBUTTONS; i++)
    joyButtonPressed[top][i] = false;
  for (int i = 0; i < _JOYSTICK_MAXAXES; i++) {
    joyAxis[top][i] = 0.0;
    joyAxisCalibration[top][i][0] = -32768.0;
    joyAxisCalibration[top][i][1] = 32767.0;
    joyAxisCalibration[top][i][2] = 0.0;
  }
}

bool UserEventManager::SetJoystickRumble(int joyID, float low_frequency, float high_frequency,
                                         unsigned int duration_ms) {
  if (joyID < 0 || joyID >= _JOYSTICK_MAX) {
    return false;
  }
  const float lo = std::max(0.0f, std::min(1.0f, low_frequency));
  const float hi = std::max(0.0f, std::min(1.0f, high_frequency));
  const Uint16 lo16 = static_cast<Uint16>(lo * 65535.0f);
  const Uint16 hi16 = static_cast<Uint16>(hi * 65535.0f);
  if (gameController[joyID]) {
    if (SDL_RumbleGamepad(gameController[joyID], lo16, hi16, duration_ms)) {
      return true;
    }
  }
  if (joystick[joyID]) {
    return SDL_RumbleJoystick(joystick[joyID], lo16, hi16, duration_ms);
  }
  return false;
}

void UserEventManager::BroadcastRumble(float low_frequency, float high_frequency,
                                       unsigned int duration_ms) {
  for (int i = 0; i < _JOYSTICK_MAX; ++i) {
    if (gameController[i] || joystick[i]) {
      SetJoystickRumble(i, low_frequency, high_frequency, duration_ms);
    }
  }
}

bool UserEventManager::GetKeyboardState(SDL_Keycode code) const {
  std::unique_lock<std::mutex> lock(keyPressedMutex);
  return keyPressed.count(code) > 0;
}

std::map<SDL_Keycode, TimedKeyPress> UserEventManager::GetKeyboardState() const {
  std::unique_lock<std::mutex> lock(keyPressedMutex);
  return keyPressed;
}

void UserEventManager::SetKeyboardState(SDL_Keycode key, bool newState) {
  std::unique_lock<std::mutex> lock(keyPressedMutex);
  if (!newState) {
    keyPressed.erase(key);
  } else {
    keyPressed[key].pressTime_ms = EnvironmentManager::GetInstance().GetTime_ms();
  }
}

std::string UserEventManager::ConsumeTextInput() {
  std::unique_lock<std::mutex> lock(keyPressedMutex);
  std::string out;
  out.swap(pendingTextInput);
  return out;
}

std::vector<SDL_Keycode> UserEventManager::ConsumePendingKeyDowns() {
  std::unique_lock<std::mutex> lock(keyPressedMutex);
  std::vector<SDL_Keycode> out;
  out.swap(pendingKeyDowns);
  return out;
}

unsigned long UserEventManager::GetLastKeyPressDiff_ms() {
  std::unique_lock<std::mutex> lock(keyPressedMutex);
  return EnvironmentManager::GetInstance().GetTime_ms() - lastKeyTime_ms;
}

unsigned long UserEventManager::GetLastKeyPressDiff_ms(SDL_Keycode key) {
  std::unique_lock<std::mutex> lock(keyPressedMutex);
  // find(), not operator[]: inserting a key released since the caller's
  // snapshot would leave it reading as held forever.
  auto it = keyPressed.find(key);
  if (it == keyPressed.end())
    return 0;
  return EnvironmentManager::GetInstance().GetTime_ms() - it->second.pressTime_ms;
}

void UserEventManager::ReleaseAllInputs() {
  {
    std::unique_lock<std::mutex> lock(keyPressedMutex);
    keyPressed.clear();
    pendingTextInput.clear();
    pendingKeyDowns.clear();
  }
  {
    std::unique_lock<std::mutex> lock(mousePressedMutex);
    for (int i = 0; i < 32; i++)
      mousePressed[i] = false;
  }
  std::unique_lock<std::mutex> lock(joyButtonPressedMutex);
  for (int j = 0; j < _JOYSTICK_MAX; j++) {
    for (int i = 0; i < _JOYSTICK_MAXBUTTONS; i++)
      joyButtonPressed[j][i] = false;
  }
  {
    std::lock_guard<std::mutex> tlock(touchMutex);
    touchStickFinger = 0;
    const TouchControlLayout L = [this]() {
      const float w = static_cast<float>(std::max(1, windowMetricsW));
      const float h = static_cast<float>(std::max(1, windowMetricsH));
      const float aspect = w / h;
      const float wScale = std::clamp((16.0f / 9.0f) / std::max(0.5f, aspect), 0.72f, 1.05f);
      const float insetL = std::clamp(static_cast<float>(safeAreaX) / w, 0.0f, 0.12f);
      const float insetB =
          std::clamp(static_cast<float>(windowMetricsH - safeAreaY - safeAreaH) / h, 0.0f, 0.10f);
      TouchControlLayout l;
      l.stickRx = 0.078f * wScale;
      l.stickCx = 0.075f + insetL + l.stickRx;
      l.stickCy = 0.745f - insetB * 0.65f;
      return l;
    }();
    touchStickAnchorX = L.stickCx;
    touchStickAnchorY = L.stickCy;
    touchStickX = 0.0f;
    touchStickY = 0.0f;
    for (int i = 0; i < 5; ++i) {
      touchBtnFingers[i] = 0;
      touchBtnStates[i] = false;
      touchBtnLockedUntilRelease[i] = false;
      touchBtnSwipe[i] = TouchSwipeDir::None;
      touchBtnDownTicks_ms[i] = 0;
      touchBtnMinHoldUntil_ms[i] = 0;
    }
    for (int i = 0; i < 18; ++i) {
      touchPulseUntil_ms[i] = 0;
    }
    touchShotModifier = TouchShotModifier::None;
    touchLobThroughActive = false;
    touchSkillMovePending = false;
    setPieceSwipeFinger = 0;
    setPieceSwipeTrail.clear();
    pendingSetPieceKick = TouchSetPieceKick{};
    pendingMenuTaps.clear();
    pendingMenuMouseClicks.clear();
  }
}

bool UserEventManager::GetJoystickAxisInitialState(int joyID, int axisID, float* state) const {
  if (joyID < 0 || joyID >= _JOYSTICK_MAX || axisID < 0 || axisID >= _JOYSTICK_MAXAXES || !state)
    return false;
  std::unique_lock<std::mutex> lock(joyButtonPressedMutex);
  Sint16 initial = 0;
  if (!joystick[joyID] || !SDL_GetJoystickAxisInitialState(joystick[joyID], axisID, &initial))
    return false;
  *state = initial;
  return true;
}

bool UserEventManager::GetMouseButtonState(int sdlButtonID) const {
  if (sdlButtonID < 0 || sdlButtonID >= 32)
    return false;
  std::unique_lock<std::mutex> lock(mousePressedMutex);
  return mousePressed[sdlButtonID];
}

Vector3 UserEventManager::GetMouseRelativePos() const {
  Vector3 mousePos;
  mousePos.coords[2] = 0;
  float x = 0.0f, y = 0.0f;
  SDL_GetRelativeMouseState(&x, &y);
  mousePos.coords[0] = x;
  mousePos.coords[1] = y;
  return mousePos;
}

bool UserEventManager::GetJoyButtonState(int joyID, int sdlJoyButtonID) const {
  if (joyID < 0 || joyID >= _JOYSTICK_MAX || sdlJoyButtonID < 0 ||
      sdlJoyButtonID >= _JOYSTICK_MAXBUTTONS)
    return false;
  std::unique_lock<std::mutex> lock(joyButtonPressedMutex);
  return joyButtonPressed[joyID][sdlJoyButtonID];
}

void UserEventManager::SetJoyButtonState(int joyID, int sdlJoyButtonID, bool newState) {
  if (joyID < 0 || joyID >= _JOYSTICK_MAX || sdlJoyButtonID < 0 ||
      sdlJoyButtonID >= _JOYSTICK_MAXBUTTONS)
    return;
  std::unique_lock<std::mutex> lock(joyButtonPressedMutex);
  joyButtonPressed[joyID][sdlJoyButtonID] = newState;
}

float UserEventManager::GetJoystickAxis(int joyID, int axisID, bool deadzone) const {
  if (joyID < 0 || joyID >= _JOYSTICK_MAX || axisID < 0 || axisID >= _JOYSTICK_MAXAXES)
    return 0.0f;
  std::unique_lock<std::mutex> lock(joyButtonPressedMutex);

  float min = joyAxisCalibration[joyID][axisID][0];
  float max = joyAxisCalibration[joyID][axisID][1];
  float rest = joyAxisCalibration[joyID][axisID][2];

  float value = joyAxis[joyID][axisID];

  if (value < min)
    value = min;
  if (value > max)
    value = max;
  float scale = max - min;
  if (scale == 0.0)
    scale = 0.01;  // avoid division by zero, axis would be defunct though if scale evaluates to 0

  // bring value in range 0 .. 1
  value -= min;
  value /= scale;

  // bring rest in range 0 .. 1
  rest -= min;
  rest /= scale;

  // deadzone
  if (deadzone)
    if (fabs(rest - value) < 0.1)
      value = rest;

  if (value < rest) {
    // bring value in range 0 .. -1
    if (rest > 0.001f) {
      value /= rest;
      value -= 1.0;
    } else {
      value = -1.0f;
    }
  } else if (value > rest) {
    // bring value in range 0 .. 1
    scale = 1.0 - rest;
    if (scale > 0.001f) {
      value -= rest;
      value /= scale;
    } else {
      value = 1.0f;
    }
  } else {  // value == rest
    value = 0.0;
  }

  return value;
}

float UserEventManager::GetJoystickAxisRaw(int joyID, int axisID) const {
  if (joyID < 0 || joyID >= _JOYSTICK_MAX || axisID < 0 || axisID >= _JOYSTICK_MAXAXES)
    return 0.0f;
  std::unique_lock<std::mutex> lock(joyButtonPressedMutex);
  return joyAxis[joyID][axisID];
}

float UserEventManager::GetJoystickAxisCalibrationMin(int joyID, int axisID) {
  if (joyID < 0 || joyID >= _JOYSTICK_MAX || axisID < 0 || axisID >= _JOYSTICK_MAXAXES)
    return 0.0f;
  std::unique_lock<std::mutex> lock(joyButtonPressedMutex);
  return joyAxisCalibration[joyID][axisID][0];
}

float UserEventManager::GetJoystickAxisCalibrationMax(int joyID, int axisID) {
  if (joyID < 0 || joyID >= _JOYSTICK_MAX || axisID < 0 || axisID >= _JOYSTICK_MAXAXES)
    return 0.0f;
  std::unique_lock<std::mutex> lock(joyButtonPressedMutex);
  return joyAxisCalibration[joyID][axisID][1];
}

float UserEventManager::GetJoystickAxisCalibrationRest(int joyID, int axisID) {
  if (joyID < 0 || joyID >= _JOYSTICK_MAX || axisID < 0 || axisID >= _JOYSTICK_MAXAXES)
    return 0.0f;
  std::unique_lock<std::mutex> lock(joyButtonPressedMutex);
  return joyAxisCalibration[joyID][axisID][2];
}

void UserEventManager::SetJoystickAxisCalibration(int joyID, int axisID, float min, float max,
                                                  float rest) {
  if (joyID < 0 || joyID >= _JOYSTICK_MAX || axisID < 0 || axisID >= _JOYSTICK_MAXAXES)
    return;
  std::unique_lock<std::mutex> lock(joyButtonPressedMutex);
  joyAxisCalibration[joyID][axisID][0] = min;
  joyAxisCalibration[joyID][axisID][1] = max;
  joyAxisCalibration[joyID][axisID][2] = rest;

  // rest has to be within min/max range
  if (joyAxisCalibration[joyID][axisID][2] < joyAxisCalibration[joyID][axisID][0])
    joyAxisCalibration[joyID][axisID][2] = joyAxisCalibration[joyID][axisID][0];
  if (joyAxisCalibration[joyID][axisID][2] > joyAxisCalibration[joyID][axisID][1])
    joyAxisCalibration[joyID][axisID][2] = joyAxisCalibration[joyID][axisID][1];
  joyAxis[joyID][axisID] = rest;
}

void UserEventManager::SetTouchGameplayActive(bool active) {
  const bool prev = touchGameplayActive.exchange(active);
  if (active) {
    std::lock_guard<std::mutex> lock(touchMutex);
    pendingMenuTaps.clear();
  }
  if (prev && !active) {
    std::lock_guard<std::mutex> lock(touchMutex);
    touchStickFinger = 0;
    touchStickX = 0.0f;
    touchStickY = 0.0f;
    for (int i = 0; i < 5; ++i) {
      touchBtnFingers[i] = 0;
      touchBtnStates[i] = false;
      touchBtnSwipe[i] = TouchSwipeDir::None;
      touchBtnDownTicks_ms[i] = 0;
      touchBtnMinHoldUntil_ms[i] = 0;
    }
    for (int i = 0; i < 18; ++i) {
      touchPulseUntil_ms[i] = 0;
    }
    touchShotModifier = TouchShotModifier::None;
    touchLobThroughActive = false;
    touchSkillMovePending = false;
    setPieceSwipeFinger = 0;
    setPieceSwipeTrail.clear();
    pendingSetPieceKick = TouchSetPieceKick{};
    pendingMenuTaps.clear();
    pendingMenuMouseClicks.clear();
  }
}

bool UserEventManager::HasPhysicalGamepadConnected() const {
  std::lock_guard<std::mutex> lock(joyButtonPressedMutex);
  for (int s = 0; s < _JOYSTICK_MAX; ++s) {
    if (gameController[s] != nullptr)
      return true;
    if (joystick[s] != nullptr && !IsSensorOrNonGamepadJoystick(joystickInstanceNow[s], joystick[s]))
      return true;
  }
  return false;
}

TouchControlsMode UserEventManager::ParseTouchControlsMode(const Properties& config) {
  const std::string modeStr = config.Get("input_touch_controls_mode", "");
  if (modeStr == "off") {
    return TouchControlsMode::AlwaysOff;
  }
  if (modeStr == "on") {
    return TouchControlsMode::AlwaysOn;
  }
  if (modeStr == "auto") {
    return TouchControlsMode::Auto;
  }
  return config.GetBool("input_touch_controls", false) ? TouchControlsMode::AlwaysOn
                                                       : TouchControlsMode::Auto;
}

void UserEventManager::SaveTouchControlsMode(Properties& config, TouchControlsMode mode) {
  const char* modeName = "auto";
  if (mode == TouchControlsMode::AlwaysOn) {
    modeName = "on";
  } else if (mode == TouchControlsMode::AlwaysOff) {
    modeName = "off";
  }
  config.Set("input_touch_controls_mode", modeName);
  config.SetBool("input_touch_controls", mode == TouchControlsMode::AlwaysOn);
}

bool UserEventManager::ShouldShowTouchControls(const Properties& config) const {
  const TouchControlsMode mode = ParseTouchControlsMode(config);
  if (mode == TouchControlsMode::AlwaysOff) {
    return false;
  }
  if (mode == TouchControlsMode::AlwaysOn) {
    return true;
  }
  if (HasPhysicalGamepadConnected()) {
    return false;
  }
  bool isMobileTouchPlatform = false;
#if defined(__ANDROID__)
  isMobileTouchPlatform = !SDL_IsTV();
#elif defined(__APPLE__) && TARGET_OS_IOS
  isMobileTouchPlatform = true;
#endif
  return isMobileTouchPlatform || HasSeenTouchInput();
}

bool UserEventManager::HasStandardGamepad(int joyID) const {
  if (joyID < 0 || joyID >= _JOYSTICK_MAX)
    return false;
  std::lock_guard<std::mutex> lock(joyButtonPressedMutex);
  return gameController[joyID] != nullptr;
}

float UserEventManager::GetStandardGamepadValue(int joyID, int controllerButton) const {
  if (joyID < 0 || joyID >= _JOYSTICK_MAX)
    return 0.0f;
  std::lock_guard<std::mutex> lock(joyButtonPressedMutex);
  SDL_Gamepad* pad = gameController[joyID];
  if (!pad)
    return 0.0f;

  auto normAxis = [](Sint16 raw) -> float {
    float v = (raw < 0) ? (static_cast<float>(raw) / 32768.0f)
                        : (static_cast<float>(raw) / 32767.0f);
    return (std::fabs(v) < 0.08f) ? 0.0f : std::clamp(v, -1.0f, 1.0f);
  };

  switch (controllerButton) {
    case 0: {  // Up (e_ControllerButton_Up)
      if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_UP))
        return 1.0f;
      const float y = normAxis(SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY));
      return (y < 0.0f) ? -y : 0.0f;
    }
    case 1: {  // Right (e_ControllerButton_Right)
      if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_RIGHT))
        return 1.0f;
      const float x = normAxis(SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX));
      return (x > 0.0f) ? x : 0.0f;
    }
    case 2: {  // Down (e_ControllerButton_Down)
      if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_DOWN))
        return 1.0f;
      const float y = normAxis(SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY));
      return (y > 0.0f) ? y : 0.0f;
    }
    case 3: {  // Left (e_ControllerButton_Left)
      if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_LEFT))
        return 1.0f;
      const float x = normAxis(SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX));
      return (x < 0.0f) ? -x : 0.0f;
    }
    case 4:  // Y / Triangle
      return SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_NORTH) ? 1.0f : 0.0f;
    case 5:  // B / Circle
      return SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_EAST) ? 1.0f : 0.0f;
    case 6:  // A / Cross
      return SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_SOUTH) ? 1.0f : 0.0f;
    case 7:  // X / Square
      return SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_WEST) ? 1.0f : 0.0f;
    case 8:  // L1
      return SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER) ? 1.0f : 0.0f;
    case 9: {  // L2
      const float lt =
          static_cast<float>(SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER)) / 32767.0f;
      return (lt > 0.15f) ? std::clamp(lt, 0.0f, 1.0f) : 0.0f;
    }
    case 10:  // R1
      return SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER) ? 1.0f : 0.0f;
    case 11: {  // R2
      const float rt =
          static_cast<float>(SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)) / 32767.0f;
      return (rt > 0.15f) ? std::clamp(rt, 0.0f, 1.0f) : 0.0f;
    }
    case 12:  // Select / Back
      return SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_BACK) ? 1.0f : 0.0f;
    case 13:  // Start
      return SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_START) ? 1.0f : 0.0f;
    default:
      return 0.0f;
  }
}

void UserEventManager::RequestTextInput(bool enable, const SDL_Rect* area) {
  {
    std::lock_guard<std::mutex> lock(touchMutex);
    if (enable && area != nullptr && area->w > 0 && area->h > 0) {
      textInputArea = *area;
      hasTextInputArea = true;
    } else if (!enable) {
      hasTextInputArea = false;
    }
  }
  textInputActive.store(enable);
  textInputRequestState.store(enable ? 2 : 1);
}

bool UserEventManager::ConsumeTextInputRequest(bool& outEnable, SDL_Rect* outArea) {
  const int val = textInputRequestState.exchange(0);
  if (val == 0)
    return false;
  outEnable = (val == 2);
  if (outArea != nullptr) {
    std::lock_guard<std::mutex> lock(touchMutex);
    if (outEnable && hasTextInputArea) {
      *outArea = textInputArea;
    } else {
      *outArea = SDL_Rect{0, 0, 0, 0};
    }
  }
  return true;
}

void UserEventManager::InjectVirtualKeyTap(SDL_Keycode key) {
  std::lock_guard<std::mutex> lock(keyPressedMutex);
  lastKeyTime_ms = EnvironmentManager::GetInstance().GetTime_ms();
  pendingKeyDowns.push_back(key);
}

bool UserEventManager::PeekMenuTouchTap(float& outNormX, float& outNormY, uint64_t* outSeq) const {
  const uint64_t nowMs = SDL_GetTicks();
  std::lock_guard<std::mutex> lock(touchMutex);
  while (!pendingMenuTaps.empty() && (nowMs - pendingMenuTaps.front().ticksMs) > 400) {
    pendingMenuTaps.pop_front();
  }
  if (pendingMenuTaps.empty())
    return false;
  outNormX = pendingMenuTaps.front().x;
  outNormY = pendingMenuTaps.front().y;
  if (outSeq != nullptr) {
    *outSeq = pendingMenuTaps.front().seq;
  }
  return true;
}

bool UserEventManager::ConsumeMenuTouchTap(float& outNormX, float& outNormY) {
  const uint64_t nowMs = SDL_GetTicks();
  std::lock_guard<std::mutex> lock(touchMutex);
  while (!pendingMenuTaps.empty() && (nowMs - pendingMenuTaps.front().ticksMs) > 400) {
    pendingMenuTaps.pop_front();
  }
  if (pendingMenuTaps.empty())
    return false;
  outNormX = pendingMenuTaps.front().x;
  outNormY = pendingMenuTaps.front().y;
  pendingMenuTaps.pop_front();
  return true;
}

void UserEventManager::ClearPendingMenuTouchTap(uint64_t maxSeq) {
  const uint64_t nowMs = SDL_GetTicks();
  std::lock_guard<std::mutex> lock(touchMutex);
  while (!pendingMenuTaps.empty() && (nowMs - pendingMenuTaps.front().ticksMs) > 400) {
    pendingMenuTaps.pop_front();
  }
  while (!pendingMenuTaps.empty() && pendingMenuTaps.front().seq <= maxSeq) {
    pendingMenuTaps.pop_front();
  }
}

bool UserEventManager::PeekMenuMouseClick(float& outNormX, float& outNormY,
                                            uint64_t* outSeq) const {
  const uint64_t nowMs = SDL_GetTicks();
  std::lock_guard<std::mutex> lock(touchMutex);
  while (!pendingMenuMouseClicks.empty() &&
         (nowMs - pendingMenuMouseClicks.front().ticksMs) > 400) {
    pendingMenuMouseClicks.pop_front();
  }
  if (pendingMenuMouseClicks.empty())
    return false;
  outNormX = pendingMenuMouseClicks.front().x;
  outNormY = pendingMenuMouseClicks.front().y;
  if (outSeq != nullptr) {
    *outSeq = pendingMenuMouseClicks.front().seq;
  }
  return true;
}

bool UserEventManager::ConsumeMenuMouseClick(float& outNormX, float& outNormY) {
  const uint64_t nowMs = SDL_GetTicks();
  std::lock_guard<std::mutex> lock(touchMutex);
  while (!pendingMenuMouseClicks.empty() &&
         (nowMs - pendingMenuMouseClicks.front().ticksMs) > 400) {
    pendingMenuMouseClicks.pop_front();
  }
  if (pendingMenuMouseClicks.empty())
    return false;
  outNormX = pendingMenuMouseClicks.front().x;
  outNormY = pendingMenuMouseClicks.front().y;
  pendingMenuMouseClicks.pop_front();
  return true;
}

void UserEventManager::ClearPendingMenuMouseClick(uint64_t maxSeq) {
  const uint64_t nowMs = SDL_GetTicks();
  std::lock_guard<std::mutex> lock(touchMutex);
  while (!pendingMenuMouseClicks.empty() &&
         (nowMs - pendingMenuMouseClicks.front().ticksMs) > 400) {
    pendingMenuMouseClicks.pop_front();
  }
  while (!pendingMenuMouseClicks.empty() && pendingMenuMouseClicks.front().seq <= maxSeq) {
    pendingMenuMouseClicks.pop_front();
  }
}

bool UserEventManager::GetMouseWindowPosNormalized(float& outNormX, float& outNormY,
                                                   bool& outLeftDown) const {
  outLeftDown = GetMouseButtonState(SDL_BUTTON_LEFT);
  {
    std::lock_guard<std::mutex> lock(touchMutex);
    if (hasLastMouseNorm) {
      outNormX = lastMouseNormX;
      outNormY = lastMouseNormY;
      return true;
    }
  }
  return false;
}

void UserEventManager::UpdateWindowMetrics(int winW, int winH, int safeX, int safeY, int safeW,
                                           int safeH) {
  std::lock_guard<std::mutex> lock(touchMutex);
  windowMetricsW = std::max(1, winW);
  windowMetricsH = std::max(1, winH);
  safeAreaX = std::clamp(safeX, 0, windowMetricsW - 1);
  safeAreaY = std::clamp(safeY, 0, windowMetricsH - 1);
  safeAreaW = std::clamp(safeW, 1, windowMetricsW - safeAreaX);
  safeAreaH = std::clamp(safeH, 1, windowMetricsH - safeAreaY);
}

TouchControlLayout UserEventManager::GetTouchControlLayout() const {
  std::lock_guard<std::mutex> lock(touchMutex);
  TouchControlLayout L;
  const float w = static_cast<float>(std::max(1, windowMetricsW));
  const float h = static_cast<float>(std::max(1, windowMetricsH));
  const float aspect = w / h;
  // Normalize horizontal sizes vs 16:9 so buttons remain round & thumb-sized on 20:9 / 21:9 phones
  const float wScale = std::clamp((16.0f / 9.0f) / std::max(0.5f, aspect), 0.72f, 1.05f);
  const float insetL = std::clamp(static_cast<float>(safeAreaX) / w, 0.0f, 0.12f);
  const float insetR =
      std::clamp(static_cast<float>(windowMetricsW - safeAreaX - safeAreaW) / w, 0.0f, 0.12f);
  const float insetT = std::clamp(static_cast<float>(safeAreaY) / h, 0.0f, 0.08f);
  const float insetB =
      std::clamp(static_cast<float>(windowMetricsH - safeAreaY - safeAreaH) / h, 0.0f, 0.10f);

  L.aspectScale = wScale;
  L.stickRx = 0.078f * wScale;
  L.stickRy = 0.138f;
  L.stickKnobW = 0.076f * wScale;
  L.stickKnobH = 0.135f;
  L.stickCx = 0.075f + insetL + L.stickRx;
  L.stickCy = 0.745f - insetB * 0.65f;

  // 5 Football League-style ergonomic arc buttons (4 around KOSU):
  // Slot 0: bottom-left (PAS / DEGIS)
  // Slot 1: upper-left (ORTA AC / KOSARAK BASKI)
  // Slot 2: upper-right (SUT / KAYARAK MUDAHALE)
  // Slot 3: bottom-right largest (KOSU & TEKNIK / KOSU)
  // Slot 4: mid-left (ARA PAS / TAKIM BASKISI)
  static constexpr float kBaseBtnOffsetX[5] = {0.235f, 0.175f, 0.075f, 0.100f, 0.245f};
  static constexpr float kBaseBtnCy[5] = {0.865f, 0.515f, 0.555f, 0.815f, 0.675f};
  static constexpr float kBaseBtnW[5] = {0.082f, 0.082f, 0.086f, 0.112f, 0.082f};
  static constexpr float kBaseBtnH[5] = {0.146f, 0.146f, 0.153f, 0.199f, 0.146f};
  for (int i = 0; i < 5; ++i) {
    L.btnW[i] = kBaseBtnW[i] * wScale;
    L.btnH[i] = kBaseBtnH[i];
    L.btnCx[i] = 1.0f - insetR - kBaseBtnOffsetX[i] * wScale;
    L.btnCy[i] = kBaseBtnCy[i] - insetB * 0.65f;
  }

  L.pauseW = 0.052f * wScale;
  L.pauseH = 0.082f;
  L.pauseX = 1.0f - insetR - 0.020f - L.pauseW;
  L.pauseY = 0.022f + insetT;

  L.gkW = 0.180f * wScale;
  L.gkH = 0.082f;
  L.gkX = L.pauseX - 0.015f - L.gkW;
  L.gkY = 0.022f + insetT;
  return L;
}

void UserEventManager::SetTouchGameplayContext(TouchGameplayContext ctx) {
  std::lock_guard<std::mutex> lock(touchMutex);
  if (touchContext != ctx) {
    const bool prevDefense = (touchContext == TouchGameplayContext::Defense);
    const bool nextDefense = (ctx == TouchGameplayContext::Defense);
    const bool nextSetPiece = (ctx == TouchGameplayContext::SetPieceFreeKick ||
                               ctx == TouchGameplayContext::SetPieceCorner ||
                               ctx == TouchGameplayContext::SetPiecePenalty);
    if (prevDefense != nextDefense || nextSetPiece) {
      // Lock currently held action slots until the finger lifts and taps again, so e.g. holding
      // KOSARAK BASKI when winning possession updates the button label without firing ORTA AC.
      for (int i = 0; i < 5; ++i) {
        if (i == 3 && !nextSetPiece) {
          continue;
        }
        if (touchBtnStates[i]) {
          touchBtnLockedUntilRelease[i] = true;
        }
        touchBtnMinHoldUntil_ms[i] = 0;
        touchBtnSwipe[i] = TouchSwipeDir::None;
      }
      for (int i = 0; i < 18; ++i) {
        touchPulseUntil_ms[i] = 0;
      }
      touchShotModifier = TouchShotModifier::None;
      touchLobThroughActive = false;
      touchSkillMovePending = false;
    }

    touchContext = ctx;
    if (!nextSetPiece) {
      setPieceSwipeFinger = 0;
      setPieceSwipeTrail.clear();
      pendingSetPieceKick.pending = false;
    }
  }
}

TouchGameplayContext UserEventManager::GetTouchGameplayContext() const {
  std::lock_guard<std::mutex> lock(touchMutex);
  return touchContext;
}

void UserEventManager::HandleTouchEvent(const SDL_Event& event) {
  const float fx = event.tfinger.x;
  const float fy = event.tfinger.y;

  if (!touchGameplayActive.load()) {
    if (event.type == SDL_EVENT_FINGER_DOWN) {
      bool rmlBarHandlesZones = false;
#ifdef GF_USE_RMLUI
      rmlBarHandlesZones = RmlUiManager::GetInstance().IsMenuTouchBarVisible();
#endif
      if (!rmlBarHandlesZones && touchMenuBarActive.load() && fy >= 0.89f) {
        struct MenuTouchZone {
          float x0, x1;
          SDL_Keycode key;
        };
        static constexpr MenuTouchZone kMenuZones[7] = {
            {0.010f, 0.068f, SDLK_LEFT},   {0.072f, 0.130f, SDLK_UP},
            {0.134f, 0.192f, SDLK_DOWN},   {0.196f, 0.254f, SDLK_RIGHT},
            {0.660f, 0.768f, SDLK_ESCAPE}, {0.774f, 0.858f, SDLK_TAB},
            {0.864f, 0.990f, SDLK_RETURN},
        };
        for (const auto& z : kMenuZones) {
          if (fx >= z.x0 && fx <= z.x1) {
            InjectVirtualKeyTap(z.key);
            return;
          }
        }
      }
      std::lock_guard<std::mutex> lock(touchMutex);
      while (pendingMenuTaps.size() >= 4) {
        pendingMenuTaps.pop_front();
      }
      pendingMenuTaps.push_back({fx, fy, SDL_GetTicks(), ++nextMenuTapSeq});
    }
    return;
  }

  const TouchControlLayout L = GetTouchControlLayout();
  const float stickRx = std::max(0.04f, L.stickRx * 1.44f);
  const float stickRy = std::max(0.05f, L.stickRy * 0.81f);
  const SDL_FingerID fid = event.tfinger.fingerID;
  const uint64_t nowMs = SDL_GetTicks();

  auto updateStickFromFinger = [&](float curX, float curY) {
    float dx = (curX - touchStickAnchorX) / stickRx;
    float dy = (touchStickAnchorY - curY) / stickRy;
    const float len = std::sqrt(dx * dx + dy * dy);
    if (len > 1.0f) {
      dx /= len;
      dy /= len;
    }
    touchStickX = (len < 0.12f) ? 0.0f : dx;
    touchStickY = (len < 0.12f) ? 0.0f : dy;
  };

  auto classifySwipe = [&](int btn, float curX, float curY) {
    const float dx = curX - touchBtnStartX[btn];
    const float dy = curY - touchBtnStartY[btn];
    const float dxScaled = dx / std::max(0.5f, L.aspectScale);
    const float dist = std::sqrt(dxScaled * dxScaled + dy * dy);
    if (dist < 0.036f) {
      return TouchSwipeDir::None;
    }
    if (std::fabs(dy) >= std::fabs(dxScaled)) {
      return (dy < 0.0f) ? TouchSwipeDir::Up : TouchSwipeDir::Down;
    }
    return (dxScaled > 0.0f) ? TouchSwipeDir::Right : TouchSwipeDir::Left;
  };

  std::lock_guard<std::mutex> lock(touchMutex);
  const bool isSetPieceSwipeMode = (touchContext == TouchGameplayContext::SetPieceFreeKick ||
                                    touchContext == TouchGameplayContext::SetPieceCorner ||
                                    touchContext == TouchGameplayContext::SetPiecePenalty);

  if (event.type == SDL_EVENT_FINGER_DOWN) {
    if (fx >= L.pauseX && fx <= L.pauseX + L.pauseW && fy >= L.pauseY &&
        fy <= L.pauseY + L.pauseH + 0.02f) {
      touchPausePending.store(true);
      return;
    }
    if (fx >= L.gkX && fx <= L.gkX + L.gkW && fy >= L.gkY && fy <= L.gkY + L.gkH + 0.02f) {
      touchAcademyGkPending.store(true);
      return;
    }

    int bestBtn = -1;
    float bestDist2 = 1.0e9f;
    for (int i = 0; i < 5; ++i) {
      const float rx = std::max(0.035f, L.btnW[i] * 0.62f);
      const float ry = std::max(0.045f, L.btnH[i] * 0.62f);
      const float dx = (fx - L.btnCx[i]) / rx;
      const float dy = (fy - L.btnCy[i]) / ry;
      const float d2 = dx * dx + dy * dy;
      if (d2 <= 1.0f && d2 < bestDist2) {
        bestDist2 = d2;
        bestBtn = i;
      }
    }
    if (bestBtn >= 0) {
      touchBtnFingers[bestBtn] = fid;
      touchBtnStates[bestBtn] = true;
      touchBtnLockedUntilRelease[bestBtn] = false;
      touchBtnStartX[bestBtn] = fx;
      touchBtnStartY[bestBtn] = fy;
      touchBtnDownTicks_ms[bestBtn] = nowMs;
      touchBtnMinHoldUntil_ms[bestBtn] = nowMs + 35;
      touchBtnSwipe[bestBtn] = TouchSwipeDir::None;
      if (touchContext != TouchGameplayContext::Defense) {
        if (bestBtn == 1) {
          touchLobThroughActive = false;
        } else if (bestBtn == 2) {
          touchShotModifier = TouchShotModifier::None;
        }
      }
      return;
    }

    if (isSetPieceSwipeMode && setPieceSwipeFinger == 0 && fy > 0.14f) {
      // Allow drawing a free-kick / corner / penalty trajectory anywhere in the open pitch area.
      const bool inRestStickCore =
          (fx < L.stickCx + stickRx * 0.85f && fy > L.stickCy - stickRy * 0.85f &&
           touchContext != TouchGameplayContext::SetPiecePenalty);
      if (!inRestStickCore) {
        setPieceSwipeFinger = fid;
        setPieceSwipeTrail.clear();
        setPieceSwipeTrail.push_back(TouchSwipeTrailPoint{fx, fy});
        return;
      }
    }

    if (touchStickFinger == 0 && fx < 0.45f && fy > 0.24f) {
      touchStickFinger = fid;
      // Floating joystick centered smoothly near initial thumb press within left comfort zone
      touchStickAnchorX = std::clamp(fx, L.stickRx + 0.02f, 0.34f);
      touchStickAnchorY = std::clamp(fy, 0.45f, 0.86f);
      updateStickFromFinger(fx, fy);
      return;
    }
  } else if (event.type == SDL_EVENT_FINGER_MOTION) {
    if (fid == setPieceSwipeFinger && setPieceSwipeFinger != 0) {
      if (setPieceSwipeTrail.empty()) {
        setPieceSwipeTrail.push_back(TouchSwipeTrailPoint{fx, fy});
      } else {
        const auto& last = setPieceSwipeTrail.back();
        const float dx = fx - last.x;
        const float dy = fy - last.y;
        if (dx * dx + dy * dy >= 0.00025f && setPieceSwipeTrail.size() < 16) {
          setPieceSwipeTrail.push_back(TouchSwipeTrailPoint{fx, fy});
        }
      }
      return;
    }
    if (fid == touchStickFinger && touchStickFinger != 0) {
      updateStickFromFinger(fx, fy);
      return;
    }
    for (int i = 0; i < 5; ++i) {
      if (touchBtnFingers[i] == fid && touchBtnStates[i] && !touchBtnLockedUntilRelease[i]) {
        const TouchSwipeDir dir = classifySwipe(i, fx, fy);
        if (dir != TouchSwipeDir::None && dir != touchBtnSwipe[i]) {
          touchBtnSwipe[i] = dir;
          if (touchContext != TouchGameplayContext::Defense) {
            if (i == 0 && dir == TouchSwipeDir::Up) {
              // PAS swipe UP -> Lob Pass (HighPass pulse)
              touchPulseUntil_ms[5] = nowMs + 140;
            } else if (i == 1 && dir == TouchSwipeDir::Up) {
              // ARA swipe UP -> Lob Through
              touchLobThroughActive = true;
              touchPulseUntil_ms[5] = nowMs + 140;
            } else if (i == 2) {
              // SUT 4-way swipes
              if (dir == TouchSwipeDir::Up) {
                touchShotModifier = TouchShotModifier::Chip;
              } else if (dir == TouchSwipeDir::Down) {
                touchShotModifier = TouchShotModifier::Finesse;
              } else if (dir == TouchSwipeDir::Right) {
                touchShotModifier = TouchShotModifier::Power;
              } else if (dir == TouchSwipeDir::Left) {
                touchShotModifier = TouchShotModifier::Fake;
              }
            } else if (i == 3 &&
                       (dir == TouchSwipeDir::Left || dir == TouchSwipeDir::Up ||
                        dir == TouchSwipeDir::Right)) {
              // KOSU & TEKNIK BECERILER swipe -> Skill Move
              touchSkillMovePending = true;
              touchPulseUntil_ms[15] = nowMs + 150;
            }
          } else {
            if (i == 1 && dir == TouchSwipeDir::Up) {
              // BASIN swipe UP -> Teammate Press
              touchPulseUntil_ms[11] = nowMs + 180;
            }
          }
        }
      }
    }
  } else if (event.type == SDL_EVENT_FINGER_UP || event.type == SDL_EVENT_FINGER_CANCELED) {
    if (fid == setPieceSwipeFinger && setPieceSwipeFinger != 0) {
      if (event.type == SDL_EVENT_FINGER_UP) {
        if (setPieceSwipeTrail.empty() ||
            (std::fabs(fx - setPieceSwipeTrail.back().x) +
             std::fabs(fy - setPieceSwipeTrail.back().y)) > 0.004f) {
          if (setPieceSwipeTrail.size() < 16) {
            setPieceSwipeTrail.push_back(TouchSwipeTrailPoint{fx, fy});
          } else {
            setPieceSwipeTrail.back() = TouchSwipeTrailPoint{fx, fy};
          }
        }
        if (setPieceSwipeTrail.size() >= 2) {
          const auto& p0 = setPieceSwipeTrail.front();
          const auto& pN = setPieceSwipeTrail.back();
          const float cdx = pN.x - p0.x;
          const float cdy = p0.y - pN.y;  // screen-up positive
          const float chordLen = std::sqrt(cdx * cdx + cdy * cdy);
          if (chordLen >= 0.055f) {
            // Compute lateral bend from midpoint to start->end chord
            float maxSignedPerp = 0.0f;
            const float ux = cdx / chordLen;
            const float uy = cdy / chordLen;
            for (const auto& pt : setPieceSwipeTrail) {
              const float relX = pt.x - p0.x;
              const float relY = p0.y - pt.y;
              const float cross = relX * uy - relY * ux;
              if (std::fabs(cross) > std::fabs(maxSignedPerp)) {
                maxSignedPerp = cross;
              }
            }
            pendingSetPieceKick.pending = true;
            pendingSetPieceKick.aimDx = ux;
            pendingSetPieceKick.aimDy = uy;
            pendingSetPieceKick.power = std::clamp((chordLen - 0.04f) / 0.36f, 0.28f, 1.0f);
            pendingSetPieceKick.curve = std::clamp((maxSignedPerp / chordLen) * 3.2f, -1.0f, 1.0f);
            pendingSetPieceKick.context = touchContext;
          }
        }
      }
      setPieceSwipeFinger = 0;
      setPieceSwipeTrail.clear();
    }
    if (fid == touchStickFinger && touchStickFinger != 0) {
      touchStickFinger = 0;
      touchStickAnchorX = L.stickCx;
      touchStickAnchorY = L.stickCy;
      touchStickX = 0.0f;
      touchStickY = 0.0f;
    }
    for (int i = 0; i < 5; ++i) {
      if (touchBtnFingers[i] == fid) {
        touchBtnFingers[i] = 0;
        touchBtnStates[i] = false;
        touchBtnLockedUntilRelease[i] = false;
        touchBtnSwipe[i] = TouchSwipeDir::None;
      }
    }
  }
}

Vector3 UserEventManager::GetTouchDirection() const {
  if (!touchGameplayActive.load()) {
    return Vector3(0, 0, 0);
  }
  std::lock_guard<std::mutex> lock(touchMutex);
  return Vector3(touchStickX, touchStickY, 0.0f);
}

bool UserEventManager::GetTouchButton(int buttonFunction) const {
  if (!touchGameplayActive.load()) {
    return false;
  }
  const uint64_t nowMs = SDL_GetTicks();
  std::lock_guard<std::mutex> lock(touchMutex);
  if (buttonFunction >= 0 && buttonFunction < 18 && touchPulseUntil_ms[buttonFunction] > nowMs) {
    return true;
  }
  auto slotDown = [&](int slot) -> bool {
    return !touchBtnLockedUntilRelease[slot] &&
           (touchBtnStates[slot] || touchBtnMinHoldUntil_ms[slot] > nowMs);
  };
  const bool defense = (touchContext == TouchGameplayContext::Defense);

  if (defense) {
    switch (buttonFunction) {
      case 12:  // e_ButtonFunction_Switch (DEGIS)
        return slotDown(0);
      case 10:  // e_ButtonFunction_Pressure (BASIN - hold)
        return slotDown(1) && touchBtnSwipe[1] != TouchSwipeDir::Up;
      case 11:  // e_ButtonFunction_TeamPressure (Slot 4 tap or BASIN swipe UP)
        return slotDown(4) || (slotDown(1) && touchBtnSwipe[1] == TouchSwipeDir::Up);
      case 9:   // e_ButtonFunction_Sliding (KAYARAK MUDAHALE)
        return slotDown(2);
      case 14:  // e_ButtonFunction_Sprint (KOSU) — holding BASIN also sprints into the press
        return slotDown(3) || (slotDown(1) && touchBtnSwipe[1] != TouchSwipeDir::Up);
      default:
        return false;
    }
  }

  // Attack / KickOff / ThrowIn / GoalKick / SetPiece fallback
  switch (buttonFunction) {
    case 6:   // e_ButtonFunction_ShortPass (PAS)
      return slotDown(0) && touchBtnSwipe[0] != TouchSwipeDir::Up;
    case 5:   // e_ButtonFunction_HighPass (ORTA / Cross on tap, or PAS swipe UP)
      return (slotDown(1) && touchBtnSwipe[1] != TouchSwipeDir::Up) ||
             (slotDown(0) && touchBtnSwipe[0] == TouchSwipeDir::Up);
    case 4:   // e_ButtonFunction_LongPass (ARA PAS on Slot 4 tap, or ORTA swipe UP)
      return slotDown(4) || (slotDown(1) && touchBtnSwipe[1] == TouchSwipeDir::Up);
    case 7:   // e_ButtonFunction_Shot (SUT)
      return slotDown(2);
    case 12:  // e_ButtonFunction_Switch (Chip Shot modifier when SUT swiped UP)
      return slotDown(2) && touchShotModifier == TouchShotModifier::Chip;
    case 15:  // e_ButtonFunction_Dribble (Finesse Shot modifier when SUT swiped DOWN)
      return slotDown(2) && touchShotModifier == TouchShotModifier::Finesse;
    case 14:  // e_ButtonFunction_Sprint (KOSU & TEKNIK BECERILER)
      return slotDown(3);
    default:
      return false;
  }
}

TouchShotModifier UserEventManager::PeekTouchShotModifier() const {
  std::lock_guard<std::mutex> lock(touchMutex);
  return touchShotModifier;
}

TouchShotModifier UserEventManager::ConsumeTouchShotModifier() {
  std::lock_guard<std::mutex> lock(touchMutex);
  const TouchShotModifier m = touchShotModifier;
  touchShotModifier = TouchShotModifier::None;
  return m;
}

bool UserEventManager::PeekTouchLobThrough() const {
  std::lock_guard<std::mutex> lock(touchMutex);
  return touchLobThroughActive;
}

bool UserEventManager::ConsumeTouchLobThrough() {
  std::lock_guard<std::mutex> lock(touchMutex);
  const bool v = touchLobThroughActive;
  touchLobThroughActive = false;
  return v;
}

bool UserEventManager::ConsumeTouchSkillMove() {
  std::lock_guard<std::mutex> lock(touchMutex);
  const bool v = touchSkillMovePending;
  touchSkillMovePending = false;
  return v;
}

bool UserEventManager::ConsumeTouchSetPieceKick(TouchSetPieceKick& outKick) {
  std::lock_guard<std::mutex> lock(touchMutex);
  if (!pendingSetPieceKick.pending) {
    return false;
  }
  outKick = pendingSetPieceKick;
  pendingSetPieceKick.pending = false;
  return true;
}

bool UserEventManager::ConsumeTouchPauseRequested() {
  return touchPausePending.exchange(false);
}

bool UserEventManager::ConsumeTouchAcademyGkRequested() {
  return touchAcademyGkPending.exchange(false);
}

TouchVisualSnapshot UserEventManager::GetTouchVisualSnapshot() const {
  const TouchControlLayout L = GetTouchControlLayout();
  std::lock_guard<std::mutex> lock(touchMutex);
  TouchVisualSnapshot snap;
  snap.context = touchContext;
  snap.stickActive = (touchStickFinger != 0);
  snap.stickAnchorX = snap.stickActive ? touchStickAnchorX : L.stickCx;
  snap.stickAnchorY = snap.stickActive ? touchStickAnchorY : L.stickCy;
  snap.stickX = touchStickX;
  snap.stickY = touchStickY;
  for (int i = 0; i < 5; ++i) {
    snap.btnActive[i] = touchBtnStates[i];
    snap.btnLocked[i] = touchBtnLockedUntilRelease[i];
    snap.btnSwipe[i] = touchBtnSwipe[i];
  }
  snap.swipeTrailActive = (setPieceSwipeFinger != 0 && !setPieceSwipeTrail.empty());
  snap.swipeTrail = setPieceSwipeTrail;
  return snap;
}

}  // namespace blunted

#ifdef __EMSCRIPTEN__
extern "C" {
EMSCRIPTEN_KEEPALIVE void gf_inject_ime_text(const char* utf8) {
  if (!utf8 || utf8[0] == '\0')
    return;
  SDL_Event ev{};
  ev.type = SDL_EVENT_TEXT_INPUT;
  ev.text.text = utf8;
  blunted::UserEventManager::GetInstance().InputSDLEvent(ev);
}

EMSCRIPTEN_KEEPALIVE void gf_inject_ime_key(int sdlKey) {
  blunted::UserEventManager::GetInstance().InjectVirtualKeyTap(
      static_cast<SDL_Keycode>(sdlKey));
}

EMSCRIPTEN_KEEPALIVE void gf_notify_ime_state(int active) {
  blunted::UserEventManager::GetInstance().SyncPlatformTextInputActive(active != 0);
}
}
#endif
