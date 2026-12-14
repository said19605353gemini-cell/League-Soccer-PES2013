#include "stb_ttf.hpp"

#define STB_TRUETYPE_IMPLEMENTATION
#include <stb_truetype.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <mutex>
#include <string>
#include <vector>

namespace {

std::mutex g_ttfErrMutex;
std::string g_ttfError;

void SetTtfError(const std::string& msg) {
  std::lock_guard<std::mutex> lock(g_ttfErrMutex);
  g_ttfError = msg;
}

uint32_t NextUtf8Codepoint(const char*& p) {
  const unsigned char c0 = static_cast<unsigned char>(*p);
  if (c0 == 0) {
    return 0;
  }
  ++p;
  if (c0 < 0x80) {
    return c0;
  }
  if ((c0 & 0xE0) == 0xC0) {
    const unsigned char c1 = static_cast<unsigned char>(p[0]);
    if ((c1 & 0xC0) == 0x80) {
      ++p;
      return ((c0 & 0x1Fu) << 6) | (c1 & 0x3Fu);
    }
    return '?';
  }
  if ((c0 & 0xF0) == 0xE0) {
    const unsigned char c1 = static_cast<unsigned char>(p[0]);
    const unsigned char c2 = c1 ? static_cast<unsigned char>(p[1]) : 0;
    if ((c1 & 0xC0) == 0x80 && (c2 & 0xC0) == 0x80) {
      p += 2;
      return ((c0 & 0x0Fu) << 12) | ((c1 & 0x3Fu) << 6) | (c2 & 0x3Fu);
    }
    return '?';
  }
  if ((c0 & 0xF8) == 0xF0) {
    const unsigned char c1 = static_cast<unsigned char>(p[0]);
    const unsigned char c2 = c1 ? static_cast<unsigned char>(p[1]) : 0;
    const unsigned char c3 = c2 ? static_cast<unsigned char>(p[2]) : 0;
    if ((c1 & 0xC0) == 0x80 && (c2 & 0xC0) == 0x80 && (c3 & 0xC0) == 0x80) {
      p += 3;
      return ((c0 & 0x07u) << 18) | ((c1 & 0x3Fu) << 12) | ((c2 & 0x3Fu) << 6) | (c3 & 0x3Fu);
    }
    return '?';
  }
  return '?';
}

std::vector<uint32_t> DecodeUtf8(const char* text) {
  std::vector<uint32_t> cps;
  if (!text) {
    return cps;
  }
  const char* p = text;
  while (*p != '\0') {
    const uint32_t cp = NextUtf8Codepoint(p);
    if (cp != 0) {
      cps.push_back(cp);
    }
  }
  return cps;
}

void MeasureString(const TTF_Font* font, const std::vector<uint32_t>& cps, int& outW, int& outH,
                   int& outBaselineY) {
  const int outline = std::max(0, font->outline);
  const int boldExtra = (font->style & TTF_STYLE_BOLD) ? 1 : 0;
  const float ascPx = font->ascent * font->scale;
  const float descPx = font->descent * font->scale;
  const int baseHeight = std::max(1, static_cast<int>(std::ceil(ascPx - descPx)));

  float penX = 0.0f;
  int minX = 0;
  int maxX = 0;
  int minY = 0;
  int maxY = baseHeight;

  for (size_t i = 0; i < cps.size(); ++i) {
    const int cp = static_cast<int>(cps[i]);
    if (i > 0) {
      penX += stbtt_GetCodepointKernAdvance(&font->info, static_cast<int>(cps[i - 1]), cp) *
              font->scale;
    }
    int adv = 0, lsb = 0;
    stbtt_GetCodepointHMetrics(&font->info, cp, &adv, &lsb);

    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    stbtt_GetCodepointBitmapBox(&font->info, cp, font->scale, font->scale, &x0, &y0, &x1, &y1);
    const int gx0 = static_cast<int>(std::floor(penX)) + x0;
    const int gx1 = static_cast<int>(std::floor(penX)) + x1 + boldExtra;
    const int baseline = static_cast<int>(std::ceil(ascPx));
    minX = std::min(minX, gx0);
    maxX = std::max(maxX, gx1);
    minY = std::min(minY, baseline + y0);
    maxY = std::max(maxY, baseline + y1);

    penX += adv * font->scale + static_cast<float>(boldExtra);
    maxX = std::max(maxX, static_cast<int>(std::ceil(penX)));
  }

  outW = std::max(1, (maxX - minX) + outline * 2 + 2);
  outH = std::max(1, (maxY - minY) + outline * 2);
  outBaselineY = static_cast<int>(std::ceil(ascPx)) - minY + outline;
}

}  // namespace

