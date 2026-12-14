#ifndef _HPP_BASE_STB_IMAGE_SDL
#define _HPP_BASE_STB_IMAGE_SDL

#include <SDL3/SDL.h>

#include <string>

namespace blunted {

SDL_Surface* LoadImageSurfaceSTB(const std::string& filename, bool* outHasAlpha = nullptr);
bool SaveSurfacePngSTB(SDL_Surface* surface, const std::string& filename);
std::string GetStbImageError();

}  // namespace blunted

#endif
