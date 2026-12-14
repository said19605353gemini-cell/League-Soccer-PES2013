#include "surface.hpp"

#include <cmath>
#include <utility>

#include "base/log.hpp"

namespace blunted {

Surface::Surface() : surface(0) {}

Surface::~Surface() {
  ClearMipChain();
  if (surface) {
    SDL_DestroySurface(surface);
    surface = 0;
  }
}

Surface::Surface(const Surface& src)
    : surface(nullptr), mipChain(src.mipChain), mipChainAlpha(src.mipChainAlpha) {
  if (src.surface && src.surface->format != SDL_PIXELFORMAT_UNKNOWN) {
    this->surface = SDL_ConvertSurface(src.surface, src.surface->format);
    assert(this->surface);
  }
}

SDL_Surface* Surface::GetData() {
  return surface;
}

void Surface::SetData(SDL_Surface* surface) {
  ClearMipChain();
  if (this->surface)
    SDL_DestroySurface(this->surface);
  this->surface = surface;
}

void Surface::SetMipChain(std::vector<MipLevel> mips, bool hasAlpha) {
  mipChain = std::move(mips);
  mipChainAlpha = hasAlpha;
}

void Surface::ClearMipChain() {
  mipChain.clear();
  mipChain.shrink_to_fit();
  mipChainAlpha = false;
}

void Surface::Resize(int x, int y) {
  if (!this->surface || this->surface->w <= 0 || this->surface->h <= 0)
    return;
  bool buggyZoomSurface = true;

  int xcur = this->surface->w;
  int ycur = this->surface->h;
  double xfac = x / (xcur * 1.0);
  double yfac = y / (ycur * 1.0);
  if (yfac == 0)
    yfac = xfac;
  if (xfac == 0)
    xfac = yfac;
  if (xfac == 0 || yfac == 0)
    return;
  SDL_Surface* newSurf = zoomSurface(this->surface, xfac, yfac, SMOOTHING_ON);
  if (!newSurf)
    return;
  ClearMipChain();
  SDL_DestroySurface(this->surface);
  if (buggyZoomSurface) {
    this->surface = SDL_ConvertSurface(newSurf, newSurf->format);
    SDL_DestroySurface(newSurf);
  } else {
    this->surface = newSurf;
  }
}

void Surface::GetSize(int& x, int& y) {
  if (!this->surface) {
    x = 0;
    y = 0;
    return;
  }
  x = this->surface->w;
  y = this->surface->h;
}

void Surface::SetAlpha(float alpha) {
  if (!this->surface)
    return;
  sdl_setsurfacealpha(this->surface, int(round(alpha * 255)));
}

}  // namespace blunted
