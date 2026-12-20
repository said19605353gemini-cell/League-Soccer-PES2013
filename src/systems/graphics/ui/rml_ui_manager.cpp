#include "rml_ui_manager.hpp"

#ifdef GF_USE_RMLUI

#include <RmlUi/Core.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/EventListener.h>
#include <RmlUi/Core/Input.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <thread>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <psapi.h>
#ifdef GetMessage
#undef GetMessage
#endif
#ifdef CreateWindow
#undef CreateWindow
#endif
#elif defined(__EMSCRIPTEN__)
#include <emscripten.h>
#elif defined(__APPLE__)
#include <mach/mach.h>
#include <sys/resource.h>
#else
#include <sys/resource.h>
#endif

#include "base/log.hpp"
#include "managers/usereventmanager.hpp"
#include "rml_sokol_backend.hpp"

namespace blunted {

namespace {

void SampleProcessCpuAndRam(uint64_t nowMs, double windowRenderWorkMs, uint64_t windowWallMs,
                            uint64_t& prevWallMs, uint64_t& prevProcUs, int& outCpuPct,
                            int& outRamMb) {
#if defined(_WIN32)
  FILETIME ftCreate{}, ftExit{}, ftKernel{}, ftUser{};
  if (GetProcessTimes(GetCurrentProcess(), &ftCreate, &ftExit, &ftKernel, &ftUser)) {
    ULARGE_INTEGER k{}, u{};
    k.LowPart = ftKernel.dwLowDateTime;
    k.HighPart = ftKernel.dwHighDateTime;
    u.LowPart = ftUser.dwLowDateTime;
    u.HighPart = ftUser.dwHighDateTime;
    const uint64_t procUs = (k.QuadPart + u.QuadPart) / 10ULL;
    if (prevWallMs != 0 && nowMs > prevWallMs && procUs >= prevProcUs) {
      const double wallUs = static_cast<double>(nowMs - prevWallMs) * 1000.0;
      const double procDeltaUs = static_cast<double>(procUs - prevProcUs);
      const unsigned int cores = std::max(1u, std::thread::hardware_concurrency());
      outCpuPct =
          std::clamp(static_cast<int>(std::lround((procDeltaUs / (wallUs * cores)) * 100.0)), 0, 100);
    }
    prevWallMs = nowMs;
    prevProcUs = procUs;
  }
  PROCESS_MEMORY_COUNTERS pmc{};
  pmc.cb = sizeof(pmc);
  if (K32GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
    outRamMb = static_cast<int>(pmc.WorkingSetSize / (1024ULL * 1024ULL));
  }
#elif defined(__EMSCRIPTEN__)
  (void)nowMs;
  (void)prevWallMs;
  (void)prevProcUs;
  outCpuPct = std::clamp(
      static_cast<int>(std::lround((windowRenderWorkMs / std::max(1.0, static_cast<double>(windowWallMs))) *
                                  100.0)),
      0, 100);
  outRamMb = EM_ASM_INT({
    if (typeof HEAP8 !== 'undefined' && HEAP8 && HEAP8.buffer) {
      return Math.round(HEAP8.buffer.byteLength / 1048576);
    }
    return 0;
  });
#else
  (void)windowRenderWorkMs;
  (void)windowWallMs;
  struct rusage ru {};
  if (getrusage(RUSAGE_SELF, &ru) == 0) {
    const uint64_t procUs =
        static_cast<uint64_t>(ru.ru_utime.tv_sec + ru.ru_stime.tv_sec) * 1000000ULL +
        static_cast<uint64_t>(ru.ru_utime.tv_usec + ru.ru_stime.tv_usec);
    if (prevWallMs != 0 && nowMs > prevWallMs && procUs >= prevProcUs) {
      const double wallUs = static_cast<double>(nowMs - prevWallMs) * 1000.0;
      const double procDeltaUs = static_cast<double>(procUs - prevProcUs);
      const unsigned int cores = std::max(1u, std::thread::hardware_concurrency());
      outCpuPct =
          std::clamp(static_cast<int>(std::lround((procDeltaUs / (wallUs * cores)) * 100.0)), 0, 100);
    }
    prevWallMs = nowMs;
    prevProcUs = procUs;
  }
#if defined(__APPLE__)
  mach_task_basic_info_data_t info{};
  mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
  if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, reinterpret_cast<task_info_t>(&info),
                &count) == KERN_SUCCESS) {
    outRamMb = static_cast<int>(info.resident_size / (1024ULL * 1024ULL));
  }
#else
  std::ifstream st("/proc/self/status");
  std::string line;
  while (std::getline(st, line)) {
    if (line.rfind("VmRSS:", 0) == 0) {
      long kb = 0;
      if (std::sscanf(line.c_str() + 6, "%ld", &kb) == 1 && kb > 0) {
        outRamMb = static_cast<int>(kb / 1024L);
      }
      break;
    }
  }
#endif
#endif
}

std::string EscapeRml(const std::string& s) {
  std::string out;
  out.reserve(s.size() + 8);
  for (char c : s) {
    switch (c) {
      case '&':
        out += "&amp;";
        break;
      case '<':
        out += "&lt;";
        break;
      case '>':
        out += "&gt;";
        break;
      case '"':
        out += "&quot;";
        break;
      default:
        out.push_back(c);
        break;
    }
  }
  return out;
}

std::string NormalizeAssetAttr(const std::string& raw) {
  std::string out = raw;
  std::replace(out.begin(), out.end(), '\\', '/');
  return out;
}

void SetElementText(Rml::ElementDocument* doc, const char* id, const std::string& text) {
  if (!doc)
    return;
  if (Rml::Element* el = doc->GetElementById(id)) {
    el->SetInnerRML(EscapeRml(text));
  }
}

void SetElementImageSrc(Rml::ElementDocument* doc, const char* id, const std::string& path) {
  if (!doc || path.empty())
    return;
  if (Rml::Element* el = doc->GetElementById(id)) {
    const std::string norm = NormalizeAssetAttr(path);
    if (el->GetAttribute<Rml::String>("src", "") != norm) {
      el->SetAttribute("src", norm);
    }
  }
}

void SetElementDisplayed(Rml::Element* el, bool shown) {
  if (!el)
    return;
  el->SetProperty("display", shown ? "flex" : "none");
}

void SetElementBlockDisplayed(Rml::Element* el, bool shown) {
  if (!el)
    return;
  el->SetProperty("display", shown ? "block" : "none");
}

int GetSdlModifiers() {
  const SDL_Keymod mod = SDL_GetModState();
  int rmlMod = 0;
  if (mod & SDL_KMOD_CTRL)
    rmlMod |= Rml::Input::KM_CTRL;
  if (mod & SDL_KMOD_SHIFT)
    rmlMod |= Rml::Input::KM_SHIFT;
  if (mod & SDL_KMOD_ALT)
    rmlMod |= Rml::Input::KM_ALT;
  if (mod & SDL_KMOD_CAPS)
    rmlMod |= Rml::Input::KM_CAPSLOCK;
  if (mod & SDL_KMOD_NUM)
    rmlMod |= Rml::Input::KM_NUMLOCK;
  return rmlMod;
}

