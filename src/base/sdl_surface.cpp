#include "sdl_surface.hpp"

#include <algorithm>
#include <cstring>

#include "geometry/triangle.hpp"

namespace blunted {

SDL_Surface* CreateSDLSurface(int width, int height) {
  return SDL_CreateSurface(std::max(1, width), std::max(1, height), SDL_PIXELFORMAT_RGBA32);
}

SDL_Surface* zoomSurface(SDL_Surface* src, double zoomx, double zoomy, int smooth) {
  if (!src || src->w <= 0 || src->h <= 0) {
    return nullptr;
  }
  const int dstW = std::max(1, static_cast<int>(std::lround(static_cast<double>(src->w) * zoomx)));
  const int dstH = std::max(1, static_cast<int>(std::lround(static_cast<double>(src->h) * zoomy)));
  SDL_Surface* scaled =
      SDL_ScaleSurface(src, dstW, dstH, smooth ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
  if (scaled) {
    SDL_SetSurfaceBlendMode(scaled, SDL_BLENDMODE_BLEND);
  }
  return scaled;
}

void sdl_putpixel(SDL_Surface* surface, int x, int y, Uint32 pixel) {
  const int bpp = SDL_BYTESPERPIXEL(surface->format);
  Uint8* p = static_cast<Uint8*>(surface->pixels) + y * surface->pitch + x * bpp;

  switch (bpp) {
    case 1:
      *p = static_cast<Uint8>(pixel);
      break;
    case 2:
      *reinterpret_cast<Uint16*>(p) = static_cast<Uint16>(pixel);
      break;
    case 3:
      if (SDL_BYTEORDER == SDL_BIG_ENDIAN) {
        p[0] = (pixel >> 16) & 0xff;
        p[1] = (pixel >> 8) & 0xff;
        p[2] = pixel & 0xff;
      } else {
        p[0] = pixel & 0xff;
        p[1] = (pixel >> 8) & 0xff;
        p[2] = (pixel >> 16) & 0xff;
      }
      break;
    case 4:
      *reinterpret_cast<Uint32*>(p) = pixel;
      break;
  }
}

Uint32 sdl_getpixel(const SDL_Surface* surface, int x, int y) {
  const int bpp = SDL_BYTESPERPIXEL(surface->format);
  const Uint8* p = static_cast<const Uint8*>(surface->pixels) + y * surface->pitch + x * bpp;

  switch (bpp) {
    case 1:
      return *p;
    case 2:
      return *reinterpret_cast<const Uint16*>(p);
    case 3:
      if (SDL_BYTEORDER == SDL_BIG_ENDIAN)
        return (p[0] << 16) | (p[1] << 8) | p[2];
      else
        return p[0] | (p[1] << 8) | (p[2] << 16);
    case 4:
      return *reinterpret_cast<const Uint32*>(p);
    default:
      return 0;
  }
}

void sdl_line(SDL_Surface*, int, int, int, int, Uint32) {}

void sdl_triangle_filled(SDL_Surface*, const Triangle&, Uint8, Uint8, Uint8) {}

void sdl_rectangle_filled(SDL_Surface* surface, int x, int y, int width, int height, Uint32 color) {
  SDL_Rect rect{x, y, width, height};
  SDL_FillSurfaceRect(surface, &rect, color);
}

void sdl_alphablit(SDL_Surface* src, SDL_Rect* srcrect, SDL_Surface* dst, SDL_Rect* dstrect) {
  SDL_LockSurface(src);
  SDL_LockSurface(dst);

  SDL_Rect srect = srcrect ? *srcrect : SDL_Rect{0, 0, src->w, src->h};
  SDL_Rect drect = dstrect ? *dstrect : SDL_Rect{0, 0, dst->w, dst->h};

  const int srcBpp = SDL_BYTESPERPIXEL(src->format);
  const int dstBpp = SDL_BYTESPERPIXEL(dst->format);
  const int maxY = std::min(srect.h, drect.h);
  const int maxX = std::min(srect.w, drect.w);

  for (int y = 0; y < maxY; y++) {
    for (int x = 0; x < maxX; x++) {
      const Uint8* psrc = static_cast<const Uint8*>(src->pixels) +
                          (y + srect.y) * src->pitch + (x + srect.x) * srcBpp;
      Uint8* pdst =
          static_cast<Uint8*>(dst->pixels) + (y + drect.y) * dst->pitch + (x + drect.x) * dstBpp;

      const float srcOpacity = psrc[3] / 255.0f;
      const float inv = 1.0f - srcOpacity;
      pdst[0] = static_cast<Uint8>(psrc[0] * srcOpacity + pdst[0] * inv);
      pdst[1] = static_cast<Uint8>(psrc[1] * srcOpacity + pdst[1] * inv);
      pdst[2] = static_cast<Uint8>(psrc[2] * srcOpacity + pdst[2] * inv);
      pdst[3] = static_cast<Uint8>(psrc[3] * srcOpacity + pdst[3] * inv);
    }
  }

  SDL_UnlockSurface(src);
  SDL_UnlockSurface(dst);
}

void sdl_flipsurface(SDL_Surface* surface) {
  if (!surface || surface->h <= 1) {
    return;
  }
  SDL_Surface* result = SDL_CreateSurface(surface->w, surface->h, surface->format);
  if (!result) {
    return;
  }

  Uint8* pixels = static_cast<Uint8*>(surface->pixels);
  Uint8* rpixels = static_cast<Uint8*>(result->pixels);
  const Uint32 pitch = static_cast<Uint32>(surface->pitch);
  const Uint32 pxlength = pitch * static_cast<Uint32>(surface->h);

  for (int line = 0; line < surface->h; ++line) {
    const Uint32 pos = static_cast<Uint32>(line) * pitch;
    std::memcpy(&rpixels[pos], &pixels[pxlength - pos - pitch], pitch);
  }

  std::memcpy(&pixels[0], &rpixels[0], pxlength);
  SDL_DestroySurface(result);
}

void sdl_setsurfacealpha(SDL_Surface* surface, int alpha) {
  if (!surface) {
    return;
  }
  const int width = surface->w;
  const int height = surface->h;
  const int pitch = surface->pitch;
  const int bpp = SDL_BYTESPERPIXEL(surface->format);
  if (bpp < 4) {
    return;
  }

  SDL_LockSurface(surface);
  const float factor = std::clamp(alpha, 0, 255) / 255.0f;
  for (int h = 0; h < height; h++) {
    for (int w = 0; w < width; w++) {
      Uint8* p = static_cast<Uint8*>(surface->pixels) + h * pitch + w * bpp;
      p[3] = static_cast<Uint8>(std::clamp(static_cast<int>(std::lround(p[3] * factor)), 0, 255));
    }
  }
  SDL_UnlockSurface(surface);
}

}  // namespace blunted
