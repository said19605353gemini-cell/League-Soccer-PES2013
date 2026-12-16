#ifndef _HPP_GRAPHICS3D_SOKOL
#define _HPP_GRAPHICS3D_SOKOL

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "interface_renderer3d.hpp"

namespace blunted {

#ifdef __ANDROID__
void ApplyAndroidSurfaceResolution(int width, int height);
#endif

struct ViewBuffer;
struct SokolBackendState;
#ifdef __APPLE__
struct SokolMetalState;
#endif
#ifdef _WIN32
struct SokolD3D11State;
#endif

class SokolRenderer3D : public Renderer3D {
public:
  SokolRenderer3D();
  virtual ~SokolRenderer3D();

  virtual void SwapBuffers() override;
  virtual bool RenderViewDirect(int viewID, const ViewBuffer& buffer) override;
  virtual bool HandlesShadowMapsDirectly() const override { return true; }

  virtual void SetMatrix(const std::string& shaderUniformName, const Matrix4& matrix) override;

  virtual void RenderOverlay2D(const std::vector<Overlay2DQueueEntry>& overlay2DQueue) override;
  virtual void RenderOverlay2D() override;
  virtual void RenderLights(std::deque<LightQueueEntry>& lightQueue,
                            const Matrix4& projectionMatrix, const Matrix4& viewMatrix) override;

  virtual bool CreateContext(int width, int height, int bpp, bool fullscreen, bool vsync = true,
                             int textureFiltering = 2, float maxAnisotropy = 8.0f) override;
  virtual bool ApplyDisplaySettings(int width, int height, bool fullscreen, bool vsync) override;
  virtual void Exit() override;

  virtual int CreateView(float x_percent, float y_percent, float width_percent,
                         float height_percent) override;
  virtual View& GetView(int viewID) override;
  virtual void DeleteView(int viewID) override;

  virtual void SetCullingMode(e_CullingMode cullingMode) override;
  virtual void SetBlendingMode(e_BlendingMode blendingMode) override;
  virtual void SetDepthFunction(e_DepthFunction depthFunction) override;
  virtual void SetDepthTesting(bool OnOff) override;
  virtual void SetDepthMask(bool OnOff) override;
  virtual void SetBlendingFunction(e_BlendingFunction blendingFunction1,
                                   e_BlendingFunction blendingFunction2) override;
  virtual void SetTextureMode(e_TextureMode textureMode) override;
  virtual void SetColor(const Vector3& color, float alpha) override;
  virtual void SetColorMask(bool r, bool g, bool b, bool alpha) override;

  virtual void ClearBuffer(const Vector3& color, bool clearDepth, bool clearColor) override;

  virtual Matrix4 CreatePerspectiveMatrix(float aspectRatio, float nearCap = -1,
                                          float farCap = -1) override;
  virtual Matrix4 CreateOrthoMatrix(float left, float right, float bottom, float top,
                                    float nearCap = -1, float farCap = -1) override;

  virtual VertexBufferID CreateVertexBuffer(float* vertices, unsigned int verticesDataSize,
                                            const std::vector<unsigned int>& indices,
                                            e_VertexBufferUsage usage) override;
  virtual void UpdateVertexBuffer(VertexBufferID vertexBufferID, float* vertices,
                                  unsigned int verticesDataSize) override;
  virtual void SetVertexBufferSkinning(VertexBufferID vertexBufferID,
                                       const std::vector<float>& joints,
                                       const std::vector<float>& weights) override;
  virtual void DeleteVertexBuffer(VertexBufferID vertexBufferID) override;
  virtual void RenderVertexBuffer(const std::deque<VertexBufferQueueEntry>& vertexBufferQueue,
                                  e_RenderMode renderMode = e_RenderMode_Full) override;
  virtual void RenderInstancedCrowd(const Matrix4& projectionMatrix, const Matrix4& viewMatrix,
                                    float timeSec) override;
  virtual int GetInstancedCrowdCount() const override { return crowdInstanceCount; }
  virtual void RenderAABB(std::list<VertexBufferQueueEntry>& vertexBufferQueue) override;
  virtual void RenderAABB(std::list<LightQueueEntry>& lightQueue) override;

  virtual void SetLight(const Vector3& position, const Vector3& color, float radius) override;

  virtual int CreateTexture(e_InternalPixelFormat internalPixelFormat, e_PixelFormat pixelFormat,
                            int width, int height, bool alpha = false, bool repeat = true,
                            bool mipmaps = true, bool filter = true, bool multisample = false,
                            bool compareDepth = false) override;
  virtual void ResizeTexture(int textureID, SDL_Surface* source,
                             e_InternalPixelFormat internalPixelFormat, e_PixelFormat pixelFormat,
                             bool alpha = false, bool mipmaps = true) override;
  virtual void UpdateTexture(int textureID, SDL_Surface* source, bool alpha = false,
                             bool mipmaps = true) override;
  virtual void UploadTextureWithMips(int textureID, SDL_Surface* baseImage,
                                     const std::vector<Surface::MipLevel>& mips,
                                     e_InternalPixelFormat internalPixelFormat,
                                     e_PixelFormat pixelFormat, bool alpha) override;
  virtual void DeleteTexture(int textureID) override;
  virtual void SetTextureFiltering(int textureFiltering, float maxAnisotropy) override;
  virtual float GetMaxSupportedAnisotropy() const override { return largestSupportedAnisotropy; }
  virtual void CopyFrameBufferToTexture(int textureID, int width, int height) override;
  virtual void BindTexture(int textureID) override;
  virtual void SetTextureUnit(int textureUnit) override;
  virtual void SetClientTextureUnit(int textureUnit) override;

