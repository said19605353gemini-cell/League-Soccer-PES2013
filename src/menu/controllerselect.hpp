#ifndef _HPP_MENU_CONTROLLERSELECT
#define _HPP_MENU_CONTROLLERSELECT

#include "../online/online_session.hpp"
#include "../onthepitch/match.hpp"
#include "utils/gui2/widgets/button.hpp"
#include "utils/gui2/widgets/frame.hpp"
#include "utils/gui2/widgets/grid.hpp"
#include "utils/gui2/widgets/image.hpp"
#include "utils/gui2/widgets/menu.hpp"
#include "utils/gui2/widgets/root.hpp"
#include "utils/gui2/windowmanager.hpp"

using namespace blunted;

class ControllerSelectPage : public Gui2Page {
public:
  ControllerSelectPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData);
  virtual ~ControllerSelectPage();

  void ConfirmSelection();
  void AdvanceToTeamSelect();
  std::vector<online::SyncedController> BuildLocalControllerList() const;
  float ComputeRowStep() const;
  void SetImagePositions();
  void PublishLocalChoiceIfChanged(bool force = false);
  void SyncRemoteVisual();

  virtual void Process();
  virtual void ProcessKeyboardEvent(KeyboardEvent* event);
  virtual void ProcessJoystickEvent(JoystickEvent* event);
  virtual void ProcessWindowingEvent(WindowingEvent* event);

protected:
  static constexpr int kMaxRemoteVisuals = 4;

  std::vector<SideSelection> sides;
  std::vector<Gui2Caption*> localControllerLabels;
  std::vector<Gui2Image*> remoteControllerImages;
  std::vector<Gui2Caption*> remoteControllerLabels;
  std::vector<online::SyncedController> lastRenderedRemote;
  std::vector<online::SyncedController> lastPublishedControllers;
  Gui2Caption* onlineStatusCaption = nullptr;
  Gui2Button* continueBtn = nullptr;
  std::vector<unsigned long> delay;
  bool inGame;
  bool onlineFlow = false;
  bool localSideConfirmed = false;
  bool autoAssignedPlayerOne = false;
  bool prevMouseDown = false;
  unsigned long lastOnlineSync_ms = 0;
  unsigned long lastOnlinePoll_ms = 0;
  uint64_t lastOnlineStateVer = 0;
  unsigned long pageCreatedTime_ms;
  bool autoAdvanceTriggered;
};

#endif
