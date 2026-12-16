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

#include "guitask.hpp"

#include <algorithm>
#include <cmath>

#include "managers/environmentmanager.hpp"
#include "managers/usereventmanager.hpp"
#include "widgets/button.hpp"
#include "widgets/capturekey.hpp"
#include "widgets/editline.hpp"
#include "widgets/slider.hpp"

namespace blunted {

namespace {

void FindInteractiveWidgetAt(Gui2View* view, float px, float py, Gui2View*& bestView, int& bestZ,
                             int zBoost = 0) {
  if (!view || !view->IsVisible()) {
    return;
  }

  const int myBoost = view->IsOverlay() ? (zBoost + 10000) : zBoost;

  const auto* btn = dynamic_cast<const Gui2Button*>(view);
  const auto* slider = dynamic_cast<const Gui2Slider*>(view);
  const auto* edit = dynamic_cast<const Gui2EditLine*>(view);
  if ((btn && btn->IsActive()) || slider || edit) {
    float vx = 0.0f;
    float vy = 0.0f;
    float vw = 0.0f;
    float vh = 0.0f;
    view->GetDerivedPosition(vx, vy);
    view->GetSize(vw, vh);
    constexpr float kPad = 0.45f;
    if (px >= vx - kPad && px <= vx + vw + kPad && py >= vy - kPad && py <= vy + vh + kPad) {
      const int z = view->GetZPriority() + myBoost;
      if (!bestView || z >= bestZ) {
        bestView = view;
        bestZ = z;
      }
    }
  }

  for (Gui2View* child : view->GetChildren()) {
    FindInteractiveWidgetAt(child, px, py, bestView, bestZ, myBoost);
  }
}

}  // namespace

Gui2Task::Gui2Task(std::shared_ptr<Scene2D> scene2D, float aspectRatio, float margin)
    : scene2D(scene2D) {
  windowManager = new Gui2WindowManager(scene2D, aspectRatio, margin);
  for (int j = 0; j < _JOYSTICK_MAX; j++) {
    for (int i = 0; i < _JOYSTICK_MAXBUTTONS; i++) {
      prevButtonState[j][i] = false;
    }
  }
  for (int j = 0; j < _JOYSTICK_MAX; j++) {
    for (int i = 0; i < _JOYSTICK_MAXAXES; i++) {
      prevAxisState[j][i] = false;
    }
  }

  // Raw SDL buttons 0/1 are A/B (Cross/Circle) on common pads. Until a gamepad
  // supplies its own mapping, confirm and back must not share a button.
  joyButtonActivate = 0;
  joyButtonEscape = 1;
  activeJoystick = 0;

  keyboard = true;
}

Gui2Task::~Gui2Task() {
  windowManager->Exit();
  delete windowManager;
}

void Gui2Task::GetPhase() {}

void Gui2Task::ProcessPhase() {
  windowManager->GetRoot()->SetRecursiveZPriority(
      0);  // todo: this can probably be optimized (like, doing it every frame seems redundant?)
  // windowManager->GetRoot()->PrintTree(0);
  uint64_t tapSeqBeforeFrame = 0;
  float dummyTapX = 0.0f, dummyTapY = 0.0f;
  UserEventManager::GetInstance().PeekMenuTouchTap(dummyTapX, dummyTapY, &tapSeqBeforeFrame);
  uint64_t mouseSeqBeforeFrame = 0;
  float dummyMouseX = 0.0f, dummyMouseY = 0.0f;
  UserEventManager::GetInstance().PeekMenuMouseClick(dummyMouseX, dummyMouseY,
                                                     &mouseSeqBeforeFrame);
  ProcessEvents();
  windowManager->Process();
  if (tapSeqBeforeFrame != 0) {
    UserEventManager::GetInstance().ClearPendingMenuTouchTap(tapSeqBeforeFrame);
  }
  if (mouseSeqBeforeFrame != 0) {
    UserEventManager::GetInstance().ClearPendingMenuMouseClick(mouseSeqBeforeFrame);
  }
}

void Gui2Task::PutPhase() {}

void Gui2Task::ProcessEvents() {
  // todo: stop making objects every process(); this is terribly inefficient. find out if they are
  // needed in the first place.

  if (!windowManager->GetFocus()) {
    windowManager->SetFocus(windowManager->GetRoot());
    if (!windowManager->GetFocus())
      return;
  }
  Gui2View* currentFocus = windowManager->GetFocus();

  // some buttons need to be sent through a windowing event (escape, enter, directional controls)
  // if a view accepts a keyboard/joystick event, don't send windowing event => *disabled, now uses
  // focus check
  bool needsWindowingEvent = false;
  WindowingEvent* wEvent = new WindowingEvent();

  // keyboard events

  KeyboardEvent* event = new KeyboardEvent();
  bool needsKeyboardEvent = false;

  auto currentKeyState = UserEventManager::GetInstance().GetKeyboardState();
  const std::string queuedText = UserEventManager::GetInstance().ConsumeTextInput();
  const std::vector<SDL_Keycode> queuedKeyDowns =
      UserEventManager::GetInstance().ConsumePendingKeyDowns();
  const unsigned long now_ms = EnvironmentManager::GetInstance().GetTime_ms();

  if (!queuedText.empty()) {
    event->SetTextInput(queuedText);
    needsKeyboardEvent = true;
  }

  std::set<SDL_Keycode> firedOnce;
  std::set<SDL_Keycode> firedRepeated;

  for (auto keyState : currentKeyState) {
    auto pressedKey = keyState.first;

    // continuous
    event->SetKeyContinuous(pressedKey);
    // printf("key %i pressed\n", pressedKey);

    needsKeyboardEvent = true;

    // only when pressed first time
    if (prevKeyState.count(pressedKey) == 0) {
      event->SetKeyOnce(pressedKey);
      firedOnce.insert(pressedKey);

      if (keyboard) {
        if (pressedKey == SDLK_RETURN) {
          wEvent->SetActivate();
          needsWindowingEvent = true;
        } else if (pressedKey == SDLK_ESCAPE) {
          wEvent->SetEscape();
          needsWindowingEvent = true;
        } else if (pressedKey == SDLK_TAB) {
          const SDL_Keymod mods = SDL_GetModState();
          if (mods & SDL_KMOD_SHIFT) {
            wEvent->SetTabPrev();
          } else {
            wEvent->SetTabNext();
          }
          needsWindowingEvent = true;
        }
      }
    }

    // when pressed first time, then at a steady rate while held
    if (keyRepeat[pressedKey].Update(true, now_ms)) {
      event->SetKeyRepeated(pressedKey);
      firedRepeated.insert(pressedKey);

      if (keyboard) {
        if (pressedKey == SDLK_UP) {
          wEvent->SetDirection(Vector3(0, -1, 0));
          needsWindowingEvent = true;
        } else if (pressedKey == SDLK_RIGHT) {
          wEvent->SetDirection(Vector3(1, 0, 0));
          needsWindowingEvent = true;
        } else if (pressedKey == SDLK_DOWN) {
          wEvent->SetDirection(Vector3(0, 1, 0));
          needsWindowingEvent = true;
        } else if (pressedKey == SDLK_LEFT) {
          wEvent->SetDirection(Vector3(-1, 0, 0));
          needsWindowingEvent = true;
        }
      }
    }
  }

  // Ensure fast key taps that released before this frame's poll are never lost
  for (SDL_Keycode qk : queuedKeyDowns) {
    if (firedOnce.count(qk) == 0) {
      event->SetKeyOnce(qk);
      firedOnce.insert(qk);
      needsKeyboardEvent = true;
      if (keyboard) {
        if (qk == SDLK_RETURN) {
          wEvent->SetActivate();
          needsWindowingEvent = true;
        } else if (qk == SDLK_ESCAPE) {
          wEvent->SetEscape();
          needsWindowingEvent = true;
        } else if (qk == SDLK_TAB) {
          const SDL_Keymod mods = SDL_GetModState();
          if (mods & SDL_KMOD_SHIFT) {
            wEvent->SetTabPrev();
          } else {
            wEvent->SetTabNext();
          }
          needsWindowingEvent = true;
        }
      }
    }
    if (firedRepeated.count(qk) == 0) {
      event->SetKeyRepeated(qk);
      firedRepeated.insert(qk);
      needsKeyboardEvent = true;
      if (keyboard) {
        if (qk == SDLK_UP) {
          wEvent->SetDirection(Vector3(0, -1, 0));
          needsWindowingEvent = true;
        } else if (qk == SDLK_RIGHT) {
          wEvent->SetDirection(Vector3(1, 0, 0));
          needsWindowingEvent = true;
        } else if (qk == SDLK_DOWN) {
          wEvent->SetDirection(Vector3(0, 1, 0));
          needsWindowingEvent = true;
        } else if (qk == SDLK_LEFT) {
          wEvent->SetDirection(Vector3(-1, 0, 0));
          needsWindowingEvent = true;
        }
      }
    }
  }

  prevKeyState = currentKeyState;
  for (auto it = keyRepeat.begin(); it != keyRepeat.end();) {
    if (currentKeyState.count(it->first) == 0)
      it = keyRepeat.erase(it);
    else
      ++it;
  }

  if (needsKeyboardEvent) {
    if (windowManager->GetFocus() == currentFocus)
      windowManager->GetFocus()->ProcessEvent(event);
  }
  delete event;

  // Direct touch tap routing for standard Gui2 widgets (Buttons, Sliders, EditLines, IntroPage)
  bool handledPointerThisFrame = false;
  float tapNormX = 0.0f;
  float tapNormY = 0.0f;
  if (UserEventManager::GetInstance().PeekMenuTouchTap(tapNormX, tapNormY)) {
    handledPointerThisFrame = true;
    int x0 = 0, y0 = 0, w0 = 1, h0 = 1;
    windowManager->GetCoordinates(0.0f, 0.0f, 100.0f, 100.0f, x0, y0, w0, h0);
    const int logicalW = 2 * x0 + w0;
    const int logicalH = 2 * y0 + h0;
    if (w0 > 0 && h0 > 0 && logicalW > 0 && logicalH > 0) {
      const float px =
          (tapNormX * static_cast<float>(logicalW) - static_cast<float>(x0)) * 100.0f /
          static_cast<float>(w0);
      const float py =
          (tapNormY * static_cast<float>(logicalH) - static_cast<float>(y0)) * 100.0f /
          static_cast<float>(h0);

      Gui2View* hitView = nullptr;
      int hitZ = -1000000;
      FindInteractiveWidgetAt(windowManager->GetRoot(), px, py, hitView, hitZ);
      if (hitView != nullptr) {
        UserEventManager::GetInstance().ConsumeMenuTouchTap(tapNormX, tapNormY);
        if (auto* btn = dynamic_cast<Gui2Button*>(hitView)) {
          UserEventManager::GetInstance().RequestTextInput(false);
          windowManager->SetFocus(btn);
          currentFocus = btn;
          wEvent->SetActivate();
          needsWindowingEvent = true;
        } else if (auto* slider = dynamic_cast<Gui2Slider*>(hitView)) {
          UserEventManager::GetInstance().RequestTextInput(false);
          windowManager->SetFocus(slider);
          currentFocus = slider;
          float sx = 0.0f, sy = 0.0f, sw = 0.0f, sh = 0.0f;
          slider->GetDerivedPosition(sx, sy);
          slider->GetSize(sw, sh);
          const float norm = std::clamp((px - sx) / std::max(0.01f, sw), 0.0f, 1.0f);
          slider->SetValueFromPointer(norm);
        } else if (auto* edit = dynamic_cast<Gui2EditLine*>(hitView)) {
          windowManager->SetFocus(edit);
          currentFocus = edit;
          UserEventManager::GetInstance().RequestTextInput(true);
        }
      } else if (currentFocus && currentFocus->IsTapToActivate()) {
        UserEventManager::GetInstance().ConsumeMenuTouchTap(tapNormX, tapNormY);
        wEvent->SetActivate();
        needsWindowingEvent = true;
      }
    }
  }

  // Global desktop mouse hover + click routing for all Gui2Button/Gui2Slider/Gui2EditLine widgets.
#if defined(__ANDROID__) || (defined(__APPLE__) && TARGET_OS_IOS)
  const bool suppressDesktopMouse = UserEventManager::GetInstance().HasSeenTouchInput();
#else
  const bool suppressDesktopMouse = false;
#endif
  if (!handledPointerThisFrame && !suppressDesktopMouse) {
    Gui2View* curFocusView = windowManager->GetFocus();
    const bool captureModalActive = dynamic_cast<Gui2CaptureKey*>(curFocusView) != nullptr ||
                                    dynamic_cast<Gui2CaptureJoy*>(curFocusView) != nullptr;
    float clickNormX = 0.0f;
    float clickNormY = 0.0f;
    const bool hasQueuedClick =
        UserEventManager::GetInstance().PeekMenuMouseClick(clickNormX, clickNormY);
    float normX = clickNormX;
    float normY = clickNormY;
    bool leftDown = hasQueuedClick;
    bool hasPos = hasQueuedClick;
    if (!hasQueuedClick) {
      if (UserEventManager::GetInstance().GetMouseWindowPosNormalized(normX, normY, leftDown)) {
        hasPos = true;
      } else {
        float mxPx = 0.0f, myPx = 0.0f;
        const SDL_MouseButtonFlags btns = SDL_GetMouseState(&mxPx, &myPx);
        leftDown = (btns & SDL_BUTTON_MASK(SDL_BUTTON_LEFT)) != 0;
        SDL_Window* win = SDL_GetMouseFocus();
        if (!win)
          win = SDL_GetKeyboardFocus();
        if (!win) {
          int winCount = 0;
          SDL_Window** wins = SDL_GetWindows(&winCount);
          if (wins && winCount > 0)
            win = wins[0];
          if (wins)
            SDL_free(wins);
        }
        if (win) {
          int winW = 0, winH = 0;
          SDL_GetWindowSize(win, &winW, &winH);
          if (winW > 0 && winH > 0) {
            normX = std::clamp(mxPx / static_cast<float>(winW), 0.0f, 1.0f);
            normY = std::clamp(myPx / static_cast<float>(winH), 0.0f, 1.0f);
            hasPos = true;
          }
        }
      }
    }

    const bool leftClicked = hasQueuedClick || (leftDown && !prevMouseLeftDown);
    if (hasPos && !captureModalActive) {
      int x0 = 0, y0 = 0, w0 = 1, h0 = 1;
      windowManager->GetCoordinates(0.0f, 0.0f, 100.0f, 100.0f, x0, y0, w0, h0);
      const int logicalW = 2 * x0 + w0;
      const int logicalH = 2 * y0 + h0;
      if (w0 > 0 && h0 > 0 && logicalW > 0 && logicalH > 0) {
        const float px =
            (normX * static_cast<float>(logicalW) - static_cast<float>(x0)) * 100.0f /
            static_cast<float>(w0);
        const float py =
            (normY * static_cast<float>(logicalH) - static_cast<float>(y0)) * 100.0f /
            static_cast<float>(h0);
        const bool mouseMoved = (prevMouseX >= 0.0f) &&
                                (std::fabs(px - prevMouseX) > 0.15f ||
                                 std::fabs(py - prevMouseY) > 0.15f);
        prevMouseX = px;
        prevMouseY = py;

        Gui2View* hitView = nullptr;
        int hitZ = -1000000;
        FindInteractiveWidgetAt(windowManager->GetRoot(), px, py, hitView, hitZ);
        if (hitView != nullptr) {
          if ((mouseMoved || leftClicked) && !hitView->IsFocussed()) {
            windowManager->SetFocus(hitView);
            currentFocus = hitView;
          }
          if (leftClicked) {
            if (hasQueuedClick) {
              UserEventManager::GetInstance().ConsumeMenuMouseClick(clickNormX, clickNormY);
            }
            if (auto* btn = dynamic_cast<Gui2Button*>(hitView)) {
              UserEventManager::GetInstance().RequestTextInput(false);
              windowManager->SetFocus(btn);
              currentFocus = btn;
              wEvent->SetActivate();
              needsWindowingEvent = true;
            } else if (auto* slider = dynamic_cast<Gui2Slider*>(hitView)) {
              UserEventManager::GetInstance().RequestTextInput(false);
              windowManager->SetFocus(slider);
              currentFocus = slider;
              float sx = 0.0f, sy = 0.0f, sw = 0.0f, sh = 0.0f;
              slider->GetDerivedPosition(sx, sy);
              slider->GetSize(sw, sh);
              const float norm = std::clamp((px - sx) / std::max(0.01f, sw), 0.0f, 1.0f);
              slider->SetValueFromPointer(norm);
            } else if (auto* edit = dynamic_cast<Gui2EditLine*>(hitView)) {
              windowManager->SetFocus(edit);
              currentFocus = edit;
              UserEventManager::GetInstance().RequestTextInput(true);
            }
          } else if (leftDown && prevMouseLeftDown) {
            if (auto* slider = dynamic_cast<Gui2Slider*>(hitView)) {
              float sx = 0.0f, sy = 0.0f, sw = 0.0f, sh = 0.0f;
              slider->GetDerivedPosition(sx, sy);
              slider->GetSize(sw, sh);
              const float norm = std::clamp((px - sx) / std::max(0.01f, sw), 0.0f, 1.0f);
              slider->SetValueFromPointer(norm);
            }
          }
        }
      }
    }
    prevMouseLeftDown = leftDown;
  }

  // joystick events

  for (int j = 0; j < UserEventManager::GetInstance().GetJoystickCount(); j++) {
    float axes[_JOYSTICK_MAXAXES];
    bool stick = false;
    for (int i = 0; i < _JOYSTICK_MAXAXES; i++) {
      axes[i] = UserEventManager::GetInstance().GetJoystickAxis(j, i);
      if (fabs(axes[i]) > 0.2) {
        stick = true;
        prevAxisState[j][i] = true;
      } else {
        axes[i] = 0.0;
        if (prevAxisState[j][i] == true)
          stick = true;  // report axis back-to-middle
        prevAxisState[j][i] = false;
      }
    }

    bool buttonChanged = false;
    for (int i = 0; i < _JOYSTICK_MAXBUTTONS; i++) {
      if (UserEventManager::GetInstance().GetJoyButtonState(j, i) != prevButtonState[j][i]) {
        buttonChanged = true;
        break;
      }
    }

    // Direction from the analog stick and the D-pad hat buttons (16: Up,
    // 17: Right, 18: Down, 19: Left), repeated at the same rate as held keys.
    // Evaluated every tick so a held D-pad repeats too (it raises no new events).
    Vector3 stick1Direction = Vector3(axes[0], axes[1], 0);
    if (UserEventManager::GetInstance().GetJoyButtonState(j, 16))
      stick1Direction += Vector3(0, -1, 0);
    if (UserEventManager::GetInstance().GetJoyButtonState(j, 18))
      stick1Direction += Vector3(0, 1, 0);
    if (UserEventManager::GetInstance().GetJoyButtonState(j, 19))
      stick1Direction += Vector3(-1, 0, 0);
    if (UserEventManager::GetInstance().GetJoyButtonState(j, 17))
      stick1Direction += Vector3(1, 0, 0);
    if (stickRepeat[j].Update(stick1Direction.GetLength() != 0, now_ms)) {
      SetActiveJoystickID(j);
      wEvent->SetDirection(stick1Direction);
      needsWindowingEvent = true;
    }

    if (stick || buttonChanged) {
      JoystickEvent* event = new JoystickEvent();

      for (int i = 0; i < _JOYSTICK_MAXAXES; i++) {
        event->SetAxis(j, i, axes[i]);
      }

      for (int i = 0; i < _JOYSTICK_MAXBUTTONS; i++) {
        bool pressed = UserEventManager::GetInstance().GetJoyButtonState(j, i);
        if (pressed && !prevButtonState[j][i]) {
          event->SetButton(j, i);
          SetActiveJoystickID(j);
          if (i == joyButtonActivate) {
            wEvent->SetActivate();
            needsWindowingEvent = true;
          }
          if (i == joyButtonEscape) {
            wEvent->SetEscape();
            needsWindowingEvent = true;
          }
          // R1 (RB = button 5) & L1 (LB = button 4): universal PES menu/button cycling
          if (i == 5) {
            wEvent->SetTabNext();
            needsWindowingEvent = true;
          } else if (i == 4) {
            wEvent->SetTabPrev();
            needsWindowingEvent = true;
          }
        }
        prevButtonState[j][i] = pressed;
      }

      if (windowManager->GetFocus() == currentFocus)
        windowManager->GetFocus()->ProcessEvent(event);
      delete event;
    }
  }

  if (needsWindowingEvent)
    if (windowManager->GetFocus() == currentFocus)
      windowManager->GetFocus()->ProcessEvent(wEvent);

  delete wEvent;
}

void Gui2Task::SetEventJoyButtons(int activate, int escape) {
  // Menus compare raw buttons, so axis mappings (negative) and a shared
  // confirm/back button would make one of them unusable; keep the old pair.
  if (activate < 0 || escape < 0 || activate == escape)
    return;
  this->joyButtonActivate = activate;
  this->joyButtonEscape = escape;
}

}  // namespace blunted
