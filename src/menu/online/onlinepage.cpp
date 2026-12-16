#include "onlinepage.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

#include "../../main.hpp"
#include "../../online/online_session.hpp"
#include "../menuscene.hpp"
#include "../pagefactory.hpp"
#include "../pes13_ui.hpp"
#include "managers/usereventmanager.hpp"
#include "utils/database.hpp"
#include "utils/localization.hpp"

using namespace blunted;

namespace {

SDL_Rect PctToPx(SDL_Surface* dst, float xPct, float yPct, float wPct, float hPct) {
  return {static_cast<int>(dst->w * xPct / 100.0f), static_cast<int>(dst->h * yPct / 100.0f),
          std::max(2, static_cast<int>(dst->w * wPct / 100.0f)),
          std::max(2, static_cast<int>(dst->h * hPct / 100.0f))};
}

char TranslateKeyToAscii(SDL_Keycode key, bool shift, bool caps) {
  if (key >= SDLK_A && key <= SDLK_Z) {
    char base = static_cast<char>('a' + (key - SDLK_A));
    return (shift != caps) ? static_cast<char>(base - 'a' + 'A') : base;
  }
  if (key >= SDLK_0 && key <= SDLK_9) {
    if (!shift) {
      return static_cast<char>('0' + (key - SDLK_0));
    }
    static constexpr const char kShiftDigits[] = ")!@#$%^&*(";
    return kShiftDigits[key - SDLK_0];
  }
  if (key >= SDLK_KP_0 && key <= SDLK_KP_9) {
    return static_cast<char>('0' + (key - SDLK_KP_0));
  }
  switch (key) {
    case SDLK_SPACE: return ' ';
    case SDLK_MINUS:
    case SDLK_KP_MINUS: return shift ? '_' : '-';
    case SDLK_EQUALS: return shift ? '+' : '=';
    case SDLK_KP_PLUS: return '+';
    case SDLK_KP_MULTIPLY: return '*';
    case SDLK_PERIOD:
    case SDLK_KP_PERIOD: return '.';
    case SDLK_COMMA: return ',';
    case SDLK_SLASH:
    case SDLK_KP_DIVIDE: return shift ? '?' : '/';
    case SDLK_SEMICOLON: return shift ? ':' : ';';
    case SDLK_UNDERSCORE: return '_';
    case SDLK_AT: return '@';
    case SDLK_EXCLAIM: return '!';
    case SDLK_HASH: return '#';
    case SDLK_DOLLAR: return '$';
    case SDLK_ASTERISK: return '*';
    case SDLK_PLUS: return '+';
    case SDLK_COLON: return ':';
    case SDLK_QUESTION: return '?';
    // Turkish layout Unicode keycodes transliterated safely to ASCII for room/auth fields
    case 0x0131: return (shift != caps) ? 'I' : 'i';  // ı -> i/I
    case 0x0130: return (shift != caps) ? 'i' : 'I';  // İ -> I/i
    case 0x015F: return (shift != caps) ? 'S' : 's';  // ş -> s/S
    case 0x015E: return (shift != caps) ? 's' : 'S';  // Ş -> S/s
    case 0x011F: return (shift != caps) ? 'G' : 'g';  // ğ -> g/G
    case 0x011E: return (shift != caps) ? 'g' : 'G';  // Ğ -> G/g
    case 0x00FC: return (shift != caps) ? 'U' : 'u';  // ü -> u/U
    case 0x00DC: return (shift != caps) ? 'u' : 'U';  // Ü -> U/u
    case 0x00F6: return (shift != caps) ? 'O' : 'o';  // ö -> o/O
    case 0x00D6: return (shift != caps) ? 'o' : 'O';  // Ö -> O/o
    case 0x00E7: return (shift != caps) ? 'C' : 'c';  // ç -> c/C
    case 0x00C7: return (shift != caps) ? 'c' : 'C';  // Ç -> C/c
    default: return 0;
  }
}

}  // namespace

OnlinePage::OnlinePage(Gui2WindowManager* windowManager, const Gui2PageData& pageData)
    : Gui2Page(windowManager, pageData) {
  isSelectable = true;
  online::OnlineSession::GetInstance().EnsureInitialized();
  online::OnlineSession::GetInstance().ClearMessages();

  LoadTeamOptions();
  createRoomName = "Super Lig Arena";
  const std::string savedRoomKey = GetConfiguration()->Get("online_last_room_key", "");
  if (!savedRoomKey.empty()) {
    joinKeyInput = savedRoomKey;
  }

  canvas = new Gui2Image(windowManager, "image_pes13_online", 0, 0, 100, 100);
  this->AddView(canvas);
  canvas->Show();

  this->SetFocus();
  this->Show();
  RenderCanvas();
}

OnlinePage::~OnlinePage() {
  UserEventManager::GetInstance().RequestTextInput(false);
}

void OnlinePage::Exit() {
  UserEventManager::GetInstance().RequestTextInput(false);
  Gui2Page::Exit();
}

void OnlinePage::OnLoseFocus() {
  UserEventManager::GetInstance().RequestTextInput(false);
  Gui2Page::OnLoseFocus();
}

void OnlinePage::SyncTextInput(bool show) {
  if (!show || focusedField < 0 || focusedField > kFieldPromptPass) {
    UserEventManager::GetInstance().RequestTextInput(false);
    return;
  }
  const RectPct& r = fieldRects[focusedField];
  SDL_Rect area{0, 0, 0, 0};
  if (windowManager && r.w > 0.0f && r.h > 0.0f) {
    int x0 = 0, y0 = 0, w0 = 1, h0 = 1;
    windowManager->GetCoordinates(0.0f, 0.0f, 100.0f, 100.0f, x0, y0, w0, h0);
    int fx = 0, fy = 0, fw = 0, fh = 0;
    windowManager->GetCoordinates(r.x, r.y + 2.8f, r.w, r.h, fx, fy, fw, fh);
    const int logicalW = std::max(1, 2 * x0 + w0);
    const int logicalH = std::max(1, 2 * y0 + h0);
    SDL_Window* win = SDL_GetKeyboardFocus();
    if (!win) {
      int n = 0;
      if (SDL_Window** wins = SDL_GetWindows(&n)) {
        if (n > 0)
          win = wins[0];
        SDL_free(wins);
      }
    }
    int winW = logicalW, winH = logicalH;
    if (win) {
      SDL_GetWindowSize(win, &winW, &winH);
    }
    area.x = static_cast<int>(fx * static_cast<float>(winW) / static_cast<float>(logicalW));
    area.y = static_cast<int>(fy * static_cast<float>(winH) / static_cast<float>(logicalH));
    area.w = std::max(10, static_cast<int>(fw * static_cast<float>(winW) / static_cast<float>(logicalW)));
    area.h = std::max(10, static_cast<int>(fh * static_cast<float>(winH) / static_cast<float>(logicalH)));
  }
  UserEventManager::GetInstance().RequestTextInput(true, (area.w > 0) ? &area : nullptr);
}

void OnlinePage::LoadTeamOptions() {
  teamOptions.clear();
  auto res = GetDB()->Query("SELECT id, name, logo_url FROM teams ORDER BY id");
  for (unsigned int r = 0; r < res->data.size(); ++r) {
    TeamOption opt;
    opt.id = std::atoi(res->data[r][0].c_str());
    opt.name = res->data[r][1];
    opt.logoPath = pes13::ResolveDbImage(res->data[r][2]);
    teamOptions.push_back(std::move(opt));
  }
  if (teamOptions.empty()) {
    teamOptions.push_back({1, "League FC", "media/menu/league.png"});
  }
  selectedCreateTeamIdx = 0;
  for (int i = 0; i < static_cast<int>(teamOptions.size()); ++i) {
    if (teamOptions[i].name.find("Fenerb") != std::string::npos) {
      selectedCreateTeamIdx = i;
      break;
    }
  }
}

std::string OnlinePage::FindTeamName(int teamId) const {
  for (const auto& t : teamOptions) {
    if (t.id == teamId)
      return t.name;
  }
  return teamOptions.empty() ? "Takim" : teamOptions[0].name;
}

std::string OnlinePage::FindTeamLogo(int teamId) const {
  for (const auto& t : teamOptions) {
    if (t.id == teamId)
      return t.logoPath;
  }
  return "media/menu/league.png";
}

int OnlinePage::FindTeamIndex(int teamId) const {
  for (int i = 0; i < static_cast<int>(teamOptions.size()); ++i) {
    if (teamOptions[i].id == teamId)
      return i;
  }
  return 0;
}

