#include "rml_sokol_backend.hpp"

#ifdef GF_USE_RMLUI

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <string>
#include <vector>

#include <sokol_gfx.h>

#include "base/log.hpp"
#include "loaders/ktx2loader.hpp"
#include "managers/usereventmanager.hpp"

namespace blunted {

namespace {

static_assert(sizeof(Rml::Vertex) == 20, "Rml::Vertex expected to be tightly packed 20 bytes");

struct RmlVsUniforms {
  float transform[16];
  float translate[4];
};
static_assert(sizeof(RmlVsUniforms) == 80, "RmlVsUniforms must be 80 bytes");

#if defined(_WIN32)
constexpr const char* kRmlVsHlsl = R"(
cbuffer vs_rml_params : register(b0) {
  row_major float4x4 transform;
  float4 translate;
};
struct VSIn {
  float2 position : TEXCOORD0;
  float4 colour   : TEXCOORD1;
  float2 texcoord : TEXCOORD2;
};
struct VSOut {
  float4 v_color    : TEXCOORD0;
  float2 v_texcoord : TEXCOORD1;
  float4 pos        : SV_Position;
};
VSOut main(VSIn inp) {
  VSOut o;
  o.v_color = inp.colour;
  o.v_texcoord = inp.texcoord;
  float4 p = mul(float4(inp.position + translate.xy, 0.0, 1.0), transform);
  p.z = (p.z + p.w) * 0.5;
  o.pos = p;
  return o;
}
)";

constexpr const char* kRmlTexturedFsHlsl = R"(
Texture2D<float4> ourTexture : register(t0);
SamplerState ourSampler : register(s0);
struct PSIn {
  float4 v_color    : TEXCOORD0;
  float2 v_texcoord : TEXCOORD1;
};
float4 main(PSIn inp) : SV_Target0 {
  return ourTexture.Sample(ourSampler, inp.v_texcoord) * inp.v_color;
}
)";

constexpr const char* kRmlColorFsHlsl = R"(
struct PSIn {
  float4 v_color    : TEXCOORD0;
  float2 v_texcoord : TEXCOORD1;
};
float4 main(PSIn inp) : SV_Target0 {
  return inp.v_color;
}
)";

#elif defined(__APPLE__)
constexpr const char* kRmlVsMsl = R"(
#include <metal_stdlib>
using namespace metal;
struct vs_rml_params {
  float4x4 transform;
  float4 translate;
};
struct VSIn {
  float2 position [[attribute(0)]];
  float4 colour   [[attribute(1)]];
  float2 texcoord [[attribute(2)]];
};
struct VSOut {
  float4 pos [[position]];
  float4 v_color;
  float2 v_texcoord;
};
vertex VSOut vs_main(VSIn inp [[stage_in]], constant vs_rml_params& u [[buffer(0)]]) {
  VSOut o;
  o.v_color = inp.colour;
  o.v_texcoord = inp.texcoord;
  float4 p = u.transform * float4(inp.position + u.translate.xy, 0.0, 1.0);
  p.z = (p.z + p.w) * 0.5;
  o.pos = p;
  return o;
}
)";

constexpr const char* kRmlTexturedFsMsl = R"(
#include <metal_stdlib>
using namespace metal;
struct FSIn {
  float4 v_color;
  float2 v_texcoord;
};
fragment float4 fs_main(FSIn inp [[stage_in]],
                        texture2d<float> ourTexture [[texture(0)]],
                        sampler ourSampler [[sampler(0)]]) {
  return ourTexture.sample(ourSampler, inp.v_texcoord) * inp.v_color;
}
)";

constexpr const char* kRmlColorFsMsl = R"(
#include <metal_stdlib>
using namespace metal;
struct FSIn {
  float4 v_color;
  float2 v_texcoord;
};
fragment float4 fs_main(FSIn inp [[stage_in]]) {
  return inp.v_color;
}
)";

#else
#if defined(__ANDROID__) || defined(__EMSCRIPTEN__)
#define GF_RML_GLSL_HEADER "#version 300 es\nprecision mediump float;\nprecision highp int;\n"
#else
#define GF_RML_GLSL_HEADER "#version 330\n"
#endif