  virtual int CreateFrameBuffer() override;
  virtual void DeleteFrameBuffer(int fbID) override;
  virtual void BindFrameBuffer(int fbID) override;
  virtual void SetFrameBufferRenderBuffer(e_TargetAttachment targetAttachment, int rbID) override;
  virtual void SetFrameBufferTexture2D(e_TargetAttachment targetAttachment, int texID) override;
  virtual bool CheckFrameBufferStatus() override;
  virtual void SetFramebufferGammaCorrection(bool onOff) override;

  virtual int CreateRenderBuffer() override;
  virtual void DeleteRenderBuffer(int rbID) override;
  virtual void BindRenderBuffer(int rbID) override;
  virtual void SetRenderBufferStorage(e_InternalPixelFormat internalPixelFormat, int width,
                                      int height) override;

  virtual void SetRenderTargets(const std::vector<e_TargetAttachment>& targetAttachments) override;

  virtual void SetFOV(float angle) override;
  virtual void PushAttribute(int attr) override;
  virtual void PopAttribute() override;
  virtual void SetViewport(int x, int y, int width, int height) override;
  virtual void GetContextSize(int& width, int& height, int& bpp) override;
  virtual void SetPolygonOffset(float scale, float bias) override;

  virtual void LoadShader(const std::string& name, const std::string& filename) override;
  virtual void UseShader(const std::string& name) override;
  virtual void SetUniformInt(const std::string& shaderName, const std::string& varName,
                             int value) override;
  virtual void SetUniformFloat(const std::string& shaderName, const std::string& varName,
                               float value) override;
  virtual void SetUniformFloat2(const std::string& shaderName, const std::string& varName,
                                float value1, float value2) override;
  virtual void SetUniformFloat3(const std::string& shaderName, const std::string& varName,
                                float value1, float value2, float value3) override;
  virtual void SetUniformFloat3Array(const std::string& shaderName, const std::string& varName,
                                     int count, float* values) override;
  virtual void SetUniformMatrix4(const std::string& shaderName, const std::string& varName,
                                 const Matrix4& mat) override;
  virtual void SetUniformMatrix4Array(const std::string& shaderName, const std::string& varName,
                                      const std::vector<Matrix4>& mats) override;

  virtual void HDRCaptureOverallBrightness() override;
  virtual float HDRGetOverallBrightness() override;

  virtual void operator()() override;
#ifdef __EMSCRIPTEN__
  bool ProcessEmscriptenFrame();
#endif

private:
  void RefreshDrawableSize();
  bool ShouldDeferDestroy() const;
  void EnsureFramePassOpen(const float clearRgba[4]);
  void ExecuteRenderViewDirect(int viewID, const ViewBuffer& buffer);
  void ExecuteRenderOverlay2D(const std::vector<Overlay2DQueueEntry>& overlay2DQueue);
  void InitializePipelines();
  void InitializeCrowdBuffers();
  void UploadTextureRgba8(int textureID, int w, int h, const unsigned char* rgba,
                          const std::vector<Surface::MipLevel>* prebuiltMips, bool genMips);
  void FlushDeferredDestroys();

  SDL_Window* window = nullptr;
  SDL_GLContext context = nullptr;
#ifdef __APPLE__
  SokolMetalState* metalState = nullptr;
#endif
#ifdef _WIN32
  SokolD3D11State* d3d11State = nullptr;
#endif
  bool vsyncEnabled = true;
  int context_width = 1280;
  int context_height = 720;
  int drawable_width = 1280;
  int drawable_height = 720;
  int lastMetricsDw_ = 0;
  int lastMetricsDh_ = 0;
  int lastMetricsWinW_ = 0;
  int lastMetricsWinH_ = 0;
  SDL_Rect lastMetricsSafe_{0, 0, 0, 0};
  int context_bpp = 32;
  bool contextIsActive = true;
  bool appInBackground = false;

  float cameraNear = 30.0f;
  float cameraFar = 270.0f;
  float FOV = 45.0f;

  int textureFilteringMode = 2;
  float configuredAnisotropy = 8.0f;
  float largestSupportedAnisotropy = 8.0f;
  float overallBrightness = 128.0f;

  int nextTextureId = 1;
  int nextVertexBufferId = 1;
  int nextFrameBufferId = 1;
  uint64_t renderFrameCounter_ = 1;
  int nextRenderBufferId = 1;
  int boundTextureId = 0;
  int crowdVertexCount = 0;
  int crowdInstanceCount = 0;
  bool framePassOpen = false;
#ifdef __EMSCRIPTEN__
  bool emscriptenQuit_ = false;
  std::vector<std::pair<int, ViewBuffer>> deferredViews_;
  std::vector<Overlay2DQueueEntry> deferredOverlay2D_;
  bool emscriptenHasPresentedFirstFrame_ = false;
#endif

  std::unique_ptr<SokolBackendState> sgState;
};

}  // namespace blunted

#endif
