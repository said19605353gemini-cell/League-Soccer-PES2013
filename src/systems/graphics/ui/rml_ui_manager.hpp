#ifndef _HPP_GRAPHICS_UI_RML_UI_MANAGER
#define _HPP_GRAPHICS_UI_RML_UI_MANAGER

#ifdef GF_USE_RMLUI

#include <SDL3/SDL.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "managers/usereventmanager.hpp"

namespace Rml {
class Context;
class ElementDocument;
}  // namespace Rml

namespace blunted {

class RmlSokolSystemInterface;
class RmlSokolFileInterface;
class RmlSokolRenderInterface;

struct RmlMainMenuItem {
  std::string title;
  std::string desc;
  std::string iconPath;
  int actionId = 0;
};

struct RmlMainMenuState {
  bool visible = false;
  int selectedIndex = 0;
  int hoveredIndex = -1;
  bool hoveredMusicPill = false;
  std::string trackTitle = "Rio Stadium Groove";
  std::string activeCareerText;
  std::string confirmHint = "A / Enter";
  std::string backHint = "B / Esc";
  std::string navHint = "D-Pad / Arrows";
  std::vector<RmlMainMenuItem> items;
};

struct RmlScoreboardState {
  bool visible = false;
  std::string clockText = "00:00";
  std::string homeName = "HOM";
  std::string awayName = "AWY";
  std::string homeLogo;
  std::string awayLogo;
  std::string leagueLogo = "media/menu/league.png";
  std::string tvLogo = "media/menu/tvlogo.png";
  std::string netStatus;
  int netStatusLevel = 0;  // 0 = good (cyan/green), 1 = warning (amber)
  int homeGoals = 0;
  int awayGoals = 0;
  int homeMentality = 0;     // -2..+2
  int awayMentality = 0;     // -2..+2
  bool showMentality = true;
  std::string replayBadge;   // e.g. "GOAL REPLAY • ANGLE 1" when active
  std::string shootoutText;  // e.g. "PEN 2 - 1" during penalty shootout
  bool telemetryVisible = false;
  std::array<std::string, 6> telemetryLines;
};

struct RmlTouchHudState {
  bool gameplayVisible = false;
  bool menuBarVisible = false;
  bool academyGkVisible = false;
  bool academyGkActive = false;
  TouchVisualSnapshot snap;
  std::array<std::string, 5> btnLabels = {"PAS", "ORTA AC", "SUT", "KOSU", "ARA PAS"};
  std::array<std::string, 5> btnIcons = {
      "media/ui/touch/icon_pass.png",
      "media/ui/touch/icon_through.png",
      "media/ui/touch/icon_shoot.png",
      "media/ui/touch/icon_sprint.png",
      "media/ui/touch/icon_through.png",
  };
  std::string swipeCallout;
  std::string setPieceTitle;
  std::string setPieceHint;
};

struct RmlUiAction {
  enum class Type {
    MainMenuHover,
    MainMenuActivate,
    MainMenuMusicClick,
    MenuTouchDir,
    MenuTouchConfirm,
    MenuTouchBack,
    MenuTouchR1,
    GameplayPause,
    GameplayToggleGk,
  };
  Type type = Type::MainMenuActivate;
  int intArg1 = 0;
  int intArg2 = 0;
};

class RmlUiManager {
public:
  static RmlUiManager& GetInstance();

  // Render-thread lifecycle (called strictly from SokolRenderer3D thread)
  bool InitializeOnRenderThread(int drawableW, int drawableH, SDL_Window* window);
  void ShutdownOnRenderThread();
  void OnResizeOnRenderThread(int drawableW, int drawableH, int winW, int winH,
                              const SDL_Rect& safeRect);
  bool ProcessSDLEventOnRenderThread(const SDL_Event& event);
  void PrepareFrameOnRenderThread(int drawableW, int drawableH);
  void ReportRenderTimingOnRenderThread(double renderWorkMs);
  void RenderOnRenderThread(int drawableW, int drawableH);
  void UpdateAndRenderOnRenderThread(int drawableW, int drawableH);
  void FlushDeferredDestroysOnRenderThread();

  bool HasVisibleDocuments() const;
  bool IsMainMenuVisible() const { return mainVisibleAtomic_.load(); }
  bool IsMenuTouchBarVisible() const { return menuBarVisibleAtomic_.load(); }

  // Thread-safe state updates (called from MenuTask / GamePage / Match threads)
  void SetMainMenuState(const RmlMainMenuState& state);
  void HideMainMenu();

