#ifndef _HPP_MENU_TEAMSELECT
#define _HPP_MENU_TEAMSELECT

#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "../../onthepitch/match.hpp"
#include "utils/gui2/widgets/image.hpp"
#include "utils/gui2/widgets/root.hpp"
#include "utils/gui2/windowmanager.hpp"

using namespace blunted;

class TeamSelectPage : public Gui2Page {
public:
  TeamSelectPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData);
  virtual ~TeamSelectPage();

  virtual void OnGainFocus() {}
  void GoOptionsMenu();
  void StepBackForSide(int side);

  virtual void Process();
  virtual void ProcessWindowingEvent(WindowingEvent* event);
  virtual void ProcessKeyboardEvent(KeyboardEvent* event);

protected:
  struct TeamRatings {
    int kap = 75;  // Attack / Finishing
    int dfs = 75;  // Defense
    int tak = 75;  // Team play / Tactics
    int hiz = 75;  // Speed
    int tek = 75;  // Technique
    int fiz = 75;  // Physical / Balance
    int ovr = 75;  // Overall average
    bool valid = false;
  };

  struct EntryItem {
    std::string id;
    std::string name;
    std::string logoPath;
    int teamCount = 0;
  };

  struct SideControllerPollState {
    int controllerId = -1;
    unsigned long nextMoveTime_ms = 0;
    bool prevConfirm = true;  // true on entry to ignore held confirm key/button
    bool prevBack = true;
    bool prevRandom = true;
  };

  void InitSideControllers();
  void LoadLeagues();
  void LoadTeamsForSide(int side);
  const TeamRatings& GetTeamRatings(const std::string& teamIdStr);
  void SelectTeamByDbId(int side, int dbTeamId);
  int CurrentTeamDbId(int side) const;
  void RenderCanvas();
  void MoveStripSelection(int side, int delta);
  void ToggleLeagueOrClubForSide(int side);
  void RandomizeSide(int side);
  void ConfirmSide(int side);
  int ActiveSingleSide() const;
  bool IsSideInteractive(int side) const;

  Gui2Image* canvas = nullptr;
  std::vector<EntryItem> leagues;
  std::vector<EntryItem> teams[2];
  std::unordered_map<std::string, TeamRatings> ratingCache;
  int leagueIdx[2] = {0, 0};
  int teamIdx[2] = {0, 0};

  // Per side: 0 = picking league, 1 = picking club/national team, 2 = confirmed
  int sideStage[2] = {0, 0};
  int singleSideFocus = 0;  // 0 = Home first, 1 = Away second (single-controller mode)
  int stripScrollOffset[2] = {0, 0};
  int hoveredSide = -1;
  int hoveredStripSlot = -1;
  bool hoveredMusicPill = false;
  bool prevMouseDown = false;
  SDL_Rect musicPillHitPx{0, 0, 0, 0};
  unsigned long lastEqTick_ms = 0;
  bool needsRedraw = true;

  bool onlineFlow = false;
  bool dualLocalMode = false;
  int myOnlineSide = 0;
  bool teamSyncDirty = false;
  unsigned long lastTeamSync_ms = 0;
  unsigned long lastOnlinePoll_ms = 0;
  uint64_t lastOnlineStateVer = 0;

  std::vector<SideControllerPollState> sidePolls[2];

  unsigned long autoAdvanceTime_ms;
  int autoAdvanceStage;
};

#endif
