#include "teamselect.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>

#include "../../main.hpp"
#include "../../online/online_session.hpp"
#include "../menuscene.hpp"
#include "../pagefactory.hpp"
#include "../pes13_ui.hpp"
#include "utils/database.hpp"
#include "utils/localization.hpp"

using namespace blunted;

namespace {

constexpr unsigned long kMenuSmokeAdvanceDelay_ms = 250;
constexpr int kVisibleStripTiles = 8;

bool MenuSmokeQuickMatchEnabled() {
  return GetConfiguration()->GetBool("menu_smoke_test_quick_match", false);
}

bool MenuSmokeFullMatchEnabled() {
  return GetConfiguration()->GetBool("menu_smoke_test_full_match", false);
}

bool MenuSmokeAutoQuickMatchEnabled() {
  return MenuSmokeQuickMatchEnabled() || MenuSmokeFullMatchEnabled();
}

}  // namespace

TeamSelectPage::TeamSelectPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData)
    : Gui2Page(windowManager, pageData),
      autoAdvanceTime_ms(EnvironmentManager::GetInstance().GetTime_ms()),
      autoAdvanceStage(0) {
  isSelectable = true;
  onlineFlow = pageData.properties->GetBool("isOnline");

  LoadLeagues();
  // Default Home = Süper Lig (id=5 if available), Away = Premier League (id=1 if available)
  for (int i = 0; i < static_cast<int>(leagues.size()); ++i) {
    if (leagues[i].id == "5")
      leagueIdx[0] = i;
    if (leagues[i].id == "1")
      leagueIdx[1] = i;
  }
  LoadTeamsForSide(0);
  LoadTeamsForSide(1);

  if (onlineFlow) {
    auto& sess = online::OnlineSession::GetInstance();
    const auto rm = sess.GetCurrentRoom();
    SelectTeamByDbId(0, rm.hostTeamId);
    SelectTeamByDbId(1, rm.guestTeamId);
    myOnlineSide = sess.IsHost() ? 0 : 1;
    stage = (myOnlineSide == 1) ? 2 : 0;
    localTeamConfirmed = (myOnlineSide == 0) ? rm.hostTeamReady : rm.guestTeamReady;
    lastOnlineStateVer = sess.GetStateVersion();
    lastOnlinePoll_ms = EnvironmentManager::GetInstance().GetTime_ms();
    lastTeamSync_ms = lastOnlinePoll_ms;
  }

  canvas = new Gui2Image(windowManager, "image_pes13_teamselect", 0, 0, 100, 100);
  this->AddView(canvas);
  canvas->Show();

  SetActiveController(-1, true);
  this->SetFocus();
  this->Show();
  RenderCanvas();
}

TeamSelectPage::~TeamSelectPage() {
  if (std::shared_ptr<MenuTask> menuTask = GetMenuTask()) {
    menuTask->SetActiveJoystickID(0);
    menuTask->EnableKeyboard();
  }
}

void TeamSelectPage::LoadLeagues() {
  leagues.clear();
  auto result = GetDB()->Query(
      "SELECT l.id, l.name, l.logo_url, "
      "(SELECT COUNT(*) FROM teams t WHERE t.league_id = l.id) "
      "FROM leagues l ORDER BY l.id");
  for (unsigned int r = 0; r < result->data.size(); ++r) {
    EntryItem e;
    e.id = result->data[r][0];
    e.name = result->data[r][1];
    e.logoPath = pes13::ResolveDbImage(result->data[r][2]);
    e.teamCount = atoi(result->data[r][3].c_str());
    leagues.push_back(e);
  }
  if (leagues.empty()) {
    leagues.push_back({"", TR("teamselect_none_comp"), "media/menu/league.png", 0});
  }
}