std::string* OnlinePage::ActiveBuffer(FocusField f) {
  switch (f) {
    case kFieldAuthUser: return &authUsername;
    case kFieldAuthPass: return &authPassword;
    case kFieldGuestName: return &guestNickname;
    case kFieldCreateName: return &createRoomName;
    case kFieldCreatePass: return &createRoomPass;
    case kFieldJoinKey: return &joinKeyInput;
    case kFieldJoinPass: return &joinPassInput;
    case kFieldPromptPass: return &promptPasswordInput;
    default: return nullptr;
  }
}

size_t OnlinePage::MaxLenForField(FocusField f) const {
  switch (f) {
    case kFieldAuthUser: return 24;
    case kFieldAuthPass: return 32;
    case kFieldGuestName: return 24;
    case kFieldCreateName: return 36;
    case kFieldCreatePass: return 24;
    case kFieldJoinKey: return 12;
    case kFieldJoinPass: return 24;
    case kFieldPromptPass: return 24;
    default: return 24;
  }
}

void OnlinePage::AppendCharToFocused(char ch) {
  if (ch == 0)
    return;
  if (focusedField == kFieldNone) {
    auto& sess = online::OnlineSession::GetInstance();
    if (!sess.IsSignedIn()) {
      focusedField = (authTab == 2) ? kFieldGuestName : kFieldAuthUser;
    } else if (!sess.IsInRoom()) {
      focusedField = showPasswordPrompt ? kFieldPromptPass : kFieldCreateName;
    }
  }
  std::string* buf = ActiveBuffer(focusedField);
  if (!buf || buf->size() >= MaxLenForField(focusedField))
    return;
  if (focusedField == kFieldJoinKey) {
    ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
  }
  buf->push_back(ch);
  needsRedraw = true;
}

void OnlinePage::AppendUtf8ToFocused(const std::string& utf8) {
  const auto* p = reinterpret_cast<const unsigned char*>(utf8.data());
  const size_t n = utf8.size();
  size_t i = 0;
  while (i < n) {
    uint32_t cp = 0;
    const unsigned char b0 = p[i];
    if (b0 < 0x80) {
      cp = b0;
      ++i;
    } else if ((b0 & 0xE0) == 0xC0 && i + 1 < n) {
      cp = ((b0 & 0x1Fu) << 6) | (p[i + 1] & 0x3Fu);
      i += 2;
    } else if ((b0 & 0xF0) == 0xE0 && i + 2 < n) {
      cp = ((b0 & 0x0Fu) << 12) | ((p[i + 1] & 0x3Fu) << 6) | (p[i + 2] & 0x3Fu);
      i += 3;
    } else if ((b0 & 0xF8) == 0xF0 && i + 3 < n) {
      cp = ((b0 & 0x07u) << 18) | ((p[i + 1] & 0x3Fu) << 12) | ((p[i + 2] & 0x3Fu) << 6) |
           (p[i + 3] & 0x3Fu);
      i += 4;
    } else {
      ++i;
      continue;
    }

    if (cp >= 0x20 && cp < 0x7F) {
      AppendCharToFocused(static_cast<char>(cp));
    } else {
      switch (cp) {
        case 0x0131: AppendCharToFocused('i'); break;  // ı
        case 0x0130: AppendCharToFocused('I'); break;  // İ
        case 0x015F: AppendCharToFocused('s'); break;  // ş
        case 0x015E: AppendCharToFocused('S'); break;  // Ş
        case 0x011F: AppendCharToFocused('g'); break;  // ğ
        case 0x011E: AppendCharToFocused('G'); break;  // Ğ
        case 0x00FC: AppendCharToFocused('u'); break;  // ü
        case 0x00DC: AppendCharToFocused('U'); break;  // Ü
        case 0x00F6: AppendCharToFocused('o'); break;  // ö
        case 0x00D6: AppendCharToFocused('O'); break;  // Ö
        case 0x00E7: AppendCharToFocused('c'); break;  // ç
        case 0x00C7: AppendCharToFocused('C'); break;  // Ç
        default: break;
      }
    }
  }
}

void OnlinePage::BackspaceFocused() {
  std::string* buf = ActiveBuffer(focusedField);
  if (buf && !buf->empty()) {
    buf->pop_back();
    needsRedraw = true;
  }
}

void OnlinePage::ClearFocused() {
  std::string* buf = ActiveBuffer(focusedField);
  if (buf && !buf->empty()) {
    buf->clear();
    needsRedraw = true;
  }
}

void OnlinePage::CycleFocus() {
  auto& sess = online::OnlineSession::GetInstance();
  if (!sess.IsSignedIn()) {
    if (authTab == 2) {
      focusedField = kFieldGuestName;
    } else {
      focusedField = (focusedField == kFieldAuthUser) ? kFieldAuthPass : kFieldAuthUser;
    }
  } else if (!sess.IsInRoom()) {
    if (showPasswordPrompt) {
      focusedField = kFieldPromptPass;
    } else {
      static constexpr FocusField kLobbyFields[] = {kFieldCreateName, kFieldCreatePass,
                                                    kFieldJoinKey, kFieldJoinPass};
      int cur = 0;
      for (int i = 0; i < 4; ++i) {
        if (kLobbyFields[i] == focusedField) {
          cur = (i + 1) % 4;
          break;
        }
      }
      focusedField = kLobbyFields[cur];
    }
  }
  needsRedraw = true;
}

void OnlinePage::SubmitFocused() {
  auto& sess = online::OnlineSession::GetInstance();
  if (!sess.IsSignedIn()) {
    if (authTab == 0)
      HandleAction("auth_login", 0);
    else if (authTab == 1)
      HandleAction("auth_register", 0);
    else
      HandleAction("auth_guest", 0);
  } else if (!sess.IsInRoom()) {
    if (showPasswordPrompt) {
      HandleAction("prompt_confirm", 0);
    } else if (focusedField == kFieldJoinKey || focusedField == kFieldJoinPass) {
      HandleAction("join_by_key", 0);
    } else {
      HandleAction("create_room", 0);
    }
  }
}

void OnlinePage::DrawInputBox(SDL_Surface* dst, TTF_Font* font, const RectPct& r,
                              const std::string& label, const std::string& value, bool password,
                              FocusField fieldId, const std::string& placeholder) {
  const int H = dst->h;
  const int idx = static_cast<int>(clickTargets.size());
  const bool hovered = (idx == hoveredTargetIdx);
  const bool highlighted = (idx == selectedTargetIdx);

  const SDL_Rect lblPx = PctToPx(dst, r.x, r.y, r.w, 3.0f);
  pes13::DrawTextUTF8(dst, font, label, lblPx.x + 2, lblPx.y,
                      std::max(11, static_cast<int>(H * 0.022f)), {175, 212, 245, 240},
                      lblPx.w, false, true);

  const SDL_Rect boxPx = PctToPx(dst, r.x, r.y + 2.8f, r.w, r.h);
  const bool active = (focusedField == fieldId);
  const bool bright = active || highlighted || hovered;
  pes13::DrawBevelPill(
      dst, boxPx, bright ? SDL_Color{18, 46, 86, 242} : SDL_Color{10, 22, 42, 232},
      bright ? SDL_Color{8, 28, 56, 245} : SDL_Color{6, 14, 28, 240},
      bright ? SDL_Color{255, 212, 52, 255} : SDL_Color{62, 130, 198, 210}, bright ? 2 : 1);

  const unsigned long now_ms = EnvironmentManager::GetInstance().GetTime_ms();
  const bool caretVisible = active && ((now_ms / 500) % 2 == 0);
  const int fSz = std::max(12, static_cast<int>(H * 0.026f));
  const int textY = boxPx.y + std::max(2, (boxPx.h - static_cast<int>(H * 0.028f)) / 2);

  if (value.empty()) {
    // Draw persistent placeholder without blinking disappearance; overlay caret cleanly at left.
    pes13::DrawTextUTF8(dst, font, placeholder, boxPx.x + 16, textY, fSz, {140, 168, 200, 210},
                        boxPx.w - 24, false, true);
    if (caretVisible) {
      pes13::FillRectAlpha(dst, {boxPx.x + 10, boxPx.y + 6, 2, std::max(8, boxPx.h - 12)}, 255,
                           224, 96, 255);
    }
  } else {
    std::string display = password ? std::string(value.size(), '*') : value;
    if (caretVisible) {
      display.push_back('|');
    }
    pes13::DrawTextUTF8(dst, font, display, boxPx.x + 10, textY, fSz, {245, 252, 255, 255},
                        boxPx.w - 18, false, true);
  }

  if (fieldId >= 0 && fieldId <= kFieldPromptPass) {
    fieldRects[fieldId] = r;
  }
  clickTargets.push_back({{r.x, r.y, r.w, r.h + 2.8f}, "focus", static_cast<int>(fieldId)});
}

