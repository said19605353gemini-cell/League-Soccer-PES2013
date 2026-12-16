#include "controllerselect.hpp"

#include "../main.hpp"
#include "hid/gamepad.hpp"
#include "hid/keyboard.hpp"
#include "pes13_ui.hpp"
#include "managers/usereventmanager.hpp"
#include "pagefactory.hpp"
#include "startmatch/teamselect.hpp"
#include "utils/localization.hpp"

using namespace blunted;

namespace {

constexpr float kControllerThumbnailAspectRatio = 300.0f / 200.0f;
constexpr float kControllerThumbnailHeight = 8.2f;

constexpr unsigned long kMenuSmokeAdvanceDelay_ms = 250;

bool MenuSmokeQuickMatchEnabled() {
  return GetConfiguration()->GetBool("menu_smoke_test_quick_match", false);
}

bool MenuSmokeFullMatchEnabled() {
  return GetConfiguration()->GetBool("menu_smoke_test_full_match", false);
}

bool MenuSmokeGamepadMatchEnabled() {
  return GetConfiguration()->GetBool("menu_smoke_test_gamepad_match", false);
}

bool MenuSmokeAutoQuickMatchEnabled() {
  return MenuSmokeQuickMatchEnabled() || MenuSmokeFullMatchEnabled();
}

Gui2Caption* AddControllerSelectNotice(Gui2Page* page, Gui2WindowManager* windowManager,
                                       const std::string& name, float yPercent,
                                       const std::string& caption) {
  Gui2Caption* notice = new Gui2Caption(windowManager, name, 10, yPercent, 80, 3, caption);
  page->AddView(notice);
  notice->SetPosition(50 - notice->GetTextWidthPercent() * 0.5, yPercent);
  notice->Show();
  return notice;
}

Gui2Button* AddControllerSelectBackButton(Gui2Page* page, Gui2WindowManager* windowManager,
                                          const std::string& name, float yPercent = 72.0f) {
  Gui2Button* backButton = new Gui2Button(windowManager, name, 38, yPercent, 24, 3,
                                          Localization::GetInstance().Translate("action_back"));
  backButton->sig_OnClick.connect([page](...) { page->GoBack(); });
  page->AddView(backButton);
  backButton->Show();
  return backButton;
}

}  // namespace

