#include "settings.hpp"
#include "../hid/stickinput.hpp"
#include "../hid/universal_pad.hpp"
#include "../online/online_session.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <iterator>
#include <sstream>
#include <string>
#include <utility>
#include <vector>
#ifdef __APPLE__
#include <TargetConditionals.h>
#endif
#ifdef __ANDROID__
#include "systems/graphics/rendering/sokol_renderer3d.hpp"
#endif
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

#include "../main.hpp"
#include "framework/scheduler.hpp"
#include "graphics_options.hpp"
#include "managers/usereventmanager.hpp"
#include "menuscene.hpp"
#include "onthepitch/humanspeed.hpp"
#include "onthepitch/match.hpp"
#include "onthepitch/playercontrolsettings.hpp"
#include "pagefactory.hpp"
#include "pes13_ui.hpp"
#include "systems/graphics/rendering/r3d_messages.hpp"
#ifdef GF_USE_RMLUI
#include "systems/graphics/ui/rml_ui_manager.hpp"
#endif
#include "utils/gui2/widgets/text.hpp"
#include "utils/localization.hpp"

namespace {

constexpr unsigned long kMenuSmokeSettingsQuitDelay_ms = 500;
constexpr float kControllerDiagramAspectRatio = 128.0f / 148.0f;
constexpr float kControllerDiagramHeight = 30.0f;

bool MenuSmokeSettingsEnabled() {
  return GetConfiguration()->GetBool("menu_smoke_test_settings", false);
}

std::string MenuSmokeSettingsRoute() {
  return GetConfiguration()->Get("menu_smoke_test_settings_route", "");
}

IHIDevice* GetControllerIfAvailable(int controllerID) {
  const std::vector<IHIDevice*>& controllers = GetControllers();
  if (controllerID < 0 || controllerID >= static_cast<int>(controllers.size())) {
    return nullptr;
  }
  return controllers.at(controllerID);
}

HIDGamepad* GetGamepadIfAvailable(int controllerID) {
  IHIDevice* controller = GetControllerIfAvailable(controllerID);
  if (!controller || controller->GetDeviceType() != e_HIDeviceType_Gamepad) {
    return nullptr;
  }
  return static_cast<HIDGamepad*>(controller);
}

std::string HumanSpeedValueText(float speed, float defaultSpeed) {
  const int percentage = static_cast<int>(std::round(speed / defaultSpeed * 100.0f));
  std::ostringstream value;
  value << percentage << "% (" << std::fixed << std::setprecision(1) << speed << " m/s)";
  return value.str();
}

std::string AssistanceValueText(float value) {
  const int percent = static_cast<int>(std::round(value * 100.0f));
  if (percent <= 0) {
    return Localization::GetInstance().Translate("gameplay_assist_manual");
  } else if (percent < 40) {
    return TRF("gameplay_assist_semi", {std::to_string(percent)});
  } else if (percent < 90) {
    return TRF("gameplay_assist_assisted", {std::to_string(percent)});
  } else {
    return TRF("gameplay_assist_full", {std::to_string(percent)});
  }
}

std::string AgilityValueText(float value) {
  const int percent = static_cast<int>(std::round(value * 100.0f));
  const float mult = 0.75f + value * 0.5f;
  std::ostringstream ss;
  ss << percent << "% (" << std::fixed << std::setprecision(2) << mult << "x)";
  return ss.str();
}

std::string AccelerationValueText(float value) {
  const int percent = static_cast<int>(std::round(value * 100.0f));
  const float mult = 0.50f + value * 1.0f;
  std::ostringstream ss;
  ss << percent << "% (" << std::fixed << std::setprecision(2) << mult << "x)";
  return ss.str();
}

// SDL names non-character keys in English ("Left Shift"); translate those.
// Letters and digits keep SDL's name, which follows the active layout.
std::string KeyDisplayName(SDL_Keycode key) {
  static const std::pair<SDL_Keycode, const char*> kNamedKeys[] = {
      {SDLK_UP, "key_up"},
      {SDLK_RIGHT, "key_right"},
      {SDLK_DOWN, "key_down"},
      {SDLK_LEFT, "key_left"},
      {SDLK_SPACE, "key_space"},
      {SDLK_RETURN, "key_enter"},
      {SDLK_BACKSPACE, "key_backspace"},
      {SDLK_TAB, "key_tab"},
      {SDLK_ESCAPE, "key_escape"},
      {SDLK_DELETE, "key_delete"},
      {SDLK_INSERT, "key_insert"},
      {SDLK_HOME, "key_home"},
      {SDLK_END, "key_end"},
      {SDLK_PAGEUP, "key_page_up"},
      {SDLK_PAGEDOWN, "key_page_down"},
      {SDLK_LSHIFT, "key_left_shift"},
      {SDLK_RSHIFT, "key_right_shift"},
      {SDLK_LCTRL, "key_left_ctrl"},
      {SDLK_RCTRL, "key_right_ctrl"},
      {SDLK_LALT, "key_left_alt"},
      {SDLK_RALT, "key_right_alt"},
      {SDLK_CAPSLOCK, "key_caps_lock"},
  };
  for (const auto& named : kNamedKeys) {
    if (named.first == key)
      return TR(named.second);
  }
  const std::string name = SDL_GetKeyName(key);
  const std::string keypadPrefix = "Keypad ";
  if (name.compare(0, keypadPrefix.size(), keypadPrefix) == 0)
    return TRF("key_keypad", {name.substr(keypadPrefix.size())});
  return name;
}

Gui2Caption* AddSettingsNotice(Gui2Page* page, Gui2WindowManager* windowManager,
                               const std::string& name, float yPercent,
                               const std::string& caption) {
  Gui2Caption* notice = new Gui2Caption(windowManager, name, 15, yPercent, 70, 3, caption);
  page->AddView(notice);
  notice->SetPosition(50 - notice->GetTextWidthPercent() * 0.5, yPercent);
  notice->Show();
  return notice;
}

// Shrinks a settings panel to end just below the grid it holds: a fixed
// 70%-tall panel left short pages such as Audio mostly empty.
void FitSettingsFrameToGrid(Gui2Frame* frame, Gui2Grid* grid) {
  float frameWidth, frameHeight, gridX, gridY, gridWidth, gridHeight;
  frame->GetSize(frameWidth, frameHeight);
  grid->GetPosition(gridX, gridY);
  grid->GetSize(gridWidth, gridHeight);
  frame->SetSize(frameWidth, std::min(frameHeight, gridY + gridHeight + 3.0f));
}

Gui2Button* AddSettingsBackButton(Gui2Page* page, Gui2WindowManager* windowManager,
                                  const std::string& name, float yPercent = 78.0f) {
  Gui2Button* backButton = new Gui2Button(windowManager, name, 38, yPercent, 24, 3,
                                          Localization::GetInstance().Translate("action_back"));
  backButton->sig_OnClick.connect([page](...) { page->GoBack(); });
  page->AddView(backButton);
  backButton->Show();
  return backButton;
}

}  // namespace

SettingsPage::SettingsPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData)
    : Gui2Page(windowManager, pageData),
      pageCreatedTime_ms(EnvironmentManager::GetInstance().GetTime_ms()),
      autoAdvanceTriggered(false) {
  isSelectable = true;
  canvas = new Gui2Image(windowManager, "image_pes13_settings", 0, 0, 100, 100);
  this->AddView(canvas);
  canvas->Show();
  this->SetFocus();
  this->Show();
  RenderCanvas();
}

SettingsPage::~SettingsPage() {}

void SettingsPage::RenderCanvas() {
  needsRedraw = false;
  const unsigned long now_ms = EnvironmentManager::GetInstance().GetTime_ms();
  lastEqTick_ms = now_ms;
  TTF_Font* font = windowManager->GetStyle()->GetFont(e_TextType_Default);
  std::string trackTitle = "Rio Stadium Groove";
  if (GetGameTask() && GetGameTask()->GetMenuScene()) {
    trackTitle = GetGameTask()->GetMenuScene()->GetCurrentTrackTitle();
  }

  std::vector<pes13::SettingsRowItem> rows = {
      {TR("settings_match_screen"), "", TR("settings_desc_match_screen"), 0, 0, false, true},
      {TR("settings_audio"), "", TR("settings_desc_audio"), 0, 0, false, true},
      {TR("settings_game_speed"), "", TR("settings_desc_game_speed"), 0, 0, false, true},
      {TR("settings_gameplay"), "", TR("settings_desc_gameplay"), 0, 0, false, true},
      {TR("settings_controller"), "", TR("settings_desc_controller"), 0, 0, false, true},
      {TR("settings_graphics"), "", TR("settings_desc_graphics"), 0, 0, false, true},
      {TR("settings_language"), "", TR("settings_desc_language"), 0, 0, false, true},
      {TR("settings_mod_selector"), "", TR("settings_desc_mod_selector"), 0, 0, false, true},
  };

  pes13::DrawOnImage(canvas, [&](SDL_Surface* dst) {
    pes13::DrawSettingsScreen(dst, font, TR("settings_title"), rows, selectedRow, hoveredRow,
                              trackTitle, now_ms, hoveredMusicPill, musicPillHitPx, rowHits,
                              TR("action_confirm"), TR("action_back"));
  });
}

void SettingsPage::ActivateRow(int row) {
  windowManager->PlayClickSound();
  switch (row) {
    case 0: GoMatchScreen(); break;
    case 1: GoAudio(); break;
    case 2: GoGameSpeed(); break;
    case 3: GoGameplay(); break;
    case 4: GoController(); break;
    case 5: GoGraphics(); break;
    case 6: GoLanguage(); break;
    case 7: GoModSelector(); break;
    default: break;
  }
}

void SettingsPage::Process() {
  Gui2Page::Process();

  if (!autoAdvanceTriggered && MenuSmokeSettingsEnabled() &&
      EnvironmentManager::GetInstance().GetTime_ms() >=
          pageCreatedTime_ms + kMenuSmokeSettingsQuitDelay_ms) {
    autoAdvanceTriggered = true;
    const std::string route = MenuSmokeSettingsRoute();
    if (route == "gameplay") {
      printf("[menu-smoke] Settings page reached, opening Gameplay\n");
      GoGameplay();
      return;
    }
    if (route == "graphics") {
      printf("[menu-smoke] Settings page reached, opening Graphics\n");
      GoGraphics();
      return;
    }
    if (route == "audio") {
      printf("[menu-smoke] Settings page reached, opening Audio\n");
      GoAudio();
      return;
    }
    printf("[menu-smoke] Settings page reached successfully\n");
    GetMenuTask()->QuitGame();
  }

  const unsigned long now_ms = EnvironmentManager::GetInstance().GetTime_ms();
  const pes13::MouseState mouse = pes13::PollMouse(windowManager, prevMouseDown);
  float rawX = 0.0f, rawY = 0.0f;
  SDL_GetMouseState(&rawX, &rawY);
  const int mx = static_cast<int>(rawX);
  const int my = static_cast<int>(rawY);
  const bool mouseMoved = (mx != prevMouseX || my != prevMouseY);
  prevMouseX = mx;
  prevMouseY = my;

  const bool nowHoverMusic = pes13::HitRect(mouse, 3.2f, 3.2f, 25.5f, 5.0f);
  if (nowHoverMusic != hoveredMusicPill) {
    hoveredMusicPill = nowHoverMusic;
    needsRedraw = true;
  }
  if (mouse.clicked && nowHoverMusic) {
    windowManager->PlayClickSound();
    if (GetGameTask() && GetGameTask()->GetMenuScene())
      GetGameTask()->GetMenuScene()->NextTrack();
    needsRedraw = true;
    return;
  }

  int nowHover = -1;
  if (mouse.inBounds) {
    for (const auto& rh : rowHits) {
      if (pes13::HitRect(mouse, rh.x, rh.y, rh.w, rh.h)) {
        nowHover = rh.index;
        break;
      }
    }
  }
  if (mouseMoved && nowHover != hoveredRow) {
    hoveredRow = nowHover;
    if (nowHover >= 0 && nowHover != selectedRow) {
      selectedRow = nowHover;
      windowManager->PlayHoverSound();
    }
    needsRedraw = true;
  }
  if (mouse.clicked && nowHover >= 0) {
    selectedRow = nowHover;
    ActivateRow(selectedRow);
    return;
  }

  if (needsRedraw || now_ms >= lastEqTick_ms + 180) {
    RenderCanvas();
  }
}

void SettingsPage::ProcessWindowingEvent(WindowingEvent* event) {
  constexpr int kRows = 8;
  if (event->IsTabNext() || event->IsTabPrev()) {
    const int d = event->IsTabNext() ? 1 : -1;
    selectedRow = ((selectedRow + d) % kRows + kRows) % kRows;
    windowManager->PlayHoverSound();
    needsRedraw = true;
    event->Accept();
    return;
  }
  const Vector3 dir = event->GetDirection();
  if (fabs(dir.coords[1]) > 0.5f) {
    const int d = (dir.coords[1] > 0.0f) ? 1 : -1;
    selectedRow = ((selectedRow + d) % kRows + kRows) % kRows;
    windowManager->PlayHoverSound();
    needsRedraw = true;
    event->Accept();
    return;
  }
  if (event->IsActivate()) {
    ActivateRow(selectedRow);
    event->Accept();
    return;
  }
  if (event->IsEscape()) {
    GoBack();
    event->Accept();
    return;
  }
  Gui2Page::ProcessWindowingEvent(event);
}

void SettingsPage::ProcessKeyboardEvent(KeyboardEvent* event) {
  constexpr int kRows = 8;
  if (event->GetKeyOnce(SDLK_UP)) {
    selectedRow = ((selectedRow - 1) % kRows + kRows) % kRows;
    windowManager->PlayHoverSound();
    needsRedraw = true;
    event->Accept();
    return;
  }
  if (event->GetKeyOnce(SDLK_DOWN)) {
    selectedRow = (selectedRow + 1) % kRows;
    windowManager->PlayHoverSound();
    needsRedraw = true;
    event->Accept();
    return;
  }
  if (event->GetKeyOnce(SDLK_RETURN) || event->GetKeyOnce(SDLK_KP_ENTER)) {
    ActivateRow(selectedRow);
    event->Accept();
    return;
  }
  if (event->GetKeyOnce(SDLK_M)) {
    windowManager->PlayClickSound();
    if (GetGameTask() && GetGameTask()->GetMenuScene())
      GetGameTask()->GetMenuScene()->NextTrack();
    needsRedraw = true;
    event->Accept();
    return;
  }
  event->Ignore();
}

void SettingsPage::GoMatchScreen() {
  CreatePage(e_PageID_MatchScreen);
}

void SettingsPage::GoGameplay() {
  CreatePage(e_PageID_Gameplay);
}

void SettingsPage::GoController() {
  CreatePage(e_PageID_Controller);
}

void SettingsPage::GoGraphics() {
  CreatePage(e_PageID_Graphics);
}

void SettingsPage::GoAudio() {
  CreatePage(e_PageID_Audio);
}

void SettingsPage::GoGameSpeed() {
  CreatePage(e_PageID_GameSpeed);
}

void SettingsPage::GoLanguage() {
  CreatePage(e_PageID_Language);
}

void SettingsPage::GoModSelector() {
  CreatePage(e_PageID_ModSelector);
}

// GAMEPLAY MENU

// Seven sliders per column fill the grid with room for 6.7%-tall rows plus
// preset buttons below.
constexpr float kGameplaySliderHeight = 6.7f;

GameplayPage::GameplayPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData)
    : Gui2Page(windowManager, pageData),
      pageCreatedTime_ms(EnvironmentManager::GetInstance().GetTime_ms()),
      autoAdvanceTriggered(false) {
  const std::vector<float> kSixAssistSteps = {0.0f, 0.20f, 0.50f, 0.70f, 0.80f, 1.00f};

  Gui2Frame* frame = new Gui2Frame(windowManager, "frame_settings_gameplay", 10, 4, 80, 92, true);

  Gui2Caption* title = new Gui2Caption(windowManager, "caption_settings_gameplay", 2, 2, 76, 3.2f,
                                       TR("gameplay_title"));
  title->SetColor(windowManager->GetStyle()->GetColor(e_DecorationType_Bright2));
  frame->AddView(title);
  title->Show();

  slider_ShortPass_AutoDirection =
      new Gui2Slider(windowManager, "slider_shortpass_autodirection", 0, 0, 36,
                     kGameplaySliderHeight, TR("gameplay_short_pass_direction"));
  slider_ShortPass_AutoDirection->SetCustomSteps(kSixAssistSteps);
  slider_ShortPass_AutoDirection->AddHelperValue(
      Vector3(80, 80, 250), TR("settings_factory_default"), _default_ShortPass_AutoDirection);
  slider_ShortPass_AutoDirection->SetValue(GetConfiguration()->GetReal(
      "gameplay_shortpass_autodirection", _default_ShortPass_AutoDirection));

  slider_ShortPass_AutoPower =
      new Gui2Slider(windowManager, "slider_shortpass_autopower", 0, 0, 36, kGameplaySliderHeight,
                     TR("gameplay_short_pass_power"));
  slider_ShortPass_AutoPower->SetCustomSteps(kSixAssistSteps);
  slider_ShortPass_AutoPower->AddHelperValue(Vector3(80, 80, 250), TR("settings_factory_default"),
                                             _default_ShortPass_AutoPower);
  slider_ShortPass_AutoPower->SetValue(
      GetConfiguration()->GetReal("gameplay_shortpass_autopower", _default_ShortPass_AutoPower));

  slider_ThroughPass_AutoDirection =
      new Gui2Slider(windowManager, "slider_throughpass_autodirection", 0, 0, 36,
                     kGameplaySliderHeight, TR("gameplay_through_pass_direction"));
  slider_ThroughPass_AutoDirection->SetCustomSteps(kSixAssistSteps);
  slider_ThroughPass_AutoDirection->AddHelperValue(
      Vector3(80, 80, 250), TR("settings_factory_default"), _default_ThroughPass_AutoDirection);
  slider_ThroughPass_AutoDirection->SetValue(GetConfiguration()->GetReal(
      "gameplay_throughpass_autodirection", _default_ThroughPass_AutoDirection));

  slider_ThroughPass_AutoPower =
      new Gui2Slider(windowManager, "slider_throughpass_autopower", 0, 0, 36, kGameplaySliderHeight,
                     TR("gameplay_through_pass_power"));
  slider_ThroughPass_AutoPower->SetCustomSteps(kSixAssistSteps);
  slider_ThroughPass_AutoPower->AddHelperValue(Vector3(80, 80, 250), TR("settings_factory_default"),
                                               _default_ThroughPass_AutoPower);
  slider_ThroughPass_AutoPower->SetValue(GetConfiguration()->GetReal(
      "gameplay_throughpass_autopower", _default_ThroughPass_AutoPower));

  slider_HighPass_AutoDirection =
      new Gui2Slider(windowManager, "slider_highpass_autodirection", 0, 0, 36,
                     kGameplaySliderHeight, TR("gameplay_high_pass_direction"));
  slider_HighPass_AutoDirection->SetCustomSteps(kSixAssistSteps);
  slider_HighPass_AutoDirection->AddHelperValue(
      Vector3(80, 80, 250), TR("settings_factory_default"), _default_HighPass_AutoDirection);
  slider_HighPass_AutoDirection->SetValue(GetConfiguration()->GetReal(
      "gameplay_highpass_autodirection", _default_HighPass_AutoDirection));

  slider_HighPass_AutoPower = new Gui2Slider(windowManager, "slider_highpass_autopower", 0, 0, 36,
                                             kGameplaySliderHeight, TR("gameplay_high_pass_power"));
  slider_HighPass_AutoPower->SetCustomSteps(kSixAssistSteps);
  slider_HighPass_AutoPower->AddHelperValue(Vector3(80, 80, 250), TR("settings_factory_default"),
                                            _default_HighPass_AutoPower);
  slider_HighPass_AutoPower->SetValue(
      GetConfiguration()->GetReal("gameplay_highpass_autopower", _default_HighPass_AutoPower));

  slider_Shot_AutoDirection = new Gui2Slider(windowManager, "slider_shot_autodirection", 0, 0, 36,
                                             kGameplaySliderHeight, TR("gameplay_shot_direction"));
  slider_Shot_AutoDirection->SetCustomSteps(kSixAssistSteps);
  slider_Shot_AutoDirection->AddHelperValue(Vector3(80, 80, 250), TR("settings_factory_default"),
                                            _default_Shot_AutoDirection);
  slider_Shot_AutoDirection->SetValue(
      GetConfiguration()->GetReal("gameplay_shot_autodirection", _default_Shot_AutoDirection));

  slider_Agility = new Gui2Slider(windowManager, "slider_agility", 0, 0, 36, kGameplaySliderHeight,
                                  TR("gameplay_human_agility"));
  slider_Agility->AddHelperValue(Vector3(80, 80, 250), TR("settings_factory_default"),
                                 _default_AgilityFactor);
  slider_Agility->SetValue(
      GetConfiguration()->GetReal("gameplay_agilityfactor", _default_AgilityFactor));

  slider_Acceleration = new Gui2Slider(windowManager, "slider_acceleration", 0, 0, 36,
                                       kGameplaySliderHeight, TR("gameplay_human_acceleration"));
  slider_Acceleration->AddHelperValue(Vector3(80, 80, 250), TR("settings_factory_default"),
                                      _default_AccelerationFactor);
  slider_Acceleration->SetValue(
      GetConfiguration()->GetReal("gameplay_accelerationfactor", _default_AccelerationFactor));

  slider_SlowDribbleSpeed =
      new Gui2Slider(windowManager, "slider_human_slowdribblespeed", 0, 0, 36,
                     kGameplaySliderHeight, TR("gameplay_human_slow_dribble_speed"));
  slider_SlowDribbleSpeed->SetQuantization(HumanSpeedSliderSteps(HumanSpeedType::SlowDribble));
  slider_SlowDribbleSpeed->AddHelperValue(
      Vector3(80, 80, 250), TR("settings_factory_default"),
      HumanSpeedSliderFromSpeed(kDefaultHumanSlowDribbleSpeed, HumanSpeedType::SlowDribble));
  slider_SlowDribbleSpeed->SetValue(HumanSpeedSliderFromSpeed(
      ReadConfiguredHumanSpeed(*GetConfiguration(), HumanSpeedType::SlowDribble),
      HumanSpeedType::SlowDribble));

  slider_RunSpeed = new Gui2Slider(windowManager, "slider_human_runspeed", 0, 0, 36,
                                   kGameplaySliderHeight, TR("gameplay_human_run_speed"));
  slider_RunSpeed->SetQuantization(HumanSpeedSliderSteps(HumanSpeedType::Run));
  slider_RunSpeed->AddHelperValue(
      Vector3(80, 80, 250), TR("settings_factory_default"),
      HumanSpeedSliderFromSpeed(kDefaultHumanRunSpeed, HumanSpeedType::Run));
  slider_RunSpeed->SetValue(HumanSpeedSliderFromSpeed(
      ReadConfiguredHumanSpeed(*GetConfiguration(), HumanSpeedType::Run), HumanSpeedType::Run));

  slider_SprintSpeed = new Gui2Slider(windowManager, "slider_human_sprintspeed", 0, 0, 36,
                                      kGameplaySliderHeight, TR("gameplay_human_sprint_speed"));
  slider_SprintSpeed->SetQuantization(HumanSpeedSliderSteps(HumanSpeedType::Sprint));
  slider_SprintSpeed->AddHelperValue(
      Vector3(80, 80, 250), TR("settings_factory_default"),
      HumanSpeedSliderFromSpeed(kDefaultHumanSprintSpeed, HumanSpeedType::Sprint));
  slider_SprintSpeed->SetValue(HumanSpeedSliderFromSpeed(
      ReadConfiguredHumanSpeed(*GetConfiguration(), HumanSpeedType::Sprint),
      HumanSpeedType::Sprint));

  slider_PlayerSwitchMode =
      new Gui2Slider(windowManager, "slider_player_switch_mode", 0, 0, 36, kGameplaySliderHeight,
                     TR("gameplay_player_switch_assisted"));
  slider_PlayerSwitchMode->SetQuantization(2);
  slider_PlayerSwitchMode->AddHelperValue(Vector3(80, 80, 250), TR("settings_factory_default"),
                                          0.0f);
  slider_PlayerSwitchMode->SetValue(
      PlayerSwitchModeToSlider(ReadConfiguredPlayerSwitchMode(*GetConfiguration())));

  slider_Quantization = new Gui2Slider(windowManager, "slider_quantization", 0, 0, 36,
                                       kGameplaySliderHeight, TR("gameplay_input_quantization"));
  slider_Quantization->AddHelperValue(Vector3(80, 80, 250), TR("settings_factory_default"),
                                      _default_QuantizedDirectionBias);
  slider_Quantization->SetValue(GetConfiguration()->GetReal("gameplay_quantizeddirectionbias",
                                                            _default_QuantizedDirectionBias));

  // Initialize and connect dynamic caption updaters
  UpdateAssistanceCaptions();
  UpdatePhysicsCaptions();
  UpdateHumanSpeedCaptions();
  UpdatePlayerSwitchCaption();
  UpdateQuantizationCaption();

  slider_ShortPass_AutoDirection->sig_OnChange.connect(
      [this](Gui2Slider*) { UpdateAssistanceCaptions(); });
  slider_ShortPass_AutoPower->sig_OnChange.connect(
      [this](Gui2Slider*) { UpdateAssistanceCaptions(); });
  slider_ThroughPass_AutoDirection->sig_OnChange.connect(
      [this](Gui2Slider*) { UpdateAssistanceCaptions(); });
  slider_ThroughPass_AutoPower->sig_OnChange.connect(
      [this](Gui2Slider*) { UpdateAssistanceCaptions(); });
  slider_HighPass_AutoDirection->sig_OnChange.connect(
      [this](Gui2Slider*) { UpdateAssistanceCaptions(); });
  slider_HighPass_AutoPower->sig_OnChange.connect(
      [this](Gui2Slider*) { UpdateAssistanceCaptions(); });
  slider_Shot_AutoDirection->sig_OnChange.connect(
      [this](Gui2Slider*) { UpdateAssistanceCaptions(); });

  slider_Agility->sig_OnChange.connect([this](Gui2Slider*) { UpdatePhysicsCaptions(); });
  slider_Acceleration->sig_OnChange.connect([this](Gui2Slider*) { UpdatePhysicsCaptions(); });
  slider_SlowDribbleSpeed->sig_OnChange.connect(
      [this](Gui2Slider*) { UpdateHumanSpeedCaptions(); });
  slider_RunSpeed->sig_OnChange.connect([this](Gui2Slider*) { UpdateHumanSpeedCaptions(); });
  slider_SprintSpeed->sig_OnChange.connect([this](Gui2Slider*) { UpdateHumanSpeedCaptions(); });
  slider_PlayerSwitchMode->sig_OnChange.connect(
      [this](Gui2Slider*) { UpdatePlayerSwitchCaption(); });
  slider_Quantization->sig_OnChange.connect([this](Gui2Slider*) { UpdateQuantizationCaption(); });

  const Vector3 gold = windowManager->GetStyle()->GetColor(e_DecorationType_Toggled);
  Gui2Caption* assistanceHeader = new Gui2Caption(windowManager, "caption_gameplay_assistance", 2,
                                                  6, 36, 3, TR("gameplay_assistance_header"));
  assistanceHeader->SetColor(gold);
  Gui2Caption* humanControlHeader =
      new Gui2Caption(windowManager, "caption_gameplay_human_control", 40, 6, 36, 3,
                      TR("gameplay_human_control_header"));
  humanControlHeader->SetColor(gold);
  frame->AddView(assistanceHeader);
  frame->AddView(humanControlHeader);
  assistanceHeader->Show();
  humanControlHeader->Show();

  Gui2Grid* gridMain = new Gui2Grid(windowManager, "grid_settings_gameplay", 2, 9.5, 76, 63);

  gridMain->AddView(slider_ShortPass_AutoDirection, 0, 0);
  gridMain->AddView(slider_ShortPass_AutoPower, 1, 0);
  gridMain->AddView(slider_ThroughPass_AutoDirection, 2, 0);
  gridMain->AddView(slider_ThroughPass_AutoPower, 3, 0);
  gridMain->AddView(slider_HighPass_AutoDirection, 4, 0);
  gridMain->AddView(slider_HighPass_AutoPower, 5, 0);
  gridMain->AddView(slider_Shot_AutoDirection, 6, 0);

  gridMain->AddView(slider_Agility, 0, 1);
  gridMain->AddView(slider_Acceleration, 1, 1);
  gridMain->AddView(slider_SlowDribbleSpeed, 2, 1);
  gridMain->AddView(slider_RunSpeed, 3, 1);
  gridMain->AddView(slider_SprintSpeed, 4, 1);
  gridMain->AddView(slider_PlayerSwitchMode, 5, 1);
  gridMain->AddView(slider_Quantization, 6, 1);

  gridMain->UpdateLayout(0.5);
  gridMain->Show();
  frame->AddView(gridMain);

  allSliders = {
      slider_ShortPass_AutoDirection,   slider_ShortPass_AutoPower,
      slider_ThroughPass_AutoDirection, slider_ThroughPass_AutoPower,
      slider_HighPass_AutoDirection,    slider_HighPass_AutoPower,
      slider_Shot_AutoDirection,        slider_Agility,
      slider_Acceleration,              slider_SlowDribbleSpeed,
      slider_RunSpeed,                  slider_SprintSpeed,
      slider_PlayerSwitchMode,          slider_Quantization,
  };

  buttonPreset100 =
      new Gui2Button(windowManager, "button_settings_gameplay_preset_100", 2.0f, 74.0f, 11.4f, 3.6f,
                     "Yardim %100");
  buttonPreset100->sig_OnClick.connect([this](...) { ApplyAssistPreset(1.00f); });
  frame->AddView(buttonPreset100);
  buttonPreset100->Show();

  buttonPreset80 =
      new Gui2Button(windowManager, "button_settings_gameplay_preset_80", 14.3f, 74.0f, 11.4f, 3.6f,
                     "Yardim %80");
  buttonPreset80->sig_OnClick.connect([this](...) { ApplyAssistPreset(0.80f); });
  frame->AddView(buttonPreset80);
  buttonPreset80->Show();

  buttonPreset70 =
      new Gui2Button(windowManager, "button_settings_gameplay_preset_70", 26.6f, 74.0f, 11.4f, 3.6f,
                     "Yardim %70");
  buttonPreset70->sig_OnClick.connect([this](...) { ApplyAssistPreset(0.70f); });
  frame->AddView(buttonPreset70);
  buttonPreset70->Show();

  buttonTouchControls = new Gui2Button(windowManager, "button_settings_gameplay_touch", 39.2f,
                                         74.0f, 36.8f, 3.6f, "");
  buttonTouchControls->sig_OnClick.connect([this](...) { OnToggleTouchControls(); });
  frame->AddView(buttonTouchControls);
  buttonTouchControls->Show();
  UpdateTouchControlsCaption();

  buttonSensitivity = new Gui2Button(windowManager, "button_settings_gameplay_sensitivity", 2.0f,
                                       78.6f, 24.0f, 3.6f, "");
  buttonSensitivity->sig_OnClick.connect([this](...) { OnCycleSensitivity(); });
  frame->AddView(buttonSensitivity);
  buttonSensitivity->Show();

  buttonInstantShot = new Gui2Button(windowManager, "button_settings_gameplay_instant_shot", 27.0f,
                                       78.6f, 24.0f, 3.6f, "");
  buttonInstantShot->sig_OnClick.connect([this](...) { OnToggleInstantShot(); });
  frame->AddView(buttonInstantShot);
  buttonInstantShot->Show();

  buttonInstantPass = new Gui2Button(windowManager, "button_settings_gameplay_instant_pass", 52.0f,
                                       78.6f, 24.0f, 3.6f, "");
  buttonInstantPass->sig_OnClick.connect([this](...) { OnToggleInstantPass(); });
  frame->AddView(buttonInstantPass);
  buttonInstantPass->Show();
  UpdateSensitivityCaptions();

  buttonDefaults =
      new Gui2Button(windowManager, "button_settings_gameplay_defaults", 16.0f, 83.6f, 22.0f, 3.6f,
                     Localization::GetInstance().Translate("settings_reset_defaults"));
  buttonDefaults->sig_OnClick.connect([this](...) { SetDefaults(); });
  frame->AddView(buttonDefaults);
  buttonDefaults->Show();

  backButton =
      new Gui2Button(windowManager, "button_settings_gameplay_back", 42.0f, 83.6f, 22.0f, 3.6f,
                     Localization::GetInstance().Translate("action_back"));
  backButton->sig_OnClick.connect([this](...) { GoBack(); });
  frame->AddView(backButton);
  backButton->Show();

  bottomButtons = {buttonPreset100, buttonPreset80, buttonPreset70, buttonTouchControls,
                   buttonSensitivity, buttonInstantShot, buttonInstantPass, buttonDefaults,
                   backButton};

  frame->Show();
  this->AddView(frame);

  slider_ShortPass_AutoDirection->SetFocus();

  this->Show();
}

