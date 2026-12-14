#include "academyhud.hpp"

#include <algorithm>
#include <cstdio>

#include "utils/gui2/windowmanager.hpp"
#include "utils/localization.hpp"

Gui2AcademyHUD::Gui2AcademyHUD(Gui2WindowManager* windowManager)
    : Gui2View(windowManager, "academy_hud", 72.5f, 3.8f, 26.0f, 15.2f) {
  bgImage = new Gui2Image(windowManager, "academy_hud_bg", 0, 0, 26.0f, 15.2f);
  this->AddView(bgImage);
  bgImage->Show();

  if (auto bg = bgImage->GetImage2D()) {
    Vector3 sz = bg->GetSize();
    int w = static_cast<int>(sz.coords[0]);
    int h = static_cast<int>(sz.coords[1]);
    if (w > 4 && h > 4) {
      Vector3 topC(12, 26, 48);
      Vector3 botC(6, 12, 24);
      for (int row = 0; row < h; ++row) {
        float t = static_cast<float>(row) / static_cast<float>(h - 1);
        bg->DrawRectangle(0, row, w, 1, topC * (1.0f - t) + botC * t, 215);
      }
      bg->DrawRectangle(0, 0, w, 2, Vector3(0, 198, 255), 255);
      bg->DrawRectangle(0, h - 1, w, 1, Vector3(255, 200, 40), 220);
      bg->DrawRectangle(0, 0, 3, h, Vector3(0, 198, 255), 255);
      bg->OnChange();
    }
  }

  badgeCaption = new Gui2Caption(windowManager, "academy_hud_badge", 1.2f, 0.8f, 23.6f, 2.2f,
                                 TR("academy_hud_badge"));
  badgeCaption->SetColor(Vector3(255, 210, 40));
  badgeCaption->SetOutlineColor(Vector3(0, 0, 0));
  this->AddView(badgeCaption);
  badgeCaption->Show();

  titleCaption = new Gui2Caption(windowManager, "academy_hud_title", 1.2f, 3.2f, 23.6f, 2.4f, "");
  titleCaption->SetColor(Vector3(0, 220, 255));
  titleCaption->SetOutlineColor(Vector3(0, 0, 0));
  this->AddView(titleCaption);
  titleCaption->Show();

  statsCaption = new Gui2Caption(windowManager, "academy_hud_stats", 1.2f, 6.0f, 23.6f, 2.2f, "");
  statsCaption->SetColor(Vector3(245, 248, 255));
  statsCaption->SetOutlineColor(Vector3(0, 0, 0));
  this->AddView(statsCaption);
  statsCaption->Show();

  rewardCaption = new Gui2Caption(windowManager, "academy_hud_reward", 1.2f, 8.6f, 23.6f, 2.2f, "");
  rewardCaption->SetColor(Vector3(120, 255, 165));
  rewardCaption->SetOutlineColor(Vector3(0, 0, 0));
  this->AddView(rewardCaption);
  rewardCaption->Show();

  progressBar = new Gui2Image(windowManager, "academy_hud_prog", 1.2f, 11.2f, 23.6f, 1.1f);
  this->AddView(progressBar);
  progressBar->Show();

  hintCaption = new Gui2Caption(windowManager, "academy_hud_hint", 1.2f, 12.7f, 23.6f, 1.9f,
                                TR("academy_hud_hint"));
  hintCaption->SetColor(Vector3(185, 205, 230));
  hintCaption->SetOutlineColor(Vector3(0, 0, 0));
  this->AddView(hintCaption);
  hintCaption->Show();

  this->Show();
}

Gui2AcademyHUD::~Gui2AcademyHUD() {}

void Gui2AcademyHUD::UpdateTelemetry(const std::string& scenarioTitle, int goals, int attempts,
                                     float episodeReward, float progress, bool withKeeper) {
  if (scenarioTitle != lastTitle) {
    lastTitle = scenarioTitle;
    titleCaption->SetCaption(scenarioTitle);
  }
  const int gkInt = withKeeper ? 1 : 0;
  if (gkInt != lastKeeperState) {
    lastKeeperState = gkInt;
    hintCaption->SetCaption(
        TR(withKeeper ? "academy_hud_hint_gk_on" : "academy_hud_hint_gk_off"));
  }
  if (goals != lastGoals || attempts != lastAttempts) {
    lastGoals = goals;
    lastAttempts = attempts;
    statsCaption->SetCaption(
        TRF("academy_hud_score", {std::to_string(goals), std::to_string(attempts)}));
  }
  const int rewardHundredths = static_cast<int>(episodeReward * 100.0f);
  if (rewardHundredths != lastRewardTenths) {
    lastRewardTenths = rewardHundredths;
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%+.2f", episodeReward);
    rewardCaption->SetCaption(TRF("academy_hud_reward", {std::string(buf)}));
    rewardCaption->SetColor(episodeReward >= 0.0f ? Vector3(120, 255, 165)
                                                  : Vector3(255, 120, 110));
  }
  const int pct = std::clamp(static_cast<int>(progress * 100.0f), 0, 100);
  if (pct != lastProgressPct && progressBar) {
    lastProgressPct = pct;
    if (auto bar = progressBar->GetImage2D()) {
      Vector3 sz = bar->GetSize();
      int w = static_cast<int>(sz.coords[0]);
      int h = static_cast<int>(sz.coords[1]);
      if (w > 2 && h > 2) {
        bar->DrawRectangle(0, 0, w, h, Vector3(20, 32, 52), 200);
        int fillW = (w - 2) * pct / 100;
        if (fillW > 0)
          bar->DrawRectangle(1, 1, fillW, h - 2, Vector3(0, 210, 255), 240);
        bar->OnChange();
      }
    }
  }
}
