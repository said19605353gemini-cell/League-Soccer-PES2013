#ifndef _HPP_MENU_TEAMSELECT
#define _HPP_MENU_TEAMSELECT

#include <string>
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
  void StepBack();

  virtual void Process();
  virtual void ProcessWindowingEvent(WindowingEvent* event);
  virtual void ProcessKeyboardEvent(KeyboardEvent* event);

protected:
  struct EntryItem {
    std::string id;
    std::string name;
    std::string logoPath;
    int teamCount = 0;
  };

  void LoadLeagues();
  void LoadTeamsForSide(int side);
  void SelectTeamByDbId(int side, int dbTeamId);
  int CurrentTeamDbId(int side) const;
  void RenderCanvas();
  void MoveStripSelection(int delta);
  void ConfirmStage();

  Gui2Image* canvas = nullptr;
  std::vector<EntryItem> leagues;
  std::vector<EntryItem> teams[2];
  int leagueIdx[2] = {0, 0};
  int teamIdx[2] = {0, 0};

  // 0: Home League, 1: Home Team, 2: Away League, 3: Away Team
  int stage = 0;
  int hoveredStripSlot = -1;
  int stripScrollOffset = 0;
  bool hoveredMusicPill = false;
  bool prevMouseDown = false;
  SDL_Rect musicPillHitPx{0, 0, 0, 0};
  unsigned long lastEqTick_ms = 0;
  bool needsRedraw = true;

  bool onlineFlow = false;
  int myOnlineSide = 0;
  bool localTeamConfirmed = false;
  bool teamSyncDirty = false;
  unsigned long lastTeamSync_ms = 0;
  unsigned long lastOnlinePoll_ms = 0;
  uint64_t lastOnlineStateVer = 0;

  unsigned long autoAdvanceTime_ms;
  int autoAdvanceStage;
};

#endif