ControllerSelectPage::ControllerSelectPage(Gui2WindowManager* windowManager,
                                           const Gui2PageData& pageData)
    : Gui2Page(windowManager, pageData),
      pageCreatedTime_ms(EnvironmentManager::GetInstance().GetTime_ms()),
      autoAdvanceTriggered(false) {
  inGame = pageData.properties->GetBool("isInGame");
  onlineFlow = !inGame && (pageData.properties->GetBool("isOnline") ||
                           online::OnlineSession::GetInstance().IsInOnlineMatch());

  // Elegant semi-transparent background frame
  Gui2Frame* ctrlFrame =
      new Gui2Frame(windowManager, "frame_controllerselect", 10, 5, 80, 85, true);
  this->AddView(ctrlFrame);
  ctrlFrame->Show();

  Gui2Caption* ctrlTitle =
      new Gui2Caption(windowManager, "caption_controllerselect_title", 2, 2.0f, 76, 3.2f,
                      TR("ctrl_select_title"));
  ctrlTitle->SetColor(windowManager->GetStyle()->GetColor(e_DecorationType_Bright2));
  ctrlTitle->SetPosition(40.0f - ctrlTitle->GetTextWidthPercent() * 0.5f, 2.0f);
  ctrlFrame->AddView(ctrlTitle);
  ctrlTitle->Show();

  Gui2Caption* t1 =
      new Gui2Caption(windowManager, "caption_controllerselect_t1", 0, 0, 28, 3, TR("ctrl_home"));
  Gui2Caption* t2 =
      new Gui2Caption(windowManager, "caption_controllerselect_t2", 0, 0, 28, 3, TR("ctrl_away"));
  Gui2Caption* tNeutral = new Gui2Caption(windowManager, "caption_controllerselect_tn", 0, 0, 28, 3,
                                          TR("ctrl_unassigned"));

  t1->SetPosition(25 - t1->GetTextWidthPercent() * 0.5, 10);
  t2->SetPosition(75 - t2->GetTextWidthPercent() * 0.5, 10);
  tNeutral->SetPosition(50 - tNeutral->GetTextWidthPercent() * 0.5, 10);

  t1->SetColor(windowManager->GetStyle()->GetColor(e_DecorationType_Bright2));
  t2->SetColor(windowManager->GetStyle()->GetColor(e_DecorationType_Bright2));
  tNeutral->SetColor(windowManager->GetStyle()->GetColor(e_DecorationType_Toggled));

  ctrlFrame->AddView(t1);
  t1->Show();
  ctrlFrame->AddView(t2);
  t2->Show();
  ctrlFrame->AddView(tNeutral);
  tNeutral->Show();

  if (onlineFlow) {
    const bool isHost = online::OnlineSession::GetInstance().IsHost();
    const std::string pcRole =
        isHost ? "ONLINE ORTAK TARAF SECIMI: 1. PC (Kurucu) & 2. PC (Misafir)"
               : "ONLINE ORTAK TARAF SECIMI: 2. PC (Misafir) & 1. PC (Kurucu)";
    Gui2Caption* onlineBanner =
        new Gui2Caption(windowManager, "caption_controllerselect_online", 4, 6.2f, 72, 2.4f, pcRole);
    onlineBanner->SetColor(windowManager->GetStyle()->GetColor(e_DecorationType_Toggled));
    onlineBanner->SetPosition(40.0f - onlineBanner->GetTextWidthPercent() * 0.5f, 6.2f);
    ctrlFrame->AddView(onlineBanner);
    onlineBanner->Show();
  }

  this->SetFocus();

  const std::vector<IHIDevice*>& controllers = GetControllers();
  if (controllers.empty()) {
    AddControllerSelectNotice(this, windowManager, "caption_controllerselect_noinput", 44,
                              TR("ctrl_noinput"));
    AddControllerSelectNotice(this, windowManager, "caption_controllerselect_noinput_hint", 49,
                              TR("ctrl_noinput_hint"));
    Gui2Button* backButton =
        AddControllerSelectBackButton(this, windowManager, "button_controllerselect_back");
    backButton->SetFocus();
    this->Show();
    return;
  }

  if (inGame) {
    sides = GetMenuTask()->GetControllerSetup();
  }
  // With no gamepad at all, the keyboard is the only way to play; start it on
  // Home instead of silently defaulting to CPU vs CPU.
  const bool virtualSmokePad = GetConfiguration()->GetBool("menu_smoke_virtual_gamepad", false);
  bool hasGamepad = false;
  if (virtualSmokePad) {
    for (IHIDevice* device : controllers) {
      if (device->GetDeviceType() == e_HIDeviceType_Gamepad)
        hasGamepad = true;
    }
  }
  for (unsigned int i = 0; i < controllers.size(); i++) {
    SideSelection side;
    side.controllerID = i;
    if (inGame && i < sides.size()) {
      side.side = sides.at(i).side;
    } else {
      // Assign Keyboard to Home (-1) by default unless virtual-gamepad smoke mode is active.
      side.side = 0;
      const e_HIDeviceType deviceType = controllers.at(i)->GetDeviceType();
      const bool playerOneCandidate =
          virtualSmokePad
              ? (deviceType == e_HIDeviceType_Gamepad ||
                 (!hasGamepad && deviceType == e_HIDeviceType_Keyboard))
              : (deviceType == e_HIDeviceType_Keyboard);
      if (!autoAssignedPlayerOne && playerOneCandidate) {
        side.side = onlineFlow ? online::OnlineSession::GetInstance().GetLocalSideSelection() : -1;
        autoAssignedPlayerOne = true;
      }
    }
    const float controllerImageWidth = windowManager->GetWidthPercentForHeight(
        kControllerThumbnailHeight, kControllerThumbnailAspectRatio);
    side.controllerImage = new Gui2Image(windowManager, "image_controller" + int_to_str(i), 0, 0,
                                         controllerImageWidth, kControllerThumbnailHeight);
    this->AddView(side.controllerImage);
    if (controllers.at(i)->GetDeviceType() == e_HIDeviceType_Gamepad) {
      side.controllerImage->LoadImage("media/menu/controller/controller_small.png");
    } else {
      side.controllerImage->LoadImage("media/menu/controller/keyboard_small.png");
    }
    side.controllerImage->Show();
    if (onlineFlow) {
      const bool isHost = online::OnlineSession::GetInstance().IsHost();
      const std::string pcSlot = isHost ? "1. PC" : "2. PC";
      const std::string devTag =
          (controllers.at(i)->GetDeviceType() == e_HIDeviceType_Gamepad)
              ? ("Kol " + int_to_str(i))
              : "Klavye";
      const std::string myTag = pcSlot + " - " + devTag + " (Sen)";
      Gui2Caption* lbl = new Gui2Caption(windowManager, "caption_ctrl_local_" + int_to_str(i), 0, 0,
                                         24, 2.1f, myTag);
      lbl->SetColor(windowManager->GetStyle()->GetColor(e_DecorationType_Bright2));
      this->AddView(lbl);
      lbl->Show();
      localControllerLabels.push_back(lbl);
    }
    if (!inGame || i >= sides.size())
      sides.push_back(side);
    else
      sides.at(i) = side;
    delay.push_back(0);
  }

  if (sides.size() > controllers.size()) {
    sides.resize(controllers.size());
  }

  if (onlineFlow) {
    auto& sess = online::OnlineSession::GetInstance();
    const float controllerImageWidth = windowManager->GetWidthPercentForHeight(
        kControllerThumbnailHeight, kControllerThumbnailAspectRatio);
    for (int r = 0; r < kMaxRemoteVisuals; ++r) {
      Gui2Image* img =
          new Gui2Image(windowManager, "image_controller_remote_" + int_to_str(r), 0, 0,
                        controllerImageWidth, kControllerThumbnailHeight);
      this->AddView(img);
      img->LoadImage("media/menu/controller/keyboard_small.png");
      img->Hide();
      remoteControllerImages.push_back(img);

      Gui2Caption* lbl =
          new Gui2Caption(windowManager, "caption_ctrl_remote_" + int_to_str(r), 0, 0, 26, 2.1f,
                          "");
      lbl->SetColor(windowManager->GetStyle()->GetColor(e_DecorationType_Toggled));
      this->AddView(lbl);
      lbl->Hide();
      remoteControllerLabels.push_back(lbl);
    }

    onlineStatusCaption =
        new Gui2Caption(windowManager, "caption_ctrl_online_status", 10, 77.2f, 80, 2.3f,
                        "1. PC: SECIYOR   |   2. PC: SECIYOR");
    onlineStatusCaption->SetColor(windowManager->GetStyle()->GetColor(e_DecorationType_Toggled));
    this->AddView(onlineStatusCaption);
    onlineStatusCaption->Show();

    lastOnlineStateVer = sess.GetStateVersion();
    lastOnlinePoll_ms = EnvironmentManager::GetInstance().GetTime_ms();
    PublishLocalChoiceIfChanged(true);
    SyncRemoteVisual();
  }

  SetImagePositions();

  Gui2Caption* hintGamepad = new Gui2Caption(windowManager, "caption_ctrl_hint_gp", 5, 67.5f, 70,
                                             2.0f, TR("ctrl_hint_gamepad"));
  hintGamepad->SetColor(windowManager->GetStyle()->GetColor(e_DecorationType_Bright2));
  ctrlFrame->AddView(hintGamepad);
  hintGamepad->Show();

  Gui2Caption* hintKbd = new Gui2Caption(windowManager, "caption_ctrl_hint_kbd", 5, 70.0f, 70, 2.0f,
                                         TR("ctrl_hint_keyboard"));
  hintKbd->SetColor(windowManager->GetStyle()->GetColor(e_DecorationType_Bright2));
  ctrlFrame->AddView(hintKbd);
  hintKbd->Show();

  if (!inGame) {
    continueBtn = new Gui2Button(windowManager, "button_controllerselect_confirm", 34,
                                 81.2f, 32, 4.0f, TR("action_continue"));
    continueBtn->sig_OnClick.connect([this](...) { ConfirmSelection(); });
    this->AddView(continueBtn);
    continueBtn->Show();
  }

  Gui2Button* backButton =
      AddControllerSelectBackButton(this, windowManager, "button_controllerselect_back", 88.0f);
  if (!MenuSmokeAutoQuickMatchEnabled()) {
    // Keep focus on the page for side selection; Back remains clickable.
    (void)backButton;
  }

  this->Show();
}

