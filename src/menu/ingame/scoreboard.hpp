#ifndef _HPP_GUI2_VIEW_SCOREBOARD
#define _HPP_GUI2_VIEW_SCOREBOARD

#include "scene/objects/image2d.hpp"
#include "utils/gui2/view.hpp"
#include "utils/gui2/widgets/caption.hpp"
#include "utils/gui2/widgets/image.hpp"

using namespace blunted;

class Match;

class Gui2ScoreBoard : public Gui2View {
public:
  Gui2ScoreBoard(Gui2WindowManager* windowManager, Match* match);
  virtual ~Gui2ScoreBoard();

  void GetImages(std::vector<boost::intrusive_ptr<Image2D>>& target);

  virtual void Redraw();

  void SetTimeStr(const std::string& timeStr);
  void SetGoalCount(int teamID, int goalCount);
  void SetMentalityLevels(int homeLevel, int awayLevel);
  void SetReplayBadge(const std::string& badge);
  void SetShootoutText(const std::string& text);
  void UpdateOnlineStatus();
  void Show() override;
  void Hide() override;

protected:
  void SyncRmlScoreboard();

  Match* match;

  std::string timeStr;
  int goalCount[2];
  int mentalityLevel[2] = {0, 0};
  std::string replayBadgeText;
  std::string shootoutText;
  std::string homeLogoPath;
  std::string awayLogoPath;
  std::string homeShortName;
  std::string awayShortName;
  int netStatusLevel = 0;

  Gui2Caption* timeCaption = nullptr;
  Gui2Caption* teamNameCaption[2] = {nullptr, nullptr};
  Gui2Caption* goalCountCaption[2] = {nullptr, nullptr};

  Gui2Image* leagueLogo = nullptr;
  Gui2Image* teamLogo[2] = {nullptr, nullptr};

  Gui2Image* tvLogo = nullptr;

  Gui2Caption* netStatusCaption = nullptr;
  std::string lastNetStatus;
};

#endif
