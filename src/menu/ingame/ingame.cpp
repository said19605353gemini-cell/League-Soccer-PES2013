#include "ingame.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "../../league/leaguecode.hpp"
#include "../../online/online_session.hpp"
#include "../career/career_database.hpp"
#include "../controllerselect.hpp"
#include "../gameplan.hpp"
#include "../menuscene.hpp"
#include "../pagefactory.hpp"
#include "../pes13_ui.hpp"
#include "../settings.hpp"
#include "main.hpp"
#include "managers/usereventmanager.hpp"
#include "onthepitch/match.hpp"
#include "onthepitch/matchclock.hpp"
#include "replaymenu.hpp"
#include "utils/localization.hpp"

using namespace blunted;

namespace {

constexpr int kBasePauseItemCount = 10;

void DrawDottedSep(SDL_Surface* dst, int x0, int x1, int y, SDL_Color col, int stepPx = 10,
                   int dotSz = 3) {
  for (int x = x0; x <= x1; x += stepPx) {
    pes13::FillRectAlpha(dst, {x, y, dotSz, dotSz}, col.r, col.g, col.b, col.a);
  }
}

void DrawPauseGlowBar(SDL_Surface* dst, int x0, int w, int y, int h) {
  for (int dy = 0; dy < h; ++dy) {
    const float yd = std::fabs((static_cast<float>(dy) / std::max(1, h - 1)) * 2.0f - 1.0f);
    const float yAlpha = std::clamp(1.0f - std::pow(yd, 1.5f), 0.0f, 1.0f);
    for (int dx = 0; dx < w; dx += 2) {
      const float xd = std::fabs((static_cast<float>(dx) / std::max(1, w - 1)) * 2.0f - 1.0f);
      const float xAlpha = std::clamp(1.0f - std::pow(xd, 2.0f), 0.0f, 1.0f);
      const Uint8 a = static_cast<Uint8>(155.0f * yAlpha * xAlpha);
      if (a > 4) {
        pes13::FillRectAlpha(dst, {x0 + dx, y + dy, 2, 1}, 45, 195, 255, a);
      }
    }
  }
  DrawDottedSep(dst, x0 + 18, x0 + w - 18, y + h - 4, {165, 245, 255, 245}, 12, 4);
}

void DrawPauseTriangle(SDL_Surface* dst, int tipRightX, int centerY, int halfH) {
  for (int dx = 0; dx <= halfH * 2; ++dx) {
    const int x = tipRightX - dx;
    const int span = (dx * halfH) / std::max(1, halfH * 2);
    pes13::FillRectAlpha(dst, {x, centerY - span, 1, std::max(1, span * 2)}, 248, 252, 255, 245);
  }
}

}  // namespace

int IngamePage::PauseItemCount() const {
  Match* match = GetGameTask() ? GetGameTask()->GetMatch() : nullptr;
  return (match && match->IsAcademyMode()) ? (kBasePauseItemCount + 1) : kBasePauseItemCount;
}

IngamePage::IngamePage(Gui2WindowManager* windowManager, const Gui2PageData& pageData)
    : Gui2Page(windowManager, pageData) {
  isSelectable = true;
  teamID = pageData.properties->GetInt("teamID", 0);
  prevMouseDown = true;

  GetGameTask()->GetMatch()->Pause(true);

  auto& onlineSess = online::OnlineSession::GetInstance();
  lastOnlineVer = onlineSess.GetStateVersion();
  if (pageData.properties->GetBool("controllerDisconnected", false)) {
    disconnectNotice = true;
    selectedRow = 3;  // Controller Select
    if (GetConfiguration()->GetBool("menu_smoke_test_controller_disconnect", false)) {
      printf("[menu-smoke] Controller disconnect prompt shown\n");
      EnvironmentManager::GetInstance().SignalQuit();
    }
  } else if (pageData.properties->GetBool("onlineDisconnected", false)) {
    onlineDisconnectNotice = true;
    autoPausedForDisconnect = true;
    onlineNoticeText = pageData.properties->Get("onlineNotice", "");
    selectedRow = 0;
  } else {
    selectedRow = 0;  // Resume Match
    if (onlineSess.IsInOnlineMatch() && onlineSess.GetCurrentRoom().roomId != "smoke_room") {
      onlineSess.SendMatchPauseControl(true);
    }
  }

  canvas = new Gui2Image(windowManager, "image_pes13_pause", 0, 0, 100, 100);
  this->AddView(canvas);
  canvas->Show();

  this->SetFocus();
  this->Show();
  RenderCanvas();
}