void OnlinePage::DrawActionButton(SDL_Surface* dst, TTF_Font* font, const RectPct& r,
                                  const std::string& text, const std::string& action, int param,
                                  SDL_Color topCol, SDL_Color botCol, SDL_Color borderCol,
                                  SDL_Color textCol, int fontSizePx) {
  const int idx = static_cast<int>(clickTargets.size());
  const bool hovered = (idx == hoveredTargetIdx);
  const bool selected = (idx == selectedTargetIdx);
  const SDL_Rect px = PctToPx(dst, r.x, r.y, r.w, r.h);

  SDL_Color t = topCol;
  SDL_Color b = botCol;
  SDL_Color br = borderCol;
  if (hovered || selected) {
    t.r = static_cast<Uint8>(std::min(255, t.r + 24));
    t.g = static_cast<Uint8>(std::min(255, t.g + 24));
    t.b = static_cast<Uint8>(std::min(255, t.b + 24));
    br = {255, 218, 72, 255};
  }
  pes13::DrawBevelPill(dst, px, t, b, br, (hovered || selected) ? 2 : 1);
  const int fSz = fontSizePx > 0 ? fontSizePx : std::max(12, static_cast<int>(px.h * 0.48f));
  pes13::DrawTextUTF8(dst, font, text, px.x + px.w / 2,
                      px.y + std::max(2, (px.h - fSz) / 2), fSz, textCol, px.w - 12, true, true);
  clickTargets.push_back({r, action, param});
}

void OnlinePage::RenderAuthView(SDL_Surface* dst, TTF_Font* font, int W, int H) {
  auto& sess = online::OnlineSession::GetInstance();
  const bool touchBar = UserEventManager::GetInstance().IsTouchMenuBarActive();
  const SDL_Rect panel = PctToPx(dst, 24.0f, 16.5f, 52.0f, touchBar ? 66.0f : 70.0f);
  pes13::DrawBevelPill(dst, panel, {14, 34, 68, 232}, {8, 18, 38, 240}, {0, 198, 255, 225}, 2);
  pes13::DrawDotPattern(dst, {panel.x + 4, panel.y + 4, panel.w - 8, panel.h - 8}, 16, 1, 20, 75,
                        145, 48);

  pes13::DrawTextUTF8(dst, font, TR("online_auth_heading"), W / 2, panel.y + 14,
                      std::max(18, static_cast<int>(H * 0.036f)), {255, 226, 110, 255},
                      panel.w - 30, true, true);

  // Tabs: Login / Register / Guest
  const std::string tabLabels[3] = {TR("online_tab_login"), TR("online_tab_register"),
                                    TR("online_tab_guest")};
  for (int i = 0; i < 3; ++i) {
    const bool active = (authTab == i);
    DrawActionButton(dst, font, {26.5f + i * 16.0f, 24.5f, 15.0f, 5.2f}, tabLabels[i], "auth_tab",
                     i, active ? SDL_Color{24, 126, 222, 242} : SDL_Color{18, 42, 78, 220},
                     active ? SDL_Color{10, 62, 134, 245} : SDL_Color{10, 22, 46, 228},
                     active ? SDL_Color{255, 212, 52, 255} : SDL_Color{60, 135, 205, 190},
                     active ? SDL_Color{255, 245, 190, 255} : SDL_Color{215, 232, 250, 230});
  }

  if (authTab == 0 || authTab == 1) {
    DrawInputBox(dst, font, {29.0f, 33.5f, 42.0f, 5.4f}, TR("online_username"), authUsername, false,
                 kFieldAuthUser, "oyuncu_adi");
    DrawInputBox(dst, font, {29.0f, 45.0f, 42.0f, 5.4f}, TR("online_password"), authPassword, true,
                 kFieldAuthPass, "******");

    const std::string btnText =
        (authTab == 0) ? TR("online_btn_login") : TR("online_btn_register");
    const std::string action = (authTab == 0) ? "auth_login" : "auth_register";
    DrawActionButton(dst, font, {32.0f, 57.5f, 36.0f, 6.4f}, btnText, action, 0,
                     {235, 182, 42, 250}, {165, 112, 16, 252}, {255, 235, 140, 255},
                     {20, 16, 8, 255});

    pes13::DrawTextUTF8(dst, font, TR("online_firebase_member_hint"), W / 2,
                        static_cast<int>(H * 0.675f), std::max(11, static_cast<int>(H * 0.022f)),
                        {180, 212, 245, 225}, panel.w - 40, true, true);
  } else {
    DrawInputBox(dst, font, {29.0f, 36.5f, 42.0f, 5.4f}, TR("online_guest_nick"), guestNickname,
                 false, kFieldGuestName, "Misafir oyuncu adi (opsiyonel)");
    DrawActionButton(dst, font, {32.0f, 50.5f, 36.0f, 6.6f}, TR("online_btn_guest"), "auth_guest",
                     0, {26, 134, 228, 245}, {12, 68, 146, 248}, {120, 228, 255, 255},
                     {255, 255, 255, 255});
    pes13::DrawTextUTF8(dst, font, TR("online_guest_hint"), W / 2,
                        static_cast<int>(H * 0.625f), std::max(11, static_cast<int>(H * 0.022f)),
                        {180, 218, 248, 225}, panel.w - 40, true, true);
  }

  // Connection & Version footer inside card
  const std::string cfgInfo = std::string("Firebase: ") +
                              (sess.GetConfig().HasFirebaseConfig()
                                   ? sess.GetConfig().firebaseProjectId
                                   : std::string("Yapilandirilmadi")) +
                              "  |  " + sess.GetEosStatusText();
  pes13::DrawTextUTF8(dst, font, cfgInfo, W / 2, panel.y + panel.h - 32,
                      std::max(11, static_cast<int>(H * 0.020f)), {135, 215, 255, 230},
                      panel.w - 30, true, true);
}