  void SetScoreboardState(const RmlScoreboardState& state);
  void SetScoreboardVisibility(bool visible);
  void SetTelemetryState(bool visible, const std::array<std::string, 6>& lines);
  void SetFpsCounterVisible(bool visible);
  bool IsFpsCounterVisible() const { return fpsVisibleAtomic_.load(); }

  void UpdateGameplayTouchState(bool visible, bool academyGkVisible, const TouchVisualSnapshot& snap,
                                const std::array<std::string, 5>& labels,
                                const std::array<std::string, 5>& icons,
                                const std::string& swipeCallout, const std::string& setPieceTitle,
                                const std::string& setPieceHint);
  void UpdateMenuTouchBarState(bool visible);

  // Thread-safe action queue drained by MenuTask / MainMenuPage / GamePage
  void PushAction(const RmlUiAction& action);
  std::vector<RmlUiAction> PopActions();
  std::vector<RmlUiAction> PopMainMenuActions();
  std::vector<RmlUiAction> PopMenuTouchBarActions();
  std::vector<RmlUiAction> PopGameplayHudActions();

private:
  RmlUiManager();
  ~RmlUiManager();
  RmlUiManager(const RmlUiManager&) = delete;
  RmlUiManager& operator=(const RmlUiManager&) = delete;

  void SyncDocumentsOnRenderThread();
  void SyncMainMenuDom();
  void SyncScoreboardDom();
  void SyncTouchHudDom();
  void ApplySafeAreaVars();

  std::atomic<bool> initialized_{false};
  std::atomic<bool> mainVisibleAtomic_{false};
  std::atomic<bool> scoreboardVisibleAtomic_{false};
  std::atomic<bool> fpsVisibleAtomic_{false};
  std::atomic<bool> gameplayTouchVisibleAtomic_{false};
  std::atomic<bool> menuBarVisibleAtomic_{false};

  int drawableW_ = 1280;
  int drawableH_ = 720;
  int winW_ = 1280;
  int winH_ = 720;
  SDL_Rect safeRect_{0, 0, 1280, 720};

  std::unique_ptr<RmlSokolSystemInterface> systemInterface_;
  std::unique_ptr<RmlSokolFileInterface> fileInterface_;
  std::unique_ptr<RmlSokolRenderInterface> renderInterface_;

  Rml::Context* context_ = nullptr;
  Rml::ElementDocument* mainMenuDoc_ = nullptr;
  Rml::ElementDocument* scoreboardDoc_ = nullptr;
  Rml::ElementDocument* touchHudDoc_ = nullptr;

  struct ImplListeners;
  std::unique_ptr<ImplListeners> listeners_;

  std::mutex stateMutex_;
  RmlMainMenuState mainMenuState_;
  RmlScoreboardState scoreboardState_;
  RmlTouchHudState touchHudState_;
  bool mainMenuDirty_ = false;
  bool scoreboardDirty_ = false;
  bool touchHudDirty_ = false;
  bool safeAreaDirty_ = false;
  bool fpsVisible_ = false;

  uint64_t fpsWindowStartMs_ = 0;
  uint32_t fpsFrameCount_ = 0;
  int displayedFps_ = 0;
  double accumRenderWorkMs_ = 0.0;
  int displayedCpuPct_ = 0;
  int displayedGpuPct_ = 0;
  int displayedRamMb_ = 0;
  uint64_t prevCpuWallMs_ = 0;
  uint64_t prevCpuProcUs_ = 0;
  std::string lastPerfPillText_;

  std::string lastMainItemsSignature_;

  bool touchLayoutPlaced_ = false;
  bool prevGameplayVisible_ = false;
  bool prevAcademyGkVisible_ = false;
  int prevTouchContext_ = -1;
  std::array<bool, 5> prevBtnActive_{};
  std::array<bool, 5> prevBtnLocked_{};
  std::array<int, 5> prevBtnSwipe_{};
  std::string prevSwipeCallout_;
  std::string prevSetPieceTitle_;
  float prevStickAnchorX_ = -99.0f;
  float prevStickAnchorY_ = -99.0f;
  float prevStickX_ = -99.0f;
  float prevStickY_ = -99.0f;

  std::mutex actionMutex_;
  std::vector<RmlUiAction> pendingActions_;
};

}  // namespace blunted

#endif  // GF_USE_RMLUI
#endif  // _HPP_GRAPHICS_UI_RML_UI_MANAGER
