#include "menutask.hpp"

#include <algorithm>

#include "../main.hpp"
#include "../onthepitch/match.hpp"
#include "career/career_database.hpp"
#include "career/career_navigation.hpp"
#include "data/careerdata.hpp"
#include "framework/scheduler.hpp"
#include "gametask.hpp"
#include "graphics_options.hpp"
#include "hid/controllersetup.hpp"
#include "ingame/gameover.hpp"
#include "ingame/ingame.hpp"
#include "ingame/phasemenu.hpp"
#include "ingame/replaymenu.hpp"
#include "main.hpp"
#include "mainmenu.hpp"
#include "managers/resourcemanagerpool.hpp"
#include "pagefactory.hpp"
#include "visualoptions.hpp"
#ifdef GF_USE_RMLUI
#include "systems/graphics/ui/rml_ui_manager.hpp"
#endif

using namespace blunted;

void SetActiveController(int side, bool keyboard) {
  bool keyboardActive = true;
  const std::vector<SideSelection> sides = GetMenuTask()->GetControllerSetup();
  const std::vector<IHIDevice*>& controllers = GetControllers();
  int menuControllerID = -1;
  for (unsigned int i = 0; i < sides.size(); i++) {
    if (sides.at(i).side == side) {
      int controllerID = sides.at(i).controllerID;
      if (controllerID >= 0 && controllerID < static_cast<int>(controllers.size()) &&
          controllers.at(controllerID)->GetDeviceType() == e_HIDeviceType_Gamepad) {
        menuControllerID = static_cast<HIDGamepad*>(controllers.at(controllerID))->GetGamepadID();
        keyboardActive = false;
      }
      break;
    }
    if (i == sides.size() - 1)
      menuControllerID = 0;  // AI opponent, so allow choosing their team with controller
  }

  GetMenuTask()->SetActiveJoystickID(menuControllerID);
  (void)keyboard;
  (void)keyboardActive;
  // Always keep keyboard navigation active so arrow keys and Enter work in
  // Team Select and Match Options even when a gamepad is plugged in.
  GetMenuTask()->EnableKeyboard();
}

MenuTask::MenuTask(float aspectRatio, float margin, TTF_Font* defaultFont,
                   TTF_Font* defaultOutlineFont)
    : Gui2Task(GetScene2D(), aspectRatio, margin), menuBackground(nullptr) {
  Gui2Style* style = windowManager->GetStyle();

  windowManager->onSoundClick = [this]() {
    if (GetGameTask() && GetGameTask()->GetMenuScene()) {
      GetGameTask()->GetMenuScene()->PlayClickSound();
    }
  };
  windowManager->onSoundHover = [this]() {
    if (GetGameTask() && GetGameTask()->GetMenuScene()) {
      GetGameTask()->GetMenuScene()->PlayHoverSound();
    }
  };

  style->SetFont(e_TextType_Default, defaultFont);
  style->SetFont(e_TextType_DefaultOutline, defaultOutlineFont);
  style->SetFont(e_TextType_Caption, defaultFont);
  style->SetFont(e_TextType_Title, defaultFont);
  style->SetFont(e_TextType_ToolTip, defaultFont);

  // PES 2013 Theme: Obsidian Navy, Steel Blue, Electric Cyan, Broadcast Gold
  style->SetColor(e_DecorationType_Dark1, Vector3(10, 18, 34));      // Deep metallic navy
  style->SetColor(e_DecorationType_Dark2, Vector3(36, 62, 102));     // Steel blue border/inactive
  style->SetColor(e_DecorationType_Bright1, Vector3(248, 252, 255)); // Crisp white text
  style->SetColor(e_DecorationType_Bright2, Vector3(0, 198, 255));   // PES 2013 electric cyan
  style->SetColor(e_DecorationType_Toggled, Vector3(255, 196, 0));   // PES broadcast gold

  windowManager->SetTimeStep_ms(10);

  Gui2Root* root = windowManager->GetRoot();
  root->Show();

  menuBackground = new Gui2Image(windowManager, "image_menu_background", 0, 0, 100, 100);
  menuBackground->LoadImage("media/menu/backgrounds/stadium01.png");
  root->AddView(menuBackground);
  menuBackground->Show();

  InitMenuTouchBar();

  PageFactory* pageFactory = new PageFactory();
  windowManager->SetPageFactory(pageFactory);

  if (!QuickStart()) {
    queuedFixture->team1KitNum = 1;
    queuedFixture->team2KitNum = 2;

    menuAction = e_MenuAction_Menu;

  } else {
    int size = GetControllers().size();
    for (int i = 0; i < size; i++) {
      SideSelection side;
      side.controllerID = i;
      if ((size > 1 && i == 1) || (size == 1 && i == 0)) {
        side.side = -1;
      } else {
        side.side = 0;
      }
      queuedFixture->sides.push_back(side);
    }

    // 1 == ajax
    // 2 == arsenal
    // 3 == barcelona
    // 4 == bayern
    // 5 == borussia
    // 6 == man utd
    // 7 == psv
    // 8 == real madrid
    queuedFixture->teamID1 = "3";
    queuedFixture->teamID2 = "8";
    queuedFixture->team1KitNum = 2;
    queuedFixture->team2KitNum = 2;

    menuAction = e_MenuAction_Menu;
  }
}