IngamePage::~IngamePage() {}

void IngamePage::RenderCanvas() {
  needsRedraw = false;
  rowHits.clear();

  Match* match = GetGameTask()->GetMatch();
  const unsigned long now_ms = EnvironmentManager::GetInstance().GetTime_ms();
  TTF_Font* font = windowManager->GetStyle()->GetFont(e_TextType_Default);
  std::string trackTitle = "Rio Stadium Groove";
  if (GetGameTask() && GetGameTask()->GetMenuScene()) {
    trackTitle = GetGameTask()->GetMenuScene()->GetCurrentTrackTitle();
  }

  pes13::DrawOnImage(canvas, [&](SDL_Surface* dst) {
    const int W = dst->w;
    const int H = dst->h;
    // Translucent dark cinematic blur tint over paused pitch (matches Screenshot 2)
    pes13::ClearSurface(dst, 10, 14, 22, 165);
    pes13::DrawTopLeftMusicPill(dst, font, trackTitle, now_ms, hoveredMusicPill, musicPillHitPx);

    const int leftX = static_cast<int>(W * 0.21f);
    const int titleY = static_cast<int>(H * 0.145f);
    pes13::DrawTextUTF8(dst, font, TR("ingame_pause"), leftX, titleY,
                        std::max(18, static_cast<int>(H * 0.036f)), {245, 250, 255, 255},
                        static_cast<int>(W * 0.40f), false, true);
    DrawDottedSep(dst, static_cast<int>(W * 0.08f), static_cast<int>(W * 0.72f),
                  titleY + static_cast<int>(H * 0.045f), {215, 232, 248, 215}, 10, 3);

    if (disconnectNotice) {
      pes13::DrawTextUTF8(dst, font, TR("ingame_controller_disconnected"), leftX,
                          titleY - static_cast<int>(H * 0.040f),
                          std::max(14, static_cast<int>(H * 0.026f)), {255, 210, 80, 255},
                          static_cast<int>(W * 0.72f), false, true);
    } else if (onlineDisconnectNotice || !onlineNoticeText.empty()) {
      std::string banner =
          !onlineNoticeText.empty() ? onlineNoticeText : TR("online_wait_resume_hint");
      if (banner.rfind("online_", 0) == 0) {
        banner = TR(banner.c_str());
      }
      const SDL_Color bannerCol =
          onlineDisconnectNotice ? SDL_Color{255, 210, 80, 255} : SDL_Color{120, 245, 175, 255};
      pes13::DrawTextUTF8(dst, font, banner, leftX, titleY - static_cast<int>(H * 0.042f),
                          std::max(14, static_cast<int>(H * 0.025f)), bannerCol,
                          static_cast<int>(W * 0.74f), false, true);
    }

    const TouchControlsMode touchMode =
        UserEventManager::ParseTouchControlsMode(*GetConfiguration());
    const char* touchKey = "touch_auto";
    if (touchMode == TouchControlsMode::AlwaysOn) {
      touchKey = "touch_always_on";
    } else if (touchMode == TouchControlsMode::AlwaysOff) {
      touchKey = "touch_off";
    }
    const bool academyMode = (match && match->IsAcademyMode());
    std::vector<std::string> items = {
        TR("ingame_resume_match"),
        TR("ingame_game_plan"),
        TR("ingame_set_pieces"),
        TR("ingame_controller_select"),
        TR("ingame_replay"),
        TR("ingame_system_settings"),
        TR("ingame_camera_settings"),
        TR("settings_touch_controls") + ": " + TR(touchKey),
        TR("ingame_return_teamselect"),
        TR("ingame_forfeit_match"),
    };
    if (academyMode) {
      items.insert(items.begin() + 1,
                   TR(match->IsAcademyWithKeeper() ? "academy_gk_on" : "academy_gk_off"));
    }

    const float startYPct = 22.5f;
    const float stepYPct = academyMode ? 5.2f : 5.6f;
    const int itemCount = static_cast<int>(items.size());
    const int fontPx = std::max(16, static_cast<int>(H * 0.031f));
    for (int i = 0; i < itemCount; ++i) {
      const float ryPct = startYPct + i * stepYPct;
      const int ry = static_cast<int>(H * ryPct / 100.0f);
      const int rh = static_cast<int>(H * 0.054f);
      const bool active = (i == selectedRow);
      const bool hovered = (i == hoveredRow);

      if (active) {
        DrawPauseGlowBar(dst, leftX - 24, static_cast<int>(W * 0.50f), ry - 2, rh);
        DrawPauseTriangle(dst, leftX - 4, ry + rh / 2 - 2, std::max(6, rh / 4));
      } else if (hovered) {
        pes13::FillRectAlpha(dst, {leftX - 8, ry, static_cast<int>(W * 0.44f), rh - 4}, 25, 95,
                             165, 90);
      }

      const SDL_Color col =
          active ? SDL_Color{255, 255, 255, 255} : SDL_Color{225, 234, 244, 232};
      pes13::DrawTextUTF8(dst, font, items[i], leftX + 8, ry + 4, fontPx, col,
                          static_cast<int>(W * 0.45f), false, true);

      rowHits.push_back({18.0f, ryPct, 48.0f, 5.6f, i});
    }

    // Compact right-side live match summary card
    if (match && match->GetMatchData()) {
      MatchData* md = match->GetMatchData();
      const int sx = static_cast<int>(W * 0.69f);
      const int sy = static_cast<int>(H * 0.25f);
      const int sw = static_cast<int>(W * 0.26f);
      const int sh = static_cast<int>(H * 0.30f);
      pes13::DrawBevelPill(dst, {sx, sy, sw, sh}, {14, 26, 48, 190}, {8, 14, 28, 210},
                           {0, 185, 240, 180}, 1);
      const std::string minuteText =
          MatchMinuteText(match->GetMatchTime_ms(), match->PeriodEndMinute());
      char scoreBuf[128];
      snprintf(scoreBuf, sizeof(scoreBuf), "%s  %d - %d  %s (%s)",
               md->GetTeamData(0)->GetShortName().c_str(), match->GetScore(0), match->GetScore(1),
               md->GetTeamData(1)->GetShortName().c_str(), minuteText.c_str());
      pes13::DrawTextUTF8(dst, font, scoreBuf, sx + sw / 2, sy + 14,
                          std::max(14, static_cast<int>(H * 0.026f)), {255, 224, 110, 255},
                          sw - 20, true, true);
      unsigned long p0 = md->GetPossessionTime_ms(0);
      unsigned long p1 = md->GetPossessionTime_ms(1);
      int p0Pct = (p0 + p1 > 0) ? static_cast<int>((p0 * 100) / (p0 + p1)) : 50;
      pes13::DrawTextUTF8(dst, font,
                          TR("ingame_possession") + ": " + std::to_string(p0Pct) + "% - " +
                              std::to_string(100 - p0Pct) + "%",
                          sx + sw / 2, sy + 64, std::max(12, static_cast<int>(H * 0.022f)),
                          {220, 238, 255, 240}, sw - 20, true, true);
      pes13::DrawTextUTF8(dst, font,
                          TR("ingame_shots") + ": " + std::to_string(md->GetShots(0)) + " - " +
                              std::to_string(md->GetShots(1)),
                          sx + sw / 2, sy + 102, std::max(12, static_cast<int>(H * 0.022f)),
                          {220, 238, 255, 240}, sw - 20, true, true);

      const auto& onlineSess = online::OnlineSession::GetInstance();
      if (onlineSess.IsInOnlineMatch()) {
        const auto rm = onlineSess.GetCurrentRoom();
        const bool peerConnected = !rm.guestUid.empty() || onlineSess.IsPeerConnected() ||
                                   onlineSess.IsRemoteMatchSceneReady();
        const bool peerReady = onlineSess.IsRemoteMatchSceneReady() || onlineSess.IsPeerConnected();
        const int oy = sy + sh + static_cast<int>(H * 0.022f);
        const int oh = static_cast<int>(H * 0.16f);
        pes13::DrawBevelPill(dst, {sx, oy, sw, oh}, {14, 26, 48, 190}, {8, 14, 28, 210},
                             peerConnected ? SDL_Color{90, 225, 155, 200}
                                           : SDL_Color{245, 190, 70, 200},
                             1);
        const std::string cntStr = peerConnected ? "2/2" : "1/2";
        const std::string roleStr = onlineSess.IsHost() ? "HOST" : "GUEST";
        pes13::DrawTextUTF8(dst, font,
                            TR("online_room_label") + ": " + rm.roomId + " (" + cntStr + " | " +
                                roleStr + ")",
                            sx + sw / 2, oy + 12, std::max(12, static_cast<int>(H * 0.021f)),
                            {235, 245, 255, 255}, sw - 20, true, true);
        const std::string stateHint =
            !peerConnected ? TR("online_wait_resume_hint")
                           : (peerReady ? TR("online_peer_rejoined_ready")
                                        : TR("online_waiting_opponent_load"));
        pes13::DrawTextUTF8(dst, font, stateHint, sx + sw / 2, oy + 46,
                            std::max(11, static_cast<int>(H * 0.019f)),
                            peerConnected ? SDL_Color{135, 245, 180, 255}
                                          : SDL_Color{255, 215, 110, 255},
                            sw - 20, true, true);
      }
    }
  });
}

