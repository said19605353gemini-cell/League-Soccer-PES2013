#include "matchoptions.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

#include "../../online/online_session.hpp"
#include "gametask.hpp"
#include "../menuscene.hpp"
#include "../pagefactory.hpp"
#include "../pes13_ui.hpp"
#include "main.hpp"
#include "onthepitch/matchduration.hpp"
#include "utils/database.hpp"
#include "utils/difficulty.hpp"
#include "utils/localization.hpp"

using namespace blunted;

namespace {

constexpr unsigned long kMenuSmokeAdvanceDelay_ms = 250;
constexpr int kDockCount = 9;

bool MenuSmokeQuickMatchEnabled() {
  return GetConfiguration()->GetBool("menu_smoke_test_quick_match", false);
}

bool MenuSmokeFullMatchEnabled() {
  return GetConfiguration()->GetBool("menu_smoke_test_full_match", false);
}

bool MenuSmokeAutoQuickMatchEnabled() {
  return MenuSmokeQuickMatchEnabled() || MenuSmokeFullMatchEnabled();
}

int CommentaryChoiceFromConfig() {
  const std::string val = GetConfiguration()->Get("audio_commentary_lang", "en");
  if (val == "off" || val == "none" || val == "0")
    return 1;
  return 0;
}

const char* CommentaryConfigFromChoice(int choice) {
  return (choice == 1) ? "off" : "en";
}

const char* StadiumNameKey(int st) {
  static const char* kKeys[18] = {
      "match_stadium_ataturk",      "match_stadium_kadikoy",
      "match_stadium_aslantepe",    "match_stadium_tupras",
      "match_stadium_paparapark",   "match_stadium_bernabeu",
      "match_stadium_campnou",      "match_stadium_metropolitano",
      "match_stadium_oldtrafford",  "match_stadium_anfield",
      "match_stadium_etihad",       "match_stadium_emirates",
      "match_stadium_allianz",      "match_stadium_signaliduna",
      "match_stadium_sansiro",      "match_stadium_parcdesprinces",
      "match_stadium_champions",    "match_stadium_training",
  };
  return kKeys[std::clamp(st, 0, 17)];
}

int DefaultStadiumForTeam(const std::string& teamName) {
  std::string lower = teamName;
  std::transform(lower.begin(), lower.end(), lower.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  auto has = [&](const char* needle) { return lower.find(needle) != std::string::npos; };
  if (has("fenerbahce") || has("fenerbahçe"))
    return 1;
  if (has("galatasaray"))
    return 2;
  if (has("besiktas") || has("beşiktaş"))
    return 3;
  if (has("trabzonspor"))
    return 4;
  if (has("real madrid"))
    return 5;
  if (has("barcelona"))
    return 6;
  if (has("atletico") || has("atlético"))
    return 7;
  if (has("manchester united"))
    return 8;
  if (has("liverpool"))
    return 9;
  if (has("manchester city"))
    return 10;
  if (has("arsenal"))
    return 11;
  if (has("bayern"))
    return 12;
  if (has("dortmund"))
    return 13;
  if (has("inter milan") || has("ac milan") || has("internazionale"))
    return 14;
  if (has("paris saint"))
    return 15;
  if (has("turkiye") || has("türkiye") || has("turkey"))
    return 0;
  return -1;
}

const char* BallNameKey(int b) {
  static const char* kKeys[5] = {
      "match_ball_classic", "match_ball_champions", "match_ball_winter",
      "match_ball_superlig", "match_ball_standard",
  };
  return kKeys[std::clamp(b, 0, 4)];
}

const char* TimeNameKey(int t) {
  return t == 1 ? "match_time_sunset" : (t == 2 ? "match_time_night" : "match_time_day");
}

const char* WeatherNameKey(int w) {
  return w == 1 ? "match_weather_overcast" : (w == 2 ? "match_weather_rainy" : "match_weather_clear");
}

const char* CommentaryNameKey(int c) {
  return (c == 1) ? "match_comm_off" : "match_comm_en";
}

SDL_Color VectorToSDL(const Vector3& v, SDL_Color fallback) {
  if (v.coords[0] <= 1.0f && v.coords[1] <= 1.0f && v.coords[2] <= 1.0f &&
      (v.coords[0] + v.coords[1] + v.coords[2]) > 0.01f) {
    return {
        static_cast<Uint8>(std::clamp(std::lround(v.coords[0] * 255.0f), 0L, 255L)),
        static_cast<Uint8>(std::clamp(std::lround(v.coords[1] * 255.0f), 0L, 255L)),
        static_cast<Uint8>(std::clamp(std::lround(v.coords[2] * 255.0f), 0L, 255L)),
        255,
    };
  }
  if ((v.coords[0] + v.coords[1] + v.coords[2]) > 1.0f) {
    return {
        static_cast<Uint8>(std::clamp(std::lround(v.coords[0]), 0L, 255L)),
        static_cast<Uint8>(std::clamp(std::lround(v.coords[1]), 0L, 255L)),
        static_cast<Uint8>(std::clamp(std::lround(v.coords[2]), 0L, 255L)),
        255,
    };
  }
  return fallback;
}

// 9-slot PES 2013 Kickoff Dock layout matching reference screenshot:
// [0 Home Kit Box] [1 Home Check]   [2 Ball] [3 Stadium] [4 BAŞLAMA VURUŞU] [5 GamePlan] [6 Settings]   [7 Away Kit Box] [8 Away Check]
void GetDockRect(int idx, float& outX, float& outY, float& outW, float& outH) {
  outY = 85.2f;
  outH = 8.4f;
  const float xs[9] = {15.2f, 20.8f, 28.4f, 34.0f, 39.8f, 60.8f, 66.4f, 74.0f, 79.6f};
  const float ws[9] = {5.0f,  5.0f,  5.0f,  5.0f,  20.4f, 5.0f,  5.0f,  5.0f,  5.0f};
  outX = xs[idx];
  outW = ws[idx];
}

void GetBackButtonRect(float& outX, float& outY, float& outW, float& outH) {
  outX = 2.0f;
  outY = 94.4f;
  outW = 9.5f;
  outH = 4.4f;
}

}  // namespace

MatchOptionsPage::MatchOptionsPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData)
    : Gui2Page(windowManager, pageData),
      pageCreatedTime_ms(EnvironmentManager::GetInstance().GetTime_ms()),
      autoAdvanceTriggered(false) {
  isSelectable = true;
  onlineFlow = pageData.properties->GetBool("isOnline");
  if (onlineFlow) {
    auto& sess = online::OnlineSession::GetInstance();
    const auto rm = sess.GetCurrentRoom();
    if (rm.hostTeamId > 0 && rm.guestTeamId > 0) {
      GetMenuTask()->SetTeamIDs(std::to_string(rm.hostTeamId), std::to_string(rm.guestTeamId));
    }
    homeReady = rm.hostMatchReady;
    awayReady = rm.guestMatchReady;
    lastOnlineStateVersion = sess.GetStateVersion();
    lastOnlinePoll_ms = EnvironmentManager::GetInstance().GetTime_ms();
  }

  difficulty = clamp(GetConfiguration()->GetReal("match_difficulty", _default_Difficulty), 0.0f, 1.0f);
  if (GetConfiguration()->Exists("match_duration_minutes")) {
    matchDurationMinutes =
        GetConfiguration()->GetReal("match_duration_minutes", kDefaultMatchDurationMinutes);
  } else {
    matchDurationMinutes = MatchDurationMinutesFromLegacySlider(
        GetConfiguration()->GetReal("match_duration", _default_MatchDuration));
  }
  timeOfDay = clamp(GetConfiguration()->GetInt("match_timeofday", 0), 0, 2);
  weather = clamp(GetConfiguration()->GetInt("match_weather", 0), 0, 2);
  stadium = clamp(GetConfiguration()->GetInt("match_stadium", 0), 0, 17);
  if (TeamData* homeTd = GetMenuTask()->GetPreMatchTeamData(0)) {
    const int autoStadium = DefaultStadiumForTeam(homeTd->GetName());
    if (autoStadium >= 0)
      stadium = autoStadium;
  }
  ball = clamp(GetConfiguration()->GetInt("match_ball", 0), 0, 4);
  commentary = CommentaryChoiceFromConfig();
  homeKit = clamp(GetMenuTask()->GetTeamKitNum(0), 1, 3);
  awayKit = clamp(GetMenuTask()->GetTeamKitNum(1), 0, 3);

  homeLeagueName = QueryLeagueNameForTeam(GetMenuTask()->GetTeamID(0));
  awayLeagueName = QueryLeagueNameForTeam(GetMenuTask()->GetTeamID(1));

  canvas = new Gui2Image(windowManager, "image_pes13_matchoptions", 0, 0, 100, 100);
  this->AddView(canvas);
  canvas->Show();

  this->SetFocus();
  this->Show();
  RenderCanvas();
}