void OnlinePage::RenderLobbyView(SDL_Surface* dst, TTF_Font* font, int W, int H) {
  auto& sess = online::OnlineSession::GetInstance();
  const auto user = sess.GetUser();
  const auto rooms = sess.GetRooms();

  // Top User & Controls strip
  const SDL_Rect bar = PctToPx(dst, 3.5f, 12.0f, 93.0f, 6.0f);
  pes13::DrawBevelPill(dst, bar, {14, 34, 68, 228}, {8, 18, 38, 236}, {0, 198, 255, 215}, 1);
  const std::string typeTag =
      (user.accountType == "guest") ? TR("online_badge_guest") : TR("online_badge_member");
  const std::string userStr =
      user.username + "  [" + typeTag + "]   |   " + sess.GetEosStatusText();
  pes13::DrawTextUTF8(dst, font, userStr, bar.x + 14, bar.y + 10,
                      std::max(12, static_cast<int>(H * 0.024f)), {245, 230, 145, 255},
                      static_cast<int>(W * 0.56f), false, true);

  DrawActionButton(dst, font, {67.5f, 12.7f, 13.0f, 4.6f}, TR("online_btn_refresh"), "refresh_rooms",
                   0, {22, 98, 178, 238}, {10, 52, 108, 242}, {0, 210, 255, 235},
                   {255, 255, 255, 255});
  DrawActionButton(dst, font, {81.5f, 12.7f, 13.5f, 4.6f}, TR("online_btn_logout"), "sign_out", 0,
                   {125, 36, 46, 235}, {78, 18, 26, 242}, {255, 110, 110, 225},
                   {255, 230, 230, 255});

  // Left Panel: Public Room List
  const bool touchBar = UserEventManager::GetInstance().IsTouchMenuBarActive();
  const SDL_Rect leftPanel = PctToPx(dst, 3.5f, 19.5f, 54.0f, touchBar ? 63.5f : 70.5f);
  pes13::DrawBevelPill(dst, leftPanel, {12, 28, 56, 228}, {7, 15, 32, 238}, {0, 198, 255, 220}, 2);
  pes13::DrawTextUTF8(dst, font,
                      TR("online_room_list_title") + " (" + std::to_string(rooms.size()) + ")",
                      leftPanel.x + 14, leftPanel.y + 10,
                      std::max(15, static_cast<int>(H * 0.028f)), {255, 224, 105, 255},
                      leftPanel.w - 140, false, true);

  constexpr int kRowsPerPage = 6;
  const int maxScroll = std::max(0, static_cast<int>(rooms.size()) - kRowsPerPage);
  roomScroll = std::clamp(roomScroll, 0, maxScroll);
  if (rooms.size() > kRowsPerPage) {
    DrawActionButton(dst, font, {48.5f, 20.5f, 4.0f, 3.6f}, "^", "scroll_rooms", -1,
                     {26, 76, 145, 230}, {12, 38, 82, 235}, {0, 200, 255, 220}, {255, 255, 255, 255});
    DrawActionButton(dst, font, {52.8f, 20.5f, 4.0f, 3.6f}, "v", "scroll_rooms", 1,
                     {26, 76, 145, 230}, {12, 38, 82, 235}, {0, 200, 255, 220}, {255, 255, 255, 255});
  }

  if (rooms.empty()) {
    pes13::DrawTextUTF8(dst, font, TR("online_no_rooms"), leftPanel.x + leftPanel.w / 2,
                        leftPanel.y + leftPanel.h / 2 - 14,
                        std::max(13, static_cast<int>(H * 0.025f)), {185, 210, 238, 215},
                        leftPanel.w - 40, true, true);
  } else {
    for (int i = 0; i < kRowsPerPage && (roomScroll + i) < static_cast<int>(rooms.size()); ++i) {
      const int idx = roomScroll + i;
      const auto& rm = rooms[idx];
      const float rowY = (touchBar ? 25.0f : 25.5f) + i * (touchBar ? 7.8f : 8.6f);
      const float rowH = touchBar ? 6.9f : 7.6f;
      const SDL_Rect rowPx = PctToPx(dst, 4.6f, rowY, 51.8f, rowH);
      const bool verOk = online::IsVersionCompatible(rm.version);

      pes13::DrawBevelPill(dst, rowPx, {18, 44, 84, 225}, {10, 24, 50, 234},
                           verOk ? SDL_Color{55, 155, 225, 200} : SDL_Color{225, 72, 72, 220}, 1);

      // Room Name & Host
      pes13::DrawTextUTF8(dst, font, rm.roomName, rowPx.x + 10, rowPx.y + 4,
                          std::max(13, static_cast<int>(H * 0.025f)), {245, 252, 255, 255},
                          static_cast<int>(rowPx.w * 0.42f), false, true);
      const std::string sub =
          (rm.status == "in_match")
              ? (rm.hostName + "  |  " + std::to_string(rm.savedScoreHome) + "-" +
                 std::to_string(rm.savedScoreAway) + " (" +
                 std::to_string(static_cast<int>(rm.savedMatchTimeMs / 60000)) + "')  |  Key: " +
                 rm.roomKey)
              : (rm.hostName + "  |  Key: " + rm.roomKey);
      pes13::DrawTextUTF8(dst, font, sub, rowPx.x + 10, rowPx.y + rowPx.h / 2 + 2,
                          std::max(10, static_cast<int>(H * 0.019f)), {145, 218, 255, 235},
                          static_cast<int>(rowPx.w * 0.48f), false, true);

      // Version + Lock + Players badges
      const std::string verTag = "v" + rm.version;
      pes13::DrawTextUTF8(dst, font, verTag, rowPx.x + static_cast<int>(rowPx.w * 0.52f),
                          rowPx.y + 6, std::max(11, static_cast<int>(H * 0.021f)),
                          verOk ? SDL_Color{105, 245, 145, 255} : SDL_Color{255, 105, 105, 255},
                          85, false, true);

      const std::string lockStr =
          rm.hasPassword ? TR("online_locked") : TR("online_open");
      pes13::DrawTextUTF8(dst, font, lockStr, rowPx.x + static_cast<int>(rowPx.w * 0.52f),
                          rowPx.y + rowPx.h / 2 + 2, std::max(10, static_cast<int>(H * 0.019f)),
                          rm.hasPassword ? SDL_Color{255, 205, 75, 255} : SDL_Color{135, 235, 185, 240},
                          95, false, true);

      const std::string countStr = std::to_string(rm.PlayerCount()) + "/2";
      pes13::DrawTextUTF8(dst, font, countStr, rowPx.x + static_cast<int>(rowPx.w * 0.72f),
                          rowPx.y + rowPx.h / 3, std::max(13, static_cast<int>(H * 0.024f)),
                          {255, 235, 160, 255}, 50, false, true);

      const bool isLiveMatch = (rm.status == "in_match");
      const bool canJoin = verOk && ((rm.status == "waiting" && rm.guestUid.empty()) || isLiveMatch);
      const std::string btnText = isLiveMatch ? "KATIL (MAC)" : TR("online_btn_join");
      DrawActionButton(dst, font, {45.6f, rowY + (touchBar ? 0.9f : 1.2f), 9.8f, touchBar ? 4.9f : 5.2f},
                       btnText, "join_list_room", idx,
                       canJoin ? (isLiveMatch ? SDL_Color{208, 138, 22, 244} : SDL_Color{28, 138, 224, 242})
                               : SDL_Color{48, 56, 70, 210},
                       canJoin ? (isLiveMatch ? SDL_Color{132, 74, 10, 248} : SDL_Color{12, 72, 142, 245})
                               : SDL_Color{32, 36, 46, 210},
                       canJoin ? SDL_Color{120, 228, 255, 245} : SDL_Color{95, 105, 120, 180},
                       {255, 255, 255, 255});
    }
  }

  // Inline password modal at bottom of left panel if joining a locked room
  if (showPasswordPrompt) {
    const float modalY = touchBar ? 71.0f : 76.2f;
    const float modalH = touchBar ? 11.2f : 12.5f;
    const SDL_Rect modal = PctToPx(dst, 4.6f, modalY, 51.8f, modalH);
    pes13::DrawBevelPill(dst, modal, {20, 48, 92, 246}, {10, 24, 52, 250},
                         {255, 210, 52, 255}, 2);
    DrawInputBox(dst, font, {6.0f, modalY + 1.0f, 26.0f, 5.2f},
                 TR("online_enter_room_pass") + ": " + pendingPromptRoom.roomName,
                 promptPasswordInput, true, kFieldPromptPass, "Sifre");
    DrawActionButton(dst, font, {33.5f, modalY + 4.0f, 10.5f, 5.2f}, TR("online_btn_join"),
                     "prompt_confirm", 0, {235, 182, 42, 250}, {165, 112, 16, 252},
                     {255, 235, 140, 255}, {20, 16, 8, 255});
    DrawActionButton(dst, font, {44.8f, modalY + 4.0f, 10.2f, 5.2f}, TR("action_cancel"), "prompt_cancel",
                     0, {118, 36, 44, 235}, {76, 18, 24, 242}, {255, 120, 120, 225},
                     {255, 235, 235, 255});
  }

  // Right Top Panel: Create Room
  const SDL_Rect createPanel = PctToPx(dst, 59.0f, 19.5f, 37.5f, touchBar ? 39.5f : 43.0f);
  pes13::DrawBevelPill(dst, createPanel, {12, 32, 64, 230}, {7, 16, 36, 238}, {0, 198, 255, 220}, 2);
  pes13::DrawTextUTF8(dst, font, TR("online_create_room_title"), createPanel.x + 14,
                      createPanel.y + 8, std::max(15, static_cast<int>(H * 0.028f)),
                      {255, 224, 105, 255}, createPanel.w - 28, false, true);

  DrawInputBox(dst, font, {60.8f, 24.5f, 33.8f, 4.8f}, TR("online_room_name"), createRoomName,
               false, kFieldCreateName, "Oda adi");
  DrawInputBox(dst, font, {60.8f, touchBar ? 33.8f : 34.5f, 33.8f, 4.8f}, TR("online_room_pass_opt"), createRoomPass,
               true, kFieldCreatePass, "Bos birak = sifresiz");

  DrawActionButton(dst, font, {60.8f, touchBar ? 43.8f : 45.5f, 33.8f, touchBar ? 5.8f : 6.4f},
                   TR("online_btn_create_room") + "  (v" + std::string(online::kOnlineGameVersion) +
                       ")",
                   "create_room", 0, {235, 182, 42, 250}, {165, 112, 16, 252},
                   {255, 235, 140, 255}, {20, 16, 8, 255});

  pes13::DrawTextUTF8(dst, font, "Takim, forma ve mac ayarlari sonraki mac menusunde secilir.",
                      createPanel.x + createPanel.w / 2,
                      createPanel.y + createPanel.h - (touchBar ? 26 : 34),
                      std::max(10, static_cast<int>(H * 0.019f)), {165, 212, 245, 225},
                      createPanel.w - 24, true, true);

  // Right Bottom Panel: Join by Key
  const SDL_Rect keyPanel = PctToPx(dst, 59.0f, touchBar ? 60.0f : 64.0f, 37.5f, touchBar ? 23.0f : 26.0f);
  pes13::DrawBevelPill(dst, keyPanel, {12, 32, 64, 230}, {7, 16, 36, 238}, {0, 198, 255, 220}, 2);
  pes13::DrawTextUTF8(dst, font, TR("online_join_by_key_title"), keyPanel.x + 14, keyPanel.y + 7,
                      std::max(14, static_cast<int>(H * 0.025f)), {125, 228, 255, 255},
                      keyPanel.w - 28, false, true);

  DrawInputBox(dst, font, {60.8f, touchBar ? 64.5f : 68.5f, 16.5f, 4.6f}, TR("online_room_key"), joinKeyInput, false,
               kFieldJoinKey, "LS-XXXXXX");
  DrawInputBox(dst, font, {78.1f, touchBar ? 64.5f : 68.5f, 16.5f, 4.6f}, TR("online_password"), joinPassInput, true,
               kFieldJoinPass, "Varsa sifre");
  DrawActionButton(dst, font, {60.8f, touchBar ? 75.5f : 79.0f, 33.8f, 5.6f}, TR("online_btn_join_key"),
                   "join_by_key", 0, {26, 134, 228, 245}, {12, 68, 146, 248},
                   {120, 228, 255, 255}, {255, 255, 255, 255});
}

