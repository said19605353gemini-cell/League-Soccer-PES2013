#ifndef _HPP_RESOURCES_SURFACE
#define _HPP_RESOURCES_SURFACE

#include <cstdint>
#include <vector>

#include "base/sdl_surface.hpp"
#include "types/resource.hpp"

namespace blunted {

class Surface {
public:
  struct MipLevel {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> pixels;
  };

  Surface();
  virtual ~Surface();
  Surface(const Surface& src);

  SDL_Surface* GetData();
  void SetData(SDL_Surface* surface);

  void SetMipChain(std::vector<MipLevel> mips, bool hasAlpha);
  const std::vector<MipLevel>& GetMipChain() const { return mipChain; }
  bool HasMipChain() const { return !mipChain.empty(); }
  bool MipChainHasAlpha() const { return mipChainAlpha; }
  void ClearMipChain();

  void Resize(int x, int y);  // 0 == dependent on other coord
  void GetSize(int& x, int& y);

  void SetAlpha(float alpha);

protected:
  SDL_Surface* surface;
  std::vector<MipLevel> mipChain;  // Levels 1..N-1 from pre-filtered KTX2 pyramids
  bool mipChainAlpha = false;
};

}  // namespace blunted

#endif