MatchOptionsPage::~MatchOptionsPage() {}

std::string MatchOptionsPage::QueryLeagueNameForTeam(int teamDbId) const {
  if (teamDbId <= 0 || !GetDB())
    return "";
  auto res = GetDB()->Query(
      "SELECT l.name FROM leagues l JOIN teams t ON t.league_id = l.id "
      "WHERE t.id = " +
      int_to_str(teamDbId) + " LIMIT 1");
  if (res && !res->data.empty())
    return res->data[0][0];
  return "";
}

std::string MatchOptionsPage::ResolveKitTexturePath(int teamSlot) const {
  TeamData* td = GetMenuTask()->GetPreMatchTeamData(teamSlot);
  if (!td)
    return {};
  int kitNum = (teamSlot == 0) ? homeKit : awayKit;
  if (teamSlot == 1 && kitNum == 0) {
    TeamData* homeTd = GetMenuTask()->GetPreMatchTeamData(0);
    if (homeTd && (homeTd->GetColor1() - td->GetColor1()).GetLength() < 120.0f) {
      kitNum = 2;
    } else {
      kitNum = 1;
    }
  }
  char suffix[24];
  snprintf(suffix, sizeof(suffix), "_kit_%02d.png", std::clamp(kitNum, 1, 3));
  return pes13::ResolveDbImage(td->GetKitUrl() + suffix);
}

void MatchOptionsPage::SaveOptionsToConfig() {
  GetMenuTask()->SetTeamKitNum(0, homeKit);
  GetMenuTask()->SetTeamKitNum(1, awayKit);
  GetConfiguration()->Set("match_difficulty", difficulty);
  GetConfiguration()->Set("match_duration_minutes", matchDurationMinutes);
  GetConfiguration()->SetInt("match_timeofday", timeOfDay);
  GetConfiguration()->SetInt("match_weather", weather);
  GetConfiguration()->SetInt("match_stadium", stadium);
  GetConfiguration()->SetInt("match_ball", ball);
  GetConfiguration()->Set("audio_commentary_lang", CommentaryConfigFromChoice(commentary));
  GetConfiguration()->SaveFile(GetConfigFilename());
}

