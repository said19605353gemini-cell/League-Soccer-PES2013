#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef SDL_MAIN_HANDLED
#define SDL_MAIN_HANDLED
#endif

#include <SDL3/SDL.h>
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include <miniz.h>

#include "base/properties.hpp"
#include "gamedefines.hpp"
#include "hid/controlpresets.hpp"
#include "hid/deviceidentity.hpp"
#include "hid/ihidevice.hpp"
#include "hid/stickinput.hpp"
#include "hid/universal_pad.hpp"

#pragma comment(lib, "comctl32.lib")
#pragma comment(linker, \
    "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' " \
    "processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

namespace {

namespace fs = std::filesystem;

constexpr int kJoystickMaxButtons = 32;
constexpr int kJoystickMaxAxes = 16;

bool g_sdlReady = false;

std::wstring Utf8ToWide(const std::string& utf8) {
  if (utf8.empty())
    return L"";
  int len = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, nullptr, 0);
  if (len <= 0)
    return std::wstring(utf8.begin(), utf8.end());
  std::wstring out(static_cast<size_t>(len - 1), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, out.data(), len);
  return out;
}

fs::path GetExeDir() {
  wchar_t buf[MAX_PATH] = {0};
  GetModuleFileNameW(nullptr, buf, MAX_PATH);
  return fs::path(buf).parent_path();
}

fs::path ResolveGameDir() {
  fs::path exeDir = GetExeDir();
  if (fs::exists(exeDir / "gameplayfootball.exe"))
    return exeDir;
  if (fs::exists(exeDir / "build-win" / "Release" / "gameplayfootball.exe"))
    return exeDir / "build-win" / "Release";
  return exeDir;
}

fs::path ResolveConfigPath(const fs::path& gameDir) {
  if (fs::exists(gameDir / "football.config"))
    return gameDir / "football.config";
  if (fs::exists(GetExeDir() / "football.config"))
    return GetExeDir() / "football.config";
  return gameDir / "football.config";
}

fs::path ResolveUiArtDir(const fs::path& gameDir) {
  const fs::path candidates[] = {
      gameDir / "media" / "config_ui",
      GetExeDir() / "data" / "media" / "config_ui",
      GetExeDir() / "media" / "config_ui",
      GetExeDir() / "config_ui",
  };
  for (const auto& c : candidates) {
    if (fs::exists(c / "controller_xbox.ktx2") || fs::exists(c / "controller_xbox.bmp"))
      return c;
  }
  return {};
}

bool InitSdlStatic() {
  SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
  if (SDL_Init(SDL_INIT_JOYSTICK | SDL_INIT_GAMEPAD)) {
    g_sdlReady = true;
    return true;
  }
  g_sdlReady = false;
  return false;
}

struct JoystickEntry {
  int deviceIndex = 0;  // SDL3 SDL_JoystickID
  std::string name;
  std::string guid;
  std::string identifier;
  SDL_Joystick* handle = nullptr;
  int numAxes = 0;
  int numButtons = 0;
  int numHats = 0;
  short axisRest[kJoystickMaxAxes] = {};
  int defaultRawXInput[e_ControllerButton_Size] = {};
  int defaultRawDirectInput[e_ControllerButton_Size] = {};
  bool isGameController = false;
};

struct ResolutionItem {
  int w;
  int h;
  const wchar_t* label;
};

const ResolutionItem kResolutions[] = {
    {1280, 720, L"1280 x 720 (HD 16:9)"},
    {1366, 768, L"1366 x 768 (Laptop HD)"},
    {1600, 900, L"1600 x 900 (HD+)"},
    {1920, 1080, L"1920 x 1080 (Full HD)"},
    {2560, 1440, L"2560 x 1440 (2K QHD)"},
    {3840, 2160, L"3840 x 2160 (4K UHD)"},
};

const wchar_t* kLocaleNames[] = {
    L"T\u00fcrk\u00e7e (tr)", L"English (en)", L"Deutsch (de)",
    L"Espa\u00f1ol (es)",      L"Fran\u00e7ais (fr)", L"Portugu\u00eas (pt)",
};
const char* kLocaleCodes[] = {"tr", "en", "de", "es", "fr", "pt"};

const wchar_t* kControllerSlotNames[e_ControllerButton_Size] = {
    L"Yukar\u0131 Y\u00f6n (L)",     L"Sa\u011f Y\u00f6n (L)",
    L"A\u015fa\u011f\u0131 Y\u00f6n (L)", L"Sol Y\u00f6n (L)",
    L"\u00dcst Tu\u015f (Y / \u00dc\u00e7gen)", L"Sa\u011f Tu\u015f (B / Daire)",
    L"Alt Tu\u015f (A / \u00c7arp\u0131)",     L"Sol Tu\u015f (X / Kare)",
    L"Sol \u00dcst (L1 / LB)",       L"Sol Tetik (L2 / LT)",
    L"Sa\u011f \u00dcst (R1 / RB)",  L"Sa\u011f Tetik (R2 / RT)",
    L"Back / Select",                L"Start / Men\u00fc",
};

const wchar_t* kButtonFunctionNames[e_ButtonFunction_Size] = {
    L"Yukar\u0131 Y\u00f6n",
    L"Sa\u011f Y\u00f6n",
    L"A\u015fa\u011f\u0131 Y\u00f6n",
    L"Sol Y\u00f6n",
    L"Ara Pas (W / Y)",
    L"Orta / Uzun Pas (A / B)",
    L"K\u0131sa Pas / Pres (S / A)",
    L"\u015eut / Tak\u0131m Presi (D / X)",
    L"Kaleci \u00c7\u0131k\u0131\u015f\u0131",
    L"Kayarak M\u00fcdahale",
    L"Bire Bir Pres",
    L"Tak\u0131m Presi",
    L"Oyuncu De\u011fi\u015ftir (L1 / Q)",
    L"\u00d6zel Hareket (L2 / Z)",
    L"H\u0131zl\u0131 Ko\u015fu (R1 / E)",
    L"Yava\u015f S\u00fcr\u00fc\u015f / Plase (R2 / C)",
    L"Select / Geri",
    L"Start / Men\u00fc",
};

const wchar_t* kDefaultKeyboardLabels[e_ButtonFunction_Size] = {
    L"Yukar\u0131 Ok", L"Sa\u011f Ok", L"A\u015fa\u011f\u0131 Ok", L"Sol Ok",
    L"W", L"A", L"S", L"D",
    L"W", L"A", L"S", L"D",
    L"Q", L"Z", L"E", L"C",
    L"BackSpace / F1", L"Return / Esc",
};

std::wstring FormatRawGamepadBinding(int mapping) {
  int axis = 0, sign = 0;
  if (stickinput::DecodeAxisBinding(mapping, &axis, &sign)) {
    wchar_t buf[48];
    const wchar_t* axisName = (axis == 0) ? L"X Ekseni" : ((axis == 1) ? L"Y Ekseni" : L"Eksen");
    if (axis <= 1)
      swprintf_s(buf, L"%s %c", axisName, (sign > 0) ? L'+' : L'-');
    else
      swprintf_s(buf, L"Eksen %d %c", axis, (sign > 0) ? L'+' : L'-');
    return buf;
  }
  wchar_t buf[48];
  swprintf_s(buf, L"D\u00fc\u011fme %d", mapping);
  return buf;
}

int VkToSdlScancode(WPARAM vk) {
  if (vk >= 'A' && vk <= 'Z')
    return 4 + static_cast<int>(vk - 'A');
  if (vk >= '1' && vk <= '9')
    return 30 + static_cast<int>(vk - '1');
  if (vk == '0')
    return 39;
  switch (vk) {
    case VK_RETURN: return 40;
    case VK_ESCAPE: return 41;
    case VK_BACK: return 42;
    case VK_TAB: return 43;
    case VK_SPACE: return 44;
    case VK_RIGHT: return 79;
    case VK_LEFT: return 80;
    case VK_DOWN: return 81;
    case VK_UP: return 82;
    case VK_LSHIFT: case VK_SHIFT: return 225;
    case VK_LCONTROL: case VK_CONTROL: return 224;
    case VK_LMENU: case VK_MENU: return 226;
    case VK_RSHIFT: return 229;
    case VK_RCONTROL: return 228;
    default: return 0;
  }
}

enum ControlId {
  IDC_TAB = 1000,
  IDC_BTN_OK = 1001,
  IDC_BTN_LAUNCH = 1002,
  IDC_BTN_CANCEL = 1003,
  IDC_LBL_STATUS = 1004,

  // Tab 0: Görüntü
  IDC_CB_RESOLUTION = 1101,
  IDC_CB_BPP = 1102,
  IDC_CHK_FULLSCREEN = 1103,
  IDC_CHK_VSYNC = 1104,
  IDC_BTN_PRESET_LOW = 1105,
  IDC_BTN_PRESET_MED = 1106,
  IDC_BTN_PRESET_HIGH = 1107,
  IDC_BTN_PRESET_ULTRA = 1108,
  IDC_CHK_FXAA = 1112,
  IDC_CHK_SHARPEN = 1113,
  IDC_SLD_GAMMA = 1114,
  IDC_LBL_GAMMA_VAL = 1115,
  IDC_SLD_PITCH_TONE = 1116,
  IDC_LBL_PITCH_VAL = 1117,
  IDC_CB_TIMEOFDAY = 1118,
  IDC_CB_WEATHER = 1119,
  IDC_CB_TEX_FILTER = 1120,
  IDC_CB_ANISO = 1121,
  IDC_CB_PCF_QUALITY = 1122,
  IDC_CB_SSAO_QUALITY = 1123,
  IDC_CB_BLOOM_QUALITY = 1124,
  IDC_CB_FPS_CAP = 1125,
  IDC_CB_MENU_FPS_CAP = 1126,

  // Tab 1: Klavye
  IDC_LV_KEYS = 1201,
  IDC_BTN_LISTEN_KEY = 1202,
  IDC_BTN_RESET_KEYS = 1203,

  // Tab 2: KntrlChz (PES 2013 Ayarlar Layout!)
  IDC_CB_KNTRL_SLOT = 1301,
  IDC_RD_DIRECTINPUT = 1302,
  IDC_RD_XINPUT = 1303,
  IDC_CB_JOYSTICK = 1304,
  IDC_BTN_REFRESH_JOY = 1305,
  IDC_BTN_RESET_PAD = 1306,
  IDC_LBL_PAD_LIVE = 1307,
  IDC_CB_FUNC_SEL = 1308,
  IDC_CB_FUNC_BTN = 1309,
  IDC_BTN_ASSIGN_FUNC = 1310,

  // 24 controller buttons around center diagram (1320..1343)
  IDC_PAD_BTN_BASE = 1320,

  // Tab 3: Ses
  IDC_SLD_VOLUME = 1401,
  IDC_LBL_VOLUME_VAL = 1402,
  IDC_CB_COMMENTARY = 1403,
  IDC_SLD_COMM_VOL = 1404,
  IDC_LBL_COMM_VOL = 1405,
  IDC_CHK_CHANTS = 1406,
  IDC_CHK_MENU_MUSIC = 1407,

  // Tab 4: Özellikler
  IDC_CB_LANGUAGE = 1501,
  IDC_CB_DIFFICULTY = 1502,
  IDC_SLD_DURATION = 1503,
  IDC_LBL_DURATION_VAL = 1504,
  IDC_CB_STADIUM = 1505,
  IDC_CB_BALL = 1506,
  IDC_SLD_SHOT_ASSIST = 1507,
  IDC_LBL_SHOT_VAL = 1508,
  IDC_SLD_PASS_ASSIST = 1509,
  IDC_LBL_PASS_VAL = 1510,

  // Tab 5: Mod Seçici (exTReme / PES 2013 Mod & Oynanış Yöneticisi)
  IDC_CB_MOD_PROFILE = 1601,
  IDC_BTN_APPLY_MOD = 1602,
  IDC_CB_GAME_SPEED = 1603,
  IDC_CHK_COLORED_NETS = 1604,
  IDC_CHK_PREMATCH_CHOREO = 1605,
  IDC_CHK_HUD_SCOREBOARD = 1606,
};

constexpr UINT_PTR kPollTimerId = 1;

enum class PadUiRole {
  RawSlot,
  Calibrate,
  CyclePreset,
  CycleDeadzone,
  CycleRumble,
  ToggleInvertY,
  DpadHint,
};

struct PadUiButtonDef {
  bool isRightColumn;
  int row;
  const char* iconName;
  PadUiRole role;
  int controllerSlot;
};

constexpr PadUiButtonDef kPadButtons[24] = {
    // Left Column (rows 0..11) -> matching PES 2013 screenshot
    {false, 0, "icon_lt.bmp", PadUiRole::RawSlot, e_ControllerButton_L2},
    {false, 1, "icon_lb.bmp", PadUiRole::RawSlot, e_ControllerButton_L1},
    {false, 2, "icon_dp_u.bmp", PadUiRole::DpadHint, e_ControllerButton_Up},
    {false, 3, "icon_dp_l.bmp", PadUiRole::DpadHint, e_ControllerButton_Left},
    {false, 4, "icon_dp_d.bmp", PadUiRole::DpadHint, e_ControllerButton_Down},
    {false, 5, "icon_dp_r.bmp", PadUiRole::DpadHint, e_ControllerButton_Right},
    {false, 6, "icon_ls_u.bmp", PadUiRole::RawSlot, e_ControllerButton_Up},
    {false, 7, "icon_ls_l.bmp", PadUiRole::RawSlot, e_ControllerButton_Left},
    {false, 8, "icon_ls_d.bmp", PadUiRole::RawSlot, e_ControllerButton_Down},
    {false, 9, "icon_ls_r.bmp", PadUiRole::RawSlot, e_ControllerButton_Right},
    {false, 10, "icon_ls_c.bmp", PadUiRole::Calibrate, -1},
    {false, 11, "icon_back.bmp", PadUiRole::RawSlot, e_ControllerButton_Select},

    // Right Column (rows 0..11) -> matching PES 2013 screenshot
    {true, 0, "icon_rt.bmp", PadUiRole::RawSlot, e_ControllerButton_R2},
    {true, 1, "icon_rb.bmp", PadUiRole::RawSlot, e_ControllerButton_R1},
    {true, 2, "icon_y.bmp", PadUiRole::RawSlot, e_ControllerButton_Y},
    {true, 3, "icon_x.bmp", PadUiRole::RawSlot, e_ControllerButton_X},
    {true, 4, "icon_a.bmp", PadUiRole::RawSlot, e_ControllerButton_A},
    {true, 5, "icon_b.bmp", PadUiRole::RawSlot, e_ControllerButton_B},
    {true, 6, "icon_rs_u.bmp", PadUiRole::CyclePreset, -1},
    {true, 7, "icon_rs_l.bmp", PadUiRole::CycleDeadzone, -1},
    {true, 8, "icon_rs_d.bmp", PadUiRole::CycleRumble, -1},
    {true, 9, "icon_rs_r.bmp", PadUiRole::ToggleInvertY, -1},
    {true, 10, "icon_rs_c.bmp", PadUiRole::Calibrate, -1},
    {true, 11, "icon_start.bmp", PadUiRole::RawSlot, e_ControllerButton_Start},
};

struct AppState {
  fs::path gameDir;
  fs::path configPath;
  fs::path uiArtDir;
  blunted::Properties cfg;

