#include "gamepage.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#ifdef __APPLE__
#include <TargetConditionals.h>
#endif
#include <SDL3/SDL_system.h>

#include "../../online/online_session.hpp"
#include "../../onthepitch/match.hpp"
#include "../../onthepitch/team.hpp"
#include "../../onthepitch/teamAIcontroller.hpp"
#include "../pagefactory.hpp"
#include "gameover.hpp"
#include "main.hpp"
#include "managers/environmentmanager.hpp"
#include "managers/usereventmanager.hpp"
#include "phasemenu.hpp"
#include "replaymenu.hpp"
#include "systems/graphics/graphics_system.hpp"
#include "touchcontrols.hpp"
#ifdef GF_USE_RMLUI
#include "systems/graphics/ui/rml_ui_manager.hpp"
#endif

using namespace blunted;

namespace {

constexpr unsigned long kMenuSmokeQuitDelay_ms = 2000;

bool MenuSmokeQuickMatchEnabled() {
  return GetConfiguration()->GetBool("menu_smoke_test_quick_match", false);
}

bool MenuSmokeFullMatchEnabled() {
  return GetConfiguration()->GetBool("menu_smoke_test_full_match", false);
}

// Unplugs the virtual smoke gamepad mid-match and expects the disconnect prompt.
bool MenuSmokeControllerDisconnectEnabled() {
  return GetConfiguration()->GetBool("menu_smoke_test_controller_disconnect", false);
}

}  // namespace

GamePage::GamePage(Gui2WindowManager* windowManager, const Gui2PageData& pageData)
    : Gui2Page(windowManager, pageData), match(0), matchReadyTime_ms(0), autoQuitTriggered(false) {
  createdAt_ms = EnvironmentManager::GetInstance().GetTime_ms();
  GetMenuTask()->ReleaseAllButtons();
  UserEventManager::GetInstance().ReleaseAllInputs();

  Gui2Caption* betaSign =
      new Gui2Caption(windowManager, "caption_betasign", 0, 0, 0, 2, "League-Soccer v0.8.35");
  betaSign->SetColor(Vector3(180, 180, 180));
  betaSign->SetTransparency(0.65f);
  this->AddView(betaSign);
  float w = betaSign->GetTextWidthPercent();
  // Top-right corner: the bottom-right sat under the second player's HUD panel.
  betaSign->SetPosition(98.5f - w, 0.8f);
  betaSign->Show();

#ifdef GF_USE_RMLUI
  telemetryFrame = nullptr;
  for (int i = 0; i < 6; ++i) {
    telemetryLines[i] = nullptr;
  }
#else
  telemetryFrame = new Gui2Frame(windowManager, "frame_telemetry_f10", 1.8f, 7.5f, 34.0f, 18.0f, true);
  this->AddView(telemetryFrame);
  for (int i = 0; i < 6; ++i) {
    telemetryLines[i] = new Gui2Caption(
        windowManager, "caption_telemetry_" + int_to_str(i), 1.2f, 1.0f + i * 2.7f, 31.6f, 2.3f, "");
    telemetryLines[i]->SetColor(i == 0 ? Vector3(0, 210, 255) : Vector3(235, 240, 245));
    telemetryFrame->AddView(telemetryLines[i]);
    telemetryLines[i]->Show();
  }
  telemetryFrame->Hide();
#endif
  telemetryLastFpsTime_ms = EnvironmentManager::GetInstance().GetTime_ms();

  touchControls = new Gui2TouchControls(windowManager);
  this->AddView(touchControls);
  const bool showTouch = UserEventManager::GetInstance().ShouldShowTouchControls(*GetConfiguration());
  if (showTouch) {
    touchControls->Show();
  } else {
    touchControls->Hide();
  }

  this->Show();

  if (GetConfiguration() && !GetConfiguration()->GetBool("tutorial_controls_shown", false)) {
    GetConfiguration()->SetBool("tutorial_controls_shown", true);
    GetConfiguration()->SaveFile(GetConfigFilename());
    if (match) {
      match->SpamMessage("S:Pass  A:Cross  W:Through  D:Shoot  E:Sprint  C+D:Finesse  [/]:Tactic",
                         5000);
    }
  }

  this->SetFocus();
}