GameplayPage::~GameplayPage() {}

void GameplayPage::ApplyAssistPreset(float value) {
  windowManager->PlayClickSound();
  slider_ShortPass_AutoDirection->SetValue(value);
  slider_ShortPass_AutoPower->SetValue(value);
  slider_ThroughPass_AutoDirection->SetValue(value);
  slider_ThroughPass_AutoPower->SetValue(value);
  slider_HighPass_AutoDirection->SetValue(value);
  slider_HighPass_AutoPower->SetValue(value);
  slider_Shot_AutoDirection->SetValue(value);
  UpdateAssistanceCaptions();
}

void GameplayPage::SetDefaults() {
  slider_ShortPass_AutoDirection->SetValue(_default_ShortPass_AutoDirection);
  slider_ShortPass_AutoPower->SetValue(_default_ShortPass_AutoPower);
  slider_ThroughPass_AutoDirection->SetValue(_default_ThroughPass_AutoDirection);
  slider_ThroughPass_AutoPower->SetValue(_default_ThroughPass_AutoPower);
  slider_HighPass_AutoDirection->SetValue(_default_HighPass_AutoDirection);
  slider_HighPass_AutoPower->SetValue(_default_HighPass_AutoPower);
  slider_Shot_AutoDirection->SetValue(_default_Shot_AutoDirection);

  slider_Agility->SetValue(_default_AgilityFactor);
  slider_Acceleration->SetValue(_default_AccelerationFactor);
  slider_SlowDribbleSpeed->SetValue(
      HumanSpeedSliderFromSpeed(kDefaultHumanSlowDribbleSpeed, HumanSpeedType::SlowDribble));
  slider_RunSpeed->SetValue(HumanSpeedSliderFromSpeed(kDefaultHumanRunSpeed, HumanSpeedType::Run));
  slider_SprintSpeed->SetValue(
      HumanSpeedSliderFromSpeed(kDefaultHumanSprintSpeed, HumanSpeedType::Sprint));
  slider_PlayerSwitchMode->SetValue(0.0f);
  slider_Quantization->SetValue(_default_QuantizedDirectionBias);

  GetConfiguration()->SetInt("gameplay_button_sensitivity", 0);
  GetConfiguration()->SetBool("gameplay_instant_shot", false);
  GetConfiguration()->SetBool("gameplay_instant_pass", false);

  UpdateAssistanceCaptions();
  UpdatePhysicsCaptions();
  UpdateHumanSpeedCaptions();
  UpdatePlayerSwitchCaption();
  UpdateQuantizationCaption();
  UpdateSensitivityCaptions();
}

void GameplayPage::UpdateAssistanceCaptions() {
  slider_ShortPass_AutoDirection->SetCaption(TR("gameplay_short_pass_direction"));
  slider_ShortPass_AutoDirection->SetValueText(
      AssistanceValueText(slider_ShortPass_AutoDirection->GetValue()));

  slider_ShortPass_AutoPower->SetCaption(TR("gameplay_short_pass_power"));
  slider_ShortPass_AutoPower->SetValueText(
      AssistanceValueText(slider_ShortPass_AutoPower->GetValue()));

  slider_ThroughPass_AutoDirection->SetCaption(TR("gameplay_through_pass_direction"));
  slider_ThroughPass_AutoDirection->SetValueText(
      AssistanceValueText(slider_ThroughPass_AutoDirection->GetValue()));

  slider_ThroughPass_AutoPower->SetCaption(TR("gameplay_through_pass_power"));
  slider_ThroughPass_AutoPower->SetValueText(
      AssistanceValueText(slider_ThroughPass_AutoPower->GetValue()));

  slider_HighPass_AutoDirection->SetCaption(TR("gameplay_high_pass_direction"));
  slider_HighPass_AutoDirection->SetValueText(
      AssistanceValueText(slider_HighPass_AutoDirection->GetValue()));

  slider_HighPass_AutoPower->SetCaption(TR("gameplay_high_pass_power"));
  slider_HighPass_AutoPower->SetValueText(
      AssistanceValueText(slider_HighPass_AutoPower->GetValue()));

  slider_Shot_AutoDirection->SetCaption(TR("gameplay_shot_direction"));
  slider_Shot_AutoDirection->SetValueText(
      AssistanceValueText(slider_Shot_AutoDirection->GetValue()));
}

void GameplayPage::UpdatePhysicsCaptions() {
  slider_Agility->SetCaption(TR("gameplay_human_agility"));
  slider_Agility->SetValueText(AgilityValueText(slider_Agility->GetValue()));

  slider_Acceleration->SetCaption(TR("gameplay_human_acceleration"));
  slider_Acceleration->SetValueText(AccelerationValueText(slider_Acceleration->GetValue()));
}

void GameplayPage::UpdateHumanSpeedCaptions() {
  slider_SlowDribbleSpeed->SetCaption(TR("gameplay_human_slow_dribble_speed"));
  slider_SlowDribbleSpeed->SetValueText(HumanSpeedValueText(
      HumanSpeedFromSlider(slider_SlowDribbleSpeed->GetValue(), HumanSpeedType::SlowDribble),
      kDefaultHumanSlowDribbleSpeed));
  slider_RunSpeed->SetCaption(TR("gameplay_human_run_speed"));
  slider_RunSpeed->SetValueText(
      HumanSpeedValueText(HumanSpeedFromSlider(slider_RunSpeed->GetValue(), HumanSpeedType::Run),
                          kDefaultHumanRunSpeed));
  slider_SprintSpeed->SetCaption(TR("gameplay_human_sprint_speed"));
  slider_SprintSpeed->SetValueText(HumanSpeedValueText(
      HumanSpeedFromSlider(slider_SprintSpeed->GetValue(), HumanSpeedType::Sprint),
      kDefaultHumanSprintSpeed));
}

void GameplayPage::UpdatePlayerSwitchCaption() {
  const PlayerSwitchMode mode = PlayerSwitchModeFromSlider(slider_PlayerSwitchMode->GetValue());
  slider_PlayerSwitchMode->SetCaption(TR("gameplay_player_switch"));
  slider_PlayerSwitchMode->SetValueText(mode == PlayerSwitchMode::FullyManual
                                            ? TR("gameplay_player_switch_manual_value")
                                            : TR("gameplay_player_switch_assisted_value"));
}

void GameplayPage::UpdateQuantizationCaption() {
  float val = slider_Quantization->GetValue();
  std::string label;
  if (val <= 0.05f) {
    label = TR("gameplay_quantization_analog");
  } else if (val >= 0.95f) {
    label = TR("gameplay_quantization_pes8");
  } else if (std::abs(val - 0.5f) <= 0.1f) {
    label = TR("gameplay_quantization_pes16");
  } else {
    label = std::to_string(static_cast<int>(std::round(val * 100.0f))) + "%";
  }
  slider_Quantization->SetCaption(TR("gameplay_input_quantization"));
  slider_Quantization->SetValueText(label);
}

void GameplayPage::OnToggleTouchControls() {
  windowManager->PlayClickSound();
  const TouchControlsMode cur = UserEventManager::ParseTouchControlsMode(*GetConfiguration());
  TouchControlsMode next = TouchControlsMode::AlwaysOn;
  if (cur == TouchControlsMode::Auto) {
    next = TouchControlsMode::AlwaysOn;
  } else if (cur == TouchControlsMode::AlwaysOn) {
    next = TouchControlsMode::AlwaysOff;
  } else {
    next = TouchControlsMode::Auto;
  }
  UserEventManager::SaveTouchControlsMode(*GetConfiguration(), next);
  GetConfiguration()->SaveFile(GetConfigFilename());
  UpdateTouchControlsCaption();
}

void GameplayPage::UpdateTouchControlsCaption() {
  if (!buttonTouchControls || !buttonTouchControls->GetCaptionWidget())
    return;
  const TouchControlsMode mode = UserEventManager::ParseTouchControlsMode(*GetConfiguration());
  const char* stateKey = "touch_auto";
  if (mode == TouchControlsMode::AlwaysOn) {
    stateKey = "touch_always_on";
  } else if (mode == TouchControlsMode::AlwaysOff) {
    stateKey = "touch_off";
  }
  buttonTouchControls->GetCaptionWidget()->SetCaption(TR("settings_touch_controls") + ": " +
                                                      TR(stateKey));
}

void GameplayPage::OnCycleSensitivity() {
  windowManager->PlayClickSound();
  const int cur = std::clamp(GetConfiguration()->GetInt("gameplay_button_sensitivity", 0), 0, 2);
  const int next = (cur + 1) % 3;
  GetConfiguration()->SetInt("gameplay_button_sensitivity", next);
  GetConfiguration()->SaveFile(GetConfigFilename());
  UpdateSensitivityCaptions();
}

void GameplayPage::OnToggleInstantShot() {
  windowManager->PlayClickSound();
  const bool next = !GetConfiguration()->GetBool("gameplay_instant_shot", false);
  GetConfiguration()->SetBool("gameplay_instant_shot", next);
  GetConfiguration()->SaveFile(GetConfigFilename());
  UpdateSensitivityCaptions();
}

void GameplayPage::OnToggleInstantPass() {
  windowManager->PlayClickSound();
  const bool next = !GetConfiguration()->GetBool("gameplay_instant_pass", false);
  GetConfiguration()->SetBool("gameplay_instant_pass", next);
  GetConfiguration()->SaveFile(GetConfigFilename());
  UpdateSensitivityCaptions();
}

void GameplayPage::UpdateSensitivityCaptions() {
  const int sens = std::clamp(GetConfiguration()->GetInt("gameplay_button_sensitivity", 0), 0, 2);
  const char* sensKey =
      (sens == 2) ? "gameplay_btn_sens_instant"
                  : ((sens == 1) ? "gameplay_btn_sens_sensitive" : "gameplay_btn_sens_normal");
  if (buttonSensitivity && buttonSensitivity->GetCaptionWidget()) {
    buttonSensitivity->GetCaptionWidget()->SetCaption(TR("gameplay_btn_sensitivity") + ": " +
                                                      TR(sensKey));
  }
  const bool instantShot = GetConfiguration()->GetBool("gameplay_instant_shot", false);
  if (buttonInstantShot && buttonInstantShot->GetCaptionWidget()) {
    buttonInstantShot->GetCaptionWidget()->SetCaption(
        TR("gameplay_instant_shot") + ": " +
        TR(instantShot ? "graphics_level_on" : "graphics_level_off"));
  }
  const bool instantPass = GetConfiguration()->GetBool("gameplay_instant_pass", false);
  if (buttonInstantPass && buttonInstantPass->GetCaptionWidget()) {
    buttonInstantPass->GetCaptionWidget()->SetCaption(
        TR("gameplay_instant_pass") + ": " +
        TR(instantPass ? "graphics_level_on" : "graphics_level_off"));
  }
}

void GameplayPage::Process() {
  Gui2Page::Process();

  const pes13::MouseState mouse = pes13::PollMouse(windowManager, prevMouseDown);
  if (mouse.clicked) {
    for (Gui2Button* btn : bottomButtons) {
      if (!btn)
        continue;
      float bx = 0.0f, by = 0.0f, bw = 0.0f, bh = 0.0f;
      btn->GetDerivedPosition(bx, by);
      btn->GetSize(bw, bh);
      if (pes13::HitRect(mouse, bx, by, bw, bh)) {
        btn->SetFocus();
        windowManager->PlayClickSound();
        btn->sig_OnClick(btn);
        return;
      }
    }
    for (Gui2Slider* s : allSliders) {
      if (!s)
        continue;
      float sx = 0.0f, sy = 0.0f, sw = 0.0f, sh = 0.0f;
      s->GetDerivedPosition(sx, sy);
      s->GetSize(sw, sh);
      if (sw > 0.5f && pes13::HitRect(mouse, sx, sy, sw, sh)) {
        s->SetFocus();
        const float norm = std::clamp((mouse.x - sx) / sw, 0.0f, 1.0f);
        s->SetValue(norm);
        windowManager->PlayClickSound();
        s->sig_OnChange(s);
        return;
      }
    }
  }

  if (!autoAdvanceTriggered && MenuSmokeSettingsEnabled() &&
      MenuSmokeSettingsRoute() == "gameplay" &&
      EnvironmentManager::GetInstance().GetTime_ms() >=
          pageCreatedTime_ms + kMenuSmokeSettingsQuitDelay_ms) {
    autoAdvanceTriggered = true;
    printf("[menu-smoke] Settings Gameplay page reached successfully\n");
    GetMenuTask()->QuitGame();
  }
}

void GameplayPage::Exit() {
  GetConfiguration()->Set("gameplay_shortpass_autodirection",
                          slider_ShortPass_AutoDirection->GetValue());
  GetConfiguration()->Set("gameplay_shortpass_autopower", slider_ShortPass_AutoPower->GetValue());

  GetConfiguration()->Set("gameplay_throughpass_autodirection",
                          slider_ThroughPass_AutoDirection->GetValue());
  GetConfiguration()->Set("gameplay_throughpass_autopower",
                          slider_ThroughPass_AutoPower->GetValue());

  GetConfiguration()->Set("gameplay_highpass_autodirection",
                          slider_HighPass_AutoDirection->GetValue());
  GetConfiguration()->Set("gameplay_highpass_autopower", slider_HighPass_AutoPower->GetValue());

  GetConfiguration()->Set("gameplay_shot_autodirection", slider_Shot_AutoDirection->GetValue());

  GetConfiguration()->Set("gameplay_agilityfactor", slider_Agility->GetValue());
  GetConfiguration()->Set("gameplay_accelerationfactor", slider_Acceleration->GetValue());
  GetConfiguration()->Set(
      HumanSpeedConfigKey(HumanSpeedType::SlowDribble),
      HumanSpeedFromSlider(slider_SlowDribbleSpeed->GetValue(), HumanSpeedType::SlowDribble));
  GetConfiguration()->Set(HumanSpeedConfigKey(HumanSpeedType::Run),
                          HumanSpeedFromSlider(slider_RunSpeed->GetValue(), HumanSpeedType::Run));
  GetConfiguration()->Set(
      HumanSpeedConfigKey(HumanSpeedType::Sprint),
      HumanSpeedFromSlider(slider_SprintSpeed->GetValue(), HumanSpeedType::Sprint));
  GetConfiguration()->Set(kPlayerSwitchModeConfigKey, slider_PlayerSwitchMode->GetValue());
  GetConfiguration()->Set("gameplay_quantizeddirectionbias", slider_Quantization->GetValue());

  GetConfiguration()->SaveFile(GetConfigFilename());

  Gui2Page::Exit();
}

// CONTROLLER MENU

ControllerPage::ControllerPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData)
    : Gui2Page(windowManager, pageData) {
  const Vector3 cyan = windowManager->GetStyle()->GetColor(e_DecorationType_Bright2);
  const Vector3 gold = windowManager->GetStyle()->GetColor(e_DecorationType_Toggled);

  Gui2Frame* frame =
      new Gui2Frame(windowManager, "frame_settings_controller", 8, 8, 84, 82, true);
  this->AddView(frame);
  frame->Show();

  Gui2Caption* title = new Gui2Caption(windowManager, "caption_settings_controller", 3, 2, 78, 3.5f,
                                       Localization::GetInstance().Translate("controller_title"));
  title->SetColor(cyan);
  frame->AddView(title);
  title->Show();

  Gui2Button* buttonKeyboard =
      new Gui2Button(windowManager, "button_keyboard", 0, 0, 30, 4,
                     Localization::GetInstance().Translate("controller_keyboard"));
  Gui2Button* buttonGamepads =
      new Gui2Button(windowManager, "button_gamepads", 0, 0, 30, 4,
                     Localization::GetInstance().Translate("controller_gamepads"));
  buttonInputApi = nullptr;
  Gui2Button* buttonBack =
      new Gui2Button(windowManager, "button_settings_controller_back", 0, 0, 30, 4,
                     Localization::GetInstance().Translate("action_back"));

  buttonKeyboard->sig_OnClick.connect([this](...) { GoKeyboard(); });
  buttonGamepads->sig_OnClick.connect([this](...) { GoGamepads(); });
  buttonBack->sig_OnClick.connect([this](...) { GoBack(); });

  Gui2Grid* grid = new Gui2Grid(windowManager, "controllersettingsgrid", 3, 10, 32, 60);

  grid->AddView(buttonKeyboard, 0, 0);
  grid->AddView(buttonGamepads, 1, 0);
  grid->AddView(buttonBack, 2, 0);

  grid->UpdateLayout(0.6f);
  frame->AddView(grid);
  grid->Show();

  // PES 2013 Attack & Defense control scheme panel on the right
  Gui2Frame* schemePanel =
      new Gui2Frame(windowManager, "frame_controller_scheme", 36, 10, 45, 68, true);
  frame->AddView(schemePanel);
  schemePanel->Show();

  Gui2Caption* schemeTitle = new Gui2Caption(windowManager, "caption_ctrl_scheme_title", 2, 2, 41,
                                             3.0f, TR("controller_scheme_title"));
  schemeTitle->SetColor(cyan);
  schemePanel->AddView(schemeTitle);
  schemeTitle->Show();

  const float diagHeight = 16.0f;
  const float diagWidth =
      windowManager->GetWidthPercentForHeight(diagHeight, kControllerDiagramAspectRatio);
  Gui2Image* ctrlLeft = new Gui2Image(windowManager, "image_ctrl_overview_left",
                                      22.5f - diagWidth - 1.0f, 6.0f, diagWidth, diagHeight);
  ctrlLeft->LoadImage("media/menu/controller/controller_left.png");
  schemePanel->AddView(ctrlLeft);
  ctrlLeft->Show();

  Gui2Image* ctrlRight = new Gui2Image(windowManager, "image_ctrl_overview_right", 23.5f, 6.0f,
                                       diagWidth, diagHeight);
  ctrlRight->LoadImage("media/menu/controller/controller_right.png");
  schemePanel->AddView(ctrlRight);
  ctrlRight->Show();

  Gui2Caption* atkHeader = new Gui2Caption(windowManager, "caption_ctrl_atk_header", 2, 24.0f, 41,
                                           2.6f, TR("controller_scheme_attack"));
  atkHeader->SetColor(gold);
  schemePanel->AddView(atkHeader);
  atkHeader->Show();

  const char* atkKeys[] = {"controller_scheme_shortpass", "controller_scheme_throughpass",
                           "controller_scheme_highpass",  "controller_scheme_shot",
                           "controller_scheme_sprint",    "controller_scheme_switch"};
  for (int i = 0; i < 6; ++i) {
    Gui2Caption* line = new Gui2Caption(windowManager, "caption_ctrl_atk_" + int_to_str(i), 2,
                                        27.2f + i * 3.2f, 41, 2.3f, TR(atkKeys[i]));
    schemePanel->AddView(line);
    line->Show();
  }

  Gui2Caption* defHeader = new Gui2Caption(windowManager, "caption_ctrl_def_header", 2, 48.0f, 41,
                                           2.6f, TR("controller_scheme_defense"));
  defHeader->SetColor(gold);
  schemePanel->AddView(defHeader);
  defHeader->Show();

  const char* defKeys[] = {"controller_scheme_pressure", "controller_scheme_teampressure",
                           "controller_scheme_sliding", "controller_scheme_keeper"};
  for (int i = 0; i < 4; ++i) {
    Gui2Caption* line = new Gui2Caption(windowManager, "caption_ctrl_def_" + int_to_str(i), 2,
                                        51.2f + i * 3.2f, 41, 2.3f, TR(defKeys[i]));
    schemePanel->AddView(line);
    line->Show();
  }

  buttonKeyboard->SetFocus();

  this->Show();
}

ControllerPage::~ControllerPage() {}

void ControllerPage::Process() {
  Gui2Page::Process();
  pes13::PollGui2Buttons(this, windowManager, buttonMouse);
}

void ControllerPage::GoKeyboard() {
  CreatePage(e_PageID_Keyboard);
}

void ControllerPage::GoGamepads() {
  CreatePage(e_PageID_Gamepads);
}

void ControllerPage::OnToggleInputApi() {
  const bool next = !GetConfiguration()->GetBool("input_xinput_mode", true);
  GetConfiguration()->SetBool("input_xinput_mode", next);
  GetConfiguration()->SaveFile(GetConfigFilename());
  if (buttonInputApi && buttonInputApi->GetCaptionWidget()) {
    buttonInputApi->GetCaptionWidget()->SetCaption(
        TR("controller_api_mode") + ": " + (next ? "XInput" : "DirectInput"));
  }
}

// CONTROLLERS: KEYBOARD MENU