constexpr const char* kRmlVsGlsl = GF_RML_GLSL_HEADER R"(
uniform mat4 transform;
uniform vec4 translate;
in vec2 position;
in vec4 colour;
in vec2 texcoord;
out vec4 v_color;
out vec2 v_texcoord;
void main() {
  v_color = colour;
  v_texcoord = texcoord;
  gl_Position = transform * vec4(position + translate.xy, 0.0, 1.0);
}
)";

constexpr const char* kRmlTexturedFsGlsl = GF_RML_GLSL_HEADER R"(
uniform sampler2D ourTexture;
in vec4 v_color;
in vec2 v_texcoord;
out vec4 fragColor;
void main() {
  fragColor = texture(ourTexture, v_texcoord) * v_color;
}
)";

constexpr const char* kRmlColorFsGlsl = GF_RML_GLSL_HEADER R"(
in vec4 v_color;
in vec2 v_texcoord;
out vec4 fragColor;
void main() {
  fragColor = v_color;
}
)";
#endif

std::string NormalizeUiPath(const std::string& raw) {
  std::string p = raw;
  std::replace(p.begin(), p.end(), '\\', '/');
  while (!p.empty() && p.front() == '/') {
    p.erase(p.begin());
  }
  return p;
}

SDL_IOStream* TryOpenIOStream(const std::string& rawPath) {
  const std::string p = NormalizeUiPath(rawPath);
  if (p.empty()) {
    return nullptr;
  }
  const std::array<std::string, 4> candidates = {
      p,
      "data/" + p,
      "ui/" + p,
      "data/ui/" + p,
  };
  for (const auto& c : candidates) {
    if (SDL_IOStream* io = SDL_IOFromFile(c.c_str(), "rb")) {
      return io;
    }
  }
  // Handle RmlUi relative resolution patterns like "ui/media/..."
  if (p.rfind("ui/", 0) == 0) {
    const std::string trimmed = p.substr(3);
    if (SDL_IOStream* io = SDL_IOFromFile(trimmed.c_str(), "rb")) {
      return io;
    }
    const std::string dataTrimmed = "data/" + trimmed;
    if (SDL_IOStream* io = SDL_IOFromFile(dataTrimmed.c_str(), "rb")) {
      return io;
    }
  }
  return nullptr;
}

}  // namespace

// -----------------------------------------------------------------------------
// RmlSokolSystemInterface
// -----------------------------------------------------------------------------

double RmlSokolSystemInterface::GetElapsedTime() {
  return static_cast<double>(SDL_GetTicks()) * 0.001;
}

bool RmlSokolSystemInterface::LogMessage(Rml::Log::Type type, const Rml::String& message) {
  switch (type) {
    case Rml::Log::LT_ERROR:
    case Rml::Log::LT_ASSERT:
      Log(e_Error, "RmlUi", "SystemInterface", message);
      break;
    case Rml::Log::LT_WARNING:
      Log(e_Warning, "RmlUi", "SystemInterface", message);
      break;
    case Rml::Log::LT_INFO:
    case Rml::Log::LT_ALWAYS:
      Log(e_Notice, "RmlUi", "SystemInterface", message);
      break;
    default:
      break;
  }
  return true;
}

void RmlSokolSystemInterface::SetClipboardText(const Rml::String& text) {
  SDL_SetClipboardText(text.c_str());
}

void RmlSokolSystemInterface::GetClipboardText(Rml::String& text) {
  char* raw = SDL_GetClipboardText();
  if (raw) {
    text = raw;
    SDL_free(raw);
  } else {
    text.clear();
  }
}

void RmlSokolSystemInterface::ActivateKeyboard(Rml::Vector2f /*caret_position*/,
                                               float /*line_height*/) {
  UserEventManager::GetInstance().RequestTextInput(true);
}

void RmlSokolSystemInterface::DeactivateKeyboard() {
  UserEventManager::GetInstance().RequestTextInput(false);
}

// -----------------------------------------------------------------------------
// RmlSokolFileInterface
// -----------------------------------------------------------------------------

Rml::FileHandle RmlSokolFileInterface::Open(const Rml::String& path) {
  SDL_IOStream* io = TryOpenIOStream(path);
  return reinterpret_cast<Rml::FileHandle>(io);
}

void RmlSokolFileInterface::Close(Rml::FileHandle file) {
  if (SDL_IOStream* io = reinterpret_cast<SDL_IOStream*>(file)) {
    SDL_CloseIO(io);
  }
}