GamePage::~GamePage() {
  UserEventManager::GetInstance().SetTouchGameplayActive(false);
#ifdef GF_USE_RMLUI
  RmlUiManager::GetInstance().SetTelemetryState(false, {});
  RmlUiManager::GetInstance().UpdateGameplayTouchState(
      false, false, TouchVisualSnapshot{}, std::array<std::string, 5>{},
      std::array<std::string, 5>{}, "", "", "");
#endif

  // todonow: only when connected in the first place?
  // problem is, this function may be called outside of gametask's or match's lifetime.

  if (match) {
    if (Verbose())
      printf("disconnecting signals\n");

    conn_MatchPhaseChange.disconnect();
    conn_ShortReplayMoment.disconnect();
    conn_ExtendedReplayMoment.disconnect();
    conn_GameOver.disconnect();

    // Any page replacing this one is an overlay (pause, replay, half time,
    // full time): hide the radar and player panels under it. Look the match
    // up again because this may run after the match has ended.
    if (std::shared_ptr<GameTask> gameTask = GetGameTask()) {
      std::lock_guard<std::mutex> lock(gameTask->matchLifetimeMutex);
      if (gameTask->GetMatch() == match)
        match->SetHUDVisible(false);
    }
  }
}

void GamePage::UpdateTelemetryOverlay() {
  if (!telemetryVisible) {
    return;
  }
#ifndef GF_USE_RMLUI
  if (!telemetryFrame) {
    return;
  }
#endif
  int crowdCount = 0;
  if (GraphicsSystem* gs = GetGraphicsSystem()) {
    if (Renderer3D* r3d = gs->GetRenderer3D()) {
      crowdCount = r3d->GetInstancedCrowdCount();
    }
  }
  float ballKmh = 0.0f;
  int camType = 0;
  if (match && match->GetBall()) {
    ballKmh = match->GetBall()->GetMovement().GetLength() * 3.6f;
    camType = match->GetCameraType();
  }
  static const char* const kCamNames[] = {"Wide", "Mid-Range", "Long", "Pitch Side",
                                          "Broadcast", "Blimp", "Player", "Vertical"};
  const char* camLabel = (camType >= 0 && camType < 8) ? kCamNames[camType] : "Wide";

  std::string netStr = "Net: Offline";
  const auto& sess = online::OnlineSession::GetInstance();
  if (sess.IsInOnlineMatch()) {
    if (sess.IsReconnecting()) {
      netStr = "Net: Reconnecting...";
    } else if (sess.IsSpectator()) {
      netStr = "Net: Spectator (" + int_to_str(sess.GetPingMs()) + " ms)";
    } else {
      netStr = "Net: Online P2P (" + int_to_str(sess.GetPingMs()) + " ms)";
    }
  }

  std::array<std::string, 6> lines;
  char buf[128];
  lines[0] = "[F10] ENGINE TELEMETRY";
  std::snprintf(buf, sizeof(buf), "FPS: %d | Skin: GPU | PBR: GGX", telemetryCachedFps);
  lines[1] = buf;
  std::snprintf(buf, sizeof(buf), "Crowd: %d Instanced | IK/Blend: 0.12s", crowdCount);
  lines[2] = buf;
  std::snprintf(buf, sizeof(buf), "Ball: %.1f km/h | Cam: %s", ballKmh, camLabel);
  lines[3] = buf;
  lines[4] = netStr;
  std::snprintf(
      buf, sizeof(buf), "SSAO:%d PCF:%d Bloom:%d | JSON",
      GetConfiguration()->GetBool("graphics_ssao", true)
          ? GetConfiguration()->GetInt("graphics_ssao_samples", 12)
          : 0,
      GetConfiguration()->GetBool("graphics_shadows", true)
          ? GetConfiguration()->GetInt("graphics_shadow_pcf_samples", 8)
          : 0,
      GetConfiguration()->GetBool("graphics_bloom", true)
          ? GetConfiguration()->GetInt("graphics_bloom_quality", 1)
          : 0);
  lines[5] = buf;

#ifdef GF_USE_RMLUI
  RmlUiManager::GetInstance().SetTelemetryState(true, lines);
#else
  for (int i = 0; i < 6; ++i) {
    if (telemetryLines[i]) {
      telemetryLines[i]->SetCaption(lines[i]);
    }
  }
#endif
}