KeyboardPage::KeyboardPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData)
    : Gui2Page(windowManager, pageData) {
  const Vector3 cyan = windowManager->GetStyle()->GetColor(e_DecorationType_Bright2);

  Gui2Frame* frame = new Gui2Frame(windowManager, "frame_settings_keyboard", 10, 4, 80, 92, true);
  this->AddView(frame);
  frame->Show();

  Gui2Caption* title = new Gui2Caption(windowManager, "caption_settings_controller_keyboard", 2, 2,
                                       76, 3.2f, TR("settings_keyboard_title"));
  title->SetColor(cyan);
  frame->AddView(title);
  title->Show();

  Gui2Caption* hintCap = new Gui2Caption(windowManager, "caption_keyboard_hint", 2, 5.6f, 76, 2.2f,
                                         TR("keyboard_hint_bar"));
  hintCap->SetColor(windowManager->GetStyle()->GetColor(e_DecorationType_Bright1));
  frame->AddView(hintCap);
  hintCap->Show();

  // Show the bindings the keyboard device resolved (saved physical keys on the
  // current layout), not raw config values.
  HIDKeyboard* keyboardDevice = nullptr;
  if (IHIDevice* device = GetControllerIfAvailable(0)) {
    if (device->GetDeviceType() == e_HIDeviceType_Keyboard)
      keyboardDevice = static_cast<HIDKeyboard*>(device);
  }
  for (int i = 0; i < 18; i++) {
    keyButtons[i] = 0;
    keyIDs[i] = keyboardDevice ? keyboardDevice->GetFunctionMapping((e_ButtonFunction)i)
                               : HIDKeyboard::DefaultKey(i);
  }

  Gui2Button* buttonPresetPes = new Gui2Button(windowManager, "button_keyboard_preset_pes", 0, 0,
                                               24, 3, TR("keyboard_preset_pes2013"));
  buttonPresetPes->sig_OnClick.connect([this](...) { ApplyPreset(false); });

  Gui2Button* buttonPresetWasd = new Gui2Button(windowManager, "button_keyboard_preset_wasd", 0, 0,
                                                24, 3, TR("keyboard_preset_wasd"));
  buttonPresetWasd->sig_OnClick.connect([this](...) { ApplyPreset(true); });

  Gui2Button* buttonDefaults =
      new Gui2Button(windowManager, "button_keyboard_defaults", 0, 0, 22, 3,
                     Localization::GetInstance().Translate("settings_reset_defaults"));
  buttonDefaults->sig_OnClick.connect([this](...) { SetDefaults(); });

  Gui2Grid* presetGrid = new Gui2Grid(windowManager, "grid_keyboard_presets", 0, 0, 74, 4);
  presetGrid->SetWrapping(false, true);
  presetGrid->AddView(buttonPresetPes, 0, 0);
  presetGrid->AddView(buttonPresetWasd, 0, 1);
  presetGrid->AddView(buttonDefaults, 0, 2);
  presetGrid->UpdateLayout(0.3f, 0.3f, 0.4f, 0.4f);

  Gui2Caption* captionNorth =
      new Gui2Caption(windowManager, "caption_keyboard_north", 0, 0, 44, 3, TR("control_move_up"));
  keyButtons[0] =
      new Gui2Button(windowManager, "button_keyboard_up", 0, 0, 16, 3, KeyDisplayName(keyIDs[0]));
  keyButtons[0]->sig_OnClick.connect(
      std::bind(&KeyboardPage::SetKey, this, 0, TR("control_move_up")));

  Gui2Caption* captionEast = new Gui2Caption(windowManager, "caption_keyboard_east", 0, 0, 44, 3,
                                             TR("control_move_right"));
  keyButtons[1] =
      new Gui2Button(windowManager, "button_keyboard_east", 0, 0, 16, 3, KeyDisplayName(keyIDs[1]));
  keyButtons[1]->sig_OnClick.connect(
      std::bind(&KeyboardPage::SetKey, this, 1, TR("control_move_right")));

  Gui2Caption* captionSouth = new Gui2Caption(windowManager, "caption_keyboard_south", 0, 0, 44, 3,
                                              TR("control_move_down"));
  keyButtons[2] = new Gui2Button(windowManager, "button_keyboard_south", 0, 0, 16, 3,
                                 KeyDisplayName(keyIDs[2]));
  keyButtons[2]->sig_OnClick.connect(
      std::bind(&KeyboardPage::SetKey, this, 2, TR("control_move_down")));

  Gui2Caption* captionWest =
      new Gui2Caption(windowManager, "caption_keyboard_west", 0, 0, 44, 3, TR("control_move_left"));
  keyButtons[3] =
      new Gui2Button(windowManager, "button_keyboard_west", 0, 0, 16, 3, KeyDisplayName(keyIDs[3]));
  keyButtons[3]->sig_OnClick.connect(
      std::bind(&KeyboardPage::SetKey, this, 3, TR("control_move_left")));

  Gui2Caption* captionThrough = new Gui2Caption(windowManager, "caption_keyboard_through", 0, 0, 44,
                                                3, TR("control_through_pass_on_ball"));
  keyButtons[4] = new Gui2Button(windowManager, "button_keyboard_through", 0, 0, 16, 3,
                                 KeyDisplayName(keyIDs[4]));
  keyButtons[4]->sig_OnClick.connect(
      std::bind(&KeyboardPage::SetKey, this, 4, TR("control_through_pass")));

  Gui2Caption* captionHigh = new Gui2Caption(windowManager, "caption_keyboard_high", 0, 0, 44, 3,
                                             TR("control_high_pass_on_ball"));
  keyButtons[5] =
      new Gui2Button(windowManager, "button_keyboard_high", 0, 0, 16, 3, KeyDisplayName(keyIDs[5]));
  keyButtons[5]->sig_OnClick.connect(
      std::bind(&KeyboardPage::SetKey, this, 5, TR("control_high_pass")));

  Gui2Caption* captionPass = new Gui2Caption(windowManager, "caption_keyboard_pass", 0, 0, 44, 3,
                                             TR("control_short_pass_on_ball"));
  keyButtons[6] =
      new Gui2Button(windowManager, "button_keyboard_pass", 0, 0, 16, 3, KeyDisplayName(keyIDs[6]));
  keyButtons[6]->sig_OnClick.connect(
      std::bind(&KeyboardPage::SetKey, this, 6, TR("control_short_pass")));

  Gui2Caption* captionShoot = new Gui2Caption(windowManager, "caption_keyboard_shoot", 0, 0, 44, 3,
                                              TR("control_shot_on_ball"));
  keyButtons[7] = new Gui2Button(windowManager, "button_keyboard_shoot", 0, 0, 16, 3,
                                 KeyDisplayName(keyIDs[7]));
  keyButtons[7]->sig_OnClick.connect(std::bind(&KeyboardPage::SetKey, this, 7, TR("control_shot")));

  Gui2Caption* captionKeeper = new Gui2Caption(windowManager, "caption_keyboard_keeper", 0, 0, 44,
                                               3, TR("control_keeper_rush_off_ball"));
  keyButtons[8] = new Gui2Button(windowManager, "button_keyboard_keeper", 0, 0, 16, 3,
                                 KeyDisplayName(keyIDs[8]));
  keyButtons[8]->sig_OnClick.connect(
      std::bind(&KeyboardPage::SetKey, this, 8, TR("control_keeper_rush")));

  Gui2Caption* captionSliding = new Gui2Caption(windowManager, "caption_keyboard_sliding", 0, 0, 44,
                                                3, TR("control_sliding_off_ball"));
  keyButtons[9] = new Gui2Button(windowManager, "button_keyboard_sliding", 0, 0, 16, 3,
                                 KeyDisplayName(keyIDs[9]));
  keyButtons[9]->sig_OnClick.connect(
      std::bind(&KeyboardPage::SetKey, this, 9, TR("control_sliding")));

  Gui2Caption* captionPressure = new Gui2Caption(windowManager, "caption_keyboard_pressure", 0, 0,
                                                 44, 3, TR("control_pressure_off_ball"));
  keyButtons[10] = new Gui2Button(windowManager, "button_keyboard_pressure", 0, 0, 16, 3,
                                  KeyDisplayName(keyIDs[10]));
  keyButtons[10]->sig_OnClick.connect(
      std::bind(&KeyboardPage::SetKey, this, 10, TR("control_pressure")));

  Gui2Caption* captionTeamPressure =
      new Gui2Caption(windowManager, "caption_keyboard_teampressure", 0, 0, 44, 3,
                      TR("control_team_pressure_off_ball"));
  keyButtons[11] = new Gui2Button(windowManager, "button_keyboard_teampressure", 0, 0, 16, 3,
                                  KeyDisplayName(keyIDs[11]));
  keyButtons[11]->sig_OnClick.connect(
      std::bind(&KeyboardPage::SetKey, this, 11, TR("control_team_pressure")));

  Gui2Caption* captionSwitch =
      new Gui2Caption(windowManager, "caption_keyboard_switch", 0, 0, 44, 3, TR("control_switch"));
  keyButtons[12] = new Gui2Button(windowManager, "button_keyboard_switch", 0, 0, 16, 3,
                                  KeyDisplayName(keyIDs[12]));
  keyButtons[12]->sig_OnClick.connect(
      std::bind(&KeyboardPage::SetKey, this, 12, TR("control_switch")));

  Gui2Caption* captionSpecial = new Gui2Caption(windowManager, "caption_keyboard_special", 0, 0, 44,
                                                3, TR("control_special"));
  keyButtons[13] = new Gui2Button(windowManager, "button_keyboard_special", 0, 0, 16, 3,
                                  KeyDisplayName(keyIDs[13]));
  keyButtons[13]->sig_OnClick.connect(
      std::bind(&KeyboardPage::SetKey, this, 13, TR("control_special")));

  Gui2Caption* captionSprint =
      new Gui2Caption(windowManager, "caption_keyboard_sprint", 0, 0, 44, 3, TR("control_sprint"));
  keyButtons[14] = new Gui2Button(windowManager, "button_keyboard_sprint", 0, 0, 16, 3,
                                  KeyDisplayName(keyIDs[14]));
  keyButtons[14]->sig_OnClick.connect(
      std::bind(&KeyboardPage::SetKey, this, 14, TR("control_sprint")));

  Gui2Caption* captionSlow = new Gui2Caption(windowManager, "caption_keyboard_dribble", 0, 0, 44, 3,
                                             TR("control_dribble"));
  keyButtons[15] = new Gui2Button(windowManager, "button_keyboard_dribble", 0, 0, 16, 3,
                                  KeyDisplayName(keyIDs[15]));
  keyButtons[15]->sig_OnClick.connect(
      std::bind(&KeyboardPage::SetKey, this, 15, TR("control_dribble")));

  Gui2Caption* captionSelect =
      new Gui2Caption(windowManager, "caption_keyboard_select", 0, 0, 44, 3, TR("control_select"));
  keyButtons[16] = new Gui2Button(windowManager, "button_keyboard_select", 0, 0, 16, 3,
                                  KeyDisplayName(keyIDs[16]));
  keyButtons[16]->sig_OnClick.connect(
      std::bind(&KeyboardPage::SetKey, this, 16, TR("control_select")));

  Gui2Caption* captionStart =
      new Gui2Caption(windowManager, "caption_keyboard_start", 0, 0, 44, 3, TR("control_start"));
  keyButtons[17] = new Gui2Button(windowManager, "button_keyboard_start", 0, 0, 16, 3,
                                  KeyDisplayName(keyIDs[17]));
  keyButtons[17]->sig_OnClick.connect(
      std::bind(&KeyboardPage::SetKey, this, 17, TR("control_start")));

  Gui2Grid* grid = new Gui2Grid(windowManager, "grid_keyboard_settings_keys", 0, 0, 74, 54);
  grid->SetWrapping(false);

  grid->AddView(captionNorth, 0, 0);
  grid->AddView(keyButtons[0], 0, 1);
  grid->AddView(captionEast, 1, 0);
  grid->AddView(keyButtons[1], 1, 1);
  grid->AddView(captionSouth, 2, 0);
  grid->AddView(keyButtons[2], 2, 1);
  grid->AddView(captionWest, 3, 0);
  grid->AddView(keyButtons[3], 3, 1);

  grid->AddView(captionThrough, 4, 0);
  grid->AddView(keyButtons[4], 4, 1);
  grid->AddView(captionHigh, 5, 0);
  grid->AddView(keyButtons[5], 5, 1);
  grid->AddView(captionPass, 6, 0);
  grid->AddView(keyButtons[6], 6, 1);
  grid->AddView(captionShoot, 7, 0);
  grid->AddView(keyButtons[7], 7, 1);

  grid->AddView(captionKeeper, 8, 0);
  grid->AddView(keyButtons[8], 8, 1);
  grid->AddView(captionSliding, 9, 0);
  grid->AddView(keyButtons[9], 9, 1);
  grid->AddView(captionPressure, 10, 0);
  grid->AddView(keyButtons[10], 10, 1);
  grid->AddView(captionTeamPressure, 11, 0);
  grid->AddView(keyButtons[11], 11, 1);

  grid->AddView(captionSwitch, 12, 0);
  grid->AddView(keyButtons[12], 12, 1);
  grid->AddView(captionSpecial, 13, 0);
  grid->AddView(keyButtons[13], 13, 1);
  grid->AddView(captionSprint, 14, 0);
  grid->AddView(keyButtons[14], 14, 1);
  grid->AddView(captionSlow, 15, 0);
  grid->AddView(keyButtons[15], 15, 1);

  grid->AddView(captionSelect, 16, 0);
  grid->AddView(keyButtons[16], 16, 1);
  grid->AddView(captionStart, 17, 0);
  grid->AddView(keyButtons[17], 17, 1);

  Gui2Grid* wrapperGrid =
      new Gui2Grid(windowManager, "grid_keyboard_settings_wrapper", 2, 9, 76, 80);
  wrapperGrid->SetWrapping(false);

  wrapperGrid->AddView(presetGrid, 0, 0);
  wrapperGrid->AddView(grid, 1, 0);

  Gui2Button* backButton = new Gui2Button(windowManager, "button_settings_keyboard_back", 0, 0, 30,
                                          3, Localization::GetInstance().Translate("action_back"));
  backButton->sig_OnClick.connect([this](...) { GoBack(); });
  wrapperGrid->AddView(backButton, 2, 0);

  grid->SetMaxVisibleRows(11);
  grid->UpdateLayout(0.5);
  wrapperGrid->UpdateLayout(0.4f);

  frame->AddView(wrapperGrid);
  FitSettingsFrameToGrid(frame, wrapperGrid);
  wrapperGrid->Show();

  frame->Show();

  keyButtons[0]->SetFocus();

  this->Show();

  sig_OnClose.connect([this](...) { OnClose(); });
}

KeyboardPage::~KeyboardPage() {}

void KeyboardPage::Process() {
  Gui2Page::Process();
  pes13::PollGui2Buttons(this, windowManager, buttonMouse);
}

void KeyboardPage::OnClose() {
  IHIDevice* controller = GetControllerIfAvailable(0);
  if (!controller || controller->GetDeviceType() != e_HIDeviceType_Keyboard) {
    return;
  }
  for (int i = 0; i < e_ButtonFunction_Size; i++) {
    static_cast<HIDKeyboard*>(controller)->SetFunctionMapping(i, keyIDs[i]);
  }

  controller->SaveConfig();
}

void KeyboardPage::ApplyPreset(bool wasdLayout) {
  if (!wasdLayout) {
    SetDefaults();
    return;
  }

  const SDL_Keycode wasdMap[18] = {
      SDLK_W,       // Up
      SDLK_D,       // Right
      SDLK_S,       // Down
      SDLK_A,       // Left
      SDLK_I,       // LongPass / Through
      SDLK_L,       // HighPass / Cross
      SDLK_K,       // ShortPass
      SDLK_J,       // Shot
      SDLK_I,       // KeeperRush
      SDLK_L,       // Sliding
      SDLK_K,       // Pressure
      SDLK_J,       // TeamPressure
      SDLK_U,       // Switch
      SDLK_H,       // Special
      SDLK_RSHIFT,  // Sprint
      SDLK_O,       // Dribble
      SDLK_SPACE,   // Select
      SDLK_RETURN   // Start
  };
  for (int i = 0; i < 18; i++) {
    keyIDs[i] = wasdMap[i];
    keyButtons[i]->GetCaptionWidget()->SetCaption(KeyDisplayName(keyIDs[i]));
  }
}

void KeyboardPage::SetDefaults() {
  for (int i = 0; i < 18; i++) {
    keyIDs[i] = HIDKeyboard::DefaultKey(i);
    keyButtons[i]->GetCaptionWidget()->SetCaption(KeyDisplayName(keyIDs[i]));
  }
}

void KeyboardPage::SetKey(int buttonID, const std::string& name) {
  bg = new Gui2Frame(windowManager, "image_capturekey_bg", 0, 47, 100, 5, true);

  pressKeyCaption = new Gui2Caption(windowManager, "caption_settings_keyboard_presskey", 0, 48, 100,
                                    3, TRF("settings_press_key_for", {name}));
  pressKeyCaption->SetPosition(50 - pressKeyCaption->GetTextWidthPercent() * 0.5, 48);

  bg->SetPosition(50 - pressKeyCaption->GetTextWidthPercent() * 0.5 - 1, 47);
  bg->SetSize(pressKeyCaption->GetTextWidthPercent() + 2, 5);

  captureKey = new Gui2CaptureKey(windowManager, "capturekey_settings_keyboard");
  captureKey->sig_OnKey.connect(std::bind(&KeyboardPage::SetKeyDone, this, buttonID));

  this->AddView(bg);
  this->AddView(pressKeyCaption);
  this->AddView(captureKey);
  bg->Show();
  pressKeyCaption->Show();
  captureKey->Show();
  captureKey->SetFocus();
}

void KeyboardPage::SetKeyDone(int buttonID) {
  SDL_Keycode value = (SDL_Keycode)captureKey->GetKeyID();
  // Keys with fixed meanings (pause, stats overlay, quit) cannot also be
  // match actions; keep the previous binding if one is chosen.
  const bool reserved = value == SDLK_ESCAPE || value == SDLK_TAB || value == SDLK_F12;
  if (!reserved) {
    keyButtons[buttonID]->GetCaptionWidget()->SetCaption(KeyDisplayName(value));
    keyIDs[buttonID] = value;
  }
  keyButtons[buttonID]->SetFocus();

  bg->Exit();
  delete bg;
  pressKeyCaption->Exit();
  delete pressKeyCaption;
  captureKey->Exit();
  delete captureKey;
}

// CONTROLLERS: GAMEPADS MENU

GamepadsPage::GamepadsPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData)
    : Gui2Page(windowManager, pageData) {
  GetMenuTask()->SetActiveJoystickID(0);

  Gui2Frame* frame = new Gui2Frame(windowManager, "frame_settings_gamepads", 15, 15, 70, 70, true);
  this->AddView(frame);
  frame->Show();

  Gui2Caption* title = new Gui2Caption(windowManager, "caption_settings_controller_gamepads", 2, 2,
                                       66, 3.2f, TR("controller_gamepads"));
  title->SetColor(windowManager->GetStyle()->GetColor(e_DecorationType_Bright2));
  frame->AddView(title);
  title->Show();

  const std::vector<IHIDevice*>& controllers = GetControllers();

  Gui2Grid* grid = new Gui2Grid(windowManager, "grid_settings_controller_gamepads", 2, 8, 66, 58);

  int x = 0;
  for (unsigned int i = 0; i < controllers.size(); i++) {
    if (controllers.at(i)->GetDeviceType() == e_HIDeviceType_Gamepad) {
      Gui2Button* buttonGamepad =
          new Gui2Button(windowManager, "button_gamepadsmenu_gamepad" + int_to_str(i), 0, 0, 60, 3,
                         controllers.at(i)->GetDisplayName());
      buttonGamepad->sig_OnClick.connect(std::bind(&GamepadsPage::GoGamepadSetup, this, i));
      grid->AddView(buttonGamepad, x, 0);
      if (x == 0)
        buttonGamepad->SetFocus();
      x++;
    }
  }

  grid->UpdateLayout(0.5);
  frame->AddView(grid);
  grid->Show();

  if (x == 0) {
    AddSettingsNotice(this, windowManager, "caption_settings_controller_gamepads_empty", 62,
                      TR("settings_no_gamepads"));
    Gui2Button* backButton = AddSettingsBackButton(this, windowManager, "button_gamepadsmenu_back");
    backButton->SetFocus();
  } else {
    Gui2Button* backButton = new Gui2Button(windowManager, "button_gamepadsmenu_back", 0, 0, 30, 3,
                                            Localization::GetInstance().Translate("action_back"));
    backButton->sig_OnClick.connect([this](...) { GoBack(); });
    grid->AddView(backButton, x, 0);
    grid->UpdateLayout(0.5);
    backButton->Show();  // the grid was already shown, so it does not show late children
    FitSettingsFrameToGrid(frame, grid);
  }

  this->Show();
}

GamepadsPage::~GamepadsPage() {}

void GamepadsPage::Process() {
  Gui2Page::Process();
  pes13::PollGui2Buttons(this, windowManager, buttonMouse);
}

void GamepadsPage::GoGamepadSetup(int controllerID) {
  HIDGamepad* controller = GetGamepadIfAvailable(controllerID);
  if (!controller) {
    return;
  }
  GetMenuTask()->SetActiveJoystickID(controller->GetGamepadID());

  Properties properties;
  properties.Set("controllerID", controllerID);
  CreatePage(e_PageID_GamepadSetup, properties);
}

// (SPECIFIC) GAMEPAD SETUP

namespace {

std::string GamepadLayoutCaption(controlpresets::GamepadPreset preset) {
  return TRF("gamepad_layout",
             {TR(preset == controlpresets::GamepadPreset::Fifa ? "gamepad_layout_fifa"
                                                               : "gamepad_layout_pes")});
}

std::string GamepadInvertCaption(bool invert) {
  return TRF("gamepad_invert_vertical", {TR(invert ? "gamepad_option_on" : "gamepad_option_off")});
}

std::string GamepadDeadzoneCaption(float deadzone) {
  return TRF("gamepad_stick_deadzone",
             {std::to_string(static_cast<int>(std::lround(deadzone * 100.0f))) + "%"});
}

std::string GamepadRumbleCaption(float strength) {
  const char* key = strength <= 0.0f  ? "gamepad_rumble_off"
                    : strength < 1.0f ? "gamepad_rumble_half"
                                      : "gamepad_rumble_full";
  return TRF("gamepad_rumble", {TR(key)});
}

std::string ControllerButtonShortLabel(e_ControllerButton btn) {
  switch (btn) {
    case e_ControllerButton_A:
      return "A";
    case e_ControllerButton_B:
      return "B";
    case e_ControllerButton_X:
      return "X";
    case e_ControllerButton_Y:
      return "Y";
    case e_ControllerButton_L1:
      return "L1";
    case e_ControllerButton_L2:
      return "L2";
    case e_ControllerButton_R1:
      return "R1";
    case e_ControllerButton_R2:
      return "R2";
    case e_ControllerButton_Select:
      return "SEL";
    case e_ControllerButton_Start:
      return "START";
    default:
      return "-";
  }
}

}  // namespace

GamepadSetupPage::GamepadSetupPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData)
    : Gui2Page(windowManager, pageData) {
  int controllerID = pageData.properties->GetInt("controllerID");

  HIDGamepad* controller = GetGamepadIfAvailable(controllerID);
  if (!controller) {
    Gui2Caption* title = new Gui2Caption(windowManager, "caption_settings_controller_gamepadsetup",
                                         20, 20, 60, 3, TR("settings_gamepad_unavailable"));
    this->AddView(title);
    title->Show();

    AddSettingsNotice(this, windowManager, "caption_settings_controller_gamepadsetup_invalid", 45,
                      TR("settings_gamepad_disconnected"));
    Gui2Button* backButton =
        AddSettingsBackButton(this, windowManager, "button_gamepadsetupmenu_back");
    backButton->SetFocus();
    this->Show();
    return;
  }

  const Vector3 cyan = windowManager->GetStyle()->GetColor(e_DecorationType_Bright2);
  const Vector3 gold = windowManager->GetStyle()->GetColor(e_DecorationType_Toggled);

  Gui2Frame* frame =
      new Gui2Frame(windowManager, "frame_settings_gamepadsetup", 6, 6, 88, 86, true);
  this->AddView(frame);
  frame->Show();

  Gui2Caption* title =
      new Gui2Caption(windowManager, "caption_settings_controller_gamepadsetup", 3, 2, 82, 3.2f,
                      TRF("gamepad_setup_title", {controller->GetDisplayName()}));
  title->SetColor(cyan);
  frame->AddView(title);
  title->Show();

  std::string profileText = TRF("gamepad_hardware_profile", {controller->GetControllerTypeName()});
  Gui2Caption* profileCap =
      new Gui2Caption(windowManager, "caption_gamepad_profile", 3, 5.8f, 82, 2.4f, profileText);
  profileCap->SetColor(gold);
  frame->AddView(profileCap);
  profileCap->Show();

  // Right-side PES 2013 controller preview frame
  Gui2Frame* previewFrame =
      new Gui2Frame(windowManager, "frame_gamepad_preview", 45, 10, 40, 66, true);
  frame->AddView(previewFrame);
  previewFrame->Show();

  Gui2Caption* previewTitle = new Gui2Caption(windowManager, "caption_gamepad_preview_title", 2, 2,
                                              36, 2.8f, TR("gamepad_preview_title"));
  previewTitle->SetColor(cyan);
  previewFrame->AddView(previewTitle);
  previewTitle->Show();

  const float diagHeight = 16.0f;
  const float diagWidth =
      windowManager->GetWidthPercentForHeight(diagHeight, kControllerDiagramAspectRatio);
  Gui2Image* previewLeft = new Gui2Image(windowManager, "image_gamepad_setup_left",
                                         20.0f - diagWidth - 1.0f, 6.0f, diagWidth, diagHeight);
  previewLeft->LoadImage("media/menu/controller/controller_left.png");
  previewFrame->AddView(previewLeft);
  previewLeft->Show();

  Gui2Image* previewRight = new Gui2Image(windowManager, "image_gamepad_setup_right", 21.0f, 6.0f,
                                          diagWidth, diagHeight);
  previewRight->LoadImage("media/menu/controller/controller_right.png");
  previewFrame->AddView(previewRight);
  previewRight->Show();

  Gui2Text* presetDesc = new Gui2Text(windowManager, "text_gamepad_preset_desc", 2, 25.0f, 36,
                                      10.0f, 2.2f, 38, "");
  presetDesc->SetColor(gold);
  previewFrame->AddView(presetDesc);
  presetDesc->Show();

  Gui2Text* attackPreview =
      new Gui2Text(windowManager, "text_gamepad_preview_attack", 2, 37.0f, 36, 10.0f, 2.1f, 38, "");
  previewFrame->AddView(attackPreview);
  attackPreview->Show();

  Gui2Text* defensePreview = new Gui2Text(windowManager, "text_gamepad_preview_defense", 2, 49.0f,
                                          36, 10.0f, 2.1f, 38, "");
  defensePreview->SetColor(cyan);
  previewFrame->AddView(defensePreview);
  defensePreview->Show();

  auto updatePreview = [controllerID, presetDesc, attackPreview, defensePreview]() {
    HIDGamepad* pad = GetGamepadIfAvailable(controllerID);
    if (!pad)
      return;
    presetDesc->ClearText();
    presetDesc->AddText(
        TR(pad->GetPreset() == controlpresets::GamepadPreset::Fifa ? "gamepad_layout_fifa_desc"
                                                                   : "gamepad_layout_pes_desc"));

    attackPreview->ClearText();
    attackPreview->AddText(TRF(
        "gamepad_preview_attack",
        {ControllerButtonShortLabel(pad->GetFunctionMapping(e_ButtonFunction_Shot)),
         ControllerButtonShortLabel(pad->GetFunctionMapping(e_ButtonFunction_ShortPass)),
         ControllerButtonShortLabel(pad->GetFunctionMapping(e_ButtonFunction_HighPass)),
         ControllerButtonShortLabel(pad->GetFunctionMapping(e_ButtonFunction_LongPass))}));

    defensePreview->ClearText();
    defensePreview->AddText(TRF(
        "gamepad_preview_defense",
        {ControllerButtonShortLabel(pad->GetFunctionMapping(e_ButtonFunction_Sprint)),
         ControllerButtonShortLabel(pad->GetFunctionMapping(e_ButtonFunction_Dribble)),
         ControllerButtonShortLabel(pad->GetFunctionMapping(e_ButtonFunction_Switch))}));
  };
  updatePreview();

  Gui2Button* buttonMapping = new Gui2Button(windowManager, "button_gamepadsetupmenu_mapping", 0, 0,
                                             38, 3.2f, TR("gamepad_button_mapping"));
  buttonMapping->sig_OnClick.connect(
      std::bind(&GamepadSetupPage::GoGamepadMappingPage, this, controllerID));
  Gui2Button* buttonFunction = new Gui2Button(windowManager, "button_gamepadsetupmenu_function", 0,
                                              0, 38, 3.2f, TR("gamepad_function_setup"));
  buttonFunction->sig_OnClick.connect(
      std::bind(&GamepadSetupPage::GoGamepadFunctionPage, this, controllerID));

  Gui2Button* buttonReset =
      new Gui2Button(windowManager, "button_gamepadsetupmenu_reset", 0, 0, 38, 3.2f,
                     Localization::GetInstance().Translate("settings_reset_defaults"));
  buttonReset->sig_OnClick.connect(
      std::bind(&GamepadSetupPage::ResetToAutoDetectProfile, this, controllerID));

  // Layout preset and per-pad options. Each click cycles the value, saves it,
  // and updates the button's own caption plus the live diagram summary.
  Gui2Button* buttonLayout = new Gui2Button(windowManager, "button_gamepadsetupmenu_layout", 0, 0,
                                            38, 3.2f, GamepadLayoutCaption(controller->GetPreset()));
  buttonLayout->sig_OnClick.connect([controllerID, buttonLayout, updatePreview](...) {
    if (HIDGamepad* pad = GetGamepadIfAvailable(controllerID)) {
      const auto next = pad->GetPreset() == controlpresets::GamepadPreset::Pes
                            ? controlpresets::GamepadPreset::Fifa
                            : controlpresets::GamepadPreset::Pes;
      pad->ApplyPreset(next);
      buttonLayout->GetCaptionWidget()->SetCaption(GamepadLayoutCaption(next));
      updatePreview();
    }
  });
  Gui2Button* buttonInvert =
      new Gui2Button(windowManager, "button_gamepadsetupmenu_invert", 0, 0, 38, 3.2f,
                     GamepadInvertCaption(controller->GetInvertVertical()));
  buttonInvert->sig_OnClick.connect([controllerID, buttonInvert](...) {
    if (HIDGamepad* pad = GetGamepadIfAvailable(controllerID)) {
      pad->SetInvertVertical(!pad->GetInvertVertical());
      buttonInvert->GetCaptionWidget()->SetCaption(GamepadInvertCaption(pad->GetInvertVertical()));
    }
  });
  Gui2Button* buttonDeadzone =
      new Gui2Button(windowManager, "button_gamepadsetupmenu_deadzone", 0, 0, 38, 3.2f,
                     GamepadDeadzoneCaption(controller->GetStickDeadzone()));
  buttonDeadzone->sig_OnClick.connect([controllerID, buttonDeadzone](...) {
    if (HIDGamepad* pad = GetGamepadIfAvailable(controllerID)) {
      pad->SetStickDeadzone(controlpresets::NextStickDeadzone(pad->GetStickDeadzone()));
      buttonDeadzone->GetCaptionWidget()->SetCaption(
          GamepadDeadzoneCaption(pad->GetStickDeadzone()));
    }
  });
  Gui2Button* buttonRumble =
      new Gui2Button(windowManager, "button_gamepadsetupmenu_rumble", 0, 0, 38, 3.2f,
                     GamepadRumbleCaption(controller->GetRumbleStrength()));
  buttonRumble->sig_OnClick.connect([controllerID, buttonRumble](...) {
    if (HIDGamepad* pad = GetGamepadIfAvailable(controllerID)) {
      pad->SetRumbleStrength(controlpresets::NextRumbleStrength(pad->GetRumbleStrength()));
      buttonRumble->GetCaptionWidget()->SetCaption(GamepadRumbleCaption(pad->GetRumbleStrength()));
      if (pad->GetRumbleStrength() > 0.0f)
        pad->SetRumble(0.6f, 0.6f, 250);  // let the player feel the new strength
    }
  });

  Gui2Grid* grid =
      new Gui2Grid(windowManager, "grid_settings_controller_gamepadsetup", 3, 10, 40, 62);

  grid->AddView(buttonLayout, 0, 0);
  grid->AddView(buttonInvert, 1, 0);
  grid->AddView(buttonDeadzone, 2, 0);
  grid->AddView(buttonRumble, 3, 0);
  grid->AddView(buttonMapping, 4, 0);
  grid->AddView(buttonFunction, 5, 0);
  grid->AddView(buttonReset, 6, 0);

  grid->UpdateLayout(0.5);
  frame->AddView(grid);
  grid->Show();

  AddSettingsBackButton(this, windowManager, "button_gamepadsetup_back", 83.0f);
  buttonLayout->SetFocus();

  this->Show();
}

GamepadSetupPage::~GamepadSetupPage() {}

void GamepadSetupPage::Process() {
  Gui2Page::Process();
  pes13::PollGui2Buttons(this, windowManager, buttonMouse);
}

void GamepadSetupPage::GoGamepadCalibrationPage(int controllerID) {
  Properties properties;
  properties.Set("controllerID", controllerID);
  CreatePage(e_PageID_GamepadCalibration, properties);
}

void GamepadSetupPage::GoGamepadMappingPage(int controllerID) {
  Properties properties;
  properties.Set("controllerID", controllerID);
  CreatePage(e_PageID_GamepadMapping, properties);
}

void GamepadSetupPage::GoGamepadFunctionPage(int controllerID) {
  Properties properties;
  properties.Set("controllerID", controllerID);
  CreatePage(e_PageID_GamepadFunction, properties);
}

void GamepadSetupPage::ResetToAutoDetectProfile(int controllerID) {
  HIDGamepad* controller = GetGamepadIfAvailable(controllerID);
  if (controller) {
    controller->ResetToDefaults();
    if (controllerID == 1)
      GetMenuTask()->SetEventJoyButtons(controller->GetControllerMapping(e_ControllerButton_A),
                                        controller->GetControllerMapping(e_ControllerButton_B));
  }
  Properties properties;
  properties.Set("controllerID", controllerID);
  windowManager->GetPagePath()->Pop();
  CreatePage(e_PageID_GamepadSetup, properties);
}

// GAMEPAD CALIBRATION

