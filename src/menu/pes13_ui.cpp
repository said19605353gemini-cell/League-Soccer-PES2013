#include "pes13_ui.hpp"

#include "managers/usereventmanager.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <list>
#include <mutex>
#include <unordered_map>

#include "../loaders/ktx2loader.hpp"
#include "../main.hpp"
#include "../online/online_session.hpp"
#include "../systems/graphics/graphics_system.hpp"
#include "../systems/graphics/rendering/r3d_messages.hpp"
#include "base/sdl_surface.hpp"
#include "utils/gui2/widgets/button.hpp"
#include "utils/gui2/widgets/capturekey.hpp"
#include "utils/localization.hpp"
#include "utils/textrenderlock.hpp"

namespace blunted {
namespace pes13 {

namespace {

std::string ResolveAssetPath(const std::string& path) {
  if (path.empty())
    return {};
  const std::string ktxOrRaw = ResolveImagePathWithKtx2(path);
  if (!ktxOrRaw.empty())
    return ktxOrRaw;
  if (std::filesystem::exists(path))
    return path;
  const std::string inData = (std::filesystem::path("data") / path).generic_string();
  if (std::filesystem::exists(inData))
    return inData;
  return {};
}

constexpr size_t kMaxSurfaceCacheBytes = 48u * 1024u * 1024u;
constexpr size_t kMaxTextCacheEntries = 192u;

struct LruSurfaceItem {
  std::string key;
  SDL_Surface* surf = nullptr;
  SDL_PixelFormat fmt = SDL_PIXELFORMAT_UNKNOWN;
  size_t bytes = 0;
};

struct LruTextItem {
  std::string key;
  SDL_Surface* fg = nullptr;
  SDL_Surface* shadow = nullptr;
};

struct UiCacheState {
  std::mutex mtx;
  std::list<LruSurfaceItem> surfLru;
  std::unordered_map<std::string, std::list<LruSurfaceItem>::iterator> surfMap;
  size_t surfBytes = 0;

