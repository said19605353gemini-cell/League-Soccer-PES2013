#ifndef _HPP_MENU_INGAME
#define _HPP_MENU_INGAME

#include <string>
#include <vector>

#include "../../onthepitch/match.hpp"
#include "../cameramenu.hpp"
#include "utils/gui2/widgets/image.hpp"
#include "utils/gui2/windowmanager.hpp"

using namespace blunted;

class IngamePage : public Gui2Page {
public:
  IngamePage(Gui2WindowManager* windowManager, const Gui2PageData& pageData);
  virtual ~IngamePage();

  void GoGamePlan();
  void GoControllerSelect();
  void GoControllerRemap();
  void GoCameraSettings();
  void GoVisualOptions();
  void GoSystemSettings();
  void GoReplay();
  void GoPreQuit();
  void GoSetPieceEditor();

  virtual void Process() override;
  virtual void ProcessWindowingEvent(WindowingEvent* event) override;
  virtual void ProcessKeyboardEvent(KeyboardEvent* event) override;

protected:
  struct MenuRowHit {
    float x, y, w, h;
    int idx = 0;
  };

  void RenderCanvas();
  void ActivateItem(int idx);
  bool ResumeMatch();
  int PauseItemCount() const;

  int teamID;  // team that activated the ingame menu
  Gui2Image* canvas = nullptr;
  std::vector<MenuRowHit> rowHits;
  int selectedRow = 0;
  int hoveredRow = -1;
  bool hoveredMusicPill = false;
  bool prevMouseDown = false;
  bool needsRedraw = true;
  bool disconnectNotice = false;
  bool onlineDisconnectNotice = false;
  bool autoPausedForDisconnect = false;
  std::string onlineNoticeText;
  unsigned long long lastOnlineVer = 0;
  SDL_Rect musicPillHitPx{0, 0, 0, 0};
};

class PreQuitPage : public Gui2Page {
public:
  PreQuitPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData);
  virtual ~PreQuitPage();

  void GoMenu();

protected:
};

#endif