void MatchOptionsPage::RenderCanvas() {
  const unsigned long now_ms = EnvironmentManager::GetInstance().GetTime_ms();
  lastEqTick_ms = now_ms;
  needsRedraw = false;

  TTF_Font* font = windowManager->GetStyle()->GetFont(e_TextType_Default);
  std::string trackTitle = "Rio Stadium Groove";
  if (GetGameTask() && GetGameTask()->GetMenuScene())
    trackTitle = GetGameTask()->GetMenuScene()->GetCurrentTrackTitle();

  TeamData* home = GetMenuTask()->GetPreMatchTeamData(0);
  TeamData* away = GetMenuTask()->GetPreMatchTeamData(1);

  const std::string homeKitPath = ResolveKitTexturePath(0);
  const std::string awayKitPath = ResolveKitTexturePath(1);
  const SDL_Color homeFallbackCol = home ? VectorToSDL(home->GetColor1(), {225, 232, 240, 255})
                                         : SDL_Color{225, 232, 240, 255};
  const SDL_Color awayFallbackCol = away ? VectorToSDL(away->GetColor1(), {218, 92, 42, 255})
                                         : SDL_Color{218, 92, 42, 255};

  pes13::DrawOnImage(canvas, [&](SDL_Surface* dst) {
    const int W = dst->w;
    const int H = dst->h;
    pes13::ClearSurface(dst, 6, 12, 24, 255);
    pes13::BlitImage(dst, "media/menu/backgrounds/stadium01.png", {0, 0, W, H}, false, 255);
    pes13::DrawTopLeftMusicPill(dst, font, trackTitle, now_ms, hoveredMusicPill, musicPillHitPx);
    if (onlineFlow) {
      pes13::DrawBevelPill(
          dst,
          {static_cast<int>(W * 0.30f), static_cast<int>(H * 0.032f),
           static_cast<int>(W * 0.44f), static_cast<int>(H * 0.048f)},
          {16, 44, 86, 232}, {8, 22, 48, 240}, {0, 198, 255, 235}, 1);
      pes13::DrawTextUTF8(dst, font,
                          "ONLINE MAC HAZIRLIGI - BASLAMA VURUSU ile iki oyuncu da maca girer",
                          static_cast<int>(W * 0.52f), static_cast<int>(H * 0.040f),
                          std::max(10, static_cast<int>(H * 0.020f)),
                          {215, 242, 255, 250}, static_cast<int>(W * 0.41f), true, true);
    }

    // 1. Left Home & Right Away Contoured Full-Body Players wearing selected REAL club kits
    const int homeSkin =
        (home && home->GetPlayerNum() > 9) ? home->GetPlayerData(9)->GetSkinColor() : 2;
    const int awaySkin =
        (away && away->GetPlayerNum() > 9) ? away->GetPlayerData(9)->GetSkinColor() : 1;
    pes13::DrawFullBodyKitPlayer(
        dst,
        {static_cast<int>(W * 0.012f), static_cast<int>(H * 0.195f), static_cast<int>(W * 0.178f),
         static_cast<int>(H * 0.720f)},
        homeKitPath, homeSkin, false);
    pes13::DrawFullBodyKitPlayer(
        dst,
        {static_cast<int>(W * 0.810f), static_cast<int>(H * 0.195f), static_cast<int>(W * 0.178f),
         static_cast<int>(H * 0.720f)},
        awayKitPath, awaySkin, true);

    if (drawer == DrawerMode::None) {
      // 2. Center Dark Matchup & İlk On Bir Card (hidden cleanly whenever a popup modal is open)
      const int cardX = static_cast<int>(W * 0.210f);
      const int cardY = static_cast<int>(H * 0.145f);
      const int cardW = static_cast<int>(W * 0.580f);
      const int cardH = static_cast<int>(H * 0.675f);
      pes13::FillRectAlpha(dst, {cardX, cardY, cardW, cardH}, 22, 24, 30, 232);
      pes13::DrawRectBorder(dst, {cardX, cardY, cardW, cardH}, 1, 96, 124, 162, 220);

      // Top matchup header: League + Club Name + Real Club Emblem 'v' Away Emblem + Away Name
      const int hdrH = static_cast<int>(cardH * 0.165f);
      pes13::DrawGradientV(dst, {cardX + 1, cardY + 1, cardW - 2, hdrH}, {44, 48, 56, 244},
                           {22, 25, 31, 244});
      const int crestSz = std::max(36, hdrH - 12);
      const int midX = cardX + cardW / 2;
      const std::string homeLogo = home ? pes13::ResolveDbImage(home->GetLogoUrl()) : "";
      const std::string awayLogo = away ? pes13::ResolveDbImage(away->GetLogoUrl()) : "";
      pes13::BlitImage(dst, homeLogo, {midX - 24 - crestSz, cardY + 6, crestSz, crestSz}, true, 255);
      pes13::BlitImage(dst, awayLogo, {midX + 24, cardY + 6, crestSz, crestSz}, true, 255);
      pes13::DrawTextUTF8(dst, font, "v", midX, cardY + hdrH / 2 - 12, 22, {220, 228, 240, 255},
                          30, true, true);

      const std::string hName = home ? home->GetName() : "Home";
      const std::string aName = away ? away->GetName() : "Away";
      const int nameMaxW = (midX - 30 - crestSz) - (cardX + 14);
      pes13::DrawTextUTF8(dst, font, homeLeagueName, cardX + 14, cardY + 10,
                          std::max(11, static_cast<int>(H * 0.022f)), {182, 200, 228, 235},
                          nameMaxW, false, true);
      pes13::DrawTextUTF8(dst, font, hName, cardX + 14,
                          cardY + 10 + static_cast<int>(hdrH * 0.38f),
                          std::max(14, static_cast<int>(H * 0.032f)), {255, 255, 255, 255},
                          nameMaxW, false, true);

      const int aLeft = midX + 30 + crestSz;
      pes13::DrawTextUTF8(dst, font, awayLeagueName, aLeft, cardY + 10,
                          std::max(11, static_cast<int>(H * 0.022f)), {182, 200, 228, 235},
                          nameMaxW, false, true);
      pes13::DrawTextUTF8(dst, font, aName, aLeft, cardY + 10 + static_cast<int>(hdrH * 0.38f),
                          std::max(14, static_cast<int>(H * 0.032f)), {255, 255, 255, 255},
                          nameMaxW, false, true);

      // Gold İÇ SAHA ribbon (left) & Silver DEPLASMAN ribbon (right)
      const int ribY = cardY + hdrH + 4;
      const int ribH = std::max(20, static_cast<int>(H * 0.034f));
      pes13::DrawGradientH(dst, {cardX + 2, ribY, static_cast<int>(cardW * 0.30f), ribH},
                           {225, 168, 20, 245}, {150, 108, 12, 185});
      pes13::DrawTextUTF8(dst, font, TR("pes13_home_tag"), cardX + 14, ribY + 3, ribH - 6,
                          {255, 255, 255, 255}, 180, false, true);

      const int aRibW = static_cast<int>(cardW * 0.30f);
      pes13::DrawGradientH(dst, {cardX + cardW - aRibW - 2, ribY, aRibW, ribH},
                           {140, 146, 156, 185}, {214, 220, 230, 240});
      pes13::DrawTextUTF8(dst, font, TR("pes13_away_tag"), cardX + cardW - aRibW + 18, ribY + 3,
                          ribH - 6, {250, 252, 255, 255}, aRibW - 24, false, true);

      // Vertical divider + Two-column "İlk On Bir"
      const int listTop = ribY + ribH + 8;
      const int colW = cardW / 2 - 22;
      pes13::FillRectAlpha(dst, {midX, listTop, 1, cardH - (listTop - cardY) - 12}, 95, 110, 134,
                           160);

      for (int side = 0; side < 2; ++side) {
        TeamData* td = (side == 0) ? home : away;
        const int colX = (side == 0) ? (cardX + 14) : (midX + 12);
        pes13::DrawTextUTF8(dst, font, TR("pes13_starting_xi"), colX, listTop,
                            std::max(12, static_cast<int>(H * 0.026f)), {240, 245, 255, 255},
                            colW, false, true);
        if (!td)
          continue;
        const int availH = (cardY + cardH - 12) - (listTop + 26);
        const int rowH = std::max(14, availH / 11);
        const int count = std::min(11, td->GetPlayerNum());
        for (int p = 0; p < count; ++p) {
          const int ry = listTop + 24 + p * rowH;
          const e_PlayerRole role = td->GetFormationEntry(p).role;
          const SDL_Color rc = pes13::RoleBadgeColor(role);
          const std::string tag = pes13::TurkishRoleTag(role);

          const int badgeW = std::max(28, static_cast<int>(colW * 0.13f));
          pes13::FillRectAlpha(dst, {colX, ry + 1, badgeW, rowH - 3}, rc.r, rc.g, rc.b, 235);
          pes13::DrawTextUTF8(dst, font, tag, colX + badgeW / 2, ry + 1, rowH - 5,
                              {18, 20, 24, 255}, badgeW - 2, true, false);

          PlayerData* pd = td->GetPlayerData(p);
          std::string fullName = pd->GetFirstName().empty()
                                     ? pd->GetLastName()
                                     : (pd->GetFirstName() + " " + pd->GetLastName());
          pes13::DrawTextUTF8(dst, font, fullName, colX + badgeW + 8, ry + 1, rowH - 4,
                              {238, 244, 252, 255}, colW - badgeW - 12, false, true);
        }
      }

      // 3. 9-slot PES 2013 Bottom Dock matching reference screenshot:
      // [0: Home Kit Box] [1: Home ✓]  [2: Ball] [3: Stadium] [4: BAŞLAMA VURUŞU] [5: GamePlan] [6: Settings]  [7: Away Kit Box] [8: Away ✓]
      for (int i = 0; i < kDockCount; ++i) {
        float dxp, dyp, dwp, dhp;
        GetDockRect(i, dxp, dyp, dwp, dhp);
        const SDL_Rect dr{
            static_cast<int>(W * dxp * 0.01f),
            static_cast<int>(H * dyp * 0.01f),
            static_cast<int>(W * dwp * 0.01f),
            static_cast<int>(H * dhp * 0.01f),
        };
        const bool sel = (i == dockIndex);
        const bool hov = (i == hoveredDock);
        const SDL_Color ringCol =
            sel ? SDL_Color{0, 212, 255, 255}
                : (hov ? SDL_Color{255, 224, 96, 245} : SDL_Color{150, 158, 174, 225});

        if (i == 0 || i == 7) {
          // Far-left Home Kit Box / Far-right Away Kit Box (live team kit colors + number badge)
          const SDL_Rect inner{dr.x + 2, dr.y + 2, dr.w - 4, dr.h - 4};
          pes13::FillRectAlpha(dst, dr, 24, 28, 36, 240);
          pes13::DrawKitSwatchIcon(dst, inner, (i == 0) ? homeKitPath : awayKitPath,
                                   (i == 0) ? homeFallbackCol : awayFallbackCol);
          pes13::DrawRectBorder(dst, dr, (sel || hov) ? 3 : 2, ringCol.r, ringCol.g, ringCol.b,
                                ringCol.a);
          const std::string tag =
              (i == 0) ? int_to_str(homeKit)
                       : (awayKit == 0 ? "O" : int_to_str(awayKit));
          pes13::FillRectAlpha(dst, {dr.x + dr.w - 17, dr.y + 3, 14, 14}, 10, 14, 22, 210);
          pes13::DrawTextUTF8(dst, font, tag, dr.x + dr.w - 10, dr.y + 3, 12,
                              {255, 224, 96, 255}, 12, true, false);
        } else if (i == 1 || i == 8) {
          // Left Gold Ready Checkmark [✓] & Right Silver Checkmark [✓]
          const bool readyGold = (i == 1) ? homeReady : awayReady;
          const SDL_Color top =
              readyGold ? SDL_Color{238, 178, 32, 248} : SDL_Color{188, 194, 204, 242};
          const SDL_Color bot =
              readyGold ? SDL_Color{174, 114, 14, 252} : SDL_Color{110, 116, 128, 245};
          pes13::DrawBevelPill(dst, dr, top, bot, ringCol, (sel || hov) ? 3 : 1);
          const int pad = std::max(8, dr.w / 6);
          pes13::BlitImage(dst, "media/menu/pes13/dock/check.png",
                           {dr.x + pad, dr.y + pad, dr.w - pad * 2, dr.h - pad * 2}, true, 255);
        } else if (i == 4) {
          // Center "BAŞLAMA VURUŞU" glossy blue pill matching reference screenshot
          const SDL_Color top =
              (sel || hov) ? SDL_Color{24, 148, 245, 252} : SDL_Color{16, 108, 196, 244};
          const SDL_Color bot =
              (sel || hov) ? SDL_Color{10, 82, 168, 255} : SDL_Color{8, 56, 126, 248};
          const SDL_Color brd = (sel || hov) ? SDL_Color{160, 236, 255, 255}
                                             : SDL_Color{90, 176, 238, 235};
          pes13::DrawBevelPill(dst, dr, top, bot, brd, (sel || hov) ? 3 : 2);
          pes13::DrawTextUTF8(dst, font, TR("pes13_kickoff"), dr.x + dr.w / 2,
                              dr.y + static_cast<int>(dr.h * 0.24f),
                              std::max(15, static_cast<int>(dr.h * 0.48f)),
                              {255, 255, 255, 255}, dr.w - 18, true, true);
        } else {
          // Icon square buttons: [2] Ball, [3] Stadium, [5] GamePlan, [6] Settings
          const char* iconPath = "media/menu/pes13/dock/ball.png";
          if (i == 3)
            iconPath = "media/menu/pes13/dock/stadium.png";
          else if (i == 5)
            iconPath = "media/menu/pes13/dock/gameplan.png";
          else if (i == 6)
            iconPath = "media/menu/pes13/dock/settings.png";

          const SDL_Color top = (sel || hov) ? SDL_Color{76, 148, 224, 248}
                                             : SDL_Color{164, 170, 180, 235};
          const SDL_Color bot = (sel || hov) ? SDL_Color{28, 74, 142, 250}
                                             : SDL_Color{78, 84, 94, 242};
          pes13::DrawBevelPill(dst, dr, top, bot, ringCol, (sel || hov) ? 3 : 1);
          const int pad = std::max(6, dr.w / 7);
          pes13::BlitImage(dst, iconPath,
                           {dr.x + pad, dr.y + pad, dr.w - pad * 2, dr.h - pad * 2}, true, 255);
        }
      }

      // Dock tooltip label centered right below active/hovered dock button
      const int activeIdx = (hoveredDock >= 0) ? hoveredDock : dockIndex;
      const char* tipKeys[9] = {
          "match_home_kit",    "pes13_home_tag",   "match_ball",
          "match_stadium",     "pes13_kickoff",    "pes13_plan_short",
          "match_options_title","match_away_kit",  "pes13_away_tag",
      };
      pes13::DrawTextUTF8(dst, font, TR(tipKeys[std::clamp(activeIdx, 0, 8)]), W / 2,
                          static_cast<int>(H * 0.946f), std::max(11, static_cast<int>(H * 0.022f)),
                          {198, 222, 250, 235}, 340, true, true);
    } else if (drawer == DrawerMode::Stadium) {
      // 4A. STADYUM Popup Modal matching screenshot (Stadium wide preview card + < Name > + Time/Weather)
      const SDL_Rect pan{static_cast<int>(W * 0.220f), static_cast<int>(H * 0.170f),
                         static_cast<int>(W * 0.560f), static_cast<int>(H * 0.655f)};
      pes13::FillRectAlpha(dst, pan, 20, 24, 30, 242);
      pes13::DrawRectBorder(dst, pan, 1, 96, 126, 166, 230);
      pes13::DrawGradientV(dst, {pan.x + 1, pan.y + 1, pan.w - 2, 40}, {52, 56, 64, 245},
                           {28, 30, 36, 245});
      pes13::DrawTextUTF8(dst, font, TR("pes13_stadium_short"), pan.x + pan.w / 2, pan.y + 9, 20,
                          {255, 255, 255, 255}, pan.w - 40, true, true);

      // Stadium preview image card + counter "X/18"
      const int imgX = pan.x + static_cast<int>(pan.w * 0.08f);
      const int imgW = static_cast<int>(pan.w * 0.84f);
      const int imgY = pan.y + 52;
      const int imgH = static_cast<int>(pan.h * 0.41f);
      pes13::FillRectAlpha(dst, {imgX, imgY, imgW, imgH}, 10, 14, 22, 255);
      const std::string stPreview =
          pes13::ResolveDbImage("media/menu/pes13/stadium_" + int_to_str(stadium) + ".jpg");
      pes13::BlitImage(dst, stPreview, {imgX, imgY, imgW, imgH}, false, 255);
      pes13::DrawRectBorder(dst, {imgX, imgY, imgW, imgH}, 1, 80, 108, 144, 220);
      pes13::FillRectAlpha(dst, {imgX + imgW - 68, imgY + 6, 62, 22}, 10, 14, 22, 195);
      pes13::DrawTextUTF8(dst, font, int_to_str(stadium + 1) + "/18", imgX + imgW - 37, imgY + 8,
                          16, {245, 250, 255, 255}, 56, true, true);

      // 4 selectable rows below preview: Stadium Name (< ... >), Süre, Hava Durumu, Geri/Tamam
      const int rowsTop = imgY + imgH + 14;
      const int rowH = std::max(34, (pan.y + pan.h - 16 - rowsTop) / 3);
      for (int r = 0; r < 3; ++r) {
        const SDL_Rect rr{imgX, rowsTop + r * rowH, imgW, rowH - 5};
        const bool active = (drawerRow == r);
        pes13::DrawBevelPill(
            dst, rr,
            active ? SDL_Color{22, 108, 196, 244} : SDL_Color{22, 24, 30, 232},
            active ? SDL_Color{12, 62, 128, 248} : SDL_Color{14, 16, 22, 238},
            active ? SDL_Color{0, 212, 255, 255} : SDL_Color{62, 72, 88, 210}, active ? 2 : 1);
        if (r == 0) {
          pes13::DrawTextUTF8(dst, font, "<", rr.x + 16, rr.y + 7, std::max(14, rowH - 18),
                              {120, 220, 255, 255}, 24, true, true);
          pes13::DrawTextUTF8(dst, font, TR(StadiumNameKey(stadium)), rr.x + rr.w / 2, rr.y + 7,
                              std::max(14, rowH - 18), {255, 255, 255, 255}, rr.w - 80, true, true);
          pes13::DrawTextUTF8(dst, font, ">", rr.x + rr.w - 16, rr.y + 7, std::max(14, rowH - 18),
                              {120, 220, 255, 255}, 24, true, true);
        } else if (r == 1) {
          pes13::DrawTextUTF8(dst, font, TR("match_timeofday"), rr.x + 16, rr.y + 7,
                              std::max(13, rowH - 19), {232, 240, 250, 255}, rr.w / 2, false, true);
          pes13::DrawTextUTF8(dst, font, "< " + TR(TimeNameKey(timeOfDay)) + " >",
                              rr.x + rr.w - 230, rr.y + 7, std::max(13, rowH - 19),
                              {255, 230, 120, 255}, 215, false, true);
        } else {
          pes13::DrawTextUTF8(dst, font, TR("match_weather"), rr.x + 16, rr.y + 7,
                              std::max(13, rowH - 19), {232, 240, 250, 255}, rr.w / 2, false, true);
          pes13::DrawTextUTF8(dst, font, "< " + TR(WeatherNameKey(weather)) + " >",
                              rr.x + rr.w - 230, rr.y + 7, std::max(13, rowH - 19),
                              {255, 230, 120, 255}, 215, false, true);
        }
      }
    } else if (drawer == DrawerMode::Ball) {
      // 4B. Top Türü Modal matching screenshot (Light Banner Header + Checkbox List of 5 Balls)
      const SDL_Rect pan{static_cast<int>(W * 0.240f), static_cast<int>(H * 0.175f),
                         static_cast<int>(W * 0.520f), static_cast<int>(H * 0.630f)};
      pes13::FillRectAlpha(dst, pan, 20, 24, 30, 242);
      pes13::DrawRectBorder(dst, pan, 1, 96, 126, 166, 230);
      pes13::DrawGradientV(dst, {pan.x + 1, pan.y + 1, pan.w - 2, 40}, {52, 56, 64, 245},
                           {28, 30, 36, 245});
      pes13::DrawTextUTF8(dst, font, TR("match_ball"), pan.x + pan.w / 2, pan.y + 9, 20,
                          {255, 255, 255, 255}, pan.w - 40, true, true);

      // Clean bright preview header strip matching reference screenshot
      const int banY = pan.y + 42;
      const int banH = static_cast<int>(pan.h * 0.24f);
      pes13::DrawGradientV(dst, {pan.x + 2, banY, pan.w - 4, banH}, {236, 240, 246, 252},
                           {204, 210, 220, 252});
      pes13::BlitImage(dst, "media/menu/pes13/ball_banner.png",
                       {pan.x + 8, banY + 4, pan.w - 16, banH - 8}, true, 255);
      pes13::DrawTextUTF8(dst, font, TR(BallNameKey(ball)), pan.x + 24, banY + banH / 2 - 11, 20,
                          {22, 34, 58, 255}, pan.w - 140, false, false);

      // 5 Checkable ball rows
      const int listTop = banY + banH + 14;
      const int rowH = std::max(34, (pan.y + pan.h - 14 - listTop) / 5);
      for (int r = 0; r < 5; ++r) {
        const SDL_Rect rr{pan.x + 22, listTop + r * rowH, pan.w - 44, rowH - 5};
        const bool active = (drawerRow == r);
        const bool checked = (ball == r);
        pes13::DrawBevelPill(
            dst, rr,
            active ? SDL_Color{22, 108, 196, 244} : SDL_Color{24, 28, 34, 232},
            active ? SDL_Color{12, 62, 128, 248} : SDL_Color{14, 16, 22, 238},
            active ? SDL_Color{0, 212, 255, 255} : SDL_Color{62, 72, 88, 205}, active ? 2 : 1);
        const SDL_Rect cb{rr.x + 12, rr.y + (rr.h - 20) / 2, 20, 20};
        pes13::FillRectAlpha(dst, cb, checked ? 26 : 168, checked ? 168 : 174,
                             checked ? 236 : 186, 245);
        pes13::DrawRectBorder(dst, cb, 1, 230, 240, 252, 240);
        if (checked) {
          pes13::BlitImage(dst, "media/menu/pes13/dock/check.png",
                           {cb.x + 2, cb.y + 2, cb.w - 4, cb.h - 4}, true, 255);
        }
        pes13::DrawTextUTF8(dst, font, TR(BallNameKey(r)), rr.x + 44, rr.y + 7,
                            std::max(13, rowH - 18), {245, 250, 255, 255}, rr.w - 56, false, true);
      }
    } else if (drawer == DrawerMode::Settings) {
      // 4C. Genel Ayarlar Popup Modal matching screenshot
      const SDL_Rect pan{static_cast<int>(W * 0.235f), static_cast<int>(H * 0.175f),
                         static_cast<int>(W * 0.530f), static_cast<int>(H * 0.640f)};
      pes13::FillRectAlpha(dst, pan, 20, 24, 30, 242);
      pes13::DrawRectBorder(dst, pan, 1, 96, 126, 166, 230);
      pes13::DrawGradientV(dst, {pan.x + 1, pan.y + 1, pan.w - 2, 40}, {52, 56, 64, 245},
                           {28, 30, 36, 245});
      pes13::DrawTextUTF8(dst, font, TR("match_options_title"), pan.x + pan.w / 2, pan.y + 9, 20,
                          {255, 255, 255, 255}, pan.w - 40, true, true);

      const std::string labels[6] = {
          TR("match_difficulty"), TR("match_duration"), TR("match_timeofday"),
          TR("match_weather"),    TR("match_commentary"), TR("match_away_plan"),
      };
      const std::string vals[6] = {
          GetDifficultyName(difficulty),
          TRF("match_duration_minutes_value",
              {std::to_string(static_cast<int>(std::round(matchDurationMinutes)))}),
          TR(TimeNameKey(timeOfDay)),
          TR(WeatherNameKey(weather)),
          TR(CommentaryNameKey(commentary)),
          away ? away->GetName() : "Open",
      };
      const int rowH = std::max(34, (pan.h - 68) / 6);
      for (int r = 0; r < 6; ++r) {
        const SDL_Rect rr{pan.x + 20, pan.y + 52 + r * rowH, pan.w - 40, rowH - 6};
        const bool active = (drawerRow == r);
        pes13::DrawBevelPill(
            dst, rr,
            active ? SDL_Color{22, 108, 196, 244} : SDL_Color{24, 28, 34, 232},
            active ? SDL_Color{12, 62, 128, 248} : SDL_Color{14, 16, 22, 238},
            active ? SDL_Color{0, 212, 255, 255} : SDL_Color{62, 72, 88, 205}, active ? 2 : 1);
        pes13::DrawTextUTF8(dst, font, labels[r], rr.x + 14, rr.y + 7, std::max(12, rowH - 19),
                            {236, 244, 255, 255}, rr.w / 2, false, true);
        const std::string valStr = (r < 5) ? ("<  " + vals[r] + "  >") : (vals[r] + " >");
        pes13::DrawTextUTF8(dst, font, valStr, rr.x + rr.w - 245, rr.y + 7,
                            std::max(12, rowH - 19), {255, 228, 118, 255}, 230, false, true);
      }
    }

    // Bottom-left discrete Back / Close pill [Esc Geri]
    float bx, by, bw, bh;
    GetBackButtonRect(bx, by, bw, bh);
    const SDL_Rect backR{
        static_cast<int>(W * bx * 0.01f),
        static_cast<int>(H * by * 0.01f),
        static_cast<int>(W * bw * 0.01f),
        static_cast<int>(H * bh * 0.01f),
    };
    pes13::DrawBevelPill(
        dst, backR,
        hoveredBack ? SDL_Color{56, 112, 186, 238} : SDL_Color{26, 32, 44, 218},
        {14, 18, 26, 228},
        hoveredBack ? SDL_Color{0, 212, 255, 250} : SDL_Color{88, 102, 128, 200}, 1);
    pes13::DrawTextUTF8(dst, font,
                        drawer != DrawerMode::None ? ("Esc  " + TR("action_ok"))
                                                   : ("Esc  " + TR("action_back")),
                        backR.x + backR.w / 2, backR.y + 4,
                        std::max(11, backR.h - 10), {232, 240, 252, 255}, backR.w - 10, true, true);
  });
}

