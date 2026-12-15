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
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
      if (event.button.which == SDL_TOUCH_MOUSEID)
        break;
      mousePressedMutex.lock();
      if (event.button.button >= 0 && event.button.button < 32)
        mousePressed[event.button.button] = true;
      mousePressedMutex.unlock();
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
    touchStickX = 0.0f;
    touchStickY = 0.0f;
    for (int i = 0; i < 6; ++i) {
      touchBtnFingers[i] = 0;
      touchBtnStates[i] = false;
    }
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
  if (prev && !active) {
    std::lock_guard<std::mutex> lock(touchMutex);
    touchStickFinger = 0;
    touchStickX = 0.0f;
    touchStickY = 0.0f;
    for (int i = 0; i < 7; ++i) {
      touchBtnFingers[i] = 0;
      touchBtnStates[i] = false;
    }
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

void UserEventManager::RequestTextInput(bool enable) {
  textInputRequestState.store(enable ? 2 : 1);
}

bool UserEventManager::ConsumeTextInputRequest(bool& outEnable) {
  const int val = textInputRequestState.exchange(0);
  if (val == 0)
    return false;
  outEnable = (val == 2);
  return true;
}

void UserEventManager::InjectVirtualKeyTap(SDL_Keycode key) {
  std::lock_guard<std::mutex> lock(keyPressedMutex);
  lastKeyTime_ms = EnvironmentManager::GetInstance().GetTime_ms();
  pendingKeyDowns.push_back(key);
}

bool UserEventManager::PeekMenuTouchTap(float& outNormX, float& outNormY) const {
  std::lock_guard<std::mutex> lock(touchMutex);
  if (!pendingMenuTap)
    return false;
  outNormX = pendingMenuTapX;
  outNormY = pendingMenuTapY;
  return true;
}

bool UserEventManager::ConsumeMenuTouchTap(float& outNormX, float& outNormY) {
  std::lock_guard<std::mutex> lock(touchMutex);
  if (!pendingMenuTap)
    return false;
  outNormX = pendingMenuTapX;
  outNormY = pendingMenuTapY;
  pendingMenuTap = false;
  return true;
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
  L.stickRx = 0.080f * wScale;
  L.stickRy = 0.142f;
  L.stickKnobW = 0.066f * wScale;
  L.stickKnobH = 0.118f;
  L.stickCx = 0.065f + insetL + L.stickRx;
  L.stickCy = 0.740f - insetB * 0.65f;

  static constexpr float kBaseBtnOffsetX[7] = {0.210f, 0.280f, 0.145f, 0.085f,
                                               0.080f, 0.350f, 0.200f};
  static constexpr float kBaseBtnCy[7] = {0.830f, 0.675f, 0.555f, 0.720f, 0.375f, 0.840f, 0.400f};
  static constexpr float kBaseBtnW[7] = {0.076f, 0.070f, 0.070f, 0.082f, 0.068f, 0.065f, 0.064f};
  static constexpr float kBaseBtnH[7] = {0.135f, 0.124f, 0.124f, 0.146f, 0.120f, 0.115f, 0.113f};
  for (int i = 0; i < 7; ++i) {
    L.btnW[i] = kBaseBtnW[i] * wScale;
    L.btnH[i] = kBaseBtnH[i];
    L.btnCx[i] = 1.0f - insetR - kBaseBtnOffsetX[i] * wScale;
    L.btnCy[i] = kBaseBtnCy[i] - insetB * 0.65f;
  }

  L.pauseW = 0.092f * wScale;
  L.pauseH = 0.064f;
  L.pauseX = 1.0f - insetR - 0.018f - L.pauseW;
  L.pauseY = 0.028f + insetT;

  L.gkW = 0.185f * wScale;
  L.gkH = 0.064f;
  L.gkX = L.pauseX - 0.015f - L.gkW;
  L.gkY = 0.028f + insetT;
  return L;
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
      pendingMenuTap = true;
      pendingMenuTapX = fx;
      pendingMenuTapY = fy;
    }
    return;
  }

  const TouchControlLayout L = GetTouchControlLayout();
  const float stickRx = std::max(0.04f, L.stickRx * 1.44f);
  const float stickRy = std::max(0.05f, L.stickRy * 0.81f);

  const SDL_FingerID fid = event.tfinger.fingerID;

  std::lock_guard<std::mutex> lock(touchMutex);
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
    if (touchStickFinger == 0 && fx < 0.45f && fy > 0.30f) {
      touchStickFinger = fid;
      float dx = (fx - L.stickCx) / stickRx;
      float dy = (L.stickCy - fy) / stickRy;
      const float len = std::sqrt(dx * dx + dy * dy);
      if (len > 1.0f) {
        dx /= len;
        dy /= len;
      }
      touchStickX = (len < 0.12f) ? 0.0f : dx;
      touchStickY = (len < 0.12f) ? 0.0f : dy;
      return;
    }
    int bestBtn = -1;
    float bestDist2 = 1.0e9f;
    for (int i = 0; i < 7; ++i) {
      const float rx = std::max(0.03f, L.btnW[i] * 0.66f);
      const float ry = std::max(0.04f, L.btnH[i] * 0.66f);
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
    }
  } else if (event.type == SDL_EVENT_FINGER_MOTION) {
    if (fid == touchStickFinger && touchStickFinger != 0) {
      float dx = (fx - L.stickCx) / stickRx;
      float dy = (L.stickCy - fy) / stickRy;
      const float len = std::sqrt(dx * dx + dy * dy);
      if (len > 1.0f) {
        dx /= len;
        dy /= len;
      }
      touchStickX = (len < 0.12f) ? 0.0f : dx;
      touchStickY = (len < 0.12f) ? 0.0f : dy;
    }
  } else if (event.type == SDL_EVENT_FINGER_UP) {
    if (fid == touchStickFinger && touchStickFinger != 0) {
      touchStickFinger = 0;
      touchStickX = 0.0f;
      touchStickY = 0.0f;
    }
    for (int i = 0; i < 7; ++i) {
      if (touchBtnFingers[i] == fid) {
        touchBtnFingers[i] = 0;
        touchBtnStates[i] = false;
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
  std::lock_guard<std::mutex> lock(touchMutex);
  switch (buttonFunction) {
    case 6:   // e_ButtonFunction_ShortPass
    case 10:  // e_ButtonFunction_Pressure
      return touchBtnStates[0];
    case 4:  // e_ButtonFunction_LongPass
    case 8:  // e_ButtonFunction_KeeperRush
      return touchBtnStates[1];
    case 5:  // e_ButtonFunction_HighPass
    case 9:  // e_ButtonFunction_Sliding
      return touchBtnStates[2];
    case 7:   // e_ButtonFunction_Shot
    case 11:  // e_ButtonFunction_TeamPressure
      return touchBtnStates[3];
    case 14:  // e_ButtonFunction_Sprint
      return touchBtnStates[4];
    case 12:  // e_ButtonFunction_Switch
      return touchBtnStates[5];
    case 15:  // e_ButtonFunction_Dribble (PLASE / R2)
      return touchBtnStates[6];
    default:
      return false;
  }
}

bool UserEventManager::ConsumeTouchPauseRequested() {
  return touchPausePending.exchange(false);
}

bool UserEventManager::ConsumeTouchAcademyGkRequested() {
  return touchAcademyGkPending.exchange(false);
}

void UserEventManager::GetTouchVisualState(float& outStickX, float& outStickY, bool& outStickActive,
                                           bool outButtons[7]) const {
  std::lock_guard<std::mutex> lock(touchMutex);
  outStickX = touchStickX;
  outStickY = touchStickY;
  outStickActive = (touchStickFinger != 0);
  for (int i = 0; i < 7; ++i) {
    outButtons[i] = touchBtnStates[i];
  }
}

}  // namespace blunted