Rml::Input::KeyIdentifier TranslateSdlKey(SDL_Keycode key) {
  switch (key) {
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
      return Rml::Input::KI_RETURN;
    case SDLK_ESCAPE:
      return Rml::Input::KI_ESCAPE;
    case SDLK_BACKSPACE:
      return Rml::Input::KI_BACK;
    case SDLK_DELETE:
      return Rml::Input::KI_DELETE;
    case SDLK_TAB:
      return Rml::Input::KI_TAB;
    case SDLK_LEFT:
      return Rml::Input::KI_LEFT;
    case SDLK_RIGHT:
      return Rml::Input::KI_RIGHT;
    case SDLK_UP:
      return Rml::Input::KI_UP;
    case SDLK_DOWN:
      return Rml::Input::KI_DOWN;
    case SDLK_HOME:
      return Rml::Input::KI_HOME;
    case SDLK_END:
      return Rml::Input::KI_END;
    case SDLK_SPACE:
      return Rml::Input::KI_SPACE;
    default:
      return Rml::Input::KI_UNKNOWN;
  }
}

class ActionListener final : public Rml::EventListener {
public:
  ActionListener(RmlUiManager* mgr, RmlUiAction action) : mgr_(mgr), action_(action) {}

  void ProcessEvent(Rml::Event& event) override {
    if (mgr_) {
      mgr_->PushAction(action_);
    }
    event.StopPropagation();
  }

private:
  RmlUiManager* mgr_ = nullptr;
  RmlUiAction action_;
};

class TileHoverListener final : public Rml::EventListener {
public:
  TileHoverListener(RmlUiManager* mgr, int idx) : mgr_(mgr), idx_(idx) {}

  void ProcessEvent(Rml::Event& event) override {
    if (mgr_) {
      RmlUiAction act;
      act.type = RmlUiAction::Type::MainMenuHover;
      act.intArg1 = idx_;
      mgr_->PushAction(act);
    }
    event.StopPropagation();
  }

private:
  RmlUiManager* mgr_ = nullptr;
  int idx_ = -1;
};

}  // namespace

struct RmlUiManager::ImplListeners {
  std::vector<std::unique_ptr<Rml::EventListener>> owned;
};

RmlUiManager& RmlUiManager::GetInstance() {
  static RmlUiManager instance;
  return instance;
}

RmlUiManager::RmlUiManager() : listeners_(std::make_unique<ImplListeners>()) {}

RmlUiManager::~RmlUiManager() {}

bool RmlUiManager::InitializeOnRenderThread(int drawableW, int drawableH, SDL_Window* /*window*/) {
  if (initialized_.load()) {
    return true;
  }

  drawableW_ = std::max(1, drawableW);
  drawableH_ = std::max(1, drawableH);
  winW_ = drawableW_;
  winH_ = drawableH_;
  safeRect_ = {0, 0, drawableW_, drawableH_};

  systemInterface_ = std::make_unique<RmlSokolSystemInterface>();
  fileInterface_ = std::make_unique<RmlSokolFileInterface>();
  renderInterface_ = std::make_unique<RmlSokolRenderInterface>();

  if (!renderInterface_->Initialize()) {
    Log(e_Error, "RmlUiManager", "Initialize", "Failed to initialize RmlSokolRenderInterface");
    renderInterface_.reset();
    fileInterface_.reset();
    systemInterface_.reset();
    return false;
  }

  Rml::SetSystemInterface(systemInterface_.get());
  Rml::SetFileInterface(fileInterface_.get());
  Rml::SetRenderInterface(renderInterface_.get());

  if (!Rml::Initialise()) {
    Log(e_Error, "RmlUiManager", "Initialize", "Rml::Initialise failed");
    renderInterface_->Shutdown();
    renderInterface_.reset();
    fileInterface_.reset();
    systemInterface_.reset();
    return false;
  }

  // Load project fonts (works across Windows, Linux, macOS, Android, Emscripten)
  Rml::LoadFontFace("media/fonts/alegreya/AlegreyaSansSC-Bold.ttf", true);
  Rml::LoadFontFace("media/fonts/alegreya/AlegreyaSansSC-ExtraBold.ttf");
  Rml::LoadFontFace("media/fonts/alegreya/AlegreyaSansSC-Black.ttf");
  Rml::LoadFontFace("media/fonts/alegreya/AlegreyaSans-ExtraBold.ttf");

  context_ = Rml::CreateContext("main", Rml::Vector2i(drawableW_, drawableH_));
  if (!context_) {
    Log(e_Error, "RmlUiManager", "Initialize", "Failed to create main Rml::Context");
    Rml::Shutdown();
    renderInterface_->Shutdown();
    renderInterface_.reset();
    fileInterface_.reset();
    systemInterface_.reset();
    return false;
  }

  const float dpRatio = std::clamp(static_cast<float>(drawableH_) / 720.0f, 0.75f, 2.5f);
  context_->SetDensityIndependentPixelRatio(dpRatio);

  auto attachMouseDown = [&](Rml::ElementDocument* doc, const char* id, RmlUiAction act) {
    if (!doc)
      return;
    if (Rml::Element* el = doc->GetElementById(id)) {
      auto l = std::make_unique<ActionListener>(this, act);
      el->AddEventListener(Rml::EventId::Mousedown, l.get());
      listeners_->owned.push_back(std::move(l));
    }
  };

  mainMenuDoc_ = context_->LoadDocument("ui/main_menu.rml");
  if (mainMenuDoc_) {
    attachMouseDown(mainMenuDoc_, "music-pill",
                    RmlUiAction{RmlUiAction::Type::MainMenuMusicClick, 0, 0});
    attachMouseDown(mainMenuDoc_, "hero-card",
                    RmlUiAction{RmlUiAction::Type::MainMenuActivate, -1, 0});
    if (Rml::Element* pill = mainMenuDoc_->GetElementById("music-pill")) {
      auto over = std::make_unique<ActionListener>(
          this, RmlUiAction{RmlUiAction::Type::MainMenuHover, -2, 1});
      auto out = std::make_unique<ActionListener>(
          this, RmlUiAction{RmlUiAction::Type::MainMenuHover, -2, 0});
      pill->AddEventListener(Rml::EventId::Mouseover, over.get());
      pill->AddEventListener(Rml::EventId::Mouseout, out.get());
      listeners_->owned.push_back(std::move(over));
      listeners_->owned.push_back(std::move(out));
    }
    mainMenuDoc_->Hide();
  } else {
    Log(e_Warning, "RmlUiManager", "Initialize", "Could not load ui/main_menu.rml");
  }

  scoreboardDoc_ = context_->LoadDocument("ui/scoreboard_hud.rml");
  if (scoreboardDoc_) {
    scoreboardDoc_->Hide();
  } else {
    Log(e_Warning, "RmlUiManager", "Initialize", "Could not load ui/scoreboard_hud.rml");
  }

  touchHudDoc_ = context_->LoadDocument("ui/touch_hud.rml");
  if (touchHudDoc_) {
    attachMouseDown(touchHudDoc_, "btn-touch-left",
                    RmlUiAction{RmlUiAction::Type::MenuTouchDir, -1, 0});
    attachMouseDown(touchHudDoc_, "btn-touch-up",
                    RmlUiAction{RmlUiAction::Type::MenuTouchDir, 0, -1});
    attachMouseDown(touchHudDoc_, "btn-touch-down",
                    RmlUiAction{RmlUiAction::Type::MenuTouchDir, 0, 1});
    attachMouseDown(touchHudDoc_, "btn-touch-right",
                    RmlUiAction{RmlUiAction::Type::MenuTouchDir, 1, 0});
    attachMouseDown(touchHudDoc_, "btn-touch-back",
                    RmlUiAction{RmlUiAction::Type::MenuTouchBack, 0, 0});
    attachMouseDown(touchHudDoc_, "btn-touch-r1",
                    RmlUiAction{RmlUiAction::Type::MenuTouchR1, 0, 0});
    attachMouseDown(touchHudDoc_, "btn-touch-confirm",
                    RmlUiAction{RmlUiAction::Type::MenuTouchConfirm, 0, 0});
    attachMouseDown(touchHudDoc_, "touch-pause-btn",
                    RmlUiAction{RmlUiAction::Type::GameplayPause, 0, 0});
    attachMouseDown(touchHudDoc_, "touch-gk-btn",
                    RmlUiAction{RmlUiAction::Type::GameplayToggleGk, 0, 0});
    touchHudDoc_->Hide();
  } else {
    Log(e_Warning, "RmlUiManager", "Initialize", "Could not load ui/touch_hud.rml");
  }

  {
    std::lock_guard<std::mutex> lock(stateMutex_);
    mainMenuDirty_ = true;
    scoreboardDirty_ = true;
    touchHudDirty_ = true;
    safeAreaDirty_ = true;
  }

  initialized_.store(true);
  Log(e_Notice, "RmlUiManager", "Initialize",
      "Initialized RmlUi 6.1 + FreeType + sokol_gfx (" + std::to_string(drawableW_) + "x" +
          std::to_string(drawableH_) + ")");
  return true;
}