void GamePage::Process() {
  Gui2Page::Process();
  if (windowManager && windowManager->GetFocus() != this) {
    this->SetFocus();
  }

  ++telemetryFrameCounter;
  const unsigned long now_ms = EnvironmentManager::GetInstance().GetTime_ms();
  if (now_ms >= telemetryLastFpsTime_ms + 500) {
    const unsigned long elapsed = std::max<unsigned long>(1, now_ms - telemetryLastFpsTime_ms);
    telemetryCachedFps = static_cast<int>((telemetryFrameCounter * 1000UL) / elapsed);
    telemetryFrameCounter = 0;
    telemetryLastFpsTime_ms = now_ms;
  }
  if (telemetryVisible && now_ms >= telemetryLastUpdate_ms + 250) {
    telemetryLastUpdate_ms = now_ms;
    UpdateTelemetryOverlay();
  }

  if (!match) {
    GetGameTask()->matchLifetimeMutex.lock();
    if (GetGameTask()->GetMatch() != 0) {
      match = GetGameTask()->GetMatch();
      match->SetHUDVisible(true);  // back from an overlay page

      if (Verbose())
        printf("connecting signals\n");

      conn_MatchPhaseChange =
          match->sig_OnMatchPhaseChange.connect([this](...) { GoMatchPhasePage(); });
      conn_ShortReplayMoment =
          match->sig_OnShortReplayMoment.connect([this](...) { GoShortReplayPage(); });
      conn_ExtendedReplayMoment =
          match->sig_OnExtendedReplayMoment.connect([this](...) { GoExtendedReplayPage(); });
      conn_GameOver = match->sig_OnGameOver.connect([this](...) { GoGameOverPage(); });

      if (MenuSmokeQuickMatchEnabled() || MenuSmokeFullMatchEnabled()) {
        matchReadyTime_ms = EnvironmentManager::GetInstance().GetTime_ms();
        printf("[menu-smoke] Gameplay page reached and live match is active\n");
      }
    }
    GetGameTask()->matchLifetimeMutex.unlock();
  }

  // A playing gamepad was unplugged: pause and ask the player to reconnect or
  // reassign controllers, instead of leaving that team silently uncontrolled.
  if (match) {
    auto& uem = UserEventManager::GetInstance();
    const bool wantTouch = uem.ShouldShowTouchControls(*GetConfiguration());
    const bool touchActive = wantTouch && !match->GetPause();
    uem.SetTouchGameplayActive(touchActive);
    if (touchControls) {
      if (touchActive) {
        int localTeamId = -1;
        if (online::OnlineSession::GetInstance().IsInOnlineMatch()) {
          localTeamId =
              (online::OnlineSession::GetInstance().GetLocalSideSelection() > 0) ? 1 : 0;
        } else {
          for (int t = 0; t < 2; ++t) {
            if (match->GetTeam(t) && match->GetTeam(t)->GetHumanGamerCount() > 0) {
              localTeamId = t;
              break;
            }
          }
        }
        TouchGameplayContext desiredCtx = lastTouchContext;
        if (localTeamId >= 0 && match->GetTeam(localTeamId)) {
          Team* localTeam = match->GetTeam(localTeamId);
          Team* oppTeam = match->GetTeam(1 - localTeamId);
          TeamAIController* tc = localTeam->GetController();
          if (match->IsInSetPiece()) {
            Player* retainer = match->GetBallRetainer();
            TeamAIController* oppTc = oppTeam ? oppTeam->GetController() : nullptr;
            const bool refSaysLocal =
                match->GetReferee() && match->GetReferee()->GetBuffer().active &&
                match->GetReferee()->GetBuffer().teamID == localTeamId;
            const bool localHasSetPiece =
                (tc && tc->GetSetPieceType() != e_SetPiece_None) &&
                (!oppTc || oppTc->GetSetPieceType() == e_SetPiece_None);
            const bool localTakesPiece =
                refSaysLocal || localHasSetPiece || localTeam->HasPossession() ||
                (retainer && retainer->GetTeamID() == localTeamId) ||
                (tc && tc->GetPieceTaker() &&
                 (tc->GetPieceTaker()->GetTeamID() == localTeamId ||
                  localTeam->IsHumanControlled(tc->GetPieceTaker()->GetID())));
            if (localTakesPiece) {
              const e_SetPiece sp = tc ? tc->GetSetPieceType() : e_SetPiece_None;
              if (sp == e_SetPiece_FreeKick) {
                desiredCtx = TouchGameplayContext::SetPieceFreeKick;
              } else if (sp == e_SetPiece_Corner) {
                desiredCtx = TouchGameplayContext::SetPieceCorner;
              } else if (sp == e_SetPiece_Penalty) {
                desiredCtx = TouchGameplayContext::SetPiecePenalty;
              } else {
                desiredCtx = TouchGameplayContext::Attack;
              }
            } else {
              desiredCtx = TouchGameplayContext::Defense;
            }
          } else {
            Player* dp = match->GetDesignatedPossessionPlayer();
            Player* retainer = match->GetBallRetainer();
            bool localGkHasBall = false;
            if (match->GetBall()) {
              const Vector3 ballPos = match->GetBall()->Predict(0);
              std::vector<Player*> localPlayers;
              localTeam->GetActivePlayers(localPlayers);
              for (Player* p : localPlayers) {
                if (p && p->GetFormationEntry().role == e_PlayerRole_GK) {
                  const float gkDist = (ballPos - p->GetPosition()).GetLength();
                  if (p->HasPossession() || retainer == p || gkDist < 2.4f) {
                    localGkHasBall = true;
                  }
                  break;
                }
              }
            }
            const bool localHas =
                localTeam->HasPossession() || localGkHasBall ||
                (retainer && retainer->GetTeamID() == localTeamId);
            const bool oppHas =
                !localGkHasBall && oppTeam &&
                (oppTeam->HasPossession() || (retainer && retainer->GetTeamID() == (1 - localTeamId)));
            const int localTtb = localTeam->GetTimeNeededToGetToBall_ms();
            const int oppTtb = oppTeam ? oppTeam->GetTimeNeededToGetToBall_ms() : 100000;
            const bool clearlyHeadingToLocal =
                !oppHas && (localTtb + 120 < oppTtb || (dp && dp->GetTeamID() == localTeamId));
            if (localHas || clearlyHeadingToLocal) {
              desiredCtx = TouchGameplayContext::Attack;
              looseBallSwitchCooldownUntil_ms = now_ms + 180;
            } else if (oppHas) {
              desiredCtx = TouchGameplayContext::Defense;
              looseBallSwitchCooldownUntil_ms = now_ms + 180;
            } else if (now_ms >= looseBallSwitchCooldownUntil_ms) {
              const int bestTeam = match->GetBestPossessionTeamID();
              if (bestTeam >= 0) {
                desiredCtx = (bestTeam == localTeamId) ? TouchGameplayContext::Attack
                                                       : TouchGameplayContext::Defense;
              }
            }
            if (lastTouchContext == TouchGameplayContext::SetPieceFreeKick ||
                lastTouchContext == TouchGameplayContext::SetPieceCorner ||
                lastTouchContext == TouchGameplayContext::SetPiecePenalty) {
              desiredCtx = TouchGameplayContext::Attack;
            }
          }
        }
        lastTouchContext = desiredCtx;
        uem.SetTouchGameplayContext(desiredCtx);
        touchControls->Show();
        touchControls->UpdateVisuals(match->IsAcademyMode());
      } else {
        touchControls->Hide();
      }
    }
    if (UserEventManager::GetInstance().ConsumeTouchAcademyGkRequested() && match->IsAcademyMode()) {
      match->RequestAcademyGoalkeeperToggle();
    }
    if (UserEventManager::GetInstance().ConsumeTouchPauseRequested()) {
      Properties properties;
      properties.Set("teamID", 0);
      CreatePage((int)e_PageID_Ingame, properties);
      return;
    }
    if (EnvironmentManager::GetInstance().GetTime_ms() >= createdAt_ms + 600) {
      const std::vector<IHIDevice*>& controllers = GetControllers();
      for (IHIDevice* dev : controllers) {
        if (dev && dev->GetDeviceType() == e_HIDeviceType_Gamepad &&
            dev->GetButton(e_ButtonFunction_Start) &&
            !dev->GetPreviousButtonState(e_ButtonFunction_Start)) {
          if (match && match->IsGoalScored()) {
            // Skip goal celebration directly to kick-off on Start button
            match->SetGoalScored(false);
            return;
          }
          Properties properties;
          properties.Set("teamID", 0);
          CreatePage((int)e_PageID_Ingame, properties);
          return;
        }
      }
    }
#ifdef GF_USE_RMLUI
    for (const auto& act : RmlUiManager::GetInstance().PopGameplayHudActions()) {
      if (act.type == RmlUiAction::Type::GameplayToggleGk && match->IsAcademyMode()) {
        match->RequestAcademyGoalkeeperToggle();
      } else if (act.type == RmlUiAction::Type::GameplayPause) {
        Properties properties;
        properties.Set("teamID", 0);
        CreatePage((int)e_PageID_Ingame, properties);
        return;
      }
    }
#endif

    std::string onlineDropReason;
    if (online::OnlineSession::GetInstance().ConsumeOnlineDisconnectPause(onlineDropReason)) {
      match->Pause(true);
      Properties properties;
      properties.Set("teamID", 0);
      properties.SetBool("onlineDisconnected", true);
      properties.Set("onlineNotice", onlineDropReason);
      CreatePage((int)e_PageID_Ingame, properties);
      return;  // CreatePage deletes this page
    }

    const int disconnectedSide = GetMenuTask()->ConsumeControllerDisconnect();
    if (disconnectedSide != 0) {
      Properties properties;
      properties.Set("teamID", disconnectedSide > 0 ? 1 : 0);
      properties.SetBool("controllerDisconnected", true);
      CreatePage((int)e_PageID_Ingame, properties);
      return;  // CreatePage deletes this page
    }
  }

  if (match && !autoQuitTriggered && MenuSmokeControllerDisconnectEnabled() &&
      matchReadyTime_ms != 0 &&
      EnvironmentManager::GetInstance().GetTime_ms() >=
          matchReadyTime_ms + kMenuSmokeQuitDelay_ms) {
    autoQuitTriggered = true;
    printf(DetachSmokeVirtualGamepad() ? "[menu-smoke] Virtual gamepad unplugged during the match\n"
                                       : "[menu-smoke] No virtual gamepad to unplug\n");
  }

  // career_match smoke: once the match is live the Player-mode lock has been
  // set up and checked, so hand the user's side to the CPU. The scripted pad
  // only pushes one way, and a locked footballer who never goes to a loose
  // ball nearest him can keep the ball out of midfield, where the referee ends
  // the half, for the rest of the run.
  if (match && matchReadyTime_ms != 0 &&
      GetConfiguration()->Get("menu_smoke_test_page", "") == "career_match" &&
      EnvironmentManager::GetInstance().GetTime_ms() >= matchReadyTime_ms + 3000) {
    std::vector<SideSelection> sides = GetMenuTask()->GetControllerSetup();
    bool humanSide = false;
    for (auto& side : sides) {
      humanSide = humanSide || side.side != 0;
      side.side = 0;
    }
    if (humanSide) {
      GetMenuTask()->SetControllerSetup(sides);
      match->Pause(true);
      match->UpdateControllerSetup();
      match->Pause(false);
      printf("[menu-smoke] Career match: lock checked, CPU plays on for the user's side\n");
    }
  }

  if (match && online::OnlineSession::GetInstance().IsInOnlineMatch()) {
    std::string emoteMsg;
    if (online::OnlineSession::GetInstance().ConsumePendingEmote(emoteMsg)) {
      match->SpamMessage("[EMOTE] " + emoteMsg, 2600);
    }
  }

  if (match && !autoQuitTriggered && MenuSmokeQuickMatchEnabled() && !MenuSmokeFullMatchEnabled() &&
      matchReadyTime_ms != 0 &&
      EnvironmentManager::GetInstance().GetTime_ms() >=
          matchReadyTime_ms + kMenuSmokeQuitDelay_ms) {
    autoQuitTriggered = true;
    printf("[menu-smoke] Quick Match verification succeeded, quitting test run\n");
    EnvironmentManager::GetInstance().SignalQuit();
  }
}

