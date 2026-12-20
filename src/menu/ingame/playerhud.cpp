#include "playerhud.hpp"

#include <algorithm>
#include <cmath>
#include <string>

#include <filesystem>

#include "../../data/playerdata.hpp"
#include "../../main.hpp"
#include "../../onthepitch/humangamer.hpp"
#include "../../onthepitch/match.hpp"
#include "../../onthepitch/player/controller/humancontroller.hpp"
#include "../../onthepitch/player/player.hpp"
#include "../../onthepitch/team.hpp"
#include "../../utils.hpp"
#include "base/sdl_surface.hpp"
#include "utils/gui2/windowmanager.hpp"

using namespace blunted;

namespace {

std::string BuildOverheadFullName(const PlayerData* pd) {
  if (!pd)
    return "";
  std::string first = pd->GetFirstName();
  std::string last = pd->GetLastName();
  while (!first.empty() && first.front() == ' ')
    first.erase(first.begin());
  while (!first.empty() && first.back() == ' ')
    first.pop_back();
  while (!last.empty() && last.front() == ' ')
    last.erase(last.begin());
  while (!last.empty() && last.back() == ' ')
    last.pop_back();
  if (!first.empty() && !last.empty())
    return first + " " + last;
  return !last.empty() ? last : first;
}

TTF_Font* LoadPes13OverheadFont() {
  const char* candidates[] = {
      "C:/Windows/Fonts/segoeuib.ttf",
      "C:/Windows/Fonts/arialbd.ttf",
      "media/fonts/alegreya/AlegreyaSans-ExtraBold.ttf",
  };
  for (const char* p : candidates) {
    if (std::filesystem::exists(p)) {
      TTF_Font* f = TTF_OpenFont(p, 21);
      if (f)
        return f;
    }
  }
  return nullptr;
}

}  // namespace