void RmlUiManager::ShutdownOnRenderThread() {
  if (!initialized_.load()) {
    return;
  }
  initialized_.store(false);
  mainVisibleAtomic_.store(false);
  scoreboardVisibleAtomic_.store(false);
  fpsVisibleAtomic_.store(false);
  gameplayTouchVisibleAtomic_.store(false);
  menuBarVisibleAtomic_.store(false);
  {
    std::lock_guard<std::mutex> lock(stateMutex_);
    fpsVisible_ = false;
  }
  fpsWindowStartMs_ = 0;
  fpsFrameCount_ = 0;
  displayedFps_ = 0;
  accumRenderWorkMs_ = 0.0;
  displayedCpuPct_ = 0;
  displayedGpuPct_ = 0;
  displayedRamMb_ = 0;
  prevCpuWallMs_ = 0;
  prevCpuProcUs_ = 0;
  lastPerfPillText_.clear();

  if (mainMenuDoc_) {
    mainMenuDoc_->Close();
    mainMenuDoc_ = nullptr;
  }
  if (scoreboardDoc_) {
    scoreboardDoc_->Close();
    scoreboardDoc_ = nullptr;
  }
  if (touchHudDoc_) {
    touchHudDoc_->Close();
    touchHudDoc_ = nullptr;
  }
  if (context_) {
    Rml::RemoveContext("main");
    context_ = nullptr;
  }

  listeners_->owned.clear();
  Rml::Shutdown();
  if (renderInterface_) {
    renderInterface_->Shutdown();
  }
  renderInterface_.reset();
  fileInterface_.reset();
  systemInterface_.reset();
}

void RmlUiManager::OnResizeOnRenderThread(int drawableW, int drawableH, int winW, int winH,
                                          const SDL_Rect& safeRect) {
  const int newDw = std::max(1, drawableW);
  const int newDh = std::max(1, drawableH);
  const int newWinW = std::max(1, winW);
  const int newWinH = std::max(1, winH);
  if (newDw == drawableW_ && newDh == drawableH_ && newWinW == winW_ && newWinH == winH_ &&
      safeRect.x == safeRect_.x && safeRect.y == safeRect_.y && safeRect.w == safeRect_.w &&
      safeRect.h == safeRect_.h) {
    return;
  }

  drawableW_ = newDw;
  drawableH_ = newDh;
  winW_ = newWinW;
  winH_ = newWinH;
  safeRect_ = safeRect;

  if (context_) {
    context_->SetDimensions(Rml::Vector2i(drawableW_, drawableH_));
    const float dpRatio = std::clamp(static_cast<float>(drawableH_) / 720.0f, 0.75f, 2.5f);
    context_->SetDensityIndependentPixelRatio(dpRatio);
  }
  std::lock_guard<std::mutex> lock(stateMutex_);
  safeAreaDirty_ = true;
  touchLayoutPlaced_ = false;
  touchHudDirty_ = true;
}

bool RmlUiManager::ProcessSDLEventOnRenderThread(const SDL_Event& event) {
  if (!initialized_.load() || !context_ || !HasVisibleDocuments()) {
    return false;
  }

  const float scaleX = static_cast<float>(drawableW_) / static_cast<float>(std::max(1, winW_));
  const float scaleY = static_cast<float>(drawableH_) / static_cast<float>(std::max(1, winH_));
  const int mods = GetSdlModifiers();

  switch (event.type) {
    case SDL_EVENT_MOUSE_MOTION: {
      if (event.motion.which == SDL_TOUCH_MOUSEID)
        return false;
      const int mx = static_cast<int>(std::lround(event.motion.x * scaleX));
      const int my = static_cast<int>(std::lround(event.motion.y * scaleY));
      context_->ProcessMouseMove(mx, my, mods);
      return false;
    }
    case SDL_EVENT_MOUSE_BUTTON_DOWN: {
      if (event.button.which == SDL_TOUCH_MOUSEID)
        return false;
      const int mx = static_cast<int>(std::lround(event.button.x * scaleX));
      const int my = static_cast<int>(std::lround(event.button.y * scaleY));
      context_->ProcessMouseMove(mx, my, mods);
      const int btn = (event.button.button == SDL_BUTTON_RIGHT) ? 1
                      : (event.button.button == SDL_BUTTON_MIDDLE) ? 2
                                                                   : 0;
      const bool hitInteractive = !context_->ProcessMouseButtonDown(btn, mods);
      return hitInteractive && (mainVisibleAtomic_.load() || menuBarVisibleAtomic_.load() ||
                                gameplayTouchVisibleAtomic_.load());
    }
    case SDL_EVENT_MOUSE_BUTTON_UP: {
      if (event.button.which == SDL_TOUCH_MOUSEID)
        return false;
      const int mx = static_cast<int>(std::lround(event.button.x * scaleX));
      const int my = static_cast<int>(std::lround(event.button.y * scaleY));
      context_->ProcessMouseMove(mx, my, mods);
      const int btn = (event.button.button == SDL_BUTTON_RIGHT) ? 1
                      : (event.button.button == SDL_BUTTON_MIDDLE) ? 2
                                                                   : 0;
      context_->ProcessMouseButtonUp(btn, mods);
      return false;
    }
    case SDL_EVENT_MOUSE_WHEEL:
      context_->ProcessMouseWheel(-event.wheel.y, mods);
      return false;
    case SDL_EVENT_FINGER_DOWN: {
      if (gameplayTouchVisibleAtomic_.load()) {
        // Multi-touch analog stick + 7 gameplay buttons remain driven by UserEventManager.
        return false;
      }
      if (!mainVisibleAtomic_.load() && !menuBarVisibleAtomic_.load()) {
        return false;
      }
      const int tx = static_cast<int>(std::lround(event.tfinger.x * static_cast<float>(drawableW_)));
      const int ty = static_cast<int>(std::lround(event.tfinger.y * static_cast<float>(drawableH_)));
      context_->ProcessMouseMove(tx, ty, 0);
      // In RmlUi, ProcessMouseButtonDown returns false if event propagation was stopped by a listener.
      const bool stopped = !context_->ProcessMouseButtonDown(0, 0);
      return stopped;
    }
    case SDL_EVENT_FINGER_MOTION: {
      if (!gameplayTouchVisibleAtomic_.load() && (mainVisibleAtomic_.load() || menuBarVisibleAtomic_.load())) {
        const int tx = static_cast<int>(std::lround(event.tfinger.x * static_cast<float>(drawableW_)));
        const int ty = static_cast<int>(std::lround(event.tfinger.y * static_cast<float>(drawableH_)));
        context_->ProcessMouseMove(tx, ty, 0);
      }
      return false;
    }
    case SDL_EVENT_FINGER_UP: {
      if (!gameplayTouchVisibleAtomic_.load() && (mainVisibleAtomic_.load() || menuBarVisibleAtomic_.load())) {
        const int tx = static_cast<int>(std::lround(event.tfinger.x * static_cast<float>(drawableW_)));
        const int ty = static_cast<int>(std::lround(event.tfinger.y * static_cast<float>(drawableH_)));
        context_->ProcessMouseMove(tx, ty, 0);
        context_->ProcessMouseButtonUp(0, 0);
      }
      return false;
    }
    case SDL_EVENT_KEY_DOWN: {
      const Rml::Input::KeyIdentifier ki = TranslateSdlKey(event.key.key);
      if (ki != Rml::Input::KI_UNKNOWN) {
        context_->ProcessKeyDown(ki, mods);
      }
      return false;
    }
    case SDL_EVENT_KEY_UP: {
      const Rml::Input::KeyIdentifier ki = TranslateSdlKey(event.key.key);
      if (ki != Rml::Input::KI_UNKNOWN) {
        context_->ProcessKeyUp(ki, mods);
      }
      return false;
    }
    case SDL_EVENT_TEXT_INPUT:
      if (event.text.text && event.text.text[0] != '\0') {
        context_->ProcessTextInput(event.text.text);
      }
      return false;
    default:
      return false;
  }
}

