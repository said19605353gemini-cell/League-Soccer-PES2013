#ifndef _HPP_MENU_PES13_UI
#define _HPP_MENU_PES13_UI

#include <SDL3/SDL.h>
#include "base/stb_ttf.hpp"

#include <functional>
#include <string>
#include <vector>

#include "../data/playerdata.hpp"
#include "../gamedefines.hpp"
#include "../online/online_types.hpp"
#include "utils/gui2/widgets/image.hpp"
#include "utils/gui2/windowmanager.hpp"

namespace blunted {
namespace pes13 {

struct MouseState {
  float x = -1.0f;  // 0..100 virtual GUI2 width%
  float y = -1.0f;  // 0..100 virtual GUI2 height%
  bool inBounds = false;
  bool leftDown = false;
  bool clicked = false;
};

struct PlayerStats4 {
  int ovr = 72;
  int tek = 72;
  int hiz = 72;
  int fiz = 72;
  int day = 72;
};

// Polls SDL mouse and translates to 0..100 virtual GUI2 coordinates.
MouseState PollMouse(Gui2WindowManager* wm, bool& prevLeftDown);

inline bool HitRect(const MouseState& m, float x, float y, float w, float h) {
  return m.inBounds && m.x >= x && m.x <= (x + w) && m.y >= y && m.y <= (y + h);
}

struct ButtonMouseState {
  bool prevLeftDown = true;
  float prevX = -9999.0f;
  float prevY = -9999.0f;
};

// Polls mouse hover & clicks for Gui2Button widgets inside `root`.
// Returns true if a button was clicked (caller should return immediately in case the page navigated).
bool PollGui2Buttons(Gui2View* root, Gui2WindowManager* wm, ButtonMouseState& state);

// Formats a single toggle button caption displaying both modes clearly.
std::string FormatDisplayModeCaption(bool fullscreen);

// Applies display resolution, fullscreen/windowed mode, and VSync live across all platforms.
void ApplyLiveDisplaySettings(int width, int height, bool fullscreen, bool vsync);

// Applies persisted OnlineRoom teams, kits, stadium, difficulty, duration & controller assignment.
void ApplyOnlineRoomMatchSettings(const online::OnlineRoom& room, bool applyControllers);

// Resolves database image paths cleanly (active save first, then databases/default).
std::string ResolveDbImage(const std::string& relativePath);

// Caches loaded RGBA images (with 48 MB LRU bound) converted to match target surface pixel format.
SDL_Surface* LoadCachedSurface(const std::string& path, SDL_PixelFormat targetFmt);

// Frees cached UI surfaces and rendered text glyphs (called before entering 3D matches).
void ClearSurfaceCache();

// Canvas locking helper: locks image's internal surface, draws, unlocks, calls OnChange().
void DrawOnImage(Gui2Image* image, const std::function<void(SDL_Surface* dst)>& drawFn);

// Surface drawing primitives (all coordinates in pixels of `dst`).
void ClearSurface(SDL_Surface* dst, Uint8 r, Uint8 g, Uint8 b, Uint8 a);
void FillRectAlpha(SDL_Surface* dst, SDL_Rect r, Uint8 cr, Uint8 cg, Uint8 cb, Uint8 a);
void DrawRectBorder(SDL_Surface* dst, SDL_Rect r, int thickness, Uint8 cr, Uint8 cg, Uint8 cb,
                    Uint8 a);
void DrawGradientV(SDL_Surface* dst, SDL_Rect r, SDL_Color top, SDL_Color bottom);
void DrawGradientH(SDL_Surface* dst, SDL_Rect r, SDL_Color left, SDL_Color right);
void DrawBevelPill(SDL_Surface* dst, SDL_Rect r, SDL_Color top, SDL_Color bottom, SDL_Color border,
                   int borderW = 1);
void DrawDotPattern(SDL_Surface* dst, SDL_Rect r, int spacing, int radius, Uint8 cr, Uint8 cg,
                    Uint8 cb, Uint8 a);
void BlitImage(SDL_Surface* dst, const std::string& path, SDL_Rect dstRect,
               bool preserveAspect = true, Uint8 alphaMod = 255);
void BlitSubImage(SDL_Surface* dst, const std::string& path, SDL_Rect srcRect, SDL_Rect dstRect,
                  bool flipX = false, Uint8 alphaMod = 255);
void DrawTextUTF8(SDL_Surface* dst, TTF_Font* font, const std::string& text, int x, int y,
                  int targetHeightPx, SDL_Color col, int maxWidthPx = 0, bool centerX = false,
                  bool shadow = true);
void DrawCircleFilled(SDL_Surface* dst, int cx, int cy, int radius, SDL_Color col);

// PES 2013 Turkish roles, ratings, and UI widgets.
std::string TurkishRoleTag(e_PlayerRole role);
SDL_Color RoleBadgeColor(e_PlayerRole role);
PlayerStats4 ComputePlayerStats(PlayerData* player);
const char* StatLetterGrade(int val);
SDL_Color StatGradeColor(int val);
const char* ConditionTextLabel(e_PlayerCondition cond);
SDL_Color ConditionBadgeColor(e_PlayerCondition cond);
std::string GetPlayerFacePortraitPath(PlayerData* player);

// Top-left dark metallic music player pill (matches Screenshots 1, 2, 4).
void DrawTopLeftMusicPill(SDL_Surface* dst, TTF_Font* font, const std::string& trackTitle,
                          unsigned long now_ms, bool hovered, SDL_Rect& outHitRectPx);

// Samples an average accent/base color from a club's kit texture region and draws a PES 2013
// square rounded kit swatch button (used in the Match Options bottom dock).
SDL_Color SampleKitPrimaryColor(const std::string& kitPngPath);
void DrawKitSwatchIcon(SDL_Surface* dst, SDL_Rect rect, const std::string& kitPngPath,
                       SDL_Color fallbackColor);

// Renders a full-body footballer preview wearing the club's real _kit_0X.png texture.
void DrawFullBodyKitPlayer(SDL_Surface* dst, SDL_Rect rect, const std::string& kitPngPath,
                           int skinColor, bool mirror);

struct SettingsRowItem {
  std::string label;
  std::string valueText;
  std::string tooltip;
  int segmentedTotal = 0;   // > 0 draws a 12-tick PES 2013 level bar instead of text value
  int segmentedLevel = 0;   // 0..segmentedTotal
  bool hasChevrons = false; // true draws <  value  > chevrons when active
  bool enabled = true;
};

struct SettingsHitBox {
  float x, y, w, h;
  int index = -1;
};

// Renders a full-screen PES 2013 HD glassmorphism settings screen matching the classic
// Sistem Ayarlari / Ses Ayarlari / Oyun Hizi / Mac Ekrani layout with dotted glow bar
// and yellow tooltip badge.
void DrawSettingsScreen(SDL_Surface* dst, TTF_Font* font, const std::string& headerTitle,
                        const std::vector<SettingsRowItem>& rows, int selectedRow, int hoveredRow,
                        const std::string& trackTitle, unsigned long now_ms, bool hoveredMusicPill,
                        SDL_Rect& outMusicPillHitPx, std::vector<SettingsHitBox>& outRowHits,
                        const std::string& footerConfirm = "Onayla",
                        const std::string& footerBack = "Geri");

}  // namespace pes13
}  // namespace blunted

#endif