GamepadCalibrationPage::GamepadCalibrationPage(Gui2WindowManager* windowManager,
                                               const Gui2PageData& pageData)
    : Gui2Page(windowManager, pageData) {
  controllerID = pageData.properties->GetInt("controllerID");

  if (!GetGamepadIfAvailable(controllerID)) {
    Gui2Caption* title = new Gui2Caption(windowManager, "caption_settings_calibration_missing", 20,
                                         20, 60, 3, TR("gamepad_calibration_title"));
    this->AddView(title);
    title->Show();
    AddSettingsNotice(this, windowManager, "caption_settings_calibration_invalid", 45,
                      TR("settings_gamepad_disconnected"));
    Gui2Button* backButton =
        AddSettingsBackButton(this, windowManager, "button_settings_calibration_back");
    backButton->SetFocus();
    this->Show();
    return;
  }

  // inverted default values
  for (int i = 0; i < _JOYSTICK_MAXAXES; i++) {
    min[i] = 32768;
    max[i] = -32767;
  }

  bg = new Gui2Frame(windowManager, "image_settings_calibration_bg", 15, 35, 70, 22, true);
  Gui2Caption* title = new Gui2Caption(windowManager, "caption_settings_calibration_title", 0, 0,
                                       100, 3.5, TR("gamepad_calibration_title"));
  title->SetPosition(50 - title->GetTextWidthPercent() * 0.5, 37);

  captionExplanation[0] = new Gui2Caption(windowManager, "caption_settings_calibration_info1", 0, 0,
                                          100, 3, TR("gamepad_calibration_step1"));
  captionExplanation[1] = new Gui2Caption(windowManager, "caption_settings_calibration_info2", 0, 0,
                                          100, 3, TR("gamepad_calibration_step2"));
  captionExplanation[2] = new Gui2Caption(windowManager, "caption_settings_calibration_info3", 0, 0,
                                          100, 3, TR("gamepad_calibration_step3"));
  for (int i = 0; i < 3; i++) {
    captionExplanation[i]->SetPosition(50 - captionExplanation[i]->GetTextWidthPercent() * 0.5,
                                       43 + i * 4);
  }

  this->AddView(bg);
  this->AddView(title);
  this->AddView(captionExplanation[0]);
  this->AddView(captionExplanation[1]);
  this->AddView(captionExplanation[2]);
  bg->Show();
  title->Show();
  captionExplanation[0]->Show();
  captionExplanation[1]->Show();
  captionExplanation[2]->Show();

  this->SetFocus();
  this->Show();
}

GamepadCalibrationPage::~GamepadCalibrationPage() {}

void GamepadCalibrationPage::Process() {
  Gui2Page::Process();
  if (pes13::PollGui2Buttons(this, windowManager, buttonMouse)) {
    return;
  }

  HIDGamepad* controller = GetGamepadIfAvailable(controllerID);
  if (!controller) {
    return;
  }

  for (int i = 0; i < _JOYSTICK_MAXAXES; i++) {
    float value = UserEventManager::GetInstance().GetJoystickAxisRaw(controller->GetGamepadID(), i);
    if (value < min[i])
      min[i] = value;
    if (value > max[i])
      max[i] = value;
  }
}

void GamepadCalibrationPage::ProcessWindowingEvent(WindowingEvent* event) {
  if (event->IsActivate()) {
    SaveCalibration();
    GoBack();
    return;
  }
  if (event->IsEscape()) {
    GoBack();
    return;
  }
  Gui2Page::ProcessWindowingEvent(event);
}

void GamepadCalibrationPage::ProcessKeyboardEvent(KeyboardEvent* event) {
  if (event->GetKeyOnce(SDLK_RETURN) || event->GetKeyOnce(SDLK_KP_ENTER) ||
      event->GetKeyOnce(SDLK_SPACE)) {
    SaveCalibration();
    GoBack();
    return;
  }
  if (event->GetKeyOnce(SDLK_ESCAPE) || event->GetKeyOnce(SDLK_BACKSPACE)) {
    GoBack();
    return;
  }
}

void GamepadCalibrationPage::ProcessJoystickEvent(JoystickEvent* event) {
  HIDGamepad* controller = GetGamepadIfAvailable(controllerID);
  if (!controller) {
    return;
  }
  int joyID = controller->GetGamepadID();
  // Check Activate button (A / Start) or Escape button (B / Back)
  if (event->GetButton(joyID, 0) || event->GetButton(joyID, 7)) {  // A or Start
    SaveCalibration();
    GoBack();
    return;
  }
  if (event->GetButton(joyID, 1) || event->GetButton(joyID, 6)) {  // B or Back
    GoBack();
    return;
  }
}

void GamepadCalibrationPage::SaveCalibration() {
  HIDGamepad* controller = GetGamepadIfAvailable(controllerID);
  if (!controller) {
    return;
  }

  for (int i = 0; i < _JOYSTICK_MAXAXES; i++) {
    // An axis that was not moved through most of its travel (forgotten
    // trigger, absent axis) would get a near-zero range and read as dead.
    // Keep its previous calibration instead.
    const float kMinCalibratedRange = 8000.0f;
    if (max[i] - min[i] < kMinCalibratedRange)
      continue;
    float rest = UserEventManager::GetInstance().GetJoystickAxisRaw(controller->GetGamepadID(), i);
    UserEventManager::GetInstance().SetJoystickAxisCalibration(controller->GetGamepadID(), i,
                                                               min[i], max[i], rest);
    GetConfiguration()->Set(
        ("input_gamepad_" + controller->GetIdentifier() + "_calibration_" + int_to_str(i) + "_min")
            .c_str(),
        min[i]);
    GetConfiguration()->Set(
        ("input_gamepad_" + controller->GetIdentifier() + "_calibration_" + int_to_str(i) + "_max")
            .c_str(),
        max[i]);
    GetConfiguration()->Set(
        ("input_gamepad_" + controller->GetIdentifier() + "_calibration_" + int_to_str(i) + "_rest")
            .c_str(),
        rest);
  }

  GetConfiguration()->SaveFile(GetConfigFilename());
}

// GAMEPAD BUTTON MAPPING

GamepadMappingPage::GamepadMappingPage(Gui2WindowManager* windowManager,
                                       const Gui2PageData& pageData)
    : Gui2Page(windowManager, pageData) {
  controllerID = pageData.properties->GetInt("controllerID");

  HIDGamepad* controller = GetGamepadIfAvailable(controllerID);
  if (!controller) {
    Gui2Caption* title =
        new Gui2Caption(windowManager, "caption_settings_controller_gamepadmapping", 10, 20, 80, 3,
                        TR("gamepad_button_mapping"));
    this->AddView(title);
    title->Show();
    AddSettingsNotice(this, windowManager, "caption_settings_controller_gamepadmapping_invalid", 45,
                      TR("settings_gamepad_disconnected"));
    Gui2Button* backButton =
        AddSettingsBackButton(this, windowManager, "button_gamepadmapping_back");
    backButton->SetFocus();
    this->Show();
    return;
  }

  Gui2Frame* frame =
      new Gui2Frame(windowManager, "frame_settings_gamepadmapping", 4, 4, 92, 92, true);
  this->AddView(frame);
  frame->Show();

  Gui2Caption* title =
      new Gui2Caption(windowManager, "caption_settings_controller_gamepadmapping", 10, 8, 80, 3.2f,
                      TRF("gamepad_mapping_title", {controller->GetDisplayName()}));
  title->SetColor(windowManager->GetStyle()->GetColor(e_DecorationType_Bright2));
  this->AddView(title);
  title->Show();

  const float controllerDiagramWidth = windowManager->GetWidthPercentForHeight(
      kControllerDiagramHeight, kControllerDiagramAspectRatio);
  Gui2Image* controller_left = new Gui2Image(windowManager, "image_controller_left", 0, 0,
                                             controllerDiagramWidth, kControllerDiagramHeight);
  controller_left->LoadImage("media/menu/controller/controller_left.png");

  Gui2Image* controller_right = new Gui2Image(windowManager, "image_controller_right", 0, 0,
                                              controllerDiagramWidth, kControllerDiagramHeight);
  controller_right->LoadImage("media/menu/controller/controller_right.png");

  std::string gpbuttonIDs_string[e_ControllerButton_Size];
  for (int i = 0; i < e_ControllerButton_Size; i++) {
    gpbuttonButtons[i] = 0;
    gpbuttonIDs[i] = controller->GetControllerMapping((e_ControllerButton)i);
    if (gpbuttonIDs[i] >= 0) {  // button
      gpbuttonIDs_string[i] = int_to_str(gpbuttonIDs[i]);
    } else {  // axis
      // decode axis info
      signed int value = -gpbuttonIDs[i] - 1;
      signed int sign = ((value % 2) * 2) - 1;
      value /= 2;
      std::string signStr;
      (sign == -1) ? signStr = "-" : signStr = "+";
      gpbuttonIDs_string[i] = "A" + int_to_str(value) + signStr;
    }
  }

  Gui2Caption* captionUp =
      new Gui2Caption(windowManager, "caption_gamepad_up", 0, 0, 10, 3, TR("control_dpad_up"));
  gpbuttonButtons[0] =
      new Gui2Button(windowManager, "button_gamepad_up", 0, 0, 8, 3, gpbuttonIDs_string[0]);
  gpbuttonButtons[0]->sig_OnClick.connect(
      std::bind(&GamepadMappingPage::SetGpbutton, this, 0, TR("control_dpad_up")));
  gpbuttonButtons[0]->sig_OnGainFocus.connect(std::bind(
      &Gui2Image::LoadImage, controller_left, "media/menu/controller/controller_left_up.png"));
  gpbuttonButtons[0]->sig_OnLoseFocus.connect(std::bind(
      &Gui2Image::LoadImage, controller_left, "media/menu/controller/controller_left.png"));

  Gui2Caption* captionRight = new Gui2Caption(windowManager, "caption_gamepad_right", 0, 0, 10, 3,
                                              TR("control_dpad_right"));
  gpbuttonButtons[1] =
      new Gui2Button(windowManager, "button_gamepad_right", 0, 0, 8, 3, gpbuttonIDs_string[1]);
  gpbuttonButtons[1]->sig_OnClick.connect(
      std::bind(&GamepadMappingPage::SetGpbutton, this, 1, TR("control_dpad_right")));
  gpbuttonButtons[1]->sig_OnGainFocus.connect(std::bind(
      &Gui2Image::LoadImage, controller_left, "media/menu/controller/controller_left_right.png"));
  gpbuttonButtons[1]->sig_OnLoseFocus.connect(std::bind(
      &Gui2Image::LoadImage, controller_left, "media/menu/controller/controller_left.png"));

  Gui2Caption* captionDown =
      new Gui2Caption(windowManager, "caption_gamepad_down", 0, 0, 10, 3, TR("control_dpad_down"));
  gpbuttonButtons[2] =
      new Gui2Button(windowManager, "button_gamepad_down", 0, 0, 8, 3, gpbuttonIDs_string[2]);
  gpbuttonButtons[2]->sig_OnClick.connect(
      std::bind(&GamepadMappingPage::SetGpbutton, this, 2, TR("control_dpad_down")));
  gpbuttonButtons[2]->sig_OnGainFocus.connect(std::bind(
      &Gui2Image::LoadImage, controller_left, "media/menu/controller/controller_left_down.png"));
  gpbuttonButtons[2]->sig_OnLoseFocus.connect(std::bind(
      &Gui2Image::LoadImage, controller_left, "media/menu/controller/controller_left.png"));

  Gui2Caption* captionLeft =
      new Gui2Caption(windowManager, "caption_gamepad_left", 0, 0, 10, 3, TR("control_dpad_left"));
  gpbuttonButtons[3] =
      new Gui2Button(windowManager, "button_gamepad_left", 0, 0, 8, 3, gpbuttonIDs_string[3]);
  gpbuttonButtons[3]->sig_OnClick.connect(
      std::bind(&GamepadMappingPage::SetGpbutton, this, 3, TR("control_dpad_left")));
  gpbuttonButtons[3]->sig_OnGainFocus.connect(std::bind(
      &Gui2Image::LoadImage, controller_left, "media/menu/controller/controller_left_left.png"));
  gpbuttonButtons[3]->sig_OnLoseFocus.connect(std::bind(
      &Gui2Image::LoadImage, controller_left, "media/menu/controller/controller_left.png"));

  Gui2Caption* captionY = new Gui2Caption(windowManager, "caption_gamepad_Y", 0, 0, 10, 3, "Y");
  gpbuttonButtons[4] =
      new Gui2Button(windowManager, "button_gamepad_Y", 0, 0, 8, 3, gpbuttonIDs_string[4]);
  gpbuttonButtons[4]->sig_OnClick.connect(
      std::bind(&GamepadMappingPage::SetGpbutton, this, 4, "Y"));
  gpbuttonButtons[4]->sig_OnGainFocus.connect(std::bind(
      &Gui2Image::LoadImage, controller_right, "media/menu/controller/controller_right_Y.png"));
  gpbuttonButtons[4]->sig_OnLoseFocus.connect(std::bind(
      &Gui2Image::LoadImage, controller_right, "media/menu/controller/controller_right.png"));

  Gui2Caption* captionB = new Gui2Caption(windowManager, "caption_gamepad_B", 0, 0, 10, 3, "B");
  gpbuttonButtons[5] =
      new Gui2Button(windowManager, "button_gamepad_B", 0, 0, 8, 3, gpbuttonIDs_string[5]);
  gpbuttonButtons[5]->sig_OnClick.connect(
      std::bind(&GamepadMappingPage::SetGpbutton, this, 5, "B"));
  gpbuttonButtons[5]->sig_OnGainFocus.connect(std::bind(
      &Gui2Image::LoadImage, controller_right, "media/menu/controller/controller_right_B.png"));
  gpbuttonButtons[5]->sig_OnLoseFocus.connect(std::bind(
      &Gui2Image::LoadImage, controller_right, "media/menu/controller/controller_right.png"));

  Gui2Caption* captionA = new Gui2Caption(windowManager, "caption_gamepad_A", 0, 0, 10, 3, "A");
  gpbuttonButtons[6] =
      new Gui2Button(windowManager, "button_gamepad_A", 0, 0, 8, 3, gpbuttonIDs_string[6]);
  gpbuttonButtons[6]->sig_OnClick.connect(
      std::bind(&GamepadMappingPage::SetGpbutton, this, 6, "A"));
  gpbuttonButtons[6]->sig_OnGainFocus.connect(std::bind(
      &Gui2Image::LoadImage, controller_right, "media/menu/controller/controller_right_A.png"));
  gpbuttonButtons[6]->sig_OnLoseFocus.connect(std::bind(
      &Gui2Image::LoadImage, controller_right, "media/menu/controller/controller_right.png"));

  Gui2Caption* captionX = new Gui2Caption(windowManager, "caption_gamepad_X", 0, 0, 10, 3, "X");
  gpbuttonButtons[7] =
      new Gui2Button(windowManager, "button_gamepad_X", 0, 0, 8, 3, gpbuttonIDs_string[7]);
  gpbuttonButtons[7]->sig_OnClick.connect(
      std::bind(&GamepadMappingPage::SetGpbutton, this, 7, "X"));
  gpbuttonButtons[7]->sig_OnGainFocus.connect(std::bind(
      &Gui2Image::LoadImage, controller_right, "media/menu/controller/controller_right_X.png"));
  gpbuttonButtons[7]->sig_OnLoseFocus.connect(std::bind(
      &Gui2Image::LoadImage, controller_right, "media/menu/controller/controller_right.png"));

  Gui2Caption* captionL1 = new Gui2Caption(windowManager, "caption_gamepad_L1", 0, 0, 10, 3, "L1");
  gpbuttonButtons[8] =
      new Gui2Button(windowManager, "button_gamepad_L1", 0, 0, 8, 3, gpbuttonIDs_string[8]);
  gpbuttonButtons[8]->sig_OnClick.connect(
      std::bind(&GamepadMappingPage::SetGpbutton, this, 8, "L1"));
  gpbuttonButtons[8]->sig_OnGainFocus.connect(std::bind(
      &Gui2Image::LoadImage, controller_left, "media/menu/controller/controller_left_L1.png"));
  gpbuttonButtons[8]->sig_OnLoseFocus.connect(std::bind(
      &Gui2Image::LoadImage, controller_left, "media/menu/controller/controller_left.png"));

  Gui2Caption* captionL2 = new Gui2Caption(windowManager, "caption_gamepad_L2", 0, 0, 10, 3, "L2");
  gpbuttonButtons[9] =
      new Gui2Button(windowManager, "button_gamepad_L2", 0, 0, 8, 3, gpbuttonIDs_string[9]);
  gpbuttonButtons[9]->sig_OnClick.connect(
      std::bind(&GamepadMappingPage::SetGpbutton, this, 9, "L2"));
  gpbuttonButtons[9]->sig_OnGainFocus.connect(std::bind(
      &Gui2Image::LoadImage, controller_left, "media/menu/controller/controller_left_L2.png"));
  gpbuttonButtons[9]->sig_OnLoseFocus.connect(std::bind(
      &Gui2Image::LoadImage, controller_left, "media/menu/controller/controller_left.png"));

  Gui2Caption* captionR1 = new Gui2Caption(windowManager, "caption_gamepad_R1", 0, 0, 10, 3, "R1");
  gpbuttonButtons[10] =
      new Gui2Button(windowManager, "button_gamepad_R1", 0, 0, 8, 3, gpbuttonIDs_string[10]);
  gpbuttonButtons[10]->sig_OnClick.connect(
      std::bind(&GamepadMappingPage::SetGpbutton, this, 10, "R1"));
  gpbuttonButtons[10]->sig_OnGainFocus.connect(std::bind(
      &Gui2Image::LoadImage, controller_right, "media/menu/controller/controller_right_R1.png"));
  gpbuttonButtons[10]->sig_OnLoseFocus.connect(std::bind(
      &Gui2Image::LoadImage, controller_right, "media/menu/controller/controller_right.png"));

  Gui2Caption* captionR2 = new Gui2Caption(windowManager, "caption_gamepad_R2", 0, 0, 10, 3, "R2");
  gpbuttonButtons[11] =
      new Gui2Button(windowManager, "button_gamepad_R2", 0, 0, 8, 3, gpbuttonIDs_string[11]);
  gpbuttonButtons[11]->sig_OnClick.connect(
      std::bind(&GamepadMappingPage::SetGpbutton, this, 11, "R2"));
  gpbuttonButtons[11]->sig_OnGainFocus.connect(std::bind(
      &Gui2Image::LoadImage, controller_right, "media/menu/controller/controller_right_R2.png"));
  gpbuttonButtons[11]->sig_OnLoseFocus.connect(std::bind(
      &Gui2Image::LoadImage, controller_right, "media/menu/controller/controller_right.png"));

  Gui2Caption* captionSelect =
      new Gui2Caption(windowManager, "caption_gamepad_select", 0, 0, 10, 3, TR("control_select"));
  gpbuttonButtons[12] =
      new Gui2Button(windowManager, "button_gamepad_select", 0, 0, 8, 3, gpbuttonIDs_string[12]);
  gpbuttonButtons[12]->sig_OnClick.connect(
      std::bind(&GamepadMappingPage::SetGpbutton, this, 12, TR("control_select")));
  gpbuttonButtons[12]->sig_OnGainFocus.connect(std::bind(
      &Gui2Image::LoadImage, controller_left, "media/menu/controller/controller_left_select.png"));
  gpbuttonButtons[12]->sig_OnLoseFocus.connect(std::bind(
      &Gui2Image::LoadImage, controller_left, "media/menu/controller/controller_left.png"));

  Gui2Caption* captionStart =
      new Gui2Caption(windowManager, "caption_gamepad_start", 0, 0, 10, 3, TR("control_start"));
  gpbuttonButtons[13] =
      new Gui2Button(windowManager, "button_gamepad_start", 0, 0, 8, 3, gpbuttonIDs_string[13]);
  gpbuttonButtons[13]->sig_OnClick.connect(
      std::bind(&GamepadMappingPage::SetGpbutton, this, 13, TR("control_start")));
  gpbuttonButtons[13]->sig_OnGainFocus.connect(std::bind(
      &Gui2Image::LoadImage, controller_right, "media/menu/controller/controller_right_start.png"));
  gpbuttonButtons[13]->sig_OnLoseFocus.connect(std::bind(
      &Gui2Image::LoadImage, controller_right, "media/menu/controller/controller_right.png"));

  Gui2Grid* gridLeft = new Gui2Grid(windowManager, "grid_gamepad_mapping_left", 0, 0, 20, 50);
  gridLeft->SetWrapping(true, false);
  Gui2Grid* gridRight = new Gui2Grid(windowManager, "grid_gamepad_mapping_right", 0, 0, 20, 50);
  gridRight->SetWrapping(true, false);

  gridLeft->AddView(captionL1, 0, 0);
  gridLeft->AddView(gpbuttonButtons[8], 0, 1);
  gridLeft->AddView(captionL2, 1, 0);
  gridLeft->AddView(gpbuttonButtons[9], 1, 1);
  gridLeft->AddView(captionUp, 2, 0);
  gridLeft->AddView(gpbuttonButtons[0], 2, 1);
  gridLeft->AddView(captionRight, 3, 0);
  gridLeft->AddView(gpbuttonButtons[1], 3, 1);
  gridLeft->AddView(captionDown, 4, 0);
  gridLeft->AddView(gpbuttonButtons[2], 4, 1);
  gridLeft->AddView(captionLeft, 5, 0);
  gridLeft->AddView(gpbuttonButtons[3], 5, 1);
  gridLeft->AddView(captionSelect, 6, 0);
  gridLeft->AddView(gpbuttonButtons[12], 6, 1);

  gridRight->AddView(captionR1, 0, 0);
  gridRight->AddView(gpbuttonButtons[10], 0, 1);
  gridRight->AddView(captionR2, 1, 0);
  gridRight->AddView(gpbuttonButtons[11], 1, 1);
  gridRight->AddView(captionY, 2, 0);
  gridRight->AddView(gpbuttonButtons[4], 2, 1);
  gridRight->AddView(captionB, 3, 0);
  gridRight->AddView(gpbuttonButtons[5], 3, 1);
  gridRight->AddView(captionA, 4, 0);
  gridRight->AddView(gpbuttonButtons[6], 4, 1);
  gridRight->AddView(captionX, 5, 0);
  gridRight->AddView(gpbuttonButtons[7], 5, 1);
  gridRight->AddView(captionStart, 6, 0);
  gridRight->AddView(gpbuttonButtons[13], 6, 1);

  Gui2Grid* wrapperGrid =
      new Gui2Grid(windowManager, "grid_gamepad_mappings_wrapper", 10, 25, 80, 50);
  wrapperGrid->SetWrapping(false, true);

  wrapperGrid->AddView(gridLeft, 0, 0);
  wrapperGrid->AddView(controller_left, 0, 1);
  wrapperGrid->AddView(controller_right, 0, 2);
  wrapperGrid->AddView(gridRight, 0, 3);

  gridLeft->UpdateLayout(0.5);
  gridRight->UpdateLayout(0.5);

  wrapperGrid->UpdateLayout(0.0);

  this->AddView(wrapperGrid);
  wrapperGrid->Show();

  Gui2Button* resetDefaultsBtn = new Gui2Button(
      windowManager, "button_gamepadmapping_reset", 24, 83, 24, 3.6f,
      Localization::GetInstance().Translate("settings_reset_defaults"));
  resetDefaultsBtn->sig_OnClick.connect([this](...) {
    if (HIDGamepad* pad = GetGamepadIfAvailable(controllerID)) {
      int universalRaw[e_ControllerButton_Size] = {};
      universalpad::ResolveUniversalGamepadRawDefaults(
          pad->GetGamepadID(), pad->GetDisplayName().c_str(), 0, 0, universalRaw, false);
      for (int i = 0; i < e_ControllerButton_Size; ++i) {
        gpbuttonIDs[i] = universalRaw[i];
        pad->SetControllerMapping((e_ControllerButton)i, gpbuttonIDs[i]);
        if (gpbuttonButtons[i] && gpbuttonButtons[i]->GetCaptionWidget()) {
          int ax = 0, sign = 0;
          if (stickinput::DecodeAxisBinding(gpbuttonIDs[i], &ax, &sign)) {
            gpbuttonButtons[i]->GetCaptionWidget()->SetCaption(
                "A" + int_to_str(ax) + (sign < 0 ? "-" : "+"));
          } else {
            gpbuttonButtons[i]->GetCaptionWidget()->SetCaption(int_to_str(gpbuttonIDs[i]));
          }
        }
      }
      if (controllerID == 1 && GetMenuTask()) {
        GetMenuTask()->SetEventJoyButtons(pad->GetControllerMapping(e_ControllerButton_A),
                                          pad->GetControllerMapping(e_ControllerButton_B));
      }
      pad->SaveConfig();
      this->windowManager->PlayHoverSound();
    }
  });
  this->AddView(resetDefaultsBtn);
  resetDefaultsBtn->Show();

  AddSettingsBackButton(this, windowManager, "button_gamepadmapping_back", 88.0f);
  gpbuttonButtons[8]->SetFocus();

  this->Show();

  sig_OnClose.connect([this](...) { OnClose(); });
}

GamepadMappingPage::~GamepadMappingPage() {}

void GamepadMappingPage::Process() {
  Gui2Page::Process();
  pes13::PollGui2Buttons(this, windowManager, buttonMouse);

  // Live PES 2013 config.exe feedback: pressing any button/axis on the physical
  // gamepad immediately highlights its mapped row and lights up the controller diagram.
  if (captureGpbutton != nullptr) {
    return;
  }
  HIDGamepad* pad = GetGamepadIfAvailable(controllerID);
  if (!pad) {
    return;
  }
  const int gpId = pad->GetGamepadID();
  UserEventManager& uem = UserEventManager::GetInstance();
  // Only auto-highlight non-directional buttons (i >= 4) so joystick D-pad/stick
  // navigation up/down through the rows never gets stuck on Yukarı/Aşağı.
  for (int i = 4; i < e_ControllerButton_Size; ++i) {
    if (!gpbuttonButtons[i]) {
      continue;
    }
    const int raw = gpbuttonIDs[i];
    bool pressed = false;
    int ax = 0, sign = 0;
    if (stickinput::DecodeAxisBinding(raw, &ax, &sign)) {
      const float v = uem.GetJoystickAxis(gpId, ax, true);
      pressed = (sign < 0) ? (v < -0.55f) : (v > 0.55f);
    } else if (raw >= 0) {
      pressed = uem.GetJoyButtonState(gpId, raw);
    }
    if (pressed) {
      if (windowManager->GetFocus() != gpbuttonButtons[i]) {
        gpbuttonButtons[i]->SetFocus();
      }
      break;
    }
  }
}

void GamepadMappingPage::OnClose() {
  // Clear focus before FILO child teardown so OnLoseFocus signals cannot
  // dereference already-freed controller diagram images inside wrapperGrid.
  if (windowManager->GetFocus())
    windowManager->SetFocus(0);

  HIDGamepad* controller = GetGamepadIfAvailable(controllerID);
  if (!controller) {
    return;
  }

  for (int i = 0; i < e_ControllerButton_Size; i++) {
    controller->SetControllerMapping((e_ControllerButton)i, gpbuttonIDs[i]);
  }

  if (controllerID == 1 && GetMenuTask())
    GetMenuTask()->SetEventJoyButtons(controller->GetControllerMapping(e_ControllerButton_A),
                                      controller->GetControllerMapping(e_ControllerButton_B));

  controller->SaveConfig();
}

void GamepadMappingPage::SetGpbutton(int buttonID, const std::string& name) {
  controllerID = pageData.properties->GetInt("controllerID");

  HIDGamepad* controller = GetGamepadIfAvailable(controllerID);
  if (!controller) {
    return;
  }

  bg = new Gui2Frame(windowManager, "image_capturebutton_bg", 0, 47, 100, 5, true);

  pressGpbuttonCaption = new Gui2Caption(windowManager, "caption_settings_gamepad_pressbutton", 0,
                                         48, 100, 3, TRF("settings_press_button_for", {name}));
  pressGpbuttonCaption->SetPosition(50 - pressGpbuttonCaption->GetTextWidthPercent() * 0.5, 48);

  bg->SetPosition(50 - pressGpbuttonCaption->GetTextWidthPercent() * 0.5 - 1, 47);
  bg->SetSize(pressGpbuttonCaption->GetTextWidthPercent() + 2, 5);

  int gamepadID = controller->GetGamepadID();

  captureGpbutton = new Gui2CaptureJoy(windowManager, "capturekey_settings_gamepad", gamepadID);
  captureGpbutton->sig_OnJoy.connect(
      std::bind(&GamepadMappingPage::SetGpbuttonDone, this, buttonID));

  this->AddView(bg);
  this->AddView(pressGpbuttonCaption);
  this->AddView(captureGpbutton);
  bg->Show();
  pressGpbuttonCaption->Show();
  captureGpbutton->Show();
  captureGpbutton->SetFocus();
}

void GamepadMappingPage::SetGpbuttonDone(int buttonID) {
  // printf("clickah! %i\n", value);
  if (captureGpbutton->GetInputType() == e_JoystickInputType_Button) {
    int value = captureGpbutton->GetButtonID();
    if (value == -1) {
      // ESC cancels the capture (Gui2CaptureJoy emits sig_OnJoy on ESC without
      // setting a button). Leave the mapping untouched and just close the
      // overlay rather than corrupting the assignment to button 0.
      goto cleanup;
    }
    gpbuttonButtons[buttonID]->GetCaptionWidget()->SetCaption(int_to_str(value));
    gpbuttonIDs[buttonID] = value;
  } else if (captureGpbutton->GetInputType() == e_JoystickInputType_Axis) {
    std::string signStr;
    (captureGpbutton->GetAxisSign() == -1) ? signStr = "-" : signStr = "+";
    gpbuttonButtons[buttonID]->GetCaptionWidget()->SetCaption(
        "A" + int_to_str(captureGpbutton->GetAxisID()) + signStr);
    // encode axis in negative values
    signed int value = captureGpbutton->GetAxisID() * -2 - 1;
    if (captureGpbutton->GetAxisSign() == 1)
      value -= 1;
    gpbuttonIDs[buttonID] = value;
  }

  // Apply and persist immediately so changes take effect right away even without closing.
  if (HIDGamepad* controller = GetGamepadIfAvailable(controllerID)) {
    controller->SetControllerMapping((e_ControllerButton)buttonID, gpbuttonIDs[buttonID]);
    if (controllerID == 1 && GetMenuTask()) {
      GetMenuTask()->SetEventJoyButtons(controller->GetControllerMapping(e_ControllerButton_A),
                                        controller->GetControllerMapping(e_ControllerButton_B));
    }
    controller->SaveConfig();
  }

cleanup:
  gpbuttonButtons[buttonID]->SetFocus();

  bg->Exit();
  delete bg;
  bg = nullptr;
  pressGpbuttonCaption->Exit();
  delete pressGpbuttonCaption;
  pressGpbuttonCaption = nullptr;
  captureGpbutton->Exit();
  delete captureGpbutton;
  captureGpbutton = nullptr;
}