size_t RmlSokolFileInterface::Read(void* buffer, size_t size, Rml::FileHandle file) {
  SDL_IOStream* io = reinterpret_cast<SDL_IOStream*>(file);
  if (!io || !buffer || size == 0) {
    return 0;
  }
  return SDL_ReadIO(io, buffer, size);
}

bool RmlSokolFileInterface::Seek(Rml::FileHandle file, long offset, int origin) {
  SDL_IOStream* io = reinterpret_cast<SDL_IOStream*>(file);
  if (!io) {
    return false;
  }
  SDL_IOWhence whence = SDL_IO_SEEK_SET;
  if (origin == SEEK_CUR) {
    whence = SDL_IO_SEEK_CUR;
  } else if (origin == SEEK_END) {
    whence = SDL_IO_SEEK_END;
  }
  return SDL_SeekIO(io, static_cast<Sint64>(offset), whence) >= 0;
}

size_t RmlSokolFileInterface::Tell(Rml::FileHandle file) {
  SDL_IOStream* io = reinterpret_cast<SDL_IOStream*>(file);
  if (!io) {
    return 0;
  }
  const Sint64 pos = SDL_TellIO(io);
  return pos > 0 ? static_cast<size_t>(pos) : 0u;
}

size_t RmlSokolFileInterface::Length(Rml::FileHandle file) {
  SDL_IOStream* io = reinterpret_cast<SDL_IOStream*>(file);
  if (!io) {
    return 0;
  }
  const Sint64 sz = SDL_GetIOSize(io);
  return sz > 0 ? static_cast<size_t>(sz) : 0u;
}

// -----------------------------------------------------------------------------
// RmlSokolRenderInterface
// -----------------------------------------------------------------------------

RmlSokolRenderInterface::~RmlSokolRenderInterface() {
  Shutdown();
}

bool RmlSokolRenderInterface::Initialize() {
  if (initialized_) {
    return true;
  }
  if (!sg_isvalid()) {
    return false;
  }

  sg_sampler_desc sd{};
  sd.min_filter = SG_FILTER_LINEAR;
  sd.mag_filter = SG_FILTER_LINEAR;
  sd.mipmap_filter = SG_FILTER_NONE;
  sd.wrap_u = SG_WRAP_CLAMP_TO_EDGE;
  sd.wrap_v = SG_WRAP_CLAMP_TO_EDGE;
  sd.label = "rml_sampler_linear";
  samplerId_ = sg_make_sampler(&sd).id;

  auto buildShaderAndPipeline = [&](bool textured, const char* label, uint32_t& outShdId,
                                    uint32_t& outPipId) {
    sg_shader_desc shd{};
    shd.attrs[0] = {"position", "TEXCOORD", 0};
    shd.attrs[1] = {"colour", "TEXCOORD", 1};
    shd.attrs[2] = {"texcoord", "TEXCOORD", 2};
#if defined(_WIN32)
    shd.vs.source = kRmlVsHlsl;
    shd.vs.entry = "main";
    shd.vs.d3d11_target = "vs_4_0";
    shd.fs.source = textured ? kRmlTexturedFsHlsl : kRmlColorFsHlsl;
    shd.fs.entry = "main";
    shd.fs.d3d11_target = "ps_4_0";
#elif defined(__APPLE__)
    shd.vs.source = kRmlVsMsl;
    shd.vs.entry = "vs_main";
    shd.fs.source = textured ? kRmlTexturedFsMsl : kRmlColorFsMsl;
    shd.fs.entry = "fs_main";
#else
    shd.vs.source = kRmlVsGlsl;
    shd.fs.source = textured ? kRmlTexturedFsGlsl : kRmlColorFsGlsl;
#endif
    shd.vs.uniform_blocks[0].size = sizeof(RmlVsUniforms);
    shd.vs.uniform_blocks[0].layout = SG_UNIFORMLAYOUT_NATIVE;
    shd.vs.uniform_blocks[0].uniforms[0] = {"transform", SG_UNIFORMTYPE_MAT4, 1};
    shd.vs.uniform_blocks[0].uniforms[1] = {"translate", SG_UNIFORMTYPE_FLOAT4, 1};
    if (textured) {
      shd.fs.images[0] = {true, false, SG_IMAGETYPE_2D, SG_IMAGESAMPLETYPE_FLOAT};
      shd.fs.samplers[0] = {true, SG_SAMPLERTYPE_SAMPLE};
      shd.fs.image_sampler_pairs[0] = {true, 0, 0, "ourTexture"};
    }
    shd.label = label;
    const sg_shader s = sg_make_shader(&shd);
    outShdId = s.id;

    sg_pipeline_desc pip{};
    pip.shader = s;
    pip.index_type = SG_INDEXTYPE_UINT32;
    pip.layout.buffers[0].stride = sizeof(Rml::Vertex);
    pip.layout.attrs[0].format = SG_VERTEXFORMAT_FLOAT2;
    pip.layout.attrs[0].offset = static_cast<int>(offsetof(Rml::Vertex, position));
    pip.layout.attrs[1].format = SG_VERTEXFORMAT_UBYTE4N;
    pip.layout.attrs[1].offset = static_cast<int>(offsetof(Rml::Vertex, colour));
    pip.layout.attrs[2].format = SG_VERTEXFORMAT_FLOAT2;
    pip.layout.attrs[2].offset = static_cast<int>(offsetof(Rml::Vertex, tex_coord));
    pip.depth.compare = SG_COMPAREFUNC_ALWAYS;
    pip.depth.write_enabled = false;
    pip.cull_mode = SG_CULLMODE_NONE;
    pip.colors[0].blend.enabled = true;
    // RmlUi 6.0+ renders with premultiplied alpha
    pip.colors[0].blend.src_factor_rgb = SG_BLENDFACTOR_ONE;
    pip.colors[0].blend.dst_factor_rgb = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    pip.colors[0].blend.src_factor_alpha = SG_BLENDFACTOR_ONE;
    pip.colors[0].blend.dst_factor_alpha = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    pip.label = label;
    outPipId = sg_make_pipeline(&pip).id;
  };

  buildShaderAndPipeline(true, "rml_textured", shdTexturedId_, pipTexturedId_);
  buildShaderAndPipeline(false, "rml_color", shdColorId_, pipColorId_);

  orthoMatrix_ = Rml::Matrix4f::Identity();
  userTransform_ = Rml::Matrix4f::Identity();
  hasUserTransform_ = false;
  initialized_ = (pipTexturedId_ != SG_INVALID_ID && pipColorId_ != SG_INVALID_ID &&
                  samplerId_ != SG_INVALID_ID);
  return initialized_;
}

