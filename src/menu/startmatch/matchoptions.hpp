#ifndef _HPP_MENU_MATCHOPTIONS
#define _HPP_MENU_MATCHOPTIONS

#include <string>

#include "utils/gui2/widgets/image.hpp"
#include "utils/gui2/widgets/root.hpp"
#include "utils/gui2/windowmanager.hpp"

using namespace blunted;

class MatchOptionsPage : public Gui2Page {
public:
  MatchOptionsPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData);
  virtual ~MatchOptionsPage();

  virtual void OnGainFocus() {}
  virtual void Process();
  virtual void ProcessWindowingEvent(WindowingEvent* event);
  virtual void ProcessKeyboardEvent(KeyboardEvent* event);

  void GoLoadingMatchPage();
  void OpenGamePlan(int teamSlot);

protected:
  enum class DrawerMode {
    None = 0,
    Ball = 1,
    Stadium = 2,
    Settings = 3,
  };

  void SaveOptionsToConfig();
  void RenderCanvas();
  void ActivateDockItem(int index);
  void StepSettingRow(int row, int delta);
  std::string ResolveKitTexturePath(int teamSlot) const;
  std::string QueryLeagueNameForTeam(int teamDbId) const;

  Gui2Image* canvas = nullptr;

  float difficulty = 0.5f;
  float matchDurationMinutes = 10.0f;
  int timeOfDay = 0;   // 0..2
  int weather = 0;     // 0..2
  int stadium = 0;     // 0..17
  int ball = 0;        // 0..4
  int commentary = 0;  // 0..3 (auto, tr, en, off)
  int homeKit = 1;     // 1..3
  int awayKit = 0;     // 0=auto, 1..3
  bool homeReady = true;
  bool awayReady = false;

  std::string homeLeagueName;
  std::string awayLeagueName;

  int dockIndex = 4;  // Default center Kickoff ("BAŞLAMA VURUŞU")
  int hoveredDock = -1;
  bool hoveredBack = false;
  DrawerMode drawer = DrawerMode::None;
  int drawerRow = 0;
  bool hoveredMusicPill = false;
  bool prevMouseDown = false;
  float prevMouseX = -1.0f;
  float prevMouseY = -1.0f;
  SDL_Rect musicPillHitPx{0, 0, 0, 0};
  unsigned long lastEqTick_ms = 0;
  bool needsRedraw = true;
  bool onlineFlow = false;
  uint64_t lastOnlineStateVersion = 0;
  unsigned long lastOnlinePoll_ms = 0;

  unsigned long pageCreatedTime_ms;
  bool autoAdvanceTriggered;
  bool matchLaunching = false;
};

#endif
