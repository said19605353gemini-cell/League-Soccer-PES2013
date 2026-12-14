#ifndef _HPP_GUI2_VIEW_ACADEMYHUD
#define _HPP_GUI2_VIEW_ACADEMYHUD

#include <string>

#include "utils/gui2/view.hpp"
#include "utils/gui2/widgets/caption.hpp"
#include "utils/gui2/widgets/image.hpp"

using namespace blunted;

class Gui2AcademyHUD : public Gui2View {
public:
  Gui2AcademyHUD(Gui2WindowManager* windowManager);
  virtual ~Gui2AcademyHUD();

  void UpdateTelemetry(const std::string& scenarioTitle, int goals, int attempts,
                       float episodeReward, float progress, bool withKeeper = true);

private:
  Gui2Image* bgImage = nullptr;
  Gui2Image* progressBar = nullptr;
  Gui2Caption* badgeCaption = nullptr;
  Gui2Caption* titleCaption = nullptr;
  Gui2Caption* statsCaption = nullptr;
  Gui2Caption* rewardCaption = nullptr;
  Gui2Caption* hintCaption = nullptr;

  int lastGoals = -1;
  int lastAttempts = -1;
  int lastRewardTenths = -9999;
  int lastProgressPct = -1;
  int lastKeeperState = -1;
  std::string lastTitle;
};

#endif