void RmlSokolRenderInterface::Shutdown() {
  if (!initialized_) {
    return;
  }
  inFrame_ = false;
  if (sg_isvalid()) {
    FlushDeferredDestroys();
    for (const auto& kv : geometries_) {
      if (kv.second.vbId != SG_INVALID_ID)
        sg_destroy_buffer({kv.second.vbId});
      if (kv.second.ibId != SG_INVALID_ID)
        sg_destroy_buffer({kv.second.ibId});
    }
    for (const auto& kv : textures_) {
      if (kv.second.imgId != SG_INVALID_ID)
        sg_destroy_image({kv.second.imgId});
    }
    if (pipTexturedId_ != SG_INVALID_ID)
      sg_destroy_pipeline({pipTexturedId_});
    if (shdTexturedId_ != SG_INVALID_ID)
      sg_destroy_shader({shdTexturedId_});
    if (pipColorId_ != SG_INVALID_ID)
      sg_destroy_pipeline({pipColorId_});
    if (shdColorId_ != SG_INVALID_ID)
      sg_destroy_shader({shdColorId_});
    if (samplerId_ != SG_INVALID_ID)
      sg_destroy_sampler({samplerId_});
  }
  geometries_.clear();
  textures_.clear();
  deferredDestroyBuffers_.clear();
  deferredDestroyImages_.clear();
  shdTexturedId_ = SG_INVALID_ID;
  pipTexturedId_ = SG_INVALID_ID;
  shdColorId_ = SG_INVALID_ID;
  pipColorId_ = SG_INVALID_ID;
  samplerId_ = SG_INVALID_ID;
  initialized_ = false;
}