void TeamSelectPage::LoadTeamsForSide(int side) {
  teams[side].clear();
  if (leagueIdx[side] < 0 || leagueIdx[side] >= static_cast<int>(leagues.size()) ||
      leagues[leagueIdx[side]].id.empty()) {
    teams[side].push_back({"", TR("teamselect_none_team"), "media/menu/league.png", 0});
    teamIdx[side] = 0;
    return;
  }

  const std::string& lgId = leagues[leagueIdx[side]].id;
  auto result = GetDB()->Query(
      "SELECT id, name, logo_url FROM teams WHERE league_id = " + lgId + " ORDER BY name");
  for (unsigned int r = 0; r < result->data.size(); ++r) {
    EntryItem e;
    e.id = result->data[r][0];
    e.name = result->data[r][1];
    e.logoPath = pes13::ResolveDbImage(result->data[r][2]);
    teams[side].push_back(e);
  }
  if (teams[side].empty()) {
    teams[side].push_back({"", TR("teamselect_none_team"), "media/menu/league.png", 0});
  }
  teamIdx[side] = std::clamp(teamIdx[side], 0, static_cast<int>(teams[side].size()) - 1);
  if (side == 1 && teams[1].size() > 1 && !teams[0].empty() &&
      teams[1][teamIdx[1]].id == teams[0][teamIdx[0]].id) {
    teamIdx[1] = (teamIdx[1] + 1) % static_cast<int>(teams[1].size());
  }
}

void TeamSelectPage::SelectTeamByDbId(int side, int dbTeamId) {
  if (side < 0 || side > 1 || dbTeamId <= 0)
    return;
  auto res = GetDB()->Query(
      "SELECT league_id FROM teams WHERE id = " + std::to_string(dbTeamId) + " LIMIT 1");
  if (!res->data.empty()) {
    const std::string wantLeague = res->data[0][0];
    for (int li = 0; li < static_cast<int>(leagues.size()); ++li) {
      if (leagues[li].id == wantLeague) {
        if (leagueIdx[side] != li) {
          leagueIdx[side] = li;
          LoadTeamsForSide(side);
        }
        break;
      }
    }
  }
  const std::string target = std::to_string(dbTeamId);
  for (int ti = 0; ti < static_cast<int>(teams[side].size()); ++ti) {
    if (teams[side][ti].id == target) {
      teamIdx[side] = ti;
      break;
    }
  }
}

int TeamSelectPage::CurrentTeamDbId(int side) const {
  if (side < 0 || side > 1 || teams[side].empty())
    return 0;
  const int idx = std::clamp(teamIdx[side], 0, static_cast<int>(teams[side].size()) - 1);
  return std::atoi(teams[side][idx].id.c_str());
}

void TeamSelectPage::MoveStripSelection(int delta) {
  if (onlineFlow) {
    const bool pickingTeam = (stage == 1 || stage == 3);
    stage = (myOnlineSide == 1) ? (pickingTeam ? 3 : 2) : (pickingTeam ? 1 : 0);
  }
  const int side = (stage >= 2) ? 1 : 0;
  const bool pickingTeam = (stage == 1 || stage == 3);
  const auto& list = pickingTeam ? teams[side] : leagues;
  const int n = static_cast<int>(list.size());
  if (n <= 0)
    return;

  if (pickingTeam) {
    teamIdx[side] = ((teamIdx[side] + delta) % n + n) % n;
  } else {
    leagueIdx[side] = ((leagueIdx[side] + delta) % n + n) % n;
    teamIdx[side] = 0;
    LoadTeamsForSide(side);
  }
  if (onlineFlow) {
    const int pickedId = CurrentTeamDbId(myOnlineSide);
    if (localTeamConfirmed) {
      localTeamConfirmed = false;
      teamSyncDirty = false;
      online::OnlineSession::GetInstance().SetTeamReadyAsync(pickedId, false);
    } else if (pickedId > 0) {
      teamSyncDirty = true;
      lastTeamSync_ms = EnvironmentManager::GetInstance().GetTime_ms();
    }
  }
  windowManager->PlayHoverSound();
  needsRedraw = true;
}