ControllerSelectPage::~ControllerSelectPage() {}

std::vector<online::SyncedController> ControllerSelectPage::BuildLocalControllerList() const {
  std::vector<online::SyncedController> out;
  const std::vector<IHIDevice*>& controllers = GetControllers();
  for (size_t i = 0; i < sides.size() && out.size() < static_cast<size_t>(kMaxRemoteVisuals); ++i) {
    const int cid = sides[i].controllerID;
    int devType = 0;
    if (cid >= 0 && cid < static_cast<int>(controllers.size()) &&
        controllers[cid]->GetDeviceType() == e_HIDeviceType_Gamepad) {
      devType = 1;
    }
    out.push_back({devType, std::clamp(sides[i].side, -1, 1)});
  }
  return out;
}

float ControllerSelectPage::ComputeRowStep() const {
  const int remoteCount =
      onlineFlow ? std::min(static_cast<int>(lastRenderedRemote.size()), kMaxRemoteVisuals) : 0;
  const int totalRows = std::max(1, static_cast<int>(sides.size()) + remoteCount);
  return std::min(12.2f, 49.0f / static_cast<float>(totalRows));
}

void ControllerSelectPage::AdvanceToTeamSelect() {
  Properties properties;
  properties.SetBool("isOnline", true);
  CreatePage(e_PageID_TeamSelect, properties);
}