void RmlSokolRenderInterface::BeginFrame(int viewportWidth, int viewportHeight) {
  viewportW_ = std::max(1, viewportWidth);
  viewportH_ = std::max(1, viewportHeight);
  orthoMatrix_ = Rml::Matrix4f::ProjectOrtho(0.0f, static_cast<float>(viewportW_),
                                             static_cast<float>(viewportH_), 0.0f, -10000.0f,
                                             10000.0f);
  hasUserTransform_ = false;
  userTransform_ = Rml::Matrix4f::Identity();
  scissorEnabled_ = false;
  inFrame_ = true;
  if (sg_isvalid()) {
    sg_apply_viewport(0, 0, viewportW_, viewportH_, true);
    sg_apply_scissor_rect(0, 0, viewportW_, viewportH_, true);
  }
}

void RmlSokolRenderInterface::EndFrame() {
  if (sg_isvalid()) {
    sg_apply_scissor_rect(0, 0, viewportW_, viewportH_, true);
  }
  inFrame_ = false;
}

void RmlSokolRenderInterface::FlushDeferredDestroys() {
  if (!sg_isvalid()) {
    deferredDestroyBuffers_.clear();
    deferredDestroyImages_.clear();
    return;
  }
  for (uint32_t id : deferredDestroyBuffers_) {
    if (id != SG_INVALID_ID) {
      sg_destroy_buffer({id});
    }
  }
  deferredDestroyBuffers_.clear();
  for (uint32_t id : deferredDestroyImages_) {
    if (id != SG_INVALID_ID) {
      sg_destroy_image({id});
    }
  }
  deferredDestroyImages_.clear();
}

Rml::CompiledGeometryHandle RmlSokolRenderInterface::CompileGeometry(
    Rml::Span<const Rml::Vertex> vertices, Rml::Span<const int> indices) {
  if (!initialized_ || !sg_isvalid() || vertices.empty() || indices.empty()) {
    return 0;
  }

  sg_buffer_desc vbDesc{};
  vbDesc.type = SG_BUFFERTYPE_VERTEXBUFFER;
  vbDesc.usage = SG_USAGE_IMMUTABLE;
  vbDesc.data = {vertices.data(), vertices.size() * sizeof(Rml::Vertex)};
  const sg_buffer vb = sg_make_buffer(&vbDesc);
  if (vb.id == SG_INVALID_ID) {
    return 0;
  }

  sg_buffer_desc ibDesc{};
  ibDesc.type = SG_BUFFERTYPE_INDEXBUFFER;
  ibDesc.usage = SG_USAGE_IMMUTABLE;
  ibDesc.data = {indices.data(), indices.size() * sizeof(int)};
  const sg_buffer ib = sg_make_buffer(&ibDesc);
  if (ib.id == SG_INVALID_ID) {
    sg_destroy_buffer(vb);
    return 0;
  }

  const uintptr_t handle = nextGeometryId_++;
  geometries_[handle] = CompiledGeometry{vb.id, ib.id, static_cast<int>(indices.size())};
  return static_cast<Rml::CompiledGeometryHandle>(handle);
}

void RmlSokolRenderInterface::RenderGeometry(Rml::CompiledGeometryHandle geometry,
                                             Rml::Vector2f translation,
                                             Rml::TextureHandle texture) {
  if (!initialized_ || !sg_isvalid() || geometry == 0) {
    return;
  }
  auto geomIt = geometries_.find(static_cast<uintptr_t>(geometry));
  if (geomIt == geometries_.end() || geomIt->second.numIndices <= 0) {
    return;
  }

  uint32_t imgId = SG_INVALID_ID;
  if (texture != 0) {
    auto texIt = textures_.find(static_cast<uintptr_t>(texture));
    if (texIt != textures_.end()) {
      imgId = texIt->second.imgId;
    }
  }

  const bool hasTex = (imgId != SG_INVALID_ID);
  const sg_pipeline pip = {hasTex ? pipTexturedId_ : pipColorId_};
  if (pip.id == SG_INVALID_ID || sg_query_pipeline_state(pip) != SG_RESOURCESTATE_VALID) {
    return;
  }

  sg_apply_pipeline(pip);
  if (scissorEnabled_) {
    const int x0 = std::clamp(scissorRect_.Left(), 0, viewportW_);
    const int y0 = std::clamp(scissorRect_.Top(), 0, viewportH_);
    const int x1 = std::clamp(scissorRect_.Right(), 0, viewportW_);
    const int y1 = std::clamp(scissorRect_.Bottom(), 0, viewportH_);
    sg_apply_scissor_rect(x0, y0, std::max(0, x1 - x0), std::max(0, y1 - y0), true);
  } else {
    sg_apply_scissor_rect(0, 0, viewportW_, viewportH_, true);
  }

  const Rml::Matrix4f mvp = hasUserTransform_ ? (orthoMatrix_ * userTransform_) : orthoMatrix_;
  RmlVsUniforms uniforms{};
  std::memcpy(uniforms.transform, mvp.data(), 16 * sizeof(float));
  uniforms.translate[0] = translation.x;
  uniforms.translate[1] = translation.y;
  uniforms.translate[2] = 0.0f;
  uniforms.translate[3] = 0.0f;
  sg_apply_uniforms(SG_SHADERSTAGE_VS, 0, SG_RANGE(uniforms));

  sg_bindings bind{};
  bind.vertex_buffers[0] = {geomIt->second.vbId};
  bind.index_buffer = {geomIt->second.ibId};
  if (hasTex) {
    bind.fs.images[0] = {imgId};
    bind.fs.samplers[0] = {samplerId_};
  }
  sg_apply_bindings(&bind);
  sg_draw(0, geomIt->second.numIndices, 1);
}