// GAMEPAD BUTTON FUNCTION

GamepadFunctionPage::GamepadFunctionPage(Gui2WindowManager* windowManager,
                                         const Gui2PageData& pageData)
    : Gui2Page(windowManager, pageData) {
  controllerID = pageData.properties->GetInt("controllerID");

  HIDGamepad* controller = GetGamepadIfAvailable(controllerID);
  if (!controller) {
    Gui2Caption* title =
        new Gui2Caption(windowManager, "caption_settings_controller_gamepadfunction", 10, 10, 80, 3,
                        TR("gamepad_function_setup"));
    this->AddView(title);
    title->Show();
    AddSettingsNotice(this, windowManager, "caption_settings_controller_gamepadfunction_invalid",
                      45, TR("settings_gamepad_disconnected"));
    Gui2Button* backButton =
        AddSettingsBackButton(this, windowManager, "button_gamepadfunction_back");
    backButton->SetFocus();
    this->Show();
    return;
  }

  Gui2Frame* frame =
      new Gui2Frame(windowManager, "frame_settings_gamepadfunction", 4, 4, 92, 92, true);
  this->AddView(frame);
  frame->Show();

  Gui2Caption* title =
      new Gui2Caption(windowManager, "caption_settings_controller_gamepadfunction", 10, 8, 80, 3.2f,
                      TRF("gamepad_function_title", {controller->GetDisplayName()}));
  title->SetColor(windowManager->GetStyle()->GetColor(e_DecorationType_Bright2));
  this->AddView(title);
  title->Show();

  const float controllerDiagramWidth = windowManager->GetWidthPercentForHeight(
      kControllerDiagramHeight, kControllerDiagramAspectRatio);
  Gui2Image* controller_left =
      new Gui2Image(windowManager, "image_controller_left", 60.0f - controllerDiagramWidth * 0.5f,
                    15, controllerDiagramWidth, kControllerDiagramHeight);
  this->AddView(controller_left);
  controller_left->LoadImage("media/menu/controller/controller_left.png");
  controller_left->Show();

  Gui2Image* controller_right =
      new Gui2Image(windowManager, "image_controller_right", 80.0f - controllerDiagramWidth * 0.5f,
                    15, controllerDiagramWidth, kControllerDiagramHeight);
  this->AddView(controller_right);
  controller_right->LoadImage("media/menu/controller/controller_right.png");
  controller_right->Show();

  // modifiers

  std::string modifierStr[4];
  Gui2Image* modifierTargetImage[4];
  std::string modifierTargetImageLRstr[4];
  modifierIDs[0] = controller->GetFunctionMapping(e_ButtonFunction_Switch);
  modifierIDs[1] = controller->GetFunctionMapping(e_ButtonFunction_Special);
  modifierIDs[2] = controller->GetFunctionMapping(e_ButtonFunction_Sprint);
  modifierIDs[3] = controller->GetFunctionMapping(e_ButtonFunction_Dribble);
  for (int i = 0; i < 4; i++) {
    if (modifierIDs[i] == e_ControllerButton_L1) {
      modifierStr[i] = "L1";
      modifierTargetImage[i] = controller_left;
      modifierTargetImageLRstr[i] = "left";
    } else if (modifierIDs[i] == e_ControllerButton_L2) {
      modifierStr[i] = "L2";
      modifierTargetImage[i] = controller_left;
      modifierTargetImageLRstr[i] = "left";
    } else if (modifierIDs[i] == e_ControllerButton_R1) {
      modifierStr[i] = "R1";
      modifierTargetImage[i] = controller_right;
      modifierTargetImageLRstr[i] = "right";
    } else if (modifierIDs[i] == e_ControllerButton_R2) {
      modifierStr[i] = "R2";
      modifierTargetImage[i] = controller_right;
      modifierTargetImageLRstr[i] = "right";
    }
  }

  Gui2Grid* gridModifier =
      new Gui2Grid(windowManager, "grid_gamepad_function_modifier", 0, 0, 20, 20);
  gridModifier->SetWrapping(false, false);

  const Vector3 gold = windowManager->GetStyle()->GetColor(e_DecorationType_Toggled);

  Gui2Caption* captionModifier = new Gui2Caption(windowManager, "caption_gamepadfunction_modifiers",
                                                 0, 0, 30, 3, TR("gamepad_modifiers"));
  captionModifier->SetColor(gold);

  Gui2Caption* captionSwitch = new Gui2Caption(windowManager, "caption_gamepadfunction_switch", 0,
                                               0, 22, 3, TR("control_switch"));
  modifierButtons[0] =
      new Gui2Button(windowManager, "button_gamepadfunction_modifier0", 0, 0, 8, 3, modifierStr[0]);
  modifierButtons[0]->sig_OnClick.connect(std::bind(&GamepadFunctionPage::SelectGpbutton, this,
                                                    modifierButtons[0], gridModifier, modifierIDs));
  modifierButtons[0]->sig_OnGainFocus.connect(
      std::bind(&Gui2Image::LoadImage, modifierTargetImage[0],
                "media/menu/controller/controller_" + modifierTargetImageLRstr[0] + "_" +
                    modifierStr[0] + ".png"));
  modifierButtons[0]->sig_OnLoseFocus.connect(
      std::bind(&Gui2Image::LoadImage, modifierTargetImage[0],
                "media/menu/controller/controller_" + modifierTargetImageLRstr[0] + ".png"));
  modifierButtons[0]->SetToggleable(true);

  Gui2Caption* captionSpecial = new Gui2Caption(windowManager, "caption_gamepadfunction_special", 0,
                                                0, 22, 3, TR("control_special"));
  modifierButtons[1] =
      new Gui2Button(windowManager, "button_gamepadfunction_modifier1", 0, 0, 8, 3, modifierStr[1]);
  modifierButtons[1]->sig_OnClick.connect(std::bind(&GamepadFunctionPage::SelectGpbutton, this,
                                                    modifierButtons[1], gridModifier, modifierIDs));
  modifierButtons[1]->sig_OnGainFocus.connect(
      std::bind(&Gui2Image::LoadImage, modifierTargetImage[1],
                "media/menu/controller/controller_" + modifierTargetImageLRstr[1] + "_" +
                    modifierStr[1] + ".png"));
  modifierButtons[1]->sig_OnLoseFocus.connect(
      std::bind(&Gui2Image::LoadImage, modifierTargetImage[1],
                "media/menu/controller/controller_" + modifierTargetImageLRstr[1] + ".png"));
  modifierButtons[1]->SetToggleable(true);

  Gui2Caption* captionSprint = new Gui2Caption(windowManager, "caption_gamepadfunction_sprint", 0,
                                               0, 22, 3, TR("control_sprint"));
  modifierButtons[2] =
      new Gui2Button(windowManager, "button_gamepadfunction_modifier2", 0, 0, 8, 3, modifierStr[2]);
  modifierButtons[2]->sig_OnClick.connect(std::bind(&GamepadFunctionPage::SelectGpbutton, this,
                                                    modifierButtons[2], gridModifier, modifierIDs));
  modifierButtons[2]->sig_OnGainFocus.connect(
      std::bind(&Gui2Image::LoadImage, modifierTargetImage[2],
                "media/menu/controller/controller_" + modifierTargetImageLRstr[2] + "_" +
                    modifierStr[2] + ".png"));
  modifierButtons[2]->sig_OnLoseFocus.connect(
      std::bind(&Gui2Image::LoadImage, modifierTargetImage[2],
                "media/menu/controller/controller_" + modifierTargetImageLRstr[2] + ".png"));
  modifierButtons[2]->SetToggleable(true);

  Gui2Caption* captionDribble = new Gui2Caption(windowManager, "caption_gamepadfunction_dribble", 0,
                                                0, 22, 3, TR("control_dribble_short"));
  modifierButtons[3] =
      new Gui2Button(windowManager, "button_gamepadfunction_modifier3", 0, 0, 8, 3, modifierStr[3]);
  modifierButtons[3]->sig_OnClick.connect(std::bind(&GamepadFunctionPage::SelectGpbutton, this,
                                                    modifierButtons[3], gridModifier, modifierIDs));
  modifierButtons[3]->sig_OnGainFocus.connect(
      std::bind(&Gui2Image::LoadImage, modifierTargetImage[3],
                "media/menu/controller/controller_" + modifierTargetImageLRstr[3] + "_" +
                    modifierStr[3] + ".png"));
  modifierButtons[3]->sig_OnLoseFocus.connect(
      std::bind(&Gui2Image::LoadImage, modifierTargetImage[3],
                "media/menu/controller/controller_" + modifierTargetImageLRstr[3] + ".png"));
  modifierButtons[3]->SetToggleable(true);

  // on the ball

  std::string onTheBallStr[4];
  onTheBallIDs[0] = controller->GetFunctionMapping(e_ButtonFunction_LongPass);
  onTheBallIDs[1] = controller->GetFunctionMapping(e_ButtonFunction_HighPass);
  onTheBallIDs[2] = controller->GetFunctionMapping(e_ButtonFunction_ShortPass);
  onTheBallIDs[3] = controller->GetFunctionMapping(e_ButtonFunction_Shot);
  for (int i = 0; i < 4; i++) {
    if (onTheBallIDs[i] == e_ControllerButton_Y)
      onTheBallStr[i] = "Y";
    else if (onTheBallIDs[i] == e_ControllerButton_B)
      onTheBallStr[i] = "B";
    else if (onTheBallIDs[i] == e_ControllerButton_A)
      onTheBallStr[i] = "A";
    else if (onTheBallIDs[i] == e_ControllerButton_X)
      onTheBallStr[i] = "X";
  }

  Gui2Grid* gridOnTheBall =
      new Gui2Grid(windowManager, "grid_gamepad_function_ontheball", 0, 0, 20, 20);
  gridOnTheBall->SetWrapping(false, false);

  Gui2Caption* captionOnTheBall =
      new Gui2Caption(windowManager, "caption_gamepadfunction_ontheball", 0, 0, 30, 3,
                      TR("gamepad_on_ball_controls"));
  captionOnTheBall->SetColor(windowManager->GetStyle()->GetColor(e_DecorationType_Toggled));

  Gui2Caption* captionLongPass = new Gui2Caption(windowManager, "caption_gamepadfunction_longpass",
                                                 0, 0, 22, 3, TR("control_through_pass"));
  onTheBallButtons[0] = new Gui2Button(windowManager, "button_gamepadfunction_ontheball0", 0, 0, 8,
                                       3, onTheBallStr[0]);
  onTheBallButtons[0]->sig_OnClick.connect(std::bind(&GamepadFunctionPage::SelectGpbutton, this,
                                                     onTheBallButtons[0], gridOnTheBall,
                                                     onTheBallIDs));
  onTheBallButtons[0]->sig_OnGainFocus.connect(
      std::bind(&Gui2Image::LoadImage, controller_right,
                "media/menu/controller/controller_right_" + onTheBallStr[0] + ".png"));
  onTheBallButtons[0]->sig_OnLoseFocus.connect(std::bind(
      &Gui2Image::LoadImage, controller_right, "media/menu/controller/controller_right.png"));
  onTheBallButtons[0]->SetToggleable(true);

  Gui2Caption* captionHighPass = new Gui2Caption(windowManager, "caption_gamepadfunction_highpass",
                                                 0, 0, 22, 3, TR("control_high_pass"));
  onTheBallButtons[1] = new Gui2Button(windowManager, "button_gamepadfunction_ontheball1", 0, 0, 8,
                                       3, onTheBallStr[1]);
  onTheBallButtons[1]->sig_OnClick.connect(std::bind(&GamepadFunctionPage::SelectGpbutton, this,
                                                     onTheBallButtons[1], gridOnTheBall,
                                                     onTheBallIDs));
  onTheBallButtons[1]->sig_OnGainFocus.connect(
      std::bind(&Gui2Image::LoadImage, controller_right,
                "media/menu/controller/controller_right_" + onTheBallStr[1] + ".png"));
  onTheBallButtons[1]->sig_OnLoseFocus.connect(std::bind(
      &Gui2Image::LoadImage, controller_right, "media/menu/controller/controller_right.png"));
  onTheBallButtons[1]->SetToggleable(true);

  Gui2Caption* captionPass = new Gui2Caption(windowManager, "caption_gamepadfunction_pass", 0, 0,
                                             22, 3, TR("control_short_pass"));
  onTheBallButtons[2] = new Gui2Button(windowManager, "button_gamepadfunction_ontheball2", 0, 0, 8,
                                       3, onTheBallStr[2]);
  onTheBallButtons[2]->sig_OnClick.connect(std::bind(&GamepadFunctionPage::SelectGpbutton, this,
                                                     onTheBallButtons[2], gridOnTheBall,
                                                     onTheBallIDs));
  onTheBallButtons[2]->sig_OnGainFocus.connect(
      std::bind(&Gui2Image::LoadImage, controller_right,
                "media/menu/controller/controller_right_" + onTheBallStr[2] + ".png"));
  onTheBallButtons[2]->sig_OnLoseFocus.connect(std::bind(
      &Gui2Image::LoadImage, controller_right, "media/menu/controller/controller_right.png"));
  onTheBallButtons[2]->SetToggleable(true);

  Gui2Caption* captionShot = new Gui2Caption(windowManager, "caption_gamepadfunction_shot", 0, 0,
                                             22, 3, TR("control_shot"));
  onTheBallButtons[3] = new Gui2Button(windowManager, "button_gamepadfunction_ontheball3", 0, 0, 8,
                                       3, onTheBallStr[3]);
  onTheBallButtons[3]->sig_OnClick.connect(std::bind(&GamepadFunctionPage::SelectGpbutton, this,
                                                     onTheBallButtons[3], gridOnTheBall,
                                                     onTheBallIDs));
  onTheBallButtons[3]->sig_OnGainFocus.connect(
      std::bind(&Gui2Image::LoadImage, controller_right,
                "media/menu/controller/controller_right_" + onTheBallStr[3] + ".png"));
  onTheBallButtons[3]->sig_OnLoseFocus.connect(std::bind(
      &Gui2Image::LoadImage, controller_right, "media/menu/controller/controller_right.png"));
  onTheBallButtons[3]->SetToggleable(true);

  // off the ball

  std::string offTheBallStr[4];
  offTheBallIDs[0] = controller->GetFunctionMapping(e_ButtonFunction_KeeperRush);
  offTheBallIDs[1] = controller->GetFunctionMapping(e_ButtonFunction_Sliding);
  offTheBallIDs[2] = controller->GetFunctionMapping(e_ButtonFunction_Pressure);
  offTheBallIDs[3] = controller->GetFunctionMapping(e_ButtonFunction_TeamPressure);
  for (int i = 0; i < 4; i++) {
    if (offTheBallIDs[i] == e_ControllerButton_Y)
      offTheBallStr[i] = "Y";
    else if (offTheBallIDs[i] == e_ControllerButton_B)
      offTheBallStr[i] = "B";
    else if (offTheBallIDs[i] == e_ControllerButton_A)
      offTheBallStr[i] = "A";
    else if (offTheBallIDs[i] == e_ControllerButton_X)
      offTheBallStr[i] = "X";
  }

  Gui2Grid* gridOffTheBall =
      new Gui2Grid(windowManager, "grid_gamepad_function_offtheball", 0, 0, 20, 20);
  gridOffTheBall->SetWrapping(false, false);

  Gui2Caption* captionOffTheBall =
      new Gui2Caption(windowManager, "caption_gamepadfunction_offtheball", 0, 0, 30, 3,
                      TR("gamepad_off_ball_controls"));
  captionOffTheBall->SetColor(windowManager->GetStyle()->GetColor(e_DecorationType_Toggled));

  Gui2Caption* captionKeeper = new Gui2Caption(windowManager, "caption_gamepadfunction_keeper", 0,
                                               0, 22, 3, TR("control_keeper_rush"));
  offTheBallButtons[0] = new Gui2Button(windowManager, "button_gamepadfunction_offtheball0", 0, 0,
                                        8, 3, offTheBallStr[0]);
  offTheBallButtons[0]->sig_OnClick.connect(std::bind(&GamepadFunctionPage::SelectGpbutton, this,
                                                      offTheBallButtons[0], gridOffTheBall,
                                                      offTheBallIDs));
  offTheBallButtons[0]->sig_OnGainFocus.connect(
      std::bind(&Gui2Image::LoadImage, controller_right,
                "media/menu/controller/controller_right_" + offTheBallStr[0] + ".png"));
  offTheBallButtons[0]->sig_OnLoseFocus.connect(std::bind(
      &Gui2Image::LoadImage, controller_right, "media/menu/controller/controller_right.png"));
  offTheBallButtons[0]->SetToggleable(true);

  Gui2Caption* captionSliding = new Gui2Caption(windowManager, "caption_gamepadfunction_sliding", 0,
                                                0, 22, 3, TR("control_sliding"));
  offTheBallButtons[1] = new Gui2Button(windowManager, "button_gamepadfunction_offtheball1", 0, 0,
                                        8, 3, offTheBallStr[1]);
  offTheBallButtons[1]->sig_OnClick.connect(std::bind(&GamepadFunctionPage::SelectGpbutton, this,
                                                      offTheBallButtons[1], gridOffTheBall,
                                                      offTheBallIDs));
  offTheBallButtons[1]->sig_OnGainFocus.connect(
      std::bind(&Gui2Image::LoadImage, controller_right,
                "media/menu/controller/controller_right_" + offTheBallStr[1] + ".png"));
  offTheBallButtons[1]->sig_OnLoseFocus.connect(std::bind(
      &Gui2Image::LoadImage, controller_right, "media/menu/controller/controller_right.png"));
  offTheBallButtons[1]->SetToggleable(true);

  Gui2Caption* captionPressure = new Gui2Caption(windowManager, "caption_gamepadfunction_pressure",
                                                 0, 0, 22, 3, TR("control_pressure"));
  offTheBallButtons[2] = new Gui2Button(windowManager, "button_gamepadfunction_offtheball2", 0, 0,
                                        8, 3, offTheBallStr[2]);
  offTheBallButtons[2]->sig_OnClick.connect(std::bind(&GamepadFunctionPage::SelectGpbutton, this,
                                                      offTheBallButtons[2], gridOffTheBall,
                                                      offTheBallIDs));
  offTheBallButtons[2]->sig_OnGainFocus.connect(
      std::bind(&Gui2Image::LoadImage, controller_right,
                "media/menu/controller/controller_right_" + offTheBallStr[2] + ".png"));
  offTheBallButtons[2]->sig_OnLoseFocus.connect(std::bind(
      &Gui2Image::LoadImage, controller_right, "media/menu/controller/controller_right.png"));
  offTheBallButtons[2]->SetToggleable(true);

  Gui2Caption* captionTeamPressure =
      new Gui2Caption(windowManager, "caption_gamepadfunction_teampressure", 0, 0, 22, 3,
                      TR("control_team_pressure"));
  offTheBallButtons[3] = new Gui2Button(windowManager, "button_gamepadfunction_offtheball3", 0, 0,
                                        8, 3, offTheBallStr[3]);
  offTheBallButtons[3]->sig_OnClick.connect(std::bind(&GamepadFunctionPage::SelectGpbutton, this,
                                                      offTheBallButtons[3], gridOffTheBall,
                                                      offTheBallIDs));
  offTheBallButtons[3]->sig_OnGainFocus.connect(
      std::bind(&Gui2Image::LoadImage, controller_right,
                "media/menu/controller/controller_right_" + offTheBallStr[3] + ".png"));
  offTheBallButtons[3]->sig_OnLoseFocus.connect(std::bind(
      &Gui2Image::LoadImage, controller_right, "media/menu/controller/controller_right.png"));
  offTheBallButtons[3]->SetToggleable(true);

  gridModifier->AddView(captionSwitch, 0, 0);
  gridModifier->AddView(modifierButtons[0], 0, 1);
  gridModifier->AddView(captionSpecial, 1, 0);
  gridModifier->AddView(modifierButtons[1], 1, 1);
  gridModifier->AddView(captionSprint, 2, 0);
  gridModifier->AddView(modifierButtons[2], 2, 1);
  gridModifier->AddView(captionDribble, 3, 0);
  gridModifier->AddView(modifierButtons[3], 3, 1);

  gridOnTheBall->AddView(captionLongPass, 0, 0);
  gridOnTheBall->AddView(onTheBallButtons[0], 0, 1);
  gridOnTheBall->AddView(captionHighPass, 1, 0);
  gridOnTheBall->AddView(onTheBallButtons[1], 1, 1);
  gridOnTheBall->AddView(captionPass, 2, 0);
  gridOnTheBall->AddView(onTheBallButtons[2], 2, 1);
  gridOnTheBall->AddView(captionShot, 3, 0);
  gridOnTheBall->AddView(onTheBallButtons[3], 3, 1);

  gridOffTheBall->AddView(captionKeeper, 0, 0);
  gridOffTheBall->AddView(offTheBallButtons[0], 0, 1);
  gridOffTheBall->AddView(captionSliding, 1, 0);
  gridOffTheBall->AddView(offTheBallButtons[1], 1, 1);
  gridOffTheBall->AddView(captionPressure, 2, 0);
  gridOffTheBall->AddView(offTheBallButtons[2], 2, 1);
  gridOffTheBall->AddView(captionTeamPressure, 3, 0);
  gridOffTheBall->AddView(offTheBallButtons[3], 3, 1);

  Gui2Button* buttonDefaults =
      new Gui2Button(windowManager, "button_gamepadfunction_defaults", 0, 0, 30, 3,
                     Localization::GetInstance().Translate("settings_reset_defaults"));
  buttonDefaults->sig_OnClick.connect([this](...) {
    SetDefaults();
    GoBack();
  });

  Gui2Image* spacer = new Gui2Image(windowManager, "tmpspacer", 0, 0, 1, 5);  // todo: spacer widget

  Gui2Grid* wrapperGrid =
      new Gui2Grid(windowManager, "grid_gamepad_function_wrapper", 10, 15, 40, 75);
  wrapperGrid->SetWrapping(false, false);

  wrapperGrid->AddView(buttonDefaults, 0, 0);
  wrapperGrid->AddView(spacer, 1, 0);
  wrapperGrid->AddView(captionModifier, 2, 0);
  wrapperGrid->AddView(gridModifier, 3, 0);
  wrapperGrid->AddView(captionOnTheBall, 4, 0);
  wrapperGrid->AddView(gridOnTheBall, 5, 0);
  wrapperGrid->AddView(captionOffTheBall, 6, 0);
  wrapperGrid->AddView(gridOffTheBall, 7, 0);

  gridModifier->UpdateLayout(0.5);
  gridOnTheBall->UpdateLayout(0.5);
  gridOffTheBall->UpdateLayout(0.5);

  wrapperGrid->UpdateLayout(0.0);

  this->AddView(wrapperGrid);
  wrapperGrid->Show();

  Gui2Text* functionHint = new Gui2Text(windowManager, "text_gamepadfunction_hint", 54, 52, 38, 12,
                                        2.3f, 40, TR("gamepad_function_hint"));
  functionHint->SetColor(windowManager->GetStyle()->GetColor(e_DecorationType_Bright2));
  this->AddView(functionHint);
  functionHint->Show();

  AddSettingsBackButton(this, windowManager, "button_gamepadfunction_back", 90.0f);
  modifierButtons[0]->SetFocus();

  this->Show();

  sig_OnClose.connect([this](...) { OnClose(); });
}

GamepadFunctionPage::~GamepadFunctionPage() {}

void GamepadFunctionPage::Process() {
  Gui2Page::Process();
  pes13::PollGui2Buttons(this, windowManager, buttonMouse);
}

void GamepadFunctionPage::OnClose() {
  HIDGamepad* controller = GetGamepadIfAvailable(controllerID);
  if (!controller) {
    return;
  }

  controller->SetFunctionMapping(e_ButtonFunction_Switch, modifierIDs[0]);
  controller->SetFunctionMapping(e_ButtonFunction_Special, modifierIDs[1]);
  controller->SetFunctionMapping(e_ButtonFunction_Sprint, modifierIDs[2]);
  controller->SetFunctionMapping(e_ButtonFunction_Dribble, modifierIDs[3]);

  controller->SetFunctionMapping(e_ButtonFunction_LongPass, onTheBallIDs[0]);
  controller->SetFunctionMapping(e_ButtonFunction_HighPass, onTheBallIDs[1]);
  controller->SetFunctionMapping(e_ButtonFunction_ShortPass, onTheBallIDs[2]);
  controller->SetFunctionMapping(e_ButtonFunction_Shot, onTheBallIDs[3]);

  controller->SetFunctionMapping(e_ButtonFunction_KeeperRush, offTheBallIDs[0]);
  controller->SetFunctionMapping(e_ButtonFunction_Sliding, offTheBallIDs[1]);
  controller->SetFunctionMapping(e_ButtonFunction_Pressure, offTheBallIDs[2]);
  controller->SetFunctionMapping(e_ButtonFunction_TeamPressure, offTheBallIDs[3]);

  controller->SaveConfig();
}

Gui2Button* GetToggledButton(Gui2Grid* grid, Gui2Button* except) {
  std::vector<Gui2View*> allButtons = grid->GetChildren();
  for (int i = 0; i < (signed int)allButtons.size(); i++) {
    if (allButtons.at(i)->GetName().substr(0, 6).compare("button") == 0)
      if (static_cast<Gui2Button*>(allButtons.at(i)) != except)
        if (static_cast<Gui2Button*>(allButtons.at(i))->IsToggled())
          return static_cast<Gui2Button*>(allButtons.at(i));
  }
  return 0;
}

void GamepadFunctionPage::SelectGpbutton(Gui2Button* button, Gui2Grid* grid,
                                         e_ControllerButton controllerButtonIDs[]) {
  Gui2Button* selected = GetToggledButton(grid, button);
  if (selected) {
    // switch buttons
    selected->SetToggled(false);
    button->SetToggled(false);

    int rowSelected = grid->GetRow(selected);
    int rowButton = grid->GetRow(button);
    assert(rowSelected != -1 && rowButton != -1);
    grid->RemoveView(rowSelected, 1);
    grid->RemoveView(rowButton, 1);
    grid->AddView(button, rowSelected, 1);
    button->Show();
    grid->AddView(selected, rowButton, 1);
    selected->Show();
    grid->UpdateLayout(0.5);
    selected->SetFocus();

    int id1 = atoi(
        selected->GetName().substr(selected->GetName().length() - 1, std::string::npos).c_str());
    int id2 =
        atoi(button->GetName().substr(button->GetName().length() - 1, std::string::npos).c_str());

    // swap
    e_ControllerButton tmp = controllerButtonIDs[id1];
    controllerButtonIDs[id1] = controllerButtonIDs[id2];
    controllerButtonIDs[id2] = tmp;
  }
}

void GamepadFunctionPage::SetDefaults() {
  HIDGamepad* controller = GetGamepadIfAvailable(controllerID);
  if (!controller) {
    return;
  }

  modifierIDs[0] = e_ControllerButton_L1;
  modifierIDs[1] = e_ControllerButton_L2;
  modifierIDs[2] = e_ControllerButton_R1;
  modifierIDs[3] = e_ControllerButton_R2;

  onTheBallIDs[0] = e_ControllerButton_Y;
  onTheBallIDs[1] = e_ControllerButton_B;
  onTheBallIDs[2] = e_ControllerButton_A;
  onTheBallIDs[3] = e_ControllerButton_X;

  offTheBallIDs[0] = e_ControllerButton_Y;
  offTheBallIDs[1] = e_ControllerButton_B;
  offTheBallIDs[2] = e_ControllerButton_A;
  offTheBallIDs[3] = e_ControllerButton_X;

  controller->SetFunctionMapping(e_ButtonFunction_Switch, e_ControllerButton_L1);
  controller->SetFunctionMapping(e_ButtonFunction_Special, e_ControllerButton_L2);
  controller->SetFunctionMapping(e_ButtonFunction_Sprint, e_ControllerButton_R1);
  controller->SetFunctionMapping(e_ButtonFunction_Dribble, e_ControllerButton_R2);

  controller->SetFunctionMapping(e_ButtonFunction_LongPass, e_ControllerButton_Y);
  controller->SetFunctionMapping(e_ButtonFunction_HighPass, e_ControllerButton_B);
  controller->SetFunctionMapping(e_ButtonFunction_ShortPass, e_ControllerButton_A);
  controller->SetFunctionMapping(e_ButtonFunction_Shot, e_ControllerButton_X);

  controller->SetFunctionMapping(e_ButtonFunction_KeeperRush, e_ControllerButton_Y);
  controller->SetFunctionMapping(e_ButtonFunction_Sliding, e_ControllerButton_B);
  controller->SetFunctionMapping(e_ButtonFunction_Pressure, e_ControllerButton_A);
  controller->SetFunctionMapping(e_ButtonFunction_TeamPressure, e_ControllerButton_X);
}

// GRAPHICS MENU

bool CheckDuplicate(const std::vector<Resolution>& res, int x, int y) {
  for (unsigned int i = 0; i < res.size(); i++) {
    if (res.at(i).x == x && res.at(i).y == y)
      return true;
  }
  return false;
}

bool Is16By9Resolution(int x, int y) {
  if (x <= 0 || y <= 0) {
    return false;
  }

  int difference = x * 9 - y * 16;
  if (difference < 0) {
    difference = -difference;
  }
  return difference * 100 <= y * 9;
}