void ControllerSelectPage::ConfirmSelection() {
  if (!inGame) {
    if (sides.empty()) {
      printf("[menu-smoke] Controller select has no available input devices\n");
      return;
    }

    if (MenuSmokeFullMatchEnabled()) {
      if (MenuSmokeGamepadMatchEnabled()) {
        // "gamepad controls" smoke: the scripted controller is Player 1, the
        // other team is CPU. This drives the real HumanController path from a
        // scripted HID device for the whole match.
        const std::vector<IHIDevice*>& controllers = GetControllers();
        for (auto& side : sides) {
          bool scripted = side.controllerID >= 0 &&
                          side.controllerID < static_cast<int>(controllers.size()) &&
                          controllers.at(side.controllerID)->IsScriptedInput();
          side.side = scripted ? -1 : 0;
        }
        SetImagePositions();
        printf(
            "[menu-smoke] Controller select: scripted gamepad drives Player 1, other team CPU\n");
      } else {
        for (auto& side : sides) {
          side.side = 0;
        }
        SetImagePositions();
        printf(
            "[menu-smoke] Controller select switched to CPU vs CPU for full-match verification\n");
      }
    }

    GetMenuTask()->SetControllerSetup(sides);
    if (onlineFlow) {
      int chosenSide = 0;
      int chosenControllerId = sides.empty() ? 0 : sides[0].controllerID;
      for (const auto& s : sides) {
        if (s.side != 0) {
          chosenSide = s.side;
          chosenControllerId = s.controllerID;
          break;
        }
      }
      auto& sess = online::OnlineSession::GetInstance();
      sess.SetLocalSideSelection(chosenSide);
      sess.SetLocalControllerIndex(chosenControllerId);
      const auto rm = sess.GetCurrentRoom();
      if (rm.status == "in_match" || rm.status == "team_select" || rm.status == "match_options") {
        AdvanceToTeamSelect();
        return;
      }
      localSideConfirmed = true;
      if (continueBtn) {
        continueBtn->GetCaptionWidget()->SetCaption("ONAYLANDI - RAKIP BEKLENIYOR...");
      }
      sess.SetSideReadyAsync(true, BuildLocalControllerList());
      windowManager->PlayClickSound();
      return;
    }
    printf("[menu-smoke] Controller select confirmed, opening team selection\n");
    CreatePage(e_PageID_TeamSelect);
  }
}