void RmlSokolRenderInterface::ReleaseGeometry(Rml::CompiledGeometryHandle geometry) {
  auto it = geometries_.find(static_cast<uintptr_t>(geometry));
  if (it == geometries_.end()) {
    return;
  }
  if (inFrame_) {
    if (it->second.vbId != SG_INVALID_ID)
      deferredDestroyBuffers_.push_back(it->second.vbId);
    if (it->second.ibId != SG_INVALID_ID)
      deferredDestroyBuffers_.push_back(it->second.ibId);
  } else if (sg_isvalid()) {
    if (it->second.vbId != SG_INVALID_ID)
      sg_destroy_buffer({it->second.vbId});
    if (it->second.ibId != SG_INVALID_ID)
      sg_destroy_buffer({it->second.ibId});
  }
  geometries_.erase(it);
}

Rml::TextureHandle RmlSokolRenderInterface::UploadPremultipliedRgba8(const unsigned char* rgba,
                                                                      int width, int height,
                                                                      const char* label) {
  if (!initialized_ || !sg_isvalid() || !rgba || width <= 0 || height <= 0) {
    return 0;
  }
  sg_image_desc desc{};
  desc.width = width;
  desc.height = height;
  desc.pixel_format = SG_PIXELFORMAT_RGBA8;
  desc.usage = SG_USAGE_IMMUTABLE;
  desc.data.subimage[0][0] = {rgba, static_cast<size_t>(width) * static_cast<size_t>(height) * 4u};
  desc.label = label;
  const sg_image img = sg_make_image(&desc);
  if (img.id == SG_INVALID_ID) {
    return 0;
  }
  const uintptr_t handle = nextTextureId_++;
  textures_[handle] = TextureResource{img.id, width, height};
  return static_cast<Rml::TextureHandle>(handle);
}