GraphicsPage::GraphicsPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData)
    : Gui2Page(windowManager, pageData),
      pageCreatedTime_ms(EnvironmentManager::GetInstance().GetTime_ms()),
      autoAdvanceTriggered(false) {
  Gui2Frame* frame = new Gui2Frame(windowManager, "frame_settings_graphics", 15, 5, 70, 90, true);
  this->AddView(frame);
  frame->Show();

  Gui2Caption* title = new Gui2Caption(windowManager, "caption_settings_graphics", 2, 2, 66, 3.2f,
                                       Localization::GetInstance().Translate("graphics_title"));
  title->SetColor(windowManager->GetStyle()->GetColor(e_DecorationType_Bright2));
  frame->AddView(title);
  title->Show();

#if defined(__ANDROID__)
  std::string hintText = TR("graphics_hint_android");
#elif defined(__APPLE__) && TARGET_OS_IOS
  std::string hintText = TR("graphics_hint_ios");
#elif defined(__EMSCRIPTEN__)
  std::string hintText = TR("graphics_hint_web");
#elif defined(__APPLE__)
  std::string hintText = TR("graphics_hint_macos");
#elif defined(_WIN32)
  std::string hintText = TR("graphics_hint_windows");
#else
  std::string hintText = TR("graphics_hint_linux");
#endif

  int ctxW = 1280;
  int ctxH = 720;
  int ctxBpp = 32;
  GetScene2D()->GetContextSize(ctxW, ctxH, ctxBpp);

  SDL_DisplayID display = SDL_GetPrimaryDisplay();
  const SDL_DisplayMode* desktopMode = display ? SDL_GetDesktopDisplayMode(display) : nullptr;
  const float desktopDensity =
      (desktopMode && desktopMode->pixel_density > 0.0f) ? desktopMode->pixel_density : 1.0f;
  int nativeW = (desktopMode && desktopMode->w > 0)
                    ? static_cast<int>(std::lround(desktopMode->w * desktopDensity))
                    : std::max(640, ctxW);
  int nativeH = (desktopMode && desktopMode->h > 0)
                    ? static_cast<int>(std::lround(desktopMode->h * desktopDensity))
                    : std::max(360, ctxH);
  const int nativeBpp = (desktopMode && SDL_BITSPERPIXEL(desktopMode->format) > 0)
                            ? static_cast<int>(SDL_BITSPERPIXEL(desktopMode->format))
                            : std::max(16, ctxBpp);

#if defined(__EMSCRIPTEN__)
  const int webScreenW = MAIN_THREAD_EM_ASM_INT({
    var dpr = window.devicePixelRatio || 1;
    var sw = Math.round((window.screen && window.screen.width ? window.screen.width : 0) * dpr);
    var sh = Math.round((window.screen && window.screen.height ? window.screen.height : 0) * dpr);
    return Math.max(sw, sh);
  });
  const int webScreenH = MAIN_THREAD_EM_ASM_INT({
    var dpr = window.devicePixelRatio || 1;
    var sw = Math.round((window.screen && window.screen.width ? window.screen.width : 0) * dpr);
    var sh = Math.round((window.screen && window.screen.height ? window.screen.height : 0) * dpr);
    return Math.min(sw, sh);
  });
  const int webViewW = MAIN_THREAD_EM_ASM_INT({
    var dpr = window.devicePixelRatio || 1;
    return Math.round((window.innerWidth || 0) * dpr);
  });
  const int webViewH = MAIN_THREAD_EM_ASM_INT({
    var dpr = window.devicePixelRatio || 1;
    return Math.round((window.innerHeight || 0) * dpr);
  });
  if (webScreenW >= 640 && webScreenH >= 360) {
    nativeW = webScreenW;
    nativeH = webScreenH;
  } else if (webViewW >= 640 && webViewH >= 360) {
    nativeW = std::max(webViewW, webViewH);
    nativeH = std::min(webViewW, webViewH);
  }
  if (nativeW < nativeH) {
    std::swap(nativeW, nativeH);
  }
#elif defined(__ANDROID__) || (defined(__APPLE__) && TARGET_OS_IOS)
  {
    int winCount = 0;
    if (SDL_Window** wins = SDL_GetWindows(&winCount)) {
      if (winCount > 0 && wins[0]) {
        int pxW = 0;
        int pxH = 0;
        if (SDL_GetWindowSizeInPixels(wins[0], &pxW, &pxH) && pxW > 0 && pxH > 0) {
          const int landW = std::max(pxW, pxH);
          const int landH = std::min(pxW, pxH);
          if (landW >= nativeW && landH >= 360) {
            nativeW = landW;
            nativeH = landH;
          }
        }
      }
      SDL_free(wins);
    }
    if (nativeW < nativeH) {
      std::swap(nativeW, nativeH);
    }
  }
#endif

  hintText += " [" + int_to_str(nativeW) + "x" + int_to_str(nativeH) + "]";
  Gui2Caption* hint = new Gui2Caption(windowManager, "caption_settings_graphics_hint", 2, 6, 66,
                                      2.5f, hintText);
  hint->SetColor(windowManager->GetStyle()->GetColor(e_DecorationType_Toggled));
  frame->AddView(hint);
  hint->Show();

#if defined(__ANDROID__) || (defined(__APPLE__) && TARGET_OS_IOS)
  struct ScalePreset {
    float scale;
    const char* key;
    int pct;
  };
#if defined(__ANDROID__)
#ifdef GF_ANDROID_LITE
  const ScalePreset scales[5] = {
      {1.00f, "graphics_scale_native", 100},
      {0.85f, "graphics_scale_balanced", 85},
      {0.70f, "graphics_scale_performance", 70},
      {0.55f, "graphics_scale_battery", 55},
      {0.45f, "graphics_scale_battery", 45},
  };
#else
  const ScalePreset scales[4] = {
      {1.00f, "graphics_scale_native", 100},
      {0.85f, "graphics_scale_balanced", 85},
      {0.75f, "graphics_scale_performance", 75},
      {0.60f, "graphics_scale_battery", 60},
  };
#endif
#else
  const ScalePreset scales[4] = {
      {1.00f, "graphics_scale_retina", 100},
      {0.85f, "graphics_scale_balanced", 85},
      {0.75f, "graphics_scale_performance", 75},
      {0.60f, "graphics_scale_battery", 60},
  };
#endif
  for (const auto& s : scales) {
    Resolution res;
#ifdef GF_ANDROID_LITE
    res.x = std::max(480, (static_cast<int>(std::lround(nativeW * s.scale)) / 2) * 2);
    res.y = std::max(270, (static_cast<int>(std::lround(nativeH * s.scale)) / 2) * 2);
#else
    res.x = std::max(640, (static_cast<int>(std::lround(nativeW * s.scale)) / 2) * 2);
    res.y = std::max(360, (static_cast<int>(std::lround(nativeH * s.scale)) / 2) * 2);
#endif
    res.bpp = nativeBpp;
    res.fullscreen = true;
    res.label = int_to_str(res.x) + " x " + int_to_str(res.y) + " (" + int_to_str(s.pct) +
                "% " + TR(s.key) + ")";
    if (!CheckDuplicate(resolutions, res.x, res.y)) {
      resolutions.push_back(res);
    }
  }
#elif defined(__EMSCRIPTEN__)
  struct WebPreset {
    int w;
    int h;
    const char* tagKey;
  };
  const WebPreset webPresets[11] = {
      {3840, 2160, ""},
      {2560, 1440, ""},
      {2560, 1080, ""},
      {1920, 1080, ""},
      {1600, 900, ""},
      {1440, 900, ""},
      {1366, 768, ""},
      {1280, 720, "graphics_web_recommended"},
      {1024, 576, ""},
      {960, 540, "graphics_web_fast"},
      {854, 480, "graphics_web_fast"},
  };
  for (const auto& wp : webPresets) {
    Resolution res;
    res.x = wp.w;
    res.y = wp.h;
    res.bpp = nativeBpp;
    res.fullscreen = false;
    res.label = int_to_str(res.x) + " x " + int_to_str(res.y);
    if (wp.tagKey[0] != '\0') {
      res.label += " (" + TR(wp.tagKey) + ")";
    }
    if (!CheckDuplicate(resolutions, res.x, res.y)) {
      resolutions.push_back(res);
    }
  }
  if (!CheckDuplicate(resolutions, nativeW, nativeH)) {
    Resolution devRes;
    devRes.x = nativeW;
    devRes.y = nativeH;
    devRes.bpp = nativeBpp;
    devRes.fullscreen = false;
    devRes.label = int_to_str(devRes.x) + " x " + int_to_str(devRes.y);
    resolutions.insert(resolutions.begin(), devRes);
  }
#else
  int modes = 0;
  SDL_DisplayMode** modeList = SDL_GetFullscreenDisplayModes(display, &modes);
  if (modeList) {
    for (int i = 0; i < modes; ++i) {
      if (!modeList[i]) continue;
      const float md =
          (modeList[i]->pixel_density > 0.0f) ? modeList[i]->pixel_density : 1.0f;
      Resolution res;
      res.x = static_cast<int>(std::lround(modeList[i]->w * md));
      res.y = static_cast<int>(std::lround(modeList[i]->h * md));
      res.bpp = SDL_BITSPERPIXEL(modeList[i]->format);
      res.fullscreen = false;
      if (res.x >= 800 && res.y >= 480 && res.x <= nativeW && res.y <= nativeH && res.x >= res.y &&
          !CheckDuplicate(resolutions, res.x, res.y)) {
        resolutions.push_back(res);
      }
    }
    SDL_free(modeList);
  }

  if (!CheckDuplicate(resolutions, nativeW, nativeH)) {
    Resolution nativeRes;
    nativeRes.x = nativeW;
    nativeRes.y = nativeH;
    nativeRes.bpp = nativeBpp;
    nativeRes.fullscreen = false;
    resolutions.push_back(nativeRes);
  }
  if (ctxW >= 800 && ctxH >= 480 && ctxW <= nativeW && ctxH <= nativeH &&
      !CheckDuplicate(resolutions, ctxW, ctxH)) {
    Resolution curRes;
    curRes.x = ctxW;
    curRes.y = ctxH;
    curRes.bpp = ctxBpp;
    curRes.fullscreen = false;
    resolutions.push_back(curRes);
  }

  std::sort(resolutions.begin(), resolutions.end(), [](const Resolution& a, const Resolution& b) {
    const long areaA = static_cast<long>(a.x) * static_cast<long>(a.y);
    const long areaB = static_cast<long>(b.x) * static_cast<long>(b.y);
    if (areaA != areaB)
      return areaA > areaB;
    return a.x > b.x;
  });
  if (resolutions.size() > 10) {
    resolutions.resize(10);
  }

  if (resolutions.empty()) {
    Resolution fallback;
    fallback.x = std::clamp(GetConfiguration()->GetInt("context_x", 1280), 640, nativeW);
    fallback.y = std::clamp(GetConfiguration()->GetInt("context_y", 720), 360, nativeH);
    fallback.bpp = nativeBpp;
    fallback.fullscreen = false;
    resolutions.push_back(fallback);
  }
#endif

  Gui2Grid* grid = new Gui2Grid(windowManager, "grid_settings_graphics_reslist", 2, 10, 66, 75);

  int context_width, context_height, context_bpp;
  GetScene2D()->GetContextSize(context_width, context_height, context_bpp);

  const int cfgResX = GetConfiguration()->GetInt("context_x", context_width);
  const int cfgResY = GetConfiguration()->GetInt("context_y", context_height);
  selectedResolutionIndex = 0;
  long bestAreaDiff = 1000000000L;
  for (int i = 0; i < static_cast<int>(resolutions.size()); ++i) {
    if (resolutions[i].x == cfgResX && resolutions[i].y == cfgResY) {
      selectedResolutionIndex = i;
      break;
    }
    const long dArea = std::labs(
        static_cast<long>(resolutions[i].x) * static_cast<long>(resolutions[i].y) -
        static_cast<long>(cfgResX) * static_cast<long>(cfgResY));
    if (dArea < bestAreaDiff) {
      bestAreaDiff = dArea;
      selectedResolutionIndex = i;
    }
  }

  int row = 0;
  int col = 0;
  auto addOpt = [&](Gui2Button* btn) {
    if (!btn)
      return;
    grid->AddView(btn, row, col);
    col++;
    if (col == 2) {
      col = 0;
      row++;
    }
  };

  resolutionButton =
      new Gui2Button(windowManager, "button_graphics_resolution", 0, 0, 30, 3, "");
  resolutionButton->sig_OnClick.connect([this](...) { OnCycleResolution(); });
  addOpt(resolutionButton);

  displayModeButton =
      new Gui2Button(windowManager, "button_graphics_displaymode", 0, 0, 30, 3, "");
  displayModeButton->sig_OnClick.connect([this](...) { OnToggleDisplayMode(); });
  addOpt(displayModeButton);

  qualityPresetButton =
      new Gui2Button(windowManager, "button_graphics_preset", 0, 0, 30, 3, "");
  qualityPresetButton->sig_OnClick.connect([this](...) { OnCycleQualityPreset(); });
  addOpt(qualityPresetButton);

  fpsCapButton =
      new Gui2Button(windowManager, "button_graphics_fpscap", 0, 0, 30, 3, "");
  fpsCapButton->sig_OnClick.connect([this](...) { OnCycleFpsCap(); });
  addOpt(fpsCapButton);

  fpsCounterButton =
      new Gui2Button(windowManager, "button_graphics_fpscounter", 0, 0, 30, 3, "");
  fpsCounterButton->sig_OnClick.connect([this](...) { OnToggleFpsCounter(); });
  addOpt(fpsCounterButton);

  texFilterButton =
      new Gui2Button(windowManager, "button_graphics_texfilter", 0, 0, 30, 3, "");
  texFilterButton->sig_OnClick.connect([this](...) { OnCycleTextureFiltering(); });
  addOpt(texFilterButton);

  anisotropyButton =
      new Gui2Button(windowManager, "button_graphics_anisotropy", 0, 0, 30, 3, "");
  anisotropyButton->sig_OnClick.connect([this](...) { OnCycleAnisotropy(); });
  addOpt(anisotropyButton);

#if !defined(__ANDROID__) && !(defined(__APPLE__) && TARGET_OS_IOS)
  ssaoQualityButton =
      new Gui2Button(windowManager, "button_graphics_ssao", 0, 0, 30, 3, "");
  ssaoQualityButton->sig_OnClick.connect([this](...) { OnCycleSsaoQuality(); });
  addOpt(ssaoQualityButton);
#endif

  pcfQualityButton =
      new Gui2Button(windowManager, "button_graphics_pcf", 0, 0, 30, 3, "");
  pcfQualityButton->sig_OnClick.connect([this](...) { OnCyclePcfQuality(); });
  addOpt(pcfQualityButton);

  bloomQualityButton =
      new Gui2Button(windowManager, "button_graphics_bloom", 0, 0, 30, 3, "");
  bloomQualityButton->sig_OnClick.connect([this](...) { OnCycleBloomQuality(); });
  addOpt(bloomQualityButton);

#if !defined(__ANDROID__) && !(defined(__APPLE__) && TARGET_OS_IOS)
  fxaaButton =
      new Gui2Button(windowManager, "button_graphics_fxaa", 0, 0, 30, 3, "");
  fxaaButton->sig_OnClick.connect([this](...) { OnToggleFxaa(); });
  addOpt(fxaaButton);
#endif

#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__) && !(defined(__APPLE__) && TARGET_OS_IOS)
  vsyncButton =
      new Gui2Button(windowManager, "button_graphics_vsync", 0, 0, 30, 3, "");
  vsyncButton->sig_OnClick.connect([this](...) { OnToggleVsync(); });
  addOpt(vsyncButton);
#endif

#if !defined(__ANDROID__) && !(defined(__APPLE__) && TARGET_OS_IOS)
  sharpenButton =
      new Gui2Button(windowManager, "button_graphics_sharpen", 0, 0, 30, 3, "");
  sharpenButton->sig_OnClick.connect([this](...) { OnToggleSharpen(); });
  addOpt(sharpenButton);
#endif

#if defined(_WIN32) || (!defined(__APPLE__) && !defined(__ANDROID__) && !defined(__EMSCRIPTEN__))
  colorDepthButton =
      new Gui2Button(windowManager, "button_graphics_bpp", 0, 0, 30, 3, "");
  colorDepthButton->sig_OnClick.connect([this](...) { OnToggleColorDepth(); });
  addOpt(colorDepthButton);
#endif

  gammaButton =
      new Gui2Button(windowManager, "button_graphics_gamma", 0, 0, 30, 3, "");
  gammaButton->sig_OnClick.connect([this](...) { OnCycleGamma(); });
  addOpt(gammaButton);

  pitchToneButton =
      new Gui2Button(windowManager, "button_graphics_pitchtone", 0, 0, 30, 3, "");
  pitchToneButton->sig_OnClick.connect([this](...) { OnCyclePitchTone(); });
  addOpt(pitchToneButton);

  timeOfDayButton =
      new Gui2Button(windowManager, "button_graphics_timeofday", 0, 0, 30, 3, "");
  timeOfDayButton->sig_OnClick.connect([this](...) { OnCycleTimeOfDay(); });
  addOpt(timeOfDayButton);

  weatherButton =
      new Gui2Button(windowManager, "button_graphics_weather", 0, 0, 30, 3, "");
  weatherButton->sig_OnClick.connect([this](...) { OnCycleWeather(); });
  addOpt(weatherButton);

  auto* resCapButton =
      new Gui2Button(windowManager, "button_graphics_rescap", 0, 0, 30, 3, "");
  auto updateResCapLabel = [resCapButton]() {
    if (!resCapButton || !resCapButton->GetCaptionWidget()) return;
    int cap = GetConfiguration()->GetInt("graphics_res_cap", 720);
    std::string label = (cap == 540) ? "540p (Fast)"
                        : (cap == 720) ? "720p (Default)"
                        : (cap == 1080) ? "1080p (HD)"
                        : "Native (Max)";
    resCapButton->GetCaptionWidget()->SetCaption("Resolution Cap: " + label);
  };
  updateResCapLabel();
  resCapButton->sig_OnClick.connect([updateResCapLabel](...) {
    int cap = GetConfiguration()->GetInt("graphics_res_cap", 720);
    int next = (cap == 540) ? 720 : (cap == 720) ? 1080 : (cap == 1080) ? 0 : 540;
    GetConfiguration()->SetInt("graphics_res_cap", next);
    GetConfiguration()->SaveFile(GetConfigFilename());
    updateResCapLabel();
  });
  addOpt(resCapButton);

  if (col != 0) {
    col = 0;
    row++;
  }

  RefreshFilterCaptions();

  resolutionButton->SetFocus();

  grid->SetMaxVisibleRows(18);
  grid->UpdateLayout(0.5);

  frame->AddView(grid);
  FitSettingsFrameToGrid(frame, grid);
  grid->Show();

  // Back sits at the bottom of the fitted panel, centred.
  float frameX, frameY, frameWidth, frameHeight;
  frame->GetPosition(frameX, frameY);
  frame->GetSize(frameWidth, frameHeight);
  frame->SetSize(frameWidth, frameHeight + 5.0f);
  Gui2Button* backButton = new Gui2Button(windowManager, "button_settings_graphics_back", 35,
                                          frameY + frameHeight + 0.5f, 30, 3,
                                          Localization::GetInstance().Translate("action_back"));
  backButton->sig_OnClick.connect([this](...) { GoBack(); });
  this->AddView(backButton);
  backButton->Show();

  this->Show();
}

void GraphicsPage::RefreshFilterCaptions() {
  if (resolutionButton && resolutionButton->GetCaptionWidget() && !resolutions.empty()) {
    const int idx = std::clamp(selectedResolutionIndex, 0, static_cast<int>(resolutions.size()) - 1);
    const Resolution& r = resolutions[idx];
    const std::string resVal = !r.label.empty()
                                   ? r.label
                                   : (int_to_str(r.x) + " x " + int_to_str(r.y));
    resolutionButton->GetCaptionWidget()->SetCaption(TR("graphics_resolution") + ": " + resVal);
  }
  const bool fullscreen = GetConfiguration()->GetBool("context_fullscreen", true);
  if (displayModeButton && displayModeButton->GetCaptionWidget()) {
    displayModeButton->GetCaptionWidget()->SetCaption(pes13::FormatDisplayModeCaption(fullscreen));
  }

  const int filt = GetConfiguration()->GetInt("graphics_texture_filtering", 2);
  const float aniso = static_cast<float>(GetConfiguration()->GetReal("graphics_anisotropy", 8.0f));
  const std::string filtLabel =
      TR("graphics_texture_filtering") + ": " +
      TR(filt >= 2 ? "graphics_filter_trilinear" : "graphics_filter_bilinear");
  int anisoInt = static_cast<int>(std::lround(aniso));
  if (anisoInt < 1)
    anisoInt = 1;
  const std::string anisoLabel = TR("graphics_anisotropy") + ": " + int_to_str(anisoInt) + "x";
  if (texFilterButton && texFilterButton->GetCaptionWidget())
    texFilterButton->GetCaptionWidget()->SetCaption(filtLabel);
  if (anisotropyButton && anisotropyButton->GetCaptionWidget())
    anisotropyButton->GetCaptionWidget()->SetCaption(anisoLabel);

  const int targetFps = ResolveTargetFps(*GetConfiguration());
  const std::string fpsVal = int_to_str(targetFps) + " FPS";
  if (fpsCapButton && fpsCapButton->GetCaptionWidget())
    fpsCapButton->GetCaptionWidget()->SetCaption(TR("graphics_fps_cap") + ": " + fpsVal);

  const bool fpsCounterOn = GetConfiguration()->GetBool("hud_fps_counter", true);
  if (fpsCounterButton && fpsCounterButton->GetCaptionWidget()) {
    fpsCounterButton->GetCaptionWidget()->SetCaption(
        TR("hud_opt_fps_counter") + ": " + TR(fpsCounterOn ? "option_on" : "option_off"));
  }

  const bool ssaoOn = GetConfiguration()->GetBool("graphics_ssao", true);
  const int ssaoSamples = GetConfiguration()->GetInt("graphics_ssao_samples", 12);
  std::string ssaoVal = TR("graphics_level_off");
  if (ssaoOn && ssaoSamples > 0) {
    if (ssaoSamples <= 12)
      ssaoVal = TR("graphics_level_low") + " (12)";
    else if (ssaoSamples <= 16)
      ssaoVal = TR("graphics_level_med") + " (16)";
    else
      ssaoVal = TR("graphics_level_high") + " (32)";
  }
  if (ssaoQualityButton && ssaoQualityButton->GetCaptionWidget())
    ssaoQualityButton->GetCaptionWidget()->SetCaption(TR("graphics_ssao_quality") + ": " + ssaoVal);

  const bool shadowsOn = GetConfiguration()->GetBool("graphics_shadows", true);
  const int pcfSamples = GetConfiguration()->GetInt("graphics_shadow_pcf_samples", 8);
  std::string pcfVal = TR("graphics_level_off");
  if (shadowsOn) {
    pcfVal = (pcfSamples <= 8) ? (TR("graphics_level_low") + " (8)")
                               : (TR("graphics_level_high") + " (16)");
  }
  if (pcfQualityButton && pcfQualityButton->GetCaptionWidget())
    pcfQualityButton->GetCaptionWidget()->SetCaption(TR("graphics_pcf_quality") + ": " + pcfVal);

  const bool bloomOn = GetConfiguration()->GetBool("graphics_bloom", true);
  const int bloomQual = GetConfiguration()->GetInt("graphics_bloom_quality", 1);
  std::string bloomVal = TR("graphics_level_off");
  if (bloomOn && bloomQual > 0) {
    bloomVal = (bloomQual >= 2) ? TR("graphics_level_high") : TR("graphics_level_low");
  }
  if (bloomQualityButton && bloomQualityButton->GetCaptionWidget())
    bloomQualityButton->GetCaptionWidget()->SetCaption(TR("graphics_bloom_quality") + ": " +
                                                        bloomVal);

  const bool vsync = GetConfiguration()->GetBool("graphics_vsync", true);
  if (vsyncButton && vsyncButton->GetCaptionWidget())
    vsyncButton->GetCaptionWidget()->SetCaption(
        TR("graphics_vsync") + ": " + TR(vsync ? "graphics_level_on" : "graphics_level_off"));

  std::string presetStr = TR("graphics_level_med");
  if (!shadowsOn && !ssaoOn && !bloomOn) {
    presetStr = TR("graphics_level_low");
  } else if (ssaoSamples >= 32 && pcfSamples >= 16 && bloomQual >= 2 &&
             GetConfiguration()->GetBool("graphics_sharpen", true)) {
    presetStr = TR("graphics_level_ultra");
  } else if (pcfSamples >= 16 && ssaoSamples >= 16) {
    presetStr = TR("graphics_level_high");
  }
  if (qualityPresetButton && qualityPresetButton->GetCaptionWidget()) {
    qualityPresetButton->GetCaptionWidget()->SetCaption(TR("graphics_quality_preset") + ": " +
                                                        presetStr);
  }

  const int bpp = GetConfiguration()->GetInt("context_bpp", 32);
  if (colorDepthButton && colorDepthButton->GetCaptionWidget()) {
    colorDepthButton->GetCaptionWidget()->SetCaption(TR("graphics_color_depth") + ": " +
                                                     int_to_str(bpp) + "-bit");
  }

  const bool fxaa = GetConfiguration()->GetBool("graphics_fxaa", true);
  if (fxaaButton && fxaaButton->GetCaptionWidget()) {
    fxaaButton->GetCaptionWidget()->SetCaption(
        TR("graphics_fxaa") + ": " + TR(fxaa ? "graphics_level_on" : "graphics_level_off"));
  }

  const bool sharpen = GetConfiguration()->GetBool("graphics_sharpen", true);
  if (sharpenButton && sharpenButton->GetCaptionWidget()) {
    sharpenButton->GetCaptionWidget()->SetCaption(
        TR("graphics_sharpen") + ": " + TR(sharpen ? "graphics_level_on" : "graphics_level_off"));
  }

  const int gammaPct = std::clamp(
      static_cast<int>(std::lround(GetConfiguration()->GetReal("graphics_gamma", 1.0f) * 100.0f)),
      70, 140);
  if (gammaButton && gammaButton->GetCaptionWidget()) {
    gammaButton->GetCaptionWidget()->SetCaption(TR("graphics_gamma") + ": " +
                                                int_to_str(gammaPct) + "%");
  }

  const int pitchPct = std::clamp(
      static_cast<int>(std::lround(
          GetConfiguration()->GetReal("graphics_pitchredtoblueratio", 0.5f) * 100.0f)),
      0, 100);
  if (pitchToneButton && pitchToneButton->GetCaptionWidget()) {
    pitchToneButton->GetCaptionWidget()->SetCaption(TR("graphics_pitch_tone") + ": " +
                                                    int_to_str(pitchPct) + "%");
  }

  const int tod = std::clamp(GetConfiguration()->GetInt("match_timeofday", 0), 0, 2);
  const char* todKey = (tod == 1) ? "match_time_sunset" : ((tod == 2) ? "match_time_night" : "match_time_day");
  if (timeOfDayButton && timeOfDayButton->GetCaptionWidget()) {
    timeOfDayButton->GetCaptionWidget()->SetCaption(TR("match_timeofday") + ": " + TR(todKey));
  }

  const int weather = std::clamp(GetConfiguration()->GetInt("match_weather", 0), 0, 2);
  const char* weatherKey = (weather == 1) ? "match_weather_overcast"
                                          : ((weather == 2) ? "match_weather_rainy" : "match_weather_clear");
  if (weatherButton && weatherButton->GetCaptionWidget()) {
    weatherButton->GetCaptionWidget()->SetCaption(TR("match_weather") + ": " + TR(weatherKey));
  }
}

void GraphicsPage::OnCycleResolution() {
  if (resolutions.empty()) {
    return;
  }
  selectedResolutionIndex =
      (selectedResolutionIndex + 1) % static_cast<int>(resolutions.size());
  const Resolution& chosen = resolutions[selectedResolutionIndex];
  GetConfiguration()->SetInt("context_x", chosen.x);
  GetConfiguration()->SetInt("context_y", chosen.y);
  GetConfiguration()->SaveFile(GetConfigFilename());
  const bool fullscreen = GetConfiguration()->GetBool("context_fullscreen", true);
  const bool vsync = GetConfiguration()->GetBool("graphics_vsync", true);
  pes13::ApplyLiveDisplaySettings(chosen.x, chosen.y, fullscreen, vsync);
  RefreshFilterCaptions();
}

void GraphicsPage::OnToggleDisplayMode() {
  const bool nextFs = !GetConfiguration()->GetBool("context_fullscreen", true);
  GetConfiguration()->SetBool("context_fullscreen", nextFs);
  GetConfiguration()->SaveFile(GetConfigFilename());
  const int curW = GetConfiguration()->GetInt("context_x", 0);
  const int curH = GetConfiguration()->GetInt("context_y", 0);
  const bool vsync = GetConfiguration()->GetBool("graphics_vsync", true);
  pes13::ApplyLiveDisplaySettings(curW, curH, nextFs, vsync);
  RefreshFilterCaptions();
}