void IngamePage::ActivateItem(int idx) {
  windowManager->PlayClickSound();
  Match* match = GetGameTask() ? GetGameTask()->GetMatch() : nullptr;
  const bool academyMode = (match && match->IsAcademyMode());
  if (academyMode) {
    if (idx == 1) {
      match->RequestAcademyGoalkeeperToggle();
      ResumeMatch();
      GoBack();
      return;
    }
    if (idx > 1) {
      idx -= 1;
    }
  }
  switch (idx) {
    case 0:
      if (ResumeMatch()) {
        GoBack();
      } else {
        windowManager->PlayHoverSound();
      }
      break;
    case 1:
      GoGamePlan();
      break;
    case 2:
      GoSetPieceEditor();
      break;
    case 3:
      GoControllerSelect();
      break;
    case 4:
      GoReplay();
      break;
    case 5:
      GoSystemSettings();
      break;
    case 6:
      GoCameraSettings();
      break;
    case 7: {
      const TouchControlsMode cur =
          UserEventManager::ParseTouchControlsMode(*GetConfiguration());
      TouchControlsMode next = TouchControlsMode::AlwaysOn;
      if (cur == TouchControlsMode::Auto) {
        next = TouchControlsMode::AlwaysOn;
      } else if (cur == TouchControlsMode::AlwaysOn) {
        next = TouchControlsMode::AlwaysOff;
      } else {
        next = TouchControlsMode::Auto;
      }
      UserEventManager::SaveTouchControlsMode(*GetConfiguration(), next);
      GetConfiguration()->SaveFile(GetConfigFilename());
      needsRedraw = true;
      break;
    }
    case 8:
    case 9:
      GoPreQuit();
      break;
    default:
      break;
  }
}