void GamePage::GoShortReplayPage() {
  CreatePage((int)e_PageID_Replay);
}

void GamePage::GoExtendedReplayPage() {
  const bool skipAutoReplay =
      online::OnlineSession::GetInstance().IsInOnlineMatch() ||
      std::getenv("GF_CAPTURE_DIRECTORY") != nullptr ||
      std::getenv("GF_SMOKE_TEST") != nullptr ||
      MenuSmokeQuickMatchEnabled() ||
      MenuSmokeFullMatchEnabled();
  if (skipAutoReplay) {
    if (match)
      match->Pause(false);
    return;
  }

  this->Exit();

  Properties properties;
  ReplayPage* replayPage = static_cast<ReplayPage*>(
      windowManager->GetPageFactory()->CreatePage((int)e_PageID_Replay, properties, 0));

  int replayHistoryOffset_ms = std::min<int>(match->GetReplaySize_ms(), 6500);
  bool stayInReplay = true;
  replayPage->Autorun(replayHistoryOffset_ms, stayInReplay);

  delete this;
}

void GamePage::GoMatchPhasePage() {
  e_MatchPhase nextPhase = match->GetMatchPhase();

  Properties properties;
  properties.Set("nextphase", (int)nextPhase);
  CreatePage((int)e_PageID_MatchPhase, properties);
}

