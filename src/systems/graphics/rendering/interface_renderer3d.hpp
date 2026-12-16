#ifndef _HPP_RENDERER3D
#define _HPP_RENDERER3D

#include <mutex>

#include "../resources/texture.hpp"
#include "../resources/vertexbuffer.hpp"
#include "base/geometry/triangle.hpp"
#include "base/math/matrix4.hpp"
#include "base/math/vector3.hpp"
#include "base/sdl_surface.hpp"
#include "scene/objects/geometry.hpp"
#include "scene/resources/surface.hpp"
#include "types/material.hpp"
#include "types/resource.hpp"
#include "types/thread.hpp"

namespace blunted {

class Camera;
class Geometry;
struct ViewBuffer;

struct Overlay2DQueueEntry {
  boost::intrusive_ptr<Resource<Texture>> texture;
  int position[2];
  int size[2];
};

struct Renderer3DMaterial {
  boost::intrusive_ptr<Resource<Texture>> diffuseTexture;
  boost::intrusive_ptr<Resource<Texture>> normalTexture;
  boost::intrusive_ptr<Resource<Texture>> specularTexture;
  boost::intrusive_ptr<Resource<Texture>> illuminationTexture;
  float shininess;
  float specular_amount;
  Vector3 self_illumination;
};

struct VertexBufferIndex {
  int startIndex;
  int size;
  Renderer3DMaterial material;
  AABB localAabb;
  bool hasLocalAabb = false;
};

struct VertexBufferQueueEntry {
  std::deque<VertexBufferIndex> vertexBufferIndices;
  boost::intrusive_ptr<Resource<VertexBuffer>> vertexBuffer;
  AABB aabb;
  Vector3 position;
  Quaternion rotation;
  std::vector<Matrix4> skinMatrices;
  std::vector<SkinJointPose> skinJointPoses;
  // todo: think about this: int id_cache; // for quick access - getting resource's id needs
  // mutexing and all
};

struct ShadowMap {
  std::string cameraName;
  Matrix4 lightProjectionMatrix;
  Matrix4 lightViewMatrix;
  std::deque<VertexBufferQueueEntry> visibleGeometry;
  boost::intrusive_ptr<Resource<Texture>> texture;
  int frameBufferID;
};

enum e_ViewRenderTarget { e_ViewRenderTarget_Texture, e_ViewRenderTarget_Context };

struct View {
  e_ViewRenderTarget target;
  int targetTexID;
  int x, y, width, height;

  int gBufferID;
  int gBuffer_DepthTexID;
  int gBuffer_AlbedoTexID;
  int gBuffer_NormalTexID;
  int gBuffer_AuxTexID;