MenuTask::~MenuTask() {
  if (Verbose())
    printf("exiting menutask.. ");

  delete windowManager->GetPageFactory();

  if (Verbose())
    printf("done\n");
}

void MenuTask::HandleRemovedControllers() {
  const std::vector<int> removed = TakeRemovedControllerIndices();
  if (removed.empty())
    return;
  std::vector<SideSelection> sides = GetControllerSetup();
  for (int index : removed) {
    const int side = controllersetup::RemoveControllerFromSetup(sides, index);
    if (side != 0 && GetGameTask()->GetMatch())
      disconnectedSide = side;
  }
  SetControllerSetup(sides);
  controllerSetupChanged = true;
}

void MenuTask::ProcessPhase() {
  if (quitAt_ms != 0 && EnvironmentManager::GetInstance().GetTime_ms() >= quitAt_ms) {
    quitAt_ms = 0;
    QuitGame();
  }

  if (GetScheduler() && GetConfiguration()) {
    auto gameTask = GetGameTask();
    const bool isLivePlaying = gameTask ? gameTask->IsMatchLivePlaying() : false;
    const unsigned long now_ms = EnvironmentManager::GetInstance().GetTime_ms();
    if (!menuTouchInitSync_ || isLivePlaying != lastLivePlayingState_ ||
        lastPerfSync_ms == 0 || now_ms >= lastPerfSync_ms + 250) {
      lastPerfSync_ms = now_ms;
      const int targetFps = ResolveTargetFps(*GetConfiguration());
      const int desiredFrameMs = TargetFpsToFrameTimeMs(targetFps);
      int schedulerFrameMs = desiredFrameMs;
#if defined(GF_ANDROID_LITE)
      if (targetFps == 60) {
        // Non-blocking EGL swap + 16ms scheduler pacing hits a steady 60 FPS on Android Lite.
        schedulerFrameMs = 16;
      }
#elif defined(__ANDROID__)
      if (targetFps >= 60) {
        schedulerFrameMs = 0;
      }
#endif
      if (schedulerFrameMs != lastGraphicsFrametime_ms) {
        GetScheduler()->SetTaskSequenceTime("graphics", schedulerFrameMs);
        lastGraphicsFrametime_ms = schedulerFrameMs;
      }
#ifdef __EMSCRIPTEN__
      SetEmscriptenDesiredRafInterval(targetFps <= 30 ? 2 : 1);
#endif
#ifdef GF_USE_RMLUI
      RmlUiManager::GetInstance().SetFpsCounterVisible(
          GetConfiguration()->GetBool("hud_fps_counter", true));
#endif
    }
    const bool textInputReq = UserEventManager::GetInstance().IsTextInputRequested();
    if (!menuTouchInitSync_ || isLivePlaying != lastLivePlayingState_ ||
        textInputReq != lastTextInputRequested_ || (now_ms == lastPerfSync_ms && !isLivePlaying)) {
      lastLivePlayingState_ = isLivePlaying;
      lastTextInputRequested_ = textInputReq;
      menuTouchInitSync_ = true;
      UpdateMenuTouchBarVisibility(isLivePlaying);
    }
  }

  HandleRemovedControllers();
#ifdef GF_USE_RMLUI
  for (const auto& act : RmlUiManager::GetInstance().PopMenuTouchBarActions()) {
    if (act.type == RmlUiAction::Type::MenuTouchDir) {
      if (act.intArg1 < 0)
        UserEventManager::GetInstance().InjectVirtualKeyTap(SDLK_LEFT);
      else if (act.intArg1 > 0)
        UserEventManager::GetInstance().InjectVirtualKeyTap(SDLK_RIGHT);
      else if (act.intArg2 < 0)
        UserEventManager::GetInstance().InjectVirtualKeyTap(SDLK_UP);
      else if (act.intArg2 > 0)
        UserEventManager::GetInstance().InjectVirtualKeyTap(SDLK_DOWN);
    } else if (act.type == RmlUiAction::Type::MenuTouchConfirm) {
      UserEventManager::GetInstance().InjectVirtualKeyTap(SDLK_RETURN);
    } else if (act.type == RmlUiAction::Type::MenuTouchBack) {
      UserEventManager::GetInstance().InjectVirtualKeyTap(SDLK_ESCAPE);
    } else if (act.type == RmlUiAction::Type::MenuTouchR1) {
      UserEventManager::GetInstance().InjectVirtualKeyTap(SDLK_TAB);
    }
  }
#endif
  Gui2Task::ProcessPhase();

  if (menuAction == e_MenuAction_Menu) {
    windowManager->GetPagePath()->Clear();
    windowManager->ClearPages();

    GetGameTask()->Action(e_GameTaskMessage_StopMatch);
    if (!GetGameTask()->GetMenuScene()) {
      GetGameTask()->Action(e_GameTaskMessage_StartMenuScene);
    }

    menuBackground->Show();
    Properties properties;
    if (GetConfiguration()->GetBool("league_resume_hub", false)) {
      GetConfiguration()->SetBool("league_resume_hub", false);
      windowManager->GetPageFactory()->CreatePage((int)e_PageID_League_Matchday, properties, 0);
    } else if (GetConfiguration()->GetBool("career_resume_hub", false)) {
      GetConfiguration()->SetBool("career_resume_hub", false);
      CareerSave* save = CareerDatabase::GetInstance().GetActiveSave();
      const int hubPage = CareerHubPageID(save);
      windowManager->GetPageFactory()->CreatePage(hubPage, properties, 0);
    } else if (!QuickStart()) {
      const bool smokeBypassIntro =
          GetConfiguration()->GetBool("menu_smoke_test_quick_match", false) ||
          GetConfiguration()->GetBool("menu_smoke_test_full_match", false) ||
          !GetConfiguration()->Get("menu_smoke_test_page", "").empty();
      if (!smokeBypassIntro && !GetConfiguration()->GetBool("locale_language_chosen", false)) {
        properties.SetBool("firstLaunch", true);
        windowManager->GetPageFactory()->CreatePage((int)e_PageID_Language, properties, 0);
      } else if (!IsReleaseVersion() || smokeBypassIntro) {
        windowManager->GetPageFactory()->CreatePage((int)e_PageID_MainMenu, properties, 0);
      } else {
        windowManager->GetPageFactory()->CreatePage((int)e_PageID_Intro, properties, 0);
      }
    } else {
      windowManager->GetPageFactory()->CreatePage((int)e_PageID_LoadingMatch, properties, 0);
    }

  } else if (menuAction == e_MenuAction_Game) {
    windowManager->ClearPages(windowManager->GetPageFactory()->GetMostRecentlyCreatedPage());
    menuBackground->Hide();
    GetGameTask()->Action(e_GameTaskMessage_StopMenuScene);
    if (GetGameTask()->GetMatch() != nullptr) {
      GetGameTask()->Action(e_GameTaskMessage_StopMatch);
    }
    GetGameTask()->Action(e_GameTaskMessage_StartMatch);
  }

  menuAction = e_MenuAction_None;
}