void TeamSelectPage::ConfirmStage() {
  windowManager->PlayClickSound();
  if (onlineFlow) {
    if (stage == 0 || stage == 2) {
      stage = (myOnlineSide == 1) ? 3 : 1;
      teamSyncDirty = true;
      lastTeamSync_ms = EnvironmentManager::GetInstance().GetTime_ms();
      needsRedraw = true;
      return;
    }
    const int pickedId = CurrentTeamDbId(myOnlineSide);
    auto& sess = online::OnlineSession::GetInstance();
    if (sess.GetCurrentRoom().status == "in_match") {
      if (pickedId > 0)
        sess.UpdateMyTeamAsync(pickedId);
      GoOptionsMenu();
      return;
    }
    localTeamConfirmed = true;
    teamSyncDirty = false;
    sess.SetTeamReadyAsync(pickedId, true);
    needsRedraw = true;
    return;
  }

  if (stage == 0) {
    LoadTeamsForSide(0);
    stage = 1;
    needsRedraw = true;
  } else if (stage == 1) {
    stage = 2;
    SetActiveController(1, true);
    needsRedraw = true;
  } else if (stage == 2) {
    LoadTeamsForSide(1);
    stage = 3;
    needsRedraw = true;
  } else {
    GoOptionsMenu();
  }
}