void RmlUiManager::ApplySafeAreaVars() {
  if (!touchHudDoc_ && !mainMenuDoc_ && !scoreboardDoc_)
    return;
  const float w = static_cast<float>(std::max(1, winW_));
  const float h = static_cast<float>(std::max(1, winH_));
  const float insetL = std::clamp(static_cast<float>(safeRect_.x) / w * 100.0f, 0.0f, 8.0f);
  const float insetR =
      std::clamp(static_cast<float>(std::max(0, winW_ - (safeRect_.x + safeRect_.w))) / w * 100.0f,
                 0.0f, 8.0f);
  const float insetT = std::clamp(static_cast<float>(safeRect_.y) / h * 100.0f, 0.0f, 6.0f);
  const float insetB =
      std::clamp(static_cast<float>(std::max(0, winH_ - (safeRect_.y + safeRect_.h))) / h * 100.0f,
                 0.0f, 6.0f);

  auto applyPadding = [&](Rml::ElementDocument* doc) {
    if (!doc)
      return;
    if (Rml::Element* safe = doc->GetElementById("safe-root")) {
      char buf[64];
      std::snprintf(buf, sizeof(buf), "%.2f%%", insetT);
      safe->SetProperty("padding-top", buf);
      std::snprintf(buf, sizeof(buf), "%.2f%%", insetR);
      safe->SetProperty("padding-right", buf);
      std::snprintf(buf, sizeof(buf), "%.2f%%", insetB);
      safe->SetProperty("padding-bottom", buf);
      std::snprintf(buf, sizeof(buf), "%.2f%%", insetL);
      safe->SetProperty("padding-left", buf);
    }
  };
  applyPadding(mainMenuDoc_);
  applyPadding(scoreboardDoc_);
  applyPadding(touchHudDoc_);
}

void RmlUiManager::SyncMainMenuDom() {
  if (!mainMenuDoc_)
    return;

  RmlMainMenuState snap;
  {
    std::lock_guard<std::mutex> lock(stateMutex_);
    snap = mainMenuState_;
  }

  if (!snap.visible) {
    mainMenuDoc_->Hide();
    return;
  }

  std::string sig;
  for (const auto& it : snap.items) {
    sig += it.title + "|" + it.iconPath + ";";
  }

  if (sig != lastMainItemsSignature_) {
    lastMainItemsSignature_ = sig;
    if (Rml::Element* strip = mainMenuDoc_->GetElementById("menu-tiles")) {
      std::string rml;
      for (size_t i = 0; i < snap.items.size(); ++i) {
        const auto& item = snap.items[i];
        rml += "<div class=\"menu-tile\" id=\"menu-tile-" + std::to_string(i) + "\">";
        rml += "<img class=\"tile-icon\" src=\"" + NormalizeAssetAttr(item.iconPath) + "\"/>";
        rml += "<div class=\"tile-label\">" + EscapeRml(item.title) + "</div>";
        rml += "</div>";
      }
      strip->SetInnerRML(rml);

      for (size_t i = 0; i < snap.items.size(); ++i) {
        const std::string tileId = "menu-tile-" + std::to_string(i);
        if (Rml::Element* el = mainMenuDoc_->GetElementById(tileId)) {
          auto over = std::make_unique<TileHoverListener>(this, static_cast<int>(i));
          auto activate = std::make_unique<ActionListener>(
              this, RmlUiAction{RmlUiAction::Type::MainMenuActivate, static_cast<int>(i), 0});
          el->AddEventListener(Rml::EventId::Mouseover, over.get());
          el->AddEventListener(Rml::EventId::Mousedown, activate.get());
          listeners_->owned.push_back(std::move(over));
          listeners_->owned.push_back(std::move(activate));
        }
      }
    }
  }

  const int n = static_cast<int>(snap.items.size());
  const int sel = (n > 0) ? std::clamp(snap.selectedIndex, 0, n - 1) : 0;
  for (int i = 0; i < n; ++i) {
    const std::string tileId = "menu-tile-" + std::to_string(i);
    if (Rml::Element* el = mainMenuDoc_->GetElementById(tileId)) {
      el->SetClass("active", i == sel);
      el->SetClass("hovered", i == snap.hoveredIndex);
    }
  }

  if (n > 0) {
    const auto& cur = snap.items[sel];
    SetElementImageSrc(mainMenuDoc_, "hero-icon", cur.iconPath);
    SetElementText(mainMenuDoc_, "hero-badge-title", cur.title);
    SetElementText(mainMenuDoc_, "hero-title", cur.title);
    SetElementText(mainMenuDoc_, "hero-desc", cur.desc);
  }

  SetElementText(mainMenuDoc_, "music-track-title", snap.trackTitle);
  SetElementText(mainMenuDoc_, "music-hint-bottom", "[Tab / M] " + snap.trackTitle);
  if (Rml::Element* pill = mainMenuDoc_->GetElementById("music-pill")) {
    pill->SetClass("hovered", snap.hoveredMusicPill);
  }

  if (Rml::Element* badge = mainMenuDoc_->GetElementById("career-badge")) {
    const bool hasCareer = !snap.activeCareerText.empty();
    SetElementDisplayed(badge, hasCareer);
    if (hasCareer) {
      SetElementText(mainMenuDoc_, "career-badge-text", snap.activeCareerText);
    }
  }

  SetElementText(mainMenuDoc_, "legend-text",
                 snap.navHint + "  |  " + snap.confirmHint + "  |  " + snap.backHint);

  mainMenuDoc_->Show();
}