bool MenuTask::QuickStart() {
  // Keep the normal main-menu flow available in debug builds unless quick-start is explicitly
  // enabled in the config for local iteration.
  return !IsReleaseVersion() && GetConfiguration()->GetBool("quick_start", false) &&
         EnvironmentManager::GetInstance().GetTime_ms() <
             10000;  // after 10 seconds, quickstart disabled
}

void MenuTask::QuitGame() {
  EnvironmentManager::GetInstance().SignalQuit();
}

void MenuTask::QuitGameAfter(unsigned long delay_ms) {
  quitAt_ms = EnvironmentManager::GetInstance().GetTime_ms() + std::max(1UL, delay_ms);
}

void MenuTask::ReleaseAllButtons() {
  // when going back to game, depress all buttons, so we don't go around doing passes we don't want
  for (int joyID = 0; joyID < UserEventManager::GetInstance().GetJoystickCount(); joyID++) {
    for (unsigned int buttonID = 0; buttonID < blunted::_JOYSTICK_MAXBUTTONS; buttonID++) {
      UserEventManager::GetInstance().SetJoyButtonState(joyID, buttonID, false);
    }
  }
  UserEventManager::GetInstance().SetKeyboardState(SDLK_ESCAPE, false);
}

void MenuTask::InitMenuTouchBar() {
#ifdef GF_USE_RMLUI
  for (int i = 0; i < 7; ++i) {
    menuTouchBg[i] = nullptr;
    menuTouchCap[i] = nullptr;
  }
  return;
#endif
  Gui2Root* root = windowManager ? windowManager->GetRoot() : nullptr;
  if (!root)
    return;
  struct BarSpec {
    float x0, x1;
    const char* label;
    unsigned char r, g, b;
  };
  static constexpr BarSpec kSpecs[7] = {
      {1.0f, 6.8f, "<", 24, 46, 86},
      {7.2f, 13.0f, "^", 24, 46, 86},
      {13.4f, 19.2f, "v", 24, 46, 86},
      {19.6f, 25.4f, ">", 24, 46, 86},
      {66.0f, 76.8f, "GERI", 135, 38, 48},
      {77.4f, 85.8f, "R1", 40, 82, 148},
      {86.4f, 99.0f, "ONAY", 22, 128, 72},
  };
  for (int i = 0; i < 7; ++i) {
    const auto& s = kSpecs[i];
    const float w = s.x1 - s.x0;
    const float h = 6.2f;
    const float y = 91.2f;
    menuTouchBg[i] = new Gui2Image(windowManager, "menu_touch_bg_" + std::to_string(i), s.x0, y, w, h);
    if (auto i2d = menuTouchBg[i]->GetImage2D()) {
      const Vector3 sz = i2d->GetSize();
      const int pw = static_cast<int>(sz.coords[0]);
      const int ph = static_cast<int>(sz.coords[1]);
      if (pw >= 4 && ph >= 4) {
        i2d->DrawRectangle(0, 0, pw, ph, Vector3(s.r, s.g, s.b), 165);
        i2d->DrawRectangle(0, 0, pw, 2, Vector3(170, 215, 255), 210);
        i2d->DrawRectangle(0, ph - 2, pw, 2, Vector3(170, 215, 255), 210);
        i2d->DrawRectangle(0, 0, 2, ph, Vector3(170, 215, 255), 210);
        i2d->DrawRectangle(pw - 2, 0, 2, ph, Vector3(170, 215, 255), 210);
        i2d->OnChange();
      }
    }
    root->AddView(menuTouchBg[i]);
    menuTouchBg[i]->SetZPriority(900);
    menuTouchBg[i]->Hide();

    menuTouchCap[i] =
        new Gui2Caption(windowManager, "menu_touch_cap_" + std::to_string(i), s.x0, y + 1.8f, w, 2.6f, s.label);
    menuTouchCap[i]->SetColor(Vector3(245, 250, 255));
    menuTouchCap[i]->SetOutlineColor(Vector3(0, 0, 0));
    root->AddView(menuTouchCap[i]);
    menuTouchCap[i]->SetZPriority(901);
    const float tw = menuTouchCap[i]->GetTextWidthPercent();
    menuTouchCap[i]->SetPosition(s.x0 + (w - tw) * 0.5f, y + 1.8f);
    menuTouchCap[i]->Hide();
  }
}