  std::list<LruTextItem> textLru;
  std::unordered_map<std::string, std::list<LruTextItem>::iterator> textMap;
};

UiCacheState& GetUiCache() {
  static UiCacheState state;
  return state;
}

SDL_Color SkinColorRGB(int skinColor) {
  switch (skinColor) {
    case 1:
      return {238, 194, 166, 255};
    case 2:
      return {212, 160, 124, 255};
    case 3:
      return {164, 112, 78, 255};
    case 4:
    default:
      return {104, 66, 44, 255};
  }
}

SDL_Surface* FlipSurfaceHorizontal(SDL_Surface* src) {
  if (!src)
    return nullptr;
  SDL_Surface* flipped = SDL_CreateSurface(src->w, src->h, src->format);
  if (!flipped)
    return nullptr;
  SDL_LockSurface(src);
  SDL_LockSurface(flipped);
  for (int y = 0; y < src->h; ++y) {
    const Uint32* srow =
        reinterpret_cast<const Uint32*>(static_cast<const Uint8*>(src->pixels) + y * src->pitch);
    Uint32* drow =
        reinterpret_cast<Uint32*>(static_cast<Uint8*>(flipped->pixels) + y * flipped->pitch);
    for (int x = 0; x < src->w; ++x) {
      drow[src->w - 1 - x] = srow[x];
    }
  }
  SDL_UnlockSurface(flipped);
  SDL_UnlockSurface(src);
  SDL_SetSurfaceBlendMode(flipped, SDL_BLENDMODE_BLEND);
  return flipped;
}

}  // namespace

MouseState PollMouse(Gui2WindowManager* wm, bool& prevLeftDown) {
  MouseState m;
  if (!wm)
    return m;
  int x0 = 0, y0 = 0, w0 = 1, h0 = 1;
  wm->GetCoordinates(0.0f, 0.0f, 100.0f, 100.0f, x0, y0, w0, h0);
  const int logicalW = 2 * x0 + w0;
  const int logicalH = 2 * y0 + h0;

  float tapNormX = 0.0f;
  float tapNormY = 0.0f;
  if (UserEventManager::GetInstance().ConsumeMenuTouchTap(tapNormX, tapNormY) && w0 > 0 && h0 > 0) {
    const float mxPx = tapNormX * static_cast<float>(logicalW);
    const float myPx = tapNormY * static_cast<float>(logicalH);
    m.x = (mxPx - static_cast<float>(x0)) * 100.0f / static_cast<float>(w0);
    m.y = (myPx - static_cast<float>(y0)) * 100.0f / static_cast<float>(h0);
    m.inBounds = (m.x >= 0.0f && m.x <= 100.0f && m.y >= 0.0f && m.y <= 100.0f);
    m.leftDown = true;
    m.clicked = m.inBounds;
    prevLeftDown = false;
    return m;
  }

#if defined(__ANDROID__) || (defined(__APPLE__) && TARGET_OS_IOS)
  if (UserEventManager::GetInstance().HasSeenTouchInput()) {
    prevLeftDown = false;
    return m;
  }
#endif

  float mxPx = 0.0f, myPx = 0.0f;
  const SDL_MouseButtonFlags btns = SDL_GetMouseState(&mxPx, &myPx);
  const bool leftDown = (btns & SDL_BUTTON_MASK(SDL_BUTTON_LEFT)) != 0;

  SDL_Window* win = SDL_GetMouseFocus();
  if (!win)
    win = SDL_GetKeyboardFocus();
  if (!win) {
    int winCount = 0;
    SDL_Window** wins = SDL_GetWindows(&winCount);
    if (wins && winCount > 0)
      win = wins[0];
    if (wins)
      SDL_free(wins);
  }
  if (win) {
    int winW = 0, winH = 0;
    SDL_GetWindowSize(win, &winW, &winH);
    const int logicalW = 2 * x0 + w0;
    const int logicalH = 2 * y0 + h0;
    if (winW > 0 && winH > 0 && logicalW > 0 && logicalH > 0) {
      mxPx *= static_cast<float>(logicalW) / static_cast<float>(winW);
      myPx *= static_cast<float>(logicalH) / static_cast<float>(winH);
    }
  }
  if (w0 > 0 && h0 > 0) {
    m.x = (mxPx - static_cast<float>(x0)) * 100.0f / static_cast<float>(w0);
    m.y = (myPx - static_cast<float>(y0)) * 100.0f / static_cast<float>(h0);
    m.inBounds = (m.x >= 0.0f && m.x <= 100.0f && m.y >= 0.0f && m.y <= 100.0f);
  }
  m.leftDown = leftDown;
  m.clicked = leftDown && !prevLeftDown && m.inBounds;
  prevLeftDown = leftDown;
  return m;
}

std::string ResolveDbImage(const std::string& relativePath) {
  if (relativePath.empty())
    return "media/menu/league.png";

  // TeamData::GetLogoUrl() / GetKitUrl() already prepend "databases/default/" or "saves/.../".
  const std::string directOrKtx2 = ResolveAssetPath(relativePath);
  if (!directOrKtx2.empty())
    return directOrKtx2;

  std::filesystem::path imageRoot = "databases/default";
  if (!GetActiveSaveDirectory().empty())
    imageRoot = std::filesystem::path("saves") / GetActiveSaveDirectory();

  const std::string saveOrDb =
      ResolveAssetPath((imageRoot / std::filesystem::path(relativePath)).generic_string());
  if (!saveOrDb.empty())
    return saveOrDb;

  if (imageRoot != std::filesystem::path("databases/default")) {
    const std::string defDb = ResolveAssetPath(
        (std::filesystem::path("databases/default") / relativePath).generic_string());
    if (!defDb.empty())
      return defDb;
  }
  return "media/menu/league.png";
}

void ClearSurfaceCache() {
  UiCacheState& st = GetUiCache();
  std::lock_guard<std::mutex> lock(st.mtx);
  for (auto& item : st.surfLru) {
    if (item.surf)
      SDL_DestroySurface(item.surf);
  }
  st.surfLru.clear();
  st.surfMap.clear();
  st.surfBytes = 0;

  for (auto& t : st.textLru) {
    if (t.fg)
      SDL_DestroySurface(t.fg);
    if (t.shadow)
      SDL_DestroySurface(t.shadow);
  }
  st.textLru.clear();
  st.textMap.clear();
}

SDL_Surface* LoadCachedSurface(const std::string& path, SDL_PixelFormat targetFmt) {
  if (path.empty())
    return nullptr;
  const SDL_PixelFormat wantFmt =
      (targetFmt != SDL_PIXELFORMAT_UNKNOWN) ? targetFmt : SDL_PIXELFORMAT_RGBA32;

  UiCacheState& st = GetUiCache();
  {
    std::lock_guard<std::mutex> lock(st.mtx);
    auto it = st.surfMap.find(path);
    if (it != st.surfMap.end() && it->second->surf && it->second->fmt == wantFmt) {
      st.surfLru.splice(st.surfLru.begin(), st.surfLru, it->second);
      return it->second->surf;
    }
  }

  const std::string resolved = ResolveAssetPath(path);
  if (resolved.empty())
    return nullptr;

  SDL_Surface* raw = LoadAnyImageSurface(resolved, false);
  if (!raw)
    return nullptr;

  SDL_Surface* conv = SDL_ConvertSurface(raw, wantFmt);
  SDL_DestroySurface(raw);
  if (!conv)
    return nullptr;
  SDL_SetSurfaceBlendMode(conv, SDL_BLENDMODE_BLEND);

  const size_t entryBytes =
      static_cast<size_t>(std::max(1, conv->h)) * static_cast<size_t>(std::max(1, conv->pitch));

  std::lock_guard<std::mutex> lock(st.mtx);
  auto existing = st.surfMap.find(path);
  if (existing != st.surfMap.end()) {
    st.surfBytes -= existing->second->bytes;
    if (existing->second->surf)
      SDL_DestroySurface(existing->second->surf);
    st.surfLru.erase(existing->second);
    st.surfMap.erase(existing);
  }

  while (!st.surfLru.empty() && st.surfBytes + entryBytes > kMaxSurfaceCacheBytes) {
    auto backIt = std::prev(st.surfLru.end());
    st.surfBytes -= backIt->bytes;
    if (backIt->surf)
      SDL_DestroySurface(backIt->surf);
    st.surfMap.erase(backIt->key);
    st.surfLru.erase(backIt);
  }

  st.surfLru.push_front({path, conv, wantFmt, entryBytes});
  st.surfMap[path] = st.surfLru.begin();
  st.surfBytes += entryBytes;
  return conv;
}

void DrawOnImage(Gui2Image* image, const std::function<void(SDL_Surface* dst)>& drawFn) {
  if (!image || !image->GetImage2D())
    return;
  boost::intrusive_ptr<Resource<Surface>> res = image->GetImage2D()->GetImage();
  if (!res)
    return;
  res->resourceMutex.lock();
  Surface* surfObj = res->GetResource();
  SDL_Surface* dst = surfObj ? surfObj->GetData() : nullptr;
  if (dst && dst->w > 0 && dst->h > 0) {
    drawFn(dst);
  }
  res->resourceMutex.unlock();
  image->GetImage2D()->OnChange();
}

void ClearSurface(SDL_Surface* dst, Uint8 r, Uint8 g, Uint8 b, Uint8 a) {
  if (!dst)
    return;
  const Uint32 col = SDL_MapSurfaceRGBA(dst, r, g, b, a);
  SDL_FillSurfaceRect(dst, nullptr, col);
}

void FillRectAlpha(SDL_Surface* dst, SDL_Rect r, Uint8 cr, Uint8 cg, Uint8 cb, Uint8 a) {
  if (!dst || r.w <= 0 || r.h <= 0 || a == 0)
    return;
  SDL_Rect clipped;
  clipped.x = std::max(0, r.x);
  clipped.y = std::max(0, r.y);
  const int x2 = std::min(dst->w, r.x + r.w);
  const int y2 = std::min(dst->h, r.y + r.h);
  clipped.w = x2 - clipped.x;
  clipped.h = y2 - clipped.y;
  if (clipped.w <= 0 || clipped.h <= 0)
    return;

  if (a == 255) {
    SDL_FillSurfaceRect(dst, &clipped, SDL_MapSurfaceRGBA(dst, cr, cg, cb, 255));
    return;
  }

  SDL_LockSurface(dst);
  const float sa = static_cast<float>(a) / 255.0f;
  const float invSa = 1.0f - sa;
  const SDL_PixelFormatDetails* fmt = SDL_GetPixelFormatDetails(dst->format);
  for (int y = clipped.y; y < y2; ++y) {
    Uint32* row =
        reinterpret_cast<Uint32*>(static_cast<Uint8*>(dst->pixels) + y * dst->pitch);
    for (int x = clipped.x; x < x2; ++x) {
      Uint8 dr = 0, dg = 0, db = 0, da = 0;
      SDL_GetRGBA(row[x], fmt, nullptr, &dr, &dg, &db, &da);
      const Uint8 nr = static_cast<Uint8>(cr * sa + dr * invSa);
      const Uint8 ng = static_cast<Uint8>(cg * sa + dg * invSa);
      const Uint8 nb = static_cast<Uint8>(cb * sa + db * invSa);
      const Uint8 na = static_cast<Uint8>(std::min(255, static_cast<int>(a + da * invSa)));
      row[x] = SDL_MapRGBA(fmt, nullptr, nr, ng, nb, na);
    }
  }
  SDL_UnlockSurface(dst);
}

void DrawRectBorder(SDL_Surface* dst, SDL_Rect r, int thickness, Uint8 cr, Uint8 cg, Uint8 cb,
                    Uint8 a) {
  if (!dst || thickness <= 0 || r.w <= 0 || r.h <= 0)
    return;
  FillRectAlpha(dst, {r.x, r.y, r.w, thickness}, cr, cg, cb, a);
  FillRectAlpha(dst, {r.x, r.y + r.h - thickness, r.w, thickness}, cr, cg, cb, a);
  FillRectAlpha(dst, {r.x, r.y, thickness, r.h}, cr, cg, cb, a);
  FillRectAlpha(dst, {r.x + r.w - thickness, r.y, thickness, r.h}, cr, cg, cb, a);
}

void DrawGradientV(SDL_Surface* dst, SDL_Rect r, SDL_Color top, SDL_Color bottom) {
  if (!dst || r.w <= 0 || r.h <= 0)
    return;
  const int yStart = std::max(0, r.y);
  const int yEnd = std::min(dst->h, r.y + r.h);
  for (int y = yStart; y < yEnd; ++y) {
    const float t = (r.h > 1) ? static_cast<float>(y - r.y) / static_cast<float>(r.h - 1) : 0.0f;
    const Uint8 cr = static_cast<Uint8>(top.r + (bottom.r - top.r) * t);
    const Uint8 cg = static_cast<Uint8>(top.g + (bottom.g - top.g) * t);
    const Uint8 cb = static_cast<Uint8>(top.b + (bottom.b - top.b) * t);
    const Uint8 ca = static_cast<Uint8>(top.a + (bottom.a - top.a) * t);
    FillRectAlpha(dst, {r.x, y, r.w, 1}, cr, cg, cb, ca);
  }
}

void DrawGradientH(SDL_Surface* dst, SDL_Rect r, SDL_Color left, SDL_Color right) {
  if (!dst || r.w <= 0 || r.h <= 0)
    return;
  const int xStart = std::max(0, r.x);
  const int xEnd = std::min(dst->w, r.x + r.w);
  for (int x = xStart; x < xEnd; ++x) {
    const float t = (r.w > 1) ? static_cast<float>(x - r.x) / static_cast<float>(r.w - 1) : 0.0f;
    const Uint8 cr = static_cast<Uint8>(left.r + (right.r - left.r) * t);
    const Uint8 cg = static_cast<Uint8>(left.g + (right.g - left.g) * t);
    const Uint8 cb = static_cast<Uint8>(left.b + (right.b - left.b) * t);
    const Uint8 ca = static_cast<Uint8>(left.a + (right.a - left.a) * t);
    FillRectAlpha(dst, {x, r.y, 1, r.h}, cr, cg, cb, ca);
  }
}

void DrawBevelPill(SDL_Surface* dst, SDL_Rect r, SDL_Color top, SDL_Color bottom, SDL_Color border,
                   int borderW) {
  DrawGradientV(dst, r, top, bottom);
  // Top inner specular highlight matching PES 2013 glossy bars
  FillRectAlpha(dst, {r.x + borderW, r.y + borderW, std::max(0, r.w - 2 * borderW), std::max(1, r.h / 3)},
                240, 250, 255, 22);
  if (borderW > 0)
    DrawRectBorder(dst, r, borderW, border.r, border.g, border.b, border.a);
}

void DrawDotPattern(SDL_Surface* dst, SDL_Rect r, int spacing, int radius, Uint8 cr, Uint8 cg,
                    Uint8 cb, Uint8 a) {
  if (!dst || spacing <= 2)
    return;
  int rowIdx = 0;
  for (int y = r.y + spacing / 2; y < r.y + r.h; y += spacing) {
    const int xOff = (rowIdx % 2) ? (spacing / 2) : 0;
    for (int x = r.x + xOff; x < r.x + r.w; x += spacing) {
      FillRectAlpha(dst, {x - radius, y - radius, radius * 2, radius * 2}, cr, cg, cb, a);
    }
    ++rowIdx;
  }
}

void BlitImage(SDL_Surface* dst, const std::string& path, SDL_Rect dstRect, bool preserveAspect,
               Uint8 alphaMod) {
  if (!dst || dstRect.w <= 0 || dstRect.h <= 0)
    return;
  SDL_Surface* src = LoadCachedSurface(path, dst->format);
  if (!src || src->w <= 0 || src->h <= 0)
    return;

  SDL_Rect target = dstRect;
  if (preserveAspect) {
    const float sx = static_cast<float>(dstRect.w) / static_cast<float>(src->w);
    const float sy = static_cast<float>(dstRect.h) / static_cast<float>(src->h);
    const float sc = std::min(sx, sy);
    target.w = std::max(1, static_cast<int>(std::lround(src->w * sc)));
    target.h = std::max(1, static_cast<int>(std::lround(src->h * sc)));
    target.x = dstRect.x + (dstRect.w - target.w) / 2;
    target.y = dstRect.y + (dstRect.h - target.h) / 2;
  }

  SDL_SetSurfaceAlphaMod(src, alphaMod);
  SDL_BlitSurfaceScaled(src, nullptr, dst, &target, SDL_SCALEMODE_LINEAR);
  SDL_SetSurfaceAlphaMod(src, 255);
}

void BlitSubImage(SDL_Surface* dst, const std::string& path, SDL_Rect srcRect, SDL_Rect dstRect,
                  bool flipX, Uint8 alphaMod) {
  if (!dst || dstRect.w <= 0 || dstRect.h <= 0 || srcRect.w <= 0 || srcRect.h <= 0)
    return;
  SDL_Surface* src = LoadCachedSurface(path, dst->format);
  if (!src)
    return;
  srcRect.x = std::clamp(srcRect.x, 0, src->w - 1);
  srcRect.y = std::clamp(srcRect.y, 0, src->h - 1);
  srcRect.w = std::min(srcRect.w, src->w - srcRect.x);
  srcRect.h = std::min(srcRect.h, src->h - srcRect.y);
  if (srcRect.w <= 0 || srcRect.h <= 0)
    return;

  if (!flipX) {
    SDL_SetSurfaceAlphaMod(src, alphaMod);
    SDL_BlitSurfaceScaled(src, &srcRect, dst, &dstRect, SDL_SCALEMODE_LINEAR);
    SDL_SetSurfaceAlphaMod(src, 255);
  } else {
    SDL_Surface* sub = SDL_CreateSurface(srcRect.w, srcRect.h, src->format);
    if (!sub)
      return;
    SDL_SetSurfaceBlendMode(src, SDL_BLENDMODE_NONE);
    SDL_BlitSurface(src, &srcRect, sub, nullptr);
    SDL_SetSurfaceBlendMode(src, SDL_BLENDMODE_BLEND);
    SDL_Surface* flipped = FlipSurfaceHorizontal(sub);
    SDL_DestroySurface(sub);
    if (flipped) {
      SDL_SetSurfaceAlphaMod(flipped, alphaMod);
      SDL_BlitSurfaceScaled(flipped, nullptr, dst, &dstRect, SDL_SCALEMODE_LINEAR);
      SDL_DestroySurface(flipped);
    }
  }
}

void DrawTextUTF8(SDL_Surface* dst, TTF_Font* font, const std::string& text, int x, int y,
                  int targetHeightPx, SDL_Color col, int maxWidthPx, bool centerX, bool shadow) {
  if (!dst || !font || text.empty() || targetHeightPx <= 1)
    return;

  char keyBuf[96];
  snprintf(keyBuf, sizeof(keyBuf), "%p|%d|%d|%d|%u,%u,%u,%u|", static_cast<const void*>(font),
           targetHeightPx, maxWidthPx, shadow ? 1 : 0, col.r, col.g, col.b, col.a);
  const std::string cacheKey = std::string(keyBuf) + text;

  UiCacheState& st = GetUiCache();
  SDL_Surface* cachedFg = nullptr;
  SDL_Surface* cachedShad = nullptr;
  {
    std::lock_guard<std::mutex> lock(st.mtx);
    auto it = st.textMap.find(cacheKey);
    if (it != st.textMap.end()) {
      st.textLru.splice(st.textLru.begin(), st.textLru, it->second);
      cachedFg = it->second->fg;
      cachedShad = it->second->shadow;
    }
  }

  if (!cachedFg) {
    SDL_Surface* scaledFg = nullptr;
    SDL_Surface* scaledShad = nullptr;
    {
      std::lock_guard<std::recursive_mutex> lock(TextRenderMutex());
      SDL_Surface* raw = TTF_RenderUTF8_Blended(font, text.c_str(), col);
      if (!raw || raw->h <= 0 || raw->w <= 0) {
        if (raw)
          SDL_DestroySurface(raw);
        return;
      }

      float scale = static_cast<float>(targetHeightPx) / static_cast<float>(raw->h);
      if (maxWidthPx > 0 && raw->w * scale > static_cast<float>(maxWidthPx)) {
        scale = static_cast<float>(maxWidthPx) / static_cast<float>(raw->w);
      }
      scale = std::max(0.08f, scale);

      scaledFg = zoomSurface(raw, scale, scale, SMOOTHING_ON);
      SDL_DestroySurface(raw);
      if (!scaledFg)
        return;
      SDL_SetSurfaceBlendMode(scaledFg, SDL_BLENDMODE_BLEND);

      if (shadow) {
        SDL_Surface* shadRaw =
            TTF_RenderUTF8_Blended(font, text.c_str(), SDL_Color{6, 10, 18, 220});
        if (shadRaw) {
          scaledShad = zoomSurface(shadRaw, scale, scale, SMOOTHING_ON);
          SDL_DestroySurface(shadRaw);
          if (scaledShad)
            SDL_SetSurfaceBlendMode(scaledShad, SDL_BLENDMODE_BLEND);
        }
      }
    }

    std::lock_guard<std::mutex> lock(st.mtx);
    auto existing = st.textMap.find(cacheKey);
    if (existing != st.textMap.end()) {
      if (scaledFg)
        SDL_DestroySurface(scaledFg);
      if (scaledShad)
        SDL_DestroySurface(scaledShad);
      st.textLru.splice(st.textLru.begin(), st.textLru, existing->second);
      cachedFg = existing->second->fg;
      cachedShad = existing->second->shadow;
    } else {
      while (st.textLru.size() >= kMaxTextCacheEntries) {
        auto backIt = std::prev(st.textLru.end());
        if (backIt->fg)
          SDL_DestroySurface(backIt->fg);
        if (backIt->shadow)
          SDL_DestroySurface(backIt->shadow);
        st.textMap.erase(backIt->key);
        st.textLru.erase(backIt);
      }
      st.textLru.push_front({cacheKey, scaledFg, scaledShad});
      st.textMap[cacheKey] = st.textLru.begin();
      cachedFg = scaledFg;
      cachedShad = scaledShad;
    }
  }

  if (!cachedFg)
    return;

  const int drawW = cachedFg->w;
  const int drawH = cachedFg->h;
  const int drawX = centerX ? (x - drawW / 2) : x;
  const int drawY = y + std::max(0, (targetHeightPx - drawH) / 2);

  if (cachedShad) {
    SDL_Rect sr{drawX + 1, drawY + 1, cachedShad->w, cachedShad->h};
    SDL_BlitSurface(cachedShad, nullptr, dst, &sr);
  }
  SDL_Rect dr{drawX, drawY, drawW, drawH};
  SDL_BlitSurface(cachedFg, nullptr, dst, &dr);
}

void DrawCircleFilled(SDL_Surface* dst, int cx, int cy, int radius, SDL_Color col) {
  if (!dst || radius <= 0)
    return;
  const int r2 = radius * radius;
  for (int dy = -radius; dy <= radius; ++dy) {
    const int halfW = static_cast<int>(std::sqrt(static_cast<float>(std::max(0, r2 - dy * dy))));
    FillRectAlpha(dst, {cx - halfW, cy + dy, halfW * 2 + 1, 1}, col.r, col.g, col.b, col.a);
  }
}

std::string TurkishRoleTag(e_PlayerRole role) {
  switch (role) {
    case e_PlayerRole_GK:
      return "KL";
    case e_PlayerRole_CB:
      return "STP";
    case e_PlayerRole_LB:
      return "SLB";
    case e_PlayerRole_RB:
      return "SGB";
    case e_PlayerRole_DM:
      return "DOS";
    case e_PlayerRole_CM:
      return "GO";
    case e_PlayerRole_LM:
      return "SLK";
    case e_PlayerRole_RM:
      return "SGK";
    case e_PlayerRole_AM:
      return "OOS";
    case e_PlayerRole_CF:
    default:
      return "SF";
  }
}

SDL_Color RoleBadgeColor(e_PlayerRole role) {
  switch (role) {
    case e_PlayerRole_GK:
      return {236, 188, 22, 255};
    case e_PlayerRole_CB:
    case e_PlayerRole_LB:
    case e_PlayerRole_RB:
      return {32, 168, 232, 255};
    case e_PlayerRole_DM:
    case e_PlayerRole_CM:
    case e_PlayerRole_LM:
    case e_PlayerRole_RM:
    case e_PlayerRole_AM:
      return {48, 194, 88, 255};
    case e_PlayerRole_CF:
    default:
      return {228, 54, 58, 255};
  }
}

PlayerStats4 ComputePlayerStats(PlayerData* player) {
  PlayerStats4 out;
  if (!player)
    return out;
  auto to99 = [](float s, int fallback) -> int {
    if (s <= 0.001f)
      return fallback;
    return std::clamp(static_cast<int>(std::lround(45.0f + s * 52.0f)), 48, 97);
  };
  const float vel = player->GetStat("physical_velocity");
  const float stam = player->GetStat("physical_stamina");
  const float bal = player->GetStat("physical_balance");
  const float spass = player->GetStat("technical_shortpass");
  const float drib = player->GetStat("technical_dribble");
  const float shot = player->GetStat("technical_shot");
  const float ctrl = player->GetStat("technical_ballcontrol");
  const float vis = player->GetStat("mental_vision");

  out.tek = to99((spass + drib + shot + ctrl) * 0.25f, 74);
  out.hiz = to99(vel, 74);
  out.fiz = to99((bal + stam) * 0.5f, 73);
  out.day = to99(stam, 75);
  out.ovr = std::clamp(to99((out.tek / 99.0f * 0.35f + vel * 0.25f + bal * 0.20f + vis * 0.20f), 74),
                       58, 95);
  return out;
}

const char* StatLetterGrade(int val) {
  if (val >= 88)
    return "S";
  if (val >= 78)
    return "A";
  if (val >= 68)
    return "B";
  if (val >= 58)
    return "C";
  return "D";
}

SDL_Color StatGradeColor(int val) {
  if (val >= 88)
    return {0, 224, 255, 255};
  if (val >= 78)
    return {255, 198, 24, 255};
  if (val >= 68)
    return {120, 224, 88, 255};
  if (val >= 58)
    return {220, 226, 236, 255};
  return {160, 168, 184, 255};
}

const char* ConditionTextLabel(e_PlayerCondition cond) {
  switch (cond) {
    case e_PlayerCondition_Top:
      return "UP+";
    case e_PlayerCondition_Good:
      return "UP";
    case e_PlayerCondition_Normal:
      return "OK";
    case e_PlayerCondition_Poor:
      return "DN";
    case e_PlayerCondition_Terrible:
    default:
      return "DN-";
  }
}

SDL_Color ConditionBadgeColor(e_PlayerCondition cond) {
  switch (cond) {
    case e_PlayerCondition_Top:
      return {235, 58, 58, 255};
    case e_PlayerCondition_Good:
      return {245, 152, 34, 255};
    case e_PlayerCondition_Normal:
      return {84, 210, 96, 255};
    case e_PlayerCondition_Poor:
      return {70, 156, 236, 255};
    case e_PlayerCondition_Terrible:
    default:
      return {166, 98, 216, 255};
  }
}

std::string GetPlayerFacePortraitPath(PlayerData* player) {
  const int skin = player ? std::clamp(player->GetSkinColor(), 1, 4) : 1;
  char buf[96];
  snprintf(buf, sizeof(buf), "media/objects/players/textures/faces/face0%d_clean.png", skin);
  return std::string(buf);
}

void DrawTopLeftMusicPill(SDL_Surface* dst, TTF_Font* font, const std::string& trackTitle,
                          unsigned long now_ms, bool hovered, SDL_Rect& outHitRectPx) {
  if (!dst)
    return;
  const int px = static_cast<int>(dst->w * 0.032f);
  const int py = static_cast<int>(dst->h * 0.032f);
  const int pw = static_cast<int>(dst->w * 0.255f);
  const int ph = static_cast<int>(dst->h * 0.050f);
  outHitRectPx = {px, py, pw, ph};

  const SDL_Color border = hovered ? SDL_Color{0, 210, 255, 255} : SDL_Color{156, 174, 200, 235};
  DrawBevelPill(dst, outHitRectPx, {44, 52, 68, 235}, {12, 16, 24, 240}, border, 2);

  // Left circular RS / track button badge
  const int badgeW = std::max(26, static_cast<int>(ph * 1.15f));
  DrawBevelPill(dst, {px + 4, py + 4, badgeW, ph - 8}, {96, 108, 128, 245}, {36, 42, 54, 250},
                {190, 208, 230, 230}, 1);
  DrawTextUTF8(dst, font, "RS", px + 4 + badgeW / 2, py + 5, std::max(10, ph - 12),
               {245, 250, 255, 255}, badgeW - 4, true, true);

  // Animated 5-bar equalizer
  const int eqX = px + badgeW + 10;
  const int eqBaseY = py + ph - 7;
  const int maxBarH = std::max(6, ph - 14);
  for (int b = 0; b < 5; ++b) {
    const float phase = static_cast<float>(now_ms) * 0.009f + b * 1.1f;
    const int bh = std::max(3, static_cast<int>((0.35f + 0.65f * fabs(sinf(phase))) * maxBarH));
    FillRectAlpha(dst, {eqX + b * 5, eqBaseY - bh, 3, bh}, 0, 212, 255, 240);
  }

  // Track title
  const int tx = eqX + 32;
  const int tw = std::max(30, (px + pw) - tx - 10);
  DrawTextUTF8(dst, font, trackTitle, tx, py + 6, std::max(11, ph - 14),
               {232, 242, 255, 255}, tw, false, true);
}

namespace {

SDL_Color BilinearSampleUV(SDL_Surface* surf, float u, float v) {
  if (!surf || surf->w <= 0 || surf->h <= 0)
    return {230, 234, 242, 255};
  u = std::clamp(u, 0.0f, 1.0f) * (surf->w - 1);
  v = std::clamp(v, 0.0f, 1.0f) * (surf->h - 1);
  const int x0 = static_cast<int>(u);
  const int y0 = static_cast<int>(v);
  const int x1 = std::min(surf->w - 1, x0 + 1);
  const int y1 = std::min(surf->h - 1, y0 + 1);
  const float fx = u - x0;
  const float fy = v - y0;

  const SDL_PixelFormatDetails* fmt = SDL_GetPixelFormatDetails(surf->format);
  const int bpp = SDL_BYTESPERPIXEL(surf->format);
  auto getPx = [&](int x, int y, Uint8& r, Uint8& g, Uint8& b) {
    const Uint8* row = static_cast<const Uint8*>(surf->pixels) + y * surf->pitch;
    const Uint32 px = *reinterpret_cast<const Uint32*>(row + x * bpp);
    Uint8 a = 255;
    SDL_GetRGBA(px, fmt, nullptr, &r, &g, &b, &a);
  };

  Uint8 r00, g00, b00, r10, g10, b10, r01, g01, b01, r11, g11, b11;
  getPx(x0, y0, r00, g00, b00);
  getPx(x1, y0, r10, g10, b10);
  getPx(x0, y1, r01, g01, b01);
  getPx(x1, y1, r11, g11, b11);

  auto mix = [&](float c00, float c10, float c01, float c11) -> Uint8 {
    const float top = c00 + (c10 - c00) * fx;
    const float bot = c01 + (c11 - c01) * fx;
    return static_cast<Uint8>(std::clamp(std::lround(top + (bot - top) * fy), 0L, 255L));
  };
  return {mix(r00, r10, r01, r11), mix(g00, g10, g01, g11), mix(b00, b10, b01, b11), 255};
}

void BlendPixelAA(SDL_Surface* dst, int x, int y, SDL_Color c, float cov) {
  if (!dst || cov <= 0.005f || x < 0 || y < 0 || x >= dst->w || y >= dst->h)
    return;

  const float a = std::clamp(cov * (c.a / 255.0f), 0.0f, 1.0f);
  const SDL_PixelFormatDetails* fmt = SDL_GetPixelFormatDetails(dst->format);
  Uint8* p = static_cast<Uint8*>(dst->pixels) + y * dst->pitch + x * SDL_BYTESPERPIXEL(dst->format);
  Uint32* px = reinterpret_cast<Uint32*>(p);
  Uint8 dr, dg, db, da;
  SDL_GetRGBA(*px, fmt, nullptr, &dr, &dg, &db, &da);
  const Uint8 nr = static_cast<Uint8>(std::clamp(std::lround(dr + (c.r - dr) * a), 0L, 255L));
  const Uint8 ng = static_cast<Uint8>(std::clamp(std::lround(dg + (c.g - dg) * a), 0L, 255L));
  const Uint8 nb = static_cast<Uint8>(std::clamp(std::lround(db + (c.b - db) * a), 0L, 255L));
  const Uint8 na = static_cast<Uint8>(std::max<int>(da, static_cast<int>(a * 255.0f)));
  *px = SDL_MapRGBA(fmt, nullptr, nr, ng, nb, na);
}

SDL_Color ShadeColor(SDL_Color c, float lum) {
  return {
      static_cast<Uint8>(std::clamp(std::lround(c.r * lum), 0L, 255L)),
      static_cast<Uint8>(std::clamp(std::lround(c.g * lum), 0L, 255L)),
      static_cast<Uint8>(std::clamp(std::lround(c.b * lum), 0L, 255L)),
      c.a,
  };
}

void DrawTaperedSpan(
    SDL_Surface* dst, int cx, int topY, int botY, float keyDir,
    const std::function<void(float t, float& outLeft, float& outRight)>& boundsFn,
    const std::function<SDL_Color(float t, float u, float cylNx)>& colorFn) {
  for (int y = topY; y <= botY; ++y) {
    const float t = (botY > topY) ? static_cast<float>(y - topY) / static_cast<float>(botY - topY)
                                  : 0.0f;
    float left = 0.0f, right = 0.0f;
    boundsFn(t, left, right);
    if (right <= left + 0.5f)
      continue;
    const int xStart = static_cast<int>(std::floor(cx + left - 1.0f));
    const int xEnd = static_cast<int>(std::ceil(cx + right + 1.0f));
    const float spanW = std::max(1.0f, right - left);
    for (int x = xStart; x <= xEnd; ++x) {
      const float fx = static_cast<float>(x - cx);
      const float edgeDist = std::min(fx - left, right - fx);
      const float cov = std::clamp(edgeDist + 0.85f, 0.0f, 1.0f);
      if (cov <= 0.01f)
        continue;
      const float u = std::clamp((fx - left) / spanW, 0.0f, 1.0f);
      const float nx = std::clamp(u * 2.0f - 1.0f, -1.0f, 1.0f);
      const float nz = std::sqrt(std::max(0.05f, 1.0f - nx * nx * 0.72f));
      const float lum =
          0.74f + 0.28f * nz + 0.14f * (nx * keyDir) - 0.12f * (nx * nx) + 0.04f * std::sin(u * 12.0f);
      SDL_Color c = colorFn(t, u, nx);
      BlendPixelAA(dst, x, y, ShadeColor(c, lum), cov);
    }
  }
}

void DrawAngledLimbUV(
    SDL_Surface* dst, float x0, float y0, float x1, float y1, float r0, float r1, float keyDir,
    const std::function<SDL_Color(float t, float u)>& colorFn) {
  const float dx = x1 - x0;
  const float dy = y1 - y0;
  const float len = std::hypot(dx, dy);
  if (len < 1.0f)
    return;
  const float ux = dx / len;
  const float uy = dy / len;
  const float px = -uy;
  const float py = ux;
  const float maxR = std::max(r0, r1) + 2.0f;
  const int minX = static_cast<int>(std::floor(std::min(x0, x1) - maxR));
  const int maxX = static_cast<int>(std::ceil(std::max(x0, x1) + maxR));
  const int minY = static_cast<int>(std::floor(std::min(y0, y1) - maxR));
  const int maxY = static_cast<int>(std::ceil(std::max(y0, y1) + maxR));

  for (int y = minY; y <= maxY; ++y) {
    for (int x = minX; x <= maxX; ++x) {
      const float vx = static_cast<float>(x) - x0;
      const float vy = static_cast<float>(y) - y0;
      const float along = vx * ux + vy * uy;
      if (along < -1.0f || along > len + 1.0f)
        continue;
      const float t = std::clamp(along / len, 0.0f, 1.0f);
      const float rad = r0 + (r1 - r0) * t;
      const float perp = vx * px + vy * py;
      const float endCap = std::min(along + 0.8f, len - along + 0.8f);
      const float cov = std::clamp(std::min(rad - std::fabs(perp) + 0.8f, endCap), 0.0f, 1.0f);
      if (cov <= 0.01f)
        continue;
      const float u = std::clamp(perp / (rad * 2.0f) + 0.5f, 0.0f, 1.0f);
      const float nx = std::clamp(perp / std::max(1.0f, rad), -1.0f, 1.0f);
      const float nz = std::sqrt(std::max(0.08f, 1.0f - nx * nx * 0.7f));
      const float lum = 0.72f + 0.30f * nz + 0.14f * (nx * keyDir) - 0.10f * (nx * nx);
      BlendPixelAA(dst, x, y, ShadeColor(colorFn(t, u), lum), cov);
    }
  }
}

}  // namespace

SDL_Color SampleKitPrimaryColor(const std::string& kitPngPath) {
  const std::string resolved = ResolveAssetPath(kitPngPath);
  if (resolved.empty())
    return {232, 236, 244, 255};
  SDL_Surface* kitSurf = LoadCachedSurface(resolved, SDL_PIXELFORMAT_RGBA32);
  if (!kitSurf)
    return {232, 236, 244, 255};
  const SDL_Color chest = BilinearSampleUV(kitSurf, 0.19f, 0.19f);
  const SDL_Color lower = BilinearSampleUV(kitSurf, 0.25f, 0.27f);
  return {
      static_cast<Uint8>((chest.r + lower.r) / 2),
      static_cast<Uint8>((chest.g + lower.g) / 2),
      static_cast<Uint8>((chest.b + lower.b) / 2),
      255,
  };
}

void DrawKitSwatchIcon(SDL_Surface* dst, SDL_Rect rect, const std::string& kitPngPath,
                       SDL_Color fallbackColor) {
  if (!dst || rect.w <= 8 || rect.h <= 8)
    return;
  const std::string resolved = ResolveAssetPath(kitPngPath);
  SDL_Surface* kitSurf = resolved.empty() ? nullptr : LoadCachedSurface(resolved, dst->format);
  const SDL_Color shirtCol = kitSurf ? BilinearSampleUV(kitSurf, 0.19f, 0.22f) : fallbackColor;
  const SDL_Color stripeCol = kitSurf ? BilinearSampleUV(kitSurf, 0.25f, 0.22f) : shirtCol;
  const SDL_Color shortCol = kitSurf ? BilinearSampleUV(kitSurf, 0.22f, 0.48f) : shirtCol;

  DrawGradientV(dst, rect, ShadeColor(shirtCol, 1.05f), ShadeColor(shirtCol, 0.82f));
  if (std::abs(static_cast<int>(shirtCol.r) - static_cast<int>(stripeCol.r)) +
          std::abs(static_cast<int>(shirtCol.g) - static_cast<int>(stripeCol.g)) +
          std::abs(static_cast<int>(shirtCol.b) - static_cast<int>(stripeCol.b)) >
      45) {
    FillRectAlpha(dst, {rect.x + rect.w / 3, rect.y + 2, rect.w / 3, rect.h - 4}, stripeCol.r,
                  stripeCol.g, stripeCol.b, 245);
  }
  const int shortBandH = std::max(4, rect.h / 4);
  FillRectAlpha(dst, {rect.x + 2, rect.y + rect.h - shortBandH - 1, rect.w - 4, shortBandH - 1},
                shortCol.r, shortCol.g, shortCol.b, 235);
  FillRectAlpha(dst, {rect.x + 2, rect.y + 2, rect.w - 4, rect.h / 3}, 255, 255, 255, 42);
}

void DrawFullBodyKitPlayer(SDL_Surface* dst, SDL_Rect rect, const std::string& kitPngPath,
                           int skinColor, bool mirror) {
  if (!dst || rect.w <= 24 || rect.h <= 64)
    return;

  const std::string resolvedKit = ResolveAssetPath(kitPngPath);
  SDL_Surface* kitSurf = resolvedKit.empty() ? nullptr : LoadCachedSurface(resolvedKit, dst->format);

  const int cx = rect.x + rect.w / 2;
  const int topY = rect.y;
  const int h = rect.h;
  const float scaleW = std::min(static_cast<float>(rect.w) * 0.46f, static_cast<float>(h) * 0.24f);
  const float keyDir = mirror ? -0.85f : 0.85f;

  const SDL_Color skin = SkinColorRGB(skinColor);
  const SDL_Color skinDark = ShadeColor(skin, 0.72f);
  const SDL_Color hairCol = mirror ? SDL_Color{156, 120, 68, 255} : SDL_Color{24, 19, 16, 255};
  const SDL_Color bootCol = mirror ? SDL_Color{34, 38, 42, 255} : SDL_Color{240, 244, 250, 255};
  const SDL_Color bootTrim = mirror ? SDL_Color{168, 190, 56, 255} : SDL_Color{224, 52, 34, 255};

  auto sampleTorso = [&](float tx, float ty) -> SDL_Color {
    if (!kitSurf)
      return {232, 236, 244, 255};
    return BilinearSampleUV(kitSurf, 0.106f + tx * 0.285f, 0.004f + ty * 0.400f);
  };
  auto sampleSleeve = [&](bool isRightViewer, float sx, float sy) -> SDL_Color {
    if (!kitSurf)
      return {232, 236, 244, 255};
    const float u0 = isRightViewer ? 0.398f : 0.005f;
    return BilinearSampleUV(kitSurf, u0 + sx * 0.095f, 0.005f + sy * 0.155f);
  };
  auto sampleShort = [&](bool isRightViewer, float sx, float sy) -> SDL_Color {
    if (!kitSurf)
      return {28, 46, 86, 255};
    const float u0 = isRightViewer ? 0.254f : 0.118f;
    return BilinearSampleUV(kitSurf, u0 + sx * 0.128f, 0.415f + sy * 0.148f);
  };
  auto sampleSock = [&](float sx, float sy) -> SDL_Color {
    if (!kitSurf)
      return {28, 46, 86, 255};
    return BilinearSampleUV(kitSurf, 0.012f + sx * 0.244f, 0.576f + sy * 0.172f);
  };

  auto py = [&](float f) { return topY + static_cast<int>(std::lround(f * h)); };

  // 1. Soft floor shadow
  const int shY = py(0.968f);
  for (int dy = -8; dy <= 8; ++dy) {
    for (int dx = -static_cast<int>(scaleW * 0.85f); dx <= static_cast<int>(scaleW * 0.85f); ++dx) {
      const float ex = dx / (scaleW * 0.85f);
      const float ey = dy / 8.0f;
      const float d2 = ex * ex + ey * ey;
      if (d2 < 1.0f) {
        BlendPixelAA(dst, cx + dx, shY + dy, {0, 0, 0, 145}, (1.0f - d2) * 0.85f);
      }
    }
  }

  // 2. Forearms & hands
  const float shXOff = scaleW * 0.56f;
  const float shYPos = static_cast<float>(py(0.188f));
  const float elbOff = scaleW * 0.84f;
  const float elbYPos = static_cast<float>(py(0.320f));
  const float wristOff = scaleW * 0.90f;
  const float wristYPos = static_cast<float>(py(0.478f));

  DrawAngledLimbUV(dst, cx - elbOff * 0.96f, elbYPos - 4, cx - wristOff, wristYPos,
                   scaleW * 0.135f, scaleW * 0.095f, keyDir, [&](float t, float) {
                     if (t > 0.84f && !mirror)
                       return SDL_Color{242, 245, 250, 255};
                     return skin;
                   });
  DrawAngledLimbUV(dst, cx + elbOff * 0.96f, elbYPos - 4, cx + wristOff, wristYPos,
                   scaleW * 0.135f, scaleW * 0.095f, keyDir, [&](float t, float) {
                     if (t > 0.84f && mirror)
                       return SDL_Color{242, 245, 250, 255};
                     return skin;
                   });
  DrawAngledLimbUV(dst, cx - wristOff, wristYPos, cx - wristOff * 0.94f, py(0.518f),
                   scaleW * 0.098f, scaleW * 0.068f, keyDir,
                   [&](float, float) { return skinDark; });
  DrawAngledLimbUV(dst, cx + wristOff, wristYPos, cx + wristOff * 0.94f, py(0.518f),
                   scaleW * 0.098f, scaleW * 0.068f, keyDir,
                   [&](float, float) { return skinDark; });

  // 3. Exposed knees, muscular calves with kit socks, and contoured boots
  for (int leg = 0; leg < 2; ++leg) {
    const float sideSign = (leg == 0) ? -1.0f : 1.0f;
    const float hipX = cx + sideSign * scaleW * 0.25f;
    const float ankleX = cx + sideSign * scaleW * 0.34f;
    DrawAngledLimbUV(dst, hipX, py(0.625f), (hipX + ankleX) * 0.5f, py(0.752f), scaleW * 0.195f,
                     scaleW * 0.165f, keyDir, [&](float t, float) {
                       return (t > 0.45f && t < 0.70f) ? ShadeColor(skin, 1.04f) : skin;
                     });
    DrawAngledLimbUV(dst, (hipX + ankleX) * 0.5f, py(0.742f), ankleX, py(0.946f), scaleW * 0.182f,
                     scaleW * 0.118f, keyDir,
                     [&](float t, float u) { return sampleSock(u, t); });
    const float toeX = ankleX + sideSign * scaleW * 0.22f;
    DrawAngledLimbUV(dst, ankleX - sideSign * scaleW * 0.05f, py(0.942f), toeX, py(0.976f),
                     scaleW * 0.132f, scaleW * 0.088f, keyDir, [&](float t, float u) {
                       if (t > 0.32f && t < 0.54f && std::fabs(u - 0.5f) < 0.25f)
                         return bootTrim;
                       return (t > 0.85f) ? ShadeColor(bootCol, 0.55f) : bootCol;
                     });
  }

  // 4. Tapered shorts
  DrawTaperedSpan(
      dst, cx, py(0.452f), py(0.515f), keyDir,
      [&](float t, float& outL, float& outR) {
        const float hw = scaleW * (0.50f + 0.05f * t);
        outL = -hw;
        outR = hw;
      },
      [&](float t, float u, float) {
        SDL_Color wcol =
            kitSurf ? BilinearSampleUV(kitSurf, 0.118f + u * 0.264f, 0.415f + t * 0.032f)
                    : SDL_Color{28, 46, 86, 255};
        return ShadeColor(wcol, 0.82f + 0.18f * t);
      });
  for (int leg = 0; leg < 2; ++leg) {
    const float sideSign = (leg == 0) ? -1.0f : 1.0f;
    DrawTaperedSpan(
        dst, cx, py(0.510f), py(0.652f), keyDir,
        [&](float t, float& outL, float& outR) {
          const float midX = sideSign * scaleW * (0.25f + 0.055f * t);
          const float hw = scaleW * (0.285f - 0.015f * t);
          outL = midX - hw;
          outR = midX + hw;
        },
        [&](float t, float u, float) {
          return sampleShort(leg == 1, u, 0.22f + t * 0.76f);
        });
  }

  // 5. Sloped athletic torso & chest badge
  DrawTaperedSpan(
      dst, cx, py(0.165f), py(0.464f), keyDir,
      [&](float t, float& outL, float& outR) {
        float hw;
        if (t < 0.14f) {
          const float s = t / 0.14f;
          hw = scaleW * (0.22f + 0.36f * std::sin(s * 1.5707f));
        } else {
          const float b = (t - 0.14f) / 0.86f;
          hw = scaleW * (0.58f - 0.10f * std::sin(b * 2.4f) + 0.04f * b);
        }
        outL = -hw;
        outR = hw;
      },
      [&](float t, float u, float) {
        const float distCenter = std::fabs(u - 0.5f);
        if (t < 0.10f && distCenter < (0.24f - t * 2.0f)) {
          return skinDark;
        }
        return sampleTorso(u, t);
      });

  // 6. Angled short sleeves
  DrawAngledLimbUV(dst, cx - shXOff * 0.90f, shYPos, cx - elbOff, py(0.312f), scaleW * 0.205f,
                   scaleW * 0.165f, keyDir,
                   [&](float t, float u) { return sampleSleeve(false, u, t); });
  DrawAngledLimbUV(dst, cx + shXOff * 0.90f, shYPos, cx + elbOff, py(0.312f), scaleW * 0.205f,
                   scaleW * 0.165f, keyDir,
                   [&](float t, float u) { return sampleSleeve(true, u, t); });

  // 7. Neck
  DrawTaperedSpan(
      dst, cx, py(0.125f), py(0.172f), keyDir,
      [&](float t, float& outL, float& outR) {
        const float hw = scaleW * (0.145f + 0.05f * t);
        outL = -hw;
        outR = hw;
      },
      [&](float t, float, float) { return ShadeColor(skin, 0.86f - 0.10f * t); });

  // 8. Shaded face & styled haircut
  DrawTaperedSpan(
      dst, cx, py(0.018f), py(0.140f), keyDir,
      [&](float t, float& outL, float& outR) {
        float hw;
        if (t < 0.42f) {
          const float a = std::clamp((t - 0.04f) / 0.38f, 0.0f, 1.0f);
          hw = scaleW * (0.10f + 0.135f * std::sqrt(a));
        } else {
          const float b = (t - 0.42f) / 0.58f;
          hw = scaleW * 0.235f * std::sqrt(std::max(0.05f, 1.0f - b * b * 0.88f));
        }
        outL = -hw;
        outR = hw;
      },
      [&](float t, float u, float) {
        const float dx = std::fabs(u - 0.5f);
        if (t < 0.26f || (t < 0.54f && dx > (0.43f - (t - 0.26f) * 0.08f))) {
          return ShadeColor(hairCol, 0.90f + 0.18f * (1.0f - dx));
        }
        if (t > 0.43f && t < 0.49f && dx > 0.11f && dx < 0.27f)
          return ShadeColor(skinDark, 0.65f);
        if (t > 0.50f && t < 0.55f && dx > 0.12f && dx < 0.24f)
          return SDL_Color{24, 18, 16, 255};
        if (t > 0.52f && t < 0.70f && dx < 0.05f)
          return ShadeColor(skin, 1.06f);
        if (t > 0.76f && t < 0.82f && dx < 0.14f)
          return ShadeColor(skinDark, 0.78f);
        return skin;
      });
}

void DrawSettingsScreen(SDL_Surface* dst, TTF_Font* font, const std::string& headerTitle,
                        const std::vector<SettingsRowItem>& rows, int selectedRow, int hoveredRow,
                        const std::string& trackTitle, unsigned long now_ms, bool hoveredMusicPill,
                        SDL_Rect& outMusicPillHitPx, std::vector<SettingsHitBox>& outRowHits,
                        const std::string& footerConfirm, const std::string& footerBack) {
  outRowHits.clear();
  if (!dst)
    return;

  const int W = dst->w;
  const int H = dst->h;

  // Classic PES 2013 deep sapphire backdrop with subtle stadium image glow
  DrawGradientV(dst, {0, 0, W, H}, {8, 18, 36, 255}, {4, 8, 16, 255});
  BlitImage(dst, "media/menu/mainmenu_bg.ktx2", {0, 0, W, H}, false, 88);
  FillRectAlpha(dst, {0, 0, W, H}, 6, 14, 28, 178);

  // Diagonal glass sapphire overlay panel across left/center
  const int panelX = static_cast<int>(W * 0.04f);
  const int panelY = static_cast<int>(H * 0.145f);
  const int panelW = static_cast<int>(W * 0.92f);
  const int panelH = static_cast<int>(H * 0.72f);
  DrawGradientV(dst, {panelX, panelY, panelW, panelH}, {10, 26, 52, 165}, {6, 14, 28, 185});
  DrawRectBorder(dst, {panelX, panelY, panelW, panelH}, 1, 70, 145, 220, 95);

  DrawTopLeftMusicPill(dst, font, trackTitle, now_ms, hoveredMusicPill, outMusicPillHitPx);

  // Section header + PES dotted horizontal line
  const int hdrX = static_cast<int>(W * 0.075f);
  const int hdrY = static_cast<int>(H * 0.165f);
  DrawTextUTF8(dst, font, headerTitle, hdrX, hdrY, std::max(18, static_cast<int>(H * 0.036f)),
               {245, 250, 255, 255}, static_cast<int>(W * 0.72f), false, true);

  const int dotY = hdrY + static_cast<int>(H * 0.046f);
  for (int x = static_cast<int>(W * 0.045f); x < static_cast<int>(W * 0.94f); x += 10) {
    FillRectAlpha(dst, {x, dotY, 3, 3}, 210, 230, 250, 195);
  }

  const int maxVisibleRows = std::min<int>(static_cast<int>(rows.size()), 11);
  const float startYPct = 23.8f;
  const float stepYPct = (rows.size() > 8) ? 5.3f : 6.1f;
  const int fontPx = std::max(15, static_cast<int>(H * ((rows.size() > 8) ? 0.026f : 0.030f)));
  const int rowLeftX = static_cast<int>(W * 0.095f);
  const int valCenterX = static_cast<int>(W * 0.72f);
  const int barX = static_cast<int>(W * 0.56f);
  const int barW = static_cast<int>(W * 0.31f);

  for (int i = 0; i < maxVisibleRows; ++i) {
    const auto& r = rows[i];
    const float ryPct = startYPct + i * stepYPct;
    const int ry = static_cast<int>(H * ryPct / 100.0f);
    const int rh = static_cast<int>(H * ((rows.size() > 8) ? 0.046f : 0.052f));
    const bool active = (i == selectedRow);
    const bool hovered = (i == hoveredRow);

    if (active) {
      // Glowing cyan PES highlight ribbon + dotted bottom accent
      const int gw = static_cast<int>(W * 0.84f);
      const int gx = static_cast<int>(W * 0.065f);
      for (int dy = 0; dy < rh; ++dy) {
        const float yd = std::fabs((static_cast<float>(dy) / std::max(1, rh - 1)) * 2.0f - 1.0f);
        const float ya = std::clamp(1.0f - std::pow(yd, 1.45f), 0.0f, 1.0f);
        FillRectAlpha(dst, {gx, ry + dy, gw, 1}, 35, 165, 245, static_cast<Uint8>(115.0f * ya));
      }
      for (int dx = gx + 12; dx < gx + gw - 12; dx += 12) {
        FillRectAlpha(dst, {dx, ry + rh - 3, 4, 3}, 160, 242, 255, 240);
      }
      // White selection triangle indicator on left
      const int th = std::max(6, rh / 4);
      const int cy = ry + rh / 2;
      for (int d = 0; d <= th * 2; ++d) {
        const int span = (d * th) / std::max(1, th * 2);
        FillRectAlpha(dst, {rowLeftX - 8 - d, cy - span, 1, std::max(1, span * 2)}, 250, 254, 255,
                      250);
      }
    } else if (hovered) {
      FillRectAlpha(dst, {rowLeftX - 10, ry, static_cast<int>(W * 0.80f), rh - 3}, 30, 96, 165,
                    85);
    }

    const SDL_Color labelCol =
        !r.enabled ? SDL_Color{125, 138, 155, 195}
                   : (active ? SDL_Color{255, 255, 255, 255} : SDL_Color{226, 236, 248, 235});
    DrawTextUTF8(dst, font, r.label, rowLeftX + 6, ry + 4, fontPx, labelCol,
                 static_cast<int>(W * 0.44f), false, true);

    if (r.segmentedTotal > 0) {
      // Draw PES 2013 12-tick diagonal/segmented level gauge
      const int segs = r.segmentedTotal;
      const int segGap = 4;
      const int segW = std::max(6, (barW - segGap * (segs - 1)) / segs);
      const int sy = ry + rh / 2 + 1;
      for (int s = 0; s < segs; ++s) {
        const bool filled = (s < r.segmentedLevel);
        const SDL_Color sc = filled
                                 ? (active ? SDL_Color{120, 235, 255, 250} : SDL_Color{228, 236, 246, 235})
                                 : SDL_Color{55, 70, 92, 170};
        FillRectAlpha(dst, {barX + s * (segW + segGap), sy - 3, segW, 5}, sc.r, sc.g, sc.b, sc.a);
      }
    } else if (!r.valueText.empty()) {
      DrawTextUTF8(dst, font, r.valueText, valCenterX, ry + 4, fontPx, labelCol,
                   static_cast<int>(W * 0.28f), true, true);
      if (active && r.hasChevrons) {
        DrawTextUTF8(dst, font, "<", barX - 8, ry + 4, fontPx, {120, 232, 255, 255}, 30, true, true);
        DrawTextUTF8(dst, font, ">", barX + barW + 8, ry + 4, fontPx, {120, 232, 255, 255}, 30, true,
                     true);
      }
    }

    // Yellow PES 2013 tooltip ribbon under the focused option (exact match to Screenshots 1,3,4)
    if (active && !r.tooltip.empty()) {
      const int tipY = ry + rh + 1;
      const int tipH = std::max(20, static_cast<int>(H * 0.030f));
      const int tipX = static_cast<int>(W * 0.135f);
      const int tipW = static_cast<int>(W * 0.50f);
      FillRectAlpha(dst, {tipX, tipY, tipW, tipH}, 244, 234, 152, 245);
      DrawRectBorder(dst, {tipX, tipY, tipW, tipH}, 1, 210, 190, 90, 255);
      DrawCircleFilled(dst, tipX + 12, tipY + tipH / 2, std::max(6, tipH / 3), {42, 92, 165, 255});
      DrawTextUTF8(dst, font, "i", tipX + 12, tipY + 2, std::max(11, tipH - 6),
                   {255, 255, 255, 255}, 18, true, false);
      DrawTextUTF8(dst, font, r.tooltip, tipX + 26, tipY + 3, std::max(12, tipH - 7),
                   {18, 22, 28, 255}, tipW - 34, false, false);
    }

    outRowHits.push_back({6.5f, ryPct, 84.0f, stepYPct, i});
  }

  // Bottom PES legend: (A) Onayla   (B) Geri
  const int legY = static_cast<int>(H * 0.945f);
  const int legR = std::max(8, static_cast<int>(H * 0.015f));
  const int legTxtH = std::max(12, static_cast<int>(H * 0.024f));
  if (!footerConfirm.empty()) {
    const int ax = static_cast<int>(W * 0.14f);
    DrawCircleFilled(dst, ax, legY, legR, {62, 198, 72, 255});
    DrawTextUTF8(dst, font, "A", ax, legY - legR + 1, legR * 2 - 3, {255, 255, 255, 255}, legR * 2,
                 true, true);
    DrawTextUTF8(dst, font, footerConfirm, ax + legR + 7, legY - legTxtH / 2, legTxtH,
                 {236, 242, 250, 255}, 140, false, true);
  }
  if (!footerBack.empty()) {
    const int bx = static_cast<int>(W * (footerConfirm.empty() ? 0.14f : 0.25f));
    DrawCircleFilled(dst, bx, legY, legR, {228, 58, 58, 255});
    DrawTextUTF8(dst, font, "B", bx, legY - legR + 1, legR * 2 - 3, {255, 255, 255, 255}, legR * 2,
                 true, true);
    DrawTextUTF8(dst, font, footerBack, bx + legR + 7, legY - legTxtH / 2, legTxtH,
                 {236, 242, 250, 255}, 140, false, true);
  }
}

bool PollGui2Buttons(Gui2View* root, Gui2WindowManager* wm, ButtonMouseState& state) {
  if (!root || !wm || !root->IsVisible()) {
    return false;
  }

  // Advance edge detection even when modal input capture widgets have focus.
  const MouseState mouse = PollMouse(wm, state.prevLeftDown);

  Gui2View* curFocus = wm->GetFocus();
  if (dynamic_cast<Gui2CaptureKey*>(curFocus) || dynamic_cast<Gui2CaptureJoy*>(curFocus)) {
    return false;
  }
  if (!mouse.inBounds) {
    return false;
  }

  const bool moved = (state.prevX >= 0.0f) &&
                     (std::fabs(mouse.x - state.prevX) > 0.15f ||
                      std::fabs(mouse.y - state.prevY) > 0.15f);
  state.prevX = mouse.x;
  state.prevY = mouse.y;

  struct Candidate {
    Gui2Button* btn;
    int priority;
    int order;
  };
  std::vector<Candidate> candidates;
  int orderCounter = 0;

  std::function<void(Gui2View*, bool)> collect = [&](Gui2View* view, bool inOverlay) {
    if (!view || !view->IsVisible()) {
      return;
    }
    const bool overlayHere = inOverlay || view->IsOverlay();
    if (auto* btn = dynamic_cast<Gui2Button*>(view)) {
      if (btn->IsSelectable() && btn->IsActive()) {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
        btn->GetDerivedPosition(x, y);
        btn->GetSize(w, h);
        if (HitRect(mouse, x, y, w, h)) {
          candidates.push_back(
              {btn, btn->GetZPriority() + (overlayHere ? 10000 : 0), orderCounter++});
        }
      }
    }
    for (Gui2View* child : view->GetChildren()) {
      collect(child, overlayHere);
    }
  };
  collect(root, root->IsOverlay());

  if (candidates.empty()) {
    return false;
  }

  auto best = std::max_element(candidates.begin(), candidates.end(),
                               [](const Candidate& a, const Candidate& b) {
                                 if (a.priority != b.priority)
                                   return a.priority < b.priority;
                                 return a.order < b.order;
                               });
  Gui2Button* hitBtn = best->btn;
  if (!hitBtn) {
    return false;
  }

  if ((moved || mouse.clicked) && !hitBtn->IsFocussed()) {
    hitBtn->SetFocus();
  }
  if (mouse.clicked) {
    WindowingEvent activateEvent;
    activateEvent.SetActivate();
    hitBtn->ProcessWindowingEvent(&activateEvent);
    return true;
  }
  return false;
}

std::string FormatDisplayModeCaption(bool fullscreen) {
  const std::string label = TR("graphics_display_mode");
  const std::string fs = TR("graphics_fullscreen");
  const std::string win = TR("graphics_windowed");
  return fullscreen ? (label + ": [" + fs + "] / " + win)
                    : (label + ": " + fs + " / [" + win + "]");
}

void ApplyLiveDisplaySettings(int width, int height, bool fullscreen, bool vsync) {
  int targetW = width;
  int targetH = height;
  if (targetW <= 0 || targetH <= 0) {
    targetW = GetConfiguration()->GetInt("context_x", 0);
    targetH = GetConfiguration()->GetInt("context_y", 0);
  }
  if ((targetW <= 0 || targetH <= 0) && GetScene2D()) {
    int bpp = 32;
    GetScene2D()->GetContextSize(targetW, targetH, bpp);
  }

  if (GetGraphicsSystem() && GetGraphicsSystem()->GetRenderer3D()) {
    boost::intrusive_ptr<Renderer3DMessage_ApplyDisplaySettings> msg(
        new Renderer3DMessage_ApplyDisplaySettings(targetW, targetH, fullscreen, vsync));
    GetGraphicsSystem()->GetRenderer3D()->messageQueue.PushMessage(msg, true);
    msg->Wait();
  }
}

void ApplyOnlineRoomMatchSettings(const online::OnlineRoom& room, bool applyControllers) {
  if (room.roomId.empty()) {
    return;
  }
  if (auto menuTask = GetMenuTask()) {
    menuTask->ClearPreMatchTeamData();
    if (room.hostTeamId > 0 && room.guestTeamId > 0) {
      menuTask->SetTeamIDs(std::to_string(room.hostTeamId), std::to_string(room.guestTeamId));
    }
    menuTask->SetTeamKitNum(0, std::clamp(room.homeKit, 1, 3));
    menuTask->SetTeamKitNum(1, std::clamp(room.awayKit, 0, 3));

    if (applyControllers) {
      const auto& ctrls = GetControllers();
      std::vector<SideSelection> setup;
      const int mySide = online::OnlineSession::GetInstance().GetLocalSideSelection();
      const int chosenIdx = online::OnlineSession::GetInstance().GetLocalControllerIndex();
      for (int i = 0; i < static_cast<int>(ctrls.size()); ++i) {
        SideSelection ss;
        ss.controllerID = i;
        ss.side = (i == chosenIdx && (mySide == -1 || mySide == 1)) ? mySide : 0;
        setup.push_back(ss);
      }
      if (!setup.empty() && mySide == 0) {
        setup[0].side = 0;
      } else if (!setup.empty() &&
                 std::none_of(setup.begin(), setup.end(),
                              [](const SideSelection& s) { return s.side != 0; })) {
        setup[0].side = (mySide == 1) ? 1 : -1;
      }
      menuTask->SetControllerSetup(setup);
    }
  }
  if (Properties* cfg = GetConfiguration()) {
    cfg->Set("match_duration_minutes",
             std::clamp(static_cast<float>(room.matchDurationTenths) / 10.0f, 3.0f, 30.0f));
    cfg->Set("match_difficulty",
             std::clamp(static_cast<float>(room.matchDifficultyTenths) / 100.0f, 0.0f, 1.0f));
    cfg->SetInt("match_stadium", std::clamp(room.matchStadium, 0, 17));
    cfg->SetInt("match_ball", std::clamp(room.matchBall, 0, 4));
    cfg->SetInt("match_timeofday", std::clamp(room.matchTimeOfDay, 0, 2));
    cfg->SetInt("match_weather", std::clamp(room.matchWeather, 0, 2));
    if (!room.roomKey.empty()) {
      cfg->Set("online_last_room_key", room.roomKey);
    }
    cfg->SaveFile(GetConfigFilename());
  }
}

}  // namespace pes13
}  // namespace blunted
