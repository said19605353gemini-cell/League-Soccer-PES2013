#include "teamselect.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <filesystem>

#include "../../main.hpp"
#include "gametask.hpp"
#include "../../online/online_session.hpp"
#include "../menuscene.hpp"
#include "../pagefactory.hpp"
#include "../pes13_ui.hpp"
#include "utils/database.hpp"
#include "utils/localization.hpp"

using namespace blunted;

namespace {

constexpr unsigned long kMenuSmokeAdvanceDelay_ms = 250;
constexpr int kVisibleStripTilesPerSide = 4;

bool MenuSmokeQuickMatchEnabled() {
  return GetConfiguration()->GetBool("menu_smoke_test_quick_match", false);
}

bool MenuSmokeFullMatchEnabled() {
  return GetConfiguration()->GetBool("menu_smoke_test_full_match", false);
}

bool MenuSmokeAutoQuickMatchEnabled() {
  return MenuSmokeQuickMatchEnabled() || MenuSmokeFullMatchEnabled();
}

float ParseXmlFloatTag(const std::string& xml, const char* tag, float fallback) {
  const std::string open = std::string("<") + tag + ">";
  const std::string close = std::string("</") + tag + ">";
  const size_t pos = xml.find(open);
  if (pos == std::string::npos) {
    return fallback;
  }
  const size_t valStart = pos + open.size();
  const size_t end = xml.find(close, valStart);
  if (end == std::string::npos) {
    return fallback;
  }
  return static_cast<float>(std::atof(xml.substr(valStart, end - valStart).c_str()));
}

int Stat01ToPes99(float s) {
  return std::clamp(static_cast<int>(std::lround(45.0f + s * 52.0f)), 48, 97);
}

std::string ToUpperAscii(std::string s) {
  for (char& c : s) {
    c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  }
  return s;
}

bool IsNationalLeagueName(const std::string& name) {
  std::string lower = name;
  for (char& c : lower) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  return lower.find("national") != std::string::npos || lower.find("milli") != std::string::npos;
}

}  // namespace