void GamePage::GoGameOverPage() {
  CreatePage((int)e_PageID_GameOver);
}

void GamePage::OnCreatedMatch() {}

bool GamePage::OpenPauseMenu(int preferredTeamId) {
  if (EnvironmentManager::GetInstance().GetTime_ms() < createdAt_ms + 600) {
    return false;
  }
  int teamID = preferredTeamId;
  if (teamID < 0) {
    int controllerID = 0;
    const std::vector<IHIDevice*>& controllers = GetControllers();
    for (unsigned int c = 0; c < controllers.size(); c++) {
      if (controllers.at(c)->GetDeviceType() == e_HIDeviceType_Keyboard) {
        controllerID = c;
        break;
      }
    }
    teamID = 0;
    const std::vector<SideSelection> sides = GetMenuTask()->GetControllerSetup();
    for (unsigned int s = 0; s < sides.size(); s++) {
      if (sides.at(s).controllerID == (signed int)controllerID) {
        teamID = int(round(sides.at(s).side * 0.5 + 0.5));
        break;
      }
    }
  }
  Properties properties;
  properties.Set("teamID", teamID);
  CreatePage((int)e_PageID_Ingame, properties);
  return true;
}

void GamePage::ProcessWindowingEvent(WindowingEvent* event) {
  if (event->IsEscape()) {
    // Only keyboard ESC may trigger pause/skip during live gameplay; ignore
    // gamepad B/Cancel which is mapped to Cross (Orta) during matches.
    if (!UserEventManager::GetInstance().GetKeyboardState(SDLK_ESCAPE)) {
      event->Ignore();
      return;
    }
    if (Verbose())
      printf("escape!\n");
    if (EnvironmentManager::GetInstance().GetTime_ms() >= createdAt_ms + 600) {
      event->Accept();
      if (match && match->IsGoalScored()) {
        match->SetGoalScored(false);
        return;
      }
      OpenPauseMenu(-1);
    } else {
      event->Ignore();
    }
    return;
  }
  event->Ignore();
}