void TeamSelectPage::RenderCanvas() {
  const unsigned long now_ms = EnvironmentManager::GetInstance().GetTime_ms();
  lastEqTick_ms = now_ms;
  needsRedraw = false;

  TTF_Font* font = windowManager->GetStyle()->GetFont(e_TextType_Default);
  std::string trackTitle = "Rio Stadium Groove";
  if (GetGameTask() && GetGameTask()->GetMenuScene())
    trackTitle = GetGameTask()->GetMenuScene()->GetCurrentTrackTitle();

  const int activeSide = (stage >= 2) ? 1 : 0;
  const bool activePickingTeam = (stage == 1 || stage == 3);
  const auto& activeList = activePickingTeam ? teams[activeSide] : leagues;
  const int activeSel = activePickingTeam ? teamIdx[activeSide] : leagueIdx[activeSide];
  const int totalItems = static_cast<int>(activeList.size());
  const int maxScroll = std::max(0, totalItems - kVisibleStripTiles);
  if (activeSel < stripScrollOffset)
    stripScrollOffset = activeSel;
  if (activeSel >= stripScrollOffset + kVisibleStripTiles)
    stripScrollOffset = activeSel - kVisibleStripTiles + 1;
  stripScrollOffset = std::clamp(stripScrollOffset, 0, maxScroll);

  pes13::DrawOnImage(canvas, [&](SDL_Surface* dst) {
    const int W = dst->w;
    const int H = dst->h;
    pes13::ClearSurface(dst, 6, 12, 24, 255);
    pes13::BlitImage(dst, "media/menu/backgrounds/stadium01.png", {0, 0, W, H}, false, 255);
    pes13::DrawTopLeftMusicPill(dst, font, trackTitle, now_ms, hoveredMusicPill, musicPillHitPx);

    // Top-right current step indicator
    const std::string stepLabel =
        activePickingTeam ? TR("pes13_select_team") : TR("pes13_select_league");
    pes13::DrawBevelPill(dst,
                         {static_cast<int>(W * 0.72f), static_cast<int>(H * 0.032f),
                          static_cast<int>(W * 0.245f), static_cast<int>(H * 0.050f)},
                         {34, 48, 72, 220}, {12, 18, 30, 235}, {0, 198, 255, 225}, 1);
    pes13::DrawTextUTF8(dst, font, stepLabel, static_cast<int>(W * 0.842f),
                        static_cast<int>(H * 0.038f), std::max(12, static_cast<int>(H * 0.028f)),
                        {228, 242, 255, 255}, static_cast<int>(W * 0.22f), true, true);

    // Two center dark-charcoal cards (İÇ SAHA left, DEPLASMAN right)
    const float cardXs[2] = {0.205f, 0.515f};
    const float cardWFrac = 0.280f;
    const int cardY = static_cast<int>(H * 0.145f);
    const int cardH = static_cast<int>(H * 0.555f);

    const online::OnlineRoom onlineRoom =
        onlineFlow ? online::OnlineSession::GetInstance().GetCurrentRoom() : online::OnlineRoom{};

    for (int side = 0; side < 2; ++side) {
      const int cx = static_cast<int>(W * cardXs[side]);
      const int cw = static_cast<int>(W * cardWFrac);
      const bool isSideActive = onlineFlow ? (side == myOnlineSide) : (side == activeSide);
      const bool showingTeam =
          onlineFlow ? ((side != myOnlineSide) ? true : activePickingTeam)
                     : ((side == 0) ? (stage >= 1) : (stage >= 3));

      const EntryItem& lg =
          leagues[std::clamp(leagueIdx[side], 0, static_cast<int>(leagues.size()) - 1)];
      const EntryItem& tm =
          teams[side][std::clamp(teamIdx[side], 0, static_cast<int>(teams[side].size()) - 1)];
      const EntryItem& shown = showingTeam ? tm : lg;

      // Dark charcoal body matching Screenshot 2
      pes13::FillRectAlpha(dst, {cx, cardY, cw, cardH}, 28, 30, 34, isSideActive ? 236 : 210);
      pes13::DrawRectBorder(dst, {cx, cardY, cw, cardH}, isSideActive ? 2 : 1,
                            isSideActive ? 140 : 62, isSideActive ? 210 : 68,
                            isSideActive ? 255 : 78, 240);

      // Perforated top header bar
      const int hdrH = std::max(28, static_cast<int>(cardH * 0.115f));
      pes13::DrawGradientV(dst, {cx + 1, cardY + 1, cw - 2, hdrH}, {54, 58, 66, 250},
                           {28, 30, 35, 250});
      pes13::DrawDotPattern(dst, {cx + 2, cardY + 2, cw - 4, hdrH - 4}, 6, 1, 86, 92, 102, 70);
      pes13::BlitImage(dst, lg.logoPath, {cx + 12, cardY + 5, hdrH - 10, hdrH - 10}, true, 255);
      pes13::DrawTextUTF8(dst, font, shown.name, cx + hdrH + 10, cardY + 7,
                          std::max(13, hdrH - 15), {248, 250, 255, 255}, cw - hdrH - 22, false,
                          true);

      // Sub-banner: İÇ SAHA / DEPLASMAN
      const int subY = cardY + hdrH + 2;
      const int subH = std::max(20, static_cast<int>(cardH * 0.082f));
      pes13::FillRectAlpha(dst, {cx + 1, subY, cw - 2, subH}, 20, 22, 26, 245);
      pes13::DrawTextUTF8(dst, font, TR(side == 0 ? "pes13_home_tag" : "pes13_away_tag"),
                          cx + (side == 0 ? 14 : cw - 120), subY + 4, std::max(11, subH - 9),
                          side == 0 ? SDL_Color{255, 210, 64, 255}
                                    : SDL_Color{225, 232, 242, 255},
                          cw - 24, false, true);

      // Large crisp square crest showcase
      const int boxSz = std::min(static_cast<int>(cw * 0.56f), static_cast<int>(cardH * 0.45f));
      const int boxX = cx + (cw - boxSz) / 2;
      const int boxY = subY + subH + static_cast<int>(cardH * 0.045f);
      if (showingTeam) {
        pes13::DrawBevelPill(dst, {boxX, boxY, boxSz, boxSz}, {14, 28, 52, 245}, {8, 16, 30, 250},
                             {88, 158, 228, 220}, 2);
      } else {
        pes13::FillRectAlpha(dst, {boxX, boxY, boxSz, boxSz}, 244, 246, 250, 255);
        pes13::DrawRectBorder(dst, {boxX, boxY, boxSz, boxSz}, 2, 190, 200, 215, 255);
      }
      const int pad = std::max(6, boxSz / 11);
      pes13::BlitImage(dst, shown.logoPath,
                       {boxX + pad, boxY + pad, boxSz - 2 * pad, boxSz - 2 * pad}, true, 255);

      // Club count / League subtitle line
      const int infoY = boxY + boxSz + static_cast<int>(cardH * 0.045f);
      pes13::FillRectAlpha(dst, {cx + 10, infoY - 4, cw - 20, 1}, 75, 80, 92, 180);
      const std::string infoText =
          showingTeam ? lg.name : TRF("pes13_clubs_count", {std::to_string(lg.teamCount)});
      pes13::DrawTextUTF8(dst, font, infoText, cx + cw / 2, infoY + 2,
                          std::max(12, static_cast<int>(cardH * 0.055f)),
                          {235, 240, 248, 255}, cw - 24, true, true);

      // Bottom Kulüp / Lig toggle buttons inside card
      const int pillY = cardY + cardH - static_cast<int>(cardH * 0.145f);
      const int pillH = std::max(22, static_cast<int>(cardH * 0.105f));
      const int pillW = (cw - 30) / 2;
      const bool clubPillActive = isSideActive && activePickingTeam;
      const bool leaguePillActive = isSideActive && !activePickingTeam;
      pes13::DrawBevelPill(
          dst, {cx + 10, pillY, pillW, pillH},
          clubPillActive ? SDL_Color{28, 108, 198, 240} : SDL_Color{40, 44, 52, 235},
          clubPillActive ? SDL_Color{14, 56, 114, 245} : SDL_Color{22, 24, 28, 240},
          clubPillActive ? SDL_Color{0, 212, 255, 255} : SDL_Color{76, 82, 94, 220}, 1);
      pes13::DrawTextUTF8(dst, font, TR("pes13_club_tab"), cx + 10 + pillW / 2, pillY + 4,
                          std::max(11, pillH - 9), {242, 248, 255, 255}, pillW - 8, true, true);

      pes13::DrawBevelPill(
          dst, {cx + 20 + pillW, pillY, pillW, pillH},
          leaguePillActive ? SDL_Color{28, 108, 198, 240} : SDL_Color{40, 44, 52, 235},
          leaguePillActive ? SDL_Color{14, 56, 114, 245} : SDL_Color{22, 24, 28, 240},
          leaguePillActive ? SDL_Color{0, 212, 255, 255} : SDL_Color{76, 82, 94, 220}, 1);
      pes13::DrawTextUTF8(dst, font, TR("pes13_league_tab"), cx + 20 + pillW + pillW / 2,
                          pillY + 4, std::max(11, pillH - 9), {242, 248, 255, 255}, pillW - 8,
                          true, true);

      if (onlineFlow) {
        const bool cardReady = (side == 0) ? onlineRoom.hostTeamReady : onlineRoom.guestTeamReady;
        const std::string pcTag = (side == 0) ? "1. PC" : "2. PC";
        const std::string statusTxt =
            pcTag + (side == myOnlineSide ? " (SEN): " : " (RAKIP): ") +
            (cardReady ? "HAZIR" : "SECIYOR...");
        const SDL_Rect rPill{cx + 10, cardY + cardH + 6, cw - 20, 24};
        pes13::DrawBevelPill(
            dst, rPill,
            cardReady ? SDL_Color{22, 128, 72, 242} : SDL_Color{20, 44, 82, 232},
            cardReady ? SDL_Color{12, 72, 40, 248} : SDL_Color{10, 22, 46, 238},
            cardReady ? SDL_Color{95, 245, 155, 255} : SDL_Color{0, 198, 255, 220}, 1);
        pes13::DrawTextUTF8(dst, font, statusTxt, rPill.x + rPill.w / 2, rPill.y + 3, 14,
                            cardReady ? SDL_Color{225, 255, 236, 255}
                                      : SDL_Color{185, 228, 255, 245},
                            rPill.w - 14, true, true);
      } else if (!isSideActive) {
        pes13::FillRectAlpha(dst, {cx, cardY, cw, cardH}, 8, 10, 14, 105);
      }
    }

    if (onlineFlow) {
      const bool peerReady =
          (myOnlineSide == 0) ? onlineRoom.guestTeamReady : onlineRoom.hostTeamReady;
      const std::string waitTxt =
          (localTeamConfirmed && !peerReady)
              ? "Takiminiz onaylandi! Rakibin takimini secmesi bekleniyor..."
              : "Kendi takiminizi secip ENTER ile onaylayin (iki taraf da onaylayinca devam edilir)";
      pes13::DrawBevelPill(
          dst,
          {static_cast<int>(W * 0.14f), static_cast<int>(H * 0.092f),
           static_cast<int>(W * 0.72f), static_cast<int>(H * 0.042f)},
          localTeamConfirmed ? SDL_Color{24, 108, 62, 235} : SDL_Color{14, 38, 74, 230},
          localTeamConfirmed ? SDL_Color{12, 58, 34, 242} : SDL_Color{8, 20, 44, 238},
          localTeamConfirmed ? SDL_Color{110, 245, 165, 250} : SDL_Color{255, 212, 52, 240}, 1);
      pes13::DrawTextUTF8(dst, font, waitTxt, W / 2, static_cast<int>(H * 0.099f),
                          std::max(11, static_cast<int>(H * 0.022f)),
                          {245, 252, 255, 255}, static_cast<int>(W * 0.69f), true, true);
    }

    // Bottom horizontal square logo strip (matches Screenshot 2)
    const int stripY = static_cast<int>(H * 0.745f);
    const int stripH = static_cast<int>(H * 0.175f);
    pes13::FillRectAlpha(dst, {0, stripY - 6, W, H - (stripY - 6)}, 4, 8, 16, 200);

    const int visibleCount = std::min(kVisibleStripTiles, totalItems);
    const int tileSz = std::min(stripH - 12, static_cast<int>((W * 0.90f) / kVisibleStripTiles) - 12);
    const int gap = std::max(10, static_cast<int>(W * 0.014f));
    const int totalStripW = visibleCount * tileSz + std::max(0, visibleCount - 1) * gap;
    const int startX = (W - totalStripW) / 2;

    for (int vis = 0; vis < visibleCount; ++vis) {
      const int idx = stripScrollOffset + vis;
      const int tx = startX + vis * (tileSz + gap);
      const int ty = stripY + (stripH - tileSz) / 2;
      const bool sel = (idx == activeSel);
      const bool hov = (idx == hoveredStripSlot);

      if (sel) {
        pes13::FillRectAlpha(dst, {tx - 4, ty - 4, tileSz + 8, tileSz + 8}, 0, 198, 255, 215);
      } else if (hov) {
        pes13::FillRectAlpha(dst, {tx - 3, ty - 3, tileSz + 6, tileSz + 6}, 140, 215, 255, 165);
      }

      if (activePickingTeam) {
        pes13::FillRectAlpha(dst, {tx, ty, tileSz, tileSz}, sel ? 20 : 12, sel ? 38 : 22,
                             sel ? 68 : 42, 245);
        pes13::DrawRectBorder(dst, {tx, ty, tileSz, tileSz}, sel ? 2 : 1, sel ? 255 : 70,
                              sel ? 255 : 95, sel ? 255 : 130, 240);
      } else {
        pes13::FillRectAlpha(dst, {tx, ty, tileSz, tileSz}, sel ? 248 : 210, sel ? 250 : 214,
                             sel ? 252 : 220, sel ? 255 : 220);
        pes13::DrawRectBorder(dst, {tx, ty, tileSz, tileSz}, sel ? 2 : 1, 255, 255, 255, 250);
      }
      const int pad = std::max(5, tileSz / 12);
      pes13::BlitImage(dst, activeList[idx].logoPath,
                       {tx + pad, ty + pad, tileSz - 2 * pad, tileSz - 2 * pad}, true,
                       sel ? 255 : (hov ? 240 : 185));
    }

    // Pagination dots at very bottom center
    if (totalItems > 1) {
      const int dotGap = 14;
      const int dotsW = (totalItems - 1) * dotGap;
      const int dStartX = (W - dotsW) / 2;
      const int dY = static_cast<int>(H * 0.955f);
      for (int i = 0; i < totalItems; ++i) {
        const bool sel = (i == activeSel);
        pes13::DrawCircleFilled(dst, dStartX + i * dotGap, dY, sel ? 4 : 3,
                                sel ? SDL_Color{255, 255, 255, 255} : SDL_Color{90, 98, 114, 210});
      }
    }
  });
}

