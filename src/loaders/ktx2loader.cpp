#include "ktx2loader.hpp"

#include <miniz.h>
#ifdef GF_USE_BASISU
#include "basisu_transcoder.h"
#endif

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>

#include "base/log.hpp"
#include "base/stb_image_sdl.hpp"

namespace blunted {

namespace {

constexpr std::array<uint8_t, 12> kKtx2Magic = {
    0xAB, 0x4B, 0x54, 0x58, 0x20, 0x32, 0x30, 0xBB, 0x0D, 0x0A, 0x1A, 0x0A,
};

constexpr uint32_t kVkFormatR8G8B8Unorm = 23;
constexpr uint32_t kVkFormatR8G8B8Srgb = 29;
constexpr uint32_t kVkFormatR8G8B8A8Unorm = 37;
constexpr uint32_t kVkFormatR8G8B8A8Srgb = 43;

constexpr uint32_t kSupercompressionNone = 0;
constexpr uint32_t kSupercompressionZlib = 3;

uint32_t ReadU32LE(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

uint64_t ReadU64LE(const uint8_t* p) {
  return static_cast<uint64_t>(ReadU32LE(p)) |
         (static_cast<uint64_t>(ReadU32LE(p + 4)) << 32);
}

std::string LowerExt(const std::filesystem::path& p) {
  std::string ext = p.extension().string();
  std::transform(ext.begin(), ext.end(), ext.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return ext;
}

bool TryResolveCandidate(const std::filesystem::path& candidate, std::string& out) {
  std::error_code ec;
  if (std::filesystem::exists(candidate, ec)) {
    out = candidate.generic_string();
    return true;
  }
  const std::filesystem::path inData = std::filesystem::path("data") / candidate;
  if (std::filesystem::exists(inData, ec)) {
    out = inData.generic_string();
    return true;
  }
  return false;
}

bool DecodeMipPayload(const std::vector<uint8_t>& fileBytes, uint64_t offset, uint64_t byteLength,
                      uint64_t uncompressedLength, uint32_t scheme, size_t expectedBytes,
                      std::vector<uint8_t>& outPixels) {
  if (offset > fileBytes.size() || byteLength > fileBytes.size() - offset)
    return false;
  if (uncompressedLength != expectedBytes)
    return false;

  const uint8_t* src = fileBytes.data() + offset;
  if (scheme == kSupercompressionNone) {
    if (byteLength != expectedBytes)
      return false;
    outPixels.assign(src, src + expectedBytes);
    return true;
  }

  if (scheme == kSupercompressionZlib) {
    outPixels.resize(expectedBytes);
    uLongf destLen = static_cast<uLongf>(expectedBytes);
    const int zres = uncompress(outPixels.data(), &destLen, src, static_cast<uLong>(byteLength));
    if (zres != Z_OK || destLen != expectedBytes)
      return false;
    return true;
  }

  return false;
}

}  // namespace

std::string ResolveImagePathWithKtx2(const std::string& path) {
  if (path.empty())
    return {};

  const std::filesystem::path p(path);
  const std::string ext = LowerExt(p);

  // Prefer .ktx2 twin whenever an image file is requested.
  std::string out;
  if (ext == ".ktx2") {
    if (TryResolveCandidate(p, out))
      return out;
    return {};
  }

  if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".bmp") {
    std::filesystem::path ktxCandidate = p;
    ktxCandidate.replace_extension(".ktx2");
    if (TryResolveCandidate(ktxCandidate, out))
      return out;
  }

  if (TryResolveCandidate(p, out))
    return out;

  return {};
}

bool IsKtx2File(const std::string& filename) {
  if (filename.empty())
    return false;
  std::ifstream in(filename, std::ios::binary);
  if (!in.is_open())
    return false;
  std::array<uint8_t, 12> magic{};
  if (!in.read(reinterpret_cast<char*>(magic.data()), magic.size()))
    return false;
  return magic == kKtx2Magic;
}

bool LoadKtx2File(const std::string& filename, bool includeMipChain, SDL_Surface** outBaseSurface,
                  std::vector<Surface::MipLevel>* outMipChain, bool* outHasAlpha) {
  if (!outBaseSurface)
    return false;
  *outBaseSurface = nullptr;
  if (outMipChain)
    outMipChain->clear();

  std::ifstream in(filename, std::ios::binary | std::ios::ate);
  if (!in.is_open())
    return false;

  const std::streamoff fileSizeSigned = in.tellg();
  if (fileSizeSigned < 80)
    return false;
  const size_t fileSize = static_cast<size_t>(fileSizeSigned);
  in.seekg(0, std::ios::beg);

  std::vector<uint8_t> bytes(fileSize);
  if (!in.read(reinterpret_cast<char*>(bytes.data()), fileSize))
    return false;

  if (!std::equal(kKtx2Magic.begin(), kKtx2Magic.end(), bytes.begin()))
    return false;

  const uint32_t vkFormat = ReadU32LE(bytes.data() + 12);
  const uint32_t typeSize = ReadU32LE(bytes.data() + 16);
  const uint32_t pixelWidth = ReadU32LE(bytes.data() + 20);
  const uint32_t pixelHeight = ReadU32LE(bytes.data() + 24);
  const uint32_t faceCount = ReadU32LE(bytes.data() + 36);
  const uint32_t rawLevelCount = ReadU32LE(bytes.data() + 40);
  const uint32_t superScheme = ReadU32LE(bytes.data() + 44);

  if (typeSize != 1 || pixelWidth == 0 || pixelHeight == 0 || pixelWidth > 16384 ||
      pixelHeight > 16384 || faceCount != 1)
    return false;

  const uint32_t levelCount = std::max(1u, rawLevelCount);
  if (levelCount > 16)
    return false;

#ifdef GF_USE_BASISU
  if (vkFormat == 0 || superScheme == 2) {
    static std::once_flag initOnce;
    std::call_once(initOnce, []() { basist::basisu_transcoder_init(); });

    basist::ktx2_transcoder transcoder;
    if (!transcoder.init(bytes.data(), static_cast<uint32_t>(bytes.size())) ||
        !transcoder.start_transcoding()) {
      Log(e_Warning, "Ktx2Loader", "LoadKtx2File",
          "BasisU ktx2_transcoder failed to initialize " + filename);
      return false;
    }

    const uint32_t bWidth = transcoder.get_width();
    const uint32_t bHeight = transcoder.get_height();
    const uint32_t bLevels = std::max(1u, transcoder.get_levels());
    const uint32_t totalPx0 = bWidth * bHeight;
    std::vector<uint8_t> rgba0(static_cast<size_t>(totalPx0) * 4u);
    if (!transcoder.transcode_image_level(0, 0, 0, rgba0.data(), totalPx0,
                                          basist::transcoder_texture_format::cTFRGBA32)) {
      Log(e_Warning, "Ktx2Loader", "LoadKtx2File",
          "BasisU mip 0 transcoding failed for " + filename);
      return false;
    }

    SDL_Surface* surf =
        SDL_CreateSurface(static_cast<int>(bWidth), static_cast<int>(bHeight), SDL_PIXELFORMAT_RGBA32);
    if (!surf)
      return false;
    SDL_LockSurface(surf);
    const size_t srcRowBytes = static_cast<size_t>(bWidth) * 4u;
    for (uint32_t y = 0; y < bHeight; ++y) {
      std::memcpy(static_cast<uint8_t*>(surf->pixels) + static_cast<size_t>(y) * surf->pitch,
                  rgba0.data() + static_cast<size_t>(y) * srcRowBytes, srcRowBytes);
    }
    SDL_UnlockSurface(surf);

    if (includeMipChain && outMipChain && bLevels > 1) {
      outMipChain->reserve(bLevels - 1);
      for (uint32_t lvl = 1; lvl < bLevels; ++lvl) {
        const uint32_t mw = std::max(1u, bWidth >> lvl);
        const uint32_t mh = std::max(1u, bHeight >> lvl);
        const uint32_t totalPx = mw * mh;
        Surface::MipLevel mip;
        mip.width = static_cast<int>(mw);
        mip.height = static_cast<int>(mh);
        mip.pixels.resize(static_cast<size_t>(totalPx) * 4u);
        if (!transcoder.transcode_image_level(lvl, 0, 0, mip.pixels.data(), totalPx,
                                              basist::transcoder_texture_format::cTFRGBA32)) {
          outMipChain->clear();
          break;
        }
        outMipChain->push_back(std::move(mip));
      }
    }

    *outBaseSurface = surf;
    if (outHasAlpha)
      *outHasAlpha = (transcoder.get_has_alpha() != 0);
    return true;
  }
#endif

  int channels = 0;
  bool hasAlpha = false;
  if (vkFormat == kVkFormatR8G8B8Unorm || vkFormat == kVkFormatR8G8B8Srgb) {
    channels = 3;
    hasAlpha = false;
  } else if (vkFormat == kVkFormatR8G8B8A8Unorm || vkFormat == kVkFormatR8G8B8A8Srgb) {
    channels = 4;
    hasAlpha = true;
  } else {
    Log(e_Warning, "Ktx2Loader", "LoadKtx2File",
        "Unsupported KTX2 vkFormat " + std::to_string(vkFormat) + " in " + filename);
    return false;
  }

  if (superScheme != kSupercompressionNone && superScheme != kSupercompressionZlib) {
    Log(e_Warning, "Ktx2Loader", "LoadKtx2File",
        "Unsupported KTX2 supercompression " + std::to_string(superScheme) + " in " + filename);
    return false;
  }

  const size_t levelIndexOffset = 80;
  const size_t levelIndexBytes = static_cast<size_t>(levelCount) * 24;
  if (levelIndexOffset + levelIndexBytes > bytes.size())
    return false;

  // Mip level 0 -> SDL_Surface
  const uint8_t* lvl0Ptr = bytes.data() + levelIndexOffset;
  const uint64_t lvl0Offset = ReadU64LE(lvl0Ptr);
  const uint64_t lvl0ByteLen = ReadU64LE(lvl0Ptr + 8);
  const uint64_t lvl0UncompLen = ReadU64LE(lvl0Ptr + 16);
  const size_t expected0 =
      static_cast<size_t>(pixelWidth) * static_cast<size_t>(pixelHeight) * channels;

  std::vector<uint8_t> pixels0;
  if (!DecodeMipPayload(bytes, lvl0Offset, lvl0ByteLen, lvl0UncompLen, superScheme, expected0,
                        pixels0)) {
    return false;
  }

  const SDL_PixelFormat sdlFmt = hasAlpha ? SDL_PIXELFORMAT_RGBA32 : SDL_PIXELFORMAT_RGB24;
  SDL_Surface* surf =
      SDL_CreateSurface(static_cast<int>(pixelWidth), static_cast<int>(pixelHeight), sdlFmt);
  if (!surf)
    return false;

  SDL_LockSurface(surf);
  const size_t srcRowBytes = static_cast<size_t>(pixelWidth) * channels;
  for (uint32_t y = 0; y < pixelHeight; ++y) {
    std::memcpy(static_cast<uint8_t*>(surf->pixels) + static_cast<size_t>(y) * surf->pitch,
                pixels0.data() + static_cast<size_t>(y) * srcRowBytes, srcRowBytes);
  }
  SDL_UnlockSurface(surf);

  if (includeMipChain && outMipChain && levelCount > 1) {
    outMipChain->reserve(levelCount - 1);
    for (uint32_t lvl = 1; lvl < levelCount; ++lvl) {
      const uint8_t* ptr = bytes.data() + levelIndexOffset + static_cast<size_t>(lvl) * 24;
      const uint64_t off = ReadU64LE(ptr);
      const uint64_t blen = ReadU64LE(ptr + 8);
      const uint64_t ulen = ReadU64LE(ptr + 16);
      const int mw = static_cast<int>(std::max(1u, pixelWidth >> lvl));
      const int mh = static_cast<int>(std::max(1u, pixelHeight >> lvl));
      const size_t expected = static_cast<size_t>(mw) * static_cast<size_t>(mh) * channels;

      Surface::MipLevel mip;
      mip.width = mw;
      mip.height = mh;
      if (!DecodeMipPayload(bytes, off, blen, ulen, superScheme, expected, mip.pixels)) {
        outMipChain->clear();
        SDL_DestroySurface(surf);
        return false;
      }
      outMipChain->push_back(std::move(mip));
    }
  }

  *outBaseSurface = surf;
  if (outHasAlpha)
    *outHasAlpha = hasAlpha;
  return true;
}

SDL_Surface* LoadAnyImageSurface(const std::string& filename, bool includeMipChain,
                                 std::vector<Surface::MipLevel>* outMipChain,
                                 bool* outHasAlpha) {
  std::string resolved = ResolveImagePathWithKtx2(filename);
  if (resolved.empty())
    resolved = filename;

  if (IsKtx2File(resolved)) {
    SDL_Surface* surf = nullptr;
    if (LoadKtx2File(resolved, includeMipChain, &surf, outMipChain, outHasAlpha))
      return surf;
  }

  SDL_Surface* surf = LoadImageSurfaceSTB(resolved, outHasAlpha);
  if (outMipChain)
    outMipChain->clear();
  return surf;
}

}  // namespace blunted