int TTF_Init() {
  return 0;
}

void TTF_Quit() {}

const char* TTF_GetError() {
  std::lock_guard<std::mutex> lock(g_ttfErrMutex);
  return g_ttfError.c_str();
}

TTF_Font* TTF_OpenFont(const char* file, int ptsize) {
  if (!file || ptsize <= 0) {
    SetTtfError("Invalid font file path or point size");
    return nullptr;
  }
  std::ifstream in(file, std::ios::binary | std::ios::ate);
  if (!in.is_open()) {
    SetTtfError(std::string("Failed to open font: ") + file);
    return nullptr;
  }
  const std::streamoff size = in.tellg();
  if (size <= 0) {
    SetTtfError(std::string("Empty font file: ") + file);
    return nullptr;
  }
  in.seekg(0, std::ios::beg);

  auto* font = new TTF_Font();
  font->fontData.resize(static_cast<size_t>(size));
  if (!in.read(reinterpret_cast<char*>(font->fontData.data()), size)) {
    delete font;
    SetTtfError(std::string("Failed to read font file: ") + file);
    return nullptr;
  }

  const int offset = stbtt_GetFontOffsetForIndex(font->fontData.data(), 0);
  if (offset < 0 || !stbtt_InitFont(&font->info, font->fontData.data(), offset)) {
    delete font;
    SetTtfError(std::string("Unsupported or invalid TrueType font: ") + file);
    return nullptr;
  }

  font->pixelHeight = ptsize;
  font->scale = stbtt_ScaleForPixelHeight(&font->info, static_cast<float>(ptsize));
  stbtt_GetFontVMetrics(&font->info, &font->ascent, &font->descent, &font->lineGap);
  font->valid = true;
  return font;
}

void TTF_CloseFont(TTF_Font* font) {
  delete font;
}

void TTF_SetFontStyle(TTF_Font* font, int style) {
  if (font) {
    font->style = style;
  }
}

void TTF_SetFontOutline(TTF_Font* font, int outline) {
  if (font) {
    font->outline = std::max(0, outline);
  }
}

int TTF_GetFontOutline(const TTF_Font* font) {
  return font ? font->outline : 0;
}

int TTF_SizeUTF8(TTF_Font* font, const char* text, int* w, int* h) {
  if (!font || !font->valid) {
    if (w) *w = 0;
    if (h) *h = 0;
    return -1;
  }
  const std::vector<uint32_t> cps = DecodeUtf8(text);
  int tw = 0, th = 0, baseline = 0;
  MeasureString(font, cps, tw, th, baseline);
  if (w) *w = tw;
  if (h) *h = th;
  return 0;
}