void OnlinePage::RenderLoungeView(SDL_Surface* dst, TTF_Font* font, int W, int H) {
  auto& sess = online::OnlineSession::GetInstance();
  const auto room = sess.GetCurrentRoom();
  const bool isHost = sess.IsHost();

  // Prominent Room Header Banner with Shareable Key & Version
  const SDL_Rect banner = PctToPx(dst, 8.0f, 12.5f, 84.0f, 13.5f);
  pes13::DrawBevelPill(dst, banner, {14, 38, 76, 235}, {8, 18, 40, 242}, {0, 198, 255, 230}, 2);

  pes13::DrawTextUTF8(dst, font, room.roomName, banner.x + 18, banner.y + 10,
                      std::max(18, static_cast<int>(H * 0.036f)), {255, 255, 255, 255},
                      static_cast<int>(banner.w * 0.45f), false, true);

  const std::string meta =
      TR("online_version_label") + ": v" + room.version + "   |   " +
      (room.hasPassword ? TR("online_locked") : TR("online_open")) + "   |   " +
      (sess.IsPeerConnected() ? TR("online_p2p_connected") : sess.GetEosStatusText());
  pes13::DrawTextUTF8(dst, font, meta, banner.x + 18, banner.y + banner.h - 32,
                      std::max(11, static_cast<int>(H * 0.022f)), {145, 228, 255, 240},
                      static_cast<int>(banner.w * 0.56f), false, true);

  // Shareable Key Pill + Copy Button
  const SDL_Rect keyBox = PctToPx(dst, 57.5f, 14.5f, 20.5f, 9.2f);
  pes13::DrawBevelPill(dst, keyBox, {26, 76, 142, 238}, {12, 38, 82, 244}, {255, 212, 52, 255}, 2);
  pes13::DrawTextUTF8(dst, font, TR("online_share_key_label"), keyBox.x + keyBox.w / 2,
                      keyBox.y + 6, std::max(10, static_cast<int>(H * 0.019f)),
                      {185, 225, 255, 235}, keyBox.w - 10, true, true);
  pes13::DrawTextUTF8(dst, font, room.roomKey, keyBox.x + keyBox.w / 2, keyBox.y + 24,
                      std::max(18, static_cast<int>(H * 0.036f)), {255, 226, 95, 255},
                      keyBox.w - 10, true, true);

  DrawActionButton(dst, font, {79.0f, 15.8f, 11.2f, 6.6f}, TR("online_btn_copy_key"), "copy_key",
                   0, {26, 126, 212, 242}, {12, 62, 132, 245}, {120, 228, 255, 255},
                   {255, 255, 255, 255});

  // Home (Host) vs Away (Guest) Player Cards (both must confirm before side & team select)
  const bool hasGuest = !room.guestUid.empty();
  for (int side = 0; side < 2; ++side) {
    const float cx = (side == 0) ? 8.0f : 52.0f;
    const SDL_Rect card = PctToPx(dst, cx, 29.0f, 40.0f, 44.0f);
    const bool occupied = (side == 0) ? !room.hostUid.empty() : hasGuest;
    const bool slotReady =
        occupied && ((side == 0) ? room.hostLoungeReady : room.guestLoungeReady);
    const SDL_Color borderCol =
        slotReady ? SDL_Color{85, 240, 145, 250}
                  : (side == 0 ? SDL_Color{255, 204, 42, 240} : SDL_Color{0, 198, 255, 235});
    pes13::DrawBevelPill(dst, card, {14, 30, 58, 230}, {8, 16, 34, 240}, borderCol, 2);

    const std::string sideHeader =
        (side == 0) ? TR("online_host_slot") : TR("online_guest_slot");
    pes13::DrawTextUTF8(dst, font, sideHeader, card.x + card.w / 2, card.y + 18,
                        std::max(14, static_cast<int>(H * 0.026f)),
                        side == 0 ? SDL_Color{255, 218, 86, 255} : SDL_Color{120, 228, 255, 255},
                        card.w - 20, true, true);

    const std::string playerName =
        (side == 0) ? room.hostName
                    : (occupied ? room.guestName : TR("online_waiting_opponent"));
    pes13::DrawTextUTF8(dst, font, playerName, card.x + card.w / 2, card.y + card.h / 2 - 26,
                        std::max(19, static_cast<int>(H * 0.036f)),
                        occupied ? SDL_Color{255, 255, 255, 255} : SDL_Color{165, 185, 210, 210},
                        card.w - 24, true, true);

    const SDL_Rect badgeR{card.x + card.w / 5, card.y + card.h - 62, (card.w * 3) / 5, 34};
    if (!occupied) {
      pes13::DrawBevelPill(dst, badgeR, {24, 34, 52, 210}, {14, 20, 32, 220},
                           {90, 115, 150, 180}, 1);
      pes13::DrawTextUTF8(dst, font, "Katilim bekleniyor...", card.x + card.w / 2, badgeR.y + 7,
                          std::max(11, static_cast<int>(H * 0.021f)), {165, 185, 210, 210},
                          badgeR.w - 14, true, true);
    } else if (slotReady) {
      pes13::DrawBevelPill(dst, badgeR, {22, 118, 66, 240}, {12, 68, 38, 245},
                           {95, 245, 155, 255}, 1);
      pes13::DrawTextUTF8(dst, font, "ONAYLANDI - HAZIR", card.x + card.w / 2, badgeR.y + 7,
                          std::max(11, static_cast<int>(H * 0.021f)), {220, 255, 232, 255},
                          badgeR.w - 14, true, true);
    } else {
      pes13::DrawBevelPill(dst, badgeR, {26, 62, 112, 230}, {14, 34, 66, 240},
                           {0, 198, 255, 225}, 1);
      pes13::DrawTextUTF8(dst, font, "ONAY BEKLENIYOR...", card.x + card.w / 2, badgeR.y + 7,
                          std::max(11, static_cast<int>(H * 0.021f)), {175, 228, 255, 245},
                          badgeR.w - 14, true, true);
    }
  }

  // Both Host and Guest have the Ready / Start Match confirmation button
  const bool myReady = isHost ? room.hostLoungeReady : room.guestLoungeReady;
  const bool oppReady = isHost ? room.guestLoungeReady : room.hostLoungeReady;
  const std::string readyBtnText =
      !hasGuest ? "RAKIP BEKLENIYOR..."
                : (myReady ? "ONAYLANDI (IPTAL)" : "MACA BASLA / ONAYLA");
  DrawActionButton(dst, font, {22.0f, 77.0f, 34.0f, 7.2f}, readyBtnText, "toggle_lounge_ready", 0,
                   !hasGuest ? SDL_Color{56, 62, 76, 220}
                             : (myReady ? SDL_Color{24, 138, 78, 248}
                                        : SDL_Color{235, 182, 42, 252}),
                   !hasGuest ? SDL_Color{34, 38, 48, 225}
                             : (myReady ? SDL_Color{12, 78, 42, 252}
                                        : SDL_Color{165, 112, 16, 255}),
                   !hasGuest ? SDL_Color{105, 115, 135, 200}
                             : (myReady ? SDL_Color{115, 248, 168, 255}
                                        : SDL_Color{255, 238, 145, 255}),
                   !hasGuest ? SDL_Color{185, 195, 210, 220}
                             : (myReady ? SDL_Color{235, 255, 242, 255}
                                        : SDL_Color{18, 14, 8, 255}));

  DrawActionButton(dst, font, {58.0f, 77.0f, 20.0f, 7.2f}, TR("online_btn_leave_room"),
                   "leave_room", 0, {132, 36, 46, 238}, {80, 18, 26, 244},
                   {255, 115, 115, 235}, {255, 238, 238, 255});

  const std::string loungeHint =
      !hasGuest
          ? "Oda Key'i paylasin; iki taraf da onaylayinca kol & takim secimi acilir."
          : ((myReady && !oppReady)
                 ? "Onayiniz alindi! Rakibin MACA BASLA onayini vermesi bekleniyor..."
                 : "Iki oyuncu da MACA BASLA'ya basinca ortak taraf ve takim secimi baslar.");
  pes13::DrawTextUTF8(dst, font, loungeHint, W / 2, static_cast<int>(H * 0.858f),
                      std::max(11, static_cast<int>(H * 0.021f)), {175, 225, 255, 240},
                      static_cast<int>(W * 0.84f), true, true);
}