Gui2PlayerHUD::Gui2PlayerHUD(Gui2WindowManager* windowManager, Match* match)
    : Gui2View(windowManager, "player_hud", 0, 0, 100, 100), match(match) {
  Vector3 textColor = 255;
  Vector3 textOutlineColor = 0;

  // Translucent backing plates
  for (int t = 0; t < 2; t++) {
    const float bgX = (t == 0) ? 1.5f : 73.5f;
    hudBackingImage[t] =
        new Gui2Image(windowManager, "hud_player" + int_to_str(t) + "_bg", bgX, 91.5f, 25.0f, 6.2f);
    this->AddView(hudBackingImage[t]);
    hudBackingImage[t]->Hide();

    boost::intrusive_ptr<Image2D> bgImg = hudBackingImage[t]->GetImage2D();
    if (bgImg) {
      Vector3 bgSize = bgImg->GetSize();
      int w = static_cast<int>(bgSize.coords[0]);
      int h = static_cast<int>(bgSize.coords[1]);
      if (w > 4 && h > 2) {
        Vector3 topPlate(18, 32, 56);
        Vector3 bottomPlate(8, 14, 24);
        for (int row = 0; row < h; row++) {
          float frac = (h > 1) ? static_cast<float>(row) / static_cast<float>(h - 1) : 0.0f;
          bgImg->DrawRectangle(0, row, w, 1, topPlate * (1.0f - frac) + bottomPlate * frac, 210);
        }
        Vector3 accent = (t == 0) ? Vector3(0, 198, 255) : Vector3(255, 196, 0);
        bgImg->DrawRectangle(0, 0, 4, h, accent, 255);
        bgImg->DrawRectangle(0, 0, w, 1, accent, 230);
        bgImg->DrawRectangle(0, h - 1, w, 1, Vector3(36, 62, 102), 230);
        bgImg->DrawRectangle(w - 1, 0, 1, h, Vector3(36, 62, 102), 200);
        bgImg->OnChange();
      }
    }
  }

  // Left Player Panel (Team 0)
  roleCaption[0] = new Gui2Caption(windowManager, "hud_player0_role", 2.2f, 92.2f, 4.5f, 2.8f, "");
  roleCaption[0]->SetColor(Vector3(255, 210, 40));
  roleCaption[0]->SetOutlineColor(textOutlineColor);
  this->AddView(roleCaption[0]);
  roleCaption[0]->Hide();

  playerNameCaption[0] =
      new Gui2Caption(windowManager, "hud_player0_name", 6.8f, 92.2f, 15.2f, 2.8f, "");
  playerNameCaption[0]->SetColor(textColor);
  playerNameCaption[0]->SetOutlineColor(textOutlineColor);
  this->AddView(playerNameCaption[0]);
  playerNameCaption[0]->Hide();

  conditionCaption[0] =
      new Gui2Caption(windowManager, "hud_player0_cond", 22.0f, 92.2f, 3.8f, 2.8f, "");
  conditionCaption[0]->SetOutlineColor(textOutlineColor);
  this->AddView(conditionCaption[0]);
  conditionCaption[0]->Hide();

  staminaBgImage[0] = new Gui2Image(windowManager, "hud_player0_stm_bg", 2.2f, 95.3f, 23.6f, 1.6f);
  this->AddView(staminaBgImage[0]);
  staminaBgImage[0]->Hide();

  staminaImage[0] = new Gui2Image(windowManager, "hud_player0_stm", 2.2f, 95.3f, 23.6f, 1.6f);
  this->AddView(staminaImage[0]);
  staminaImage[0]->Hide();

  powerGaugeBgImage[0] =
      new Gui2Image(windowManager, "hud_player0_power_bg", 0.0f, 0.0f, 5.8f, 0.65f);
  this->AddView(powerGaugeBgImage[0]);
  powerGaugeBgImage[0]->Hide();

  powerGaugeImage[0] = new Gui2Image(windowManager, "hud_player0_power", 0.0f, 0.0f, 5.8f, 0.65f);
  this->AddView(powerGaugeImage[0]);
  powerGaugeImage[0]->Hide();

  // Right Player Panel (Team 1)
  roleCaption[1] = new Gui2Caption(windowManager, "hud_player1_role", 74.2f, 92.2f, 4.5f, 2.8f, "");
  roleCaption[1]->SetColor(Vector3(255, 210, 40));
  roleCaption[1]->SetOutlineColor(textOutlineColor);
  this->AddView(roleCaption[1]);
  roleCaption[1]->Hide();

  playerNameCaption[1] =
      new Gui2Caption(windowManager, "hud_player1_name", 78.8f, 92.2f, 15.2f, 2.8f, "");
  playerNameCaption[1]->SetColor(textColor);
  playerNameCaption[1]->SetOutlineColor(textOutlineColor);
  this->AddView(playerNameCaption[1]);
  playerNameCaption[1]->Hide();

  conditionCaption[1] =
      new Gui2Caption(windowManager, "hud_player1_cond", 94.0f, 92.2f, 3.8f, 2.8f, "");
  conditionCaption[1]->SetOutlineColor(textOutlineColor);
  this->AddView(conditionCaption[1]);
  conditionCaption[1]->Hide();

  staminaBgImage[1] = new Gui2Image(windowManager, "hud_player1_stm_bg", 74.2f, 95.3f, 23.6f, 1.6f);
  this->AddView(staminaBgImage[1]);
  staminaBgImage[1]->Hide();

  staminaImage[1] = new Gui2Image(windowManager, "hud_player1_stm", 74.2f, 95.3f, 23.6f, 1.6f);
  this->AddView(staminaImage[1]);
  staminaImage[1]->Hide();

  powerGaugeBgImage[1] =
      new Gui2Image(windowManager, "hud_player1_power_bg", 0.0f, 0.0f, 5.8f, 0.65f);
  this->AddView(powerGaugeBgImage[1]);
  powerGaugeBgImage[1]->Hide();

  powerGaugeImage[1] = new Gui2Image(windowManager, "hud_player1_power", 0.0f, 0.0f, 5.8f, 0.65f);
  this->AddView(powerGaugeImage[1]);
  powerGaugeImage[1]->Hide();

  auto drawSlotBackground = [](Gui2Image* bgView) {
    if (!bgView || !bgView->GetImage2D())
      return;
    boost::intrusive_ptr<Image2D> img = bgView->GetImage2D();
    Vector3 sz = img->GetSize();
    int w = static_cast<int>(sz.coords[0]);
    int h = static_cast<int>(sz.coords[1]);
    if (w > 2 && h > 2) {
      img->DrawRectangle(0, 0, w, h, Vector3(20, 20, 20), 170);
      img->DrawRectangle(0, 0, w, 1, Vector3(0, 0, 0), 210);
      img->DrawRectangle(0, h - 1, w, 1, Vector3(0, 0, 0), 250);
      img->DrawRectangle(0, 0, 1, h, Vector3(0, 0, 0), 250);
      img->DrawRectangle(w - 1, 0, 1, h, Vector3(0, 0, 0), 210);
      img->OnChange();
    }
  };

  overheadFont = LoadPes13OverheadFont();
  for (int i = 0; i < 2; i++) {
    drawSlotBackground(staminaBgImage[i]);
    drawSlotBackground(powerGaugeBgImage[i]);
    // PES 2013 timed-finish sweet-spot markers (62%-74%) on power bar background
    if (powerGaugeBgImage[i] && powerGaugeBgImage[i]->GetImage2D()) {
      boost::intrusive_ptr<Image2D> pbg = powerGaugeBgImage[i]->GetImage2D();
      const Vector3 sz = pbg->GetSize();
      const int pw = static_cast<int>(sz.coords[0]);
      const int ph = static_cast<int>(sz.coords[1]);
      if (pw > 10 && ph > 2) {
        const int x0 = static_cast<int>(pw * 0.62f);
        const int x1 = std::min(pw - 2, std::max(x0 + 2, static_cast<int>(pw * 0.74f)));
        pbg->DrawRectangle(x0, 0, x1 - x0, 1, Vector3(90, 245, 255), 245);
        pbg->DrawRectangle(x0, ph - 1, x1 - x0, 1, Vector3(90, 245, 255), 245);
        pbg->OnChange();
      }
    }
    overheadCursorImage[i] =
        new Gui2Image(windowManager, "hud_overhead_cursor_" + int_to_str(i), 0.0f, 0.0f, 24.0f, 5.8f);
    this->AddView(overheadCursorImage[i]);
    overheadCursorImage[i]->Hide();
    lastStamina[i] = -1.0f;
    lastPowerGauge[i] = -1.0f;
    lastStaminaColorBand[i] = -1;
    lastPowerColorBand[i] = -1;
  }

  auto drawSoftDisc = [](Gui2Image* view, const Vector3& col, int peakAlpha) {
    if (!view || !view->GetImage2D())
      return;
    auto img = view->GetImage2D();
    const Vector3 s = img->GetSize();
    const int w = std::max(1, static_cast<int>(s.coords[0]));
    const int h = std::max(1, static_cast<int>(s.coords[1]));
    img->DrawRectangle(0, 0, w, h, Vector3(0, 0, 0), 0);
    const float cx = (w - 1) * 0.5f;
    const float cy = (h - 1) * 0.5f;
    const float rx = std::max(1.0f, w * 0.5f);
    const float ry = std::max(1.0f, h * 0.5f);
    for (int y = 0; y < h; ++y) {
      for (int x = 0; x < w; ++x) {
        const float dx = (x - cx) / rx;
        const float dy = (y - cy) / ry;
        const float d2 = dx * dx + dy * dy;
        if (d2 >= 1.0f)
          continue;
        const float falloff = (1.0f - d2);
        const int a = static_cast<int>(peakAlpha * falloff * falloff);
        if (a > 0) {
          img->PutPixel(x, y, col, a);
        }
      }
    }
    img->OnChange();
  };

  // Initialize pooled Shot Trail soft circular wisps (never blocky rectangles)
  for (int i = 0; i < kTrailPoints; ++i) {
    const float sz = 0.72f - i * 0.08f;
    shotTrailImage[i] =
        new Gui2Image(windowManager, "hud_shot_trail_" + int_to_str(i), 0.0f, 0.0f, sz, sz * 1.35f);
    this->AddView(shotTrailImage[i]);
    const int alpha = std::max(14, 72 - i * 11);
    const Vector3 col = (i < 2) ? Vector3(240, 250, 255) : Vector3(130, 225, 255);
    drawSoftDisc(shotTrailImage[i], col, alpha);
    shotTrailImage[i]->Hide();
    trailValid[i] = false;
  }

  // Initialize pooled Goal Confetti sprites (small tilted-feel circles/dots)
  static const Vector3 kConfettiPalette[5] = {
      Vector3(255, 215, 0),   Vector3(0, 210, 255),  Vector3(255, 70, 120),
      Vector3(120, 255, 140), Vector3(255, 255, 255)};
  for (int i = 0; i < kConfettiCount; ++i) {
    confettiImage[i] =
        new Gui2Image(windowManager, "hud_confetti_" + int_to_str(i), 0.0f, 0.0f, 0.55f, 0.90f);
    this->AddView(confettiImage[i]);
    drawSoftDisc(confettiImage[i], kConfettiPalette[i % 5], 210);
    confettiImage[i]->Hide();
  }

  // Initialize pooled Rain Splash soft tiny droplets
  for (int i = 0; i < 2; ++i) {
    rainSplashImage[i] =
        new Gui2Image(windowManager, "hud_rain_splash_" + int_to_str(i), 0.0f, 0.0f, 0.50f, 0.50f);
    this->AddView(rainSplashImage[i]);
    drawSoftDisc(rainSplashImage[i], Vector3(220, 240, 255), 85);
    rainSplashImage[i]->Hide();
  }

  this->Show();
}

