#ifndef _HPP_MENU_SETTINGS
#define _HPP_MENU_SETTINGS

#include "../hid/ihidevice.hpp"
#include "pes13_ui.hpp"
#include "utils/gui2/page.hpp"
#include "utils/gui2/widgets/button.hpp"
#include "utils/gui2/widgets/caption.hpp"
#include "utils/gui2/widgets/capturekey.hpp"
#include "utils/gui2/widgets/frame.hpp"
#include "utils/gui2/widgets/grid.hpp"
#include "utils/gui2/widgets/image.hpp"
#include "utils/gui2/widgets/root.hpp"
#include "utils/gui2/widgets/slider.hpp"
#include "utils/gui2/windowmanager.hpp"

using namespace blunted;

class SettingsPage : public Gui2Page {
public:
  SettingsPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData);
  virtual ~SettingsPage();
  virtual void Process() override;
  virtual void ProcessWindowingEvent(WindowingEvent* event) override;
  virtual void ProcessKeyboardEvent(KeyboardEvent* event) override;

  void GoMatchScreen();
  void GoGameplay();
  void GoController();
  void GoGraphics();
  void GoAudio();
  void GoGameSpeed();
  void GoLanguage();
  void GoModSelector();

protected:
  void RenderCanvas();
  void ActivateRow(int row);

  Gui2Image* canvas = nullptr;
  std::vector<pes13::SettingsHitBox> rowHits;
  SDL_Rect musicPillHitPx{0, 0, 0, 0};
  int selectedRow = 0;
  int hoveredRow = -1;
  int prevMouseX = -9999;
  int prevMouseY = -9999;
  bool hoveredMusicPill = false;
  bool prevMouseDown = true;
  bool needsRedraw = true;
  unsigned long pageCreatedTime_ms;
  unsigned long lastEqTick_ms = 0;
  bool autoAdvanceTriggered;
};

class GameplayPage : public Gui2Page {
public:
  GameplayPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData);
  virtual ~GameplayPage();

  virtual void Process();
  virtual void Exit();

  void SetDefaults();
  void ApplyAssistPreset(float value);

protected:
  void UpdateAssistanceCaptions();
  void UpdatePhysicsCaptions();
  void UpdateHumanSpeedCaptions();
  void UpdatePlayerSwitchCaption();
  void UpdateQuantizationCaption();
  void OnToggleTouchControls();
  void UpdateTouchControlsCaption();
  void OnCycleSensitivity();
  void OnToggleInstantShot();
  void OnToggleInstantPass();
  void UpdateSensitivityCaptions();

  Gui2Slider* slider_ShortPass_AutoDirection;
  Gui2Slider* slider_ShortPass_AutoPower;
  Gui2Slider* slider_ThroughPass_AutoDirection;
  Gui2Slider* slider_ThroughPass_AutoPower;
  Gui2Slider* slider_HighPass_AutoDirection;
  Gui2Slider* slider_HighPass_AutoPower;
  Gui2Slider* slider_Shot_AutoDirection;

  Gui2Slider* slider_Agility;
  Gui2Slider* slider_Acceleration;
  Gui2Slider* slider_SlowDribbleSpeed;
  Gui2Slider* slider_RunSpeed;
  Gui2Slider* slider_SprintSpeed;
  Gui2Slider* slider_PlayerSwitchMode;
  Gui2Slider* slider_Quantization;

  Gui2Button* buttonPreset100 = nullptr;
  Gui2Button* buttonPreset80 = nullptr;
  Gui2Button* buttonPreset70 = nullptr;
  Gui2Button* buttonTouchControls = nullptr;
  Gui2Button* buttonSensitivity = nullptr;
  Gui2Button* buttonInstantShot = nullptr;
  Gui2Button* buttonInstantPass = nullptr;
  Gui2Button* buttonDefaults = nullptr;
  Gui2Button* backButton = nullptr;
  std::vector<Gui2Slider*> allSliders;
  std::vector<Gui2Button*> bottomButtons;
  bool prevMouseDown = true;

  unsigned long pageCreatedTime_ms;
  bool autoAdvanceTriggered;
};

class ControllerPage : public Gui2Page {
public:
  ControllerPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData);
  virtual ~ControllerPage();
  virtual void Process() override;

  void GoKeyboard();
  void GoGamepads();
  void OnToggleInputApi();

protected:
  Gui2Button* buttonInputApi = nullptr;
  pes13::ButtonMouseState buttonMouse;
};

class KeyboardPage : public Gui2Page {
public:
  KeyboardPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData);
  virtual ~KeyboardPage();
  virtual void Process() override;

  void OnClose();

  void ApplyPreset(bool wasdLayout);
  void SetDefaults();
  void SetKey(int buttonID, const std::string& name);
  void SetKeyDone(int buttonID);

protected:
  SDL_Keycode keyIDs[18];
  Gui2Button* keyButtons[18];

  Gui2Frame* bg;
  Gui2Caption* pressKeyCaption;
  Gui2CaptureKey* captureKey;
  pes13::ButtonMouseState buttonMouse;
};