void GamePage::ProcessKeyboardEvent(KeyboardEvent* event) {
  if (event->GetKeyOnce(SDLK_F10)) {
    telemetryVisible = !telemetryVisible;
#ifdef GF_USE_RMLUI
    if (telemetryVisible) {
      UpdateTelemetryOverlay();
    } else {
      RmlUiManager::GetInstance().SetTelemetryState(false, {});
    }
#else
    if (telemetryFrame) {
      if (telemetryVisible) {
        telemetryFrame->Show();
        UpdateTelemetryOverlay();
      } else {
        telemetryFrame->Hide();
      }
    }
#endif
    return;
  }

  if (event->GetKeyOnce(SDLK_TAB)) {
    if (match)
      match->ToggleStatsOverlay();
    return;
  }

  if (event->GetKeyOnce(SDLK_K)) {
    if (match && match->IsAcademyMode()) {
      match->RequestAcademyGoalkeeperToggle();
      return;
    }
  }

  // Online Quick Emotes (1..4) relayed via Cloudflare Worker WebSocket
  if (match && online::OnlineSession::GetInstance().IsInOnlineMatch()) {
    int emoteId = 0;
    if (event->GetKeyOnce(SDLK_1))
      emoteId = 1;
    else if (event->GetKeyOnce(SDLK_2))
      emoteId = 2;
    else if (event->GetKeyOnce(SDLK_3))
      emoteId = 3;
    else if (event->GetKeyOnce(SDLK_4))
      emoteId = 4;
    if (emoteId > 0) {
      static const char* kEmoteLabels[4] = {"Great Goal!", "Nice Save!", "Unlucky!", "Good Game!"};
      online::OnlineSession::GetInstance().SendEmote(emoteId);
      match->SpamMessage(std::string("[YOU] ") + kEmoteLabels[emoteId - 1], 2000);
      return;
    }
  }

  // PES 2013 live Attack/Defense tactical mentality switch ('[' / ']')
  if (event->GetKeyOnce(SDLK_LEFTBRACKET) || event->GetKeyOnce(SDLK_RIGHTBRACKET)) {
    if (match && !match->GetPause()) {
      const int delta = event->GetKeyOnce(SDLK_RIGHTBRACKET) ? 1 : -1;
      for (int t = 0; t < 2; ++t) {
        Team* tm = match->GetTeam(t);
        if (tm && tm->GetHumanGamerCount() > 0 && tm->GetController()) {
          tm->GetController()->AdjustMentality(delta);
          const int lvl = tm->GetController()->GetMentalityLevel();
          static const char* kMentalityLabels[5] = {
              "DEFENSE -- (Park the Bus)", "DEFENSE -", "BALANCED", "ATTACK +",
              "ALL-OUT ATTACK ++"};
          match->SpamMessage(std::string("[TACTIC] ") + kMentalityLabels[lvl + 2], 1800);
          break;
        }
      }
      return;
    }
  }

  if (event->GetKeyOnce(SDLK_ESCAPE)) {
    if (EnvironmentManager::GetInstance().GetTime_ms() >= createdAt_ms + 600) {
      event->Accept();
      OpenPauseMenu(-1);
    } else {
      event->Ignore();
    }
    return;
  }

  event->Ignore();
}