  int accumBufferID;
  int accumBuffer_AccumTexID;
  int accumBuffer_ModifierTexID;
};

struct LightQueueEntry {
  bool hasShadow;
  Matrix4 lightProjectionMatrix;
  Matrix4 lightViewMatrix;
  boost::intrusive_ptr<Resource<Texture>> shadowMapTexture;
  Vector3 position;
  int type;  // 0 == directional, 1 == point
  Vector3 color;
  float radius;
  bool shadow;
  AABB aabb;
};

enum e_MatrixMode { e_MatrixMode_Projection, e_MatrixMode_ModelView };

enum e_CullingMode { e_CullingMode_Off, e_CullingMode_Front, e_CullingMode_Back };

enum e_BlendingMode { e_BlendingMode_Off, e_BlendingMode_On };

enum e_BlendingFunction { e_BlendingFunction_Zero, e_BlendingFunction_One };

enum e_DepthFunction {
  e_DepthFunction_Never,
  e_DepthFunction_Equal,
  e_DepthFunction_Greater,
  e_DepthFunction_Less,
  e_DepthFunction_GreaterOrEqual,
  e_DepthFunction_LessOrEqual,
  e_DepthFunction_NotEqual,
  e_DepthFunction_Always
};

enum e_TextureMode { e_TextureMode_Off, e_TextureMode_2D };

enum e_TargetAttachment {
  e_TargetAttachment_None,
  e_TargetAttachment_Front,
  e_TargetAttachment_Back,
  e_TargetAttachment_Depth,    // can not be used with drawbuffers
  e_TargetAttachment_Stencil,  // can not be used with drawbuffers
  e_TargetAttachment_Color0,
  e_TargetAttachment_Color1,
  e_TargetAttachment_Color2,
  e_TargetAttachment_Color3
};

enum e_VertexBufferUsage {
  e_VertexBufferUsage_StreamDraw,
  e_VertexBufferUsage_StreamRead,
  e_VertexBufferUsage_StreamCopy,
  e_VertexBufferUsage_StaticDraw,
  e_VertexBufferUsage_StaticRead,
  e_VertexBufferUsage_StaticCopy,
  e_VertexBufferUsage_DynamicDraw,
  e_VertexBufferUsage_DynamicRead,
  e_VertexBufferUsage_DynamicCopy
};

enum e_RenderMode { e_RenderMode_GeometryOnly, e_RenderMode_Diffuse, e_RenderMode_Full };

struct Shader {
  std::string name;
  unsigned int programID;
  unsigned int vertexShaderID;
  unsigned int fragmentShaderID;
};

struct AtmosphereParams {
  Vector3 skyColor = Vector3(0.46f, 0.66f, 0.90f);
  Vector3 skyAmbient = Vector3(0.62f, 0.76f, 0.96f);
  Vector3 groundAmbient = Vector3(0.18f, 0.28f, 0.18f);
  float ambientIntensity = 0.20f;
  float fogDensity = 0.08f;
  float exposure = 0.88f;
  float saturationBoost = 0.98f;
  float pitchWetness = 0.0f;
  float rainStrength = 0.0f;
  float nightFactor = 0.0f;
  // Active controlled-player selection rings drawn cleanly on the turf
  Vector3 ringPos[2] = {Vector3(0, 0, -100), Vector3(0, 0, -100)};
  Vector3 ringColor[2] = {Vector3(0.0f, 0.85f, 1.0f), Vector3(1.0f, 0.72f, 0.05f)};
  float ringActive[2] = {0.0f, 0.0f};
  // Detailed graphics quality & post-processing controls (set from config.exe / Settings)
  float shadowsEnabled = 1.0f;
  float ssaoStrength = 0.85f;
  float bloomStrength = 0.08f;
  float fxaaEnabled = 1.0f;
  float sharpenStrength = 0.72f;
  int ssaoSampleCount = 12;
  int shadowPcfSamples = 8;
  int bloomQuality = 1;
  // Team-colored goal nets (left goal = Home, right goal = Away) & pre-match choreography
  Vector3 homeNetColor1 = Vector3(0.95f, 0.82f, 0.14f);
  Vector3 homeNetColor2 = Vector3(0.08f, 0.20f, 0.56f);
  Vector3 awayNetColor1 = Vector3(0.86f, 0.14f, 0.18f);
  Vector3 awayNetColor2 = Vector3(0.94f, 0.96f, 0.98f);
  float choreoPulse = 0.0f;
};

class Renderer3D : public Thread {
public:
  virtual ~Renderer3D(){};

  virtual void SwapBuffers() = 0;

  virtual bool RenderViewDirect(int viewID, const ViewBuffer& buffer) { return false; }
  virtual bool HandlesShadowMapsDirectly() const { return false; }

  virtual void SetMatrix(const std::string& shaderUniformName, const Matrix4& matrix) = 0;

  virtual void RenderOverlay2D(const std::vector<Overlay2DQueueEntry>& overlay2DQueue) = 0;
  virtual void RenderOverlay2D() = 0;
  virtual void RenderLights(std::deque<LightQueueEntry>& lightQueue,
                            const Matrix4& projectionMatrix, const Matrix4& viewMatrix) = 0;

  // --- new & improved

  // init & exit
  virtual bool CreateContext(int width, int height, int bpp, bool fullscreen, bool vsync = true,
                             int textureFiltering = 2, float maxAnisotropy = 8.0f) = 0;
  virtual bool ApplyDisplaySettings(int width, int height, bool fullscreen, bool vsync) {
    (void)width;
    (void)height;
    (void)fullscreen;
    (void)vsync;
    return false;
  }
  virtual void Exit() = 0;

  virtual int CreateView(float x_percent, float y_percent, float width_percent,
                         float height_percent) = 0;
  virtual View& GetView(int viewID) = 0;
  virtual void DeleteView(int viewID) = 0;