void MatchOptionsPage::StepSettingRow(int row, int delta) {
  if (drawer == DrawerMode::Stadium) {
    if (row == 0)
      stadium = ((stadium + delta) % 18 + 18) % 18;
    else if (row == 1)
      timeOfDay = ((timeOfDay + delta) % 3 + 3) % 3;
    else
      weather = ((weather + delta) % 3 + 3) % 3;
    windowManager->PlayHoverSound();
    needsRedraw = true;
    return;
  }
  if (drawer == DrawerMode::Ball) {
    ball = ((row >= 0 && delta == 0) ? row : (((ball + delta) % 5 + 5) % 5));
    drawerRow = ball;
    windowManager->PlayClickSound();
    needsRedraw = true;
    return;
  }
  if (drawer == DrawerMode::Settings) {
    if (row == 0) {
      int step = clamp(static_cast<int>(std::lround(difficulty * 4.0f)) + delta, 0, 4);
      difficulty = static_cast<float>(step) / 4.0f;
    } else if (row == 1) {
      int step = clamp(
          static_cast<int>(std::lround(MatchDurationSliderFromMinutes(matchDurationMinutes) *
                                       static_cast<float>(kMatchDurationSliderSteps - 1))) +
              delta,
          0, kMatchDurationSliderSteps - 1);
      matchDurationMinutes = MatchDurationMinutesFromSlider(
          static_cast<float>(step) / static_cast<float>(kMatchDurationSliderSteps - 1));
    } else if (row == 2) {
      timeOfDay = ((timeOfDay + delta) % 3 + 3) % 3;
    } else if (row == 3) {
      weather = ((weather + delta) % 3 + 3) % 3;
    } else if (row == 4) {
      commentary = ((commentary + delta) % 2 + 2) % 2;
    }
    windowManager->PlayHoverSound();
    needsRedraw = true;
  }
}