void ControllerSelectPage::SetImagePositions() {
  const float controllerImageWidth = windowManager->GetWidthPercentForHeight(
      kControllerThumbnailHeight, kControllerThumbnailAspectRatio);
  const float rowStep = ComputeRowStep();
  const float baseY = 17.5f;

  for (unsigned int i = 0; i < sides.size(); i++) {
    const float centerX = 50.0f + sides.at(i).side * 25.0f;
    const float rowY = baseY + i * rowStep;
    sides.at(i).controllerImage->SetPosition(centerX - controllerImageWidth * 0.5f, rowY);
    if (i < localControllerLabels.size() && localControllerLabels.at(i)) {
      localControllerLabels.at(i)->SetPosition(
          centerX - localControllerLabels.at(i)->GetTextWidthPercent() * 0.5f,
          rowY + kControllerThumbnailHeight + 0.4f);
    }
  }
  if (onlineFlow) {
    const size_t nRemote =
        std::min(lastRenderedRemote.size(), static_cast<size_t>(kMaxRemoteVisuals));
    for (size_t r = 0; r < remoteControllerImages.size(); ++r) {
      if (r < nRemote) {
        const float centerX = 50.0f + lastRenderedRemote[r].side * 25.0f;
        const float rowY = baseY + static_cast<float>(sides.size() + r) * rowStep;
        remoteControllerImages[r]->SetPosition(centerX - controllerImageWidth * 0.5f, rowY);
        remoteControllerImages[r]->Show();
        if (r < remoteControllerLabels.size() && remoteControllerLabels[r]) {
          remoteControllerLabels[r]->SetPosition(
              centerX - remoteControllerLabels[r]->GetTextWidthPercent() * 0.5f,
              rowY + kControllerThumbnailHeight + 0.4f);
          remoteControllerLabels[r]->Show();
        }
      } else {
        remoteControllerImages[r]->Hide();
        if (r < remoteControllerLabels.size() && remoteControllerLabels[r]) {
          remoteControllerLabels[r]->Hide();
        }
      }
    }
  }
}

void ControllerSelectPage::PublishLocalChoiceIfChanged(bool force) {
  if (!onlineFlow || sides.empty())
    return;
  const std::vector<online::SyncedController> localList = BuildLocalControllerList();
  int chosenControllerId = sides[0].controllerID;
  for (const auto& s : sides) {
    if (s.side != 0) {
      chosenControllerId = s.controllerID;
      break;
    }
  }
  const unsigned long now_ms = EnvironmentManager::GetInstance().GetTime_ms();
  if (force || localList != lastPublishedControllers || now_ms >= lastOnlineSync_ms + 900) {
    lastPublishedControllers = localList;
    lastOnlineSync_ms = now_ms;
    auto& sess = online::OnlineSession::GetInstance();
    sess.SetLocalControllerIndex(chosenControllerId);
    sess.PublishLocalControllers(localList);
  }
}