void GraphicsPage::ApplyLiveGraphicsSettings() {
  if (auto gameTask = GetGameTask()) {
    std::lock_guard<std::mutex> matchLock(gameTask->matchLifetimeMutex);
    if (Match* m = gameTask->GetMatch()) {
      m->SetMatchEnvironment(m->GetTimeOfDay(), m->GetWeather());
      return;
    }
  }
  if (GetGraphicsSystem() && GetGraphicsSystem()->GetRenderer3D()) {
    AtmosphereParams atmo = GetGraphicsSystem()->GetRenderer3D()->GetAtmosphereParams();
    const bool shadowsOn = GetConfiguration()->GetBool("graphics_shadows", true);
    const int pcfSamples =
        std::clamp(GetConfiguration()->GetInt("graphics_shadow_pcf_samples", 8), 4, 16);
    atmo.shadowsEnabled = shadowsOn ? 1.0f : 0.0f;
    atmo.shadowPcfSamples = pcfSamples;

    const bool ssaoOn = GetConfiguration()->GetBool("graphics_ssao", true);
    const int ssaoSamples =
        std::clamp(GetConfiguration()->GetInt("graphics_ssao_samples", 12), 0, 32);
    atmo.ssaoSampleCount = ssaoOn ? ssaoSamples : 0;
    atmo.ssaoStrength = (ssaoOn && ssaoSamples > 0) ? 0.85f : 0.0f;

    const bool bloomOn = GetConfiguration()->GetBool("graphics_bloom", true);
    const int bloomQual =
        std::clamp(GetConfiguration()->GetInt("graphics_bloom_quality", 1), 0, 2);
    atmo.bloomQuality = bloomOn ? bloomQual : 0;
    atmo.bloomStrength =
        (!bloomOn || bloomQual <= 0) ? 0.0f : ((bloomQual >= 2) ? 0.12f : 0.08f);

    atmo.fxaaEnabled = GetConfiguration()->GetBool("graphics_fxaa", true) ? 1.0f : 0.0f;
    atmo.sharpenStrength = GetConfiguration()->GetBool("graphics_sharpen", true) ? 0.72f : 0.0f;
    GetGraphicsSystem()->GetRenderer3D()->SetAtmosphereParams(atmo);
  }
}

void GraphicsPage::OnCycleFpsCap() {
  const int curFps = ResolveTargetFps(*GetConfiguration());
  const int nextFps = NextTargetFps(curFps);
  const int nextFrameMs = TargetFpsToFrameTimeMs(nextFps);
  GetConfiguration()->SetInt("graphics_target_fps", nextFps);
  GetConfiguration()->SetInt("graphics3d_frametime_ms", nextFrameMs);
  GetConfiguration()->SetInt("graphics_menu_fps_cap", 0);
  GetConfiguration()->SaveFile(GetConfigFilename());
  if (Scheduler* sched = GetScheduler()) {
    sched->SetTaskSequenceTime("graphics", nextFrameMs);
  }
  RefreshFilterCaptions();
}

void GraphicsPage::OnToggleFpsCounter() {
  const bool next = !GetConfiguration()->GetBool("hud_fps_counter", true);
  GetConfiguration()->SetBool("hud_fps_counter", next);
  GetConfiguration()->SaveFile(GetConfigFilename());
#ifdef GF_USE_RMLUI
  RmlUiManager::GetInstance().SetFpsCounterVisible(next);
#endif
  RefreshFilterCaptions();
}

void GraphicsPage::OnCycleMenuFpsCap() {
  GetConfiguration()->SetInt("graphics_menu_fps_cap", 0);
  GetConfiguration()->SaveFile(GetConfigFilename());
  RefreshFilterCaptions();
}

void GraphicsPage::OnCycleSsaoQuality() {
  const bool on = GetConfiguration()->GetBool("graphics_ssao", true);
  const int cur = on ? GetConfiguration()->GetInt("graphics_ssao_samples", 12) : 0;
  int next = 12;
#if defined(__ANDROID__) || (defined(__APPLE__) && TARGET_OS_IOS)
  if (cur <= 0)
    next = 8;
  else if (cur <= 8)
    next = 12;
  else
    next = 0;
#else
  if (cur <= 0)
    next = 12;
  else if (cur <= 12)
    next = 16;
  else if (cur <= 16)
    next = 32;
  else
    next = 0;
#endif
  GetConfiguration()->SetBool("graphics_ssao", next > 0);
  GetConfiguration()->SetInt("graphics_ssao_samples", next > 0 ? next : 12);
  GetConfiguration()->SaveFile(GetConfigFilename());
  ApplyLiveGraphicsSettings();
  RefreshFilterCaptions();
}

void GraphicsPage::OnCyclePcfQuality() {
  const bool on = GetConfiguration()->GetBool("graphics_shadows", true);
  const int cur = on ? GetConfiguration()->GetInt("graphics_shadow_pcf_samples", 8) : 0;
  int next = 8;
#if defined(__ANDROID__) || (defined(__APPLE__) && TARGET_OS_IOS)
  if (cur <= 0)
    next = 4;
  else if (cur <= 4)
    next = 8;
  else
    next = 0;
#else
  if (cur <= 0)
    next = 8;
  else if (cur <= 8)
    next = 16;
  else
    next = 0;
#endif
  GetConfiguration()->SetBool("graphics_shadows", next > 0);
  GetConfiguration()->SetInt("graphics_shadow_pcf_samples", next > 0 ? next : 8);
  GetConfiguration()->SaveFile(GetConfigFilename());
  ApplyLiveGraphicsSettings();
  RefreshFilterCaptions();
}

void GraphicsPage::OnCycleBloomQuality() {
  const bool on = GetConfiguration()->GetBool("graphics_bloom", true);
  const int cur = on ? GetConfiguration()->GetInt("graphics_bloom_quality", 1) : 0;
#if defined(__ANDROID__) || (defined(__APPLE__) && TARGET_OS_IOS)
  const int next = (cur + 1) % 2;
#else
  const int next = (cur + 1) % 3;
#endif
  GetConfiguration()->SetBool("graphics_bloom", next > 0);
  GetConfiguration()->SetInt("graphics_bloom_quality", next);
  GetConfiguration()->SaveFile(GetConfigFilename());
  ApplyLiveGraphicsSettings();
  RefreshFilterCaptions();
}

void GraphicsPage::OnToggleVsync() {
  const bool next = !GetConfiguration()->GetBool("graphics_vsync", true);
  GetConfiguration()->SetBool("graphics_vsync", next);
  GetConfiguration()->SaveFile(GetConfigFilename());
  const int curW = GetConfiguration()->GetInt("context_x", 0);
  const int curH = GetConfiguration()->GetInt("context_y", 0);
  const bool fullscreen = GetConfiguration()->GetBool("context_fullscreen", true);
  pes13::ApplyLiveDisplaySettings(curW, curH, fullscreen, next);
  RefreshFilterCaptions();
}

void GraphicsPage::OnCycleQualityPreset() {
  const bool shadowsOn = GetConfiguration()->GetBool("graphics_shadows", true);
  const int pcfSamples = GetConfiguration()->GetInt("graphics_shadow_pcf_samples", 8);
  const int ssaoSamples = GetConfiguration()->GetBool("graphics_ssao", true)
                              ? GetConfiguration()->GetInt("graphics_ssao_samples", 12)
                              : 0;
  const int bloomQual = GetConfiguration()->GetBool("graphics_bloom", true)
                            ? GetConfiguration()->GetInt("graphics_bloom_quality", 1)
                            : 0;
  int cur = 1;
  if (!shadowsOn && ssaoSamples <= 0 && bloomQual <= 0) {
    cur = 0;
  } else if (ssaoSamples >= 32 && pcfSamples >= 16 && bloomQual >= 2 &&
             GetConfiguration()->GetBool("graphics_sharpen", true)) {
    cur = 3;
  } else if (pcfSamples >= 16 && ssaoSamples >= 16) {
    cur = 2;
  }
#if defined(__ANDROID__) || (defined(__APPLE__) && TARGET_OS_IOS)
  const int level = (cur + 1) % 3;
#else
  const int level = (cur + 1) % 4;
#endif
  float maxAniso = 8.0f;
  if (GetGraphicsSystem() && GetGraphicsSystem()->GetRenderer3D()) {
    maxAniso = GetGraphicsSystem()->GetRenderer3D()->GetMaxSupportedAnisotropy();
  }
  static const int kSsaoVals[4] = {0, 12, 16, 32};
  static const float kAnisoVals[4] = {1.0f, 4.0f, 8.0f, 16.0f};
  GetConfiguration()->SetBool("graphics_shadows", level > 0);
  GetConfiguration()->SetInt("graphics_shadow_pcf_samples", level >= 2 ? 16 : 8);
  GetConfiguration()->SetBool("graphics_ssao", level > 0);
  GetConfiguration()->SetInt("graphics_ssao_samples", level > 0 ? kSsaoVals[level] : 12);
  GetConfiguration()->SetBool("graphics_bloom", level > 0);
  GetConfiguration()->SetInt("graphics_bloom_quality", level == 0 ? 0 : (level <= 2 ? 1 : 2));
  GetConfiguration()->SetBool("graphics_fxaa", level >= 1);
  GetConfiguration()->SetBool("graphics_sharpen", level >= 3);
  const int texFilt = (level >= 1) ? 2 : 1;
  const float aniso = std::min(kAnisoVals[level], maxAniso);
  GetConfiguration()->SetInt("graphics_texture_filtering", texFilt);
  GetConfiguration()->Set("graphics_anisotropy", aniso);
  if (level >= 2) {
    GetConfiguration()->SetBool("graphics_vsync", true);
  }
  GetConfiguration()->SaveFile(GetConfigFilename());
  if (GetGraphicsSystem() && GetGraphicsSystem()->GetRenderer3D()) {
    GetGraphicsSystem()->GetRenderer3D()->messageQueue.PushMessage(
        new Renderer3DMessage_SetTextureFiltering(texFilt, aniso));
  }
  ApplyLiveGraphicsSettings();
  RefreshFilterCaptions();
}

void GraphicsPage::OnToggleColorDepth() {
#if defined(__ANDROID__) || defined(__EMSCRIPTEN__) || (defined(__APPLE__) && TARGET_OS_IOS)
  GetConfiguration()->SetInt("context_bpp", 32);
#else
  const int cur = GetConfiguration()->GetInt("context_bpp", 32);
  GetConfiguration()->SetInt("context_bpp", (cur == 16) ? 32 : 16);
#endif
  GetConfiguration()->SaveFile(GetConfigFilename());
  RefreshFilterCaptions();
}

void GraphicsPage::OnToggleFxaa() {
  const bool next = !GetConfiguration()->GetBool("graphics_fxaa", true);
  GetConfiguration()->SetBool("graphics_fxaa", next);
  GetConfiguration()->SaveFile(GetConfigFilename());
  ApplyLiveGraphicsSettings();
  RefreshFilterCaptions();
}

void GraphicsPage::OnToggleSharpen() {
  const bool next = !GetConfiguration()->GetBool("graphics_sharpen", true);
  GetConfiguration()->SetBool("graphics_sharpen", next);
  GetConfiguration()->SaveFile(GetConfigFilename());
  ApplyLiveGraphicsSettings();
  RefreshFilterCaptions();
}

void GraphicsPage::OnCycleGamma() {
  const int curPct = static_cast<int>(
      std::lround(GetConfiguration()->GetReal("graphics_gamma", 1.0f) * 100.0f));
  int nextPct = ((curPct / 10) * 10) + 10;
  if (nextPct > 140 || nextPct < 70) {
    nextPct = 70;
  }
  GetConfiguration()->Set("graphics_gamma", static_cast<float>(nextPct) / 100.0f);
  GetConfiguration()->SaveFile(GetConfigFilename());
  ApplyLiveGraphicsSettings();
  RefreshFilterCaptions();
}

void GraphicsPage::OnCyclePitchTone() {
  const int curPct = static_cast<int>(
      std::lround(GetConfiguration()->GetReal("graphics_pitchredtoblueratio", 0.5f) * 100.0f));
  int nextPct = ((curPct / 10) * 10) + 10;
  if (nextPct > 100) {
    nextPct = 0;
  }
  GetConfiguration()->Set("graphics_pitchredtoblueratio", static_cast<float>(nextPct) / 100.0f);
  GetConfiguration()->SaveFile(GetConfigFilename());
  ApplyLiveGraphicsSettings();
  RefreshFilterCaptions();
}

void GraphicsPage::OnCycleTimeOfDay() {
  const int next = (std::clamp(GetConfiguration()->GetInt("match_timeofday", 0), 0, 2) + 1) % 3;
  GetConfiguration()->SetInt("match_timeofday", next);
  GetConfiguration()->SaveFile(GetConfigFilename());
  if (auto gameTask = GetGameTask()) {
    std::lock_guard<std::mutex> matchLock(gameTask->matchLifetimeMutex);
    if (Match* m = gameTask->GetMatch()) {
      m->SetMatchEnvironment(next, m->GetWeather());
    }
  }
  RefreshFilterCaptions();
}

void GraphicsPage::OnCycleWeather() {
  const int next = (std::clamp(GetConfiguration()->GetInt("match_weather", 0), 0, 2) + 1) % 3;
  GetConfiguration()->SetInt("match_weather", next);
  GetConfiguration()->SaveFile(GetConfigFilename());
  if (auto gameTask = GetGameTask()) {
    std::lock_guard<std::mutex> matchLock(gameTask->matchLifetimeMutex);
    if (Match* m = gameTask->GetMatch()) {
      m->SetMatchEnvironment(m->GetTimeOfDay(), next);
    }
  }
  RefreshFilterCaptions();
}

void GraphicsPage::OnCycleTextureFiltering() {
  const int cur = GetConfiguration()->GetInt("graphics_texture_filtering", 2);
  const int next = (cur >= 2) ? 1 : 2;
  const float aniso = static_cast<float>(GetConfiguration()->GetReal("graphics_anisotropy", 8.0f));
  GetConfiguration()->SetInt("graphics_texture_filtering", next);
  GetConfiguration()->SaveFile(GetConfigFilename());
  if (GetGraphicsSystem() && GetGraphicsSystem()->GetRenderer3D()) {
    GetGraphicsSystem()->GetRenderer3D()->messageQueue.PushMessage(
        new Renderer3DMessage_SetTextureFiltering(next, aniso));
  }
  RefreshFilterCaptions();
}

void GraphicsPage::OnCycleAnisotropy() {
  float maxSupported = 16.0f;
  if (GetGraphicsSystem() && GetGraphicsSystem()->GetRenderer3D()) {
    maxSupported = GetGraphicsSystem()->GetRenderer3D()->GetMaxSupportedAnisotropy();
  }
#if defined(__ANDROID__) || (defined(__APPLE__) && TARGET_OS_IOS)
  maxSupported = std::min(maxSupported, 8.0f);
#endif
  static const int kLevels[] = {1, 2, 4, 8, 16};
  int validCount = 0;
  for (int i = 0; i < 5; ++i) {
    if (static_cast<float>(kLevels[i]) <= maxSupported + 0.1f) {
      validCount = i + 1;
    }
  }
  validCount = std::max(1, validCount);
  const int cur = static_cast<int>(
      std::lround(GetConfiguration()->GetReal("graphics_anisotropy", 8.0f)));
  int next = 1;
  for (int i = 0; i < validCount; ++i) {
    if (cur < kLevels[i]) {
      next = kLevels[i];
      break;
    }
    if (cur == kLevels[i]) {
      next = kLevels[(i + 1) % validCount];
      break;
    }
  }
  const int filt = GetConfiguration()->GetInt("graphics_texture_filtering", 2);
  GetConfiguration()->Set("graphics_anisotropy", static_cast<float>(next));
  GetConfiguration()->SaveFile(GetConfigFilename());
  if (GetGraphicsSystem() && GetGraphicsSystem()->GetRenderer3D()) {
    GetGraphicsSystem()->GetRenderer3D()->messageQueue.PushMessage(
        new Renderer3DMessage_SetTextureFiltering(filt, static_cast<float>(next)));
  }
  RefreshFilterCaptions();
}

GraphicsPage::~GraphicsPage() {}

void GraphicsPage::Process() {
  Gui2Page::Process();

  if (pes13::PollGui2Buttons(this, windowManager, buttonMouse)) {
    return;
  }

  if (!autoAdvanceTriggered && MenuSmokeSettingsEnabled() &&
      MenuSmokeSettingsRoute() == "graphics" &&
      EnvironmentManager::GetInstance().GetTime_ms() >=
          pageCreatedTime_ms + kMenuSmokeSettingsQuitDelay_ms) {
    autoAdvanceTriggered = true;
    printf("[menu-smoke] Settings Graphics page reached successfully\n");
    GetMenuTask()->QuitGame();
  }
}

void GraphicsPage::SetResolution(int resIndex) {
  if (resIndex < 0 || resIndex >= static_cast<int>(resolutions.size())) {
    return;
  }
  selectedResolutionIndex = resIndex;
  const Resolution chosen = resolutions.at(resIndex);
  GetConfiguration()->SetBool("context_fullscreen", chosen.fullscreen);
  GetConfiguration()->SetInt("context_x", chosen.x);
  GetConfiguration()->SetInt("context_y", chosen.y);
  GetConfiguration()->SaveFile(GetConfigFilename());

  const bool vsync = GetConfiguration()->GetBool("graphics_vsync", true);
  pes13::ApplyLiveDisplaySettings(chosen.x, chosen.y, chosen.fullscreen, vsync);
  RefreshFilterCaptions();
}

// AUDIO MENU (PES 2013 HD Ses Ayarları — matches Screenshot 3)

AudioPage::AudioPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData)
    : Gui2Page(windowManager, pageData),
      pageCreatedTime_ms(EnvironmentManager::GetInstance().GetTime_ms()),
      autoAdvanceTriggered(false) {
  isSelectable = true;
  canvas = new Gui2Image(windowManager, "image_pes13_audio", 0, 0, 100, 100);
  this->AddView(canvas);
  canvas->Show();
  this->SetFocus();
  this->Show();
  RenderCanvas();
}

AudioPage::~AudioPage() {}

void AudioPage::RenderCanvas() {
  needsRedraw = false;
  const unsigned long now_ms = EnvironmentManager::GetInstance().GetTime_ms();
  lastEqTick_ms = now_ms;
  TTF_Font* font = windowManager->GetStyle()->GetFont(e_TextType_Default);
  std::string trackTitle = "Rio Stadium Groove";
  if (GetGameTask() && GetGameTask()->GetMenuScene()) {
    trackTitle = GetGameTask()->GetMenuScene()->GetCurrentTrackTitle();
  }

  const std::string lang = GetConfiguration()->Get("audio_commentary_lang", "en");
  const bool commOn = (lang != "off" && lang != "none" && lang != "0");
  const float commVol = clamp(GetConfiguration()->GetReal("audio_commentary_volume", 1.0f), 0.0f, 1.5f);
  const float masterVol = clamp(GetConfiguration()->GetReal("audio_volume", 0.5f), 0.0f, 1.0f);
  const bool chantsOn = GetConfiguration()->GetBool("audio_chants_enabled", true);
  const bool menuBgmOn = GetConfiguration()->GetBool("audio_menu_music", true);

  std::string langLabel = commOn ? TR("audio_lang_en") : TR("option_off");

  std::vector<pes13::SettingsRowItem> rows = {
      {TR("audio_comm_toggle"), commOn ? TR("option_on") : TR("option_off"),
       TR("audio_tip_comm_toggle"), 0, 0, true, true},
      {TR("audio_comm_volume"), "", TR("audio_tip_comm_volume"), 12,
       std::clamp(static_cast<int>(std::lround((commVol / 1.5f) * 12.0f)), 0, 12), false, commOn},
      {TR("audio_crowd_volume"), "", TR("audio_tip_crowd_volume"), 12,
       std::clamp(static_cast<int>(std::lround(masterVol * 12.0f)), 0, 12), false, true},
      {TR("audio_bgm_toggle"), menuBgmOn ? TR("option_on") : TR("option_off"),
       TR("audio_tip_bgm"), 0, 0, true, true},
      {TR("audio_chants_toggle"), chantsOn ? TR("option_on") : TR("option_off"),
       TR("audio_tip_chants"), 0, 0, true, true},
      {TR("audio_comm_lang"), langLabel, TR("audio_tip_comm_lang"), 0, 0, true, true},
  };

  pes13::DrawOnImage(canvas, [&](SDL_Surface* dst) {
    pes13::DrawSettingsScreen(dst, font, TR("audio_title"), rows, selectedRow, hoveredRow,
                              trackTitle, now_ms, hoveredMusicPill, musicPillHitPx, rowHits,
                              TR("action_ok"), TR("action_back"));
  });
}

void AudioPage::AdjustRow(int row, int delta) {
  windowManager->PlayHoverSound();
  switch (row) {
    case 0: {
      const std::string lang = GetConfiguration()->Get("audio_commentary_lang", "en");
      const bool commOn = (lang != "off" && lang != "none" && lang != "0");
      GetConfiguration()->Set("audio_commentary_lang", commOn ? "off" : "en");
      break;
    }
    case 1: {
      float v = clamp(GetConfiguration()->GetReal("audio_commentary_volume", 1.0f), 0.0f, 1.5f);
      v = clamp(v + delta * 0.125f, 0.0f, 1.5f);
      GetConfiguration()->Set("audio_commentary_volume", v);
      break;
    }
    case 2: {
      float v = clamp(GetConfiguration()->GetReal("audio_volume", 0.5f), 0.0f, 1.0f);
      v = clamp(v + delta * (1.0f / 12.0f), 0.0f, 1.0f);
      GetConfiguration()->Set("audio_volume", v);
      break;
    }
    case 3: {
      const bool cur = GetConfiguration()->GetBool("audio_menu_music", true);
      GetConfiguration()->SetBool("audio_menu_music", !cur);
      break;
    }
    case 4: {
      const bool cur = GetConfiguration()->GetBool("audio_chants_enabled", true);
      GetConfiguration()->SetBool("audio_chants_enabled", !cur);
      break;
    }
    case 5: {
      const std::string cur = GetConfiguration()->Get("audio_commentary_lang", "en");
      const bool commOn = (cur != "off" && cur != "none" && cur != "0");
      GetConfiguration()->Set("audio_commentary_lang", commOn ? "off" : "en");
      break;
    }
    default:
      break;
  }
  needsRedraw = true;
}

void AudioPage::Process() {
  Gui2Page::Process();

  if (!autoAdvanceTriggered && MenuSmokeSettingsEnabled() && MenuSmokeSettingsRoute() == "audio" &&
      EnvironmentManager::GetInstance().GetTime_ms() >=
          pageCreatedTime_ms + kMenuSmokeSettingsQuitDelay_ms) {
    autoAdvanceTriggered = true;
    printf("[menu-smoke] Settings Audio page reached successfully\n");
    GetMenuTask()->QuitGame();
  }

  const unsigned long now_ms = EnvironmentManager::GetInstance().GetTime_ms();
  const pes13::MouseState mouse = pes13::PollMouse(windowManager, prevMouseDown);
  float rawX = 0.0f, rawY = 0.0f;
  SDL_GetMouseState(&rawX, &rawY);
  const int mx = static_cast<int>(rawX);
  const int my = static_cast<int>(rawY);
  const bool mouseMoved = (mx != prevMouseX || my != prevMouseY);
  prevMouseX = mx;
  prevMouseY = my;

  const bool nowHoverMusic = pes13::HitRect(mouse, 3.2f, 3.2f, 25.5f, 5.0f);
  if (nowHoverMusic != hoveredMusicPill) {
    hoveredMusicPill = nowHoverMusic;
    needsRedraw = true;
  }
  if (mouse.clicked && nowHoverMusic) {
    windowManager->PlayClickSound();
    if (GetGameTask() && GetGameTask()->GetMenuScene())
      GetGameTask()->GetMenuScene()->NextTrack();
    needsRedraw = true;
    return;
  }

  int nowHover = -1;
  if (mouse.inBounds) {
    for (const auto& rh : rowHits) {
      if (pes13::HitRect(mouse, rh.x, rh.y, rh.w, rh.h)) {
        nowHover = rh.index;
        break;
      }
    }
  }
  if (mouseMoved && nowHover != hoveredRow) {
    hoveredRow = nowHover;
    if (nowHover >= 0 && nowHover != selectedRow) {
      selectedRow = nowHover;
      windowManager->PlayHoverSound();
    }
    needsRedraw = true;
  }
  if (mouse.clicked && nowHover >= 0) {
    selectedRow = nowHover;
    const int delta = (mouse.x < 71.5f) ? -1 : 1;
    AdjustRow(selectedRow, (nowHover == 0 || nowHover >= 3) ? 1 : delta);
    return;
  }

  if (needsRedraw || now_ms >= lastEqTick_ms + 180) {
    RenderCanvas();
  }
}

void AudioPage::ProcessWindowingEvent(WindowingEvent* event) {
  constexpr int kRows = 6;
  const Vector3 dir = event->GetDirection();
  if (fabs(dir.coords[1]) > 0.5f) {
    const int d = (dir.coords[1] > 0.0f) ? 1 : -1;
    selectedRow = ((selectedRow + d) % kRows + kRows) % kRows;
    windowManager->PlayHoverSound();
    needsRedraw = true;
    event->Accept();
    return;
  }
  if (fabs(dir.coords[0]) > 0.5f) {
    AdjustRow(selectedRow, (dir.coords[0] > 0.0f) ? 1 : -1);
    event->Accept();
    return;
  }
  if (event->IsActivate()) {
    AdjustRow(selectedRow, 1);
    event->Accept();
    return;
  }
  if (event->IsEscape()) {
    GoBack();
    event->Accept();
    return;
  }
  Gui2Page::ProcessWindowingEvent(event);
}

void AudioPage::ProcessKeyboardEvent(KeyboardEvent* event) {
  constexpr int kRows = 6;
  if (event->GetKeyOnce(SDLK_UP)) {
    selectedRow = ((selectedRow - 1) % kRows + kRows) % kRows;
    windowManager->PlayHoverSound();
    needsRedraw = true;
    event->Accept();
    return;
  }
  if (event->GetKeyOnce(SDLK_DOWN)) {
    selectedRow = (selectedRow + 1) % kRows;
    windowManager->PlayHoverSound();
    needsRedraw = true;
    event->Accept();
    return;
  }
  if (event->GetKeyOnce(SDLK_LEFT)) {
    AdjustRow(selectedRow, -1);
    event->Accept();
    return;
  }
  if (event->GetKeyOnce(SDLK_RIGHT) || event->GetKeyOnce(SDLK_RETURN) ||
      event->GetKeyOnce(SDLK_KP_ENTER)) {
    AdjustRow(selectedRow, 1);
    event->Accept();
    return;
  }
  event->Ignore();
}

void AudioPage::Exit() {
  GetConfiguration()->SaveFile(GetConfigFilename());
  Gui2Page::Exit();
}

// GAME SPEED MENU (Oyun Hızı Ayarları -2 .. +2 — matches Screenshot 1)

GameSpeedPage::GameSpeedPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData)
    : Gui2Page(windowManager, pageData) {
  isSelectable = true;
  gameSpeed = clamp(GetConfiguration()->GetInt("match_game_speed", 0), -2, 2);
  canvas = new Gui2Image(windowManager, "image_pes13_gamespeed", 0, 0, 100, 100);
  this->AddView(canvas);
  canvas->Show();
  this->SetFocus();
  this->Show();
  RenderCanvas();
}

GameSpeedPage::~GameSpeedPage() {}

void GameSpeedPage::RenderCanvas() {
  needsRedraw = false;
  const unsigned long now_ms = EnvironmentManager::GetInstance().GetTime_ms();
  lastEqTick_ms = now_ms;
  TTF_Font* font = windowManager->GetStyle()->GetFont(e_TextType_Default);
  std::string trackTitle = "Rio Stadium Groove";
  if (GetGameTask() && GetGameTask()->GetMenuScene()) {
    trackTitle = GetGameTask()->GetMenuScene()->GetCurrentTrackTitle();
  }
  const std::string valStr =
      (gameSpeed > 0) ? ("+" + std::to_string(gameSpeed)) : std::to_string(gameSpeed);
  std::vector<pes13::SettingsRowItem> rows = {
      {TR("gamespeed_row_label"), valStr, TR("gamespeed_tip"), 0, 0, true, true},
  };
  pes13::DrawOnImage(canvas, [&](SDL_Surface* dst) {
    pes13::DrawSettingsScreen(dst, font, TR("gamespeed_title"), rows, 0, 0, trackTitle, now_ms,
                              hoveredMusicPill, musicPillHitPx, rowHits, TR("action_confirm"),
                              TR("action_back"));
  });
}

void GameSpeedPage::AdjustSpeed(int delta) {
  auto& onlineSess = online::OnlineSession::GetInstance();
  if (onlineSess.IsInOnlineMatch() && !onlineSess.IsHost()) {
    windowManager->PlayHoverSound();
    return;
  }
  gameSpeed = clamp(gameSpeed + delta, -2, 2);
  GetConfiguration()->SetInt("match_game_speed", gameSpeed);
  GetConfiguration()->SaveFile(GetConfigFilename());
  if (GetScheduler() && GetGameTask() && GetGameTask()->GetMatch()) {
    GetScheduler()->SetTaskSequenceTime("game", clamp(10 - gameSpeed, 8, 12));
  }
  windowManager->PlayHoverSound();
  needsRedraw = true;
}

void GameSpeedPage::Process() {
  Gui2Page::Process();
  const unsigned long now_ms = EnvironmentManager::GetInstance().GetTime_ms();
  const pes13::MouseState mouse = pes13::PollMouse(windowManager, prevMouseDown);
  const bool nowHoverMusic = pes13::HitRect(mouse, 3.2f, 3.2f, 25.5f, 5.0f);
  if (nowHoverMusic != hoveredMusicPill) {
    hoveredMusicPill = nowHoverMusic;
    needsRedraw = true;
  }
  if (mouse.clicked && nowHoverMusic) {
    windowManager->PlayClickSound();
    if (GetGameTask() && GetGameTask()->GetMenuScene())
      GetGameTask()->GetMenuScene()->NextTrack();
    needsRedraw = true;
    return;
  }
  if (mouse.clicked && !rowHits.empty() &&
      pes13::HitRect(mouse, rowHits[0].x, rowHits[0].y, rowHits[0].w, rowHits[0].h)) {
    AdjustSpeed((mouse.x < 71.5f) ? -1 : 1);
    return;
  }
  if (needsRedraw || now_ms >= lastEqTick_ms + 180) {
    RenderCanvas();
  }
}

void GameSpeedPage::ProcessWindowingEvent(WindowingEvent* event) {
  const Vector3 dir = event->GetDirection();
  if (fabs(dir.coords[0]) > 0.5f) {
    AdjustSpeed((dir.coords[0] > 0.0f) ? 1 : -1);
    event->Accept();
    return;
  }
  if (event->IsActivate() || event->IsEscape()) {
    GoBack();
    event->Accept();
    return;
  }
  Gui2Page::ProcessWindowingEvent(event);
}