  HWND mainWnd = nullptr;
  HWND tabCtrl = nullptr;
  HFONT uiFont = nullptr;
  HFONT boldFont = nullptr;
  HBRUSH bgBrush = nullptr;
  int currentTab = 0;

  std::vector<HWND> tabWidgets[6];
  std::vector<HBITMAP> loadedBmps;
  std::vector<JoystickEntry> joysticks;
  int selectedJoy = 0;

  // Per-gamepad editable buffers synced with UI & cfg
  int rawMapping[e_ControllerButton_Size] = {};
  int funcMapping[e_ButtonFunction_Size] = {};
  int padPresetIdx = 0;
  int padDeadzoneIdx = 0;
  int padRumblePct = 100;
  bool padInvertY = false;

  // Live capture states
  bool listeningRaw = false;
  int listeningRawSlot = -1;
  int listeningUiBtnIdx = -1;
  DWORD listeningStartTick = 0;
  std::vector<short> initialAxesSnapshot;
  uint32_t livePressedMask = 0;

  bool listeningKey = false;
  int listeningKeySlot = -1;

  // Tab 0 (Görüntü)
  HWND cbRes = nullptr, cbBpp = nullptr, chkFullscreen = nullptr, chkVsync = nullptr;
  HWND cbPcfQuality = nullptr, cbSsaoQuality = nullptr, cbBloomQuality = nullptr;
  HWND cbFpsCap = nullptr, cbMenuFpsCap = nullptr;
  HWND chkFxaa = nullptr, chkSharpen = nullptr;
  HWND sldGamma = nullptr, lblGamma = nullptr, sldPitchTone = nullptr, lblPitch = nullptr;
  HWND cbTod = nullptr, cbWeather = nullptr, cbTexFilter = nullptr, cbAniso = nullptr;

  // Tab 1 (Klavye)
  HWND lvKeys = nullptr;

  // Tab 2 (KntrlChz - PES 2013 style)
  HWND cbKntrlSlot = nullptr, rdDirectInput = nullptr, rdXInput = nullptr;
  HWND cbJoy = nullptr, lblPadLive = nullptr, padCanvas = nullptr;
  HWND padBtns[24] = {};
  HWND cbFuncSel = nullptr, cbFuncBtn = nullptr;
  HBITMAP padBmp = nullptr;
  int hoveredHotspot = -1;

  // Tab 3 (Ses)
  HWND sldVolume = nullptr, lblVol = nullptr, cbCommentary = nullptr;
  HWND sldCommVol = nullptr, lblCommVol = nullptr, chkChants = nullptr, chkMenuMusic = nullptr;

  // Tab 4 (Özellikler)
  HWND cbLang = nullptr, cbDiff = nullptr, sldDur = nullptr, lblDur = nullptr;
  HWND cbStadium = nullptr, cbBall = nullptr;
  HWND sldShot = nullptr, lblShot = nullptr, sldPass = nullptr, lblPass = nullptr;

  // Tab 5 (Mod Seçici)
  HWND cbModProfile = nullptr, cbGameSpeed = nullptr;
  HWND chkColoredNets = nullptr, chkPrematchChoreo = nullptr, chkHudScoreboard = nullptr;
  HWND lblModInfo = nullptr;

  HWND lblStatus = nullptr;
};

AppState g_app;

HWND AddCtrl(int tabIdx, const wchar_t* cls, const wchar_t* txt, DWORD style, int x, int y, int w,
             int h, int id) {
  HWND ctrl = CreateWindowExW(
      0, cls, txt, WS_CHILD | WS_TABSTOP | style, x, y, w, h, g_app.mainWnd,
      id >= 0 ? reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)) : nullptr,
      GetModuleHandleW(nullptr), nullptr);
  SendMessageW(ctrl, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.uiFont), TRUE);
  if (tabIdx >= 0 && tabIdx < 6)
    g_app.tabWidgets[tabIdx].push_back(ctrl);
  return ctrl;
}

HBITMAP LoadKtx2BitmapW(const fs::path& ktxPath) {
  std::ifstream in(ktxPath, std::ios::binary | std::ios::ate);
  if (!in.is_open())
    return nullptr;
  const std::streamoff sz = in.tellg();
  if (sz < 80 + 24)
    return nullptr;
  in.seekg(0, std::ios::beg);
  std::vector<uint8_t> buf(static_cast<size_t>(sz));
  if (!in.read(reinterpret_cast<char*>(buf.data()), sz))
    return nullptr;

  static const uint8_t kMagic[12] = {0xAB, 0x4B, 0x54, 0x58, 0x20, 0x32,
                                     0x30, 0xBB, 0x0D, 0x0A, 0x1A, 0x0A};
  if (std::memcmp(buf.data(), kMagic, 12) != 0)
    return nullptr;

  auto r32 = [&](size_t off) -> uint32_t {
    uint32_t v = 0;
    std::memcpy(&v, buf.data() + off, sizeof(v));
    return v;
  };
  auto r64 = [&](size_t off) -> uint64_t {
    uint64_t v = 0;
    std::memcpy(&v, buf.data() + off, sizeof(v));
    return v;
  };

  const uint32_t vkFormat = r32(12);
  const uint32_t width = r32(20);
  const uint32_t height = r32(24);
  const uint32_t levelCount = r32(40);
  const uint32_t supercomp = r32(44);
  const int channels = (vkFormat == 23 || vkFormat == 29) ? 3
                     : (vkFormat == 37 || vkFormat == 43) ? 4
                                                          : 0;
  if (channels == 0 || width == 0 || height == 0 || levelCount == 0)
    return nullptr;

  const uint64_t mipOffset = r64(80);
  const uint64_t mipLength = r64(88);
  const uint64_t mipUncomp = r64(96);
  if (mipOffset + mipLength > buf.size())
    return nullptr;
  const size_t expectedBytes =
      static_cast<size_t>(width) * static_cast<size_t>(height) * static_cast<size_t>(channels);
  if (mipUncomp < expectedBytes)
    return nullptr;

  std::vector<uint8_t> raw;
  const uint8_t* srcPixels = nullptr;
  if (supercomp == 0) {
    if (mipLength < expectedBytes)
      return nullptr;
    srcPixels = buf.data() + mipOffset;
  } else if (supercomp == 3) {
    raw.resize(static_cast<size_t>(mipUncomp));
    uLongf dstLen = static_cast<uLongf>(raw.size());
    if (uncompress(raw.data(), &dstLen, buf.data() + mipOffset,
                   static_cast<uLong>(mipLength)) != Z_OK ||
        dstLen < expectedBytes) {
      return nullptr;
    }
    srcPixels = raw.data();
  } else {
    return nullptr;
  }

  BITMAPINFO bmi = {};
  bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bmi.bmiHeader.biWidth = static_cast<LONG>(width);
  bmi.bmiHeader.biHeight = -static_cast<LONG>(height);  // top-down
  bmi.bmiHeader.biPlanes = 1;
  bmi.bmiHeader.biBitCount = 32;
  bmi.bmiHeader.biCompression = BI_RGB;

  void* dibBits = nullptr;
  HDC screenDc = GetDC(nullptr);
  HBITMAP hBmp = CreateDIBSection(screenDc, &bmi, DIB_RGB_COLORS, &dibBits, nullptr, 0);
  ReleaseDC(nullptr, screenDc);
  if (!hBmp || !dibBits)
    return nullptr;

  uint8_t* dst = static_cast<uint8_t*>(dibBits);
  const size_t pixelCount = static_cast<size_t>(width) * static_cast<size_t>(height);
  for (size_t i = 0; i < pixelCount; ++i) {
    const uint8_t r = srcPixels[i * channels + 0];
    const uint8_t g = srcPixels[i * channels + 1];
    const uint8_t b = srcPixels[i * channels + 2];
    const uint8_t a = (channels == 4) ? srcPixels[i * channels + 3] : 255;
    dst[i * 4 + 0] = b;
    dst[i * 4 + 1] = g;
    dst[i * 4 + 2] = r;
    dst[i * 4 + 3] = a;
  }
  return hBmp;
}

HBITMAP LoadUiBmp(const std::string& filename) {
  if (g_app.uiArtDir.empty())
    return nullptr;
  fs::path p = g_app.uiArtDir / filename;
  fs::path ktxP = p;
  ktxP.replace_extension(".ktx2");
  HBITMAP bmp = nullptr;
  if (fs::exists(ktxP)) {
    bmp = LoadKtx2BitmapW(ktxP);
  }
  if (!bmp && fs::exists(p)) {
    bmp = reinterpret_cast<HBITMAP>(
        LoadImageW(nullptr, p.c_str(), IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE));
  }
  if (bmp)
    g_app.loadedBmps.push_back(bmp);
  return bmp;
}

