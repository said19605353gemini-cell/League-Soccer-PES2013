#ifndef _HPP_MENU_GAME
#define _HPP_MENU_GAME

#include "defines.hpp"

#include "managers/usereventmanager.hpp"
#include "utils/gui2/page.hpp"
#include "utils/gui2/widgets/caption.hpp"
#include "utils/gui2/widgets/frame.hpp"
#include "utils/gui2/windowmanager.hpp"

class Gui2TouchControls;

class Match;

using namespace blunted;

class GamePage : public Gui2Page {
public:
  GamePage(Gui2WindowManager* windowManager, const Gui2PageData& pageData);
  virtual ~GamePage();

  virtual void Process();

  virtual void ProcessWindowingEvent(WindowingEvent* event);
  virtual void ProcessKeyboardEvent(KeyboardEvent* event);
  virtual void ProcessJoystickEvent(JoystickEvent* event);

  bool OpenPauseMenu(int preferredTeamId);

  void GoShortReplayPage();
  void GoExtendedReplayPage();
  void GoMatchPhasePage();
  void GoGameOverPage();
  void OnCreatedMatch();

protected:
  Match* match;
  unsigned long createdAt_ms = 0;
  unsigned long matchReadyTime_ms;
  bool autoQuitTriggered;

  void UpdateTelemetryOverlay();
  Gui2Frame* telemetryFrame = nullptr;
  Gui2Caption* telemetryLines[6] = {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
  Gui2TouchControls* touchControls = nullptr;
  bool telemetryVisible = false;
  unsigned long telemetryLastFpsTime_ms = 0;
  unsigned int telemetryFrameCounter = 0;
  int telemetryCachedFps = 60;
  unsigned long telemetryLastUpdate_ms = 0;
  TouchGameplayContext lastTouchContext = TouchGameplayContext::Attack;
  unsigned long looseBallSwitchCooldownUntil_ms = 0;

  boost::signals2::connection conn_MatchPhaseChange;
  boost::signals2::connection conn_ShortReplayMoment;
  boost::signals2::connection conn_ExtendedReplayMoment;
  boost::signals2::connection conn_GameOver;
};

#endif