Gui2PlayerHUD::~Gui2PlayerHUD() {
  if (overheadFont) {
    TTF_CloseFont(overheadFont);
    overheadFont = nullptr;
  }
}

void Gui2PlayerHUD::RenderOverheadCursorBitmap(int teamIndex, const std::string& fullName) {
  if (teamIndex < 0 || teamIndex > 1 || !overheadCursorImage[teamIndex])
    return;
  boost::intrusive_ptr<Image2D> img = overheadCursorImage[teamIndex]->GetImage2D();
  if (!img)
    return;

  auto surfaceRes = img->GetImage();
  if (!surfaceRes)
    return;
  surfaceRes->resourceMutex.lock();
  SDL_Surface* dst = surfaceRes->GetResource() ? surfaceRes->GetResource()->GetData() : nullptr;
  if (!dst || dst->w < 16 || dst->h < 16) {
    surfaceRes->resourceMutex.unlock();
    return;
  }

  SDL_LockSurface(dst);
  const Uint32 clearPx = SDL_MapSurfaceRGBA(dst, 0, 0, 0, 0);
  Uint32* px = static_cast<Uint32*>(dst->pixels);
  const int pitchWords = dst->pitch / 4;
  for (int y = 0; y < dst->h; ++y) {
    for (int x = 0; x < dst->w; ++x) {
      px[y * pitchWords + x] = clearPx;
    }
  }
  SDL_UnlockSurface(dst);

  TTF_Font* font = overheadFont ? overheadFont : windowManager->GetStyle()->GetFont(e_TextType_Default);
  int textH = 0;
  if (font && !fullName.empty()) {
    SDL_Surface* outlineSurf = TTF_RenderUTF8_Blended(font, fullName.c_str(), {0, 0, 0, 255});
    SDL_Surface* fgSurf = TTF_RenderUTF8_Blended(font, fullName.c_str(), {252, 254, 255, 255});
    if (outlineSurf && fgSurf) {
      const float scale = std::min(1.0f, static_cast<float>(dst->w - 14) /
                                             std::max(1, fgSurf->w));
      const int drawW = std::max(1, static_cast<int>(fgSurf->w * scale));
      const int drawH = std::max(12, static_cast<int>(fgSurf->h * scale));
      const int tx = (dst->w - drawW) / 2;
      const int ty = std::max(2, (dst->h - drawH - 12) / 2);
      textH = ty + drawH;

      const int offsets[8][2] = {{-1, -1}, {0, -1}, {1, -1}, {-1, 0},
                                 {1, 0},   {-1, 1}, {0, 1},  {1, 1}};
      for (int o = 0; o < 8; ++o) {
        SDL_Rect r{tx + offsets[o][0], ty + offsets[o][1], drawW, drawH};
        SDL_BlitSurfaceScaled(outlineSurf, nullptr, dst, &r, SDL_SCALEMODE_LINEAR);
      }
      SDL_Rect mainR{tx, ty, drawW, drawH};
      SDL_BlitSurfaceScaled(fgSurf, nullptr, dst, &mainR, SDL_SCALEMODE_LINEAR);
    }
    if (outlineSurf)
      SDL_DestroySurface(outlineSurf);
    if (fgSurf)
      SDL_DestroySurface(fgSurf);
  }

  // Thin horizontal PES 2013 glowing cursor bar directly under the name
  const Uint8 br = (teamIndex == 0) ? 72 : 255;
  const Uint8 bg = (teamIndex == 0) ? 204 : 84;
  const Uint8 bb = (teamIndex == 0) ? 255 : 84;
  const int barW = std::min(dst->w - 24, std::max(54, dst->w / 4));
  const int barX0 = (dst->w - barW) / 2;
  const int barY = std::clamp((textH > 0 ? textH + 1 : dst->h / 2), 8, dst->h - 7);

  SDL_LockSurface(dst);
  for (int dy = -2; dy <= 3; ++dy) {
    const int py = barY + dy;
    if (py < 0 || py >= dst->h)
      continue;
    for (int dx = 0; dx < barW; ++dx) {
      const int x = barX0 + dx;
      const float edgeDist = std::fabs((static_cast<float>(dx) / std::max(1, barW - 1)) * 2.0f - 1.0f);
      const float xFade = std::clamp(1.0f - std::pow(edgeDist, 2.2f), 0.0f, 1.0f);
      float yFade = (dy == 0 || dy == 1) ? 1.0f : (dy == -1 || dy == 2 ? 0.55f : 0.22f);
      if (dy == 3 && std::abs(dx - barW / 2) > 4)
        yFade = 0.0f;
      const Uint8 a = static_cast<Uint8>(245.0f * xFade * yFade);
      if (a > 0) {
        const Uint8 cr = (dy == 0 && xFade > 0.6f) ? static_cast<Uint8>(std::min(255, br + 95)) : br;
        const Uint8 cg = (dy == 0 && xFade > 0.6f) ? static_cast<Uint8>(std::min(255, bg + 50)) : bg;
        const Uint8 cb = (dy == 0 && xFade > 0.6f) ? static_cast<Uint8>(std::min(255, bb + 40)) : bb;
        px[py * pitchWords + x] = SDL_MapSurfaceRGBA(dst, cr, cg, cb, a);
      }
    }
  }
  SDL_UnlockSurface(dst);
  surfaceRes->resourceMutex.unlock();
  img->OnChange();
}