void ControllerSelectPage::SyncRemoteVisual() {
  if (!onlineFlow)
    return;
  auto& sess = online::OnlineSession::GetInstance();
  const auto remoteList = sess.GetRemoteControllers();
  const bool changed = (remoteList != lastRenderedRemote);
  if (changed) {
    lastRenderedRemote = remoteList;
    for (size_t r = 0; r < remoteControllerImages.size() && r < lastRenderedRemote.size(); ++r) {
      remoteControllerImages[r]->LoadImage(
          lastRenderedRemote[r].deviceType == 1
              ? "media/menu/controller/controller_small.png"
              : "media/menu/controller/keyboard_small.png");
    }
  }

  const bool isHost = sess.IsHost();
  const auto rm = sess.GetCurrentRoom();
  const std::string peerName = isHost ? rm.guestName : rm.hostName;
  const std::string peerSlot = isHost ? "2. PC" : "1. PC";
  int padCounter = 0;
  for (size_t r = 0; r < remoteControllerLabels.size() && r < lastRenderedRemote.size(); ++r) {
    std::string devStr;
    if (lastRenderedRemote[r].deviceType == 1) {
      ++padCounter;
      devStr = "Kol " + int_to_str(padCounter);
    } else {
      devStr = "Klavye";
    }
    const std::string owner = peerName.empty() ? "Rakip" : peerName;
    remoteControllerLabels[r]->SetCaption(peerSlot + " - " + devStr + " (" + owner + ")");
  }

  if (onlineStatusCaption) {
    const std::string statusLine =
        std::string("1. PC: ") + (rm.hostSideReady ? "HAZIR" : "SECIYOR") + "   |   2. PC: " +
        (rm.guestSideReady ? "HAZIR" : "SECIYOR");
    onlineStatusCaption->SetCaption(statusLine);
    onlineStatusCaption->SetPosition(50.0f - onlineStatusCaption->GetTextWidthPercent() * 0.5f,
                                     77.2f);
  }
  SetImagePositions();
}

