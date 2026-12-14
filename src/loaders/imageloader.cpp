#include "imageloader.hpp"

#include "base/log.hpp"
#include "base/stb_image_sdl.hpp"
#include "ktx2loader.hpp"

namespace blunted {

ImageLoader::ImageLoader() : Loader<Surface>() {}

ImageLoader::~ImageLoader() {}

// load file into resource (prefers .ktx2 with pre-filtered mipmap pyramid)
void ImageLoader::Load(const std::string& filename,
                       boost::intrusive_ptr<Resource<Surface>> resource) {
  std::vector<Surface::MipLevel> mips;
  bool hasAlpha = false;
  SDL_Surface* surface = LoadAnyImageSurface(filename, true, &mips, &hasAlpha);
  if (!surface) {
    Log(e_FatalError, "ImageLoader", "Load", "Could not load " + filename + ": " + GetStbImageError());
  }
  resource->GetResource()->SetData(surface);
  if (!mips.empty()) {
    resource->GetResource()->SetMipChain(std::move(mips), hasAlpha);
  }
}

}  // namespace blunted