void MenuTask::UpdateMenuTouchBarVisibility(bool isLivePlaying) {
  bool onRmlMainMenu = false;
#ifdef GF_USE_RMLUI
  onRmlMainMenu = RmlUiManager::GetInstance().IsMainMenuVisible();
#endif
  const bool wantBar =
      !isLivePlaying && !onRmlMainMenu &&
      !UserEventManager::GetInstance().IsTextInputRequested() &&
      GetConfiguration() &&
      UserEventManager::GetInstance().ShouldShowTouchControls(*GetConfiguration());
  UserEventManager::GetInstance().SetTouchMenuBarActive(wantBar);
  if (wantBar == menuTouchVisible) {
    return;
  }
  menuTouchVisible = wantBar;
#ifdef GF_USE_RMLUI
  RmlUiManager::GetInstance().UpdateMenuTouchBarState(wantBar);
  return;
#endif
  for (int i = 0; i < 7; ++i) {
    if (menuTouchBg[i]) {
      menuTouchBg[i]->SetZPriority(900);
      if (wantBar)
        menuTouchBg[i]->Show();
      else
        menuTouchBg[i]->Hide();
    }
    if (menuTouchCap[i]) {
      menuTouchCap[i]->SetZPriority(901);
      if (wantBar)
        menuTouchCap[i]->Show();
      else
        menuTouchCap[i]->Hide();
    }
  }
}
