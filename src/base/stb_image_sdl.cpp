#include "stb_image_sdl.hpp"

#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

#include <cstring>
#include <mutex>

namespace blunted {

namespace {

std::mutex g_stbErrMutex;
std::string g_lastStbError;

void SetLastStbError(const std::string& err) {
  std::lock_guard<std::mutex> lock(g_stbErrMutex);
  g_lastStbError = err;
}

}  // namespace

std::string GetStbImageError() {
  std::lock_guard<std::mutex> lock(g_stbErrMutex);
  return g_lastStbError;
}

SDL_Surface* LoadImageSurfaceSTB(const std::string& filename, bool* outHasAlpha) {
  int w = 0, h = 0, origChannels = 0;
  stbi_uc* pixels = stbi_load(filename.c_str(), &w, &h, &origChannels, 4);
  if (!pixels || w <= 0 || h <= 0) {
    const char* reason = stbi_failure_reason();
    SetLastStbError(reason ? reason : "Failed to decode image");
    if (pixels) {
      stbi_image_free(pixels);
    }
    return nullptr;
  }

  SDL_Surface* surf = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_RGBA32);
  if (!surf) {
    SetLastStbError(SDL_GetError());
    stbi_image_free(pixels);
    return nullptr;
  }

  if (SDL_LockSurface(surf)) {
    const size_t rowBytes = static_cast<size_t>(w) * 4u;
    for (int y = 0; y < h; ++y) {
      std::memcpy(static_cast<uint8_t*>(surf->pixels) + static_cast<size_t>(y) * surf->pitch,
                  pixels + static_cast<size_t>(y) * rowBytes, rowBytes);
    }
    SDL_UnlockSurface(surf);
  }
  stbi_image_free(pixels);

  SDL_SetSurfaceBlendMode(surf, SDL_BLENDMODE_BLEND);
  if (outHasAlpha) {
    *outHasAlpha = (origChannels == 2 || origChannels == 4);
  }
  return surf;
}

bool SaveSurfacePngSTB(SDL_Surface* surface, const std::string& filename) {
  if (!surface || surface->w <= 0 || surface->h <= 0 || filename.empty()) {
    SetLastStbError("Invalid surface or filename");
    return false;
  }

  SDL_Surface* converted = nullptr;
  SDL_Surface* src = surface;
  if (surface->format != SDL_PIXELFORMAT_RGBA32 && surface->format != SDL_PIXELFORMAT_RGB24) {
    converted = SDL_ConvertSurface(surface, SDL_PIXELFORMAT_RGBA32);
    if (!converted) {
      SetLastStbError(SDL_GetError());
      return false;
    }
    src = converted;
  }

  const int comp = (src->format == SDL_PIXELFORMAT_RGB24) ? 3 : 4;
  if (!SDL_LockSurface(src)) {
    if (converted) {
      SDL_DestroySurface(converted);
    }
    SetLastStbError(SDL_GetError());
    return false;
  }
  const int ok =
      stbi_write_png(filename.c_str(), src->w, src->h, comp, src->pixels, src->pitch);
  SDL_UnlockSurface(src);
  if (converted) {
    SDL_DestroySurface(converted);
  }
  if (!ok) {
    SetLastStbError("stbi_write_png failed");
    return false;
  }
  return true;
}

}  // namespace blunted