void MatchOptionsPage::ActivateDockItem(int index) {
  const bool onlineGuest = onlineFlow && !online::OnlineSession::GetInstance().IsHost();
  if (onlineGuest && (index == 2 || index == 3 || index == 6)) {
    // Only room host may change Ball, Stadium/Time/Weather, and Match Settings online
    windowManager->PlayClickSound();
    return;
  }
  windowManager->PlayClickSound();
  switch (index) {
    case 0:
      // Leftmost box: cycle Home Kit live (1 -> 2 -> 3)
      homeKit = (homeKit % 3) + 1;
      GetMenuTask()->SetTeamKitNum(0, homeKit);
      needsRedraw = true;
      break;
    case 1:
      // Left checkmark box: confirm home readiness & jump to Kickoff
      homeReady = true;
      dockIndex = 4;
      needsRedraw = true;
      break;
    case 2:
      drawer = DrawerMode::Ball;
      drawerRow = ball;
      needsRedraw = true;
      break;
    case 3:
      drawer = DrawerMode::Stadium;
      drawerRow = 0;
      needsRedraw = true;
      break;
    case 4:
      GoLoadingMatchPage();
      break;
    case 5:
      OpenGamePlan(0);
      break;
    case 6:
      drawer = DrawerMode::Settings;
      drawerRow = 0;
      needsRedraw = true;
      break;
    case 7:
      // Far-right box: cycle Away Kit live (0=Auto -> 1 -> 2 -> 3)
      awayKit = (awayKit + 1) % 4;
      GetMenuTask()->SetTeamKitNum(1, awayKit);
      needsRedraw = true;
      break;
    case 8:
      // Right checkmark box: toggle away confirm & focus Kickoff
      awayReady = true;
      dockIndex = 4;
      needsRedraw = true;
      break;
    default:
      break;
  }
}