Rml::TextureHandle RmlSokolRenderInterface::LoadTexture(Rml::Vector2i& texture_dimensions,
                                                        const Rml::String& source) {
  if (!initialized_ || source.empty()) {
    return 0;
  }

  std::string norm = NormalizeUiPath(source);
  if (norm.rfind("ui/", 0) == 0 && norm.find("media/") != std::string::npos) {
    norm = norm.substr(norm.find("media/"));
  }

  std::string resolved = ResolveImagePathWithKtx2(norm);
  if (resolved.empty() && norm.rfind("ui/", 0) == 0) {
    resolved = ResolveImagePathWithKtx2(norm.substr(3));
  }
  if (resolved.empty()) {
    resolved = norm;
  }

  SDL_Surface* surf = LoadAnyImageSurface(resolved, false);
  if (!surf) {
    Log(e_Warning, "RmlSokolRenderInterface", "LoadTexture",
        "Failed to load UI texture: " + source + " (resolved: " + resolved + ")");
    return 0;
  }

  SDL_Surface* rgbaSurf = surf;
  bool owned = false;
  if (surf->format != SDL_PIXELFORMAT_RGBA32) {
    rgbaSurf = SDL_ConvertSurface(surf, SDL_PIXELFORMAT_RGBA32);
    owned = true;
  }
  if (!rgbaSurf || rgbaSurf->w <= 0 || rgbaSurf->h <= 0) {
    if (owned && rgbaSurf)
      SDL_DestroySurface(rgbaSurf);
    SDL_DestroySurface(surf);
    return 0;
  }

  const int w = rgbaSurf->w;
  const int h = rgbaSurf->h;
  std::vector<unsigned char> pixels(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u);
  SDL_LockSurface(rgbaSurf);
  const auto* srcPixels = static_cast<const unsigned char*>(rgbaSurf->pixels);
  for (int y = 0; y < h; ++y) {
    const unsigned char* row = srcPixels + static_cast<size_t>(y) * rgbaSurf->pitch;
    unsigned char* dst = pixels.data() + static_cast<size_t>(y) * static_cast<size_t>(w) * 4u;
    for (int x = 0; x < w; ++x) {
      const unsigned a = row[x * 4 + 3];
      dst[x * 4 + 0] = static_cast<unsigned char>((static_cast<unsigned>(row[x * 4 + 0]) * a + 127u) / 255u);
      dst[x * 4 + 1] = static_cast<unsigned char>((static_cast<unsigned>(row[x * 4 + 1]) * a + 127u) / 255u);
      dst[x * 4 + 2] = static_cast<unsigned char>((static_cast<unsigned>(row[x * 4 + 2]) * a + 127u) / 255u);
      dst[x * 4 + 3] = static_cast<unsigned char>(a);
    }
  }
  SDL_UnlockSurface(rgbaSurf);
  if (owned) {
    SDL_DestroySurface(rgbaSurf);
  }
  SDL_DestroySurface(surf);

  texture_dimensions = Rml::Vector2i(w, h);
  return UploadPremultipliedRgba8(pixels.data(), w, h, "rml_loaded_tex");
}

Rml::TextureHandle RmlSokolRenderInterface::GenerateTexture(Rml::Span<const Rml::byte> source,
                                                            Rml::Vector2i source_dimensions) {
  if (!initialized_ || source_dimensions.x <= 0 || source_dimensions.y <= 0 || source.empty()) {
    return 0;
  }
  const size_t expected =
      static_cast<size_t>(source_dimensions.x) * static_cast<size_t>(source_dimensions.y) * 4u;
  if (source.size() < expected) {
    return 0;
  }
  return UploadPremultipliedRgba8(source.data(), source_dimensions.x, source_dimensions.y,
                                  "rml_gen_tex");
}

void RmlSokolRenderInterface::ReleaseTexture(Rml::TextureHandle texture) {
  auto it = textures_.find(static_cast<uintptr_t>(texture));
  if (it == textures_.end()) {
    return;
  }
  if (inFrame_) {
    if (it->second.imgId != SG_INVALID_ID)
      deferredDestroyImages_.push_back(it->second.imgId);
  } else if (sg_isvalid()) {
    if (it->second.imgId != SG_INVALID_ID)
      sg_destroy_image({it->second.imgId});
  }
  textures_.erase(it);
}

void RmlSokolRenderInterface::EnableScissorRegion(bool enable) {
  scissorEnabled_ = enable;
  if (inFrame_ && !enable && sg_isvalid()) {
    sg_apply_scissor_rect(0, 0, viewportW_, viewportH_, true);
  }
}

void RmlSokolRenderInterface::SetScissorRegion(Rml::Rectanglei region) {
  scissorRect_ = region;
  if (inFrame_ && scissorEnabled_ && sg_isvalid()) {
    const int x0 = std::clamp(scissorRect_.Left(), 0, viewportW_);
    const int y0 = std::clamp(scissorRect_.Top(), 0, viewportH_);
    const int x1 = std::clamp(scissorRect_.Right(), 0, viewportW_);
    const int y1 = std::clamp(scissorRect_.Bottom(), 0, viewportH_);
    sg_apply_scissor_rect(x0, y0, std::max(0, x1 - x0), std::max(0, y1 - y0), true);
  }
}

void RmlSokolRenderInterface::SetTransform(const Rml::Matrix4f* transform) {
  if (transform) {
    userTransform_ = *transform;
    hasUserTransform_ = true;
  } else {
    userTransform_ = Rml::Matrix4f::Identity();
    hasUserTransform_ = false;
  }
}

}  // namespace blunted

#endif  // GF_USE_RMLUI
