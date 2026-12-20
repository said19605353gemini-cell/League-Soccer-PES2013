#ifndef _HPP_GUI2_VIEW_PLAYERHUD
#define _HPP_GUI2_VIEW_PLAYERHUD

#include "base/stb_ttf.hpp"

#include "utils/gui2/view.hpp"
#include "utils/gui2/widgets/caption.hpp"
#include "utils/gui2/widgets/image.hpp"

using namespace blunted;

class Match;

class Gui2PlayerHUD : public Gui2View {
public:
  Gui2PlayerHUD(Gui2WindowManager* windowManager, Match* match);
  virtual ~Gui2PlayerHUD();

  virtual void Put();

protected:
  void RenderOverheadCursorBitmap(int teamIndex, const std::string& fullName);

  Match* match;

  Gui2Image* hudBackingImage[2];
  Gui2Caption* playerNameCaption[2];
  Gui2Caption* roleCaption[2];
  Gui2Caption* conditionCaption[2];
  Gui2Image* staminaBgImage[2];
  Gui2Image* staminaImage[2];
  Gui2Image* powerGaugeBgImage[2];
  Gui2Image* powerGaugeImage[2];

  Gui2Image* overheadCursorImage[2];
  std::string lastOverheadName[2];
  TTF_Font* overheadFont = nullptr;

  // High-speed shot trail & atmosphere particles (pooled, zero runtime alloc)
  static constexpr int kTrailPoints = 6;
  static constexpr int kConfettiCount = 14;
  Gui2Image* shotTrailImage[kTrailPoints] = {};
  Vector3 trailWorldPos[kTrailPoints];
  bool trailValid[kTrailPoints] = {};
  int trailWriteIdx = 0;

  Gui2Image* confettiImage[kConfettiCount] = {};
  float confettiX[kConfettiCount] = {};
  float confettiY[kConfettiCount] = {};
  float confettiVy[kConfettiCount] = {};
  float confettiVx[kConfettiCount] = {};
  bool confettiActive = false;

  Gui2Image* rainSplashImage[2] = {};
  int rainSplashFrame = 0;

  std::string lastPlayerName[2];
  std::string lastRole[2];
  std::string lastCondition[2];
  float lastStamina[2];
  float lastPowerGauge[2];
  int lastStaminaColorBand[2];
  int lastPowerColorBand[2];
};

#endif
