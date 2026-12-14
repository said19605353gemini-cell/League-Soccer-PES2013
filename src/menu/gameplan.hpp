#ifndef _HPP_MENU_GAMEPLAN
#define _HPP_MENU_GAMEPLAN

#include <string>
#include <vector>

#include "../data/teamdata.hpp"
#include "../onthepitch/match.hpp"
#include "utils/gui2/page.hpp"
#include "utils/gui2/widgets/image.hpp"
#include "utils/gui2/widgets/root.hpp"
#include "utils/gui2/windowmanager.hpp"

using namespace blunted;

class GamePlanPage : public Gui2Page {
public:
  GamePlanPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData);
  virtual ~GamePlanPage();

  virtual void OnGainFocus() {}
  virtual void Process();
  virtual void ProcessWindowingEvent(WindowingEvent* event);
  virtual void ProcessKeyboardEvent(KeyboardEvent* event);

  void ApplyFormationPreset(int presetIndex);

protected:
  struct TacticItem {
    std::string key;
    std::string label;
    float value = 0.5f;
  };

  void RenderCanvas();
  void LoadTacticsList();
  void CommitTacticsToTeam();
  void ActivatePlayerSelection(int teamSlot, int playerIndex);
  void CycleFormation();
  void SwitchEditingTeam(int newTeamID);
  void PerformAction(int actionIdx);
  std::string ComputeFormationLabel(TeamData* td) const;
  std::string ComputeTacticLabel(TeamData* td) const;

  // Hit-testing helper storing drawn player node center & bounding rect (in 0..100%)
  struct PlayerHitNode {
    int teamSlot = 0;
    int playerIdx = 0;
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
  };

  Gui2Image* canvas = nullptr;
  int teamID = 0;
  int formationPresetIdx = 0;
  bool inLiveMatch = false;
  bool canEditLineup = true;

  TeamData* teamData = nullptr;
  TeamData* sidesData[2] = {nullptr, nullptr};

  int selectedPlayerIdx = 0;
  int swapArmedTeam = -1;
  int swapArmedIdx = -1;
  int hoveredSide = -1;
  int hoveredPlayerIdx = -1;
  int hoveredAction = -1;

  bool tacticsOpen = false;
  int tacticsRow = 0;
  std::vector<TacticItem> tacticsItems;
  std::string lastSwapMessage;
  unsigned long lastSwapTime_ms = 0;

  std::vector<PlayerHitNode> hitNodes;
  bool prevMouseDown = false;
  bool needsRedraw = true;
};

#endif