void ShowActiveTab(int tabIdx) {
  g_app.currentTab = tabIdx;
  for (int t = 0; t < 6; ++t) {
    const int cmd = (t == tabIdx) ? SW_SHOW : SW_HIDE;
    for (HWND h : g_app.tabWidgets[t]) {
      ShowWindow(h, cmd);
    }
  }
  RedrawWindow(g_app.mainWnd, nullptr, nullptr,
               RDW_ERASE | RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
}

void CloseOpenedJoysticks() {
  for (auto& j : g_app.joysticks) {
    if (j.handle) {
      SDL_CloseJoystick(j.handle);
      j.handle = nullptr;
    }
  }
  g_app.joysticks.clear();
}

void EnumerateJoysticks() {
  CloseOpenedJoysticks();
  if (!g_sdlReady)
    return;

  SDL_PumpEvents();
  SDL_UpdateJoysticks();
  int count = 0;
  SDL_JoystickID* ids = SDL_GetJoysticks(&count);
  std::map<std::string, int> guidCounts;

  for (int i = 0; ids && i < count; ++i) {
    const SDL_JoystickID joyId = ids[i];
    JoystickEntry entry;
    entry.deviceIndex = static_cast<int>(joyId);
    const char* name = SDL_GetJoystickNameForID(joyId);
    entry.name = name ? name : "USB Joystick";
    char guidBuf[33] = {0};
    SDL_GUIDToString(SDL_GetJoystickGUIDForID(joyId), guidBuf, sizeof(guidBuf));
    entry.guid = guidBuf;
    const int dup = guidCounts[entry.guid]++;
    entry.identifier = deviceidentity::GamepadIdentifier(entry.guid, dup);
    entry.isGameController = SDL_IsGamepad(joyId);
    universalpad::ResolveUniversalGamepadRawDefaults(entry.deviceIndex, entry.name.c_str(), 6, 12,
                                                     entry.defaultRawXInput, false);
    universalpad::ResolveUniversalGamepadRawDefaults(entry.deviceIndex, entry.name.c_str(), 4, 12,
                                                     entry.defaultRawDirectInput, true);

    entry.handle = SDL_OpenJoystick(joyId);
    if (entry.handle) {
      entry.numAxes = SDL_GetNumJoystickAxes(entry.handle);
      entry.numButtons = SDL_GetNumJoystickButtons(entry.handle);
      entry.numHats = SDL_GetNumJoystickHats(entry.handle);
      SDL_UpdateJoysticks();
      for (int a = 0; a < entry.numAxes && a < kJoystickMaxAxes; ++a) {
        const short rawVal = SDL_GetJoystickAxis(entry.handle, a);
        entry.axisRest[a] = (std::abs(rawVal) < 6000) ? 0 : rawVal;
      }
      if (!entry.isGameController) {
        universalpad::ResolveUniversalGamepadRawDefaults(
            entry.deviceIndex, entry.name.c_str(), entry.numAxes, entry.numButtons,
            entry.defaultRawXInput, false);
      }
    }
    g_app.joysticks.push_back(entry);
  }
  if (ids) {
    SDL_free(ids);
  }
}

std::string CurrentPadId() {
  if (g_app.selectedJoy >= 0 && g_app.selectedJoy < static_cast<int>(g_app.joysticks.size()))
    return g_app.joysticks[g_app.selectedJoy].identifier;
  return "default_gamepad";
}

void RefreshPadButtonLabels() {
  for (int i = 0; i < 24; ++i) {
    if (!g_app.padBtns[i])
      continue;
    const auto& def = kPadButtons[i];
    std::wstring label;
    switch (def.role) {
      case PadUiRole::RawSlot:
        label = FormatRawGamepadBinding(g_app.rawMapping[def.controllerSlot]);
        break;
      case PadUiRole::DpadHint: {
        const wchar_t* d = L"Y\u00f6n Tu\u015fu";
        if (def.controllerSlot == e_ControllerButton_Up) d = L"Durum D\u00fc\u011f. \u2191";
        else if (def.controllerSlot == e_ControllerButton_Left) d = L"Durum D\u00fc\u011f. \u2190";
        else if (def.controllerSlot == e_ControllerButton_Down) d = L"Durum D\u00fc\u011f. \u2193";
        else if (def.controllerSlot == e_ControllerButton_Right) d = L"Durum D\u00fc\u011f. \u2192";
        label = d;
        break;
      }
      case PadUiRole::Calibrate:
        label = L"Kalibre Et";
        break;
      case PadUiRole::CyclePreset:
        label = (g_app.padPresetIdx == 1) ? L"\u015eablon: FIFA" : L"\u015eablon: PES";
        break;
      case PadUiRole::CycleDeadzone: {
        wchar_t b[32];
        int pct = static_cast<int>(std::lround(
            controlpresets::kStickDeadzoneChoices[g_app.padDeadzoneIdx] * 100.0f));
        swprintf_s(b, L"\u00d6l\u00fc B\u00f6lge: %%%d", pct);
        label = b;
        break;
      }
      case PadUiRole::CycleRumble: {
        wchar_t b[32];
        swprintf_s(b, L"Titre\u015fim: %%%d", g_app.padRumblePct);
        label = b;
        break;
      }
      case PadUiRole::ToggleInvertY:
        label = g_app.padInvertY ? L"Ters Y: A\u00e7\u0131k" : L"Ters Y: Kapal\u0131";
        break;
    }
    SetWindowTextW(g_app.padBtns[i], label.c_str());
  }

  int fSel = static_cast<int>(SendMessageW(g_app.cbFuncSel, CB_GETCURSEL, 0, 0));
  if (fSel >= 0 && fSel < e_ButtonFunction_Size)
    SendMessageW(g_app.cbFuncBtn, CB_SETCURSEL, g_app.funcMapping[fSel], 0);
}

void LoadSelectedGamepadIntoUi() {
  const std::string id = CurrentPadId();
  const std::string prefix = "input_gamepad_" + id + "_";

  g_app.padPresetIdx = static_cast<int>(
      controlpresets::GamepadPresetFromInt(g_app.cfg.GetInt((prefix + "preset").c_str(), 0)));

  const float dz = controlpresets::ClampStickDeadzone(
      g_app.cfg.GetReal((prefix + "stick_deadzone").c_str(), controlpresets::kDefaultStickDeadzone));
  g_app.padDeadzoneIdx = 0;
  for (int i = 0; i < controlpresets::kStickDeadzoneChoiceCount; ++i) {
    if (std::fabs(dz - controlpresets::kStickDeadzoneChoices[i]) < 0.025f)
      g_app.padDeadzoneIdx = i;
  }

  const float rumble =
      controlpresets::ClampRumbleStrength(g_app.cfg.GetReal((prefix + "rumble").c_str(), 1.0f));
  g_app.padRumblePct = std::clamp(static_cast<int>(std::lround(rumble * 100.0f)), 0, 100);
  g_app.padInvertY = g_app.cfg.GetBool((prefix + "invert_vertical").c_str(), false);

  const bool directInputMode =
      (g_app.rdDirectInput && SendMessageW(g_app.rdDirectInput, BM_GETCHECK, 0, 0) == BST_CHECKED);
  int defaultRaw[e_ControllerButton_Size] = {-3, -2, -4, -1, 3, 1, 0, 2, 4, -10, 5, -12, 6, 7};
  if (g_app.selectedJoy >= 0 && g_app.selectedJoy < static_cast<int>(g_app.joysticks.size())) {
    const auto& joy = g_app.joysticks[g_app.selectedJoy];
    const int* src = directInputMode ? joy.defaultRawDirectInput : joy.defaultRawXInput;
    std::memcpy(defaultRaw, src, sizeof(defaultRaw));
  } else {
    universalpad::ResolveUniversalGamepadRawDefaults(-1, nullptr, directInputMode ? 4 : 6, 12,
                                                     defaultRaw, directInputMode);
  }
  for (int i = 0; i < e_ControllerButton_Size; ++i) {
    g_app.rawMapping[i] = g_app.cfg.GetInt((prefix + std::to_string(i)).c_str(), defaultRaw[i]);
  }
  const auto preset = controlpresets::GamepadPresetFromInt(g_app.padPresetIdx);
  for (int i = 0; i < e_ButtonFunction_Size; ++i) {
    const int defBtn =
        static_cast<int>(controlpresets::PresetButtonFor(preset, static_cast<e_ButtonFunction>(i)));
    const int mapped =
        g_app.cfg.GetInt((prefix + "mapping_" + std::to_string(i)).c_str(), defBtn);
    g_app.funcMapping[i] = std::clamp(mapped, 0, e_ControllerButton_Size - 1);
  }

  RefreshPadButtonLabels();
}

void SaveSelectedGamepadFromUi() {
  if (g_app.joysticks.empty())
    return;
  const std::string id = CurrentPadId();
  const std::string prefix = "input_gamepad_" + id + "_";

  g_app.cfg.SetInt((prefix + "preset").c_str(), g_app.padPresetIdx);
  g_app.cfg.Set((prefix + "stick_deadzone").c_str(),
                controlpresets::kStickDeadzoneChoices[g_app.padDeadzoneIdx]);
  g_app.cfg.Set((prefix + "rumble").c_str(), static_cast<float>(g_app.padRumblePct) / 100.0f);
  g_app.cfg.SetBool((prefix + "invert_vertical").c_str(), g_app.padInvertY);

  for (int i = 0; i < e_ControllerButton_Size; ++i)
    g_app.cfg.SetInt((prefix + std::to_string(i)).c_str(), g_app.rawMapping[i]);
  for (int i = 0; i < e_ButtonFunction_Size; ++i)
    g_app.cfg.SetInt((prefix + "mapping_" + std::to_string(i)).c_str(), g_app.funcMapping[i]);
}

void RefreshJoystickDropdown() {
  EnumerateJoysticks();
  SendMessageW(g_app.cbJoy, CB_RESETCONTENT, 0, 0);
  if (g_app.joysticks.empty()) {
    SendMessageW(g_app.cbJoy, CB_ADDSTRING, 0,
                 reinterpret_cast<LPARAM>(L"(Ba\u011fl\u0131 Joystick Alg\u0131lanmad\u0131)"));
    g_app.selectedJoy = -1;
  } else {
    for (size_t i = 0; i < g_app.joysticks.size(); ++i) {
      SendMessageW(g_app.cbJoy, CB_ADDSTRING, 0,
                   reinterpret_cast<LPARAM>(Utf8ToWide(g_app.joysticks[i].name).c_str()));
    }
    g_app.selectedJoy = 0;
  }
  SendMessageW(g_app.cbJoy, CB_SETCURSEL, 0, 0);
  LoadSelectedGamepadIntoUi();
}

void RefreshKeyboardList() {
  ListView_DeleteAllItems(g_app.lvKeys);
  for (int i = 0; i < e_ButtonFunction_Size; ++i) {
    LVITEMW item = {};
    item.mask = LVIF_TEXT;
    item.iItem = i;
    item.pszText = const_cast<wchar_t*>(kButtonFunctionNames[i]);
    ListView_InsertItem(g_app.lvKeys, &item);

    std::wstring label = kDefaultKeyboardLabels[i];
    const std::string scKey = "input_keyboard_sc_" + std::to_string(i);
    if (g_app.cfg.Exists(scKey.c_str()) && g_sdlReady) {
      const int sc = g_app.cfg.GetInt(scKey.c_str(), 0);
      const SDL_Keycode kc =
          SDL_GetKeyFromScancode(static_cast<SDL_Scancode>(sc), SDL_KMOD_NONE, false);
      if (const char* nm = SDL_GetKeyName(kc)) {
        if (nm[0] != '\0')
          label = Utf8ToWide(nm);
      }
    }
    ListView_SetItemText(g_app.lvKeys, i, 1, const_cast<wchar_t*>(label.c_str()));
  }
}

void LoadConfigToAllTabs() {
  wchar_t buf[64];

  // Tab 0: Görüntü
  const int w = g_app.cfg.GetInt("context_x", 1280);
  const int h = g_app.cfg.GetInt("context_y", 720);
  int resIdx = 0;
  for (int i = 0; i < 6; ++i) {
    if (kResolutions[i].w == w && kResolutions[i].h == h) {
      resIdx = i;
      break;
    }
  }
  SendMessageW(g_app.cbRes, CB_SETCURSEL, resIdx, 0);
  const int bpp = g_app.cfg.GetInt("context_bpp", 32);
  SendMessageW(g_app.cbBpp, CB_SETCURSEL, (bpp == 16) ? 1 : 0, 0);

  SendMessageW(g_app.chkFullscreen, BM_SETCHECK,
               g_app.cfg.GetBool("context_fullscreen", false) ? BST_CHECKED : BST_UNCHECKED, 0);
  SendMessageW(g_app.chkVsync, BM_SETCHECK,
               g_app.cfg.GetBool("graphics_vsync", true) ? BST_CHECKED : BST_UNCHECKED, 0);

  const bool shadowsOn = g_app.cfg.GetBool("graphics_shadows", true);
  const int pcfSamples = g_app.cfg.GetInt("graphics_shadow_pcf_samples", 8);
  const int pcfIdx = !shadowsOn ? 0 : (pcfSamples <= 8 ? 1 : 2);
  SendMessageW(g_app.cbPcfQuality, CB_SETCURSEL, pcfIdx, 0);

  const bool ssaoOn = g_app.cfg.GetBool("graphics_ssao", true);
  const int ssaoSamples = g_app.cfg.GetInt("graphics_ssao_samples", 12);
  int ssaoIdx = 0;
  if (ssaoOn && ssaoSamples > 0) {
    if (ssaoSamples <= 12) ssaoIdx = 1;
    else if (ssaoSamples <= 16) ssaoIdx = 2;
    else ssaoIdx = 3;
  }
  SendMessageW(g_app.cbSsaoQuality, CB_SETCURSEL, ssaoIdx, 0);

  const bool bloomOn = g_app.cfg.GetBool("graphics_bloom", true);
  const int bloomQual = g_app.cfg.GetInt("graphics_bloom_quality", 1);
  const int bloomIdx = (!bloomOn || bloomQual <= 0) ? 0 : (bloomQual >= 2 ? 2 : 1);
  SendMessageW(g_app.cbBloomQuality, CB_SETCURSEL, bloomIdx, 0);

  const int targetFps = g_app.cfg.GetInt("graphics_target_fps", 0);
  const int frameMs = g_app.cfg.GetInt("graphics3d_frametime_ms", 16);
  int fpsIdx = 1;
  if (targetFps == 30 || (targetFps == 0 && frameMs >= 28)) fpsIdx = 0;
  else if (targetFps == 60 || (targetFps == 0 && frameMs >= 15)) fpsIdx = 1;
  else if (targetFps == 75 || (targetFps == 0 && frameMs >= 11)) fpsIdx = 2;
  else if (targetFps == 120 || (targetFps == 0 && frameMs >= 8)) fpsIdx = 3;
  else if (targetFps == 144 || (targetFps == 0 && frameMs >= 6)) fpsIdx = 4;
  else fpsIdx = 5;
  SendMessageW(g_app.cbFpsCap, CB_SETCURSEL, fpsIdx, 0);

  const int menuFps = g_app.cfg.GetInt("graphics_menu_fps_cap", 0);
  int menuFpsIdx = (menuFps <= 0) ? 0 : (menuFps >= 60 ? 2 : 1);
  SendMessageW(g_app.cbMenuFpsCap, CB_SETCURSEL, menuFpsIdx, 0);

  SendMessageW(g_app.chkFxaa, BM_SETCHECK,
               g_app.cfg.GetBool("graphics_fxaa", true) ? BST_CHECKED : BST_UNCHECKED, 0);
  SendMessageW(g_app.chkSharpen, BM_SETCHECK,
               g_app.cfg.GetBool("graphics_sharpen", true) ? BST_CHECKED : BST_UNCHECKED, 0);

  const int gammaPct = std::clamp(
      static_cast<int>(std::lround(g_app.cfg.GetReal("graphics_gamma", 1.0f) * 100.0f)), 70, 140);
  SendMessageW(g_app.sldGamma, TBM_SETPOS, TRUE, gammaPct);
  swprintf_s(buf, L"%%%d", gammaPct);
  SetWindowTextW(g_app.lblGamma, buf);

  const int pitchPct = std::clamp(
      static_cast<int>(
          std::lround(g_app.cfg.GetReal("graphics_pitchredtoblueratio", 0.5f) * 100.0f)),
      0, 100);
  SendMessageW(g_app.sldPitchTone, TBM_SETPOS, TRUE, pitchPct);
  swprintf_s(buf, L"%%%d", pitchPct);
  SetWindowTextW(g_app.lblPitch, buf);

  SendMessageW(g_app.cbTod, CB_SETCURSEL, std::clamp(g_app.cfg.GetInt("match_timeofday", 0), 0, 2), 0);
  SendMessageW(g_app.cbWeather, CB_SETCURSEL, std::clamp(g_app.cfg.GetInt("match_weather", 0), 0, 2), 0);
  const int texFilt = g_app.cfg.GetInt("graphics_texture_filtering", 2);
  SendMessageW(g_app.cbTexFilter, CB_SETCURSEL, (texFilt >= 2) ? 1 : 0, 0);
  const float aniso = static_cast<float>(g_app.cfg.GetReal("graphics_anisotropy", 8.0f));
  int anisoIdx = 3;
  if (aniso < 1.5f) anisoIdx = 0;
  else if (aniso < 3.0f) anisoIdx = 1;
  else if (aniso < 6.0f) anisoIdx = 2;
  else if (aniso < 12.0f) anisoIdx = 3;
  else anisoIdx = 4;
  SendMessageW(g_app.cbAniso, CB_SETCURSEL, anisoIdx, 0);

  // Tab 1: Klavye
  RefreshKeyboardList();

  // Tab 2: KntrlChz
  SendMessageW(g_app.cbKntrlSlot, CB_SETCURSEL, 0, 0);
  RefreshJoystickDropdown();
  const bool autoXInput = (!g_app.joysticks.empty() && g_app.selectedJoy >= 0 &&
                           g_app.joysticks[g_app.selectedJoy].isGameController &&
                           g_app.joysticks[g_app.selectedJoy].numAxes >= 5);
  const bool useXInput = g_app.cfg.GetBool("input_xinput_mode", autoXInput);
  SendMessageW(g_app.rdDirectInput, BM_SETCHECK, useXInput ? BST_UNCHECKED : BST_CHECKED, 0);
  SendMessageW(g_app.rdXInput, BM_SETCHECK, useXInput ? BST_CHECKED : BST_UNCHECKED, 0);
  LoadSelectedGamepadIntoUi();

  // Tab 3: Ses
  const int volPct = std::clamp(
      static_cast<int>(std::lround(g_app.cfg.GetReal("audio_volume", 0.5f) * 100.0f)), 0, 100);
  SendMessageW(g_app.sldVolume, TBM_SETPOS, TRUE, volPct);
  swprintf_s(buf, L"%%%d", volPct);
  SetWindowTextW(g_app.lblVol, buf);

  const std::string commLang = g_app.cfg.Get("audio_commentary_lang", "auto");
  int commIdx = 0;
  if (commLang == "tr") commIdx = 1;
  else if (commLang == "en") commIdx = 2;
  else if (commLang == "off") commIdx = 3;
  SendMessageW(g_app.cbCommentary, CB_SETCURSEL, commIdx, 0);

  const int commPct = std::clamp(
      static_cast<int>(std::lround(g_app.cfg.GetReal("audio_commentary_volume", 0.95f) * 100.0f)),
      0, 100);
  SendMessageW(g_app.sldCommVol, TBM_SETPOS, TRUE, commPct);
  swprintf_s(buf, L"%%%d", commPct);
  SetWindowTextW(g_app.lblCommVol, buf);

  SendMessageW(g_app.chkChants, BM_SETCHECK,
               g_app.cfg.GetBool("audio_chants_enabled", true) ? BST_CHECKED : BST_UNCHECKED, 0);
  SendMessageW(g_app.chkMenuMusic, BM_SETCHECK,
               g_app.cfg.GetBool("audio_menu_music", true) ? BST_CHECKED : BST_UNCHECKED, 0);

  // Tab 4: Özellikler
  const std::string lang = g_app.cfg.Get("locale_language", "tr");
  int langIdx = 0;
  for (int i = 0; i < 6; ++i) {
    if (lang == kLocaleCodes[i]) {
      langIdx = i;
      break;
    }
  }
  SendMessageW(g_app.cbLang, CB_SETCURSEL, langIdx, 0);

  const float diff = g_app.cfg.GetReal("match_difficulty", 0.5f);
  SendMessageW(g_app.cbDiff, CB_SETCURSEL,
               std::clamp(static_cast<int>(std::lround(diff * 4.0f)), 0, 4), 0);

  const int durMin = std::clamp(
      static_cast<int>(std::lround(g_app.cfg.GetReal("match_duration_minutes", 15.0f))), 5, 30);
  SendMessageW(g_app.sldDur, TBM_SETPOS, TRUE, durMin);
  swprintf_s(buf, L"%d dk", durMin);
  SetWindowTextW(g_app.lblDur, buf);

  SendMessageW(g_app.cbStadium, CB_SETCURSEL, std::clamp(g_app.cfg.GetInt("match_stadium", 0), 0, 5), 0);
  SendMessageW(g_app.cbBall, CB_SETCURSEL, std::clamp(g_app.cfg.GetInt("match_ball", 0), 0, 4), 0);

  const int shotPct = std::clamp(
      static_cast<int>(std::lround(
          g_app.cfg.GetReal("gameplay_shot_autodirection", _default_Shot_AutoDirection) * 100.0f)),
      0, 100);
  SendMessageW(g_app.sldShot, TBM_SETPOS, TRUE, shotPct);
  swprintf_s(buf, L"%%%d", shotPct);
  SetWindowTextW(g_app.lblShot, buf);

  const int passPct = std::clamp(
      static_cast<int>(std::lround(
          g_app.cfg.GetReal("gameplay_shortpass_autopower", _default_ShortPass_AutoPower) * 100.0f)),
      0, 100);
  SendMessageW(g_app.sldPass, TBM_SETPOS, TRUE, passPct);
  swprintf_s(buf, L"%%%d", passPct);
  SetWindowTextW(g_app.lblPass, buf);

  // Tab 5: Mod Seçici
  const int modIdx = std::clamp(g_app.cfg.GetInt("mod_gameplay_profile", 1), 0, 3);
  SendMessageW(g_app.cbModProfile, CB_SETCURSEL, modIdx, 0);
  const int spdIdx = std::clamp(g_app.cfg.GetInt("match_game_speed", 0) + 2, 0, 4);
  SendMessageW(g_app.cbGameSpeed, CB_SETCURSEL, spdIdx, 0);
  SendMessageW(g_app.chkColoredNets, BM_SETCHECK,
               g_app.cfg.GetBool("match_colored_nets", true) ? BST_CHECKED : BST_UNCHECKED, 0);
  SendMessageW(g_app.chkPrematchChoreo, BM_SETCHECK,
               g_app.cfg.GetBool("match_choreo_enabled", true) ? BST_CHECKED : BST_UNCHECKED, 0);
  SendMessageW(g_app.chkHudScoreboard, BM_SETCHECK,
               g_app.cfg.GetBool("hud_scoreboard", true) ? BST_CHECKED : BST_UNCHECKED, 0);
}

bool SaveAllToConfig() {
  int resIdx = std::clamp(static_cast<int>(SendMessageW(g_app.cbRes, CB_GETCURSEL, 0, 0)), 0, 5);
  g_app.cfg.SetInt("context_x", kResolutions[resIdx].w);
  g_app.cfg.SetInt("context_y", kResolutions[resIdx].h);
  const int bppIdx = static_cast<int>(SendMessageW(g_app.cbBpp, CB_GETCURSEL, 0, 0));
  g_app.cfg.SetInt("context_bpp", (bppIdx == 1) ? 16 : 32);

  g_app.cfg.SetBool("context_fullscreen",
                    SendMessageW(g_app.chkFullscreen, BM_GETCHECK, 0, 0) == BST_CHECKED);
  g_app.cfg.SetBool("graphics_vsync",
                    SendMessageW(g_app.chkVsync, BM_GETCHECK, 0, 0) == BST_CHECKED);

  const int pcfIdx =
      std::clamp(static_cast<int>(SendMessageW(g_app.cbPcfQuality, CB_GETCURSEL, 0, 0)), 0, 2);
  g_app.cfg.SetBool("graphics_shadows", pcfIdx > 0);
  g_app.cfg.SetInt("graphics_shadow_pcf_samples", (pcfIdx == 2) ? 16 : 8);

  static const int kSsaoVals[4] = {0, 12, 16, 32};
  const int ssaoIdx =
      std::clamp(static_cast<int>(SendMessageW(g_app.cbSsaoQuality, CB_GETCURSEL, 0, 0)), 0, 3);
  g_app.cfg.SetBool("graphics_ssao", ssaoIdx > 0);
  g_app.cfg.SetInt("graphics_ssao_samples", ssaoIdx > 0 ? kSsaoVals[ssaoIdx] : 12);

  const int bloomIdx =
      std::clamp(static_cast<int>(SendMessageW(g_app.cbBloomQuality, CB_GETCURSEL, 0, 0)), 0, 2);
  g_app.cfg.SetBool("graphics_bloom", bloomIdx > 0);
  g_app.cfg.SetInt("graphics_bloom_quality", bloomIdx);

  static const int kTargetFpsChoices[6] = {30, 60, 75, 120, 144, 240};
  static const int kFrameMsChoices[6] = {33, 16, 13, 8, 7, 4};
  const int fpsIdx =
      std::clamp(static_cast<int>(SendMessageW(g_app.cbFpsCap, CB_GETCURSEL, 0, 0)), 0, 5);
  g_app.cfg.SetInt("graphics_target_fps", kTargetFpsChoices[fpsIdx]);
  g_app.cfg.SetInt("graphics3d_frametime_ms", kFrameMsChoices[fpsIdx]);

  static const int kMenuFpsChoices[3] = {0, 30, 60};
  const int menuFpsIdx =
      std::clamp(static_cast<int>(SendMessageW(g_app.cbMenuFpsCap, CB_GETCURSEL, 0, 0)), 0, 2);
  g_app.cfg.SetInt("graphics_menu_fps_cap", kMenuFpsChoices[menuFpsIdx]);

  g_app.cfg.SetBool("graphics_fxaa",
                    SendMessageW(g_app.chkFxaa, BM_GETCHECK, 0, 0) == BST_CHECKED);
  g_app.cfg.SetBool("graphics_sharpen",
                    SendMessageW(g_app.chkSharpen, BM_GETCHECK, 0, 0) == BST_CHECKED);

  const int gammaPct = static_cast<int>(SendMessageW(g_app.sldGamma, TBM_GETPOS, 0, 0));
  g_app.cfg.Set("graphics_gamma", static_cast<float>(gammaPct) / 100.0f);
  const int pitchPct = static_cast<int>(SendMessageW(g_app.sldPitchTone, TBM_GETPOS, 0, 0));
  g_app.cfg.Set("graphics_pitchredtoblueratio", static_cast<float>(pitchPct) / 100.0f);

  g_app.cfg.SetInt("match_timeofday",
                   std::clamp(static_cast<int>(SendMessageW(g_app.cbTod, CB_GETCURSEL, 0, 0)), 0, 2));
  g_app.cfg.SetInt("match_weather",
                   std::clamp(static_cast<int>(SendMessageW(g_app.cbWeather, CB_GETCURSEL, 0, 0)), 0, 2));
  const int texIdx =
      std::clamp(static_cast<int>(SendMessageW(g_app.cbTexFilter, CB_GETCURSEL, 0, 0)), 0, 1);
  g_app.cfg.SetInt("graphics_texture_filtering", (texIdx >= 1) ? 2 : 1);
  static const float kAnisoChoices[5] = {1.0f, 2.0f, 4.0f, 8.0f, 16.0f};
  const int anisoSel =
      std::clamp(static_cast<int>(SendMessageW(g_app.cbAniso, CB_GETCURSEL, 0, 0)), 0, 4);
  g_app.cfg.Set("graphics_anisotropy", kAnisoChoices[anisoSel]);

  g_app.cfg.SetBool("input_xinput_mode",
                    SendMessageW(g_app.rdXInput, BM_GETCHECK, 0, 0) == BST_CHECKED);
  SaveSelectedGamepadFromUi();

  const int volPct = static_cast<int>(SendMessageW(g_app.sldVolume, TBM_GETPOS, 0, 0));
  g_app.cfg.Set("audio_volume", static_cast<float>(volPct) / 100.0f);
  const int commIdx =
      std::clamp(static_cast<int>(SendMessageW(g_app.cbCommentary, CB_GETCURSEL, 0, 0)), 0, 3);
  static const char* kCommCodes[4] = {"auto", "tr", "en", "off"};
  g_app.cfg.Set("audio_commentary_lang", kCommCodes[commIdx]);
  const int commPct = static_cast<int>(SendMessageW(g_app.sldCommVol, TBM_GETPOS, 0, 0));
  g_app.cfg.Set("audio_commentary_volume", static_cast<float>(commPct) / 100.0f);
  g_app.cfg.SetBool("audio_chants_enabled",
                    SendMessageW(g_app.chkChants, BM_GETCHECK, 0, 0) == BST_CHECKED);
  g_app.cfg.SetBool("audio_menu_music",
                    SendMessageW(g_app.chkMenuMusic, BM_GETCHECK, 0, 0) == BST_CHECKED);

  const int langIdx =
      std::clamp(static_cast<int>(SendMessageW(g_app.cbLang, CB_GETCURSEL, 0, 0)), 0, 5);
  g_app.cfg.Set("locale_language", kLocaleCodes[langIdx]);
  g_app.cfg.Set("match_difficulty",
                static_cast<float>(std::clamp(
                    static_cast<int>(SendMessageW(g_app.cbDiff, CB_GETCURSEL, 0, 0)), 0, 4)) *
                    0.25f);
  g_app.cfg.Set("match_duration_minutes",
                static_cast<float>(SendMessageW(g_app.sldDur, TBM_GETPOS, 0, 0)));
  g_app.cfg.SetInt("match_stadium",
                   std::clamp(static_cast<int>(SendMessageW(g_app.cbStadium, CB_GETCURSEL, 0, 0)), 0, 5));
  g_app.cfg.SetInt("match_ball",
                   std::clamp(static_cast<int>(SendMessageW(g_app.cbBall, CB_GETCURSEL, 0, 0)), 0, 4));
  g_app.cfg.Set("gameplay_shot_autodirection",
                static_cast<float>(SendMessageW(g_app.sldShot, TBM_GETPOS, 0, 0)) / 100.0f);
  g_app.cfg.Set("gameplay_shortpass_autopower",
                static_cast<float>(SendMessageW(g_app.sldPass, TBM_GETPOS, 0, 0)) / 100.0f);

  // Tab 5: Mod Seçici
  g_app.cfg.SetInt("mod_gameplay_profile",
                   std::clamp(static_cast<int>(SendMessageW(g_app.cbModProfile, CB_GETCURSEL, 0, 0)),
                              0, 3));
  const int spdSel =
      std::clamp(static_cast<int>(SendMessageW(g_app.cbGameSpeed, CB_GETCURSEL, 0, 0)), 0, 4);
  g_app.cfg.SetInt("match_game_speed", spdSel - 2);
  g_app.cfg.SetBool("match_colored_nets",
                    SendMessageW(g_app.chkColoredNets, BM_GETCHECK, 0, 0) == BST_CHECKED);
  g_app.cfg.SetBool("match_choreo_enabled",
                    SendMessageW(g_app.chkPrematchChoreo, BM_GETCHECK, 0, 0) == BST_CHECKED);
  g_app.cfg.SetBool("hud_scoreboard",
                    SendMessageW(g_app.chkHudScoreboard, BM_GETCHECK, 0, 0) == BST_CHECKED);

  std::error_code ec;
  fs::create_directories(g_app.configPath.parent_path(), ec);
  g_app.cfg.SaveFile(g_app.configPath.string());
  return true;
}

void ApplyGraphicsPreset(int level) {
  SendMessageW(g_app.cbPcfQuality, CB_SETCURSEL, level == 0 ? 0 : (level == 1 ? 1 : 2), 0);
  SendMessageW(g_app.cbSsaoQuality, CB_SETCURSEL, level, 0);
  SendMessageW(g_app.cbBloomQuality, CB_SETCURSEL, level == 0 ? 0 : (level <= 2 ? 1 : 2), 0);
  SendMessageW(g_app.cbFpsCap, CB_SETCURSEL, level >= 3 ? 2 : 1, 0);
  SendMessageW(g_app.cbMenuFpsCap, CB_SETCURSEL, level >= 3 ? 1 : 0, 0);
  SendMessageW(g_app.chkFxaa, BM_SETCHECK, level >= 1 ? BST_CHECKED : BST_UNCHECKED, 0);
  SendMessageW(g_app.chkSharpen, BM_SETCHECK, level >= 3 ? BST_CHECKED : BST_UNCHECKED, 0);
  SendMessageW(g_app.cbTexFilter, CB_SETCURSEL, level >= 1 ? 1 : 0, 0);
  const int presetAnisoIdx = (level == 0) ? 0 : ((level == 1) ? 2 : ((level == 2) ? 3 : 4));
  SendMessageW(g_app.cbAniso, CB_SETCURSEL, presetAnisoIdx, 0);
  if (level == 3)
    SendMessageW(g_app.chkVsync, BM_SETCHECK, BST_CHECKED, 0);
}

struct PadHotspot {
  int uiBtnIdx;
  bool isCircle;
  int x0, y0, x1, y1;  // for rect/roundrect OR cx, cy, r, 0 for circle
  const wchar_t* label;
};

constexpr PadHotspot kPadHotspots[] = {
    {1,  false, 40,  56,  94,  72,  L"LB (Sol \u00dcst / L1)"},
    {0,  false, 40,  38,  94,  56,  L"LT (Sol Tetik / L2)"},
    {13, false, 186, 56,  240, 72,  L"RB (Sa\u011f \u00dcst / R1)"},
    {12, false, 186, 38,  240, 56,  L"RT (Sa\u011f Tetik / R2)"},
    {14, true,  210, 82,  12,  0,   L"Y (\u00dcst Tu\u015f)"},
    {15, true,  192, 100, 12,  0,   L"X (Sol Tu\u015f)"},
    {16, true,  210, 118, 12,  0,   L"A (Alt Tu\u015f)"},
    {17, true,  228, 100, 12,  0,   L"B (Sa\u011f Tu\u015f)"},
    {11, true,  105, 101, 10,  0,   L"Back / Select"},
    {23, true,  175, 101, 10,  0,   L"Start / Men\u00fc"},
    // Left stick quadrants: Up(6), Left(7), Down(8), Right(9)
    {6,  false, 57,  82,  77,  102, L"Sol Analog Yukar\u0131"},
    {7,  false, 42,  97,  62,  117, L"Sol Analog Sol"},
    {8,  false, 57,  112, 77,  132, L"Sol Analog A\u015fa\u011f\u0131"},
    {9,  false, 72,  97,  92,  117, L"Sol Analog Sa\u011f"},
    // D-Pad quadrants: Up(6), Left(7), Down(8), Right(9)
    {6,  false, 96,  128, 114, 146, L"D-Pad Yukar\u0131"},
    {7,  false, 82,  142, 100, 160, L"D-Pad Sol"},
    {8,  false, 96,  156, 114, 174, L"D-Pad A\u015fa\u011f\u0131"},
    {9,  false, 110, 142, 128, 160, L"D-Pad Sa\u011f"},
    // Right stick -> Calibrate
    {10, true,  171, 151, 22,  0,   L"Sa\u011f Analog (Kalibre Et)"},
};

void PollJoystickLive() {
  if (!g_sdlReady) {
    return;
  }
  SDL_PumpEvents();
  SDL_UpdateJoysticks();
  int curJoyCount = 0;
  if (SDL_JoystickID* curIds = SDL_GetJoysticks(&curJoyCount)) {
    SDL_free(curIds);
  }
  if (curJoyCount != static_cast<int>(g_app.joysticks.size())) {
    RefreshJoystickDropdown();
  }
  if (g_app.selectedJoy < 0 || g_app.selectedJoy >= static_cast<int>(g_app.joysticks.size())) {
    return;
  }
  const auto& joy = g_app.joysticks[g_app.selectedJoy];
  if (!joy.handle)
    return;

  if (!g_app.listeningRaw) {
    // Compute live pressed mask over diagram hotspots (mapped raw buttons, axes & D-Pad)
    uint32_t mask = 0;
    const unsigned char hat = (joy.numHats > 0) ? SDL_GetJoystickHat(joy.handle, 0) : 0;
    for (int h = 0; h < static_cast<int>(std::size(kPadHotspots)); ++h) {
      bool down = false;
      if (h == 14) {
        down = (hat & SDL_HAT_UP) != 0;
      } else if (h == 15) {
        down = (hat & SDL_HAT_LEFT) != 0;
      } else if (h == 16) {
        down = (hat & SDL_HAT_DOWN) != 0;
      } else if (h == 17) {
        down = (hat & SDL_HAT_RIGHT) != 0;
      } else if (h == 18) {
        for (int a = 2; a < std::min(joy.numAxes, 4); ++a) {
          if (std::abs(static_cast<int>(SDL_GetJoystickAxis(joy.handle, a)) -
                       static_cast<int>(joy.axisRest[a])) > 12000) {
            down = true;
          }
        }
      } else {
        const auto& bdef = kPadButtons[kPadHotspots[h].uiBtnIdx];
        if (bdef.role == PadUiRole::RawSlot) {
          const int raw = g_app.rawMapping[bdef.controllerSlot];
          int axis = 0;
          int sign = 0;
          if (stickinput::DecodeAxisBinding(raw, &axis, &sign)) {
            if (axis >= 0 && axis < joy.numAxes && axis < kJoystickMaxAxes) {
              const int diff = static_cast<int>(SDL_GetJoystickAxis(joy.handle, axis)) -
                               static_cast<int>(joy.axisRest[axis]);
              down = (diff * sign) > 11000;
            }
          } else if (raw >= 0 && raw < joy.numButtons) {
            down = SDL_GetJoystickButton(joy.handle, raw) != 0;
          }
        }
      }
      if (down) {
        mask |= (1u << h);
      }
    }
    if (mask != g_app.livePressedMask) {
      g_app.livePressedMask = mask;
      if (g_app.padCanvas) {
        InvalidateRect(g_app.padCanvas, nullptr, FALSE);
      }
    }

    short x = joy.numAxes > 0 ? SDL_GetJoystickAxis(joy.handle, 0) : 0;
    short y = joy.numAxes > 1 ? SDL_GetJoystickAxis(joy.handle, 1) : 0;
    std::wstring pressed;
    for (int b = 0; b < joy.numButtons && b < kJoystickMaxButtons; ++b) {
      if (SDL_GetJoystickButton(joy.handle, b)) {
        wchar_t nb[16];
        swprintf_s(nb, L" D%d", b);
        pressed += nb;
      }
    }
    if (joy.numHats > 0 && hat != 0) {
      pressed += L" Hat";
    }
    if (g_app.hoveredHotspot < 0) {
      wchar_t liveMsg[160];
      swprintf_s(liveMsg, L"Canl\u0131 Kol: X=%d Y=%d%s", static_cast<int>(x), static_cast<int>(y),
                 pressed.empty() ? L"" : (L" | Bas\u0131l\u0131:" + pressed).c_str());
      SetWindowTextW(g_app.lblPadLive, liveMsg);
    }
    return;
  }

  if (GetTickCount() - g_app.listeningStartTick > 6000) {
    g_app.listeningRaw = false;
    RefreshPadButtonLabels();
    if (g_app.padCanvas) InvalidateRect(g_app.padCanvas, nullptr, FALSE);
    SetWindowTextW(g_app.lblPadLive, L"Tu\u015f dinleme s\u00fcresi doldu.");
    return;
  }

  int detected = -9999;
  for (int b = 0; b < joy.numButtons && b < kJoystickMaxButtons; ++b) {
    if (SDL_GetJoystickButton(joy.handle, b)) {
      detected = b;
      break;
    }
  }
  if (detected == -9999) {
    for (int a = 0; a < joy.numAxes && a < kJoystickMaxAxes; ++a) {
      const int cur = SDL_GetJoystickAxis(joy.handle, a);
      const int base = (a < static_cast<int>(g_app.initialAxesSnapshot.size()))
                           ? g_app.initialAxesSnapshot[a]
                           : 0;
      if (std::abs(cur - base) > 16000) {
        detected = stickinput::EncodeAxisBinding(a, (cur > base) ? 1 : -1);
        break;
      }
    }
  }
  if (detected != -9999) {
    g_app.rawMapping[g_app.listeningRawSlot] = detected;
    g_app.listeningRaw = false;
    RefreshPadButtonLabels();
    if (g_app.padCanvas) InvalidateRect(g_app.padCanvas, nullptr, FALSE);
    wchar_t msg[128];
    swprintf_s(msg, L"Atand\u0131: %s -> %s", kControllerSlotNames[g_app.listeningRawSlot],
               FormatRawGamepadBinding(detected).c_str());
    SetWindowTextW(g_app.lblPadLive, msg);
  }
}

int HitTestPadHotspot(int x, int y) {
  for (int i = 0; i < static_cast<int>(std::size(kPadHotspots)); ++i) {
    const auto& hs = kPadHotspots[i];
    if (hs.isCircle) {
      const int dx = x - hs.x0;
      const int dy = y - hs.y0;
      if (dx * dx + dy * dy <= hs.x1 * hs.x1)
        return i;
    } else {
      if (x >= hs.x0 && x <= hs.x1 && y >= hs.y0 && y <= hs.y1)
        return i;
    }
  }
  return -1;
}

void DrawTranslucentCyanHighlight(HDC hdcDst, const PadHotspot& hs, BYTE alpha,
                                  bool liveGlow = false) {
  const int rx = hs.isCircle ? (hs.x0 - hs.x1) : hs.x0;
  const int ry = hs.isCircle ? (hs.y0 - hs.x1) : hs.y0;
  const int rw = hs.isCircle ? (hs.x1 * 2) : (hs.x1 - hs.x0);
  const int rh = hs.isCircle ? (hs.x1 * 2) : (hs.y1 - hs.y0);
  if (rw <= 0 || rh <= 0)
    return;

  HDC hdcSrc = CreateCompatibleDC(hdcDst);
  BITMAPINFO bmi = {};
  bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bmi.bmiHeader.biWidth = rw;
  bmi.bmiHeader.biHeight = -rh;
  bmi.bmiHeader.biPlanes = 1;
  bmi.bmiHeader.biBitCount = 32;
  bmi.bmiHeader.biCompression = BI_RGB;
  void* bits = nullptr;
  HBITMAP bmp = CreateDIBSection(hdcDst, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
  HBITMAP oldBmp = reinterpret_cast<HBITMAP>(SelectObject(hdcSrc, bmp));

  if (bits) {
    auto* px = reinterpret_cast<unsigned int*>(bits);
    const unsigned int fillPix = liveGlow
                                     ? ((255u << 24) | (64u << 16) | (255u << 8) | 128u)
                                     : ((255u << 24) | (24u << 16) | (176u << 8) | 255u);
    const unsigned int borderPix = liveGlow
                                       ? ((255u << 24) | (255u << 16) | (255u << 8) | 255u)
                                       : ((255u << 24) | (0u << 16) | (120u << 8) | 235u);
    for (int py = 0; py < rh; ++py) {
      for (int pxX = 0; pxX < rw; ++pxX) {
        if (hs.isCircle) {
          const float cx = rw * 0.5f;
          const float cy = rh * 0.5f;
          const float dx = pxX + 0.5f - cx;
          const float dy = py + 0.5f - cy;
          const float dist = std::sqrt(dx * dx + dy * dy);
          if (dist <= rw * 0.5f) {
            px[py * rw + pxX] = (dist >= rw * 0.5f - 1.8f) ? borderPix : fillPix;
          } else {
            px[py * rw + pxX] = 0;
          }
        } else {
          const bool edge = (pxX < 2 || pxX >= rw - 2 || py < 2 || py >= rh - 2);
          px[py * rw + pxX] = edge ? borderPix : fillPix;
        }
      }
    }
    BLENDFUNCTION bf = {};
    bf.BlendOp = AC_SRC_OVER;
    const float aScale = alpha / 255.0f;
    for (int i = 0; i < rw * rh; ++i) {
      unsigned int c = px[i];
      if ((c >> 24) == 0)
        continue;
      unsigned int r = static_cast<unsigned int>(((c >> 16) & 0xFF) * aScale);
      unsigned int g = static_cast<unsigned int>(((c >> 8) & 0xFF) * aScale);
      unsigned int b = static_cast<unsigned int>((c & 0xFF) * aScale);
      px[i] = (static_cast<unsigned int>(alpha) << 24) | (r << 16) | (g << 8) | b;
    }
    bf.SourceConstantAlpha = 255;
    bf.AlphaFormat = AC_SRC_ALPHA;
    AlphaBlend(hdcDst, rx, ry, rw, rh, hdcSrc, 0, 0, rw, rh, bf);
  }

  SelectObject(hdcSrc, oldBmp);
  DeleteObject(bmp);
  DeleteDC(hdcSrc);
}

LRESULT CALLBACK PadCanvasProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  switch (msg) {
    case WM_SETCURSOR:
      if (g_app.hoveredHotspot >= 0) {
        SetCursor(LoadCursorW(nullptr, IDC_HAND));
        return TRUE;
      }
      break;

    case WM_MOUSEMOVE: {
      TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, hwnd, 0};
      TrackMouseEvent(&tme);
      const int x = static_cast<short>(LOWORD(lParam));
      const int y = static_cast<short>(HIWORD(lParam));
      const int hit = HitTestPadHotspot(x, y);
      if (hit != g_app.hoveredHotspot) {
        g_app.hoveredHotspot = hit;
        InvalidateRect(hwnd, nullptr, FALSE);
        if (!g_app.listeningRaw) {
          if (hit >= 0) {
            const auto& hs = kPadHotspots[hit];
            const auto& bdef = kPadButtons[hs.uiBtnIdx];
            std::wstring cur = (bdef.role == PadUiRole::RawSlot)
                                   ? FormatRawGamepadBinding(g_app.rawMapping[bdef.controllerSlot])
                                   : L"Kalibrasyon";
            wchar_t tip[160];
            swprintf_s(tip, L"T\u0131kla ve Ata: %s -> [%s]", hs.label, cur.c_str());
            SetWindowTextW(g_app.lblPadLive, tip);
          } else {
            SetWindowTextW(g_app.lblPadLive,
                           L"Kol \u00fczerinde bir tu\u015fa veya soldaki/sa\u011fdaki d\u00fc\u011fmelere t\u0131klay\u0131n.");
          }
        }
      }
      return 0;
    }

    case WM_MOUSELEAVE:
      if (g_app.hoveredHotspot != -1) {
        g_app.hoveredHotspot = -1;
        InvalidateRect(hwnd, nullptr, FALSE);
      }
      return 0;

    case WM_LBUTTONDOWN: {
      const int x = static_cast<short>(LOWORD(lParam));
      const int y = static_cast<short>(HIWORD(lParam));
      const int hit = HitTestPadHotspot(x, y);
      if (hit >= 0) {
        SendMessageW(g_app.mainWnd, WM_COMMAND,
                     MAKEWPARAM(IDC_PAD_BTN_BASE + kPadHotspots[hit].uiBtnIdx, BN_CLICKED),
                     reinterpret_cast<LPARAM>(g_app.padBtns[kPadHotspots[hit].uiBtnIdx]));
        InvalidateRect(hwnd, nullptr, FALSE);
      }
      return 0;
    }

    case WM_PAINT: {
      PAINTSTRUCT ps;
      HDC hdc = BeginPaint(hwnd, &ps);
      RECT rc;
      GetClientRect(hwnd, &rc);
      const int cw = rc.right - rc.left;
      const int ch = rc.bottom - rc.top;

      HDC memDc = CreateCompatibleDC(hdc);
      HBITMAP backBmp = CreateCompatibleBitmap(hdc, cw, ch);
      HBITMAP oldBack = reinterpret_cast<HBITMAP>(SelectObject(memDc, backBmp));

      FillRect(memDc, &rc, reinterpret_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
      if (g_app.padBmp) {
        HDC bmpDc = CreateCompatibleDC(hdc);
        HBITMAP oldB = reinterpret_cast<HBITMAP>(SelectObject(bmpDc, g_app.padBmp));
        BitBlt(memDc, 0, 0, 280, 285, bmpDc, 0, 0, SRCCOPY);
        SelectObject(bmpDc, oldB);
        DeleteDC(bmpDc);
      }

      // Light up any controller buttons physically pressed right now!
      int firstLiveIdx = -1;
      for (int i = 0; i < static_cast<int>(std::size(kPadHotspots)); ++i) {
        if ((g_app.livePressedMask & (1u << i)) != 0) {
          DrawTranslucentCyanHighlight(memDc, kPadHotspots[i], 215, true);
          if (firstLiveIdx < 0)
            firstLiveIdx = i;
        }
      }

      const int activeIdx = g_app.hoveredHotspot;
      if (activeIdx >= 0 && activeIdx < static_cast<int>(std::size(kPadHotspots))) {
        DrawTranslucentCyanHighlight(memDc, kPadHotspots[activeIdx], 155);
      }
      if (g_app.listeningRaw && g_app.listeningUiBtnIdx >= 0) {
        for (const auto& hs : kPadHotspots) {
          if (hs.uiBtnIdx == g_app.listeningUiBtnIdx) {
            DrawTranslucentCyanHighlight(memDc, hs, 195);
            break;
          }
        }
      }

      if (activeIdx >= 0 || firstLiveIdx >= 0) {
        const auto& hs = kPadHotspots[(activeIdx >= 0) ? activeIdx : firstLiveIdx];
        SetBkMode(memDc, OPAQUE);
        SetBkColor(memDc, (activeIdx >= 0) ? RGB(230, 245, 255) : RGB(220, 255, 232));
        SetTextColor(memDc, (activeIdx >= 0) ? RGB(12, 72, 145) : RGB(10, 115, 55));
        HFONT oldF = reinterpret_cast<HFONT>(SelectObject(memDc, g_app.boldFont));
        RECT tr = {10, ch - 26, cw - 10, ch - 6};
        DrawTextW(memDc, hs.label, -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SelectObject(memDc, oldF);
      }

      BitBlt(hdc, 0, 0, cw, ch, memDc, 0, 0, SRCCOPY);
      SelectObject(memDc, oldBack);
      DeleteObject(backBmp);
      DeleteDC(memDc);
      EndPaint(hwnd, &ps);
      return 0;
    }
  }
  return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void BuildUiControls(HWND hwnd) {
  g_app.mainWnd = hwnd;
  g_app.bgBrush = GetSysColorBrush(COLOR_BTNFACE);
  g_app.uiFont = CreateFontW(15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                             DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
  g_app.boldFont = CreateFontW(15, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                               OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                               DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

  g_app.tabCtrl = CreateWindowExW(0, WC_TABCONTROLW, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
                                  10, 8, 540, 492, hwnd, reinterpret_cast<HMENU>(IDC_TAB),
                                  GetModuleHandleW(nullptr), nullptr);
  SendMessageW(g_app.tabCtrl, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.uiFont), TRUE);

  const wchar_t* tabTitles[6] = {
      L"G\u00f6r\u00fcnt\u00fc", L"Klavye", L"KntrlChz", L"Ses", L"\u00d6zellikler",
      L"Mod Se\u00e7ici",
  };
  for (int i = 0; i < 6; ++i) {
    TCITEMW tie = {};
    tie.mask = TCIF_TEXT;
    tie.pszText = const_cast<wchar_t*>(tabTitles[i]);
    TabCtrl_InsertItem(g_app.tabCtrl, i, &tie);
  }

  // ---- TAB 0: Görüntü ----
  AddCtrl(0, L"BUTTON", L"\u00c7\u00f6z\u00fcn\u00fcrl\u00fck ve Ekran Modu", BS_GROUPBOX, 22, 42, 514, 120, -1);
  AddCtrl(0, L"STATIC", L"\u00c7\u00f6z\u00fcn\u00fcrl\u00fck:", 0, 36, 70, 95, 20, -1);
  g_app.cbRes = AddCtrl(0, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, 134, 66, 175, 190,
                        IDC_CB_RESOLUTION);
  for (const auto& r : kResolutions)
    SendMessageW(g_app.cbRes, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(r.label));

  AddCtrl(0, L"STATIC", L"Renk:", 0, 322, 70, 45, 20, -1);
  g_app.cbBpp = AddCtrl(0, L"COMBOBOX", L"", CBS_DROPDOWNLIST, 372, 66, 150, 90, IDC_CB_BPP);
  SendMessageW(g_app.cbBpp, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"32-bit Kalite"));
  SendMessageW(g_app.cbBpp, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"16-bit H\u0131z"));

  g_app.chkFullscreen =
      AddCtrl(0, L"BUTTON", L"Tam Ekran (Fullscreen)", BS_AUTOCHECKBOX, 36, 100, 175, 22, IDC_CHK_FULLSCREEN);
  g_app.chkVsync = AddCtrl(0, L"BUTTON", L"VSync (G\u00f6r\u00fcnt\u00fc Y\u0131rt\u0131lmas\u0131n\u0131 \u00d6nle)",
                           BS_AUTOCHECKBOX, 224, 100, 275, 22, IDC_CHK_VSYNC);
  AddCtrl(0, L"STATIC", L"Resim Kalitesi:", 0, 36, 130, 95, 20, -1);
  AddCtrl(0, L"BUTTON", L"D\u00fc\u015f\u00fck", BS_PUSHBUTTON, 134, 126, 86, 25, IDC_BTN_PRESET_LOW);
  AddCtrl(0, L"BUTTON", L"Orta", BS_PUSHBUTTON, 228, 126, 86, 25, IDC_BTN_PRESET_MED);
  AddCtrl(0, L"BUTTON", L"Y\u00fcksek", BS_PUSHBUTTON, 322, 126, 86, 25, IDC_BTN_PRESET_HIGH);
  AddCtrl(0, L"BUTTON", L"Ultra", BS_PUSHBUTTON, 416, 126, 98, 25, IDC_BTN_PRESET_ULTRA);

  AddCtrl(0, L"BUTTON", L"Detayl\u0131 Grafik, Performans ve Stadyum Efektleri", BS_GROUPBOX, 22, 170,
          514, 256, -1);

  AddCtrl(0, L"STATIC", L"G\u00f6lge PCF:", 0, 36, 198, 76, 20, -1);
  g_app.cbPcfQuality = AddCtrl(0, L"COMBOBOX", L"", CBS_DROPDOWNLIST, 114, 194, 140, 120,
                               IDC_CB_PCF_QUALITY);
  SendMessageW(g_app.cbPcfQuality, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Kapal\u0131"));
  SendMessageW(g_app.cbPcfQuality, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"H\u0131zl\u0131 (8 \u00d6rnek)"));
  SendMessageW(g_app.cbPcfQuality, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Y\u00fcksek (16 \u00d6rnek)"));

  AddCtrl(0, L"STATIC", L"SSAO:", 0, 274, 198, 60, 20, -1);
  g_app.cbSsaoQuality = AddCtrl(0, L"COMBOBOX", L"", CBS_DROPDOWNLIST, 338, 194, 178, 130,
                                IDC_CB_SSAO_QUALITY);
  SendMessageW(g_app.cbSsaoQuality, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Kapal\u0131"));
  SendMessageW(g_app.cbSsaoQuality, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"D\u00fc\u015f\u00fck (12 \u00d6rnek)"));
  SendMessageW(g_app.cbSsaoQuality, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Orta (16 \u00d6rnek)"));
  SendMessageW(g_app.cbSsaoQuality, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Y\u00fcksek (32 \u00d6rnek)"));

  AddCtrl(0, L"STATIC", L"Bloom:", 0, 36, 234, 76, 20, -1);
  g_app.cbBloomQuality = AddCtrl(0, L"COMBOBOX", L"", CBS_DROPDOWNLIST, 114, 230, 140, 120,
                                 IDC_CB_BLOOM_QUALITY);
  SendMessageW(g_app.cbBloomQuality, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Kapal\u0131"));
  SendMessageW(g_app.cbBloomQuality, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"D\u00fc\u015f\u00fck (H\u0131zl\u0131)"));
  SendMessageW(g_app.cbBloomQuality, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Y\u00fcksek (Kalite)"));

  g_app.chkFxaa =
      AddCtrl(0, L"BUTTON", L"FXAA Yumu\u015fatma", BS_AUTOCHECKBOX, 274, 232, 118, 22, IDC_CHK_FXAA);
  g_app.chkSharpen =
      AddCtrl(0, L"BUTTON", L"CAS Keskinlik", BS_AUTOCHECKBOX, 398, 232, 120, 22, IDC_CHK_SHARPEN);

  AddCtrl(0, L"STATIC", L"FPS S\u0131n\u0131r\u0131:", 0, 36, 270, 76, 20, -1);
  g_app.cbFpsCap = AddCtrl(0, L"COMBOBOX", L"", CBS_DROPDOWNLIST, 114, 266, 140, 160, IDC_CB_FPS_CAP);
  SendMessageW(g_app.cbFpsCap, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"30 FPS (33 ms)"));
  SendMessageW(g_app.cbFpsCap, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"60 FPS (16 ms)"));
  SendMessageW(g_app.cbFpsCap, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"75 FPS (13 ms)"));
  SendMessageW(g_app.cbFpsCap, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"120 FPS (8 ms)"));
  SendMessageW(g_app.cbFpsCap, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"144 FPS (7 ms)"));
  SendMessageW(g_app.cbFpsCap, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"240 FPS (4 ms)"));

  AddCtrl(0, L"STATIC", L"Men\u00fc FPS:", 0, 274, 270, 62, 20, -1);
  g_app.cbMenuFpsCap = AddCtrl(0, L"COMBOBOX", L"", CBS_DROPDOWNLIST, 338, 266, 178, 120,
                               IDC_CB_MENU_FPS_CAP);
  SendMessageW(g_app.cbMenuFpsCap, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Oyun FPS ile Ayn\u0131"));
  SendMessageW(g_app.cbMenuFpsCap, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"30 FPS (Tasarruf)"));
  SendMessageW(g_app.cbMenuFpsCap, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"60 FPS"));

  AddCtrl(0, L"STATIC", L"Parlakl\u0131k:", 0, 36, 306, 72, 20, -1);
  g_app.sldGamma = AddCtrl(0, TRACKBAR_CLASSW, L"", TBS_AUTOTICKS, 112, 302, 115, 26, IDC_SLD_GAMMA);
  SendMessageW(g_app.sldGamma, TBM_SETRANGE, TRUE, MAKELONG(70, 140));
  g_app.lblGamma = AddCtrl(0, L"STATIC", L"%100", 0, 232, 306, 42, 20, IDC_LBL_GAMMA_VAL);

  AddCtrl(0, L"STATIC", L"\u00c7im Tonu:", 0, 282, 306, 72, 20, -1);
  g_app.sldPitchTone =
      AddCtrl(0, TRACKBAR_CLASSW, L"", TBS_AUTOTICKS, 358, 302, 115, 26, IDC_SLD_PITCH_TONE);
  SendMessageW(g_app.sldPitchTone, TBM_SETRANGE, TRUE, MAKELONG(0, 100));
  g_app.lblPitch = AddCtrl(0, L"STATIC", L"%50", 0, 478, 306, 42, 20, IDC_LBL_PITCH_VAL);

  AddCtrl(0, L"STATIC", L"Ma\u00e7 Saati:", 0, 36, 344, 75, 20, -1);
  g_app.cbTod = AddCtrl(0, L"COMBOBOX", L"", CBS_DROPDOWNLIST, 114, 340, 145, 110, IDC_CB_TIMEOFDAY);
  SendMessageW(g_app.cbTod, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"G\u00fcnd\u00fcz"));
  SendMessageW(g_app.cbTod, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Ak\u015fam \u00dcst\u00fc"));
  SendMessageW(g_app.cbTod, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Gece (Projekt\u00f6r)"));

  AddCtrl(0, L"STATIC", L"Hava:", 0, 282, 344, 48, 20, -1);
  g_app.cbWeather = AddCtrl(0, L"COMBOBOX", L"", CBS_DROPDOWNLIST, 336, 340, 180, 110, IDC_CB_WEATHER);
  SendMessageW(g_app.cbWeather, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"A\u00e7\u0131k"));
  SendMessageW(g_app.cbWeather, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Bulutlu"));
  SendMessageW(g_app.cbWeather, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Ya\u011fmurlu (Islak)"));

  AddCtrl(0, L"STATIC", L"Doku Filtreleme:", 0, 36, 382, 102, 20, -1);
  g_app.cbTexFilter =
      AddCtrl(0, L"COMBOBOX", L"", CBS_DROPDOWNLIST, 140, 378, 155, 110, IDC_CB_TEX_FILTER);
  SendMessageW(g_app.cbTexFilter, CB_ADDSTRING, 0,
               reinterpret_cast<LPARAM>(L"Bilinear (Mipmap'li)"));
  SendMessageW(g_app.cbTexFilter, CB_ADDSTRING, 0,
               reinterpret_cast<LPARAM>(L"Trilinear (Mipmap'li)"));

  AddCtrl(0, L"STATIC", L"Anizotropik:", 0, 306, 382, 76, 20, -1);
  g_app.cbAniso = AddCtrl(0, L"COMBOBOX", L"", CBS_DROPDOWNLIST, 384, 378, 132, 130, IDC_CB_ANISO);
  SendMessageW(g_app.cbAniso, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Kapal\u0131 (1x)"));
  SendMessageW(g_app.cbAniso, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"2x"));
  SendMessageW(g_app.cbAniso, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"4x"));
  SendMessageW(g_app.cbAniso, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"8x"));
  SendMessageW(g_app.cbAniso, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"16x"));

  // ---- TAB 1: Klavye ----
  AddCtrl(1, L"STATIC", L"Klavye Tu\u015f Atamalar\u0131 (De\u011fi\u015ftirmek i\u00e7in sat\u0131r se\u00e7ip butona t\u0131klay\u0131n):",
          0, 22, 46, 490, 20, -1);
  g_app.lvKeys = AddCtrl(1, WC_LISTVIEWW, L"", LVS_REPORT | LVS_SINGLESEL | WS_BORDER, 22, 70, 514,
                         366, IDC_LV_KEYS);
  ListView_SetExtendedListViewStyle(g_app.lvKeys, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
  LVCOLUMNW kcol = {};
  kcol.mask = LVCF_TEXT | LVCF_WIDTH;
  kcol.cx = 310;
  kcol.pszText = const_cast<wchar_t*>(L"Oyun \u0130\u015flevi");
  ListView_InsertColumn(g_app.lvKeys, 0, &kcol);
  kcol.cx = 175;
  kcol.pszText = const_cast<wchar_t*>(L"Atanan Klavye Tu\u015fu");
  ListView_InsertColumn(g_app.lvKeys, 1, &kcol);

  AddCtrl(1, L"BUTTON", L"Se\u00e7ili Tu\u015fu De\u011fi\u015ftir", BS_PUSHBUTTON, 22, 446, 200, 28,
          IDC_BTN_LISTEN_KEY);
  AddCtrl(1, L"BUTTON", L"Varsay\u0131lan Klavye Ayarlar\u0131", BS_PUSHBUTTON, 326, 446, 210, 28,
          IDC_BTN_RESET_KEYS);

  // ---- TAB 2: KntrlChz (Exact PES 2013 Ayarlar Layout!) ----
  AddCtrl(2, L"STATIC", L"KntrlChz", 0, 20, 44, 58, 20, -1);
  g_app.cbKntrlSlot = AddCtrl(2, L"COMBOBOX", L"", CBS_DROPDOWNLIST, 82, 40, 140, 100, IDC_CB_KNTRL_SLOT);
  SendMessageW(g_app.cbKntrlSlot, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"KntrlChz 1"));
  SendMessageW(g_app.cbKntrlSlot, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"KntrlChz 2"));

  g_app.rdDirectInput = AddCtrl(2, L"BUTTON", L"DirectInput", BS_AUTORADIOBUTTON | WS_GROUP, 326, 42,
                                92, 20, IDC_RD_DIRECTINPUT);
  g_app.rdXInput = AddCtrl(2, L"BUTTON", L"XInput", BS_AUTORADIOBUTTON, 440, 42, 76, 20, IDC_RD_XINPUT);

  AddCtrl(2, L"STATIC", L"Ayg\u0131t", 0, 20, 72, 58, 20, -1);
  g_app.cbJoy =
      AddCtrl(2, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, 82, 68, 392, 160, IDC_CB_JOYSTICK);
  AddCtrl(2, L"BUTTON", L"Yenile", BS_PUSHBUTTON, 480, 67, 56, 24, IDC_BTN_REFRESH_JOY);

  // Center Interactive Xbox 360 Canvas (exact screenshot proportion + hover/click hotspots!)
  g_app.padBmp = LoadUiBmp("controller_xbox.bmp");
  g_app.padCanvas = CreateWindowExW(0, L"LeagueSoccerPadCanvas", L"",
                                    WS_CHILD | WS_BORDER, 140, 104, 280, 285,
                                    g_app.mainWnd, nullptr, GetModuleHandleW(nullptr), nullptr);
  g_app.tabWidgets[2].push_back(g_app.padCanvas);

  // Left & Right 12 icon + button rows
  for (int i = 0; i < 24; ++i) {
    const auto& def = kPadButtons[i];
    const int y = 104 + def.row * 26;
    const int iconX = def.isRightColumn ? 426 : 16;
    const int btnX = def.isRightColumn ? 448 : 38;
    HWND ico = AddCtrl(2, L"STATIC", L"", SS_BITMAP | SS_CENTERIMAGE, iconX, y + 1, 20, 20, -1);
    if (HBITMAP hIco = LoadUiBmp(def.iconName)) {
      SendMessageW(ico, STM_SETIMAGE, IMAGE_BITMAP, reinterpret_cast<LPARAM>(hIco));
    }
    g_app.padBtns[i] =
        AddCtrl(2, L"BUTTON", L"...", BS_PUSHBUTTON, btnX, y, 88, 22, IDC_PAD_BTN_BASE + i);
  }

  AddCtrl(2, L"BUTTON", L"Varsay\u0131lan Ayarlar'a d\u00f6n", BS_PUSHBUTTON, 140, 394, 280, 24,
          IDC_BTN_RESET_PAD);

  // Quick Function Remap strip & live monitor at bottom of KntrlChz
  AddCtrl(2, L"STATIC", L"\u0130\u015flev:", 0, 16, 428, 42, 20, -1);
  g_app.cbFuncSel =
      AddCtrl(2, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, 60, 424, 175, 220, IDC_CB_FUNC_SEL);
  for (const wchar_t* fn : kButtonFunctionNames)
    SendMessageW(g_app.cbFuncSel, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(fn));
  SendMessageW(g_app.cbFuncSel, CB_SETCURSEL, 7, 0);

  AddCtrl(2, L"STATIC", L"=", 0, 240, 428, 12, 20, -1);
  g_app.cbFuncBtn = AddCtrl(2, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, 256, 424, 180, 200,
                            IDC_CB_FUNC_BTN);
  for (const wchar_t* bn : kControllerSlotNames)
    SendMessageW(g_app.cbFuncBtn, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(bn));
  AddCtrl(2, L"BUTTON", L"Ata", BS_PUSHBUTTON, 444, 423, 92, 24, IDC_BTN_ASSIGN_FUNC);

  g_app.lblPadLive = AddCtrl(2, L"STATIC", L"Canl\u0131 Kol: (ba\u011fl\u0131 joystick bekleniyor)", 0,
                             16, 458, 520, 20, IDC_LBL_PAD_LIVE);

  // ---- TAB 3: Ses & Spiker ----
  AddCtrl(3, L"BUTTON", L"Ses ve Spiker Ayarlar\u0131", BS_GROUPBOX, 22, 46, 514, 268, -1);
  AddCtrl(3, L"STATIC", L"Ana Ses Seviyesi:", 0, 40, 82, 130, 20, -1);
  g_app.sldVolume = AddCtrl(3, TRACKBAR_CLASSW, L"", TBS_AUTOTICKS, 178, 78, 250, 26, IDC_SLD_VOLUME);
  SendMessageW(g_app.sldVolume, TBM_SETRANGE, TRUE, MAKELONG(0, 100));
  g_app.lblVol = AddCtrl(3, L"STATIC", L"%50", 0, 440, 82, 55, 20, IDC_LBL_VOLUME_VAL);

  AddCtrl(3, L"STATIC", L"Spiker Dili:", 0, 40, 126, 130, 20, -1);
  g_app.cbCommentary =
      AddCtrl(3, L"COMBOBOX", L"", CBS_DROPDOWNLIST, 178, 122, 315, 130, IDC_CB_COMMENTARY);
  SendMessageW(g_app.cbCommentary, CB_ADDSTRING, 0,
               reinterpret_cast<LPARAM>(L"Otomatik (Oyun Diline G\u00f6re)"));
  SendMessageW(g_app.cbCommentary, CB_ADDSTRING, 0,
               reinterpret_cast<LPARAM>(L"T\u00fcrk\u00e7e Spiker (Fenerbah\u00e7e & S\u00fcper Lig \u00d6zel)"));
  SendMessageW(g_app.cbCommentary, CB_ADDSTRING, 0,
               reinterpret_cast<LPARAM>(L"\u0130ngilizce Spiker (English Broadcast)"));
  SendMessageW(g_app.cbCommentary, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Spiker Kapal\u0131"));

  AddCtrl(3, L"STATIC", L"Spiker Ses Seviyesi:", 0, 40, 170, 130, 20, -1);
  g_app.sldCommVol = AddCtrl(3, TRACKBAR_CLASSW, L"", TBS_AUTOTICKS, 178, 166, 250, 26, IDC_SLD_COMM_VOL);
  SendMessageW(g_app.sldCommVol, TBM_SETRANGE, TRUE, MAKELONG(0, 100));
  g_app.lblCommVol = AddCtrl(3, L"STATIC", L"%95", 0, 440, 170, 55, 20, IDC_LBL_COMM_VOL);

  g_app.chkChants = AddCtrl(
      3, L"BUTTON",
      L"Ma\u00e7 \u0130\u00e7i Tak\u0131m Tezah\u00fcratlar\u0131 ve Gol M\u00fczikleri (Fenerbah\u00e7e / Kul\u00fcp Mar\u015flar\u0131)",
      BS_AUTOCHECKBOX, 40, 214, 480, 24, IDC_CHK_CHANTS);
  g_app.chkMenuMusic = AddCtrl(
      3, L"BUTTON",
      L"Ana Men\u00fc M\u00fczi\u011fi (Aray\u00fcz M\u00fczi\u011fi ve Ge\u00e7i\u015f Efektleri)",
      BS_AUTOCHECKBOX, 40, 246, 480, 24, IDC_CHK_MENU_MUSIC);

  // ---- TAB 4: Özellikler ----
  AddCtrl(4, L"BUTTON", L"Genel ve Oynan\u0131\u015f \u00d6zellikleri", BS_GROUPBOX, 22, 46, 514, 340, -1);
  AddCtrl(4, L"STATIC", L"Oyun Dili:", 0, 40, 82, 130, 20, -1);
  g_app.cbLang = AddCtrl(4, L"COMBOBOX", L"", CBS_DROPDOWNLIST, 178, 78, 220, 140, IDC_CB_LANGUAGE);
  for (const wchar_t* ln : kLocaleNames)
    SendMessageW(g_app.cbLang, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(ln));

  AddCtrl(4, L"STATIC", L"Zorluk Seviyesi:", 0, 40, 122, 130, 20, -1);
  g_app.cbDiff = AddCtrl(4, L"COMBOBOX", L"", CBS_DROPDOWNLIST, 178, 118, 220, 140, IDC_CB_DIFFICULTY);
  const wchar_t* diffs[5] = {L"Amat\u00f6r", L"Normal", L"Profesyonel", L"En \u0130yi Oyuncu", L"S\u00fcperstar"};
  for (const wchar_t* d : diffs)
    SendMessageW(g_app.cbDiff, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(d));

  AddCtrl(4, L"STATIC", L"Varsay\u0131lan Stadyum:", 0, 40, 162, 130, 20, -1);
  g_app.cbStadium = AddCtrl(4, L"COMBOBOX", L"", CBS_DROPDOWNLIST, 178, 158, 280, 150, IDC_CB_STADIUM);
  const wchar_t* stadiums[6] = {
      L"Atat\u00fcrk Olimpiyat Arena", L"Kad\u0131k\u00f6y \u00dclker Stadyumu",
      L"Aslantepe Park Arena", L"Avrupa \u015eampiyonlar Arenası",
      L"Klasik Stadyum", L"A\u00e7\u0131k Antrenman Sahas\u0131",
  };
  for (const wchar_t* s : stadiums)
    SendMessageW(g_app.cbStadium, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(s));

  AddCtrl(4, L"STATIC", L"Varsay\u0131lan Top:", 0, 40, 202, 130, 20, -1);
  g_app.cbBall = AddCtrl(4, L"COMBOBOX", L"", CBS_DROPDOWNLIST, 178, 198, 280, 140, IDC_CB_BALL);
  const wchar_t* balls[5] = {
      L"Klasik Deri (Siyah-Beyaz)", L"\u015eampiyonlar Ligi Y\u0131ld\u0131zl\u0131",
      L"K\u0131\u015f Topu (Turuncu)", L"S\u00fcper Lig Resmi Top", L"Standart Top",
  };
  for (const wchar_t* b : balls)
    SendMessageW(g_app.cbBall, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(b));

  AddCtrl(4, L"STATIC", L"Ma\u00e7 S\u00fcresi:", 0, 40, 246, 130, 20, -1);
  g_app.sldDur = AddCtrl(4, TRACKBAR_CLASSW, L"", TBS_AUTOTICKS, 178, 242, 235, 26, IDC_SLD_DURATION);
  SendMessageW(g_app.sldDur, TBM_SETRANGE, TRUE, MAKELONG(5, 30));
  g_app.lblDur = AddCtrl(4, L"STATIC", L"15 dk", 0, 422, 246, 65, 20, IDC_LBL_DURATION_VAL);

  AddCtrl(4, L"STATIC", L"Kaleye \u015eut Deste\u011fi:", 0, 40, 290, 130, 20, -1);
  g_app.sldShot = AddCtrl(4, TRACKBAR_CLASSW, L"", TBS_AUTOTICKS, 178, 286, 235, 26, IDC_SLD_SHOT_ASSIST);
  SendMessageW(g_app.sldShot, TBM_SETRANGE, TRUE, MAKELONG(0, 100));
  g_app.lblShot = AddCtrl(4, L"STATIC", L"%85", 0, 422, 290, 65, 20, IDC_LBL_SHOT_VAL);

  AddCtrl(4, L"STATIC", L"Pas G\u00fcc\u00fc Deste\u011fi:", 0, 40, 334, 130, 20, -1);
  g_app.sldPass = AddCtrl(4, TRACKBAR_CLASSW, L"", TBS_AUTOTICKS, 178, 330, 235, 26, IDC_SLD_PASS_ASSIST);
  SendMessageW(g_app.sldPass, TBM_SETRANGE, TRUE, MAKELONG(0, 100));
  g_app.lblPass = AddCtrl(4, L"STATIC", L"%70", 0, 422, 334, 65, 20, IDC_LBL_PASS_VAL);

  // ---- TAB 5: Mod Seçici (exTReme 12 / PES 2013 Mod Paketi Yöneticisi) ----
  AddCtrl(5, L"BUTTON", L"Mod Se\u00e7ici - Oynan\u0131\u015f ve Stadyum Paketi", BS_GROUPBOX, 22, 46, 514, 340, -1);
  AddCtrl(5, L"STATIC", L"Oynan\u0131\u015f Modu:", 0, 40, 84, 130, 20, -1);
  g_app.cbModProfile = AddCtrl(5, L"COMBOBOX", L"", CBS_DROPDOWNLIST, 178, 80, 240, 140, IDC_CB_MOD_PROFILE);
  SendMessageW(g_app.cbModProfile, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"PES 2013 Klasik Denge"));
  SendMessageW(g_app.cbModProfile, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"exTReme 12 Ak\u0131c\u0131 Arcade"));
  SendMessageW(g_app.cbModProfile, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Sim\u00fclasyon Pro Ger\u00e7ek\u00e7i"));
  SendMessageW(g_app.cbModProfile, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Turnuva Rekabet\u00e7i"));
  AddCtrl(5, L"BUTTON", L"Uygula", BS_PUSHBUTTON, 426, 79, 90, 24, IDC_BTN_APPLY_MOD);

  AddCtrl(5, L"STATIC", L"Oyun H\u0131z\u0131 (-2..+2):", 0, 40, 128, 130, 20, -1);
  g_app.cbGameSpeed = AddCtrl(5, L"COMBOBOX", L"", CBS_DROPDOWNLIST, 178, 124, 180, 150, IDC_CB_GAME_SPEED);
  const wchar_t* spds[5] = {L"-2 (Yava\u015f)", L"-1", L"0 (Standart)", L"+1 (Ak\u0131c\u0131)", L"+2 (H\u0131zl\u0131)"};
  for (const wchar_t* s : spds)
    SendMessageW(g_app.cbGameSpeed, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(s));

  g_app.chkColoredNets = AddCtrl(
      5, L"BUTTON", L"Tak\u0131m Renkli Kale A\u011flar\u0131 (Ev/Deplasman Kul\u00fcp Renkleri)",
      BS_AUTOCHECKBOX, 40, 172, 460, 24, IDC_CHK_COLORED_NETS);
  g_app.chkPrematchChoreo = AddCtrl(
      5, L"BUTTON", L"Ma\u00e7 \u00d6ncesi Trib\u00fcn Koreografisi A\u00e7\u0131l\u0131\u015f \u015eovu",
      BS_AUTOCHECKBOX, 40, 206, 460, 24, IDC_CHK_PREMATCH_CHOREO);
  g_app.chkHudScoreboard = AddCtrl(
      5, L"BUTTON", L"Ma\u00e7 \u0130\u00e7i Skor Tabelas\u0131 ve Yay\u0131n Aray\u00fcz\u00fc",
      BS_AUTOCHECKBOX, 40, 240, 460, 24, IDC_CHK_HUD_SCOREBOARD);

  g_app.lblModInfo = AddCtrl(
      5, L"STATIC",
      L"FC 2027 Kadrolar (15 Lig, 280 Tak\u0131m, S\u00fcper Lig + 1. Lig) & \u0130kili Spiker + WebRTC Online Aktif.",
      0, 40, 290, 476, 44, -1);

  // ---- Bottom Bar (matches PES 2013 Ayarlar right-aligned buttons) ----
  g_app.lblStatus = CreateWindowExW(
      0, L"STATIC", (L"Ayarlar: " + g_app.configPath.filename().wstring()).c_str(),
      WS_CHILD | WS_VISIBLE | SS_ENDELLIPSIS, 12, 514, 190, 20, hwnd,
      reinterpret_cast<HMENU>(IDC_LBL_STATUS), GetModuleHandleW(nullptr), nullptr);
  SendMessageW(g_app.lblStatus, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.uiFont), TRUE);

  auto mkBtn = [&](const wchar_t* txt, int x, int w, int id, DWORD extra = 0) {
    HWND b = CreateWindowExW(0, L"BUTTON", txt, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | extra, x,
                             508, w, 28, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                             GetModuleHandleW(nullptr), nullptr);
    SendMessageW(b, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.uiFont), TRUE);
    return b;
  };
  mkBtn(L"Kaydet ve Ba\u015flat", 214, 138, IDC_BTN_LAUNCH);
  mkBtn(L"Tamam", 360, 90, IDC_BTN_OK, BS_DEFPUSHBUTTON);
  mkBtn(L"\u0130ptal Et", 458, 92, IDC_BTN_CANCEL);

  ShowActiveTab(2);  // Start on KntrlChz so PES 2013 pad configurator is immediately visible!
  TabCtrl_SetCurSel(g_app.tabCtrl, 2);
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  switch (msg) {
    case WM_CREATE:
      BuildUiControls(hwnd);
      LoadConfigToAllTabs();
      SetTimer(hwnd, kPollTimerId, 35, nullptr);
      return 0;

    case WM_CTLCOLORSTATIC: {
      HDC hdc = reinterpret_cast<HDC>(wParam);
      // Labels inside Tab body match clean white ComCtl32 tab surface; bottom bar matches dialog gray.
      HWND ctrl = reinterpret_cast<HWND>(lParam);
      if (ctrl == g_app.lblStatus) {
        SetBkColor(hdc, GetSysColor(COLOR_BTNFACE));
        return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_BTNFACE));
      }
      SetBkColor(hdc, GetSysColor(COLOR_WINDOW));
      return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_WINDOW));
    }

    case WM_TIMER:
      if (wParam == kPollTimerId)
        PollJoystickLive();
      return 0;

    case WM_NOTIFY: {
      auto* nm = reinterpret_cast<LPNMHDR>(lParam);
      if (nm->idFrom == IDC_TAB && nm->code == TCN_SELCHANGE) {
        g_app.listeningRaw = false;
        g_app.listeningKey = false;
        ShowActiveTab(TabCtrl_GetCurSel(g_app.tabCtrl));
      }
      return 0;
    }

    case WM_HSCROLL: {
      HWND sld = reinterpret_cast<HWND>(lParam);
      wchar_t buf[32];
      auto updPct = [&](HWND lbl) {
        int v = static_cast<int>(SendMessageW(sld, TBM_GETPOS, 0, 0));
        swprintf_s(buf, L"%%%d", v);
        SetWindowTextW(lbl, buf);
      };
      if (sld == g_app.sldGamma) updPct(g_app.lblGamma);
      else if (sld == g_app.sldPitchTone) updPct(g_app.lblPitch);
      else if (sld == g_app.sldVolume) updPct(g_app.lblVol);
      else if (sld == g_app.sldCommVol) updPct(g_app.lblCommVol);
      else if (sld == g_app.sldShot) updPct(g_app.lblShot);
      else if (sld == g_app.sldPass) updPct(g_app.lblPass);
      else if (sld == g_app.sldDur) {
        int v = static_cast<int>(SendMessageW(sld, TBM_GETPOS, 0, 0));
        swprintf_s(buf, L"%d dk", v);
        SetWindowTextW(g_app.lblDur, buf);
      }
      return 0;
    }

    case WM_KEYDOWN:
      if (g_app.listeningKey && g_app.listeningKeySlot >= 0) {
        const int sc = VkToSdlScancode(wParam);
        if (sc > 0) {
          g_app.cfg.SetInt(("input_keyboard_sc_" + std::to_string(g_app.listeningKeySlot)).c_str(),
                           sc);
          RefreshKeyboardList();
          SetWindowTextW(g_app.lblStatus, L"Klavye tu\u015fu g\u00fcncellendi.");
        }
        g_app.listeningKey = false;
        g_app.listeningKeySlot = -1;
        return 0;
      }
      break;

    case WM_COMMAND: {
      const int id = LOWORD(wParam);
      const int code = HIWORD(wParam);

      if (id >= IDC_PAD_BTN_BASE && id < IDC_PAD_BTN_BASE + 24) {
        const int idx = id - IDC_PAD_BTN_BASE;
        const auto& def = kPadButtons[idx];
        switch (def.role) {
          case PadUiRole::RawSlot: {
            if (g_app.joysticks.empty() || g_app.selectedJoy < 0) {
              SetWindowTextW(g_app.lblPadLive,
                             L"Atama i\u00e7in \u00f6nce ba\u011fl\u0131 bir joystick se\u00e7in.");
              break;
            }
            const auto& j = g_app.joysticks[g_app.selectedJoy];
            g_app.initialAxesSnapshot.clear();
            if (j.handle) {
              SDL_PumpEvents();
              SDL_UpdateJoysticks();
              for (int a = 0; a < j.numAxes && a < kJoystickMaxAxes; ++a)
                g_app.initialAxesSnapshot.push_back(SDL_GetJoystickAxis(j.handle, a));
            }
            g_app.listeningRaw = true;
            g_app.listeningRawSlot = def.controllerSlot;
            g_app.listeningUiBtnIdx = idx;
            g_app.listeningStartTick = GetTickCount();
            SetWindowTextW(g_app.padBtns[idx], L"Bas\u0131n...");
            SetWindowTextW(g_app.lblPadLive,
                           L"D\u0130NLEN\u0130YOR: Kolunuzda atamak istedi\u011finiz tu\u015fa/y\u00f6ne bas\u0131n...");
            if (g_app.padCanvas) InvalidateRect(g_app.padCanvas, nullptr, FALSE);
            break;
          }
          case PadUiRole::DpadHint:
            SetWindowTextW(g_app.lblPadLive,
                           L"D-Pad Hat (Y\u00f6n) otomatik tan\u0131n\u0131r; sol analog y\u00f6nleri a\u015fa\u011f\u0131dan de\u011fi\u015ftirilebilir.");
            break;
          case PadUiRole::Calibrate:
            if (g_app.selectedJoy >= 0 &&
                g_app.selectedJoy < static_cast<int>(g_app.joysticks.size()) &&
                g_app.joysticks[g_app.selectedJoy].handle) {
              const auto& j = g_app.joysticks[g_app.selectedJoy];
              const std::string prefix = "input_gamepad_" + j.identifier + "_calibration_";
              SDL_UpdateJoysticks();
              for (int a = 0; a < j.numAxes && a < kJoystickMaxAxes; ++a) {
                short v = SDL_GetJoystickAxis(j.handle, a);
                float rest = stickinput::DefaultAxisRest(static_cast<float>(v));
                g_app.cfg.Set((prefix + std::to_string(a) + "_min").c_str(), -32768.0f);
                g_app.cfg.Set((prefix + std::to_string(a) + "_max").c_str(), 32767.0f);
                g_app.cfg.Set((prefix + std::to_string(a) + "_rest").c_str(),
                              (std::abs(v) < 6000) ? static_cast<float>(v) : rest);
              }
              SetWindowTextW(g_app.lblPadLive, L"Analog merkez noktas\u0131 kalibre edildi.");
            }
            break;
          case PadUiRole::CyclePreset: {
            g_app.padPresetIdx = (g_app.padPresetIdx == 0) ? 1 : 0;
            const auto p = controlpresets::GamepadPresetFromInt(g_app.padPresetIdx);
            for (int f = 0; f < e_ButtonFunction_Size; ++f) {
              g_app.funcMapping[f] =
                  static_cast<int>(controlpresets::PresetButtonFor(p, static_cast<e_ButtonFunction>(f)));
            }
            RefreshPadButtonLabels();
            SetWindowTextW(g_app.lblPadLive,
                           g_app.padPresetIdx == 1 ? L"FIFA Alternatif \u015fablonu uyguland\u0131."
                                                   : L"PES Klasik \u015fablonu uyguland\u0131.");
            break;
          }
          case PadUiRole::CycleDeadzone:
            g_app.padDeadzoneIdx =
                (g_app.padDeadzoneIdx + 1) % controlpresets::kStickDeadzoneChoiceCount;
            RefreshPadButtonLabels();
            break;
          case PadUiRole::CycleRumble:
            g_app.padRumblePct = (g_app.padRumblePct <= 0) ? 100 : std::max(0, g_app.padRumblePct - 25);
            RefreshPadButtonLabels();
            break;
          case PadUiRole::ToggleInvertY:
            g_app.padInvertY = !g_app.padInvertY;
            RefreshPadButtonLabels();
            break;
        }
        return 0;
      }

      switch (id) {
        case IDC_BTN_PRESET_LOW: ApplyGraphicsPreset(0); break;
        case IDC_BTN_PRESET_MED: ApplyGraphicsPreset(1); break;
        case IDC_BTN_PRESET_HIGH: ApplyGraphicsPreset(2); break;
        case IDC_BTN_PRESET_ULTRA: ApplyGraphicsPreset(3); break;

        case IDC_CB_JOYSTICK:
          if (code == CBN_SELCHANGE) {
            SaveSelectedGamepadFromUi();
            int sel = static_cast<int>(SendMessageW(g_app.cbJoy, CB_GETCURSEL, 0, 0));
            g_app.selectedJoy = (sel >= 0 && sel < static_cast<int>(g_app.joysticks.size())) ? sel : -1;
            LoadSelectedGamepadIntoUi();
          }
          break;

        case IDC_BTN_REFRESH_JOY:
          RefreshJoystickDropdown();
          SetWindowTextW(g_app.lblPadLive, L"Joystick listesi g\u00fcncellendi.");
          break;

        case IDC_BTN_RESET_PAD:
          g_app.cfg.EraseWithPrefix("input_gamepad_" + CurrentPadId() + "_");
          LoadSelectedGamepadIntoUi();
          SetWindowTextW(g_app.lblPadLive, L"Varsay\u0131lan kol ayarlar\u0131na d\u00f6n\u00fcld\u00fc.");
          break;

        case IDC_RD_DIRECTINPUT:
        case IDC_RD_XINPUT:
          if (code == BN_CLICKED) {
            g_app.cfg.EraseWithPrefix("input_gamepad_" + CurrentPadId() + "_");
            LoadSelectedGamepadIntoUi();
            SetWindowTextW(g_app.lblPadLive,
                           id == IDC_RD_DIRECTINPUT
                               ? L"Evrensel DirectInput profili y\u00fcklendi."
                               : L"Evrensel XInput profili y\u00fcklendi.");
          }
          break;

        case IDC_CB_FUNC_SEL:
          if (code == CBN_SELCHANGE) {
            int sel = static_cast<int>(SendMessageW(g_app.cbFuncSel, CB_GETCURSEL, 0, 0));
            if (sel >= 0 && sel < e_ButtonFunction_Size)
              SendMessageW(g_app.cbFuncBtn, CB_SETCURSEL, g_app.funcMapping[sel], 0);
          }
          break;

        case IDC_BTN_ASSIGN_FUNC: {
          int fSel = static_cast<int>(SendMessageW(g_app.cbFuncSel, CB_GETCURSEL, 0, 0));
          int bSel = static_cast<int>(SendMessageW(g_app.cbFuncBtn, CB_GETCURSEL, 0, 0));
          if (fSel >= 0 && fSel < e_ButtonFunction_Size && bSel >= 0 && bSel < e_ControllerButton_Size) {
            g_app.funcMapping[fSel] = bSel;
            SetWindowTextW(g_app.lblPadLive, L"Oyun i\u00e7i i\u015flev atamas\u0131 g\u00fcncellendi.");
          }
        } break;

        case IDC_BTN_LISTEN_KEY: {
          int sel = ListView_GetNextItem(g_app.lvKeys, -1, LVNI_SELECTED);
          if (sel >= 0 && sel < e_ButtonFunction_Size) {
            g_app.listeningKeySlot = sel;
            g_app.listeningKey = true;
            SetWindowTextW(g_app.lblStatus, L"Klavyeden tu\u015fa bas\u0131n...");
            SetFocus(hwnd);
          }
        } break;

        case IDC_BTN_RESET_KEYS:
          g_app.cfg.EraseWithPrefix("input_keyboard_");
          RefreshKeyboardList();
          SetWindowTextW(g_app.lblStatus, L"Klavye varsay\u0131lanlar\u0131na d\u00f6n\u00fcld\u00fc.");
          break;

        case IDC_BTN_APPLY_MOD: {
          const int modIdx =
              std::clamp(static_cast<int>(SendMessageW(g_app.cbModProfile, CB_GETCURSEL, 0, 0)), 0,
                         3);
          if (modIdx == 1) {  // exTReme 12 Akıcı Arcade
            SendMessageW(g_app.cbGameSpeed, CB_SETCURSEL, 3, 0);  // +1
            SendMessageW(g_app.sldShot, TBM_SETPOS, TRUE, 90);
            SendMessageW(g_app.sldPass, TBM_SETPOS, TRUE, 82);
          } else if (modIdx == 2) {  // Simülasyon Pro
            SendMessageW(g_app.cbGameSpeed, CB_SETCURSEL, 2, 0);  // 0
            SendMessageW(g_app.sldShot, TBM_SETPOS, TRUE, 62);
            SendMessageW(g_app.sldPass, TBM_SETPOS, TRUE, 55);
          } else if (modIdx == 3) {  // Turnuva
            SendMessageW(g_app.cbGameSpeed, CB_SETCURSEL, 3, 0);  // +1
            SendMessageW(g_app.sldShot, TBM_SETPOS, TRUE, 80);
            SendMessageW(g_app.sldPass, TBM_SETPOS, TRUE, 70);
          } else {  // PES 2013 Klasik
            SendMessageW(g_app.cbGameSpeed, CB_SETCURSEL, 2, 0);  // 0
            SendMessageW(g_app.sldShot, TBM_SETPOS, TRUE, 85);
            SendMessageW(g_app.sldPass, TBM_SETPOS, TRUE, 75);
          }
          SetWindowTextW(g_app.lblStatus, L"Se\u00e7ilen Mod Profili uyguland\u0131.");
        } break;

        case IDC_BTN_OK:
          if (SaveAllToConfig()) {
            DestroyWindow(hwnd);
          }
          break;

        case IDC_BTN_LAUNCH:
          if (SaveAllToConfig()) {
            fs::path exePath = g_app.gameDir / "gameplayfootball.exe";
            if (fs::exists(exePath)) {
              ShellExecuteW(hwnd, L"open", exePath.c_str(), nullptr, g_app.gameDir.c_str(),
                            SW_SHOWNORMAL);
              DestroyWindow(hwnd);
            } else {
              MessageBoxW(hwnd, L"gameplayfootball.exe bulunamad\u0131!", L"Hata",
                          MB_ICONERROR | MB_OK);
            }
          }
          break;

        case IDC_BTN_CANCEL:
          DestroyWindow(hwnd);
          break;
      }
      return 0;
    }

    case WM_DESTROY:
      KillTimer(hwnd, kPollTimerId);
      CloseOpenedJoysticks();
      if (g_sdlReady) {
        SDL_Quit();
        g_sdlReady = false;
      }
      for (HBITMAP b : g_app.loadedBmps) DeleteObject(b);
      if (g_app.uiFont) DeleteObject(g_app.uiFont);
      if (g_app.boldFont) DeleteObject(g_app.boldFont);
      PostQuitMessage(0);
      return 0;
  }
  return DefWindowProcW(hwnd, msg, wParam, lParam);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR lpCmdLine, int nShow) {
  g_app.gameDir = ResolveGameDir();
  g_app.configPath = ResolveConfigPath(g_app.gameDir);
  g_app.uiArtDir = ResolveUiArtDir(g_app.gameDir);
  if (fs::exists(g_app.configPath))
    g_app.cfg.LoadFile(g_app.configPath.string());

  const bool sdlOk = InitSdlStatic();

  if (lpCmdLine && wcsstr(lpCmdLine, L"--check")) {
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    if (hOut == nullptr || hOut == INVALID_HANDLE_VALUE || GetFileType(hOut) == FILE_TYPE_UNKNOWN) {
      if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        FILE* f = nullptr;
        freopen_s(&f, "CONOUT$", "w", stdout);
      }
    }
    EnumerateJoysticks();
    printf("[config-check] gameDir=%s uiArt=%d sdlLoaded=%d joysticks=%zu\n",
           g_app.gameDir.string().c_str(), g_app.uiArtDir.empty() ? 0 : 1, sdlOk ? 1 : 0,
           g_app.joysticks.size());
    fflush(stdout);
    CloseOpenedJoysticks();
    if (g_sdlReady) {
      SDL_Quit();
      g_sdlReady = false;
    }
    return sdlOk ? 0 : 2;
  }

  SetProcessDPIAware();
  INITCOMMONCONTROLSEX icex = {sizeof(icex),
                               ICC_TAB_CLASSES | ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES};
  InitCommonControlsEx(&icex);

  WNDCLASSW pwc = {};
  pwc.lpfnWndProc = PadCanvasProc;
  pwc.hInstance = hInst;
  pwc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  pwc.hbrBackground = reinterpret_cast<HBRUSH>(GetStockObject(WHITE_BRUSH));
  pwc.lpszClassName = L"LeagueSoccerPadCanvas";
  RegisterClassW(&pwc);

  WNDCLASSW wc = {};
  wc.lpfnWndProc = WndProc;
  wc.hInstance = hInst;
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
  wc.lpszClassName = L"LeagueSoccerConfigWnd";
  RegisterClassW(&wc);

  RECT rc = {0, 0, 560, 546};
  const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
  AdjustWindowRect(&rc, style, FALSE);

  HWND hwnd = CreateWindowExW(
      0, wc.lpszClassName, L"Ayarlar - Pro Evolution Soccer 2013 / League-Soccer", style,
      CW_USEDEFAULT, CW_USEDEFAULT, rc.right - rc.left, rc.bottom - rc.top, nullptr, nullptr,
      hInst, nullptr);
  ShowWindow(hwnd, nShow);
  UpdateWindow(hwnd);

  MSG msg;
  while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
    if (!IsDialogMessageW(hwnd, &msg) || g_app.listeningKey) {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
  }
  return static_cast<int>(msg.wParam);
}