void MatchOptionsPage::OpenGamePlan(int teamSlot) {
  SaveOptionsToConfig();
  Properties props;
  props.SetInt("teamID", teamSlot);
  CreatePage((int)e_PageID_GamePlan, props);
}

void MatchOptionsPage::Process() {
  Gui2Page::Process();

  if (matchLaunching) {
    return;
  }

  if (onlineFlow) {
    auto& sess = online::OnlineSession::GetInstance();
    const unsigned long pollNow_ms = EnvironmentManager::GetInstance().GetTime_ms();
    if (pollNow_ms >= lastOnlinePoll_ms + 800) {
      lastOnlinePoll_ms = pollNow_ms;
      sess.PollCurrentRoomAsync();
    }
    int t1 = 0;
    int t2 = 0;
    bool isH = false;
    const bool p2pTriggered = sess.ConsumePendingMatchLaunch(t1, t2, isH);
    const auto rm = sess.GetCurrentRoom();
    std::string dropReason;
    if (!p2pTriggered && (sess.ConsumeForceReturnToOnlineLobby(dropReason) ||
                          rm.roomId.empty() || rm.status == "waiting")) {
      GetMenuTask()->ClearPreMatchTeamData();
      Properties properties;
      CreatePage((int)e_PageID_Online, properties);
      return;
    }
    if (p2pTriggered || rm.status == "in_match") {
      if (GetGameTask() && GetGameTask()->GetMatch() != nullptr) {
        return;
      }
      if (rm.hostTeamId > 0 && rm.guestTeamId > 0) {
        GetMenuTask()->SetTeamIDs(std::to_string(rm.hostTeamId), std::to_string(rm.guestTeamId));
      }
      if (rm.status == "in_match") {
        pes13::ApplyOnlineRoomMatchSettings(rm, false);
      }
      sess.MarkInOnlineMatch();
      GoLoadingMatchPage();
      return;
    }
    const uint64_t ver = sess.GetStateVersion();
    if (ver != lastOnlineStateVersion) {
      lastOnlineStateVersion = ver;
      const std::string curH = std::to_string(GetMenuTask()->GetTeamID(0));
      const std::string curA = std::to_string(GetMenuTask()->GetTeamID(1));
      const std::string nextH = (rm.hostTeamId <= 0) ? curH : std::to_string(rm.hostTeamId);
      const std::string nextA = (rm.guestTeamId <= 0) ? curA : std::to_string(rm.guestTeamId);
      if (nextH != curH || nextA != curA) {
        GetMenuTask()->SetTeamIDs(nextH, nextA);
        homeLeagueName = QueryLeagueNameForTeam(GetMenuTask()->GetTeamID(0));
        awayLeagueName = QueryLeagueNameForTeam(GetMenuTask()->GetTeamID(1));
        needsRedraw = true;
      }
      if (!sess.IsHost()) {
        // Keep guest's stadium, time of day, weather, ball & kits strictly synced with host
        pes13::ApplyOnlineRoomMatchSettings(rm, false);
        const int nextStadium = std::clamp(rm.matchStadium, 0, 17);
        const int nextBall = std::clamp(rm.matchBall, 0, 4);
        const int nextTime = std::clamp(rm.matchTimeOfDay, 0, 2);
        const int nextWeather = std::clamp(rm.matchWeather, 0, 2);
        if (stadium != nextStadium || ball != nextBall || timeOfDay != nextTime ||
            weather != nextWeather || homeKit != rm.homeKit || awayKit != rm.awayKit) {
          stadium = nextStadium;
          ball = nextBall;
          timeOfDay = nextTime;
          weather = nextWeather;
          homeKit = rm.homeKit;
          awayKit = rm.awayKit;
          needsRedraw = true;
        }
      }
    }
  }

  if (!autoAdvanceTriggered && MenuSmokeAutoQuickMatchEnabled() &&
      EnvironmentManager::GetInstance().GetTime_ms() >=
          pageCreatedTime_ms + kMenuSmokeAdvanceDelay_ms) {
    autoAdvanceTriggered = true;
    printf("[menu-smoke] Match options confirmed, starting match load\n");
    GoLoadingMatchPage();
    return;
  }

  const pes13::MouseState mouse = pes13::PollMouse(windowManager, prevMouseDown);
  const bool mouseMoved =
      (prevMouseX >= 0.0f) &&
      (std::fabs(mouse.x - prevMouseX) > 0.15f || std::fabs(mouse.y - prevMouseY) > 0.15f);
  if (mouse.inBounds) {
    prevMouseX = mouse.x;
    prevMouseY = mouse.y;
  }
  const bool nowHoverMusic = pes13::HitRect(mouse, 3.2f, 3.2f, 25.5f, 5.0f);
  if ((mouseMoved || mouse.clicked) && nowHoverMusic != hoveredMusicPill) {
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

  float bx, by, bw, bh;
  GetBackButtonRect(bx, by, bw, bh);
  const bool nowHoverBack = pes13::HitRect(mouse, bx, by, bw, bh);
  if ((mouseMoved || mouse.clicked) && nowHoverBack != hoveredBack) {
    hoveredBack = nowHoverBack;
    needsRedraw = true;
  }
  if (mouse.clicked && nowHoverBack) {
    windowManager->PlayClickSound();
    if (drawer != DrawerMode::None) {
      drawer = DrawerMode::None;
      needsRedraw = true;
    } else {
      GetMenuTask()->ClearPreMatchTeamData();
      GoBack();
    }
    return;
  }

  // Handle modal clicks/hover if open (hover only tracks active pointer movement so keyboard/gamepad never snaps back)
  if (drawer != DrawerMode::None) {
    if (drawer == DrawerMode::Stadium && pes13::HitRect(mouse, 26.5f, 53.0f, 47.0f, 27.5f)) {
      const int r = clamp(static_cast<int>((mouse.y - 53.0f) / 9.2f), 0, 2);
      if ((mouseMoved || mouse.clicked) && drawerRow != r) {
        drawerRow = r;
        windowManager->PlayHoverSound();
        needsRedraw = true;
      }
      if (mouse.clicked) {
        StepSettingRow(r, (mouse.x < 50.0f) ? -1 : 1);
        return;
      }
    } else if (drawer == DrawerMode::Ball && pes13::HitRect(mouse, 25.5f, 41.5f, 49.0f, 37.0f)) {
      const int r = clamp(static_cast<int>((mouse.y - 41.5f) / 7.4f), 0, 4);
      if ((mouseMoved || mouse.clicked) && drawerRow != r) {
        drawerRow = r;
        windowManager->PlayHoverSound();
        needsRedraw = true;
      }
      if (mouse.clicked) {
        StepSettingRow(r, 0);
        return;
      }
    } else if (drawer == DrawerMode::Settings &&
               pes13::HitRect(mouse, 24.8f, 24.5f, 50.4f, 55.0f)) {
      const int r = clamp(static_cast<int>((mouse.y - 24.5f) / 9.1f), 0, 5);
      if ((mouseMoved || mouse.clicked) && drawerRow != r) {
        drawerRow = r;
        windowManager->PlayHoverSound();
        needsRedraw = true;
      }
      if (mouse.clicked) {
        if (r == 5) {
          OpenGamePlan(1);
          return;
        }
        StepSettingRow(r, (mouse.x < 62.0f) ? -1 : 1);
        return;
      }
    } else if (mouse.clicked) {
      drawer = DrawerMode::None;
      windowManager->PlayClickSound();
      needsRedraw = true;
      return;
    }

    const unsigned long now_ms = EnvironmentManager::GetInstance().GetTime_ms();
    if (needsRedraw || now_ms >= lastEqTick_ms + 150)
      RenderCanvas();
    return;
  }

  int nowDock = -1;
  for (int i = 0; i < kDockCount; ++i) {
    float dx, dy, dw, dh;
    GetDockRect(i, dx, dy, dw, dh);
    if (pes13::HitRect(mouse, dx, dy, dw, dh)) {
      nowDock = i;
      break;
    }
  }
  if ((mouseMoved || mouse.clicked) && nowDock != hoveredDock) {
    hoveredDock = nowDock;
    if (hoveredDock >= 0) {
      dockIndex = hoveredDock;
      windowManager->PlayHoverSound();
    }
    needsRedraw = true;
  }
  if (mouse.clicked && nowDock >= 0) {
    dockIndex = nowDock;
    ActivateDockItem(nowDock);
    return;
  }

  const unsigned long now_ms = EnvironmentManager::GetInstance().GetTime_ms();
  if (needsRedraw || now_ms >= lastEqTick_ms + 150) {
    RenderCanvas();
  }
}

void MatchOptionsPage::ProcessKeyboardEvent(KeyboardEvent* event) {
  if (event->GetKeyOnce(SDLK_M)) {
    windowManager->PlayClickSound();
    if (GetGameTask() && GetGameTask()->GetMenuScene())
      GetGameTask()->GetMenuScene()->NextTrack();
    needsRedraw = true;
    event->Accept();
    return;
  }
  event->Ignore();
}

void MatchOptionsPage::ProcessWindowingEvent(WindowingEvent* event) {
  if (event->IsTabNext() || event->IsTabPrev()) {
    const int d = event->IsTabNext() ? 1 : -1;
    if (drawer != DrawerMode::None) {
      const int maxRows = (drawer == DrawerMode::Stadium) ? 3 : (drawer == DrawerMode::Ball ? 5 : 6);
      drawerRow = ((drawerRow + d) % maxRows + maxRows) % maxRows;
    } else {
      dockIndex = ((dockIndex + d) % kDockCount + kDockCount) % kDockCount;
    }
    windowManager->PlayHoverSound();
    needsRedraw = true;
    event->Accept();
    return;
  }
  const Vector3 dir = event->GetDirection();
  if (drawer != DrawerMode::None) {
    const int maxRows = (drawer == DrawerMode::Stadium) ? 3 : (drawer == DrawerMode::Ball ? 5 : 6);
    if (fabs(dir.coords[1]) > 0.5f) {
      const int d = (dir.coords[1] > 0.5f) ? 1 : -1;
      drawerRow = ((drawerRow + d) % maxRows + maxRows) % maxRows;
      if (drawer == DrawerMode::Ball) {
        ball = drawerRow;
      }
      windowManager->PlayHoverSound();
      needsRedraw = true;
      event->Accept();
      return;
    }
    if (fabs(dir.coords[0]) > 0.5f) {
      StepSettingRow(drawerRow, (dir.coords[0] > 0.5f) ? 1 : -1);
      event->Accept();
      return;
    }
    if (event->IsActivate()) {
      if (drawer == DrawerMode::Settings && drawerRow == 5) {
        OpenGamePlan(1);
        event->Accept();
        return;
      }
      if (drawer == DrawerMode::Ball) {
        ball = drawerRow;
      }
      drawer = DrawerMode::None;
      windowManager->PlayClickSound();
      needsRedraw = true;
      event->Accept();
      return;
    }
    if (event->IsEscape()) {
      drawer = DrawerMode::None;
      windowManager->PlayClickSound();
      needsRedraw = true;
      event->Accept();
      return;
    }
    event->Ignore();
    return;
  }

  if (fabs(dir.coords[0]) > 0.5f) {
    const int d = (dir.coords[0] > 0.5f) ? 1 : -1;
    dockIndex = ((dockIndex + d) % kDockCount + kDockCount) % kDockCount;
    windowManager->PlayHoverSound();
    needsRedraw = true;
    event->Accept();
    return;
  }
  if (fabs(dir.coords[1]) > 0.5f && (dockIndex == 0 || dockIndex == 7)) {
    const int d = (dir.coords[1] > 0.5f) ? -1 : 1;
    if (dockIndex == 0) {
      homeKit = ((homeKit - 1 + d) % 3 + 3) % 3 + 1;
      GetMenuTask()->SetTeamKitNum(0, homeKit);
    } else {
      awayKit = ((awayKit + d) % 4 + 4) % 4;
      GetMenuTask()->SetTeamKitNum(1, awayKit);
    }
    windowManager->PlayHoverSound();
    needsRedraw = true;
    event->Accept();
    return;
  }
  if (event->IsActivate()) {
    ActivateDockItem(dockIndex);
    event->Accept();
    return;
  }
  if (event->IsEscape()) {
    windowManager->PlayClickSound();
    GetMenuTask()->ClearPreMatchTeamData();
    GoBack();
    event->Accept();
    return;
  }
  event->Ignore();
}

void MatchOptionsPage::GoLoadingMatchPage() {
  if (matchLaunching) {
    return;
  }
  if (GetGameTask() && GetGameTask()->GetMatch() != nullptr) {
    return;
  }
  matchLaunching = true;
  if (!onlineFlow ||
      online::OnlineSession::GetInstance().GetCurrentRoom().status != "in_match" ||
      online::OnlineSession::GetInstance().IsHost()) {
    SaveOptionsToConfig();
  }
  if (onlineFlow) {
    auto& sess = online::OnlineSession::GetInstance();
    if (sess.GetCurrentRoom().status == "in_match") {
      sess.MarkInOnlineMatch();
    } else {
      if (sess.IsHost()) {
        const int durTenths = static_cast<int>(matchDurationMinutes * 10.0f + 0.5f);
        const int diffTenths = static_cast<int>(difficulty * 100.0f + 0.5f);
        sess.PublishMatchOptions(durTenths, diffTenths, stadium, ball, timeOfDay, weather, homeKit,
                                 awayKit);
      }
      sess.LaunchOnlineMatchNowAsync();
    }
  } else if (GetConfiguration()->GetBool("menu_smoke_test_online_guest", false)) {
    online::OnlineSession::GetInstance().EnterSmokeOnlineGuestMode();
  }
  Properties properties;
  CreatePage((int)e_PageID_LoadingMatch, properties);
}
