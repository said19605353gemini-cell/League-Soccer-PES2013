#ifndef _HPP_LOADERS_KTX2LOADER
#define _HPP_LOADERS_KTX2LOADER

#include <SDL2/SDL.h>

#include <string>
#include <vector>

#include "scene/resources/surface.hpp"

namespace blunted {

// Resolves image paths preferring pre-built .ktx2 files when available (both when explicitly
// named .ktx2 and when legacy .png/.jpg/.bmp asset names are requested).
std::string ResolveImagePathWithKtx2(const std::string& path);

// Returns true if `filename` exists and begins with the 12-byte Khronos KTX 2.0 identifier.
bool IsKtx2File(const std::string& filename);

// Decodes a Khronos KTX 2.0 texture (supercompression 0=none or 3=zlib, RGB8/RGBA8/SRGB8/SRGBA8).
// Populates `outBaseSurface` with mip level 0. If `includeMipChain` is true and the file
// contains multiple mip levels, populates `outMipChain` with levels 1..levelCount-1.
bool LoadKtx2File(const std::string& filename, bool includeMipChain, SDL_Surface** outBaseSurface,
                  std::vector<Surface::MipLevel>* outMipChain = nullptr,
                  bool* outHasAlpha = nullptr);

// Loads either a .ktx2 texture (resolved automatically from .png/.jpg/.bmp) or falls back to
// SDL_image for loose uncompressed/legacy files. Caller owns the returned SDL_Surface*.
SDL_Surface* LoadAnyImageSurface(const std::string& filename, bool includeMipChain = false,
                                 std::vector<Surface::MipLevel>* outMipChain = nullptr,
                                 bool* outHasAlpha = nullptr);

}  // namespace blunted

#endif