class GamepadsPage : public Gui2Page {
public:
  GamepadsPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData);
  virtual ~GamepadsPage();
  virtual void Process() override;

  void GoGamepadSetup(int controllerID);

protected:
  pes13::ButtonMouseState buttonMouse;
};

class GamepadSetupPage : public Gui2Page {
public:
  GamepadSetupPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData);
  virtual ~GamepadSetupPage();
  virtual void Process() override;

  void GoGamepadCalibrationPage(int controllerID);
  void GoGamepadMappingPage(int controllerID);
  void GoGamepadFunctionPage(int controllerID);
  void ResetToAutoDetectProfile(int controllerID);

protected:
  pes13::ButtonMouseState buttonMouse;
};

class GamepadCalibrationPage : public Gui2Page {
public:
  GamepadCalibrationPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData);
  virtual ~GamepadCalibrationPage();

  virtual void Process();
  virtual void ProcessWindowingEvent(WindowingEvent* event);
  virtual void ProcessKeyboardEvent(KeyboardEvent* event);
  virtual void ProcessJoystickEvent(JoystickEvent* event);

protected:
  virtual void SaveCalibration();

  int controllerID;

  float min[_JOYSTICK_MAXAXES];
  float max[_JOYSTICK_MAXAXES];

  Gui2Frame* bg;
  Gui2Caption* captionExplanation[3];
  pes13::ButtonMouseState buttonMouse;
};

class GamepadMappingPage : public Gui2Page {
public:
  GamepadMappingPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData);
  virtual ~GamepadMappingPage();
  virtual void Process() override;

  void OnClose();

  void SetGpbutton(int buttonID, const std::string& name);
  void SetGpbuttonDone(int buttonID);

protected:
  int controllerID;

  signed int gpbuttonIDs[e_ControllerButton_Size];
  Gui2Button* gpbuttonButtons[e_ControllerButton_Size];  // lol

  Gui2Frame* bg = nullptr;
  Gui2Caption* pressGpbuttonCaption = nullptr;
  Gui2CaptureJoy* captureGpbutton = nullptr;
  pes13::ButtonMouseState buttonMouse;
};

class GamepadFunctionPage : public Gui2Page {
public:
  GamepadFunctionPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData);
  virtual ~GamepadFunctionPage();
  virtual void Process() override;

  void OnClose();

  void SelectGpbutton(Gui2Button* button, Gui2Grid* grid, e_ControllerButton controllerButtonIDs[]);
  void SetDefaults();

protected:
  int controllerID;

  e_ControllerButton modifierIDs[4];
  e_ControllerButton onTheBallIDs[4];
  e_ControllerButton offTheBallIDs[4];
  Gui2Button* modifierButtons[4];
  Gui2Button* onTheBallButtons[4];
  Gui2Button* offTheBallButtons[4];
  pes13::ButtonMouseState buttonMouse;
};

struct Resolution {
  int x;
  int y;
  int bpp;
  bool fullscreen;
  std::string label;
};

class GraphicsPage : public Gui2Page {
public:
  GraphicsPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData);
  virtual ~GraphicsPage();
  virtual void Process() override;

protected:
  void OnCycleResolution();
  void OnToggleDisplayMode();
  void SetResolution(int resIndex);
  void OnCycleTextureFiltering();
  void OnCycleAnisotropy();
  void OnCycleFpsCap();
  void OnToggleFpsCounter();
  void OnCycleMenuFpsCap();
  void OnCycleSsaoQuality();
  void OnCyclePcfQuality();
  void OnCycleBloomQuality();
  void OnToggleVsync();
  void OnCycleQualityPreset();
  void OnToggleColorDepth();
  void OnToggleFxaa();
  void OnToggleSharpen();
  void OnCycleGamma();
  void OnCyclePitchTone();
  void OnCycleTimeOfDay();
  void OnCycleWeather();
  void RefreshFilterCaptions();
  void ApplyLiveGraphicsSettings();

  std::vector<Resolution> resolutions;
  int selectedResolutionIndex = 0;
  Gui2Button* resolutionButton = nullptr;
  Gui2Button* displayModeButton = nullptr;
  Gui2Button* texFilterButton = nullptr;
  Gui2Button* anisotropyButton = nullptr;
  Gui2Button* fpsCapButton = nullptr;
  Gui2Button* fpsCounterButton = nullptr;
  Gui2Button* menuFpsCapButton = nullptr;
  Gui2Button* ssaoQualityButton = nullptr;
  Gui2Button* pcfQualityButton = nullptr;
  Gui2Button* bloomQualityButton = nullptr;
  Gui2Button* vsyncButton = nullptr;
  Gui2Button* qualityPresetButton = nullptr;
  Gui2Button* colorDepthButton = nullptr;
  Gui2Button* fxaaButton = nullptr;
  Gui2Button* sharpenButton = nullptr;
  Gui2Button* gammaButton = nullptr;
  Gui2Button* pitchToneButton = nullptr;
  Gui2Button* timeOfDayButton = nullptr;
  Gui2Button* weatherButton = nullptr;

  Gui2Frame* bg = nullptr;
  Gui2Caption *restartCaption1 = nullptr, *restartCaption2 = nullptr, *restartCaption3 = nullptr;
  Gui2CaptureKey* captureKey = nullptr;
  Gui2Button* restartOkButton = nullptr;

  unsigned long pageCreatedTime_ms;
  bool autoAdvanceTriggered;
  pes13::ButtonMouseState buttonMouse;
};