void GameSpeedPage::ProcessKeyboardEvent(KeyboardEvent* event) {
  if (event->GetKeyOnce(SDLK_LEFT)) {
    AdjustSpeed(-1);
    event->Accept();
    return;
  }
  if (event->GetKeyOnce(SDLK_RIGHT)) {
    AdjustSpeed(1);
    event->Accept();
    return;
  }
  if (event->GetKeyOnce(SDLK_RETURN) || event->GetKeyOnce(SDLK_KP_ENTER)) {
    GoBack();
    event->Accept();
    return;
  }
  event->Ignore();
}

// MATCH SCREEN SETTINGS (Maç Ekranı Ayarları — matches Screenshot 5)

MatchScreenPage::MatchScreenPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData)
    : Gui2Page(windowManager, pageData) {
  isSelectable = true;
  canvas = new Gui2Image(windowManager, "image_pes13_matchscreen", 0, 0, 100, 100);
  this->AddView(canvas);
  canvas->Show();
  this->SetFocus();
  this->Show();
  RenderCanvas();
}

MatchScreenPage::~MatchScreenPage() {}

void MatchScreenPage::RenderCanvas() {
  needsRedraw = false;
  const unsigned long now_ms = EnvironmentManager::GetInstance().GetTime_ms();
  lastEqTick_ms = now_ms;
  TTF_Font* font = windowManager->GetStyle()->GetFont(e_TextType_Default);
  std::string trackTitle = "Rio Stadium Groove";
  if (GetGameTask() && GetGameTask()->GetMenuScene()) {
    trackTitle = GetGameTask()->GetMenuScene()->GetCurrentTrackTitle();
  }

  const int radarMode = clamp(GetConfiguration()->GetInt("hud_radar_mode", 0), 0, 2);
  const std::string radarStr =
      (radarMode == 1) ? TR("hud_radar_top")
                       : ((radarMode == 2) ? TR("option_off") : TR("hud_radar_bottom"));
  const bool powerOn = GetConfiguration()->GetBool("hud_powerbar", true);
  const bool staminaOn = GetConfiguration()->GetBool("hud_stamina", true);
  const bool scoreOn = GetConfiguration()->GetBool("hud_scoreboard", true);
  const bool nameOn = GetConfiguration()->GetBool("hud_player_name", true);
  const bool choreoOn = GetConfiguration()->GetBool("match_choreo_enabled", true);
  const bool coloredNetsOn = GetConfiguration()->GetBool("match_colored_nets", true);
  const bool fpsCounterOn = GetConfiguration()->GetBool("hud_fps_counter", true);

  std::vector<pes13::SettingsRowItem> rows = {
      {TR("hud_opt_radar"), radarStr, TR("hud_tip_radar"), 0, 0, true, true},
      {TR("hud_opt_power"), TR(powerOn ? "option_on" : "option_off"), TR("hud_tip_power"), 0, 0, true,
       true},
      {TR("hud_opt_stamina"), TR(staminaOn ? "option_on" : "option_off"), TR("hud_tip_stamina"), 0,
       0, true, true},
      {TR("hud_opt_scoreboard"), TR(scoreOn ? "option_on" : "option_off"), TR("hud_tip_scoreboard"),
       0, 0, true, true},
      {TR("hud_opt_player_name"), TR(nameOn ? "option_on" : "option_off"),
       TR("hud_tip_player_name"), 0, 0, true, true},
      {TR("hud_opt_choreo"), TR(choreoOn ? "option_on" : "option_off"), TR("hud_tip_choreo"), 0, 0,
       true, true},
      {TR("hud_opt_colored_nets"), TR(coloredNetsOn ? "option_on" : "option_off"),
       TR("hud_tip_colored_nets"), 0, 0, true, true},
      {TR("hud_opt_fps_counter"), TR(fpsCounterOn ? "option_on" : "option_off"),
       TR("hud_tip_fps_counter"), 0, 0, true, true},
  };

  pes13::DrawOnImage(canvas, [&](SDL_Surface* dst) {
    pes13::DrawSettingsScreen(dst, font, TR("settings_match_screen"), rows, selectedRow, hoveredRow,
                              trackTitle, now_ms, hoveredMusicPill, musicPillHitPx, rowHits,
                              TR("action_confirm"), TR("action_back"));
  });
}

void MatchScreenPage::AdjustRow(int row, int delta) {
  windowManager->PlayHoverSound();
  switch (row) {
    case 0: {
      int r = clamp(GetConfiguration()->GetInt("hud_radar_mode", 0), 0, 2);
      r = ((r + delta) % 3 + 3) % 3;
      GetConfiguration()->SetInt("hud_radar_mode", r);
      break;
    }
    case 1:
      GetConfiguration()->SetBool("hud_powerbar", !GetConfiguration()->GetBool("hud_powerbar", true));
      break;
    case 2:
      GetConfiguration()->SetBool("hud_stamina", !GetConfiguration()->GetBool("hud_stamina", true));
      break;
    case 3:
      GetConfiguration()->SetBool("hud_scoreboard",
                                  !GetConfiguration()->GetBool("hud_scoreboard", true));
      break;
    case 4:
      GetConfiguration()->SetBool("hud_player_name",
                                  !GetConfiguration()->GetBool("hud_player_name", true));
      break;
    case 5:
      GetConfiguration()->SetBool("match_choreo_enabled",
                                  !GetConfiguration()->GetBool("match_choreo_enabled", true));
      break;
    case 6:
      GetConfiguration()->SetBool("match_colored_nets",
                                  !GetConfiguration()->GetBool("match_colored_nets", true));
      break;
    case 7: {
      const bool next = !GetConfiguration()->GetBool("hud_fps_counter", true);
      GetConfiguration()->SetBool("hud_fps_counter", next);
#ifdef GF_USE_RMLUI
      RmlUiManager::GetInstance().SetFpsCounterVisible(next);
#endif
      break;
    }
    default:
      break;
  }
  GetConfiguration()->SaveFile(GetConfigFilename());
  needsRedraw = true;
}

void MatchScreenPage::Process() {
  Gui2Page::Process();
  const unsigned long now_ms = EnvironmentManager::GetInstance().GetTime_ms();
  const pes13::MouseState mouse = pes13::PollMouse(windowManager, prevMouseDown);
  float rawX = 0.0f, rawY = 0.0f;
  SDL_GetMouseState(&rawX, &rawY);
  const int mx = static_cast<int>(rawX);
  const int my = static_cast<int>(rawY);
  const bool mouseMoved = (mx != prevMouseX || my != prevMouseY);
  prevMouseX = mx;
  prevMouseY = my;

  const bool nowHoverMusic = pes13::HitRect(mouse, 3.2f, 3.2f, 25.5f, 5.0f);
  if (nowHoverMusic != hoveredMusicPill) {
    hoveredMusicPill = nowHoverMusic;
    needsRedraw = true;
  }
  if (mouse.clicked && nowHoverMusic) {
    windowManager->PlayClickSound();
    if (GetGameTask() && GetGameTask()->GetMenuScene())
      GetGameTask()->GetMenuScene()->NextTrack();
    needsRedraw = true;
    return;
  }

  int nowHover = -1;
  if (mouse.inBounds) {
    for (const auto& rh : rowHits) {
      if (pes13::HitRect(mouse, rh.x, rh.y, rh.w, rh.h)) {
        nowHover = rh.index;
        break;
      }
    }
  }
  if (mouseMoved && nowHover != hoveredRow) {
    hoveredRow = nowHover;
    if (nowHover >= 0 && nowHover != selectedRow) {
      selectedRow = nowHover;
      windowManager->PlayHoverSound();
    }
    needsRedraw = true;
  }
  if (mouse.clicked && nowHover >= 0) {
    selectedRow = nowHover;
    AdjustRow(selectedRow, (mouse.x < 71.5f) ? -1 : 1);
    return;
  }
  if (needsRedraw || now_ms >= lastEqTick_ms + 180) {
    RenderCanvas();
  }
}

void MatchScreenPage::ProcessWindowingEvent(WindowingEvent* event) {
  constexpr int kRows = 8;
  const Vector3 dir = event->GetDirection();
  if (fabs(dir.coords[1]) > 0.5f) {
    const int d = (dir.coords[1] > 0.0f) ? 1 : -1;
    selectedRow = ((selectedRow + d) % kRows + kRows) % kRows;
    windowManager->PlayHoverSound();
    needsRedraw = true;
    event->Accept();
    return;
  }
  if (fabs(dir.coords[0]) > 0.5f) {
    AdjustRow(selectedRow, (dir.coords[0] > 0.0f) ? 1 : -1);
    event->Accept();
    return;
  }
  if (event->IsActivate()) {
    AdjustRow(selectedRow, 1);
    event->Accept();
    return;
  }
  if (event->IsEscape()) {
    GoBack();
    event->Accept();
    return;
  }
  Gui2Page::ProcessWindowingEvent(event);
}

void MatchScreenPage::ProcessKeyboardEvent(KeyboardEvent* event) {
  constexpr int kRows = 8;
  if (event->GetKeyOnce(SDLK_UP)) {
    selectedRow = ((selectedRow - 1) % kRows + kRows) % kRows;
    windowManager->PlayHoverSound();
    needsRedraw = true;
    event->Accept();
    return;
  }
  if (event->GetKeyOnce(SDLK_DOWN)) {
    selectedRow = (selectedRow + 1) % kRows;
    windowManager->PlayHoverSound();
    needsRedraw = true;
    event->Accept();
    return;
  }
  if (event->GetKeyOnce(SDLK_LEFT)) {
    AdjustRow(selectedRow, -1);
    event->Accept();
    return;
  }
  if (event->GetKeyOnce(SDLK_RIGHT) || event->GetKeyOnce(SDLK_RETURN) ||
      event->GetKeyOnce(SDLK_KP_ENTER)) {
    AdjustRow(selectedRow, 1);
    event->Accept();
    return;
  }
  event->Ignore();
}

// LANGUAGE MENU (PES 2013 HD Dil Ayarları)

LanguagePage::LanguagePage(Gui2WindowManager* windowManager, const Gui2PageData& pageData)
    : Gui2Page(windowManager, pageData) {
  isSelectable = true;
  firstLaunchMode = pageData.properties->GetBool("firstLaunch", false);
  langs = Localization::GetAvailableLanguages();
  const std::string cur = Localization::GetInstance().GetCurrentLanguage();
  for (int i = 0; i < static_cast<int>(langs.size()); ++i) {
    if (langs[i] == cur) {
      selectedRow = i;
      break;
    }
  }
  canvas = new Gui2Image(windowManager, "image_pes13_language", 0, 0, 100, 100);
  this->AddView(canvas);
  canvas->Show();
  this->SetFocus();
  this->Show();
  RenderCanvas();
}

LanguagePage::~LanguagePage() {}

void LanguagePage::RenderCanvas() {
  needsRedraw = false;
  const unsigned long now_ms = EnvironmentManager::GetInstance().GetTime_ms();
  lastEqTick_ms = now_ms;
  TTF_Font* font = windowManager->GetStyle()->GetFont(e_TextType_Default);
  std::string trackTitle = "Rio Stadium Groove";
  if (GetGameTask() && GetGameTask()->GetMenuScene()) {
    trackTitle = GetGameTask()->GetMenuScene()->GetCurrentTrackTitle();
  }

  std::vector<pes13::SettingsRowItem> rows;
  const std::string cur = Localization::GetInstance().GetCurrentLanguage();
  for (const std::string& code : langs) {
    const bool isCurrent = (code == cur);
    rows.push_back({Localization::GetLanguageDisplayName(code),
                    isCurrent ? ("[" + TR("language_active_tag") + "]") : "",
                    firstLaunchMode ? TR("lang_first_launch_hint") : TR("language_select"),
                    0, 0, false, true});
  }
  if (rows.empty()) {
    rows.push_back({TR("language_none_found"), "", "", 0, 0, false, false});
  }
  pes13::DrawOnImage(canvas, [&](SDL_Surface* dst) {
    pes13::DrawSettingsScreen(
        dst, font, firstLaunchMode ? TR("lang_first_launch_title") : TR("language_title"), rows,
        selectedRow, hoveredRow, trackTitle, now_ms, hoveredMusicPill, musicPillHitPx, rowHits,
        TR("action_confirm"), firstLaunchMode ? TR("action_confirm") : TR("action_back"));
  });
}

void LanguagePage::Process() {
  Gui2Page::Process();
  const unsigned long now_ms = EnvironmentManager::GetInstance().GetTime_ms();
  const pes13::MouseState mouse = pes13::PollMouse(windowManager, prevMouseDown);
  float rawX = 0.0f, rawY = 0.0f;
  SDL_GetMouseState(&rawX, &rawY);
  const int mx = static_cast<int>(rawX);
  const int my = static_cast<int>(rawY);
  const bool mouseMoved = (mx != prevMouseX || my != prevMouseY);
  prevMouseX = mx;
  prevMouseY = my;

  const bool nowHoverMusic = pes13::HitRect(mouse, 3.2f, 3.2f, 25.5f, 5.0f);
  if (nowHoverMusic != hoveredMusicPill) {
    hoveredMusicPill = nowHoverMusic;
    needsRedraw = true;
  }
  if (mouse.clicked && nowHoverMusic) {
    windowManager->PlayClickSound();
    if (GetGameTask() && GetGameTask()->GetMenuScene())
      GetGameTask()->GetMenuScene()->NextTrack();
    needsRedraw = true;
    return;
  }

  int nowHover = -1;
  if (mouse.inBounds) {
    for (const auto& rh : rowHits) {
      if (pes13::HitRect(mouse, rh.x, rh.y, rh.w, rh.h)) {
        nowHover = rh.index;
        break;
      }
    }
  }
  if (mouseMoved && nowHover != hoveredRow) {
    hoveredRow = nowHover;
    if (nowHover >= 0 && nowHover != selectedRow) {
      selectedRow = nowHover;
      windowManager->PlayHoverSound();
    }
    needsRedraw = true;
  }
  if (mouse.clicked && nowHover >= 0 && nowHover < static_cast<int>(langs.size())) {
    SelectLanguage(langs[nowHover]);
    return;
  }
  if (needsRedraw || now_ms >= lastEqTick_ms + 180) {
    RenderCanvas();
  }
}

void LanguagePage::ProcessWindowingEvent(WindowingEvent* event) {
  const int n = std::max(1, static_cast<int>(langs.size()));
  const Vector3 dir = event->GetDirection();
  if (fabs(dir.coords[1]) > 0.5f) {
    const int d = (dir.coords[1] > 0.0f) ? 1 : -1;
    selectedRow = ((selectedRow + d) % n + n) % n;
    windowManager->PlayHoverSound();
    needsRedraw = true;
    event->Accept();
    return;
  }
  if (event->IsActivate() && selectedRow >= 0 && selectedRow < static_cast<int>(langs.size())) {
    SelectLanguage(langs[selectedRow]);
    event->Accept();
    return;
  }
  if (event->IsEscape()) {
    if (firstLaunchMode && selectedRow >= 0 && selectedRow < static_cast<int>(langs.size())) {
      SelectLanguage(langs[selectedRow]);
    } else {
      GoBack();
    }
    event->Accept();
    return;
  }
  Gui2Page::ProcessWindowingEvent(event);
}

void LanguagePage::ProcessKeyboardEvent(KeyboardEvent* event) {
  const int n = std::max(1, static_cast<int>(langs.size()));
  if (event->GetKeyOnce(SDLK_UP)) {
    selectedRow = ((selectedRow - 1) % n + n) % n;
    windowManager->PlayHoverSound();
    needsRedraw = true;
    event->Accept();
    return;
  }
  if (event->GetKeyOnce(SDLK_DOWN)) {
    selectedRow = (selectedRow + 1) % n;
    windowManager->PlayHoverSound();
    needsRedraw = true;
    event->Accept();
    return;
  }
  if ((event->GetKeyOnce(SDLK_RETURN) || event->GetKeyOnce(SDLK_KP_ENTER)) &&
      selectedRow >= 0 && selectedRow < static_cast<int>(langs.size())) {
    SelectLanguage(langs[selectedRow]);
    event->Accept();
    return;
  }
  event->Ignore();
}

void LanguagePage::SelectLanguage(const std::string& languageCode) {
  Localization::GetInstance().Load(languageCode);
  GetConfiguration()->Set("locale_language", languageCode);
  GetConfiguration()->SetBool("locale_language_chosen", true);
  GetConfiguration()->SaveFile(GetConfigFilename());
  windowManager->GetPagePath()->Pop();
  if (firstLaunchMode) {
    windowManager->GetPagePath()->Clear();
    CreatePage(e_PageID_MainMenu);
  } else {
    CreatePage(e_PageID_Language);
  }
}

// MOD SELECTOR & MATCH DEFAULTS (PES 2013 HD screen matching config.exe Tabs 4 & 5)

ModSelectorPage::ModSelectorPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData)
    : Gui2Page(windowManager, pageData) {
  isSelectable = true;
  canvas = new Gui2Image(windowManager, "image_pes13_modselector", 0, 0, 100, 100);
  this->AddView(canvas);
  canvas->Show();
  this->SetFocus();
  this->Show();
  RenderCanvas();
}

ModSelectorPage::~ModSelectorPage() {}

void ModSelectorPage::RenderCanvas() {
  needsRedraw = false;
  const unsigned long now_ms = EnvironmentManager::GetInstance().GetTime_ms();
  lastEqTick_ms = now_ms;
  TTF_Font* font = windowManager->GetStyle()->GetFont(e_TextType_Default);
  std::string trackTitle = "Rio Stadium Groove";
  if (GetGameTask() && GetGameTask()->GetMenuScene()) {
    trackTitle = GetGameTask()->GetMenuScene()->GetCurrentTrackTitle();
  }

  const int modIdx = clamp(GetConfiguration()->GetInt("mod_gameplay_profile", 1), 0, 3);
  static const char* kModKeys[4] = {"mod_profile_pes13", "mod_profile_extreme12",
                                    "mod_profile_sim_pro", "mod_profile_tournament"};

  const float diff = clamp(GetConfiguration()->GetReal("match_difficulty", 0.5f), 0.0f, 1.0f);
  const int diffIdx = clamp(static_cast<int>(std::lround(diff * 4.0f)), 0, 4);
  static const char* kDiffKeys[5] = {"difficulty_amateur", "difficulty_regular",
                                     "difficulty_professional", "difficulty_top_player",
                                     "difficulty_superstar"};

  const int durMin = clamp(
      static_cast<int>(std::lround(GetConfiguration()->GetReal("match_duration_minutes", 15.0f))),
      5, 30);

  const int stadiumIdx = clamp(GetConfiguration()->GetInt("match_stadium", 0), 0, 5);
  static const char* kStadiumKeys[6] = {"match_stadium_ataturk",  "match_stadium_kadikoy",
                                        "match_stadium_aslantepe", "match_stadium_champions",
                                        "match_stadium_classic",   "match_stadium_training"};

  const int ballIdx = clamp(GetConfiguration()->GetInt("match_ball", 0), 0, 4);
  static const char* kBallKeys[5] = {"match_ball_classic", "match_ball_champions",
                                     "match_ball_winter",  "match_ball_superlig",
                                     "match_ball_standard"};

  const int shotPct = clamp(
      static_cast<int>(std::lround(
          GetConfiguration()->GetReal("gameplay_shot_autodirection", _default_Shot_AutoDirection) *
          100.0f)),
      0, 100);
  const int passPct = clamp(
      static_cast<int>(std::lround(
          GetConfiguration()->GetReal("gameplay_shortpass_autopower", _default_ShortPass_AutoPower) *
          100.0f)),
      0, 100);

  const bool coloredNetsOn = GetConfiguration()->GetBool("match_colored_nets", true);
  const bool choreoOn = GetConfiguration()->GetBool("match_choreo_enabled", true);
  const bool scoreboardOn = GetConfiguration()->GetBool("hud_scoreboard", true);

  std::vector<pes13::SettingsRowItem> rows = {
      {TR("mod_gameplay_profile"), TR(kModKeys[modIdx]), TR("mod_tip_profile"), 0, 0, true, true},
      {TR("match_difficulty"), TR(kDiffKeys[diffIdx]), TR("mod_tip_difficulty"), 0, 0, true, true},
      {TR("match_duration"), TRF("match_duration_minutes_value", {int_to_str(durMin)}),
       TR("mod_tip_duration"), 0, 0, true, true},
      {TR("match_stadium"), TR(kStadiumKeys[stadiumIdx]), TR("mod_tip_stadium"), 0, 0, true, true},
      {TR("match_ball"), TR(kBallKeys[ballIdx]), TR("mod_tip_ball"), 0, 0, true, true},
      {TR("mod_shot_assist"), int_to_str(shotPct) + "%", TR("mod_tip_shot_assist"), 0, 0, true,
       true},
      {TR("mod_pass_assist"), int_to_str(passPct) + "%", TR("mod_tip_pass_assist"), 0, 0, true,
       true},
      {TR("hud_opt_colored_nets"), TR(coloredNetsOn ? "option_on" : "option_off"),
       TR("hud_tip_colored_nets"), 0, 0, true, true},
      {TR("hud_opt_choreo"), TR(choreoOn ? "option_on" : "option_off"), TR("hud_tip_choreo"), 0, 0,
       true, true},
      {TR("hud_opt_scoreboard"), TR(scoreboardOn ? "option_on" : "option_off"),
       TR("hud_tip_scoreboard"), 0, 0, true, true},
  };

  pes13::DrawOnImage(canvas, [&](SDL_Surface* dst) {
    pes13::DrawSettingsScreen(dst, font, TR("settings_mod_selector"), rows, selectedRow, hoveredRow,
                              trackTitle, now_ms, hoveredMusicPill, musicPillHitPx, rowHits,
                              TR("action_confirm"), TR("action_back"));
  });
}

void ModSelectorPage::AdjustRow(int row, int delta) {
  windowManager->PlayHoverSound();
  switch (row) {
    case 0: {
      int cur = clamp(GetConfiguration()->GetInt("mod_gameplay_profile", 1), 0, 3);
      int next = ((cur + delta) % 4 + 4) % 4;
      GetConfiguration()->SetInt("mod_gameplay_profile", next);
      if (next == 1) {  // exTReme 12
        GetConfiguration()->SetInt("match_game_speed", 1);
        GetConfiguration()->Set("gameplay_shot_autodirection", 0.90f);
        GetConfiguration()->Set("gameplay_shortpass_autopower", 0.82f);
      } else if (next == 2) {  // Simulation Pro
        GetConfiguration()->SetInt("match_game_speed", 0);
        GetConfiguration()->Set("gameplay_shot_autodirection", 0.62f);
        GetConfiguration()->Set("gameplay_shortpass_autopower", 0.55f);
      } else if (next == 3) {  // Tournament
        GetConfiguration()->SetInt("match_game_speed", 1);
        GetConfiguration()->Set("gameplay_shot_autodirection", 0.80f);
        GetConfiguration()->Set("gameplay_shortpass_autopower", 0.70f);
      } else {  // PES 2013 Classic
        GetConfiguration()->SetInt("match_game_speed", 0);
        GetConfiguration()->Set("gameplay_shot_autodirection", 0.85f);
        GetConfiguration()->Set("gameplay_shortpass_autopower", 0.75f);
      }
      break;
    }
    case 1: {
      int idx = clamp(
          static_cast<int>(std::lround(GetConfiguration()->GetReal("match_difficulty", 0.5f) * 4.0f)),
          0, 4);
      idx = ((idx + delta) % 5 + 5) % 5;
      GetConfiguration()->Set("match_difficulty", static_cast<float>(idx) * 0.25f);
      break;
    }
    case 2: {
      int dur = static_cast<int>(
          std::lround(GetConfiguration()->GetReal("match_duration_minutes", 15.0f)));
      dur = clamp(((dur / 5) * 5) + delta * 5, 5, 30);
      GetConfiguration()->Set("match_duration_minutes", static_cast<float>(dur));
      break;
    }
    case 3: {
      int st = clamp(GetConfiguration()->GetInt("match_stadium", 0), 0, 5);
      st = ((st + delta) % 6 + 6) % 6;
      GetConfiguration()->SetInt("match_stadium", st);
      break;
    }
    case 4: {
      int bl = clamp(GetConfiguration()->GetInt("match_ball", 0), 0, 4);
      bl = ((bl + delta) % 5 + 5) % 5;
      GetConfiguration()->SetInt("match_ball", bl);
      break;
    }
    case 5: {
      int pct = static_cast<int>(std::lround(
          GetConfiguration()->GetReal("gameplay_shot_autodirection", _default_Shot_AutoDirection) *
          100.0f));
      pct = clamp(((pct / 5) * 5) + delta * 5, 0, 100);
      GetConfiguration()->Set("gameplay_shot_autodirection", static_cast<float>(pct) / 100.0f);
      break;
    }
    case 6: {
      int pct = static_cast<int>(std::lround(
          GetConfiguration()->GetReal("gameplay_shortpass_autopower", _default_ShortPass_AutoPower) *
          100.0f));
      pct = clamp(((pct / 5) * 5) + delta * 5, 0, 100);
      GetConfiguration()->Set("gameplay_shortpass_autopower", static_cast<float>(pct) / 100.0f);
      break;
    }
    case 7:
      GetConfiguration()->SetBool("match_colored_nets",
                                  !GetConfiguration()->GetBool("match_colored_nets", true));
      break;
    case 8:
      GetConfiguration()->SetBool("match_choreo_enabled",
                                  !GetConfiguration()->GetBool("match_choreo_enabled", true));
      break;
    case 9:
      GetConfiguration()->SetBool("hud_scoreboard",
                                  !GetConfiguration()->GetBool("hud_scoreboard", true));
      break;
    default:
      break;
  }
  GetConfiguration()->SaveFile(GetConfigFilename());
  needsRedraw = true;
}

void ModSelectorPage::Process() {
  Gui2Page::Process();
  const unsigned long now_ms = EnvironmentManager::GetInstance().GetTime_ms();
  const pes13::MouseState mouse = pes13::PollMouse(windowManager, prevMouseDown);
  float rawX = 0.0f, rawY = 0.0f;
  SDL_GetMouseState(&rawX, &rawY);
  const int mx = static_cast<int>(rawX);
  const int my = static_cast<int>(rawY);
  const bool mouseMoved = (mx != prevMouseX || my != prevMouseY);
  prevMouseX = mx;
  prevMouseY = my;

  const bool nowHoverMusic = pes13::HitRect(mouse, 3.2f, 3.2f, 25.5f, 5.0f);
  if (nowHoverMusic != hoveredMusicPill) {
    hoveredMusicPill = nowHoverMusic;
    needsRedraw = true;
  }
  if (mouse.clicked && nowHoverMusic) {
    windowManager->PlayClickSound();
    if (GetGameTask() && GetGameTask()->GetMenuScene())
      GetGameTask()->GetMenuScene()->NextTrack();
    needsRedraw = true;
    return;
  }

  int nowHover = -1;
  if (mouse.inBounds) {
    for (const auto& rh : rowHits) {
      if (pes13::HitRect(mouse, rh.x, rh.y, rh.w, rh.h)) {
        nowHover = rh.index;
        break;
      }
    }
  }
  if (mouseMoved && nowHover != hoveredRow) {
    hoveredRow = nowHover;
    if (nowHover >= 0 && nowHover != selectedRow) {
      selectedRow = nowHover;
      windowManager->PlayHoverSound();
    }
    needsRedraw = true;
  }
  if (mouse.clicked && nowHover >= 0) {
    selectedRow = nowHover;
    AdjustRow(selectedRow, (mouse.x < 71.5f) ? -1 : 1);
    return;
  }
  if (needsRedraw || now_ms >= lastEqTick_ms + 180) {
    RenderCanvas();
  }
}

void ModSelectorPage::ProcessWindowingEvent(WindowingEvent* event) {
  constexpr int kRows = 10;
  const Vector3 dir = event->GetDirection();
  if (fabs(dir.coords[1]) > 0.5f) {
    const int d = (dir.coords[1] > 0.0f) ? 1 : -1;
    selectedRow = ((selectedRow + d) % kRows + kRows) % kRows;
    windowManager->PlayHoverSound();
    needsRedraw = true;
    event->Accept();
    return;
  }
  if (fabs(dir.coords[0]) > 0.5f) {
    AdjustRow(selectedRow, (dir.coords[0] > 0.0f) ? 1 : -1);
    event->Accept();
    return;
  }
  if (event->IsActivate()) {
    AdjustRow(selectedRow, 1);
    event->Accept();
    return;
  }
  if (event->IsEscape()) {
    GoBack();
    event->Accept();
    return;
  }
  Gui2Page::ProcessWindowingEvent(event);
}

void ModSelectorPage::ProcessKeyboardEvent(KeyboardEvent* event) {
  constexpr int kRows = 10;
  if (event->GetKeyOnce(SDLK_UP)) {
    selectedRow = ((selectedRow - 1) % kRows + kRows) % kRows;
    windowManager->PlayHoverSound();
    needsRedraw = true;
    event->Accept();
    return;
  }
  if (event->GetKeyOnce(SDLK_DOWN)) {
    selectedRow = (selectedRow + 1) % kRows;
    windowManager->PlayHoverSound();
    needsRedraw = true;
    event->Accept();
    return;
  }
  if (event->GetKeyOnce(SDLK_LEFT)) {
    AdjustRow(selectedRow, -1);
    event->Accept();
    return;
  }
  if (event->GetKeyOnce(SDLK_RIGHT) || event->GetKeyOnce(SDLK_RETURN) ||
      event->GetKeyOnce(SDLK_KP_ENTER)) {
    AdjustRow(selectedRow, 1);
    event->Accept();
    return;
  }
  event->Ignore();
}
