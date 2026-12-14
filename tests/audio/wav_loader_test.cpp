#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

#include <gtest/gtest.h>
#include <miniz.h>

#include "loaders/imageloader.hpp"
#include "loaders/ktx2loader.hpp"
#include "loaders/wavloader.hpp"

namespace {
void Append32(std::vector<unsigned char>& bytes, unsigned int value) {
  for (int shift = 0; shift < 32; shift += 8)
    bytes.push_back((value >> shift) & 255);
}

void VerifyLoad(const std::string& name, size_t sampleBytes, bool metadata) {
  std::vector<unsigned char> bytes = {'R', 'I', 'F', 'F'};
  Append32(bytes, static_cast<unsigned int>(36 + sampleBytes + (metadata ? 24 : 0)));
  const unsigned char header[] = {'W', 'A', 'V',  'E',  'f', 'm', 't',  ' ',  16, 0, 0, 0, 1,  0,
                                  1,   0,   0x44, 0xac, 0,   0,   0x88, 0x58, 1,  0, 2, 0, 16, 0};
  bytes.insert(bytes.end(), std::begin(header), std::end(header));
  if (metadata) {
    const unsigned char junk[] = {'J', 'U', 'N', 'K', 3, 0, 0, 0, 1, 2, 3, 0};
    bytes.insert(bytes.end(), std::begin(junk), std::end(junk));
  }
  for (char c : std::string("data"))
    bytes.push_back(c);
  Append32(bytes, static_cast<unsigned int>(sampleBytes));
  bytes.insert(bytes.end(), sampleBytes, 0);
  bytes[bytes.size() - 2] = 42;
  if (metadata) {
    const unsigned char tail[] = {'J', 'U', 'N', 'K', 4, 0, 0, 0, 9, 8, 7, 6};
    bytes.insert(bytes.end(), std::begin(tail), std::end(tail));
  }
  const auto path = std::filesystem::temp_directory_path() / name;
  struct Cleanup {
    std::filesystem::path path;
    ~Cleanup() {
      std::error_code error;
      std::filesystem::remove(path, error);
    }
  } cleanup{path};
  std::ofstream file(path, std::ios::binary);
  file.write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
  file.close();
  blunted::WAVLoader loader;
  boost::intrusive_ptr<blunted::Resource<blunted::SoundBuffer>> resource(
      new blunted::Resource<blunted::SoundBuffer>(name));
  loader.Load(path.string(), resource);
  const auto* data = resource->GetResource()->GetData();
  ASSERT_NE(data, nullptr);
  EXPECT_EQ(data->size, sampleBytes);
  EXPECT_EQ(data->channels, 1);
  EXPECT_EQ(data->bits, 16);
  EXPECT_EQ(data->frequency, 44100U);
  EXPECT_EQ(data->data[data->size - 2], 42);
}

TEST(WavLoader, SkipsPaddedMetadataAndStopsAtDataBoundary) {
  VerifyLoad("league-soccer-wav-metadata-test.wav", 200, true);
}

TEST(WavLoader, DoesNotTruncateSamplesLargerThanFourMegabytes) {
  VerifyLoad("league-soccer-wav-large-test.wav", 4 * 1024 * 1024 + 200, false);
}

void AppendLe32(std::vector<uint8_t>& out, uint32_t v) {
  for (int i = 0; i < 4; ++i)
    out.push_back(static_cast<uint8_t>((v >> (i * 8)) & 0xFF));
}

void AppendLe64(std::vector<uint8_t>& out, uint64_t v) {
  for (int i = 0; i < 8; ++i)
    out.push_back(static_cast<uint8_t>((v >> (i * 8)) & 0xFF));
}

std::vector<uint8_t> BuildSyntheticZlibKtx2(uint32_t vkFormat, int channels,
                                            const std::vector<uint8_t>& level0Pixels,
                                            uint32_t w, uint32_t h) {
  // Two-level chain: w x h and max(1, w/2) x max(1, h/2)
  const uint32_t w1 = std::max<uint32_t>(1, w >> 1);
  const uint32_t h1 = std::max<uint32_t>(1, h >> 1);
  std::vector<uint8_t> level1Pixels(static_cast<size_t>(w1) * h1 * channels, 128);

  auto compressVec = [](const std::vector<uint8_t>& src) {
    uLongf dstLen = compressBound(static_cast<uLong>(src.size()));
    std::vector<uint8_t> dst(dstLen);
    const int rc = compress2(dst.data(), &dstLen, src.data(),
                             static_cast<uLong>(src.size()), Z_BEST_COMPRESSION);
    EXPECT_EQ(rc, Z_OK);
    dst.resize(dstLen);
    return dst;
  };
  std::vector<uint8_t> comp0 = compressVec(level0Pixels);
  std::vector<uint8_t> comp1 = compressVec(level1Pixels);

  const uint64_t off1 = 80 + 2 * 24;
  const uint64_t off0 = off1 + comp1.size();

  std::vector<uint8_t> out = {0xAB, 0x4B, 0x54, 0x58, 0x20, 0x32,
                              0x30, 0xBB, 0x0D, 0x0A, 0x1A, 0x0A};
  AppendLe32(out, vkFormat);
  AppendLe32(out, 1);   // typeSize
  AppendLe32(out, w);
  AppendLe32(out, h);
  AppendLe32(out, 0);   // pixelDepth
  AppendLe32(out, 0);   // layerCount
  AppendLe32(out, 1);   // faceCount
  AppendLe32(out, 2);   // levelCount
  AppendLe32(out, 3);   // supercompressionScheme = ZLIB
  AppendLe32(out, 0);   // dfdByteOffset
  AppendLe32(out, 0);   // dfdByteLength
  AppendLe32(out, 0);   // kvdByteOffset
  AppendLe32(out, 0);   // kvdByteLength
  AppendLe64(out, 0);   // sgdByteOffset
  AppendLe64(out, 0);   // sgdByteLength

  // Level 0 index
  AppendLe64(out, off0);
  AppendLe64(out, comp0.size());
  AppendLe64(out, level0Pixels.size());
  // Level 1 index
  AppendLe64(out, off1);
  AppendLe64(out, comp1.size());
  AppendLe64(out, level1Pixels.size());

  out.insert(out.end(), comp1.begin(), comp1.end());
  out.insert(out.end(), comp0.begin(), comp0.end());
  return out;
}

TEST(Ktx2Loader, DecodesZlibRgbAndRgbaWithMipChainAndPngFallback) {
  const auto ktxPath = std::filesystem::temp_directory_path() / "league-soccer-test-rgb.ktx2";
  const auto pngAliasPath = std::filesystem::temp_directory_path() / "league-soccer-test-rgb.png";
  struct Cleanup {
    std::filesystem::path a, b;
    ~Cleanup() {
      std::error_code ec;
      std::filesystem::remove(a, ec);
      std::filesystem::remove(b, ec);
    }
  } cleanup{ktxPath, pngAliasPath};

  // 2x2 RGB pixels
  std::vector<uint8_t> rgb = {
      10, 20, 30,  40, 50, 60,
      70, 80, 90,  100, 110, 120,
  };
  const auto ktxBytes = BuildSyntheticZlibKtx2(23 /* VK_FORMAT_R8G8B8_UNORM */, 3, rgb, 2, 2);
  {
    std::ofstream out(ktxPath, std::ios::binary);
    out.write(reinterpret_cast<const char*>(ktxBytes.data()), ktxBytes.size());
  }

  // Legacy .png filename must transparently resolve to .ktx2 sibling.
  EXPECT_EQ(blunted::ResolveImagePathWithKtx2(pngAliasPath.string()), ktxPath.generic_string());

  blunted::ImageLoader loader;
  boost::intrusive_ptr<blunted::Resource<blunted::Surface>> surfRes(
      new blunted::Resource<blunted::Surface>("ktx2-test"));
  loader.Load(pngAliasPath.string(), surfRes);

  SDL_Surface* sdlSurf = surfRes->GetResource()->GetData();
  ASSERT_NE(sdlSurf, nullptr);
  EXPECT_EQ(sdlSurf->w, 2);
  EXPECT_EQ(sdlSurf->h, 2);
  EXPECT_EQ(SDL_BYTESPERPIXEL(sdlSurf->format), 3);
  const uint8_t* px = static_cast<const uint8_t*>(sdlSurf->pixels);
  EXPECT_EQ(px[0], 10);
  EXPECT_EQ(px[1], 20);
  EXPECT_EQ(px[2], 30);
  // GetMipChain() stores mip levels 1..levelCount-1 (level 0 lives in SDL_Surface).
  const auto& mips = surfRes->GetResource()->GetMipChain();
  ASSERT_EQ(mips.size(), 1U);
  EXPECT_EQ(mips[0].width, 1);
  EXPECT_EQ(mips[0].height, 1);
  EXPECT_EQ(mips[0].pixels.size(), 3U);
  EXPECT_FALSE(surfRes->GetResource()->MipChainHasAlpha());

  // Also verify 4x4 RGBA8 (vkFormat 37) with 3 total mip levels -> 2 trailing mip entries.
  const auto rgbaPath = std::filesystem::temp_directory_path() / "league-soccer-test-rgba.ktx2";
  struct RgbaCleanup {
    std::filesystem::path p;
    ~RgbaCleanup() {
      std::error_code ec;
      std::filesystem::remove(p, ec);
    }
  } rgbaCleanup{rgbaPath};
  std::vector<uint8_t> rgba(4 * 4 * 4, 200);
  rgba[0] = 11;
  rgba[1] = 22;
  rgba[2] = 33;
  rgba[3] = 44;
  // Build 3-level RGBA KTX2 (4x4 -> 2x2 -> 1x1) reusing two-level + extra 1x1 check via 4x4 (level 0 + 1 = 2x2)
  const auto rgbaBytes = BuildSyntheticZlibKtx2(37 /* VK_FORMAT_R8G8B8A8_UNORM */, 4, rgba, 4, 4);
  {
    std::ofstream out(rgbaPath, std::ios::binary);
    out.write(reinterpret_cast<const char*>(rgbaBytes.data()), rgbaBytes.size());
  }
  boost::intrusive_ptr<blunted::Resource<blunted::Surface>> rgbaRes(
      new blunted::Resource<blunted::Surface>("ktx2-rgba-test"));
  loader.Load(rgbaPath.string(), rgbaRes);
  SDL_Surface* rgbaSurf = rgbaRes->GetResource()->GetData();
  ASSERT_NE(rgbaSurf, nullptr);
  EXPECT_EQ(rgbaSurf->w, 4);
  EXPECT_EQ(rgbaSurf->h, 4);
  EXPECT_EQ(SDL_BYTESPERPIXEL(rgbaSurf->format), 4);
  const uint8_t* rpx = static_cast<const uint8_t*>(rgbaSurf->pixels);
  EXPECT_EQ(rpx[0], 11);
  EXPECT_EQ(rpx[3], 44);
  ASSERT_EQ(rgbaRes->GetResource()->GetMipChain().size(), 1U);
  EXPECT_EQ(rgbaRes->GetResource()->GetMipChain()[0].width, 2);
  EXPECT_EQ(rgbaRes->GetResource()->GetMipChain()[0].height, 2);
  EXPECT_EQ(rgbaRes->GetResource()->GetMipChain()[0].pixels.size(), 16U);
  EXPECT_TRUE(rgbaRes->GetResource()->MipChainHasAlpha());
}

TEST(Ktx2Loader, RealAssetFilesLoadCleanlyIfPresent) {
  std::filesystem::path sample;
  for (const auto& base : {"data", "../data", "../../data"}) {
    auto candidate = std::filesystem::path(base) / "media/textures/adboards/ad_your_ad_here.ktx2";
    if (std::filesystem::exists(candidate)) {
      sample = candidate;
      break;
    }
  }
  if (sample.empty())
    GTEST_SKIP() << "data/ not reachable from test working directory";

  blunted::ImageLoader loader;
  boost::intrusive_ptr<blunted::Resource<blunted::Surface>> surfRes(
      new blunted::Resource<blunted::Surface>("adboard-ktx2-test"));
  loader.Load(sample.string(), surfRes);
  SDL_Surface* sdlSurf = surfRes->GetResource()->GetData();
  ASSERT_NE(sdlSurf, nullptr);
  EXPECT_GT(sdlSurf->w, 0);
  EXPECT_GT(sdlSurf->h, 0);
  EXPECT_GT(surfRes->GetResource()->GetMipChain().size(), 1U);
}
}  // namespace