void IngamePage::Process() {
  Gui2Page::Process();

  auto& onlineSess = online::OnlineSession::GetInstance();
  if (onlineSess.IsInOnlineMatch()) {
    std::string dropNotice;
    if (onlineSess.ConsumeOnlineDisconnectPause(dropNotice)) {
      onlineDisconnectNotice = true;
      onlineNoticeText = dropNotice;
      needsRedraw = true;
    }
    const unsigned long long ver = static_cast<unsigned long long>(onlineSess.GetStateVersion());
    const bool peerNowLive =
        onlineSess.IsPeerConnected() || onlineSess.IsRemoteMatchSceneReady();
    if (ver != lastOnlineVer || (onlineDisconnectNotice && peerNowLive) ||
        (autoPausedForDisconnect && peerNowLive)) {
      lastOnlineVer = ver;
      const auto rm = onlineSess.GetCurrentRoom();
      if (autoPausedForDisconnect && onlineSess.IsRemoteMatchSceneReady() &&
          onlineSess.IsPeerConnected()) {
        bool hostStillPaused = false;
        if (!onlineSess.IsHost()) {
          online::OnlineMatchSnapshot snap;
          hostStillPaused = onlineSess.GetLatestMatchSnapshot(snap) &&
                            (snap.flags & online::OnlineMatchSnapshot::kFlagPaused) != 0;
        }
        if (!hostStillPaused) {
          ResumeMatch();
          GoBack();
          return;
        }
      }
      if (peerNowLive || (!rm.guestUid.empty() && onlineSess.IsRemoteMatchSceneReady())) {
        onlineDisconnectNotice = false;
        onlineNoticeText = TR("online_peer_rejoined_ready");
      }
      needsRedraw = true;
    }
  }

  const pes13::MouseState mouse = pes13::PollMouse(windowManager, prevMouseDown);
  const bool nowHoverMusic = pes13::HitRect(mouse, 3.2f, 3.2f, 25.5f, 5.0f);
  if (nowHoverMusic != hoveredMusicPill) {
    hoveredMusicPill = nowHoverMusic;
    needsRedraw = true;
  }
  if (mouse.clicked && nowHoverMusic) {
    windowManager->PlayClickSound();
    if (GetGameTask() && GetGameTask()->GetMenuScene())
      GetGameTask()->GetMenuScene()->NextTrack();
    needsRedraw = true;
    return;
  }

  int nowHover = -1;
  if (mouse.inBounds) {
    for (const auto& rh : rowHits) {
      if (pes13::HitRect(mouse, rh.x, rh.y, rh.w, rh.h)) {
        nowHover = rh.idx;
        break;
      }
    }
  }
  if (nowHover != hoveredRow) {
    hoveredRow = nowHover;
    if (nowHover >= 0 && nowHover != selectedRow) {
      selectedRow = nowHover;
      windowManager->PlayHoverSound();
    }
    needsRedraw = true;
  }
  if (mouse.clicked && nowHover >= 0) {
    selectedRow = nowHover;
    ActivateItem(selectedRow);
    return;
  }

  if (needsRedraw) {
    RenderCanvas();
  }
}

