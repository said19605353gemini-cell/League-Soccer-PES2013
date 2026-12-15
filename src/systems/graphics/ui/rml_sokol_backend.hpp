#ifndef _HPP_GRAPHICS_UI_RML_SOKOL_BACKEND
#define _HPP_GRAPHICS_UI_RML_SOKOL_BACKEND

#ifdef GF_USE_RMLUI

#include <SDL3/SDL.h>
#include <RmlUi/Core/FileInterface.h>
#include <RmlUi/Core/RenderInterface.h>
#include <RmlUi/Core/SystemInterface.h>

#include <cstdint>
#include <unordered_map>
#include <vector>

namespace blunted {

class RmlSokolSystemInterface : public Rml::SystemInterface {
public:
  double GetElapsedTime() override;
  bool LogMessage(Rml::Log::Type type, const Rml::String& message) override;
  void SetClipboardText(const Rml::String& text) override;
  void GetClipboardText(Rml::String& text) override;
  void ActivateKeyboard(Rml::Vector2f caret_position, float line_height) override;
  void DeactivateKeyboard() override;
};

class RmlSokolFileInterface : public Rml::FileInterface {
public:
  Rml::FileHandle Open(const Rml::String& path) override;
  void Close(Rml::FileHandle file) override;
  size_t Read(void* buffer, size_t size, Rml::FileHandle file) override;
  bool Seek(Rml::FileHandle file, long offset, int origin) override;
  size_t Tell(Rml::FileHandle file) override;
  size_t Length(Rml::FileHandle file) override;
};

class RmlSokolRenderInterface : public Rml::RenderInterface {
public:
  RmlSokolRenderInterface() = default;
  ~RmlSokolRenderInterface() override;

  bool Initialize();
  void Shutdown();

  void BeginFrame(int viewportWidth, int viewportHeight);
  void EndFrame();
  void FlushDeferredDestroys();

  Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex> vertices,
                                              Rml::Span<const int> indices) override;
  void RenderGeometry(Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation,
                      Rml::TextureHandle texture) override;
  void ReleaseGeometry(Rml::CompiledGeometryHandle geometry) override;

  Rml::TextureHandle LoadTexture(Rml::Vector2i& texture_dimensions,
                                 const Rml::String& source) override;
  Rml::TextureHandle GenerateTexture(Rml::Span<const Rml::byte> source,
                                     Rml::Vector2i source_dimensions) override;
  void ReleaseTexture(Rml::TextureHandle texture) override;

  void EnableScissorRegion(bool enable) override;
  void SetScissorRegion(Rml::Rectanglei region) override;

  void SetTransform(const Rml::Matrix4f* transform) override;

private:
  struct CompiledGeometry {
    uint32_t vbId = 0;
    uint32_t ibId = 0;
    int numIndices = 0;
  };

  struct TextureResource {
    uint32_t imgId = 0;
    int width = 0;
    int height = 0;
  };

  Rml::TextureHandle UploadPremultipliedRgba8(const unsigned char* rgba, int width, int height,
                                             const char* label);

  bool initialized_ = false;
  bool inFrame_ = false;
  int viewportW_ = 1280;
  int viewportH_ = 720;
  bool scissorEnabled_ = false;
  Rml::Rectanglei scissorRect_;

  Rml::Matrix4f orthoMatrix_;
  Rml::Matrix4f userTransform_;
  bool hasUserTransform_ = false;

  uint32_t shdTexturedId_ = 0;
  uint32_t pipTexturedId_ = 0;
  uint32_t shdColorId_ = 0;
  uint32_t pipColorId_ = 0;
  uint32_t samplerId_ = 0;

  std::unordered_map<uintptr_t, CompiledGeometry> geometries_;
  std::unordered_map<uintptr_t, TextureResource> textures_;
  uintptr_t nextGeometryId_ = 1;
  uintptr_t nextTextureId_ = 1;

  std::vector<uint32_t> deferredDestroyBuffers_;
  std::vector<uint32_t> deferredDestroyImages_;
};

}  // namespace blunted

#endif  // GF_USE_RMLUI
#endif  // _HPP_GRAPHICS_UI_RML_SOKOL_BACKEND
