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
  void SetImagePositions();
  void PublishLocalChoiceIfChanged(bool force = false);
  void SyncRemoteVisual();

  virtual void Process();
  virtual void ProcessKeyboardEvent(KeyboardEvent* event);
  virtual void ProcessJoystickEvent(JoystickEvent* event);
  virtual void ProcessWindowingEvent(WindowingEvent* event);

protected:
  std::vector<SideSelection> sides;
  std::vector<Gui2Caption*> localControllerLabels;
  Gui2Image* remoteControllerImage = nullptr;
  Gui2Caption* remoteControllerLabel = nullptr;
  std::vector<unsigned long> delay;
  bool inGame;
  bool onlineFlow = false;
  bool autoAssignedPlayerOne = false;
  bool prevMouseDown = false;
  int lastPublishedSide = 99;
  int lastPublishedDeviceType = -1;
  int lastRenderedRemoteSide = 99;
  int lastRenderedRemoteDevType = -1;
  unsigned long lastOnlineSync_ms = 0;
  unsigned long lastOnlinePoll_ms = 0;
  uint64_t lastOnlineStateVer = 0;
  unsigned long pageCreatedTime_ms;
  bool autoAdvanceTriggered;
};

#endif