void IngamePage::GoControllerRemap() {
  CreatePage(e_PageID_Controller);
}

void IngamePage::GoGamePlan() {
  Properties properties;
  properties.Set("teamID", teamID);
  CreatePage(e_PageID_GamePlan, properties);
}

void IngamePage::GoControllerSelect() {
  Properties properties;
  properties.SetBool("isInGame", true);
  CreatePage(e_PageID_ControllerSelect, properties);
}

void IngamePage::GoCameraSettings() {
  CreatePage(e_PageID_Camera);
}

void IngamePage::GoVisualOptions() {
  CreatePage(e_PageID_VisualOptions);
}

void IngamePage::GoSystemSettings() {
  CreatePage(e_PageID_Settings);
}

void IngamePage::GoReplay() {
  CreatePage(e_PageID_Replay);
}

void IngamePage::GoPreQuit() {
  CreatePage(e_PageID_PreQuit);
}

void IngamePage::GoSetPieceEditor() {
  Properties properties;
  properties.Set("teamDatabaseID",
                 GetGameTask()->GetMatch()->GetTeam(teamID)->GetTeamData()->GetDatabaseID());
  CreatePage((int)e_PageID_SetPieceEditor, properties);
}

bool IngamePage::ResumeMatch() {
  auto& onlineSess = online::OnlineSession::GetInstance();
  onlineDisconnectNotice = false;
  onlineNoticeText.clear();
  GetMenuTask()->ReleaseAllButtons();
  Match* match = GetGameTask()->GetMatch();
  if (GetMenuTask()->ConsumeControllerSetupChanged())
    match->UpdateControllerSetup();
  if (onlineSess.IsInOnlineMatch()) {
    onlineSess.SendMatchPauseControl(false);
  }
  match->Pause(false);
  return true;
}