void GamePage::ProcessJoystickEvent(JoystickEvent* event) {
  // oof, the problem is that we are using a GUI joystick event to find out what ingame HID
  // controller pressed <start>. I think we need a new system in which the game doesn't use its own
  // input system, but uses the GUI one. for now, this hax will have to do

  const std::vector<IHIDevice*>& controllers = GetControllers();
  for (unsigned int c = 0; c < controllers.size(); c++) {
    if (controllers.at(c)->GetDeviceType() == e_HIDeviceType_Gamepad) {
      HIDGamepad* gamepad = static_cast<HIDGamepad*>(controllers.at(c));
      int joyID =
          gamepad->GetGamepadID();  // these should be the same IDs the GUI system uses as joyID

      if (event->GetButton(joyID, gamepad->GetControllerMapping(
                                      gamepad->GetFunctionMapping(e_ButtonFunction_Start)))) {
        if (EnvironmentManager::GetInstance().GetTime_ms() < createdAt_ms + 600) {
          event->Ignore();
          return;
        }
        if (Verbose())
          printf("controller index %i, gamepad/joy ID %i pressed start\n", c, joyID);

        // check which team this controller belongs to
        int teamID = 0;
        const std::vector<SideSelection> sides = GetMenuTask()->GetControllerSetup();
        for (unsigned int s = 0; s < sides.size(); s++) {
          if (sides.at(s).controllerID == (signed int)c) {
            teamID = int(round(sides.at(s).side * 0.5 + 0.5));
            break;
          }
        }

        if (Verbose())
          printf("team belonging to this controller seems to be %i\n", teamID);

        Properties properties;
        properties.Set("teamID", teamID);
        CreatePage((int)e_PageID_Ingame, properties);
        return;
      }
    }
  }

  event->Ignore();
}