void ControllerSelectPage::Process() {
  Gui2Page::Process();

  if (!autoAdvanceTriggered && MenuSmokeAutoQuickMatchEnabled() && !inGame &&
      EnvironmentManager::GetInstance().GetTime_ms() >=
          pageCreatedTime_ms + kMenuSmokeAdvanceDelay_ms) {
    autoAdvanceTriggered = true;
    ConfirmSelection();
    // ConfirmSelection() transitions to the next page via CreatePage(), which
    // does `delete this` (see Gui2Page::CreatePage). We must not touch any
    // member of this page after that point, so stop here instead of falling
    // through to the input-polling loop below — doing so was a use-after-free
    // that deterministically segfaulted the headless smoke tests on Linux.
    return;
  }

  // Move the side selection by polling each device's HID state directly here in
  // Process(). This is deliberate: input must not depend on GUI focus (the
  // keyboard otherwise stays stuck on its default side when focus is held by
  // another widget), and it must not depend on SDL event delivery (a still
  // gamepad in a deadzone generates no joystick events). Polling every device
  // each frame puts the keyboard and every gamepad on equal, focus-independent
  // footing.
  // Mouse click on Home / Center (Spectator) / Away lanes for the clicked controller row
  const pes13::MouseState mouse = pes13::PollMouse(windowManager, prevMouseDown);
  if (mouse.clicked && mouse.y >= 10.0f && mouse.y <= 74.0f) {
    const int clickedLane = (mouse.x < 37.5f) ? -1 : ((mouse.x > 62.5f) ? 1 : 0);
    if (!sides.empty()) {
      const float rowStep = ComputeRowStep();
      const int rowIdx = std::clamp(static_cast<int>((mouse.y - 16.0f) / rowStep), 0,
                                    static_cast<int>(sides.size()) - 1);
      sides[rowIdx].side = clickedLane;
      SetImagePositions();
      windowManager->PlayHoverSound();
      if (onlineFlow && localSideConfirmed) {
        localSideConfirmed = false;
        if (continueBtn) {
          continueBtn->GetCaptionWidget()->SetCaption(TR("action_continue"));
        }
        online::OnlineSession::GetInstance().SetSideReadyAsync(false, BuildLocalControllerList());
      }
    }
  }

  const std::vector<IHIDevice*>& controllers = GetControllers();
  if (controllers.empty() || sides.empty() || delay.empty()) {
    return;
  }
  unsigned long now_ms = EnvironmentManager::GetInstance().GetTime_ms();
  for (unsigned int i = 0; i < controllers.size() && i < sides.size() && i < delay.size(); i++) {
    if (delay.at(i) != 0 && now_ms < delay.at(i) + 250) {
      continue;
    }

    IHIDevice* controller = controllers.at(i);
    bool moved = false;

    if (controller->GetDeviceType() == e_HIDeviceType_Keyboard) {
      HIDKeyboard* keyboard = static_cast<HIDKeyboard*>(controller);
      if (keyboard->GetButtonValue(e_ButtonFunction_Left) > 0.5) {
        sides.at(i).side -= 1;
        moved = true;
      }
      if (keyboard->GetButtonValue(e_ButtonFunction_Right) > 0.5) {
        sides.at(i).side += 1;
        moved = true;
      }
      // One-keystroke hotkeys: jump straight to a team instead of tapping arrows.
      // "1" = Team 1, "2" = Team 2. Most useful for keyboard-only players who now
      // start on No Team by default.
      if (UserEventManager::GetInstance().GetKeyboardState(SDLK_1)) {
        sides.at(i).side = -1;
        moved = true;
      } else if (UserEventManager::GetInstance().GetKeyboardState(SDLK_2)) {
        sides.at(i).side = 1;
        moved = true;
      }
    } else if (controller->GetDeviceType() == e_HIDeviceType_Gamepad) {
      HIDGamepad* gamepad = static_cast<HIDGamepad*>(controller);
      // Confirm/back act on a fresh press only: the button that opened this
      // page (or backed out of Team Select) is often still held on arrival.
      auto pressedNow = [gamepad](e_ButtonFunction function) {
        return gamepad->GetButtonValue(function) > 0.5 &&
               !gamepad->GetPreviousButtonState(function);
      };
      // The D-pad hat is reported as raw buttons 17 (right) and 19 (left).
      const int slot = gamepad->GetGamepadID();
      const bool dpadLeft = UserEventManager::GetInstance().GetJoyButtonState(slot, 19);
      const bool dpadRight = UserEventManager::GetInstance().GetJoyButtonState(slot, 17);
      if (gamepad->GetButtonValue(e_ButtonFunction_Left) > 0.5 || dpadLeft ||
          gamepad->GetButtonValue(e_ButtonFunction_Switch) > 0.5) {
        sides.at(i).side -= 1;
        moved = true;
      }
      if (gamepad->GetButtonValue(e_ButtonFunction_Right) > 0.5 || dpadRight ||
          gamepad->GetButtonValue(e_ButtonFunction_Sprint) > 0.5) {
        sides.at(i).side += 1;
        moved = true;
      }
      if ((now_ms >= pageCreatedTime_ms + 350) &&
          (pressedNow(e_ButtonFunction_ShortPass) || pressedNow(e_ButtonFunction_Start))) {
        ConfirmSelection();
        return;
      }
      if (pressedNow(e_ButtonFunction_HighPass) || pressedNow(e_ButtonFunction_Select)) {
        // Same as Escape: in a match, keep the sides the player just chose.
        if (inGame) {
          GetMenuTask()->SetControllerSetup(sides);
          GetMenuTask()->ConsumeControllerSetupChanged();  // applied right here
          GetGameTask()->GetMatch()->UpdateControllerSetup();
        }
        GoBack();
        return;
      }
    }

    if (moved) {
      sides.at(i).side = clamp(sides.at(i).side, -1, 1);
      delay.at(i) = now_ms;
      if (onlineFlow && localSideConfirmed) {
        localSideConfirmed = false;
        if (continueBtn) {
          continueBtn->GetCaptionWidget()->SetCaption(TR("action_continue"));
        }
        online::OnlineSession::GetInstance().SetSideReadyAsync(false, BuildLocalControllerList());
      }
    }
  }

  SetImagePositions();
  if (onlineFlow) {
    auto& sess = online::OnlineSession::GetInstance();
    PublishLocalChoiceIfChanged();
    const unsigned long pollInterval = localSideConfirmed ? 500 : 1000;
    if (now_ms >= lastOnlinePoll_ms + pollInterval) {
      lastOnlinePoll_ms = now_ms;
      sess.PollCurrentRoomAsync();
    }
    const auto rm = sess.GetCurrentRoom();
    std::string dropReason;
    if (!inGame && (sess.ConsumeForceReturnToOnlineLobby(dropReason) ||
                    rm.roomId.empty() || rm.status == "waiting")) {
      GetMenuTask()->ClearPreMatchTeamData();
      Properties properties;
      CreatePage((int)e_PageID_Online, properties);
      return;
    }
    if (!inGame &&
        (rm.status == "team_select" || rm.status == "match_options" || rm.status == "in_match" ||
         (rm.hostSideReady && rm.guestSideReady))) {
      GetMenuTask()->SetControllerSetup(sides);
      AdvanceToTeamSelect();
      return;
    }
    const uint64_t ver = sess.GetStateVersion();
    if (ver != lastOnlineStateVer) {
      lastOnlineStateVer = ver;
      SyncRemoteVisual();
    }
  }
}