void OnlinePage::RenderCanvas() {
  const unsigned long now_ms = EnvironmentManager::GetInstance().GetTime_ms();
  lastCaretBlink_ms = now_ms;
  needsRedraw = false;
  clickTargets.clear();

  TTF_Font* font = windowManager->GetStyle()->GetFont(e_TextType_Default);
  std::string trackTitle = "Rio Stadium Groove";
  if (GetGameTask() && GetGameTask()->GetMenuScene()) {
    trackTitle = GetGameTask()->GetMenuScene()->GetCurrentTrackTitle();
  }

  auto& sess = online::OnlineSession::GetInstance();
  lastSeenStateVersion = sess.GetStateVersion();

  std::string viewKey = "lounge";
  if (!sess.IsSignedIn()) {
    viewKey = "auth_" + std::to_string(authTab);
  } else if (!sess.IsInRoom()) {
    viewKey = showPasswordPrompt ? "lobby_prompt" : "lobby";
  }
  if (viewKey != lastViewKey) {
    lastViewKey = viewKey;
    hoveredTargetIdx = -1;
    if (!sess.IsSignedIn()) {
      selectedTargetIdx = std::clamp(authTab, 0, 2);
      focusedField = (authTab == 2) ? kFieldGuestName : kFieldAuthUser;
    } else if (!sess.IsInRoom()) {
      selectedTargetIdx = 0;
      focusedField = showPasswordPrompt ? kFieldPromptPass : kFieldCreateName;
    } else {
      selectedTargetIdx = 0;
      focusedField = kFieldNone;
    }
  }

  pes13::DrawOnImage(canvas, [&](SDL_Surface* dst) {
    const int W = dst->w;
    const int H = dst->h;
    pes13::ClearSurface(dst, 6, 12, 24, 255);
    pes13::BlitImage(dst, "media/menu/backgrounds/stadium01.png", {0, 0, W, H}, false, 255);
    pes13::FillRectAlpha(dst, {0, 0, W, H}, 4, 12, 28, 125);

    pes13::DrawTopLeftMusicPill(dst, font, trackTitle, now_ms, hoveredMusicPill, musicPillHitPx);

    const bool showImeToggle = !sess.IsInRoom();
    if (showImeToggle) {
      pes13::DrawBevelPill(dst, PctToPx(dst, 29.6f, 3.0f, 23.4f, 5.4f), {18, 62, 124, 230},
                           {10, 28, 62, 238}, {0, 198, 255, 230}, 1);
      pes13::DrawTextUTF8(dst, font, TR("pes13_title_online"), static_cast<int>(W * 0.413f),
                          static_cast<int>(H * 0.036f), std::max(15, static_cast<int>(H * 0.030f)),
                          {255, 236, 150, 255}, static_cast<int>(W * 0.21f), true, true);

      const bool imeOpen = UserEventManager::GetInstance().IsTextInputRequested();
      DrawActionButton(
          dst, font, {53.8f, 3.0f, 13.8f, 5.4f},
          imeOpen ? TR("online_ime_close") : TR("online_ime_open"), "toggle_ime", 0,
          imeOpen ? SDL_Color{178, 52, 46, 244} : SDL_Color{22, 92, 168, 240},
          imeOpen ? SDL_Color{115, 24, 24, 248} : SDL_Color{12, 46, 98, 245},
          imeOpen ? SDL_Color{255, 195, 110, 255} : SDL_Color{110, 224, 255, 255},
          {255, 255, 255, 255});

      pes13::DrawBevelPill(dst, PctToPx(dst, 68.4f, 3.0f, 9.4f, 5.4f), {16, 78, 56, 228},
                           {10, 44, 34, 236}, {95, 235, 165, 230}, 1);
      pes13::DrawTextUTF8(dst, font, std::string("v") + online::kOnlineGameVersion,
                          static_cast<int>(W * 0.731f), static_cast<int>(H * 0.038f),
                          std::max(12, static_cast<int>(H * 0.024f)), {175, 255, 205, 255},
                          static_cast<int>(W * 0.085f), true, true);
    } else {
      pes13::DrawBevelPill(dst, PctToPx(dst, 31.0f, 3.0f, 32.0f, 5.4f), {18, 62, 124, 230},
                           {10, 28, 62, 238}, {0, 198, 255, 230}, 1);
      pes13::DrawTextUTF8(dst, font, TR("pes13_title_online"), static_cast<int>(W * 0.47f),
                          static_cast<int>(H * 0.036f), std::max(16, static_cast<int>(H * 0.032f)),
                          {255, 236, 150, 255}, static_cast<int>(W * 0.28f), true, true);

      pes13::DrawBevelPill(dst, PctToPx(dst, 64.5f, 3.0f, 12.5f, 5.4f), {16, 78, 56, 228},
                           {10, 44, 34, 236}, {95, 235, 165, 230}, 1);
      pes13::DrawTextUTF8(dst, font, std::string("v") + online::kOnlineGameVersion,
                          static_cast<int>(W * 0.707f), static_cast<int>(H * 0.038f),
                          std::max(13, static_cast<int>(H * 0.026f)), {175, 255, 205, 255},
                          static_cast<int>(W * 0.11f), true, true);
    }

    if (!sess.IsSignedIn()) {
      RenderAuthView(dst, font, W, H);
    } else if (!sess.IsInRoom()) {
      RenderLobbyView(dst, font, W, H);
    } else {
      RenderLoungeView(dst, font, W, H);
    }

    DrawActionButton(dst, font, {78.5f, 3.0f, 18.0f, 5.4f}, TR("pes13_back_short"), "back", 0,
                     {34, 52, 82, 232}, {16, 24, 42, 238}, {0, 198, 255, 225},
                     {235, 245, 255, 255});

    // Bottom status / error banner
    const std::string err = sess.GetErrorMessage();
    const std::string status = sess.GetStatusMessage();
    const bool touchBar = UserEventManager::GetInstance().IsTouchMenuBarActive();
    const SDL_Rect footer = PctToPx(dst, 3.5f, touchBar ? 83.8f : 91.5f, 93.0f, touchBar ? 4.6f : 5.2f);
    pes13::DrawBevelPill(dst, footer,
                         err.empty() ? SDL_Color{10, 26, 52, 228} : SDL_Color{88, 22, 28, 238},
                         err.empty() ? SDL_Color{6, 14, 30, 236} : SDL_Color{52, 12, 16, 244},
                         err.empty() ? SDL_Color{0, 185, 240, 205} : SDL_Color{255, 95, 95, 240},
                         1);
    const std::string msg = !err.empty() ? err : (!status.empty() ? status : TR("online_hint_footer"));
    pes13::DrawTextUTF8(dst, font, msg, footer.x + 14, footer.y + 8,
                        std::max(12, static_cast<int>(H * 0.023f)),
                        err.empty() ? SDL_Color{215, 238, 255, 245} : SDL_Color{255, 200, 200, 255},
                        footer.w - 28, false, true);
  });

  if (!clickTargets.empty()) {
    selectedTargetIdx = std::clamp(selectedTargetIdx, 0, static_cast<int>(clickTargets.size()) - 1);
  } else {
    selectedTargetIdx = -1;
  }
}