SDL_Surface* TTF_RenderUTF8_Blended(TTF_Font* font, const char* text, SDL_Color fg) {
  if (!font || !font->valid || !text || text[0] == '\0') {
    return nullptr;
  }

  const std::vector<uint32_t> cps = DecodeUtf8(text);
  if (cps.empty()) {
    return nullptr;
  }

  int w = 0, h = 0, baselineY = 0;
  MeasureString(font, cps, w, h, baselineY);

  const int outline = std::max(0, font->outline);
  const int boldExtra = (font->style & TTF_STYLE_BOLD) ? 1 : 0;

  std::vector<uint8_t> alphaBuf(static_cast<size_t>(w) * static_cast<size_t>(h), 0);

  float penX = static_cast<float>(outline + 1);
  for (size_t i = 0; i < cps.size(); ++i) {
    const int cp = static_cast<int>(cps[i]);
    if (i > 0) {
      penX += stbtt_GetCodepointKernAdvance(&font->info, static_cast<int>(cps[i - 1]), cp) *
              font->scale;
    }

    int adv = 0, lsb = 0;
    stbtt_GetCodepointHMetrics(&font->info, cp, &adv, &lsb);

    int gw = 0, gh = 0, xoff = 0, yoff = 0;
    uint8_t* glyphBmp =
        stbtt_GetCodepointBitmap(&font->info, font->scale, font->scale, cp, &gw, &gh, &xoff, &yoff);

    if (glyphBmp && gw > 0 && gh > 0) {
      const int drawX = static_cast<int>(std::floor(penX)) + xoff;
      const int drawY = baselineY + yoff;
      for (int gy = 0; gy < gh; ++gy) {
        const int dy = drawY + gy;
        if (dy < 0 || dy >= h) continue;
        for (int gx = 0; gx < gw; ++gx) {
          const uint8_t val = glyphBmp[gy * gw + gx];
          if (val == 0) continue;
          const int dx = drawX + gx;
          if (dx >= 0 && dx < w) {
            uint8_t& dstA = alphaBuf[static_cast<size_t>(dy) * w + dx];
            dstA = std::max(dstA, val);
          }
          if (boldExtra > 0 && dx + 1 >= 0 && dx + 1 < w) {
            uint8_t& dstA2 = alphaBuf[static_cast<size_t>(dy) * w + (dx + 1)];
            dstA2 = std::max(dstA2, val);
          }
        }
      }
    }
    if (glyphBmp) {
      stbtt_FreeBitmap(glyphBmp, nullptr);
    }

    penX += adv * font->scale + static_cast<float>(boldExtra);
  }

  if (outline > 0) {
    std::vector<uint8_t> dilated(alphaBuf.size(), 0);
    const int r2 = outline * outline;
    for (int y = 0; y < h; ++y) {
      for (int x = 0; x < w; ++x) {
        const uint8_t srcA = alphaBuf[static_cast<size_t>(y) * w + x];
        if (srcA == 0) continue;
        for (int oy = -outline; oy <= outline; ++oy) {
          const int ny = y + oy;
          if (ny < 0 || ny >= h) continue;
          for (int ox = -outline; ox <= outline; ++ox) {
            if (ox * ox + oy * oy > r2) continue;
            const int nx = x + ox;
            if (nx < 0 || nx >= w) continue;
            uint8_t& dstA = dilated[static_cast<size_t>(ny) * w + nx];
            dstA = std::max(dstA, srcA);
          }
        }
      }
    }
    alphaBuf.swap(dilated);
  }

  SDL_Surface* surf = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_RGBA32);
  if (!surf) {
    SetTtfError(SDL_GetError());
    return nullptr;
  }

  if (SDL_LockSurface(surf)) {
    for (int y = 0; y < h; ++y) {
      uint8_t* row = static_cast<uint8_t*>(surf->pixels) + static_cast<size_t>(y) * surf->pitch;
      for (int x = 0; x < w; ++x) {
        const uint8_t cov = alphaBuf[static_cast<size_t>(y) * w + x];
        const uint8_t effAlpha = (fg.a == 0) ? 255 : fg.a;
        const uint8_t outA = static_cast<uint8_t>((static_cast<int>(cov) * effAlpha) / 255);
        row[x * 4 + 0] = fg.r;
        row[x * 4 + 1] = fg.g;
        row[x * 4 + 2] = fg.b;
        row[x * 4 + 3] = outA;
      }
    }
    SDL_UnlockSurface(surf);
  }

  SDL_SetSurfaceBlendMode(surf, SDL_BLENDMODE_BLEND);
  return surf;
}

SDL_Surface* TTF_RenderText_Blended(TTF_Font* font, const char* text, SDL_Color fg) {
  return TTF_RenderUTF8_Blended(font, text, fg);
}

SDL_Surface* TTF_RenderText_Solid(TTF_Font* font, const char* text, SDL_Color fg) {
  return TTF_RenderUTF8_Blended(font, text, fg);
}