void ControllerSelectPage::ProcessKeyboardEvent(KeyboardEvent* event) {
  // Keyboard side selection is handled by polling the HID state in Process() so
  // that it works regardless of GUI focus. Nothing to do with the event itself.
  (void)event;
}

void ControllerSelectPage::ProcessJoystickEvent(JoystickEvent* event) {
  // Gamepad side selection is also handled by polling in Process(), exactly
  // like the keyboard, so it does not rely on joystick events being delivered.
  (void)event;
}

void ControllerSelectPage::ProcessWindowingEvent(WindowingEvent* event) {
  if (event->IsTabNext() || event->IsTabPrev()) {
    if (!sides.empty()) {
      const int delta = event->IsTabNext() ? 1 : -1;
      int next = sides[0].side + delta;
      if (next > 1)
        next = -1;
      else if (next < -1)
        next = 1;
      sides[0].side = next;
      SetImagePositions();
      windowManager->PlayHoverSound();
      if (onlineFlow && localSideConfirmed) {
        localSideConfirmed = false;
        if (continueBtn) {
          continueBtn->GetCaptionWidget()->SetCaption(TR("action_continue"));
        }
        online::OnlineSession::GetInstance().SetSideReadyAsync(false, BuildLocalControllerList());
      }
    }
    event->Accept();
    return;
  }
  if (event->IsActivate()) {
    if (EnvironmentManager::GetInstance().GetTime_ms() < pageCreatedTime_ms + 350) {
      event->Accept();
      return;
    }
    if (!inGame) {
      ConfirmSelection();
      return;
    }
    Gui2Page::ProcessWindowingEvent(event);
  }
  if (event->IsEscape()) {
    if (inGame) {
      GetMenuTask()->SetControllerSetup(sides);
      GetMenuTask()->ConsumeControllerSetupChanged();  // applied right here
      GetGameTask()->GetMatch()->UpdateControllerSetup();
    }
    Gui2Page::ProcessWindowingEvent(event);
  }
}