void TeamSelectPage::Process() {
  Gui2Page::Process();

  if (MenuSmokeAutoQuickMatchEnabled()) {
    if (EnvironmentManager::GetInstance().GetTime_ms() >=
        autoAdvanceTime_ms + kMenuSmokeAdvanceDelay_ms) {
      if (autoAdvanceStage == 0) {
        stage = 2;
        autoAdvanceStage = 1;
        autoAdvanceTime_ms = EnvironmentManager::GetInstance().GetTime_ms();
        needsRedraw = true;
        return;
      }
      if (autoAdvanceStage == 1) {
        autoAdvanceStage = 2;
        GoOptionsMenu();
        return;
      }
    }
  }

  const pes13::MouseState mouse = pes13::PollMouse(windowManager, prevMouseDown);
  const bool nowHoverMusic = pes13::HitRect(mouse, 3.2f, 3.2f, 25.5f, 5.0f);
  if (nowHoverMusic != hoveredMusicPill) {
    hoveredMusicPill = nowHoverMusic;
    needsRedraw = true;
    if (nowHoverMusic)
      windowManager->PlayHoverSound();
  }
  if (mouse.clicked && nowHoverMusic) {
    windowManager->PlayClickSound();
    if (GetGameTask() && GetGameTask()->GetMenuScene())
      GetGameTask()->GetMenuScene()->NextTrack();
    needsRedraw = true;
    return;
  }

  // Hit test bottom horizontal strip tiles in pixel coordinates
  const int activeSide = (stage >= 2) ? 1 : 0;
  const bool activePickingTeam = (stage == 1 || stage == 3);
  const auto& activeList = activePickingTeam ? teams[activeSide] : leagues;
  const int totalItems = static_cast<int>(activeList.size());
  const int visibleCount = std::min(kVisibleStripTiles, totalItems);

  int newHoverTile = -1;
  if (mouse.inBounds && visibleCount > 0 && mouse.y >= 74.0f && mouse.y <= 93.0f) {
    const float tileSpan = 90.0f / static_cast<float>(kVisibleStripTiles);
    const float totalW = visibleCount * tileSpan;
    const float startX = 50.0f - totalW * 0.5f;
    if (mouse.x >= startX && mouse.x <= startX + totalW) {
      const int vis = static_cast<int>((mouse.x - startX) / tileSpan);
      if (vis >= 0 && vis < visibleCount)
        newHoverTile = stripScrollOffset + vis;
    }
  }
  if (newHoverTile != hoveredStripSlot) {
    hoveredStripSlot = newHoverTile;
    if (hoveredStripSlot >= 0) {
      windowManager->PlayHoverSound();
    }
    needsRedraw = true;
  }

  if (mouse.clicked) {
    if (newHoverTile >= 0) {
      if (activePickingTeam) {
        teamIdx[activeSide] = newHoverTile;
      } else {
        leagueIdx[activeSide] = newHoverTile;
        teamIdx[activeSide] = 0;
        LoadTeamsForSide(activeSide);
      }
      ConfirmStage();
      return;
    }

    // Click inside Home card (x 20.5..48.5, y 14.5..70) or Away card (x 51.5..79.5)
    for (int side = 0; side < 2; ++side) {
      if (onlineFlow && side != myOnlineSide)
        continue;
      const float cx = (side == 0) ? 20.5f : 51.5f;
      if (pes13::HitRect(mouse, cx, 14.5f, 28.0f, 55.5f)) {
        // Check if clicking the [Lig] right-side pill vs [Kulüp] left-side pill
        const bool clickRightPill = (mouse.x >= cx + 14.0f && mouse.y >= 61.0f);
        if (side == 0) {
          stage = clickRightPill ? 0 : 1;
        } else {
          stage = clickRightPill ? 2 : 3;
          if (!onlineFlow)
            SetActiveController(1, true);
        }
        if (onlineFlow && localTeamConfirmed) {
          localTeamConfirmed = false;
          online::OnlineSession::GetInstance().SetTeamReadyAsync(CurrentTeamDbId(myOnlineSide),
                                                                 false);
        }
        windowManager->PlayClickSound();
        needsRedraw = true;
        return;
      }
    }
  }

  const unsigned long now_ms = EnvironmentManager::GetInstance().GetTime_ms();
  if (onlineFlow) {
    auto& sess = online::OnlineSession::GetInstance();
    if (teamSyncDirty && now_ms >= lastTeamSync_ms + 350) {
      teamSyncDirty = false;
      const int pickedId = CurrentTeamDbId(myOnlineSide);
      if (pickedId > 0) {
        sess.UpdateMyTeamAsync(pickedId);
      }
    }
    if (now_ms >= lastOnlinePoll_ms + 1000) {
      lastOnlinePoll_ms = now_ms;
      sess.PollCurrentRoomAsync();
    }
    const auto rm = sess.GetCurrentRoom();
    if (rm.roomId.empty()) {
      GoBack();
      return;
    }
    if (rm.status == "match_options" || rm.status == "in_match") {
      SelectTeamByDbId(0, rm.hostTeamId);
      SelectTeamByDbId(1, rm.guestTeamId);
      GoOptionsMenu();
      return;
    }
    const uint64_t ver = sess.GetStateVersion();
    if (ver != lastOnlineStateVer) {
      lastOnlineStateVer = ver;
      const int oppSide = 1 - myOnlineSide;
      const int oppTeamDbId = (oppSide == 0) ? rm.hostTeamId : rm.guestTeamId;
      if (oppTeamDbId > 0) {
        SelectTeamByDbId(oppSide, oppTeamDbId);
      }
      needsRedraw = true;
    }
  }
  if (needsRedraw || now_ms >= lastEqTick_ms + 150) {
    RenderCanvas();
  }
}