void Gui2PlayerHUD::Put() {
  if (!match)
    return;

  const bool showStamina = GetConfiguration()->GetBool("hud_stamina", true);
  const bool showPowerBar = GetConfiguration()->GetBool("hud_powerbar", true);
  const bool showOverheadName = GetConfiguration()->GetBool("hud_player_name", true);

  // Query human or designated player for Team 0 & Team 1
  for (int t = 0; t < 2; t++) {
    Team* team = match->GetTeam(t);
    if (!team)
      continue;

    Player* activePlayer = nullptr;
    const std::vector<HumanGamer*>& gamers = team->GetHumanGamers();
    if (!gamers.empty() && gamers[0]->GetSelectedPlayerID() >= 0) {
      activePlayer = team->GetPlayer(gamers[0]->GetSelectedPlayerID());
    }
    if (!activePlayer) {
      activePlayer = team->GetDesignatedTeamPossessionPlayer();
    }
    if (!activePlayer) {
      activePlayer = team->GetLastTouchPlayer();
    }

    auto updateGpuScaledBar = [](boost::intrusive_ptr<Image2D>& img, float factor, int band,
                                 int& cachedBand, const Vector3& color) {
      if (!img)
        return;
      Vector3 imgSize = img->GetSize();
      int w = static_cast<int>(imgSize.coords[0]);
      int h = static_cast<int>(imgSize.coords[1]);
      if (w <= 2 || h <= 2)
        return;

      // Only paint & upload full glossy gradient texture when color band changes;
      // scale horizontal bar width purely via GPU quad transform (SetDisplaySize).
      if (band != cachedBand) {
        cachedBand = band;
        img->DrawRectangle(0, 0, w, h, Vector3(0, 0, 0), 0);
        for (int y = 1; y < h - 1; y++) {
          float dist = std::abs(static_cast<float>(y) - (h / 2.0f)) / (h / 2.0f);
          float brightness = 0.6f + 0.4f * (1.0f - dist);
          img->DrawRectangle(0, y, w, 1, color * brightness, 225);
        }
        img->OnChange();
      }
      const int clampedFillW = std::clamp(static_cast<int>(factor * (w - 2)), 0, w - 2);
      img->SetDisplaySize(clampedFillW, h);
    };

    if (activePlayer && activePlayer->GetPlayerData()) {
      PlayerData* pd = activePlayer->GetPlayerData();
      std::string name = pd->GetLastName();
      if (name != lastPlayerName[t]) {
        playerNameCaption[t]->SetCaption(name);
        lastPlayerName[t] = name;
      }

      std::string role = "[" + pd->GetRoleName() + "]";
      if (role != lastRole[t]) {
        roleCaption[t]->SetCaption(role);
        lastRole[t] = role;
      }

      std::string condSym = pd->GetConditionSymbol();
      if (condSym != lastCondition[t]) {
        conditionCaption[t]->SetCaption(condSym);
        conditionCaption[t]->SetColor(pd->GetConditionColor());
        lastCondition[t] = condSym;
      }

      float stamina = activePlayer->GetFatigueFactorInv();
      if (showStamina) {
        staminaBgImage[t]->Show();
        staminaImage[t]->Show();
        const bool fatigued = stamina < 0.25f;
        if (fatigued || std::fabs(stamina - lastStamina[t]) > 0.01f) {
          boost::intrusive_ptr<Image2D> stmImg = staminaImage[t]->GetImage2D();
          int band = 0;
          Vector3 color;
          if (stamina >= 0.50f) {
            band = 0;
            color = Vector3(70, 220, 70);  // Green
          } else if (stamina >= 0.25f) {
            band = 1;
            color = Vector3(240, 195, 40);  // Yellow
          } else {
            const bool blinkOn =
                ((EnvironmentManager::GetInstance().GetTime_ms() / 280) & 1UL) == 0UL;
            band = blinkOn ? 2 : 3;
            color = blinkOn ? Vector3(255, 65, 65) : Vector3(160, 25, 25);  // Pulsing low-stamina warning
          }
          updateGpuScaledBar(stmImg, stamina, band, lastStaminaColorBand[t], color);
          lastStamina[t] = stamina;
        }
      } else {
        staminaBgImage[t]->Hide();
        staminaImage[t]->Hide();
      }
    }

    // Update PES Power Gauge for human controller
    float gaugeFactor = 0.0f;
    if (!gamers.empty() && gamers[0]->GetHumanController()) {
      HumanController* hc = dynamic_cast<HumanController*>(gamers[0]->GetHumanController());
      if (hc) {
        gaugeFactor = hc->GetGaugeFactor();
      }
    }
    if (showPowerBar && gaugeFactor > 0.01f) {
      if (std::fabs(gaugeFactor - lastPowerGauge[t]) > 0.01f) {
        boost::intrusive_ptr<Image2D> pwrImg = powerGaugeImage[t]->GetImage2D();
        int band = 0;
        Vector3 color;
        if (gaugeFactor < 0.62f) {
          band = 0;
          color = Vector3(50, 240, 50);  // Green
        } else if (gaugeFactor <= 0.74f) {
          band = 3;
          color = Vector3(70, 245, 255);  // Sweet-spot Timed Shot / Ideal Power Zone
        } else if (gaugeFactor < 0.85f) {
          band = 1;
          color = Vector3(240, 225, 45);  // Yellow
        } else {
          band = 2;
          color = Vector3(255, 50, 50);  // Red
        }
        updateGpuScaledBar(pwrImg, gaugeFactor, band, lastPowerColorBand[t], color);
        lastPowerGauge[t] = gaugeFactor;
      }
      Player* gaugePlayer = (!gamers.empty() && gamers[0]->GetSelectedPlayerID() >= 0)
                                ? team->GetPlayer(gamers[0]->GetSelectedPlayerID())
                                : nullptr;
      if (gaugePlayer && gaugePlayer->IsActive() && match->GetCamera()) {
        const Vector3 footScreen = GetProjectedCoord(gaugePlayer->GetPosition(), match->GetCamera());
        const float gx = footScreen.coords[0] - 2.9f;
        const float gy = footScreen.coords[1] + 0.8f;
        powerGaugeBgImage[t]->SetPosition(gx, gy);
        powerGaugeImage[t]->SetPosition(gx, gy);
        powerGaugeBgImage[t]->Show();
        powerGaugeImage[t]->Show();
      } else {
        powerGaugeBgImage[t]->Hide();
        powerGaugeImage[t]->Hide();
      }
    } else {
      if (lastPowerGauge[t] > 0.01f || !showPowerBar) {
        powerGaugeBgImage[t]->Hide();
        powerGaugeImage[t]->Hide();
        lastPowerGauge[t] = 0.0f;
      }
    }

    // Update PES 2013 floating overhead player name + thin glowing cursor bar
    Player* humanSelected = nullptr;
    if (!gamers.empty() && gamers[0]->GetSelectedPlayerID() >= 0) {
      humanSelected = team->GetPlayer(gamers[0]->GetSelectedPlayerID());
    }
    if (showOverheadName && humanSelected && humanSelected->IsActive() &&
        humanSelected->GetPlayerData() && match->GetCamera() && !match->GetPause()) {
      const std::string fullName = BuildOverheadFullName(humanSelected->GetPlayerData());
      if (!fullName.empty()) {
        if (fullName != lastOverheadName[t]) {
          lastOverheadName[t] = fullName;
          RenderOverheadCursorBitmap(t, fullName);
        }
        const float pHeight = humanSelected->GetPlayerData()->GetHeight();
        const Vector3 worldHead =
            humanSelected->GetPosition() + Vector3(0.0f, 0.0f, pHeight + 0.35f);
        const Vector3 screenPos = GetProjectedCoord(worldHead, match->GetCamera());
        if (screenPos.coords[0] >= 2.0f && screenPos.coords[0] <= 98.0f &&
            screenPos.coords[1] >= 4.0f && screenPos.coords[1] <= 96.0f) {
          overheadCursorImage[t]->SetPosition(screenPos.coords[0] - 12.0f,
                                              screenPos.coords[1] - 5.4f);
          overheadCursorImage[t]->Show();
        } else {
          overheadCursorImage[t]->Hide();
        }
      } else {
        overheadCursorImage[t]->Hide();
      }
    } else if (overheadCursorImage[t]) {
      overheadCursorImage[t]->Hide();
    }
  }

  // --- High-speed Shot Trail, Rain Splash & Goal Confetti ---
  if (match && match->GetBall() && match->GetCamera() && !match->GetPause()) {
    Ball* ball = match->GetBall();
    const Vector3 ballPos = ball->GetPositionBuffer();
    const float ballSpeed = ball->GetMovement().GetLength();
    if (ballSpeed >= 27.0f) {
      trailWorldPos[trailWriteIdx] = ballPos;
      trailValid[trailWriteIdx] = true;
      trailWriteIdx = (trailWriteIdx + 1) % kTrailPoints;
      for (int i = 0; i < kTrailPoints; ++i) {
        const int idx = (trailWriteIdx - 1 - i + kTrailPoints) % kTrailPoints;
        // Never cover the ball itself; only draw fading wisps trailing behind it
        if (trailValid[idx] && shotTrailImage[i] &&
            (trailWorldPos[idx] - ballPos).GetLength() > 0.65f) {
          const Vector3 sp = GetProjectedCoord(trailWorldPos[idx], match->GetCamera());
          const float halfSz = (0.72f - i * 0.08f) * 0.5f;
          if (sp.coords[0] > 1.0f && sp.coords[0] < 99.0f && sp.coords[1] > 1.0f &&
              sp.coords[1] < 99.0f) {
            shotTrailImage[i]->SetPosition(sp.coords[0] - halfSz, sp.coords[1] - halfSz * 1.35f);
            shotTrailImage[i]->Show();
          } else {
            shotTrailImage[i]->Hide();
          }
        } else if (shotTrailImage[i]) {
          shotTrailImage[i]->Hide();
        }
      }
    } else {
      for (int i = 0; i < kTrailPoints; ++i) {
        trailValid[i] = false;
        if (shotTrailImage[i])
          shotTrailImage[i]->Hide();
      }
    }

    // Subtle rain splash droplets only on very fast low ground skids
    const bool wetSplash =
        ball->GetWeatherWetness() > 0.45f && ballPos.coords[2] < 0.16f && ballSpeed > 12.0f;
    if (wetSplash) {
      rainSplashFrame++;
      const Vector3 sp = GetProjectedCoord(ballPos, match->GetCamera());
      for (int i = 0; i < 2; ++i) {
        if (rainSplashImage[i]) {
          const float ox = (i == 0 ? -0.45f : 0.15f) + ((rainSplashFrame % 3) - 1) * 0.12f;
          const float oy = 0.05f - (rainSplashFrame % 2) * 0.18f;
          rainSplashImage[i]->SetPosition(sp.coords[0] + ox, sp.coords[1] + oy);
          rainSplashImage[i]->Show();
        }
      }
    } else {
      for (int i = 0; i < 2; ++i) {
        if (rainSplashImage[i])
          rainSplashImage[i]->Hide();
      }
    }

    // Goal celebration confetti burst
    if (match->IsGoalScored()) {
      if (!confettiActive) {
        confettiActive = true;
        for (int i = 0; i < kConfettiCount; ++i) {
          confettiX[i] = 8.0f + (i * 84.0f / kConfettiCount) + ((i % 3) - 1) * 1.8f;
          confettiY[i] = -2.0f - (i % 5) * 4.5f;
          confettiVy[i] = 0.65f + (i % 4) * 0.18f;
          confettiVx[i] = ((i % 2 == 0) ? 1.0f : -1.0f) * (0.12f + (i % 3) * 0.08f);
        }
      }
      for (int i = 0; i < kConfettiCount; ++i) {
        confettiX[i] += confettiVx[i];
        confettiY[i] += confettiVy[i];
        if (confettiY[i] > 98.0f) {
          confettiY[i] = -2.0f;
          confettiX[i] = 8.0f + (i * 84.0f / kConfettiCount);
        }
        if (confettiImage[i]) {
          confettiImage[i]->SetPosition(confettiX[i], confettiY[i]);
          confettiImage[i]->Show();
        }
      }
    } else if (confettiActive) {
      confettiActive = false;
      for (int i = 0; i < kConfettiCount; ++i) {
        if (confettiImage[i])
          confettiImage[i]->Hide();
      }
    }
  }
}