  // general
  virtual void SetCullingMode(e_CullingMode cullingMode) = 0;
  virtual void SetBlendingMode(e_BlendingMode blendingMode) = 0;
  virtual void SetDepthFunction(e_DepthFunction depthFunction) = 0;
  virtual void SetDepthTesting(bool OnOff) = 0;
  virtual void SetDepthMask(bool OnOff) = 0;
  virtual void SetBlendingFunction(e_BlendingFunction blendingFunction1,
                                   e_BlendingFunction blendingFunction2) = 0;
  virtual void SetTextureMode(e_TextureMode textureMode) = 0;
  virtual void SetColor(const Vector3& color, float alpha) = 0;
  virtual void SetColorMask(bool r, bool g, bool b, bool alpha) = 0;

  virtual void ClearBuffer(const Vector3& color, bool clearDepth, bool clearColor) = 0;

  virtual Matrix4 CreatePerspectiveMatrix(float aspectRatio, float nearCap = -1,
                                          float farCap = -1) = 0;
  virtual Matrix4 CreateOrthoMatrix(float left, float right, float bottom, float top,
                                    float nearCap = -1, float farCap = -1) = 0;

  // vertex buffers
  virtual VertexBufferID CreateVertexBuffer(float* vertices, unsigned int verticesDataSize,
                                            const std::vector<unsigned int>& indices,
                                            e_VertexBufferUsage usage) = 0;
  virtual void UpdateVertexBuffer(VertexBufferID vertexBufferID, float* vertices,
                                  unsigned int verticesDataSize) = 0;
  virtual void SetVertexBufferSkinning(VertexBufferID vertexBufferID,
                                       const std::vector<float>& joints,
                                       const std::vector<float>& weights) = 0;
  virtual void DeleteVertexBuffer(VertexBufferID vertexBufferID) = 0;
  virtual void RenderVertexBuffer(const std::deque<VertexBufferQueueEntry>& vertexBufferQueue,
                                  e_RenderMode renderMode = e_RenderMode_Full) = 0;
  virtual void RenderInstancedCrowd(const Matrix4& projectionMatrix, const Matrix4& viewMatrix,
                                    float timeSec) {}
  virtual int GetInstancedCrowdCount() const { return 0; }
  virtual void RenderAABB(std::list<VertexBufferQueueEntry>& vertexBufferQueue) = 0;
  virtual void RenderAABB(std::list<LightQueueEntry>& lightQueue) = 0;

  // lights
  virtual void SetLight(const Vector3& position, const Vector3& color, float radius) = 0;

  // textures
  virtual int CreateTexture(e_InternalPixelFormat internalPixelFormat, e_PixelFormat pixelFormat,
                            int width, int height, bool alpha = false, bool repeat = true,
                            bool mipmaps = true, bool filter = true, bool multisample = false,
                            bool compareDepth = false) = 0;
  virtual void ResizeTexture(int textureID, SDL_Surface* source,
                             e_InternalPixelFormat internalPixelFormat, e_PixelFormat pixelFormat,
                             bool alpha = false, bool mipmaps = true) = 0;
  virtual void UpdateTexture(int textureID, SDL_Surface* source, bool alpha = false,
                             bool mipmaps = true) = 0;
  virtual void UploadTextureWithMips(int textureID, SDL_Surface* baseImage,
                                     const std::vector<Surface::MipLevel>& mips,
                                     e_InternalPixelFormat internalPixelFormat,
                                     e_PixelFormat pixelFormat, bool alpha) = 0;
  virtual void DeleteTexture(int textureID) = 0;
  virtual void SetTextureFiltering(int textureFiltering, float maxAnisotropy) = 0;
  virtual float GetMaxSupportedAnisotropy() const { return 8.0f; }
  virtual void CopyFrameBufferToTexture(int textureID, int width, int height) = 0;
  virtual void BindTexture(int textureID) = 0;
  virtual void SetTextureUnit(int textureUnit) = 0;
  virtual void SetClientTextureUnit(int textureUnit) = 0;

