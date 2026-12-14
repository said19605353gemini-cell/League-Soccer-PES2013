#ifndef _HPP_MENU_FOOTBALL_ACADEMY
#define _HPP_MENU_FOOTBALL_ACADEMY

#include <string>
#include <utility>
#include <vector>

#include "../../onthepitch/football_academy.hpp"
#include "utils/gui2/page.hpp"
#include "utils/gui2/widgets/button.hpp"
#include "utils/gui2/widgets/caption.hpp"
#include "utils/gui2/widgets/grid.hpp"
#include "utils/gui2/widgets/text.hpp"

using namespace blunted;

class FootballAcademyPage : public Gui2Page {
public:
  FootballAcademyPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData);
  virtual ~FootballAcademyPage();

  void SelectScenario(FootballAcademyScenarioId id);
  void LaunchScenario();
  void CycleHomeTeam();
  void CycleAwayTeam();
  void CycleTimeOfDay();
  void CycleWeather();
  void ToggleKeeper();
  void GoBack();

private:
  void UpdateDetailsPanel();
  void UpdateMatchOptionCaptions();

  std::vector<FootballAcademyScenarioId> scenarioIds;
  FootballAcademyScenarioId selectedId = FootballAcademyScenarioId::EmptyGoalClose;
  bool withKeeper = false;

  std::vector<std::pair<std::string, std::string>> teams;
  size_t homeTeamIdx = 0;
  size_t awayTeamIdx = 1;
  int timeOfDay = 0;
  int weather = 0;

  Gui2Grid* listGrid = nullptr;
  std::vector<Gui2Button*> scenarioButtons;

  Gui2Caption* detailTitle = nullptr;
  Gui2Caption* detailSpecs = nullptr;
  Gui2Text* detailDesc = nullptr;

  Gui2Button* homeTeamBtn = nullptr;
  Gui2Button* awayTeamBtn = nullptr;
  Gui2Button* timeOfDayBtn = nullptr;
  Gui2Button* weatherBtn = nullptr;
  Gui2Button* keeperToggleBtn = nullptr;
  Gui2Button* startBtn = nullptr;
  Gui2Button* backBtn = nullptr;
};

#endif