void RmlUiManager::SyncScoreboardDom() {
  if (!scoreboardDoc_)
    return;

  RmlScoreboardState snap;
  bool fpsOn = false;
  {
    std::lock_guard<std::mutex> lock(stateMutex_);
    snap = scoreboardState_;
    fpsOn = fpsVisible_;
  }

  if (!snap.visible && !snap.telemetryVisible && !fpsOn) {
    scoreboardDoc_->Hide();
    return;
  }

  if (Rml::Element* fpsEl = scoreboardDoc_->GetElementById("fps-pill")) {
    SetElementBlockDisplayed(fpsEl, fpsOn);
    if (fpsOn) {
      const std::string& pillText =
          !lastPerfPillText_.empty() ? lastPerfPillText_
                                     : std::string("-- FPS | CPU --% | GPU --% | RAM --M");
      fpsEl->SetInnerRML(EscapeRml(pillText));
      fpsEl->SetClass("fps-mid", displayedFps_ >= 30 && displayedFps_ < 50);
      fpsEl->SetClass("fps-low", displayedFps_ > 0 && displayedFps_ < 30);
    }
  }

  if (Rml::Element* board = scoreboardDoc_->GetElementById("scoreboard-pill")) {
    SetElementDisplayed(board, snap.visible);
  }
  if (snap.visible) {
    SetElementImageSrc(scoreboardDoc_, "sb-league-logo", snap.leagueLogo);
    SetElementImageSrc(scoreboardDoc_, "sb-home-logo", snap.homeLogo);
    SetElementImageSrc(scoreboardDoc_, "sb-away-logo", snap.awayLogo);
    SetElementImageSrc(scoreboardDoc_, "sb-tv-logo", snap.tvLogo);
    SetElementText(scoreboardDoc_, "sb-clock", snap.clockText);
    SetElementText(scoreboardDoc_, "sb-home-name", snap.homeName);
    SetElementText(scoreboardDoc_, "sb-away-name", snap.awayName);
    SetElementText(scoreboardDoc_, "sb-home-goals", std::to_string(snap.homeGoals));
    SetElementText(scoreboardDoc_, "sb-away-goals", std::to_string(snap.awayGoals));

    if (Rml::Element* netEl = scoreboardDoc_->GetElementById("sb-net-pill")) {
      const bool hasNet = !snap.netStatus.empty();
      SetElementBlockDisplayed(netEl, hasNet);
      if (hasNet) {
        netEl->SetInnerRML(EscapeRml(snap.netStatus));
        netEl->SetClass("warn", snap.netStatusLevel > 0);
      }
    }

    if (Rml::Element* penEl = scoreboardDoc_->GetElementById("sb-pen-pill")) {
      const bool hasPen = !snap.shootoutText.empty();
      SetElementBlockDisplayed(penEl, hasPen);
      if (hasPen) {
        penEl->SetInnerRML(EscapeRml(snap.shootoutText));
      }
    }

    if (Rml::Element* repEl = scoreboardDoc_->GetElementById("sb-replay-pill")) {
      const bool hasRep = !snap.replayBadge.empty();
      SetElementBlockDisplayed(repEl, hasRep);
      if (hasRep) {
        repEl->SetInnerRML(EscapeRml(snap.replayBadge));
      }
    }

    auto applyMentality = [&](const char* prefix, int level) {
      for (int i = 0; i < 5; ++i) {
        const std::string id = std::string(prefix) + std::to_string(i);
        if (Rml::Element* pip = scoreboardDoc_->GetElementById(id.c_str())) {
          const int threshold = i - 2;  // -2, -1, 0, +1, +2
          bool active = false;
          if (level == 0)
            active = (threshold == 0);
          else if (level < 0)
            active = (threshold <= 0 && threshold >= level);
          else
            active = (threshold >= 0 && threshold <= level);
          pip->SetClass("m-def", active && threshold < 0);
          pip->SetClass("m-mid", active && threshold == 0);
          pip->SetClass("m-att", active && threshold > 0);
          pip->SetClass("m-off", !active);
        }
      }
    };
    if (Rml::Element* homeBar = scoreboardDoc_->GetElementById("sb-home-mentality")) {
      SetElementDisplayed(homeBar, snap.showMentality);
      if (snap.showMentality)
        applyMentality("sb-hm-", snap.homeMentality);
    }
    if (Rml::Element* awayBar = scoreboardDoc_->GetElementById("sb-away-mentality")) {
      SetElementDisplayed(awayBar, snap.showMentality);
      if (snap.showMentality)
        applyMentality("sb-am-", snap.awayMentality);
    }
  }

  if (Rml::Element* telCard = scoreboardDoc_->GetElementById("telemetry-card")) {
    SetElementBlockDisplayed(telCard, snap.telemetryVisible);
    if (snap.telemetryVisible) {
      for (int i = 0; i < 6; ++i) {
        const std::string lineId = "telemetry-line-" + std::to_string(i);
        SetElementText(scoreboardDoc_, lineId.c_str(), snap.telemetryLines[i]);
      }
    }
  }

  scoreboardDoc_->Show();
}