void OnlinePage::HandleAction(const std::string& action, int param) {
  auto& sess = online::OnlineSession::GetInstance();
  windowManager->PlayClickSound();

  if (action == "back") {
    SyncTextInput(false);
    GoBackToMainMenu();
    return;
  }
  if (action == "toggle_ime") {
    const bool imeOpen = UserEventManager::GetInstance().IsTextInputRequested();
    if (imeOpen) {
      SyncTextInput(false);
    } else {
      if (focusedField == kFieldNone) {
        if (!sess.IsSignedIn()) {
          focusedField = (authTab == 2) ? kFieldGuestName : kFieldAuthUser;
        } else {
          focusedField = showPasswordPrompt ? kFieldPromptPass : kFieldCreateName;
        }
      }
      SyncTextInput(true);
    }
    lastTextInputActive = UserEventManager::GetInstance().IsTextInputRequested();
    needsRedraw = true;
    return;
  }
  if (action == "focus") {
    focusedField = static_cast<FocusField>(param);
    SyncTextInput(true);
    lastTextInputActive = UserEventManager::GetInstance().IsTextInputRequested();
    needsRedraw = true;
    return;
  }
  if (action == "auth_tab") {
    authTab = std::clamp(param, 0, 2);
    focusedField = (authTab == 2) ? kFieldGuestName : kFieldAuthUser;
    SyncTextInput(false);
    sess.ClearMessages();
    needsRedraw = true;
    return;
  }
  if (action == "auth_login") {
    SyncTextInput(false);
    sess.LoginMemberAsync(authUsername, authPassword);
    needsRedraw = true;
    return;
  }
  if (action == "auth_register") {
    SyncTextInput(false);
    sess.RegisterMemberAsync(authUsername, authPassword);
    needsRedraw = true;
    return;
  }
  if (action == "auth_guest") {
    SyncTextInput(false);
    sess.SignInGuestAsync(guestNickname);
    needsRedraw = true;
    return;
  }
  if (action == "sign_out") {
    SyncTextInput(false);
    sess.SignOut();
    focusedField = kFieldAuthUser;
    needsRedraw = true;
    return;
  }
  if (action == "refresh_rooms") {
    SyncTextInput(false);
    sess.RefreshRoomsAsync();
    needsRedraw = true;
    return;
  }
  if (action == "scroll_rooms") {
    roomScroll = std::max(0, roomScroll + param);
    needsRedraw = true;
    return;
  }
  if (action == "create_team_prev" && !teamOptions.empty()) {
    const int n = static_cast<int>(teamOptions.size());
    selectedCreateTeamIdx = ((selectedCreateTeamIdx - 1) % n + n) % n;
    needsRedraw = true;
    return;
  }
  if (action == "create_team_next" && !teamOptions.empty()) {
    const int n = static_cast<int>(teamOptions.size());
    selectedCreateTeamIdx = (selectedCreateTeamIdx + 1) % n;
    needsRedraw = true;
    return;
  }
  if (action == "create_room") {
    SyncTextInput(false);
    const int teamId =
        teamOptions.empty() ? 1 : teamOptions[selectedCreateTeamIdx].id;
    sess.CreateRoomAsync(createRoomName, createRoomPass, teamId);
    needsRedraw = true;
    return;
  }
  if (action == "join_by_key") {
    SyncTextInput(false);
    const int teamId =
        teamOptions.empty() ? 1 : teamOptions[selectedCreateTeamIdx].id;
    sess.JoinRoomByKeyAsync(joinKeyInput, joinPassInput, teamId);
    needsRedraw = true;
    return;
  }
  if (action == "join_list_room") {
    const auto rooms = sess.GetRooms();
    if (param < 0 || param >= static_cast<int>(rooms.size()))
      return;
    const auto& rm = rooms[param];
    const bool isLiveMatch = (rm.status == "in_match");
    if (!online::IsVersionCompatible(rm.version) ||
        (!isLiveMatch && (rm.status != "waiting" || !rm.guestUid.empty()))) {
      return;
    }
    if (rm.hasPassword) {
      pendingPromptRoom = rm;
      promptPasswordInput.clear();
      showPasswordPrompt = true;
      focusedField = kFieldPromptPass;
      SyncTextInput(true);
      needsRedraw = true;
    } else {
      SyncTextInput(false);
      const int teamId =
          teamOptions.empty() ? 1 : teamOptions[selectedCreateTeamIdx].id;
      sess.JoinRoomAsync(rm, "", teamId);
      needsRedraw = true;
    }
    return;
  }
  if (action == "prompt_confirm") {
    SyncTextInput(false);
    showPasswordPrompt = false;
    const int teamId =
        teamOptions.empty() ? 1 : teamOptions[selectedCreateTeamIdx].id;
    sess.JoinRoomAsync(pendingPromptRoom, promptPasswordInput, teamId);
    needsRedraw = true;
    return;
  }
  if (action == "prompt_cancel") {
    SyncTextInput(false);
    showPasswordPrompt = false;
    focusedField = kFieldJoinKey;
    needsRedraw = true;
    return;
  }
  if (action == "copy_key") {
    const std::string key = sess.GetCurrentRoom().roomKey;
    if (!key.empty()) {
      SDL_SetClipboardText(key.c_str());
    }
    needsRedraw = true;
    return;
  }
  if (action == "lounge_team_prev" || action == "lounge_team_next") {
    if (teamOptions.empty())
      return;
    const auto rm = sess.GetCurrentRoom();
    const int curTeamId = (param == 0) ? rm.hostTeamId : rm.guestTeamId;
    const int n = static_cast<int>(teamOptions.size());
    const int curIdx = FindTeamIndex(curTeamId);
    const int delta = (action == "lounge_team_next") ? 1 : -1;
    const int nextIdx = ((curIdx + delta) % n + n) % n;
    sess.UpdateMyTeamAsync(teamOptions[nextIdx].id);
    needsRedraw = true;
    return;
  }
  if (action == "toggle_lounge_ready" || action == "start_match") {
    const auto rm = sess.GetCurrentRoom();
    if (!rm.guestUid.empty()) {
      const bool myReady = sess.IsHost() ? rm.hostLoungeReady : rm.guestLoungeReady;
      sess.SetLoungeReadyAsync(!myReady);
      needsRedraw = true;
    }
    return;
  }
  if (action == "leave_room") {
    GetConfiguration()->Set("online_last_room_key", "");
    GetConfiguration()->SaveFile(GetConfigFilename());
    sess.LeaveRoomAsync();
    needsRedraw = true;
    return;
  }
}

void OnlinePage::LaunchOnlineMatch(int team1Id, int team2Id, bool isHost) {
  SyncTextInput(false);
  auto& sess = online::OnlineSession::GetInstance();
  const auto rm = sess.GetCurrentRoom();
  auto menuTask = GetMenuTask();
  if (rm.status == "in_match") {
    pes13::ApplyOnlineRoomMatchSettings(rm, true);
    sess.MarkInOnlineMatch();
    this->Exit();
    Properties properties;
    windowManager->GetPageFactory()->CreatePage((int)e_PageID_LoadingMatch, properties, 0);
    delete this;
    return;
  }

  menuTask->SetTeamIDs(std::to_string(team1Id), std::to_string(team2Id));
  menuTask->SetTeamKitNum(0, 1);
  menuTask->SetTeamKitNum(1, 0);
  (void)isHost;

  this->Exit();
  Properties properties;
  properties.SetBool("isInGame", false);
  properties.SetBool("isOnline", true);
  windowManager->GetPageFactory()->CreatePage((int)e_PageID_ControllerSelect, properties, 0);
  delete this;
}

void OnlinePage::GoBackToMainMenu() {
  auto& sess = online::OnlineSession::GetInstance();
  if (sess.IsInRoom()) {
    SyncTextInput(false);
    sess.LeaveRoomAsync();
    return;
  }
  SyncTextInput(false);
  windowManager->PlayClickSound();
  this->Exit();
  Properties properties;
  properties.SetInt("selectedButtonID", 1);
  windowManager->GetPageFactory()->CreatePage((int)e_PageID_MainMenu, properties, 0);
  delete this;
}