void IngamePage::ProcessWindowingEvent(WindowingEvent* event) {
  const int itemCount = PauseItemCount();
  if (event->IsTabNext() || event->IsTabPrev()) {
    const int delta = event->IsTabNext() ? 1 : -1;
    selectedRow = ((selectedRow + delta) % itemCount + itemCount) % itemCount;
    windowManager->PlayHoverSound();
    needsRedraw = true;
    event->Accept();
    return;
  }
  const Vector3 dir = event->GetDirection();
  if (fabs(dir.coords[1]) > 0.5f) {
    const int delta = (dir.coords[1] > 0.0f) ? 1 : -1;
    selectedRow = ((selectedRow + delta) % itemCount + itemCount) % itemCount;
    windowManager->PlayHoverSound();
    needsRedraw = true;
    event->Accept();
    return;
  }
  if (event->IsActivate()) {
    ActivateItem(selectedRow);
    event->Accept();
    return;
  }
  if (event->IsEscape()) {
    if (ResumeMatch()) {
      Gui2Page::ProcessWindowingEvent(event);
    } else {
      windowManager->PlayHoverSound();
      event->Accept();
    }
    return;
  }
  event->Ignore();
}

void IngamePage::ProcessKeyboardEvent(KeyboardEvent* event) {
  const int itemCount = PauseItemCount();
  if (event->GetKeyOnce(SDLK_UP)) {
    selectedRow = ((selectedRow - 1) % itemCount + itemCount) % itemCount;
    windowManager->PlayHoverSound();
    needsRedraw = true;
    event->Accept();
    return;
  }
  if (event->GetKeyOnce(SDLK_DOWN)) {
    selectedRow = (selectedRow + 1) % itemCount;
    windowManager->PlayHoverSound();
    needsRedraw = true;
    event->Accept();
    return;
  }
  if (event->GetKeyOnce(SDLK_RETURN) || event->GetKeyOnce(SDLK_KP_ENTER)) {
    ActivateItem(selectedRow);
    event->Accept();
    return;
  }
  event->Ignore();
}

PreQuitPage::PreQuitPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData)
    : Gui2Page(windowManager, pageData) {
  Gui2Frame* frame = new Gui2Frame(windowManager, "frame_prequit", 25, 35, 50, 30, true);
  this->AddView(frame);
  frame->Show();

  Gui2Caption* title =
      new Gui2Caption(windowManager, "caption_prequit", 4, 4, 42, 4, TR("prequit_confirm"));
  title->SetColor(windowManager->GetStyle()->GetColor(e_DecorationType_Bright2));
  frame->AddView(title);
  title->Show();

  Gui2Button* buttonQuit = new Gui2Button(windowManager, "button_yes", 4, 15, 18, 4, TR("action_yes"));
  Gui2Button* buttonCancel =
      new Gui2Button(windowManager, "button_no", 28, 15, 18, 4, TR("action_no"));
  buttonQuit->sig_OnClick.connect([this](...) { GoMenu(); });
  buttonCancel->sig_OnClick.connect([this](...) { GoBack(); });

  frame->AddView(buttonQuit);
  frame->AddView(buttonCancel);
  buttonQuit->Show();
  buttonCancel->Show();
  buttonCancel->SetFocus();

  this->Show();
}

PreQuitPage::~PreQuitPage() {}

void PreQuitPage::GoMenu() {
  online::OnlineSession::GetInstance().HandleIntentionalMatchExit();
  if (GetConfiguration()) {
    GetConfiguration()->Set("online_last_room_key", "");
    GetConfiguration()->SaveFile(GetConfigFilename());
  }
  CareerDatabase::GetInstance().ClearPendingFixture();
  LeagueClearPendingFixture();
  GetGameTask()->Action(e_GameTaskMessage_StopMatch);
  GetMenuTask()->SetMenuAction(e_MenuAction_Menu);
  this->Hide();
  windowManager->MarkForDeletion(this);
}