void RmlUiManager::SyncTouchHudDom() {
  if (!touchHudDoc_)
    return;

  RmlTouchHudState state;
  bool forcePlace = false;
  {
    std::lock_guard<std::mutex> lock(stateMutex_);
    state = touchHudState_;
    forcePlace = !touchLayoutPlaced_;
  }

  if (!state.gameplayVisible && !state.menuBarVisible) {
    prevGameplayVisible_ = false;
    prevAcademyGkVisible_ = false;
    prevTouchContext_ = -1;
    touchHudDoc_->Hide();
    return;
  }

  const auto& snap = state.snap;
  Rml::Element* gp = touchHudDoc_->GetElementById("gameplay-touch-layer");
  if (gp) {
    SetElementBlockDisplayed(gp, state.gameplayVisible);
  }
  if (state.gameplayVisible) {
    const TouchControlLayout L = UserEventManager::GetInstance().GetTouchControlLayout();
    const bool needFullLayout = forcePlace || !prevGameplayVisible_;

    auto placeBox = [&](const char* id, float xPct, float yPct, float wPct, float hPct) {
      if (Rml::Element* el = touchHudDoc_->GetElementById(id)) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%.2f%%", xPct);
        el->SetProperty("left", buf);
        std::snprintf(buf, sizeof(buf), "%.2f%%", yPct);
        el->SetProperty("top", buf);
        std::snprintf(buf, sizeof(buf), "%.2f%%", wPct);
        el->SetProperty("width", buf);
        std::snprintf(buf, sizeof(buf), "%.2f%%", hPct);
        el->SetProperty("height", buf);
      }
    };

    if (needFullLayout) {
      for (int i = 0; i < 5; ++i) {
        const std::string id = "touch-action-" + std::to_string(i);
        const float bw = L.btnW[i] * 100.0f;
        const float bh = L.btnH[i] * 100.0f;
        placeBox(id.c_str(), L.btnCx[i] * 100.0f - bw * 0.5f, L.btnCy[i] * 100.0f - bh * 0.5f,
                 bw, bh);
      }
      placeBox("touch-pause-btn", L.pauseX * 100.0f, L.pauseY * 100.0f, L.pauseW * 100.0f,
               L.pauseH * 100.0f);
    }

    const int ctxInt = static_cast<int>(snap.context);
    if (needFullLayout || ctxInt != prevTouchContext_) {
      const bool isDefense = (snap.context == TouchGameplayContext::Defense);
      if (gp) {
        gp->SetClass("mode-defense", isDefense);
        gp->SetClass("mode-attack", !isDefense);
      }
      for (int i = 0; i < 5; ++i) {
        const std::string iconId = "touch-icon-" + std::to_string(i);
        const std::string lblId = "touch-label-" + std::to_string(i);
        SetElementImageSrc(touchHudDoc_, iconId.c_str(), state.btnIcons[i]);
        SetElementText(touchHudDoc_, lblId.c_str(), state.btnLabels[i]);
      }
      prevTouchContext_ = ctxInt;
    }

    if (needFullLayout || state.setPieceTitle != prevSetPieceTitle_) {
      if (Rml::Element* spBanner = touchHudDoc_->GetElementById("touch-setpiece-banner")) {
        const bool showSp = !state.setPieceTitle.empty();
        SetElementDisplayed(spBanner, showSp);
        if (showSp) {
          SetElementText(touchHudDoc_, "touch-setpiece-title", state.setPieceTitle);
          SetElementText(touchHudDoc_, "touch-setpiece-hint", state.setPieceHint);
        }
      }
      prevSetPieceTitle_ = state.setPieceTitle;
    }

    const bool stickMoved =
        needFullLayout || std::fabs(snap.stickAnchorX - prevStickAnchorX_) > 0.002f ||
        std::fabs(snap.stickAnchorY - prevStickAnchorY_) > 0.002f ||
        std::fabs(snap.stickX - prevStickX_) > 0.004f ||
        std::fabs(snap.stickY - prevStickY_) > 0.004f;
    if (stickMoved) {
      const float anchorXPct = snap.stickAnchorX * 100.0f;
      const float anchorYPct = snap.stickAnchorY * 100.0f;
      const float baseW = L.stickRx * 200.0f;
      const float baseH = L.stickRy * 200.0f;
      if (needFullLayout || std::fabs(snap.stickAnchorX - prevStickAnchorX_) > 0.002f ||
          std::fabs(snap.stickAnchorY - prevStickAnchorY_) > 0.002f) {
        placeBox("touch-stick-base", anchorXPct - baseW * 0.5f, anchorYPct - baseH * 0.5f, baseW,
                 baseH);
      }
      if (Rml::Element* knob = touchHudDoc_->GetElementById("touch-stick-knob")) {
        const float kw = L.stickKnobW * 100.0f;
        const float kh = L.stickKnobH * 100.0f;
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%.2f%%",
                      anchorXPct - kw * 0.5f + snap.stickX * 4.8f * L.aspectScale);
        knob->SetProperty("left", buf);
        std::snprintf(buf, sizeof(buf), "%.2f%%", anchorYPct - kh * 0.5f - snap.stickY * 8.4f);
        knob->SetProperty("top", buf);
        if (needFullLayout) {
          std::snprintf(buf, sizeof(buf), "%.2f%%", kw);
          knob->SetProperty("width", buf);
          std::snprintf(buf, sizeof(buf), "%.2f%%", kh);
          knob->SetProperty("height", buf);
        }
      }
      prevStickAnchorX_ = snap.stickAnchorX;
      prevStickAnchorY_ = snap.stickAnchorY;
      prevStickX_ = snap.stickX;
      prevStickY_ = snap.stickY;
    }

    for (int i = 0; i < 5; ++i) {
      const int swipeInt = static_cast<int>(snap.btnSwipe[i]);
      const bool visActive = snap.btnActive[i] && !snap.btnLocked[i];
      if (needFullLayout || visActive != prevBtnActive_[i] || snap.btnLocked[i] != prevBtnLocked_[i] ||
          swipeInt != prevBtnSwipe_[i]) {
        const std::string id = "touch-action-" + std::to_string(i);
        if (Rml::Element* el = touchHudDoc_->GetElementById(id)) {
          el->SetClass("active", visActive);
          el->SetClass("locked", snap.btnLocked[i]);
          el->SetClass("swipe-up", visActive && snap.btnSwipe[i] == TouchSwipeDir::Up);
          el->SetClass("swipe-right", visActive && snap.btnSwipe[i] == TouchSwipeDir::Right);
          el->SetClass("swipe-down", visActive && snap.btnSwipe[i] == TouchSwipeDir::Down);
          el->SetClass("swipe-left", visActive && snap.btnSwipe[i] == TouchSwipeDir::Left);
        }
        prevBtnActive_[i] = visActive;
        prevBtnLocked_[i] = snap.btnLocked[i];
        prevBtnSwipe_[i] = swipeInt;
      }
    }

    if (needFullLayout || state.swipeCallout != prevSwipeCallout_) {
      if (Rml::Element* callout = touchHudDoc_->GetElementById("touch-swipe-callout")) {
        const bool showCallout = !state.swipeCallout.empty();
        SetElementBlockDisplayed(callout, showCallout);
        if (showCallout) {
          callout->SetInnerRML(EscapeRml(state.swipeCallout));
        }
      }
      prevSwipeCallout_ = state.swipeCallout;
    }

    const size_t nDots = snap.swipeTrailActive ? snap.swipeTrail.size() : 0;
    for (int i = 0; i < 14; ++i) {
      const std::string dotId = "touch-swipe-dot-" + std::to_string(i);
      if (Rml::Element* dot = touchHudDoc_->GetElementById(dotId)) {
        if (i < static_cast<int>(nDots)) {
          SetElementBlockDisplayed(dot, true);
          char buf[32];
          std::snprintf(buf, sizeof(buf), "%.2f%%", snap.swipeTrail[i].x * 100.0f);
          dot->SetProperty("left", buf);
          std::snprintf(buf, sizeof(buf), "%.2f%%", snap.swipeTrail[i].y * 100.0f);
          dot->SetProperty("top", buf);
        } else {
          SetElementBlockDisplayed(dot, false);
        }
      }
    }

    if (needFullLayout || state.academyGkVisible != prevAcademyGkVisible_) {
      if (Rml::Element* gk = touchHudDoc_->GetElementById("touch-gk-btn")) {
        SetElementDisplayed(gk, state.academyGkVisible);
        if (state.academyGkVisible) {
          placeBox("touch-gk-btn", L.gkX * 100.0f, L.gkY * 100.0f, L.gkW * 100.0f, L.gkH * 100.0f);
        }
      }
      prevAcademyGkVisible_ = state.academyGkVisible;
    }

    {
      std::lock_guard<std::mutex> lock(stateMutex_);
      touchLayoutPlaced_ = true;
    }
    prevGameplayVisible_ = true;
  } else {
    prevGameplayVisible_ = false;
    prevAcademyGkVisible_ = false;
    prevTouchContext_ = -1;
  }

  if (Rml::Element* bar = touchHudDoc_->GetElementById("menu-touch-bar")) {
    SetElementDisplayed(bar, state.menuBarVisible);
  }

  touchHudDoc_->Show();
}