void OnlinePage::Process() {
  Gui2Page::Process();

  auto& sess = online::OnlineSession::GetInstance();
  int team1 = 0;
  int team2 = 0;
  bool isHost = true;
  if (sess.ConsumePendingMatchLaunch(team1, team2, isHost)) {
    LaunchOnlineMatch(team1, team2, isHost);
    return;
  }
  if (sess.IsInRoom()) {
    const auto rm = sess.GetCurrentRoom();
    if (rm.status == "side_select" || rm.status == "team_select" ||
        rm.status == "match_options") {
      LaunchOnlineMatch(rm.hostTeamId, rm.guestTeamId, sess.IsHost());
      return;
    }
  }

  const pes13::MouseState mouse = pes13::PollMouse(windowManager, prevMouseDown);
  const bool mouseMoved =
      (prevMouseX >= 0.0f) &&
      (std::fabs(mouse.x - prevMouseX) > 0.15f || std::fabs(mouse.y - prevMouseY) > 0.15f);
  if (mouse.inBounds) {
    prevMouseX = mouse.x;
    prevMouseY = mouse.y;
  }
  const bool nowHoverMusic = pes13::HitRect(mouse, 3.2f, 3.2f, 25.5f, 5.0f);
  if ((mouseMoved || mouse.clicked) && nowHoverMusic != hoveredMusicPill) {
    hoveredMusicPill = nowHoverMusic;
    needsRedraw = true;
    if (nowHoverMusic)
      windowManager->PlayHoverSound();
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
    for (int i = static_cast<int>(clickTargets.size()) - 1; i >= 0; --i) {
      const auto& r = clickTargets[i].rect;
      if (pes13::HitRect(mouse, r.x, r.y, r.w, r.h)) {
        nowHover = i;
        break;
      }
    }
  }
  if ((mouseMoved || mouse.clicked) && nowHover != hoveredTargetIdx) {
    hoveredTargetIdx = nowHover;
    if (nowHover >= 0) {
      selectedTargetIdx = nowHover;
      windowManager->PlayHoverSound();
    }
    needsRedraw = true;
  }
  if (mouse.clicked) {
    if (nowHover < 0 && mouse.inBounds) {
      float bestDistSq = 1e9f;
      for (int i = static_cast<int>(clickTargets.size()) - 1; i >= 0; --i) {
        const auto& r = clickTargets[i].rect;
        if (pes13::HitRect(mouse, r.x - 0.8f, r.y - 0.8f, r.w + 1.6f, r.h + 1.6f)) {
          const float cx = r.x + r.w * 0.5f;
          const float cy = r.y + r.h * 0.5f;
          const float distSq = (mouse.x - cx) * (mouse.x - cx) + (mouse.y - cy) * (mouse.y - cy);
          if (distSq < bestDistSq) {
            bestDistSq = distSq;
            nowHover = i;
          }
        }
      }
    }
    if (nowHover >= 0 && nowHover < static_cast<int>(clickTargets.size())) {
      selectedTargetIdx = nowHover;
      const auto target = clickTargets[nowHover];
      HandleAction(target.action, target.param);
      return;
    }
    SyncTextInput(false);
  }

  const unsigned long now_ms = EnvironmentManager::GetInstance().GetTime_ms();
  const bool nowIme = UserEventManager::GetInstance().IsTextInputRequested();
  if (nowIme != lastTextInputActive) {
    lastTextInputActive = nowIme;
    needsRedraw = true;
  }
  if (sess.GetStateVersion() != lastSeenStateVersion || (now_ms - lastCaretBlink_ms) >= 450) {
    needsRedraw = true;
  }
  if (needsRedraw) {
    RenderCanvas();
  }
}

void OnlinePage::MoveSelection(int dx, int dy) {
  const int n = static_cast<int>(clickTargets.size());
  if (n <= 0)
    return;
  if (selectedTargetIdx < 0 || selectedTargetIdx >= n) {
    selectedTargetIdx = 0;
  }

  const auto& curRect = clickTargets[selectedTargetIdx].rect;
  const float cx = curRect.x + curRect.w * 0.5f;
  const float cy = curRect.y + curRect.h * 0.5f;

  int bestIdx = -1;
  float bestScore = 1e9f;
  for (int i = 0; i < n; ++i) {
    if (i == selectedTargetIdx)
      continue;
    const auto& r = clickTargets[i].rect;
    const float tx = r.x + r.w * 0.5f;
    const float ty = r.y + r.h * 0.5f;
    if (dx != 0) {
      const float stepX = (tx - cx) * static_cast<float>(dx);
      if (stepX > 0.5f) {
        const float score = stepX + 2.8f * std::fabs(ty - cy);
        if (score < bestScore) {
          bestScore = score;
          bestIdx = i;
        }
      }
    } else if (dy != 0) {
      const float stepY = (ty - cy) * static_cast<float>(dy);
      if (stepY > 0.5f) {
        const float score = stepY + 2.2f * std::fabs(tx - cx);
        if (score < bestScore) {
          bestScore = score;
          bestIdx = i;
        }
      }
    }
  }

  if (bestIdx < 0) {
    const int delta = (dx != 0) ? dx : dy;
    bestIdx = ((selectedTargetIdx + delta) % n + n) % n;
  }
  selectedTargetIdx = bestIdx;

  const auto& target = clickTargets[selectedTargetIdx];
  if (target.action == "focus") {
    focusedField = static_cast<FocusField>(target.param);
  } else if (dx != 0 && target.action == "auth_tab") {
    authTab = std::clamp(target.param, 0, 2);
    focusedField = (authTab == 2) ? kFieldGuestName : kFieldAuthUser;
    online::OnlineSession::GetInstance().ClearMessages();
  }
  windowManager->PlayHoverSound();
  needsRedraw = true;
}

void OnlinePage::ActivateSelectedTarget() {
  if (selectedTargetIdx >= 0 && selectedTargetIdx < static_cast<int>(clickTargets.size())) {
    const auto target = clickTargets[selectedTargetIdx];
    if (target.action == "focus") {
      const FocusField targetField = static_cast<FocusField>(target.param);
      if (focusedField == targetField) {
        SyncTextInput(true);
        if (!UserEventManager::GetInstance().HasSeenTouchInput()) {
          SubmitFocused();
        }
      } else {
        focusedField = targetField;
        SyncTextInput(true);
        needsRedraw = true;
      }
      return;
    }
    HandleAction(target.action, target.param);
    return;
  }
  SubmitFocused();
}

void OnlinePage::ProcessWindowingEvent(WindowingEvent* event) {
  if (event->IsTabNext() || event->IsTabPrev()) {
    const int n = static_cast<int>(clickTargets.size());
    if (n > 0) {
      const int delta = event->IsTabNext() ? 1 : -1;
      selectedTargetIdx = ((selectedTargetIdx + delta) % n + n) % n;
      if (clickTargets[selectedTargetIdx].action == "focus") {
        focusedField = static_cast<FocusField>(clickTargets[selectedTargetIdx].param);
      }
      needsRedraw = true;
    } else {
      CycleFocus();
    }
    windowManager->PlayHoverSound();
    event->Accept();
    return;
  }
  const Vector3 dir = event->GetDirection();
  if (std::fabs(dir.coords[0]) > 0.5f) {
    MoveSelection((dir.coords[0] > 0.5f) ? 1 : -1, 0);
    event->Accept();
    return;
  }
  if (std::fabs(dir.coords[1]) > 0.5f) {
    MoveSelection(0, (dir.coords[1] > 0.5f) ? 1 : -1);
    event->Accept();
    return;
  }
  if (event->IsActivate()) {
    ActivateSelectedTarget();
    event->Accept();
    return;
  }
  if (event->IsEscape()) {
    if (showPasswordPrompt) {
      showPasswordPrompt = false;
      needsRedraw = true;
    } else {
      GoBackToMainMenu();
    }
    event->Accept();
    return;
  }
  event->Ignore();
}

void OnlinePage::ProcessKeyboardEvent(KeyboardEvent* event) {
  const SDL_Keymod mod = SDL_GetModState();
  const bool shift = (mod & SDL_KMOD_SHIFT) != 0;
  const bool caps = (mod & SDL_KMOD_CAPS) != 0;
  const bool ctrl = (mod & SDL_KMOD_CTRL) != 0;
  const bool altGr = ((mod & SDL_KMOD_RALT) != 0) || ((mod & SDL_KMOD_ALT) && ctrl);

  bool handled = false;
  const std::string& textInput = event->GetTextInput();

  for (SDL_Keycode key : event->GetKeyRepeated()) {
    if (!event->GetKeyRepeated(key))
      continue;

    if (ctrl && !altGr && key == SDLK_V) {
      char* clip = SDL_GetClipboardText();
      if (clip) {
        AppendUtf8ToFocused(clip);
        SDL_free(clip);
      }
      handled = true;
      continue;
    }

    if (key == SDLK_DELETE || (ctrl && key == SDLK_BACKSPACE)) {
      ClearFocused();
      handled = true;
    } else if (key == SDLK_BACKSPACE) {
      BackspaceFocused();
      handled = true;
    } else if (key == SDLK_KP_ENTER) {
      ActivateSelectedTarget();
      handled = true;
    } else if (textInput.empty() && (!ctrl || altGr)) {
      const char ch = TranslateKeyToAscii(key, shift, caps);
      if (ch != 0) {
        AppendCharToFocused(ch);
        handled = true;
      }
    }
  }

  if (!textInput.empty() && (!ctrl || altGr)) {
    AppendUtf8ToFocused(textInput);
    handled = true;
  }

  if (handled) {
    event->Accept();
  } else {
    event->Ignore();
  }
}