void TeamSelectPage::GoOptionsMenu() {
  const std::string id1 =
      (!teams[0].empty() && teamIdx[0] < static_cast<int>(teams[0].size()))
          ? teams[0][teamIdx[0]].id
          : "";
  const std::string id2 =
      (!teams[1].empty() && teamIdx[1] < static_cast<int>(teams[1].size()))
          ? teams[1][teamIdx[1]].id
          : "";
  if (id1.empty() || id2.empty())
    return;

  GetMenuTask()->SetTeamIDs(id1, id2);
  if (MenuSmokeAutoQuickMatchEnabled()) {
    printf("[menu-smoke] Selected fixture: team %s vs team %s\n", id1.c_str(), id2.c_str());
  }

  if (onlineFlow) {
    const auto rm = online::OnlineSession::GetInstance().GetCurrentRoom();
    if (rm.status != "match_options" && rm.status != "in_match") {
      online::OnlineSession::GetInstance().UpdateMyTeamAsync(CurrentTeamDbId(myOnlineSide));
    }
  }

  this->Exit();
  Properties properties;
  properties.SetBool("isOnline", onlineFlow);
  windowManager->GetPageFactory()->CreatePage((int)e_PageID_MatchOptions, properties, 0);
  delete this;
}

void TeamSelectPage::StepBack() {
  windowManager->PlayClickSound();
  if (onlineFlow) {
    if (localTeamConfirmed) {
      localTeamConfirmed = false;
      online::OnlineSession::GetInstance().SetTeamReadyAsync(CurrentTeamDbId(myOnlineSide), false);
      needsRedraw = true;
      return;
    }
    if (stage == 1 || stage == 3) {
      stage -= 1;
      needsRedraw = true;
      return;
    }
    GoBack();
    return;
  }
  if (stage > 0) {
    stage--;
    if (stage < 2)
      SetActiveController(-1, true);
    needsRedraw = true;
  } else {
    GoBack();
  }
}