void RmlUiManager::SyncDocumentsOnRenderThread() {
  bool syncMain = false;
  bool syncBoard = false;
  bool syncTouch = false;
  bool syncSafe = false;
  {
    std::lock_guard<std::mutex> lock(stateMutex_);
    syncMain = mainMenuDirty_;
    syncBoard = scoreboardDirty_;
    syncTouch = touchHudDirty_;
    syncSafe = safeAreaDirty_;
    mainMenuDirty_ = false;
    scoreboardDirty_ = false;
    touchHudDirty_ = false;
    safeAreaDirty_ = false;
  }

  if (syncSafe) {
    ApplySafeAreaVars();
  }
  if (syncMain) {
    SyncMainMenuDom();
  }
  if (syncBoard) {
    SyncScoreboardDom();
  }
  if (syncTouch) {
    SyncTouchHudDom();
  }
}

void RmlUiManager::PrepareFrameOnRenderThread(int drawableW, int drawableH) {
  if (!initialized_.load() || !context_ || !renderInterface_) {
    return;
  }
  if (drawableW <= 0 || drawableH <= 0) {
    return;
  }
  if (fpsVisibleAtomic_.load()) {
    const uint64_t nowMs = SDL_GetTicks();
    if (fpsWindowStartMs_ == 0 || nowMs < fpsWindowStartMs_ || (nowMs - fpsWindowStartMs_) > 2500) {
      fpsWindowStartMs_ = nowMs;
      fpsFrameCount_ = 0;
      accumRenderWorkMs_ = 0.0;
    }
    ++fpsFrameCount_;
    const uint64_t elapsedMs = nowMs - fpsWindowStartMs_;
    if (elapsedMs >= 500) {
      const int measured = std::clamp(
          static_cast<int>(std::lround(static_cast<double>(fpsFrameCount_) * 1000.0 /
                                       static_cast<double>(elapsedMs))),
          1, 999);
      const double avgRenderMs = accumRenderWorkMs_ / static_cast<double>(std::max(1u, fpsFrameCount_));
      const int rawGpuPct =
          std::clamp(static_cast<int>(std::lround((avgRenderMs / 16.6667) * 100.0)), 0, 99);
      displayedGpuPct_ = (displayedGpuPct_ > 0)
                             ? static_cast<int>(std::lround(displayedGpuPct_ * 0.6 + rawGpuPct * 0.4))
                             : rawGpuPct;

      int cpuPct = displayedCpuPct_;
      int ramMb = displayedRamMb_;
      SampleProcessCpuAndRam(nowMs, accumRenderWorkMs_, elapsedMs, prevCpuWallMs_, prevCpuProcUs_,
                             cpuPct, ramMb);
      displayedCpuPct_ = cpuPct;
      displayedRamMb_ = ramMb;

      fpsWindowStartMs_ = nowMs;
      fpsFrameCount_ = 0;
      accumRenderWorkMs_ = 0.0;
      displayedFps_ = measured;

      char perfBuf[96];
      std::snprintf(perfBuf, sizeof(perfBuf), "%d FPS | CPU %d%% | GPU %d%% | RAM %dM",
                    displayedFps_, displayedCpuPct_, displayedGpuPct_, displayedRamMb_);
      const std::string newText(perfBuf);
      if (newText != lastPerfPillText_) {
        lastPerfPillText_ = newText;
        std::lock_guard<std::mutex> lock(stateMutex_);
        scoreboardDirty_ = true;
      }
    }
  } else {
    fpsWindowStartMs_ = 0;
    fpsFrameCount_ = 0;
    accumRenderWorkMs_ = 0.0;
  }
#ifdef GF_ANDROID_LITE
  // Throttle RmlUi DOM/layout updates to ~20 Hz during live gameplay on Android Lite
  // (menus still update immediately when mainMenuVisible is active).
  static uint64_t s_lastLiteUiUpdateMs = 0;
  const uint64_t uiNowMs = SDL_GetTicks();
  if (mainVisibleAtomic_.load() || s_lastLiteUiUpdateMs == 0 ||
      uiNowMs >= s_lastLiteUiUpdateMs + 50 || uiNowMs < s_lastLiteUiUpdateMs) {
    s_lastLiteUiUpdateMs = uiNowMs;
    SyncDocumentsOnRenderThread();
    context_->Update();
  }
#else
  SyncDocumentsOnRenderThread();
  context_->Update();
#endif
}

void RmlUiManager::ReportRenderTimingOnRenderThread(double renderWorkMs) {
  if (fpsVisibleAtomic_.load() && renderWorkMs >= 0.0 && renderWorkMs < 500.0) {
    accumRenderWorkMs_ += renderWorkMs;
  }
}

void RmlUiManager::RenderOnRenderThread(int drawableW, int drawableH) {
  if (!initialized_.load() || !context_ || !renderInterface_) {
    return;
  }
  if (drawableW <= 0 || drawableH <= 0) {
    return;
  }
  renderInterface_->BeginFrame(drawableW, drawableH);
  context_->Render();
  renderInterface_->EndFrame();
}

void RmlUiManager::UpdateAndRenderOnRenderThread(int drawableW, int drawableH) {
  PrepareFrameOnRenderThread(drawableW, drawableH);
  RenderOnRenderThread(drawableW, drawableH);
}

void RmlUiManager::FlushDeferredDestroysOnRenderThread() {
  if (renderInterface_) {
    renderInterface_->FlushDeferredDestroys();
  }
}

bool RmlUiManager::HasVisibleDocuments() const {
  if (!initialized_.load()) {
    return false;
  }
  return mainVisibleAtomic_.load() || scoreboardVisibleAtomic_.load() ||
         fpsVisibleAtomic_.load() || gameplayTouchVisibleAtomic_.load() ||
         menuBarVisibleAtomic_.load();
}

void RmlUiManager::SetMainMenuState(const RmlMainMenuState& state) {
  {
    std::lock_guard<std::mutex> lock(stateMutex_);
    mainMenuState_ = state;
    mainMenuDirty_ = true;
  }
  mainVisibleAtomic_.store(state.visible);
}

void RmlUiManager::HideMainMenu() {
  {
    std::lock_guard<std::mutex> lock(stateMutex_);
    mainMenuState_.visible = false;
    mainMenuDirty_ = true;
  }
  mainVisibleAtomic_.store(false);
}