TeamSelectPage::TeamSelectPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData)
    : Gui2Page(windowManager, pageData),
      autoAdvanceTime_ms(EnvironmentManager::GetInstance().GetTime_ms()),
      autoAdvanceStage(0) {
  isSelectable = true;
  onlineFlow = pageData.properties->GetBool("isOnline");

  InitSideControllers();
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
    sideStage[myOnlineSide] =
        ((myOnlineSide == 0) ? rm.hostTeamReady : rm.guestTeamReady) ? 2 : 0;
    sideStage[1 - myOnlineSide] = 1;
    singleSideFocus = myOnlineSide;
    lastOnlineStateVer = sess.GetStateVersion();
    lastOnlinePoll_ms = EnvironmentManager::GetInstance().GetTime_ms();
    lastTeamSync_ms = lastOnlinePoll_ms;
  } else if (dualLocalMode) {
    sideStage[0] = 0;
    sideStage[1] = 0;
  } else {
    sideStage[0] = 0;
    sideStage[1] = 0;
    singleSideFocus = 0;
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

void TeamSelectPage::InitSideControllers() {
  sidePolls[0].clear();
  sidePolls[1].clear();
  dualLocalMode = false;
  if (onlineFlow || !GetMenuTask()) {
    return;
  }
  const auto setup = GetMenuTask()->GetControllerSetup();
  const auto& controllers = GetControllers();
  for (const auto& sel : setup) {
    if (sel.controllerID < 0 || sel.controllerID >= static_cast<int>(controllers.size())) {
      continue;
    }
    SideControllerPollState st;
    st.controllerId = sel.controllerID;
    st.nextMoveTime_ms = EnvironmentManager::GetInstance().GetTime_ms() + 180;
    if (sel.side == -1) {
      sidePolls[0].push_back(st);
    } else if (sel.side == 1) {
      sidePolls[1].push_back(st);
    }
  }
  dualLocalMode = !sidePolls[0].empty() && !sidePolls[1].empty();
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
  stripScrollOffset[side] = 0;
}

const TeamSelectPage::TeamRatings& TeamSelectPage::GetTeamRatings(const std::string& teamIdStr) {
  auto it = ratingCache.find(teamIdStr);
  if (it != ratingCache.end()) {
    return it->second;
  }

  TeamRatings tr;
  const int dbId = std::atoi(teamIdStr.c_str());
  if (dbId > 0) {
    auto res = GetDB()->Query(
        "SELECT base_stat, profile_xml FROM players "
        "WHERE team_id = " + std::to_string(dbId) +
        " ORDER BY CASE WHEN formationorder >= 0 THEN formationorder ELSE 999 END LIMIT 11");
    if (res->data.empty()) {
      res = GetDB()->Query(
          "SELECT base_stat, profile_xml FROM players "
          "WHERE nationalteam_id = " + std::to_string(dbId) +
          " ORDER BY CASE WHEN nationalteamformationorder >= 0 THEN nationalteamformationorder "
          "ELSE 999 END LIMIT 11");
    }

    if (!res->data.empty()) {
      double sumKap = 0, sumDfs = 0, sumTak = 0, sumHiz = 0, sumTek = 0, sumFiz = 0;
      const int n = static_cast<int>(res->data.size());
      for (int r = 0; r < n; ++r) {
        const float base = std::clamp(
            static_cast<float>(std::atof(res->data[r][0].c_str())), 0.25f, 0.99f);
        const std::string& xml = res->data[r][1];

        const float shot = ParseXmlFloatTag(xml, "technical_shot", base);
        const float volley = ParseXmlFloatTag(xml, "technical_volley", base);
        const float header = ParseXmlFloatTag(xml, "technical_header", base);
        const float offPos = ParseXmlFloatTag(xml, "mental_offensivepositioning", base);

        const float stTkl = ParseXmlFloatTag(xml, "technical_standingtackle", base);
        const float slTkl = ParseXmlFloatTag(xml, "technical_slidingtackle", base);
        const float defPos = ParseXmlFloatTag(xml, "mental_defensivepositioning", base);
        const float resil = ParseXmlFloatTag(xml, "mental_resilience", base);

        const float sPass = ParseXmlFloatTag(xml, "technical_shortpass", base);
        const float hPass = ParseXmlFloatTag(xml, "technical_highpass", base);
        const float vision = ParseXmlFloatTag(xml, "mental_vision", base);
        const float calm = ParseXmlFloatTag(xml, "mental_calmness", base);

        const float vel = ParseXmlFloatTag(xml, "physical_velocity", base);
        const float accel = ParseXmlFloatTag(xml, "physical_acceleration", base);
        const float agil = ParseXmlFloatTag(xml, "physical_agility", base);

        const float ctrl = ParseXmlFloatTag(xml, "technical_ballcontrol", base);
        const float drib = ParseXmlFloatTag(xml, "technical_dribble", base);

        const float bal = ParseXmlFloatTag(xml, "physical_balance", base);
        const float stam = ParseXmlFloatTag(xml, "physical_stamina", base);
        const float spow = ParseXmlFloatTag(xml, "physical_shotpower", base);
        const float react = ParseXmlFloatTag(xml, "physical_reaction", base);

        sumKap += (shot * 0.30f + volley * 0.20f + header * 0.15f + offPos * 0.20f + base * 0.15f);
        sumDfs += (stTkl * 0.28f + slTkl * 0.22f + defPos * 0.30f + resil * 0.20f);
        sumTak += (sPass * 0.25f + hPass * 0.25f + vision * 0.30f + calm * 0.20f);
        sumHiz += (vel * 0.40f + accel * 0.35f + agil * 0.25f);
        sumTek += (ctrl * 0.30f + drib * 0.30f + sPass * 0.20f + shot * 0.20f);
        sumFiz += (bal * 0.30f + stam * 0.25f + spow * 0.25f + react * 0.20f);
      }

      tr.kap = Stat01ToPes99(static_cast<float>(sumKap / n));
      tr.dfs = Stat01ToPes99(static_cast<float>(sumDfs / n));
      tr.tak = Stat01ToPes99(static_cast<float>(sumTak / n));
      tr.hiz = Stat01ToPes99(static_cast<float>(sumHiz / n));
      tr.tek = Stat01ToPes99(static_cast<float>(sumTek / n));
      tr.fiz = Stat01ToPes99(static_cast<float>(sumFiz / n));
      tr.ovr = static_cast<int>(
          std::lround((tr.kap + tr.dfs + tr.tak + tr.hiz + tr.tek + tr.fiz) / 6.0));
      tr.valid = true;
    }
  }

  return ratingCache.emplace(teamIdStr, tr).first->second;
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

int TeamSelectPage::ActiveSingleSide() const {
  return std::clamp(singleSideFocus, 0, 1);
}

bool TeamSelectPage::IsSideInteractive(int side) const {
  if (side < 0 || side > 1)
    return false;
  if (onlineFlow)
    return side == myOnlineSide;
  if (dualLocalMode)
    return true;
  return side == singleSideFocus;
}

void TeamSelectPage::MoveStripSelection(int side, int delta) {
  if (side < 0 || side > 1 || delta == 0)
    return;

  if (sideStage[side] == 2) {
    sideStage[side] = 1;
    if (onlineFlow && side == myOnlineSide) {
      online::OnlineSession::GetInstance().SetTeamReadyAsync(CurrentTeamDbId(myOnlineSide), false);
    }
  }

  const bool pickingTeam = (sideStage[side] >= 1);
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

  if (onlineFlow && side == myOnlineSide) {
    const int pickedId = CurrentTeamDbId(myOnlineSide);
    if (pickedId > 0) {
      teamSyncDirty = true;
      lastTeamSync_ms = EnvironmentManager::GetInstance().GetTime_ms();
    }
  }

  windowManager->PlayHoverSound();
  needsRedraw = true;
}

void TeamSelectPage::ToggleLeagueOrClubForSide(int side) {
  if (side < 0 || side > 1)
    return;
  if (sideStage[side] == 0) {
    sideStage[side] = 1;
    LoadTeamsForSide(side);
  } else {
    sideStage[side] = 0;
    if (onlineFlow && side == myOnlineSide) {
      online::OnlineSession::GetInstance().SetTeamReadyAsync(CurrentTeamDbId(myOnlineSide), false);
    }
  }
  windowManager->PlayHoverSound();
  needsRedraw = true;
}

void TeamSelectPage::RandomizeSide(int side) {
  if (side < 0 || side > 1 || leagues.empty())
    return;
  const unsigned int nowSeed =
      static_cast<unsigned int>(EnvironmentManager::GetInstance().GetTime_ms()) +
      static_cast<unsigned int>(side * 7919);
  std::srand(nowSeed);
  leagueIdx[side] = std::rand() % static_cast<int>(leagues.size());
  LoadTeamsForSide(side);
  if (!teams[side].empty()) {
    teamIdx[side] = std::rand() % static_cast<int>(teams[side].size());
  }
  sideStage[side] = 1;
  if (onlineFlow && side == myOnlineSide) {
    const int pickedId = CurrentTeamDbId(myOnlineSide);
    if (pickedId > 0) {
      teamSyncDirty = true;
      lastTeamSync_ms = EnvironmentManager::GetInstance().GetTime_ms();
      online::OnlineSession::GetInstance().SetTeamReadyAsync(pickedId, false);
    }
  }
  windowManager->PlayClickSound();
  needsRedraw = true;
}

void TeamSelectPage::ConfirmSide(int side) {
  if (side < 0 || side > 1)
    return;
  windowManager->PlayClickSound();

  if (onlineFlow) {
    if (side != myOnlineSide)
      return;
    if (sideStage[myOnlineSide] == 0) {
      LoadTeamsForSide(myOnlineSide);
      sideStage[myOnlineSide] = 1;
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
    sideStage[myOnlineSide] = 2;
    teamSyncDirty = false;
    sess.SetTeamReadyAsync(pickedId, true);
    needsRedraw = true;
    return;
  }

  if (dualLocalMode) {
    if (sideStage[side] == 0) {
      LoadTeamsForSide(side);
      sideStage[side] = 1;
      needsRedraw = true;
    } else if (sideStage[side] == 1) {
      sideStage[side] = 2;
      needsRedraw = true;
      if (sideStage[0] == 2 && sideStage[1] == 2) {
        GoOptionsMenu();
      }
    }
    return;
  }

  // Single-controller sequential mode
  if (sideStage[side] == 0) {
    LoadTeamsForSide(side);
    sideStage[side] = 1;
    needsRedraw = true;
  } else {
    sideStage[side] = 2;
    const int other = 1 - side;
    if (sideStage[other] == 2) {
      GoOptionsMenu();
    } else {
      singleSideFocus = other;
      needsRedraw = true;
    }
  }
}

void TeamSelectPage::StepBackForSide(int side) {
  windowManager->PlayClickSound();
  if (onlineFlow) {
    if (sideStage[myOnlineSide] == 2) {
      sideStage[myOnlineSide] = 1;
      online::OnlineSession::GetInstance().SetTeamReadyAsync(CurrentTeamDbId(myOnlineSide), false);
      needsRedraw = true;
      return;
    }
    if (sideStage[myOnlineSide] == 1) {
      sideStage[myOnlineSide] = 0;
      needsRedraw = true;
      return;
    }
    GoBack();
    return;
  }

  if (dualLocalMode) {
    if (side >= 0 && side <= 1) {
      if (sideStage[side] > 0) {
        sideStage[side]--;
        needsRedraw = true;
        return;
      }
    }
    GoBack();
    return;
  }

  if (sideStage[singleSideFocus] > 0) {
    sideStage[singleSideFocus]--;
    needsRedraw = true;
  } else if (singleSideFocus == 1) {
    singleSideFocus = 0;
    sideStage[0] = 1;
    needsRedraw = true;
  } else {
    GoBack();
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

  const online::OnlineRoom onlineRoom =
      onlineFlow ? online::OnlineSession::GetInstance().GetCurrentRoom() : online::OnlineRoom{};

  // Update each side's independent 4-tile strip scroll offset
  for (int side = 0; side < 2; ++side) {
    const bool pickingTeam = (sideStage[side] >= 1);
    const auto& list = pickingTeam ? teams[side] : leagues;
    const int sel = pickingTeam ? teamIdx[side] : leagueIdx[side];
    const int maxScroll = std::max(0, static_cast<int>(list.size()) - kVisibleStripTilesPerSide);
    if (sel < stripScrollOffset[side])
      stripScrollOffset[side] = sel;
    if (sel >= stripScrollOffset[side] + kVisibleStripTilesPerSide)
      stripScrollOffset[side] = sel - kVisibleStripTilesPerSide + 1;
    stripScrollOffset[side] = std::clamp(stripScrollOffset[side], 0, maxScroll);
  }

  pes13::DrawOnImage(canvas, [&](SDL_Surface* dst) {
    const int W = dst->w;
    const int H = dst->h;
    pes13::ClearSurface(dst, 6, 12, 24, 255);
    pes13::BlitImage(dst, "media/menu/backgrounds/stadium01.png", {0, 0, W, H}, false, 255);
    pes13::DrawTopLeftMusicPill(dst, font, trackTitle, now_ms, hoveredMusicPill, musicPillHitPx);

    // Top-right current mode/step pill
    std::string stepLabel;
    if (onlineFlow) {
      stepLabel = "ONLINE MAC";
    } else if (dualLocalMode) {
      stepLabel = "2 OYUNCU / ES ZAMANLI";
    } else {
      stepLabel = (sideStage[singleSideFocus] >= 1) ? TR("pes13_select_team")
                                                    : TR("pes13_select_league");
    }
    pes13::DrawBevelPill(dst,
                         {static_cast<int>(W * 0.72f), static_cast<int>(H * 0.032f),
                          static_cast<int>(W * 0.245f), static_cast<int>(H * 0.050f)},
                         {34, 48, 72, 220}, {12, 18, 30, 235}, {0, 198, 255, 225}, 1);
    pes13::DrawTextUTF8(dst, font, stepLabel, static_cast<int>(W * 0.842f),
                        static_cast<int>(H * 0.038f), std::max(12, static_cast<int>(H * 0.026f)),
                        {228, 242, 255, 255}, static_cast<int>(W * 0.22f), true, true);

    // Two center dark-charcoal cards (İÇ SAHA left, DEPLASMAN right) matching screenshots
    const float cardXs[2] = {0.135f, 0.545f};
    const float cardWFrac = 0.320f;
    const int cardY = static_cast<int>(H * 0.138f);
    const int cardH = static_cast<int>(H * 0.558f);

    for (int side = 0; side < 2; ++side) {
      const int cx = static_cast<int>(W * cardXs[side]);
      const int cw = static_cast<int>(W * cardWFrac);
      const bool isSideActive = IsSideInteractive(side);
      const bool showingTeam = (sideStage[side] >= 1);

      const EntryItem& lg =
          leagues[std::clamp(leagueIdx[side], 0, static_cast<int>(leagues.size()) - 1)];
      const EntryItem& tm =
          teams[side][std::clamp(teamIdx[side], 0, static_cast<int>(teams[side].size()) - 1)];
      const EntryItem& shown = showingTeam ? tm : lg;

      const bool sideConfirmed = onlineFlow
                                     ? ((side == 0) ? onlineRoom.hostTeamReady : onlineRoom.guestTeamReady)
                                     : (sideStage[side] == 2);

      pes13::FillRectAlpha(dst, {cx, cardY, cw, cardH}, 28, 30, 34, isSideActive ? 236 : 210);
      SDL_Color borderCol = sideConfirmed
                                ? SDL_Color{78, 238, 138, 255}
                                : (isSideActive ? SDL_Color{140, 210, 255, 240}
                                                : SDL_Color{62, 68, 78, 220});
      pes13::DrawRectBorder(dst, {cx, cardY, cw, cardH},
                            (isSideActive || sideConfirmed) ? 2 : 1, borderCol.r, borderCol.g,
                            borderCol.b, borderCol.a);

      // Top perforated bar (league emblem + league name + ORT badge when team is shown)
      const int hdrH = std::max(28, static_cast<int>(cardH * 0.112f));
      pes13::DrawGradientV(dst, {cx + 1, cardY + 1, cw - 2, hdrH}, {54, 58, 66, 250},
                           {28, 30, 35, 250});
      pes13::DrawDotPattern(dst, {cx + 2, cardY + 2, cw - 4, hdrH - 4}, 6, 1, 86, 92, 102, 70);
      pes13::BlitImage(dst, lg.logoPath, {cx + 12, cardY + 5, hdrH - 10, hdrH - 10}, true, 255);
      pes13::DrawTextUTF8(dst, font, lg.name, cx + hdrH + 10, cardY + 7,
                          std::max(13, hdrH - 15), {248, 250, 255, 255},
                          cw - hdrH - (showingTeam ? 92 : 22), false, true);

      TeamRatings ratings;
      if (showingTeam) {
        ratings = GetTeamRatings(tm.id);
        // Average overall pill ("ORT 81") in top right of card header
        const SDL_Rect ovrBox{cx + cw - 74, cardY + 5, 64, hdrH - 10};
        pes13::DrawBevelPill(dst, ovrBox, {22, 74, 132, 245}, {12, 36, 70, 250},
                             {90, 200, 255, 235}, 1);
        pes13::DrawTextUTF8(dst, font, "ORT " + std::to_string(ratings.ovr),
                            ovrBox.x + ovrBox.w / 2, ovrBox.y + 3, std::max(11, hdrH - 17),
                            {255, 224, 96, 255}, ovrBox.w - 6, true, true);
      }

      // Sub-banner: İÇ SAHA / DEPLASMAN + confirmed status on dual/online
      const int subY = cardY + hdrH + 2;
      const int subH = std::max(20, static_cast<int>(cardH * 0.080f));
      pes13::FillRectAlpha(dst, {cx + 1, subY, cw - 2, subH}, 20, 22, 26, 245);
      pes13::DrawTextUTF8(dst, font, TR(side == 0 ? "pes13_home_tag" : "pes13_away_tag"),
                          cx + 14, subY + 4, std::max(11, subH - 9),
                          side == 0 ? SDL_Color{255, 210, 64, 255}
                                    : SDL_Color{225, 232, 242, 255},
                          cw / 2, false, true);
      if (sideConfirmed) {
        pes13::DrawTextUTF8(dst, font, "HAZIR", cx + cw - 14 - 46, subY + 4,
                            std::max(10, subH - 10), {92, 246, 150, 255}, 84, true, true);
      } else if (onlineFlow || dualLocalMode) {
        const std::string tag =
            onlineFlow ? (side == myOnlineSide ? "SEN" : "RAKIP")
                       : (side == 0 ? "1. TARAF" : "2. TARAF");
        pes13::DrawTextUTF8(dst, font, tag, cx + cw - 52, subY + 4, std::max(10, subH - 10),
                            {168, 214, 255, 230}, 88, true, true);
      } else {
        const auto& countList = showingTeam ? teams[side] : leagues;
        const int curIdx = showingTeam ? teamIdx[side] : leagueIdx[side];
        const std::string pageBadge =
            std::to_string(curIdx + 1) + "/" + std::to_string(std::max(1, (int)countList.size()));
        pes13::DrawTextUTF8(dst, font, pageBadge, cx + cw - 36, subY + 4, std::max(10, subH - 10),
                            {168, 214, 255, 230}, 70, true, true);
      }

      if (showingTeam) {
        // Large centered team crest (matches Screenshot 2)
        const int boxSz = std::min(static_cast<int>(cw * 0.44f), static_cast<int>(cardH * 0.34f));
        const int boxX = cx + (cw - boxSz) / 2;
        const int boxY = subY + subH + static_cast<int>(cardH * 0.032f);
        pes13::BlitImage(dst, tm.logoPath, {boxX, boxY, boxSz, boxSz}, true, 255);

        // Centered uppercase club name
        const int nameY = boxY + boxSz + static_cast<int>(cardH * 0.025f);
        const int nameH = std::max(15, static_cast<int>(cardH * 0.058f));
        pes13::DrawTextUTF8(dst, font, ToUpperAscii(tm.name), cx + cw / 2, nameY, nameH,
                            {246, 250, 255, 255}, cw - 24, true, true);

        // PES 2013 2-column x 3-row Strength Ratings grid:
        // KAP xx [B]   DFS xx [C]
        // TAK xx [C]   HIZ xx [C]
        // TEK xx [C]   FİZ xx [B]
        struct StatRowItem {
          const char* label;
          int value;
        };
        const StatRowItem grid[6] = {
            {"KAP", ratings.kap}, {"DFS", ratings.dfs},
            {"TAK", ratings.tak}, {"HIZ", ratings.hiz},
            {"TEK", ratings.tek}, {"F\xC4\xB0Z", ratings.fiz},
        };
        const int gridY0 = nameY + nameH + static_cast<int>(cardH * 0.042f);
        const int rowH = std::max(20, static_cast<int>(cardH * 0.078f));
        const int colW = (cw - 36) / 2;
        const int labelH = std::max(12, static_cast<int>(rowH * 0.72f));

        for (int idx = 0; idx < 6; ++idx) {
          const int col = idx % 2;
          const int row = idx / 2;
          const int gx = cx + 22 + col * colW;
          const int gy = gridY0 + row * rowH;

          const char* grade = pes13::StatLetterGrade(grid[idx].value);
          SDL_Color gradeCol = pes13::StatGradeColor(grid[idx].value);

          char lineBuf[32];
          std::snprintf(lineBuf, sizeof(lineBuf), "%s %d", grid[idx].label, grid[idx].value);
          pes13::DrawTextUTF8(dst, font, lineBuf, gx, gy + 2, labelH, {236, 242, 250, 255},
                              colW - 36, false, true);

          // Colored letter grade badge right of number (italic/bold feel pill)
          const int badgeX = gx + colW - 34;
          const int badgeSz = std::max(16, labelH + 2);
          pes13::FillRectAlpha(dst, {badgeX, gy + 1, badgeSz + 2, badgeSz}, 18, 22, 28, 235);
          pes13::DrawRectBorder(dst, {badgeX, gy + 1, badgeSz + 2, badgeSz}, 1, gradeCol.r,
                                gradeCol.g, gradeCol.b, 200);
          pes13::DrawTextUTF8(dst, font, grade, badgeX + (badgeSz + 2) / 2, gy + 1, labelH,
                              gradeCol, badgeSz, true, true);
        }
      } else {
        // League card showcase (matches Screenshot 1)
        const int boxSz = std::min(static_cast<int>(cw * 0.54f), static_cast<int>(cardH * 0.43f));
        const int boxX = cx + (cw - boxSz) / 2;
        const int boxY = subY + subH + static_cast<int>(cardH * 0.045f);
        pes13::FillRectAlpha(dst, {boxX, boxY, boxSz, boxSz}, 244, 246, 250, 255);
        pes13::DrawRectBorder(dst, {boxX, boxY, boxSz, boxSz}, 2, 190, 200, 215, 255);
        const int pad = std::max(6, boxSz / 11);
        pes13::BlitImage(dst, lg.logoPath, {boxX + pad, boxY + pad, boxSz - 2 * pad, boxSz - 2 * pad},
                         true, 255);

        const int infoY = boxY + boxSz + static_cast<int>(cardH * 0.045f);
        pes13::FillRectAlpha(dst, {cx + 10, infoY - 4, cw - 20, 1}, 75, 80, 92, 180);
        const std::string infoText = TRF("pes13_clubs_count", {std::to_string(lg.teamCount)});
        pes13::DrawTextUTF8(dst, font, infoText, cx + cw / 2, infoY + 2,
                            std::max(12, static_cast<int>(cardH * 0.055f)),
                            {235, 240, 248, 255}, cw - 24, true, true);

        // Bottom Kulüp / Milli pills inside league card (matches Screenshot 1)
        const int pillY = cardY + cardH - static_cast<int>(cardH * 0.145f);
        const int pillH = std::max(22, static_cast<int>(cardH * 0.105f));
        const int pillW = (cw - 30) / 2;
        const bool isMilli = IsNationalLeagueName(lg.name);
        const bool clubActive = isSideActive && !isMilli;
        const bool milliActive = isSideActive && isMilli;
        pes13::DrawBevelPill(
            dst, {cx + 10, pillY, pillW, pillH},
            clubActive ? SDL_Color{28, 108, 198, 240} : SDL_Color{40, 44, 52, 235},
            clubActive ? SDL_Color{14, 56, 114, 245} : SDL_Color{22, 24, 28, 240},
            clubActive ? SDL_Color{0, 212, 255, 255} : SDL_Color{76, 82, 94, 220}, 1);
        pes13::DrawTextUTF8(dst, font, TR("pes13_club_tab"), cx + 10 + pillW / 2, pillY + 4,
                            std::max(11, pillH - 9), {242, 248, 255, 255}, pillW - 8, true, true);

        pes13::DrawBevelPill(
            dst, {cx + 20 + pillW, pillY, pillW, pillH},
            milliActive ? SDL_Color{28, 108, 198, 240} : SDL_Color{40, 44, 52, 235},
            milliActive ? SDL_Color{14, 56, 114, 245} : SDL_Color{22, 24, 28, 240},
            milliActive ? SDL_Color{0, 212, 255, 255} : SDL_Color{76, 82, 94, 220}, 1);
        pes13::DrawTextUTF8(dst, font, "Milli", cx + 20 + pillW + pillW / 2, pillY + 4,
                            std::max(11, pillH - 9), {242, 248, 255, 255}, pillW - 8, true, true);
      }

      // Dim inactive card in single-controller mode (matches Screenshot 1 & 2)
      if (!isSideActive && !onlineFlow && !dualLocalMode) {
        pes13::FillRectAlpha(dst, {cx, cardY, cw, cardH}, 8, 10, 14, 105);
      }
    }

    if (onlineFlow) {
      const bool localConfirmed = (sideStage[myOnlineSide] == 2);
      const bool peerReady =
          (myOnlineSide == 0) ? onlineRoom.guestTeamReady : onlineRoom.hostTeamReady;
      const std::string waitTxt =
          (localConfirmed && !peerReady)
              ? "Takiminiz onaylandi! Rakibin takimini secmesi bekleniyor..."
              : "Kendi takiminizi secip ENTER ile onaylayin (iki taraf da onaylayinca devam edilir)";
      pes13::DrawBevelPill(
          dst,
          {static_cast<int>(W * 0.14f), static_cast<int>(H * 0.088f),
           static_cast<int>(W * 0.72f), static_cast<int>(H * 0.040f)},
          localConfirmed ? SDL_Color{24, 108, 62, 235} : SDL_Color{14, 38, 74, 230},
          localConfirmed ? SDL_Color{12, 58, 34, 242} : SDL_Color{8, 20, 44, 238},
          localConfirmed ? SDL_Color{110, 245, 165, 250} : SDL_Color{255, 212, 52, 240}, 1);
      pes13::DrawTextUTF8(dst, font, waitTxt, W / 2, static_cast<int>(H * 0.094f),
                          std::max(11, static_cast<int>(H * 0.022f)),
                          {245, 252, 255, 255}, static_cast<int>(W * 0.69f), true, true);
    }

    // Bottom dark dock holding TWO independent 4-tile strips (Left & Right) matching screenshots
    const int stripY = static_cast<int>(H * 0.725f);
    const int stripH = static_cast<int>(H * 0.165f);
    pes13::FillRectAlpha(dst, {0, stripY - 8, W, H - (stripY - 8)}, 4, 8, 16, 205);

    const float stripXFracs[2] = {0.015f, 0.515f};
    const float stripWFrac = 0.470f;

    for (int side = 0; side < 2; ++side) {
      const int sx = static_cast<int>(W * stripXFracs[side]);
      const int sw = static_cast<int>(W * stripWFrac);
      const bool pickingTeam = (sideStage[side] >= 1);
      const auto& list = pickingTeam ? teams[side] : leagues;
      const int selIdx = pickingTeam ? teamIdx[side] : leagueIdx[side];
      const int totalItems = static_cast<int>(list.size());
      const int visibleCount = std::min(kVisibleStripTilesPerSide, totalItems);
      const bool isSideActive = IsSideInteractive(side);

      const int gap = std::max(8, static_cast<int>(sw * 0.024f));
      const int tileSz = std::min(stripH - 12, (sw - gap * (kVisibleStripTilesPerSide - 1)) /
                                                   kVisibleStripTilesPerSide);
      const int totalStripW = visibleCount * tileSz + std::max(0, visibleCount - 1) * gap;
      const int startX = sx + (sw - totalStripW) / 2;

      for (int vis = 0; vis < visibleCount; ++vis) {
        const int idx = stripScrollOffset[side] + vis;
        const int tx = startX + vis * (tileSz + gap);
        const int ty = stripY + (stripH - tileSz) / 2;
        const bool sel = (idx == selIdx);
        const bool hov = (side == hoveredSide && idx == hoveredStripSlot);

        if (sel && isSideActive) {
          pes13::FillRectAlpha(dst, {tx - 4, ty - 4, tileSz + 8, tileSz + 8}, 0, 198, 255, 215);
        } else if (hov) {
          pes13::FillRectAlpha(dst, {tx - 3, ty - 3, tileSz + 6, tileSz + 6}, 140, 215, 255, 165);
        }

        if (pickingTeam) {
          pes13::FillRectAlpha(dst, {tx, ty, tileSz, tileSz}, sel ? 20 : 12, sel ? 38 : 22,
                               sel ? 68 : 42, isSideActive ? 245 : 135);
          pes13::DrawRectBorder(dst, {tx, ty, tileSz, tileSz}, sel ? 2 : 1,
                                sel ? 255 : 70, sel ? 255 : 95, sel ? 255 : 130,
                                isSideActive ? 240 : 110);
        } else {
          const Uint8 bg = sel ? 248 : 210;
          pes13::FillRectAlpha(dst, {tx, ty, tileSz, tileSz}, bg, bg + 2, bg + 4,
                               isSideActive ? 255 : 105);
          pes13::DrawRectBorder(dst, {tx, ty, tileSz, tileSz}, sel ? 2 : 1, 255, 255, 255,
                                isSideActive ? 250 : 100);
        }
        const int pad = std::max(5, tileSz / 12);
        const Uint8 imgAlpha = isSideActive ? (sel ? 255 : (hov ? 240 : 195)) : 85;
        pes13::BlitImage(dst, list[idx].logoPath,
                         {tx + pad, ty + pad, tileSz - 2 * pad, tileSz - 2 * pad}, true, imgAlpha);
      }

      // Draw < and > page-scroll arrows on strip ends when list exceeds visible tiles
      if (totalItems > visibleCount) {
        const int arrowW = std::max(18, static_cast<int>(sw * 0.042f));
        const int arrowH = std::max(28, tileSz - 16);
        const int ay = stripY + (stripH - arrowH) / 2;
        const SDL_Rect leftArr{sx + 2, ay, arrowW, arrowH};
        const SDL_Rect rightArr{sx + sw - arrowW - 2, ay, arrowW, arrowH};
        const Uint8 aa = isSideActive ? 235 : 95;
        pes13::DrawBevelPill(dst, leftArr, {20, 44, 84, aa}, {10, 22, 46, aa},
                             {90, 185, 245, aa}, 1);
        pes13::DrawTextUTF8(dst, font, "<", leftArr.x + arrowW / 2, ay + arrowH / 4,
                            std::max(14, arrowH / 2), {255, 255, 255, aa}, arrowW, true, true);
        pes13::DrawBevelPill(dst, rightArr, {20, 44, 84, aa}, {10, 22, 46, aa},
                             {90, 185, 245, aa}, 1);
        pes13::DrawTextUTF8(dst, font, ">", rightArr.x + arrowW / 2, ay + arrowH / 4,
                            std::max(14, arrowH / 2), {255, 255, 255, aa}, arrowW, true, true);
      }

      // Independent pagination dots under each 4-tile strip
      if (totalItems > 1) {
        const int maxDots = std::min(totalItems, 24);
        const int dotGap = std::min(13, std::max(7, (sw - 40) / std::max(1, maxDots)));
        const int dotsW = (maxDots - 1) * dotGap;
        const int dStartX = sx + (sw - dotsW) / 2;
        const int dY = static_cast<int>(H * 0.912f);
        for (int i = 0; i < maxDots; ++i) {
          const int mappedSel = (selIdx * maxDots) / std::max(1, totalItems);
          const bool dotSel = (i == mappedSel);
          const Uint8 da = isSideActive ? 245 : 80;
          pes13::DrawCircleFilled(dst, dStartX + i * dotGap, dY, dotSel ? 4 : 3,
                                  dotSel ? SDL_Color{255, 255, 255, da}
                                         : SDL_Color{90, 98, 114, da});
        }
      }
    }

    // Bottom legend: (A) Onayla   (B) Geri   (X) Rastgele — framed as clickable buttons
    const int legY = static_cast<int>(H * 0.955f);
    const int legR = std::max(8, static_cast<int>(H * 0.015f));
    const int legTxtH = std::max(12, static_cast<int>(H * 0.026f));
    const float legXFracs[3] = {0.125f, 0.240f, 0.340f};
    const float legWFracs[3] = {0.105f, 0.090f, 0.115f};
    struct LegendEntry {
      const char* btn;
      const char* text;
      SDL_Color col;
      int xPx;
    };
    const LegendEntry legend[3] = {
        {"A", "Onayla", {62, 198, 72, 255}, static_cast<int>(W * 0.140f)},
        {"B", "Geri", {228, 58, 58, 255}, static_cast<int>(W * 0.255f)},
        {"X", "Rastgele", {46, 146, 245, 255}, static_cast<int>(W * 0.355f)},
    };
    for (int i = 0; i < 3; ++i) {
      const SDL_Rect pillRect{static_cast<int>(W * legXFracs[i]), static_cast<int>(H * 0.928f),
                              static_cast<int>(W * legWFracs[i]), static_cast<int>(H * 0.058f)};
      pes13::DrawBevelPill(dst, pillRect, {22, 42, 74, 215}, {10, 20, 40, 230},
                           SDL_Color{legend[i].col.r, legend[i].col.g, legend[i].col.b, 200}, 1);
      pes13::DrawCircleFilled(dst, legend[i].xPx, legY, legR, legend[i].col);
      pes13::DrawTextUTF8(dst, font, legend[i].btn, legend[i].xPx, legY - legR + 1, legR * 2 - 3,
                          {255, 255, 255, 255}, legR * 2, true, true);
      pes13::DrawTextUTF8(dst, font, legend[i].text, legend[i].xPx + legR + 7, legY - legTxtH / 2,
                          legTxtH, {236, 242, 250, 255}, 130, false, true);
    }
  });
}

void TeamSelectPage::Process() {
  Gui2Page::Process();

  if (MenuSmokeAutoQuickMatchEnabled()) {
    if (EnvironmentManager::GetInstance().GetTime_ms() >=
        autoAdvanceTime_ms + kMenuSmokeAdvanceDelay_ms) {
      if (autoAdvanceStage == 0) {
        sideStage[0] = 1;
        singleSideFocus = 1;
        sideStage[1] = 1;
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

  const unsigned long now_ms = EnvironmentManager::GetInstance().GetTime_ms();

  // Dual local controller simultaneous polling (Home controllers drive Left, Away drive Right)
  if (dualLocalMode) {
    const auto& controllers = GetControllers();
    for (int side = 0; side < 2; ++side) {
      for (auto& poll : sidePolls[side]) {
        if (poll.controllerId < 0 ||
            poll.controllerId >= static_cast<int>(controllers.size())) {
          continue;
        }
        IHIDevice* dev = controllers[poll.controllerId];
        if (!dev)
          continue;

        const Vector3 dir = dev->GetDirection();
        if (now_ms >= poll.nextMoveTime_ms) {
          if (std::fabs(dir.coords[0]) > 0.55f) {
            MoveStripSelection(side, dir.coords[0] > 0.0f ? 1 : -1);
            poll.nextMoveTime_ms = now_ms + 170;
          } else if (std::fabs(dir.coords[1]) > 0.55f) {
            ToggleLeagueOrClubForSide(side);
            poll.nextMoveTime_ms = now_ms + 220;
          }
        }

        const bool confirmDown =
            dev->GetButton(e_ButtonFunction_ShortPass) ||
            (dev->GetDeviceType() == e_HIDeviceType_Keyboard &&
             UserEventManager::GetInstance().GetKeyboardState(SDLK_RETURN));
        if (confirmDown && !poll.prevConfirm) {
          ConfirmSide(side);
        }
        poll.prevConfirm = confirmDown;

        const bool backDown =
            dev->GetButton(e_ButtonFunction_LongPass) ||
            (dev->GetDeviceType() == e_HIDeviceType_Keyboard &&
             UserEventManager::GetInstance().GetKeyboardState(SDLK_ESCAPE));
        if (backDown && !poll.prevBack) {
          StepBackForSide(side);
        }
        poll.prevBack = backDown;

        const bool randDown =
            dev->GetButton(e_ButtonFunction_Shot) ||
            (dev->GetDeviceType() == e_HIDeviceType_Keyboard &&
             UserEventManager::GetInstance().GetKeyboardState(SDLK_R));
        if (randDown && !poll.prevRandom) {
          RandomizeSide(side);
        }
        poll.prevRandom = randDown;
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

  // Hit test BOTH bottom 4-tile strips (Left: 1.5..48.5%, Right: 51.5..98.5%)
  int newHoverSide = -1;
  int newHoverTile = -1;
  if (mouse.inBounds && mouse.y >= 72.0f && mouse.y <= 90.0f) {
    const float stripXFracs[2] = {1.5f, 51.5f};
    const float stripWFrac = 47.0f;
    for (int side = 0; side < 2; ++side) {
      const bool canPointerHit = onlineFlow ? (side == myOnlineSide) : true;
      if (!canPointerHit)
        continue;
      const bool pickingTeam = (sideStage[side] >= 1);
      const auto& list = pickingTeam ? teams[side] : leagues;
      const int visibleCount =
          std::min(kVisibleStripTilesPerSide, static_cast<int>(list.size()));
      if (visibleCount <= 0)
        continue;

      const float tileSpan = stripWFrac / static_cast<float>(kVisibleStripTilesPerSide);
      const float totalW = visibleCount * tileSpan;
      const float startX = stripXFracs[side] + (stripWFrac - totalW) * 0.5f;
      if (mouse.x >= startX && mouse.x <= startX + totalW) {
        const int vis = static_cast<int>((mouse.x - startX) / tileSpan);
        if (vis >= 0 && vis < visibleCount) {
          newHoverSide = side;
          newHoverTile = stripScrollOffset[side] + vis;
        }
        break;
      }
    }
  }

  if (newHoverSide != hoveredSide || newHoverTile != hoveredStripSlot) {
    hoveredSide = newHoverSide;
    hoveredStripSlot = newHoverTile;
    if (hoveredStripSlot >= 0) {
      windowManager->PlayHoverSound();
    }
    needsRedraw = true;
  }

  if (mouse.clicked) {
    // Strip left/right page arrows (jump by kVisibleStripTilesPerSide)
    for (int side = 0; side < 2; ++side) {
      const bool canPointerHit = onlineFlow ? (side == myOnlineSide) : true;
      if (!canPointerHit)
        continue;
      const float sxPct = (side == 0) ? 1.5f : 51.5f;
      const float swPct = 47.0f;
      const auto& list = (sideStage[side] >= 1) ? teams[side] : leagues;
      if (static_cast<int>(list.size()) > kVisibleStripTilesPerSide) {
        if (pes13::HitRect(mouse, sxPct, 73.0f, 3.0f, 15.5f)) {
          if (!onlineFlow && !dualLocalMode) {
            singleSideFocus = side;
          }
          MoveStripSelection(side, -kVisibleStripTilesPerSide);
          return;
        }
        if (pes13::HitRect(mouse, sxPct + swPct - 3.0f, 73.0f, 3.0f, 15.5f)) {
          if (!onlineFlow && !dualLocalMode) {
            singleSideFocus = side;
          }
          MoveStripSelection(side, kVisibleStripTilesPerSide);
          return;
        }
      }
    }

    if (newHoverSide >= 0 && newHoverTile >= 0) {
      if (!onlineFlow && !dualLocalMode) {
        singleSideFocus = newHoverSide;
        if (sideStage[newHoverSide] == 2) {
          sideStage[newHoverSide] = 1;
        }
      }
      if (sideStage[newHoverSide] >= 1) {
        teamIdx[newHoverSide] = newHoverTile;
      } else {
        leagueIdx[newHoverSide] = newHoverTile;
        teamIdx[newHoverSide] = 0;
        LoadTeamsForSide(newHoverSide);
      }
      ConfirmSide(newHoverSide);
      return;
    }

    // Bottom legend buttons clickable with mouse: Onayla / Geri / Rastgele
    const int targetSide = onlineFlow ? myOnlineSide : (dualLocalMode ? 0 : singleSideFocus);
    if (pes13::HitRect(mouse, 12.5f, 92.8f, 10.5f, 5.8f)) {
      ConfirmSide(targetSide);
      return;
    }
    if (pes13::HitRect(mouse, 24.0f, 92.8f, 9.0f, 5.8f)) {
      StepBackForSide(targetSide);
      return;
    }
    if (pes13::HitRect(mouse, 34.0f, 92.8f, 11.5f, 5.8f)) {
      RandomizeSide(targetSide);
      return;
    }

    // Click inside Home card (x 13.5..45.5) or Away card (x 54.5..86.5)
    for (int side = 0; side < 2; ++side) {
      if (onlineFlow && side != myOnlineSide)
        continue;
      const float cx = (side == 0) ? 13.5f : 54.5f;
      if (pes13::HitRect(mouse, cx, 13.8f, 32.0f, 55.8f)) {
        if (!dualLocalMode && !onlineFlow) {
          singleSideFocus = side;
        }
        if (sideStage[side] == 0) {
          // Click on right half of bottom pills -> Milli (National Teams), left half -> Kulüp
          if (mouse.y >= 60.5f && mouse.x >= cx + 16.0f) {
            for (int li = 0; li < static_cast<int>(leagues.size()); ++li) {
              if (IsNationalLeagueName(leagues[li].name)) {
                leagueIdx[side] = li;
                LoadTeamsForSide(side);
                break;
              }
            }
          }
          sideStage[side] = 1;
        } else {
          sideStage[side] = 0;
          if (onlineFlow && side == myOnlineSide) {
            online::OnlineSession::GetInstance().SetTeamReadyAsync(CurrentTeamDbId(myOnlineSide),
                                                                   false);
          }
        }
        windowManager->PlayClickSound();
        needsRedraw = true;
        return;
      }
    }
  }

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
    std::string dropReason;
    if (sess.ConsumeForceReturnToOnlineLobby(dropReason) || rm.roomId.empty() ||
        rm.status == "waiting") {
      windowManager->PlayClickSound();
      GetMenuTask()->ClearPreMatchTeamData();
      this->Exit();
      Properties properties;
      windowManager->GetPageFactory()->CreatePage((int)e_PageID_Online, properties, 0);
      delete this;
      return;
    }
    if ((rm.status == "match_options" || rm.status == "in_match") &&
        !(GetGameTask() && GetGameTask()->GetMatch() != nullptr)) {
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

void TeamSelectPage::ProcessKeyboardEvent(KeyboardEvent* event) {
  if (event->GetKeyOnce(SDLK_M)) {
    windowManager->PlayClickSound();
    if (GetGameTask() && GetGameTask()->GetMenuScene())
      GetGameTask()->GetMenuScene()->NextTrack();
    needsRedraw = true;
    event->Accept();
    return;
  }
  if (!dualLocalMode && (event->GetKeyOnce(SDLK_R) || event->GetKeyOnce(SDLK_X))) {
    const int side = onlineFlow ? myOnlineSide : singleSideFocus;
    RandomizeSide(side);
    event->Accept();
    return;
  }
  if (!dualLocalMode && (event->GetKeyOnce(SDLK_PAGEDOWN) || event->GetKeyOnce(SDLK_RIGHTBRACKET))) {
    const int side = onlineFlow ? myOnlineSide : singleSideFocus;
    MoveStripSelection(side, kVisibleStripTilesPerSide);
    event->Accept();
    return;
  }
  if (!dualLocalMode && (event->GetKeyOnce(SDLK_PAGEUP) || event->GetKeyOnce(SDLK_LEFTBRACKET))) {
    const int side = onlineFlow ? myOnlineSide : singleSideFocus;
    MoveStripSelection(side, -kVisibleStripTilesPerSide);
    event->Accept();
    return;
  }
  event->Ignore();
}

void TeamSelectPage::ProcessWindowingEvent(WindowingEvent* event) {
  if (dualLocalMode) {
    // Dual-controller mode polls each side's assigned HID devices directly in Process()
    // so Left and Right players never interfere with each other.
    event->Ignore();
    return;
  }
  const int side = onlineFlow ? myOnlineSide : singleSideFocus;

  if (event->IsTabNext() || event->IsTabPrev()) {
    MoveStripSelection(side, event->IsTabNext() ? 1 : -1);
    event->Accept();
    return;
  }
  const Vector3 dir = event->GetDirection();
  if (fabs(dir.coords[0]) > 0.5f) {
    MoveStripSelection(side, dir.coords[0] > 0.5f ? 1 : -1);
    event->Accept();
    return;
  }
  if (fabs(dir.coords[1]) > 0.5f) {
    ToggleLeagueOrClubForSide(side);
    event->Accept();
    return;
  }
  if (event->IsActivate()) {
    ConfirmSide(side);
    event->Accept();
    return;
  }
  if (event->IsEscape()) {
    StepBackForSide(side);
    event->Accept();
    return;
  }
  event->Ignore();
}