void TeamSelectPage::ProcessKeyboardEvent(KeyboardEvent* event) {
  if (event->GetKeyOnce(SDLK_m)) {
    windowManager->PlayClickSound();
    if (GetGameTask() && GetGameTask()->GetMenuScene())
      GetGameTask()->GetMenuScene()->NextTrack();
    needsRedraw = true;
    event->Accept();
    return;
  }
  event->Ignore();
}

void TeamSelectPage::ProcessWindowingEvent(WindowingEvent* event) {
  if (event->IsTabNext() || event->IsTabPrev()) {
    MoveStripSelection(event->IsTabNext() ? 1 : -1);
    event->Accept();
    return;
  }
  const Vector3 dir = event->GetDirection();
  if (fabs(dir.coords[0]) > 0.5f) {
    MoveStripSelection(dir.coords[0] > 0.5f ? 1 : -1);
    event->Accept();
    return;
  }
  if (fabs(dir.coords[1]) > 0.5f) {
    // Up/Down toggles between League and Club tab for the active side
    if (stage == 0 || stage == 2)
      stage += 1;
    else if (stage == 1 || stage == 3)
      stage -= 1;
    if (onlineFlow && localTeamConfirmed) {
      localTeamConfirmed = false;
      online::OnlineSession::GetInstance().SetTeamReadyAsync(CurrentTeamDbId(myOnlineSide), false);
    }
    windowManager->PlayHoverSound();
    needsRedraw = true;
    event->Accept();
    return;
  }
  if (event->IsActivate()) {
    ConfirmStage();
    event->Accept();
    return;
  }
  if (event->IsEscape()) {
    StepBack();
    event->Accept();
    return;
  }
  event->Ignore();
}