  // frame buffer
  virtual int CreateFrameBuffer() = 0;
  virtual void DeleteFrameBuffer(int fbID) = 0;
  virtual void BindFrameBuffer(int fbID) = 0;
  virtual void SetFrameBufferRenderBuffer(e_TargetAttachment targetAttachment, int rbID) = 0;
  virtual void SetFrameBufferTexture2D(e_TargetAttachment targetAttachment, int texID) = 0;
  virtual bool CheckFrameBufferStatus() = 0;
  virtual void SetFramebufferGammaCorrection(bool onOff) = 0;

  // render buffers
  virtual int CreateRenderBuffer() = 0;
  virtual void DeleteRenderBuffer(int rbID) = 0;
  virtual void BindRenderBuffer(int rbID) = 0;
  virtual void SetRenderBufferStorage(e_InternalPixelFormat internalPixelFormat, int width,
                                      int height) = 0;

  // render targets
  virtual void SetRenderTargets(const std::vector<e_TargetAttachment>& targetAttachments) = 0;

  // utility
  virtual void SetFOV(float angle) = 0;
  virtual void PushAttribute(int attr) = 0;
  virtual void PopAttribute() = 0;
  virtual void SetViewport(int x, int y, int width, int height) = 0;
  virtual void GetContextSize(int& width, int& height, int& bpp) = 0;
  virtual void SetPolygonOffset(float scale, float bias) = 0;

  // shaders
  virtual void LoadShader(const std::string& name, const std::string& filename) = 0;
  virtual void UseShader(const std::string& name) = 0;
  virtual void SetUniformInt(const std::string& shaderName, const std::string& varName,
                             int value) = 0;
  virtual void SetUniformFloat(const std::string& shaderName, const std::string& varName,
                               float value) = 0;
  virtual void SetUniformFloat2(const std::string& shaderName, const std::string& varName,
                                float value1, float value2) = 0;
  virtual void SetUniformFloat3(const std::string& shaderName, const std::string& varName,
                                float value1, float value2, float value3) = 0;
  virtual void SetUniformFloat3Array(const std::string& shaderName, const std::string& varName,
                                     int count, float* values) = 0;
  virtual void SetUniformMatrix4(const std::string& shaderName, const std::string& varName,
                                 const Matrix4& mat) = 0;
  virtual void SetUniformMatrix4Array(const std::string& shaderName, const std::string& varName,
                                      const std::vector<Matrix4>& mats) = 0;

  virtual void HDRCaptureOverallBrightness() = 0;
  virtual float HDRGetOverallBrightness() = 0;

  void SetAtmosphereParams(const AtmosphereParams& params) {
    std::lock_guard<std::mutex> lock(atmosphereMutex);
    Vector3 savedPos[2] = {atmosphereParams.ringPos[0], atmosphereParams.ringPos[1]};
    Vector3 savedCol[2] = {atmosphereParams.ringColor[0], atmosphereParams.ringColor[1]};
    float savedAct[2] = {atmosphereParams.ringActive[0], atmosphereParams.ringActive[1]};
    atmosphereParams = params;
    atmosphereParams.ringPos[0] = savedPos[0];
    atmosphereParams.ringPos[1] = savedPos[1];
    atmosphereParams.ringColor[0] = savedCol[0];
    atmosphereParams.ringColor[1] = savedCol[1];
    atmosphereParams.ringActive[0] = savedAct[0];
    atmosphereParams.ringActive[1] = savedAct[1];
  }
  void SetPlayerRings(int index, bool active, const Vector3& pos, const Vector3& color) {
    if (index < 0 || index > 1)
      return;
    std::lock_guard<std::mutex> lock(atmosphereMutex);
    atmosphereParams.ringActive[index] = active ? 1.0f : 0.0f;
    atmosphereParams.ringPos[index] = pos;
    atmosphereParams.ringColor[index] = color;
  }
  AtmosphereParams GetAtmosphereParams() const {
    std::lock_guard<std::mutex> lock(atmosphereMutex);
    return atmosphereParams;
  }

  void operator()() = 0;

protected:
  std::map<std::string, Shader> shaders;
  std::map<std::string, Shader>::iterator currentShader;
  std::vector<View> views;
  mutable std::mutex atmosphereMutex;
  AtmosphereParams atmosphereParams;
};

}  // namespace blunted

#endif