void RmlUiManager::SetScoreboardState(const RmlScoreboardState& state) {
  bool anyVisible = false;
  {
    std::lock_guard<std::mutex> lock(stateMutex_);
    const bool changed =
        scoreboardState_.visible != state.visible ||
        scoreboardState_.clockText != state.clockText ||
        scoreboardState_.homeName != state.homeName ||
        scoreboardState_.awayName != state.awayName ||
        scoreboardState_.homeLogo != state.homeLogo ||
        scoreboardState_.awayLogo != state.awayLogo ||
        scoreboardState_.leagueLogo != state.leagueLogo ||
        scoreboardState_.tvLogo != state.tvLogo ||
        scoreboardState_.netStatus != state.netStatus ||
        scoreboardState_.netStatusLevel != state.netStatusLevel ||
        scoreboardState_.homeGoals != state.homeGoals ||
        scoreboardState_.awayGoals != state.awayGoals ||
        scoreboardState_.homeMentality != state.homeMentality ||
        scoreboardState_.awayMentality != state.awayMentality ||
        scoreboardState_.showMentality != state.showMentality ||
        scoreboardState_.replayBadge != state.replayBadge ||
        scoreboardState_.shootoutText != state.shootoutText;
    if (changed) {
      const bool prevTel = scoreboardState_.telemetryVisible;
      const auto prevTelLines = scoreboardState_.telemetryLines;
      scoreboardState_ = state;
      scoreboardState_.telemetryVisible = prevTel;
      scoreboardState_.telemetryLines = prevTelLines;
      scoreboardDirty_ = true;
    }
    anyVisible = scoreboardState_.visible || scoreboardState_.telemetryVisible;
  }
  scoreboardVisibleAtomic_.store(anyVisible);
}

void RmlUiManager::SetScoreboardVisibility(bool visible) {
  bool anyVisible = false;
  {
    std::lock_guard<std::mutex> lock(stateMutex_);
    if (scoreboardState_.visible != visible) {
      scoreboardState_.visible = visible;
      scoreboardDirty_ = true;
    }
    anyVisible = scoreboardState_.visible || scoreboardState_.telemetryVisible;
  }
  scoreboardVisibleAtomic_.store(anyVisible);
}

void RmlUiManager::SetTelemetryState(bool visible, const std::array<std::string, 6>& lines) {
  bool anyVisible = false;
  {
    std::lock_guard<std::mutex> lock(stateMutex_);
    scoreboardState_.telemetryVisible = visible;
    scoreboardState_.telemetryLines = lines;
    scoreboardDirty_ = true;
    anyVisible = scoreboardState_.visible || scoreboardState_.telemetryVisible;
  }
  scoreboardVisibleAtomic_.store(anyVisible);
}

void RmlUiManager::SetFpsCounterVisible(bool visible) {
  {
    std::lock_guard<std::mutex> lock(stateMutex_);
    if (fpsVisible_ != visible) {
      fpsVisible_ = visible;
      scoreboardDirty_ = true;
    }
  }
  fpsVisibleAtomic_.store(visible);
}

void RmlUiManager::UpdateGameplayTouchState(bool visible, bool academyGkVisible,
                                            const TouchVisualSnapshot& snap,
                                            const std::array<std::string, 5>& labels,
                                            const std::array<std::string, 5>& icons,
                                            const std::string& swipeCallout,
                                            const std::string& setPieceTitle,
                                            const std::string& setPieceHint) {
  {
    std::lock_guard<std::mutex> lock(stateMutex_);
    const auto& cur = touchHudState_.snap;
    bool changed = (touchHudState_.gameplayVisible != visible) ||
                   (touchHudState_.academyGkVisible != academyGkVisible) ||
                   (cur.context != snap.context) ||
                   (cur.swipeTrailActive != snap.swipeTrailActive) ||
                   (cur.swipeTrail.size() != snap.swipeTrail.size()) ||
                   (std::fabs(snap.stickAnchorX - cur.stickAnchorX) > 0.002f) ||
                   (std::fabs(snap.stickAnchorY - cur.stickAnchorY) > 0.002f) ||
                   (std::fabs(snap.stickX - cur.stickX) > 0.004f) ||
                   (std::fabs(snap.stickY - cur.stickY) > 0.004f) ||
                   (touchHudState_.swipeCallout != swipeCallout) ||
                   (touchHudState_.setPieceTitle != setPieceTitle) ||
                   (touchHudState_.setPieceHint != setPieceHint);
    for (int i = 0; i < 4 && !changed; ++i) {
      if (cur.btnActive[i] != snap.btnActive[i] || cur.btnSwipe[i] != snap.btnSwipe[i] ||
          touchHudState_.btnLabels[i] != labels[i] || touchHudState_.btnIcons[i] != icons[i]) {
        changed = true;
      }
    }
    if (!changed) {
      return;
    }
    touchHudState_.gameplayVisible = visible;
    touchHudState_.academyGkVisible = academyGkVisible;
    touchHudState_.snap = snap;
    touchHudState_.btnLabels = labels;
    touchHudState_.btnIcons = icons;
    touchHudState_.swipeCallout = swipeCallout;
    touchHudState_.setPieceTitle = setPieceTitle;
    touchHudState_.setPieceHint = setPieceHint;
    touchHudDirty_ = true;
  }
  gameplayTouchVisibleAtomic_.store(visible);
}

void RmlUiManager::UpdateMenuTouchBarState(bool visible) {
  {
    std::lock_guard<std::mutex> lock(stateMutex_);
    if (touchHudState_.menuBarVisible != visible) {
      touchHudState_.menuBarVisible = visible;
      touchHudDirty_ = true;
    }
  }
  menuBarVisibleAtomic_.store(visible);
}

void RmlUiManager::PushAction(const RmlUiAction& action) {
  std::lock_guard<std::mutex> lock(actionMutex_);
  if (pendingActions_.size() < 64) {
    pendingActions_.push_back(action);
  }
}

std::vector<RmlUiAction> RmlUiManager::PopActions() {
  std::lock_guard<std::mutex> lock(actionMutex_);
  std::vector<RmlUiAction> out;
  out.swap(pendingActions_);
  return out;
}

std::vector<RmlUiAction> RmlUiManager::PopMainMenuActions() {
  std::lock_guard<std::mutex> lock(actionMutex_);
  std::vector<RmlUiAction> out;
  std::vector<RmlUiAction> keep;
  for (const auto& a : pendingActions_) {
    if (a.type == RmlUiAction::Type::MainMenuHover ||
        a.type == RmlUiAction::Type::MainMenuActivate ||
        a.type == RmlUiAction::Type::MainMenuMusicClick) {
      out.push_back(a);
    } else {
      keep.push_back(a);
    }
  }
  pendingActions_.swap(keep);
  return out;
}

std::vector<RmlUiAction> RmlUiManager::PopMenuTouchBarActions() {
  std::lock_guard<std::mutex> lock(actionMutex_);
  std::vector<RmlUiAction> out;
  std::vector<RmlUiAction> keep;
  for (const auto& a : pendingActions_) {
    if (a.type == RmlUiAction::Type::MenuTouchDir ||
        a.type == RmlUiAction::Type::MenuTouchConfirm ||
        a.type == RmlUiAction::Type::MenuTouchBack ||
        a.type == RmlUiAction::Type::MenuTouchR1) {
      out.push_back(a);
    } else {
      keep.push_back(a);
    }
  }
  pendingActions_.swap(keep);
  return out;
}

std::vector<RmlUiAction> RmlUiManager::PopGameplayHudActions() {
  std::lock_guard<std::mutex> lock(actionMutex_);
  std::vector<RmlUiAction> out;
  std::vector<RmlUiAction> keep;
  for (const auto& a : pendingActions_) {
    if (a.type == RmlUiAction::Type::GameplayPause ||
        a.type == RmlUiAction::Type::GameplayToggleGk) {
      out.push_back(a);
    } else {
      keep.push_back(a);
    }
  }
  pendingActions_.swap(keep);
  return out;
}

}  // namespace blunted

#endif  // GF_USE_RMLUI