class AudioPage : public Gui2Page {
public:
  AudioPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData);
  virtual ~AudioPage();

  virtual void Process() override;
  virtual void Exit() override;
  virtual void ProcessWindowingEvent(WindowingEvent* event) override;
  virtual void ProcessKeyboardEvent(KeyboardEvent* event) override;

protected:
  void RenderCanvas();
  void AdjustRow(int row, int delta);

  Gui2Image* canvas = nullptr;
  std::vector<pes13::SettingsHitBox> rowHits;
  SDL_Rect musicPillHitPx{0, 0, 0, 0};
  int selectedRow = 0;
  int hoveredRow = -1;
  int prevMouseX = -9999;
  int prevMouseY = -9999;
  bool hoveredMusicPill = false;
  bool prevMouseDown = true;
  bool needsRedraw = true;
  unsigned long pageCreatedTime_ms;
  unsigned long lastEqTick_ms = 0;
  bool autoAdvanceTriggered;
};

class GameSpeedPage : public Gui2Page {
public:
  GameSpeedPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData);
  virtual ~GameSpeedPage();

  virtual void Process() override;
  virtual void ProcessWindowingEvent(WindowingEvent* event) override;
  virtual void ProcessKeyboardEvent(KeyboardEvent* event) override;

protected:
  void RenderCanvas();
  void AdjustSpeed(int delta);

  Gui2Image* canvas = nullptr;
  std::vector<pes13::SettingsHitBox> rowHits;
  SDL_Rect musicPillHitPx{0, 0, 0, 0};
  int gameSpeed = 0;
  int prevMouseX = -9999;
  int prevMouseY = -9999;
  bool hoveredMusicPill = false;
  bool prevMouseDown = true;
  bool needsRedraw = true;
  unsigned long lastEqTick_ms = 0;
};

class MatchScreenPage : public Gui2Page {
public:
  MatchScreenPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData);
  virtual ~MatchScreenPage();

  virtual void Process() override;
  virtual void ProcessWindowingEvent(WindowingEvent* event) override;
  virtual void ProcessKeyboardEvent(KeyboardEvent* event) override;

protected:
  void RenderCanvas();
  void AdjustRow(int row, int delta);

  Gui2Image* canvas = nullptr;
  std::vector<pes13::SettingsHitBox> rowHits;
  SDL_Rect musicPillHitPx{0, 0, 0, 0};
  int selectedRow = 0;
  int hoveredRow = -1;
  int prevMouseX = -9999;
  int prevMouseY = -9999;
  bool hoveredMusicPill = false;
  bool prevMouseDown = true;
  bool needsRedraw = true;
  unsigned long lastEqTick_ms = 0;
};

class LanguagePage : public Gui2Page {
public:
  LanguagePage(Gui2WindowManager* windowManager, const Gui2PageData& pageData);
  virtual ~LanguagePage();

  virtual void Process() override;
  virtual void ProcessWindowingEvent(WindowingEvent* event) override;
  virtual void ProcessKeyboardEvent(KeyboardEvent* event) override;

protected:
  void RenderCanvas();
  void SelectLanguage(const std::string& languageCode);

  Gui2Image* canvas = nullptr;
  std::vector<std::string> langs;
  std::vector<pes13::SettingsHitBox> rowHits;
  SDL_Rect musicPillHitPx{0, 0, 0, 0};
  int selectedRow = 0;
  int hoveredRow = -1;
  int prevMouseX = -9999;
  int prevMouseY = -9999;
  bool hoveredMusicPill = false;
  bool prevMouseDown = true;
  bool needsRedraw = true;
  bool firstLaunchMode = false;
  unsigned long lastEqTick_ms = 0;
};

class ModSelectorPage : public Gui2Page {
public:
  ModSelectorPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData);
  virtual ~ModSelectorPage();

  virtual void Process() override;
  virtual void ProcessWindowingEvent(WindowingEvent* event) override;
  virtual void ProcessKeyboardEvent(KeyboardEvent* event) override;

protected:
  void RenderCanvas();
  void AdjustRow(int row, int delta);

  Gui2Image* canvas = nullptr;
  std::vector<pes13::SettingsHitBox> rowHits;
  SDL_Rect musicPillHitPx{0, 0, 0, 0};
  int selectedRow = 0;
  int hoveredRow = -1;
  int prevMouseX = -9999;
  int prevMouseY = -9999;
  bool hoveredMusicPill = false;
  bool prevMouseDown = true;
  bool needsRedraw = true;
  unsigned long lastEqTick_ms = 0;
};

#endif
