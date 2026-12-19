#include "sokol_renderer3d.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <d3d11.h>
#include <dxgi.h>
#ifdef GetMessage
#undef GetMessage
#endif
#ifdef CreateWindow
#undef CreateWindow
#endif
#define SOKOL_D3D11
#define SOKOL_IMPL
#elif defined(__APPLE__)
#include <TargetConditionals.h>
#define SOKOL_METAL
#include "sokol_metal_bridge.hpp"
#elif defined(__ANDROID__) || defined(__EMSCRIPTEN__)
#define SOKOL_GLES3
#include <GLES3/gl3.h>
#define SOKOL_EXTERNAL_GL_LOADER
#define SOKOL_IMPL
#else
#define SOKOL_GLCORE33
#include <glad/glad.h>
#define SOKOL_EXTERNAL_GL_LOADER
#define SOKOL_IMPL
#endif
#include <sokol_gfx.h>
#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#include <emscripten/threading.h>
#endif
#ifdef __ANDROID__
#include <jni.h>
#endif

#include "base/geometry/trianglemeshutils.hpp"
#include "base/log.hpp"
#include "base/utils.hpp"
#include "managers/environmentmanager.hpp"
#include "managers/usereventmanager.hpp"
#include "r3d_messages.hpp"
#ifdef GF_USE_RMLUI
#include "../ui/rml_ui_manager.hpp"
#endif

namespace blunted {

namespace {

void SokolLogCallback(const char* tag, uint32_t logLevel, uint32_t logItemId,
                      const char* messageOrNull, uint32_t lineNr, const char* filenameOrNull,
                      void* userData) {
  (void)userData;
  const std::string msg =
      std::string(tag ? tag : "sg") + " [" + std::to_string(logItemId) + " line " +
      std::to_string(lineNr) + (filenameOrNull ? std::string(" ") + filenameOrNull : "") + "]: " +
      (messageOrNull ? messageOrNull : "");
  if (logLevel <= 1) {
    Log(e_Error, "SokolRenderer3D", "sg_logger", msg);
  } else if (logLevel == 2) {
    Log(e_Warning, "SokolRenderer3D", "sg_logger", msg);
  }
}

void PackMatrix4ColumnMajor(const Matrix4& m, float dst[16]) {
  for (int r = 0; r < 4; ++r) {
    for (int c = 0; c < 4; ++c) {
      dst[c * 4 + r] = static_cast<float>(m.elements[r * 4 + c]);
    }
  }
}

bool SurfaceToRgba8(SDL_Surface* src, std::vector<unsigned char>& outRgba, int& outW, int& outH) {
  if (!src || src->w <= 0 || src->h <= 0) {
    return false;
  }
  outW = src->w;
  outH = src->h;
  SDL_Surface* rgba = src;
  bool owned = false;
  if (src->format != SDL_PIXELFORMAT_RGBA32) {
    rgba = SDL_ConvertSurface(src, SDL_PIXELFORMAT_RGBA32);
    if (!rgba) {
      return false;
    }
    owned = true;
  }
  outRgba.resize(static_cast<size_t>(outW) * static_cast<size_t>(outH) * 4u);
  SDL_LockSurface(rgba);
  const auto* pixels = static_cast<const unsigned char*>(rgba->pixels);
  const size_t rowBytes = static_cast<size_t>(outW) * 4u;
  for (int y = 0; y < outH; ++y) {
    std::memcpy(outRgba.data() + static_cast<size_t>(y) * rowBytes, pixels + y * rgba->pitch,
                rowBytes);
  }
  SDL_UnlockSurface(rgba);
  if (owned) {
    SDL_DestroySurface(rgba);
  }
  return true;
}

void BuildCpuMipChainRgba8(int baseW, int baseH, const unsigned char* basePixels,
                           std::vector<std::vector<unsigned char>>& outMips,
                           std::vector<std::pair<int, int>>& outSizes) {
  outMips.clear();
  outSizes.clear();
  int w = baseW;
  int h = baseH;
  const unsigned char* prev = basePixels;
  while ((w > 1 || h > 1) && static_cast<int>(outMips.size()) < SG_MAX_MIPMAPS - 1) {
    const int nw = std::max(1, w / 2);
    const int nh = std::max(1, h / 2);
    std::vector<unsigned char> next(static_cast<size_t>(nw) * static_cast<size_t>(nh) * 4u);
    for (int y = 0; y < nh; ++y) {
      const int y0 = std::min(h - 1, y * 2);
      const int y1 = std::min(h - 1, y0 + 1);
      for (int x = 0; x < nw; ++x) {
        const int x0 = std::min(w - 1, x * 2);
        const int x1 = std::min(w - 1, x0 + 1);
        const unsigned char* p00 = prev + (static_cast<size_t>(y0) * w + x0) * 4u;
        const unsigned char* p10 = prev + (static_cast<size_t>(y0) * w + x1) * 4u;
        const unsigned char* p01 = prev + (static_cast<size_t>(y1) * w + x0) * 4u;
        const unsigned char* p11 = prev + (static_cast<size_t>(y1) * w + x1) * 4u;
        unsigned char* dst = next.data() + (static_cast<size_t>(y) * nw + x) * 4u;
        for (int c = 0; c < 4; ++c) {
          dst[c] = static_cast<unsigned char>((static_cast<unsigned>(p00[c]) + p10[c] + p01[c] +
                                               p11[c] + 2u) >>
                                              2u);
        }
      }
    }
    outSizes.emplace_back(nw, nh);
    outMips.push_back(std::move(next));
    prev = outMips.back().data();
    w = nw;
    h = nh;
  }
}

struct FrustumPlane {
  float a = 0.0f;
  float b = 0.0f;
  float c = 0.0f;
  float d = 0.0f;
};

void ExtractFrustumPlanes(const Matrix4& vp, FrustumPlane out[6]) {
  auto makePlane = [](float a, float b, float c, float d) -> FrustumPlane {
    const float len = std::sqrt(a * a + b * b + c * c);
    if (len > 1e-6f) {
      return {a / len, b / len, c / len, d / len};
    }
    return {0.0f, 0.0f, 0.0f, 1.0f};
  };
  const real* m = vp.elements;
  // Left: row3 + row0
  out[0] = makePlane(static_cast<float>(m[12] + m[0]), static_cast<float>(m[13] + m[1]),
                     static_cast<float>(m[14] + m[2]), static_cast<float>(m[15] + m[3]));
  // Right: row3 - row0
  out[1] = makePlane(static_cast<float>(m[12] - m[0]), static_cast<float>(m[13] - m[1]),
                     static_cast<float>(m[14] - m[2]), static_cast<float>(m[15] - m[3]));
  // Bottom: row3 + row1
  out[2] = makePlane(static_cast<float>(m[12] + m[4]), static_cast<float>(m[13] + m[5]),
                     static_cast<float>(m[14] + m[6]), static_cast<float>(m[15] + m[7]));
  // Top: row3 - row1
  out[3] = makePlane(static_cast<float>(m[12] - m[4]), static_cast<float>(m[13] - m[5]),
                     static_cast<float>(m[14] - m[6]), static_cast<float>(m[15] - m[7]));
  // Near: row3 + row2
  out[4] = makePlane(static_cast<float>(m[12] + m[8]), static_cast<float>(m[13] + m[9]),
                     static_cast<float>(m[14] + m[10]), static_cast<float>(m[15] + m[11]));
  // Far: row3 - row2
  out[5] = makePlane(static_cast<float>(m[12] - m[8]), static_cast<float>(m[13] - m[9]),
                     static_cast<float>(m[14] - m[10]), static_cast<float>(m[15] - m[11]));
}

[[maybe_unused]] bool IsWorldAabbVisible(const FrustumPlane planes[6], const AABB& box, float pad) {
  const float minX = static_cast<float>(box.minxyz.coords[0]);
  const float minY = static_cast<float>(box.minxyz.coords[1]);
  const float minZ = static_cast<float>(box.minxyz.coords[2]);
  const float maxX = static_cast<float>(box.maxxyz.coords[0]);
  const float maxY = static_cast<float>(box.maxxyz.coords[1]);
  const float maxZ = static_cast<float>(box.maxxyz.coords[2]);
  if (minX > maxX || minY > maxY || minZ > maxZ) {
    return true;
  }
  for (int i = 0; i < 6; ++i) {
    const float px = (planes[i].a >= 0.0f) ? maxX : minX;
    const float py = (planes[i].b >= 0.0f) ? maxY : minY;
    const float pz = (planes[i].c >= 0.0f) ? maxZ : minZ;
    if (planes[i].a * px + planes[i].b * py + planes[i].c * pz + planes[i].d < -pad) {
      return false;
    }
  }
  return true;
}

struct OverlayVsUniforms {
  float mvp[16];
};

struct Scene3DVsUniforms {
  float modelMatrix[16];
  float viewMatrix[16];
  float projectionMatrix[16];
  float useSkinning[4];
};
static_assert(sizeof(Scene3DVsUniforms) == 208, "Scene3DVsUniforms must be 208 bytes");

struct Scene3DSkinningUniforms {
  float jointRots[32 * 4];
  float jointTrans[32 * 4];
};
static_assert(sizeof(Scene3DSkinningUniforms) == 1024, "Scene3DSkinningUniforms must be 1024 bytes");

struct Scene3DFsUniforms {
  float lightDirAndNight[4];      // xyz = light dir, w = nightFactor
  float lightColorAndWet[4];      // xyz = light color, w = pitchWetness
  float skyAmbientAndInt[4];      // xyz = sky ambient, w = ambientIntensity
  float groundAmbientAndSpec[4];  // xyz = ground ambient, w = specAmount
  float materialParams[4];        // x = shininess, y = selfIllum, z = exposure, w = saturationBoost
  float skyColorAndFog[4];        // xyz = sky color, w = fogDensity
  float cameraPosAndFogScale[4];  // xyz = cam pos, w = fogScale
  float ringPos0[4];              // xy, active, isGoalNetFlag
  float ringColor0[4];            // rgb, 0
  float ringPos1[4];              // xy, active, 0
  float ringColor1[4];            // rgb, unlitFlag (1.0 = skybox)
  float netHomeColor1[4];         // rgb, unused
  float netHomeColor2[4];         // rgb, unused
  float netAwayColor1[4];         // rgb, unused
  float netAwayColor2[4];         // rgb, unused
};

struct CrowdVsUniforms {
  float viewMatrix[16];
  float projectionMatrix[16];
  float timeSec[4];
  float homeColor1[4];  // rgb, w = choreoPulse (0..1)
  float homeColor2[4];  // rgb, w = unused
};
static_assert(sizeof(CrowdVsUniforms) == 176, "CrowdVsUniforms must be 176 bytes");

struct CrowdFsUniforms {
  float lightColorAndExp[4];  // rgb, exposure
  float skyAmbientAndNight[4];
  float skyColorAndFog[4];
  float cameraPosAndSat[4];
};

#if defined(_WIN32)
constexpr const char* kOverlayVsHlsl = R"(
cbuffer vs_overlay_params : register(b0) {
  row_major float4x4 mvp;
};
struct VSIn {
  float4 vertex : TEXCOORD0;
};
struct VSOut {
  float2 TexCoords : TEXCOORD0;
  float4 pos : SV_Position;
};
VSOut main(VSIn inp) {
  VSOut o;
  o.TexCoords = inp.vertex.xy;
  float4 p = mul(inp.vertex, mvp);
  p.z = (p.z + p.w) * 0.5;
  o.pos = p;
  return o;
}
)";

constexpr const char* kOverlayFsHlsl = R"(
Texture2D<float4> ourTexture : register(t0);
SamplerState ourSampler : register(s0);
struct PSIn {
  float2 TexCoords : TEXCOORD0;
};
float4 main(PSIn inp) : SV_Target0 {
  return ourTexture.Sample(ourSampler, inp.TexCoords);
}
)";

constexpr const char* kScene3DStaticVsHlsl = R"(
cbuffer vs_scene_params : register(b0) {
  row_major float4x4 modelMatrix;
  row_major float4x4 viewMatrix;
  row_major float4x4 projectionMatrix;
  float4 useSkinning;
};
struct VSIn {
  float3 position : TEXCOORD0;
  float3 normal : TEXCOORD1;
  float3 texcoord : TEXCOORD2;
};
struct VSOut {
  float3 v_worldPos : TEXCOORD0;
  float3 v_worldNormal : TEXCOORD1;
  float2 v_texcoord : TEXCOORD2;
  float4 pos : SV_Position;
};
float3 safeNorm(float3 v) {
  float l = length(v);
  return l > 1e-6 ? v / l : float3(0.0, 0.0, 1.0);
}
VSOut main(VSIn inp) {
  VSOut o;
  float4 wp = mul(float4(inp.position, 1.0), modelMatrix);
  o.v_worldPos = wp.xyz;
  o.v_worldNormal = safeNorm(mul(float4(inp.normal, 0.0), modelMatrix).xyz);
  o.v_texcoord = inp.texcoord.xy;
  float4 p = mul(mul(wp, viewMatrix), projectionMatrix);
  p.z = (p.z + p.w) * 0.5;
  o.pos = p;
  return o;
}
)";

constexpr const char* kScene3DSkinnedVsHlsl = R"(
cbuffer vs_scene_params : register(b0) {
  row_major float4x4 modelMatrix;
  row_major float4x4 viewMatrix;
  row_major float4x4 projectionMatrix;
  float4 useSkinning;
};
cbuffer vs_skin_params : register(b1) {
  float4 jointRots[32];
  float4 jointTrans[32];
};
struct VSIn {
  float3 position : TEXCOORD0;
  float3 normal : TEXCOORD1;
  float3 texcoord : TEXCOORD2;
  float4 joints_0 : TEXCOORD3;
  float4 weights_0 : TEXCOORD4;
};
struct VSOut {
  float3 v_worldPos : TEXCOORD0;
  float3 v_worldNormal : TEXCOORD1;
  float2 v_texcoord : TEXCOORD2;
  float4 pos : SV_Position;
};
float3 safeNorm(float3 v) {
  float l = length(v);
  return l > 1e-6 ? v / l : float3(0.0, 0.0, 1.0);
}
float3 rotateQuat(float4 q, float3 v) {
  float3 t = 2.0 * cross(q.xyz, v);
  return v + q.w * t + cross(q.xyz, t);
}
VSOut main(VSIn inp) {
  VSOut o;
  float4 localPos = float4(inp.position, 1.0);
  float4 localNorm = float4(inp.normal, 0.0);
  if (useSkinning.x > 0.5) {
    int j0 = clamp((int)(inp.joints_0.x + 0.5), 0, 31);
    int j1 = clamp((int)(inp.joints_0.y + 0.5), 0, 31);
    int j2 = clamp((int)(inp.joints_0.z + 0.5), 0, 31);
    int j3 = clamp((int)(inp.joints_0.w + 0.5), 0, 31);
    float4 w = inp.weights_0;
    float wSum = w.x + w.y + w.z + w.w;
    float3 p0 = rotateQuat(jointRots[j0], inp.position) + jointTrans[j0].xyz;
    float3 p1 = rotateQuat(jointRots[j1], inp.position) + jointTrans[j1].xyz;
    float3 p2 = rotateQuat(jointRots[j2], inp.position) + jointTrans[j2].xyz;
    float3 p3 = rotateQuat(jointRots[j3], inp.position) + jointTrans[j3].xyz;
    float3 blendedP = p0 * w.x + p1 * w.y + p2 * w.z + p3 * w.w + inp.position * max(0.0, 1.0 - wSum);
    float3 n0 = rotateQuat(jointRots[j0], inp.normal);
    float3 n1 = rotateQuat(jointRots[j1], inp.normal);
    float3 n2 = rotateQuat(jointRots[j2], inp.normal);
    float3 n3 = rotateQuat(jointRots[j3], inp.normal);
    float3 blendedN = n0 * w.x + n1 * w.y + n2 * w.z + n3 * w.w + inp.normal * max(0.0, 1.0 - wSum);
    localPos = float4(blendedP, 1.0);
    localNorm = float4(safeNorm(blendedN), 0.0);
  }
  float4 wp = mul(localPos, modelMatrix);
  o.v_worldPos = wp.xyz;
  o.v_worldNormal = safeNorm(mul(localNorm, modelMatrix).xyz);
  o.v_texcoord = inp.texcoord.xy;
  float4 p = mul(mul(wp, viewMatrix), projectionMatrix);
  p.z = (p.z + p.w) * 0.5;
  o.pos = p;
  return o;
}
)";

constexpr const char* kScene3DFsHlsl = R"(
cbuffer fs_scene_params : register(b0) {
  float4 lightDirAndNight;
  float4 lightColorAndWet;
  float4 skyAmbientAndInt;
  float4 groundAmbientAndSpec;
  float4 materialParams;
  float4 skyColorAndFog;
  float4 cameraPosAndFogScale;
  float4 ringPos0;
  float4 ringColor0;
  float4 ringPos1;
  float4 ringColor1;
  float4 netHomeColor1;
  float4 netHomeColor2;
  float4 netAwayColor1;
  float4 netAwayColor2;
};
Texture2D<float4> map_albedo : register(t0);
SamplerState smp_albedo : register(s0);
struct PSIn {
  float3 v_worldPos : TEXCOORD0;
  float3 v_worldNormal : TEXCOORD1;
  float2 v_texcoord : TEXCOORD2;
};
float4 main(PSIn inp) : SV_Target0 {
  float4 base = map_albedo.Sample(smp_albedo, inp.v_texcoord);
  if (base.a < 0.12) discard;

  if (ringColor1.w > 0.5) {
    return float4(base.rgb, 1.0);
  }

  float3 N = normalize(inp.v_worldNormal);
  float3 L = normalize(lightDirAndNight.xyz);
  float3 V = normalize(cameraPosAndFogScale.xyz - inp.v_worldPos);
  float nightFactor = lightDirAndNight.w;
  float pitchWetness = lightColorAndWet.w;

  float3 albedo = base.rgb;
  if (ringPos0.w > 0.5) {
    float2 netProj = (abs(N.x) > 0.6)
                         ? inp.v_worldPos.yz
                         : ((abs(N.y) > 0.6) ? inp.v_worldPos.xz : inp.v_worldPos.xy);
    float2 netUv = netProj * 7.8;
    float d1 = abs(frac(netUv.x + netUv.y) - 0.5);
    float d2 = abs(frac(netUv.x - netUv.y) - 0.5);
    float cordDist = min(d1, d2);
    if (cordDist > 0.135) discard;
    float cordShade = 1.0 - smoothstep(0.03, 0.145, cordDist);
    float stripePat = step(0.5, frac((inp.v_worldPos.y + inp.v_worldPos.z) * 1.15));
    float3 nc = (inp.v_worldPos.x < 0.0)
                    ? lerp(netHomeColor1.rgb, netHomeColor2.rgb, stripePat)
                    : lerp(netAwayColor1.rgb, netAwayColor2.rgb, stripePat);
    albedo = clamp(nc * (0.72 + 0.48 * cordShade), 0.0, 1.0);
  }
  bool isTurf = (inp.v_worldPos.z < 0.08 && N.z > 0.92 &&
                 albedo.g > albedo.r * 1.04 && albedo.g > albedo.b * 1.04);
  if (isTurf) {
    float stripe = sin(inp.v_worldPos.x * 0.57);
    float grain = frac(sin(dot(floor(inp.v_worldPos.xy * 18.0), float2(12.9898, 78.233))) * 43758.5453) - 0.5;
    albedo *= float3(0.76, 0.86, 0.78);
    albedo *= 1.0 + stripe * 0.065 + grain * 0.028;
    albedo *= lerp(1.0, 0.80, pitchWetness);
  }

  float hemi = N.z * 0.5 + 0.5;
  float3 ambient = lerp(groundAmbientAndSpec.xyz, skyAmbientAndInt.xyz, hemi) * skyAmbientAndInt.w;
  float nDotL = max(dot(N, L), 0.0);
  float wrap = pow(clamp(dot(N, L) * 0.5 + 0.5, 0.0, 1.0), 1.7);
  float diffTerm = nDotL * 0.65 + wrap * 0.35;

  float shininess = clamp(materialParams.x, 0.02, 0.98);
  float specAmt = groundAmbientAndSpec.w;
  if (isTurf && pitchWetness > 0.01) {
    specAmt = max(specAmt, 0.22 * pitchWetness);
    shininess = max(shininess, 0.52 * pitchWetness);
  }
  float3 H = normalize(L + V);
  float specPow = lerp(12.0, 96.0, shininess);
  float spec = pow(max(dot(N, H), 0.0), specPow) * specAmt * nDotL * 0.45;

  float3 sunContrib = lightColorAndWet.xyz * lerp(1.20, 1.08, nightFactor) * diffTerm;
  if (nightFactor > 0.01) {
    float3 floodTint = float3(0.84, 0.90, 1.05);
    float fSum = 0.0;
    fSum += max(dot(N, normalize(float3( 62.0,  46.0, 38.0) - inp.v_worldPos)), 0.0);
    fSum += max(dot(N, normalize(float3(-62.0,  46.0, 38.0) - inp.v_worldPos)), 0.0);
    fSum += max(dot(N, normalize(float3( 62.0, -46.0, 38.0) - inp.v_worldPos)), 0.0);
    fSum += max(dot(N, normalize(float3(-62.0, -46.0, 38.0) - inp.v_worldPos)), 0.0);
    sunContrib += floodTint * ((fSum * 0.25) * 0.42 * nightFactor);
  }

  float3 lit = albedo * (ambient + sunContrib + materialParams.y * 0.4) + float3(spec, spec, spec) * lightColorAndWet.xyz;

  if (inp.v_worldPos.z < 0.08 && N.z > 0.92) {
    if (ringPos0.z > 0.5) {
      float d = length(inp.v_worldPos.xy - ringPos0.xy);
      float outerBand = smoothstep(0.62, 0.72, d) * (1.0 - smoothstep(0.88, 0.98, d));
      float coreLine = smoothstep(0.69, 0.74, d) * (1.0 - smoothstep(0.82, 0.87, d));
      float innerDisc = (1.0 - smoothstep(0.50, 0.75, d)) * 0.14;
      float alpha = clamp(outerBand * 0.55 + coreLine * 0.95 + innerDisc, 0.0, 0.96);
      lit = lerp(lit, ringColor0.xyz * (1.25 + coreLine * 0.35), alpha);
    }
    if (ringPos1.z > 0.5) {
      float d = length(inp.v_worldPos.xy - ringPos1.xy);
      float outerBand = smoothstep(0.62, 0.72, d) * (1.0 - smoothstep(0.88, 0.98, d));
      float coreLine = smoothstep(0.69, 0.74, d) * (1.0 - smoothstep(0.82, 0.87, d));
      float innerDisc = (1.0 - smoothstep(0.50, 0.75, d)) * 0.14;
      float alpha = clamp(outerBand * 0.55 + coreLine * 0.95 + innerDisc, 0.0, 0.96);
      lit = lerp(lit, ringColor1.xyz * (1.25 + coreLine * 0.35), alpha);
    }
  }

  float dist = length(cameraPosAndFogScale.xyz - inp.v_worldPos);
  float fogAmt = clamp(1.0 - exp(-pow(dist * skyColorAndFog.w * cameraPosAndFogScale.w * 0.0085, 1.35)), 0.0, 0.55);
  lit = lerp(lit, skyColorAndFog.xyz, fogAmt);

  lit *= materialParams.z;
  float3 graded = (lit * (2.51 * lit + 0.03)) / (lit * (2.43 * lit + 0.59) + 0.14);
  float lum = dot(graded, float3(0.2126, 0.7152, 0.0722));
  graded = lerp(float3(lum, lum, lum), graded, materialParams.w);

  return float4(clamp(graded, 0.0, 1.0), 1.0);
}
)";

constexpr const char* kCrowdVsHlsl = R"(
cbuffer vs_crowd_params : register(b0) {
  row_major float4x4 viewMatrix;
  row_major float4x4 projectionMatrix;
  float4 timeSec;
  float4 homeColor1;
  float4 homeColor2;
};
struct VSIn {
  float3 position : TEXCOORD0;
  float3 normal : TEXCOORD1;
  float partId : TEXCOORD2;
  float4 instPosScale : TEXCOORD3;
  float4 instColPhase : TEXCOORD4;
};
struct VSOut {
  float3 v_color : TEXCOORD0;
  float3 v_normal : TEXCOORD1;
  float3 v_worldPos : TEXCOORD2;
  float4 pos : SV_Position;
};
VSOut main(VSIn inp) {
  VSOut o;
  float scale = inp.instPosScale.w;
  float phase = inp.instColPhase.w;
  float choreo = clamp(homeColor1.w, 0.0, 1.0);
  float2 toCenter = normalize(-inp.instPosScale.xy + float2(1e-4, 0.0));
  float2 right = float2(-toCenter.y, toCenter.x);

  float3 localPos = inp.position * scale;
  float waveAmp = lerp(0.055, 0.15, choreo);
  float wave = sin(timeSec.x * lerp(4.2, 6.8, choreo) + phase) * waveAmp +
               sin(timeSec.x * 1.9 + phase * 0.7) * 0.025;
  localPos.z += max(0.0, wave);

  float3 worldPos = inp.instPosScale.xyz;
  worldPos.xy += right * localPos.x + toCenter * localPos.y;
  worldPos.z += localPos.z;

  float3 worldNormal;
  worldNormal.xy = right * inp.normal.x + toCenter * inp.normal.y;
  worldNormal.z = inp.normal.z;

  if (inp.partId < 0.5) {
    float cardBand = step(0.5, frac((inp.instPosScale.x + inp.instPosScale.y) * 0.12 + timeSec.x * 0.35));
    float3 choreoCard = lerp(homeColor1.rgb, homeColor2.rgb, cardBand);
    o.v_color = lerp(inp.instColPhase.rgb, choreoCard, choreo * 0.88);
  } else if (inp.partId < 1.5) {
    o.v_color = float3(0.84, 0.67, 0.54);
  } else {
    o.v_color = float3(0.14, 0.12, 0.11);
  }
  o.v_normal = normalize(worldNormal);
  o.v_worldPos = worldPos;
  float4 p = mul(mul(float4(worldPos, 1.0), viewMatrix), projectionMatrix);
  p.z = (p.z + p.w) * 0.5;
  o.pos = p;
  return o;
}
)";

constexpr const char* kCrowdFsHlsl = R"(
cbuffer fs_crowd_params : register(b0) {
  float4 lightColorAndExp;
  float4 skyAmbientAndNight;
  float4 skyColorAndFog;
  float4 cameraPosAndSat;
};
struct PSIn {
  float3 v_color : TEXCOORD0;
  float3 v_normal : TEXCOORD1;
  float3 v_worldPos : TEXCOORD2;
};
float4 main(PSIn inp) : SV_Target0 {
  float3 N = normalize(inp.v_normal);
  float hemi = N.z * 0.5 + 0.5;
  float3 col = inp.v_color * (skyAmbientAndNight.xyz * lerp(0.45, 0.25, skyAmbientAndNight.w) +
                              lightColorAndExp.xyz * (0.45 + 0.55 * hemi));
  float dist = length(cameraPosAndSat.xyz - inp.v_worldPos);
  float fogAmt = clamp(1.0 - exp(-pow(dist * skyColorAndFog.w * 0.0085, 1.35)), 0.0, 0.55);
  col = lerp(col, skyColorAndFog.xyz, fogAmt) * lightColorAndExp.w;
  col = (col * (2.51 * col + 0.03)) / (col * (2.43 * col + 0.59) + 0.14);
  return float4(clamp(col, 0.0, 1.0), 1.0);
}
)";
#elif defined(__APPLE__)
constexpr const char* kOverlayVsMsl = R"(
#include <metal_stdlib>
using namespace metal;
struct vs_overlay_params {
  float4x4 mvp;
};
struct VSIn {
  float4 vertex [[attribute(0)]];
};
struct VSOut {
  float4 pos [[position]];
  float2 TexCoords;
};
vertex VSOut vs_main(VSIn inp [[stage_in]], constant vs_overlay_params& u [[buffer(0)]]) {
  VSOut o;
  o.TexCoords = inp.vertex.xy;
  float4 p = u.mvp * inp.vertex;
  p.z = (p.z + p.w) * 0.5;
  o.pos = p;
  return o;
}
)";

constexpr const char* kOverlayFsMsl = R"(
#include <metal_stdlib>
using namespace metal;
struct FSIn {
  float2 TexCoords;
};
fragment float4 fs_main(FSIn inp [[stage_in]],
                        texture2d<float> ourTexture [[texture(0)]],
                        sampler ourSampler [[sampler(0)]]) {
  return ourTexture.sample(ourSampler, inp.TexCoords);
}
)";

constexpr const char* kScene3DStaticVsMsl = R"(
#include <metal_stdlib>
using namespace metal;
struct vs_scene_params {
  float4x4 modelMatrix;
  float4x4 viewMatrix;
  float4x4 projectionMatrix;
  float4 useSkinning;
};
struct VSIn {
  float3 position [[attribute(0)]];
  float3 normal [[attribute(1)]];
  float3 texcoord [[attribute(2)]];
};
struct VSOut {
  float4 pos [[position]];
  float3 v_worldPos;
  float3 v_worldNormal;
  float2 v_texcoord;
};
static float3 safeNorm(float3 v) {
  float l = length(v);
  return l > 1e-6 ? v / l : float3(0.0, 0.0, 1.0);
}
vertex VSOut vs_main(VSIn inp [[stage_in]], constant vs_scene_params& u [[buffer(0)]]) {
  VSOut o;
  float4 wp = u.modelMatrix * float4(inp.position, 1.0);
  o.v_worldPos = wp.xyz;
  o.v_worldNormal = safeNorm((u.modelMatrix * float4(inp.normal, 0.0)).xyz);
  o.v_texcoord = inp.texcoord.xy;
  float4 p = u.projectionMatrix * (u.viewMatrix * wp);
  p.z = (p.z + p.w) * 0.5;
  o.pos = p;
  return o;
}
)";

constexpr const char* kScene3DSkinnedVsMsl = R"(
#include <metal_stdlib>
using namespace metal;
struct vs_scene_params {
  float4x4 modelMatrix;
  float4x4 viewMatrix;
  float4x4 projectionMatrix;
  float4 useSkinning;
};
struct vs_skin_params {
  float4 jointRots[32];
  float4 jointTrans[32];
};
struct VSIn {
  float3 position [[attribute(0)]];
  float3 normal [[attribute(1)]];
  float3 texcoord [[attribute(2)]];
  float4 joints_0 [[attribute(3)]];
  float4 weights_0 [[attribute(4)]];
};
struct VSOut {
  float4 pos [[position]];
  float3 v_worldPos;
  float3 v_worldNormal;
  float2 v_texcoord;
};
static float3 safeNorm(float3 v) {
  float l = length(v);
  return l > 1e-6 ? v / l : float3(0.0, 0.0, 1.0);
}
static float3 rotateQuat(float4 q, float3 v) {
  float3 t = 2.0 * cross(q.xyz, v);
  return v + q.w * t + cross(q.xyz, t);
}
vertex VSOut vs_main(VSIn inp [[stage_in]],
                     constant vs_scene_params& u [[buffer(0)]],
                     constant vs_skin_params& sk [[buffer(1)]]) {
  VSOut o;
  float4 localPos = float4(inp.position, 1.0);
  float4 localNorm = float4(inp.normal, 0.0);
  if (u.useSkinning.x > 0.5) {
    int j0 = clamp(int(inp.joints_0.x + 0.5), 0, 31);
    int j1 = clamp(int(inp.joints_0.y + 0.5), 0, 31);
    int j2 = clamp(int(inp.joints_0.z + 0.5), 0, 31);
    int j3 = clamp(int(inp.joints_0.w + 0.5), 0, 31);
    float4 w = inp.weights_0;
    float wSum = w.x + w.y + w.z + w.w;
    float3 p0 = rotateQuat(sk.jointRots[j0], inp.position) + sk.jointTrans[j0].xyz;
    float3 p1 = rotateQuat(sk.jointRots[j1], inp.position) + sk.jointTrans[j1].xyz;
    float3 p2 = rotateQuat(sk.jointRots[j2], inp.position) + sk.jointTrans[j2].xyz;
    float3 p3 = rotateQuat(sk.jointRots[j3], inp.position) + sk.jointTrans[j3].xyz;
    float3 blendedP = p0 * w.x + p1 * w.y + p2 * w.z + p3 * w.w + inp.position * max(0.0, 1.0 - wSum);
    float3 n0 = rotateQuat(sk.jointRots[j0], inp.normal);
    float3 n1 = rotateQuat(sk.jointRots[j1], inp.normal);
    float3 n2 = rotateQuat(sk.jointRots[j2], inp.normal);
    float3 n3 = rotateQuat(sk.jointRots[j3], inp.normal);
    float3 blendedN = n0 * w.x + n1 * w.y + n2 * w.z + n3 * w.w + inp.normal * max(0.0, 1.0 - wSum);
    localPos = float4(blendedP, 1.0);
    localNorm = float4(safeNorm(blendedN), 0.0);
  }
  float4 wp = u.modelMatrix * localPos;
  o.v_worldPos = wp.xyz;
  o.v_worldNormal = safeNorm((u.modelMatrix * localNorm).xyz);
  o.v_texcoord = inp.texcoord.xy;
  float4 p = u.projectionMatrix * (u.viewMatrix * wp);
  p.z = (p.z + p.w) * 0.5;
  o.pos = p;
  return o;
}
)";

constexpr const char* kScene3DFsMsl = R"(
#include <metal_stdlib>
using namespace metal;
struct fs_scene_params {
  float4 lightDirAndNight;
  float4 lightColorAndWet;
  float4 skyAmbientAndInt;
  float4 groundAmbientAndSpec;
  float4 materialParams;
  float4 skyColorAndFog;
  float4 cameraPosAndFogScale;
  float4 ringPos0;
  float4 ringColor0;
  float4 ringPos1;
  float4 ringColor1;
  float4 netHomeColor1;
  float4 netHomeColor2;
  float4 netAwayColor1;
  float4 netAwayColor2;
};
struct FSIn {
  float3 v_worldPos;
  float3 v_worldNormal;
  float2 v_texcoord;
};
fragment float4 fs_main(FSIn inp [[stage_in]],
                        constant fs_scene_params& u [[buffer(0)]],
                        texture2d<float> map_albedo [[texture(0)]],
                        sampler smp_albedo [[sampler(0)]]) {
  float4 base = map_albedo.sample(smp_albedo, inp.v_texcoord);
  if (base.a < 0.12) discard_fragment();

  if (u.ringColor1.w > 0.5) {
    return float4(base.rgb, 1.0);
  }

  float3 N = normalize(inp.v_worldNormal);
  float3 L = normalize(u.lightDirAndNight.xyz);
  float3 V = normalize(u.cameraPosAndFogScale.xyz - inp.v_worldPos);
  float nightFactor = u.lightDirAndNight.w;
  float pitchWetness = u.lightColorAndWet.w;

  float3 albedo = base.rgb;
  if (u.ringPos0.w > 0.5) {
    float2 netProj = (abs(N.x) > 0.6)
                         ? inp.v_worldPos.yz
                         : ((abs(N.y) > 0.6) ? inp.v_worldPos.xz : inp.v_worldPos.xy);
    float2 netUv = netProj * 7.8;
    float d1 = abs(fract(netUv.x + netUv.y) - 0.5);
    float d2 = abs(fract(netUv.x - netUv.y) - 0.5);
    float cordDist = min(d1, d2);
    if (cordDist > 0.135) discard_fragment();
    float cordShade = 1.0 - smoothstep(0.03, 0.145, cordDist);
    float stripePat = step(0.5, fract((inp.v_worldPos.y + inp.v_worldPos.z) * 1.15));
    float3 nc = (inp.v_worldPos.x < 0.0)
                    ? mix(u.netHomeColor1.rgb, u.netHomeColor2.rgb, stripePat)
                    : mix(u.netAwayColor1.rgb, u.netAwayColor2.rgb, stripePat);
    albedo = clamp(nc * (0.72 + 0.48 * cordShade), 0.0, 1.0);
  }
  bool isTurf = (inp.v_worldPos.z < 0.08 && N.z > 0.92 &&
                 albedo.g > albedo.r * 1.04 && albedo.g > albedo.b * 1.04);
  if (isTurf) {
    float stripe = sin(inp.v_worldPos.x * 0.57);
    float grain = fract(sin(dot(floor(inp.v_worldPos.xy * 18.0), float2(12.9898, 78.233))) * 43758.5453) - 0.5;
    albedo *= float3(0.76, 0.86, 0.78);
    albedo *= 1.0 + stripe * 0.065 + grain * 0.028;
    albedo *= mix(1.0, 0.80, pitchWetness);
  }

  float hemi = N.z * 0.5 + 0.5;
  float3 ambient = mix(u.groundAmbientAndSpec.xyz, u.skyAmbientAndInt.xyz, hemi) * u.skyAmbientAndInt.w;
  float nDotL = max(dot(N, L), 0.0);
  float wrap = pow(clamp(dot(N, L) * 0.5 + 0.5, 0.0, 1.0), 1.7);
  float diffTerm = nDotL * 0.65 + wrap * 0.35;

  float shininess = clamp(u.materialParams.x, 0.02, 0.98);
  float specAmt = u.groundAmbientAndSpec.w;
  if (isTurf && pitchWetness > 0.01) {
    specAmt = max(specAmt, 0.22 * pitchWetness);
    shininess = max(shininess, 0.52 * pitchWetness);
  }
  float3 H = normalize(L + V);
  float specPow = mix(12.0, 96.0, shininess);
  float spec = pow(max(dot(N, H), 0.0), specPow) * specAmt * nDotL * 0.45;

  float3 sunContrib = u.lightColorAndWet.xyz * mix(1.20, 1.08, nightFactor) * diffTerm;
  if (nightFactor > 0.01) {
    float3 floodTint = float3(0.84, 0.90, 1.05);
    float fSum = 0.0;
    fSum += max(dot(N, normalize(float3( 62.0,  46.0, 38.0) - inp.v_worldPos)), 0.0);
    fSum += max(dot(N, normalize(float3(-62.0,  46.0, 38.0) - inp.v_worldPos)), 0.0);
    fSum += max(dot(N, normalize(float3( 62.0, -46.0, 38.0) - inp.v_worldPos)), 0.0);
    fSum += max(dot(N, normalize(float3(-62.0, -46.0, 38.0) - inp.v_worldPos)), 0.0);
    sunContrib += floodTint * ((fSum * 0.25) * 0.42 * nightFactor);
  }

  float3 lit = albedo * (ambient + sunContrib + u.materialParams.y * 0.4) + float3(spec) * u.lightColorAndWet.xyz;

  if (inp.v_worldPos.z < 0.08 && N.z > 0.92) {
    if (u.ringPos0.z > 0.5) {
      float d = length(inp.v_worldPos.xy - u.ringPos0.xy);
      float outerBand = smoothstep(0.62, 0.72, d) * (1.0 - smoothstep(0.88, 0.98, d));
      float coreLine = smoothstep(0.69, 0.74, d) * (1.0 - smoothstep(0.82, 0.87, d));
      float innerDisc = (1.0 - smoothstep(0.50, 0.75, d)) * 0.14;
      float alpha = clamp(outerBand * 0.55 + coreLine * 0.95 + innerDisc, 0.0, 0.96);
      lit = mix(lit, u.ringColor0.xyz * (1.25 + coreLine * 0.35), alpha);
    }
    if (u.ringPos1.z > 0.5) {
      float d = length(inp.v_worldPos.xy - u.ringPos1.xy);
      float outerBand = smoothstep(0.62, 0.72, d) * (1.0 - smoothstep(0.88, 0.98, d));
      float coreLine = smoothstep(0.69, 0.74, d) * (1.0 - smoothstep(0.82, 0.87, d));
      float innerDisc = (1.0 - smoothstep(0.50, 0.75, d)) * 0.14;
      float alpha = clamp(outerBand * 0.55 + coreLine * 0.95 + innerDisc, 0.0, 0.96);
      lit = mix(lit, u.ringColor1.xyz * (1.25 + coreLine * 0.35), alpha);
    }
  }

  float dist = length(u.cameraPosAndFogScale.xyz - inp.v_worldPos);
  float fogAmt = clamp(1.0 - exp(-pow(dist * u.skyColorAndFog.w * u.cameraPosAndFogScale.w * 0.0085, 1.35)), 0.0, 0.55);
  lit = mix(lit, u.skyColorAndFog.xyz, fogAmt);

  lit *= u.materialParams.z;
  float3 graded = (lit * (2.51 * lit + 0.03)) / (lit * (2.43 * lit + 0.59) + 0.14);
  float lum = dot(graded, float3(0.2126, 0.7152, 0.0722));
  graded = mix(float3(lum), graded, u.materialParams.w);

  return float4(clamp(graded, 0.0, 1.0), 1.0);
}
)";

constexpr const char* kCrowdVsMsl = R"(
#include <metal_stdlib>
using namespace metal;
struct vs_crowd_params {
  float4x4 viewMatrix;
  float4x4 projectionMatrix;
  float4 timeSec;
  float4 homeColor1;
  float4 homeColor2;
};
struct VSIn {
  float3 position [[attribute(0)]];
  float3 normal [[attribute(1)]];
  float partId [[attribute(2)]];
  float4 instPosScale [[attribute(3)]];
  float4 instColPhase [[attribute(4)]];
};
struct VSOut {
  float4 pos [[position]];
  float3 v_color;
  float3 v_normal;
  float3 v_worldPos;
};
vertex VSOut vs_main(VSIn inp [[stage_in]], constant vs_crowd_params& u [[buffer(0)]]) {
  VSOut o;
  float scale = inp.instPosScale.w;
  float phase = inp.instColPhase.w;
  float choreo = clamp(u.homeColor1.w, 0.0, 1.0);
  float2 toCenter = normalize(-inp.instPosScale.xy + float2(1e-4, 0.0));
  float2 right = float2(-toCenter.y, toCenter.x);

  float3 localPos = inp.position * scale;
  float waveAmp = mix(0.055, 0.15, choreo);
  float wave = sin(u.timeSec.x * mix(4.2, 6.8, choreo) + phase) * waveAmp +
               sin(u.timeSec.x * 1.9 + phase * 0.7) * 0.025;
  localPos.z += max(0.0, wave);

  float3 worldPos = inp.instPosScale.xyz;
  worldPos.xy += right * localPos.x + toCenter * localPos.y;
  worldPos.z += localPos.z;

  float3 worldNormal;
  worldNormal.xy = right * inp.normal.x + toCenter * inp.normal.y;
  worldNormal.z = inp.normal.z;

  if (inp.partId < 0.5) {
    float cardBand = step(0.5, fract((inp.instPosScale.x + inp.instPosScale.y) * 0.12 + u.timeSec.x * 0.35));
    float3 choreoCard = mix(u.homeColor1.rgb, u.homeColor2.rgb, cardBand);
    o.v_color = mix(inp.instColPhase.rgb, choreoCard, choreo * 0.88);
  } else if (inp.partId < 1.5) {
    o.v_color = float3(0.84, 0.67, 0.54);
  } else {
    o.v_color = float3(0.14, 0.12, 0.11);
  }
  o.v_normal = normalize(worldNormal);
  o.v_worldPos = worldPos;
  float4 p = u.projectionMatrix * (u.viewMatrix * float4(worldPos, 1.0));
  p.z = (p.z + p.w) * 0.5;
  o.pos = p;
  return o;
}
)";

constexpr const char* kCrowdFsMsl = R"(
#include <metal_stdlib>
using namespace metal;
struct fs_crowd_params {
  float4 lightColorAndExp;
  float4 skyAmbientAndNight;
  float4 skyColorAndFog;
  float4 cameraPosAndSat;
};
struct FSIn {
  float3 v_color;
  float3 v_normal;
  float3 v_worldPos;
};
fragment float4 fs_main(FSIn inp [[stage_in]], constant fs_crowd_params& u [[buffer(0)]]) {
  float3 N = normalize(inp.v_normal);
  float hemi = N.z * 0.5 + 0.5;
  float3 col = inp.v_color * (u.skyAmbientAndNight.xyz * mix(0.45, 0.25, u.skyAmbientAndNight.w) +
                              u.lightColorAndExp.xyz * (0.45 + 0.55 * hemi));
  float dist = length(u.cameraPosAndSat.xyz - inp.v_worldPos);
  float fogAmt = clamp(1.0 - exp(-pow(dist * u.skyColorAndFog.w * 0.0085, 1.35)), 0.0, 0.55);
  col = mix(col, u.skyColorAndFog.xyz, fogAmt) * u.lightColorAndExp.w;
  col = (col * (2.51 * col + 0.03)) / (col * (2.43 * col + 0.59) + 0.14);
  return float4(clamp(col, 0.0, 1.0), 1.0);
}
)";
#else
#if defined(__ANDROID__) && defined(GF_ANDROID_LITE)
#define GF_GLSL_HEADER \
  "#version 300 es\n#define GF_MOBILE_FAST_FS 1\n#define GF_ANDROID_LITE_FS 1\nprecision highp float;\nprecision highp int;\n"
#elif defined(__ANDROID__)
#define GF_GLSL_HEADER \
  "#version 300 es\n#define GF_MOBILE_FAST_FS 1\nprecision highp float;\nprecision highp int;\n"
#elif defined(__EMSCRIPTEN__)
#define GF_GLSL_HEADER "#version 300 es\nprecision highp float;\nprecision highp int;\n"
#else
#define GF_GLSL_HEADER "#version 330\n"
#endif

constexpr const char* kOverlayVsSrc = GF_GLSL_HEADER R"(
uniform mat4 mvp;
in vec4 vertex;
out vec2 TexCoords;
void main() {
  TexCoords = vertex.xy;
  gl_Position = mvp * vertex;
}
)";

constexpr const char* kOverlayFsSrc = GF_GLSL_HEADER R"(
uniform sampler2D ourTexture;
in vec2 TexCoords;
out vec4 fragColor;
void main() {
  fragColor = texture(ourTexture, TexCoords);
}
)";

constexpr const char* kScene3DStaticVsSrc = GF_GLSL_HEADER R"(
uniform mat4 modelMatrix;
uniform mat4 viewMatrix;
uniform mat4 projectionMatrix;
uniform vec4 useSkinning;

in vec3 position;
in vec3 normal;
in vec3 texcoord;

out vec3 v_worldPos;
out vec3 v_worldNormal;
out vec2 v_texcoord;

vec3 safeNorm(vec3 v) {
  float l = length(v);
  return l > 1e-6 ? v / l : vec3(0.0, 0.0, 1.0);
}

void main() {
  vec4 wp = modelMatrix * vec4(position, 1.0);
  v_worldPos = wp.xyz;
  mat3 normMat = mat3(modelMatrix);
  v_worldNormal = safeNorm(normMat * normal);
  v_texcoord = texcoord.xy;
  gl_Position = projectionMatrix * viewMatrix * wp;
}
)";

constexpr const char* kScene3DSkinnedVsSrc = GF_GLSL_HEADER R"(
uniform mat4 modelMatrix;
uniform mat4 viewMatrix;
uniform mat4 projectionMatrix;
uniform vec4 useSkinning;
uniform vec4 jointRots[32];
uniform vec4 jointTrans[32];

in vec3 position;
in vec3 normal;
in vec3 texcoord;
in vec4 joints_0;
in vec4 weights_0;

out vec3 v_worldPos;
out vec3 v_worldNormal;
out vec2 v_texcoord;

vec3 safeNorm(vec3 v) {
  float l = length(v);
  return l > 1e-6 ? v / l : vec3(0.0, 0.0, 1.0);
}

vec3 rotateQuat(vec4 q, vec3 v) {
  vec3 t = 2.0 * cross(q.xyz, v);
  return v + q.w * t + cross(q.xyz, t);
}

void main() {
  vec4 localPos = vec4(position, 1.0);
  vec3 localNorm = normal;

  if (useSkinning.x > 0.5) {
    int j0 = clamp(int(joints_0.x + 0.5), 0, 31);
    int j1 = clamp(int(joints_0.y + 0.5), 0, 31);
    int j2 = clamp(int(joints_0.z + 0.5), 0, 31);
    int j3 = clamp(int(joints_0.w + 0.5), 0, 31);
    float wSum = weights_0.x + weights_0.y + weights_0.z + weights_0.w;
    vec3 p0 = rotateQuat(jointRots[j0], position) + jointTrans[j0].xyz;
    vec3 p1 = rotateQuat(jointRots[j1], position) + jointTrans[j1].xyz;
    vec3 p2 = rotateQuat(jointRots[j2], position) + jointTrans[j2].xyz;
    vec3 p3 = rotateQuat(jointRots[j3], position) + jointTrans[j3].xyz;
    localPos = vec4(p0 * weights_0.x + p1 * weights_0.y + p2 * weights_0.z + p3 * weights_0.w +
                        position * max(0.0, 1.0 - wSum),
                    1.0);
    vec3 n0 = rotateQuat(jointRots[j0], normal);
    vec3 n1 = rotateQuat(jointRots[j1], normal);
    vec3 n2 = rotateQuat(jointRots[j2], normal);
    vec3 n3 = rotateQuat(jointRots[j3], normal);
    localNorm = safeNorm(n0 * weights_0.x + n1 * weights_0.y + n2 * weights_0.z +
                         n3 * weights_0.w + normal * max(0.0, 1.0 - wSum));
  }

  vec4 wp = modelMatrix * localPos;
  v_worldPos = wp.xyz;
  mat3 normMat = mat3(modelMatrix);
  v_worldNormal = safeNorm(normMat * localNorm);
  v_texcoord = texcoord.xy;
  gl_Position = projectionMatrix * viewMatrix * wp;
}
)";

constexpr const char* kScene3DFsSrc = GF_GLSL_HEADER R"(
uniform sampler2D map_albedo;

uniform vec4 lightDirAndNight;
uniform vec4 lightColorAndWet;
uniform vec4 skyAmbientAndInt;
uniform vec4 groundAmbientAndSpec;
uniform vec4 materialParams;
uniform vec4 skyColorAndFog;
uniform vec4 cameraPosAndFogScale;
uniform vec4 ringPos0;
uniform vec4 ringColor0;
uniform vec4 ringPos1;
uniform vec4 ringColor1;
uniform vec4 netHomeColor1;
uniform vec4 netHomeColor2;
uniform vec4 netAwayColor1;
uniform vec4 netAwayColor2;

in vec3 v_worldPos;
in vec3 v_worldNormal;
in vec2 v_texcoord;

out vec4 fragColor;

vec3 safeNorm(vec3 v) {
  float l = length(v);
  return l > 1e-6 ? v / l : vec3(0.0, 0.0, 1.0);
}

void main() {
  vec4 base = texture(map_albedo, v_texcoord);
  if (base.a < 0.12) discard;

  if (ringColor1.w > 0.5) {
    fragColor = vec4(base.rgb, 1.0);
    return;
  }

  vec3 N = safeNorm(v_worldNormal);
  vec3 L = safeNorm(lightDirAndNight.xyz);
  vec3 V = safeNorm(cameraPosAndFogScale.xyz - v_worldPos);
  float nightFactor = lightDirAndNight.w;
  float pitchWetness = lightColorAndWet.w;

  vec3 albedo = base.rgb;
  if (ringPos0.w > 0.5) {
    vec2 netProj = (abs(N.x) > 0.6)
                       ? v_worldPos.yz
                       : ((abs(N.y) > 0.6) ? v_worldPos.xz : v_worldPos.xy);
    vec2 netUv = netProj * 7.8;
    float d1 = abs(fract(netUv.x + netUv.y) - 0.5);
    float d2 = abs(fract(netUv.x - netUv.y) - 0.5);
    float cordDist = min(d1, d2);
    if (cordDist > 0.135) discard;
    float cordShade = 1.0 - smoothstep(0.03, 0.145, cordDist);
    float stripePat = step(0.5, fract((v_worldPos.y + v_worldPos.z) * 1.15));
    vec3 nc = (v_worldPos.x < 0.0)
                  ? mix(netHomeColor1.rgb, netHomeColor2.rgb, stripePat)
                  : mix(netAwayColor1.rgb, netAwayColor2.rgb, stripePat);
    albedo = clamp(nc * (0.72 + 0.48 * cordShade), 0.0, 1.0);
  }
  bool isTurf = (v_worldPos.z < 0.08 && N.z > 0.92 &&
                 albedo.g > albedo.r * 1.04 && albedo.g > albedo.b * 1.04);
  if (isTurf) {
    float stripe = sin(v_worldPos.x * 0.57);
#ifdef GF_MOBILE_FAST_FS
    float grain = 0.0;
#else
    float grain = fract(sin(dot(floor(v_worldPos.xy * 18.0), vec2(12.9898, 78.233))) * 43758.5453) - 0.5;
#endif
    albedo *= vec3(0.76, 0.86, 0.78);
    albedo *= 1.0 + stripe * 0.065 + grain * 0.028;
    albedo *= mix(1.0, 0.80, pitchWetness);
  }

  float hemi = N.z * 0.5 + 0.5;
  vec3 ambient = mix(groundAmbientAndSpec.xyz, skyAmbientAndInt.xyz, hemi) * skyAmbientAndInt.w;
  float nDotL = max(dot(N, L), 0.0);
#ifdef GF_ANDROID_LITE_FS
  vec3 sunContrib = lightColorAndWet.xyz * mix(1.15, 1.05, nightFactor) * (nDotL * 0.72 + 0.28);
  vec3 lit = albedo * (ambient + sunContrib + materialParams.y * 0.4);
#else
  float wrapBase = max(clamp(dot(N, L) * 0.5 + 0.5, 0.0, 1.0), 1e-4);
#ifdef GF_MOBILE_FAST_FS
  float wrap = wrapBase * sqrt(wrapBase);
#else
  float wrap = pow(wrapBase, 1.7);
#endif
  float diffTerm = nDotL * 0.65 + wrap * 0.35;

  float shininess = clamp(materialParams.x, 0.02, 0.98);
  float specAmt = groundAmbientAndSpec.w;
  if (isTurf && pitchWetness > 0.01) {
    specAmt = max(specAmt, 0.22 * pitchWetness);
    shininess = max(shininess, 0.52 * pitchWetness);
  }
  vec3 H = safeNorm(L + V);
  float specPow = mix(12.0, 96.0, shininess);
  float spec = pow(max(dot(N, H), 1e-4), specPow) * specAmt * nDotL * 0.45;

  vec3 sunContrib = lightColorAndWet.xyz * mix(1.20, 1.08, nightFactor) * diffTerm;
  if (nightFactor > 0.01) {
    vec3 floodTint = vec3(0.84, 0.90, 1.05);
    float fSum = 0.0;
    fSum += max(dot(N, safeNorm(vec3( 62.0,  46.0, 38.0) - v_worldPos)), 0.0);
    fSum += max(dot(N, safeNorm(vec3(-62.0,  46.0, 38.0) - v_worldPos)), 0.0);
    fSum += max(dot(N, safeNorm(vec3( 62.0, -46.0, 38.0) - v_worldPos)), 0.0);
    fSum += max(dot(N, safeNorm(vec3(-62.0, -46.0, 38.0) - v_worldPos)), 0.0);
    sunContrib += floodTint * ((fSum * 0.25) * 0.42 * nightFactor);
  }

  vec3 lit = albedo * (ambient + sunContrib + materialParams.y * 0.4) + vec3(spec) * lightColorAndWet.xyz;
#endif

  // Player ground selection rings on pitch turf
  if (v_worldPos.z < 0.08 && N.z > 0.92) {
    if (ringPos0.z > 0.5) {
      float d = length(v_worldPos.xy - ringPos0.xy);
      float outerBand = smoothstep(0.62, 0.72, d) * (1.0 - smoothstep(0.88, 0.98, d));
      float coreLine = smoothstep(0.69, 0.74, d) * (1.0 - smoothstep(0.82, 0.87, d));
      float innerDisc = (1.0 - smoothstep(0.50, 0.75, d)) * 0.14;
      float alpha = clamp(outerBand * 0.55 + coreLine * 0.95 + innerDisc, 0.0, 0.96);
      lit = mix(lit, ringColor0.xyz * (1.25 + coreLine * 0.35), alpha);
    }
    if (ringPos1.z > 0.5) {
      float d = length(v_worldPos.xy - ringPos1.xy);
      float outerBand = smoothstep(0.62, 0.72, d) * (1.0 - smoothstep(0.88, 0.98, d));
      float coreLine = smoothstep(0.69, 0.74, d) * (1.0 - smoothstep(0.82, 0.87, d));
      float innerDisc = (1.0 - smoothstep(0.50, 0.75, d)) * 0.14;
      float alpha = clamp(outerBand * 0.55 + coreLine * 0.95 + innerDisc, 0.0, 0.96);
      lit = mix(lit, ringColor1.xyz * (1.25 + coreLine * 0.35), alpha);
    }
  }

#ifdef GF_ANDROID_LITE_FS
  lit = clamp(lit * materialParams.z, vec3(0.0), vec3(8.0));
  vec3 graded = lit / (1.0 + lit * 0.45);
  fragColor = vec4(clamp(graded, 0.0, 1.0), 1.0);
#else
  float dist = length(cameraPosAndFogScale.xyz - v_worldPos);
  float fogBase = max(dist * skyColorAndFog.w * max(cameraPosAndFogScale.w, 0.0) * 0.0085, 0.0);
#ifdef GF_MOBILE_FAST_FS
  float fogAmt = (fogBase > 1e-5) ? clamp(fogBase / (1.0 + fogBase), 0.0, 0.50) : 0.0;
#else
  float fogAmt = (fogBase > 1e-5) ? clamp(1.0 - exp(-pow(fogBase, 1.35)), 0.0, 0.55) : 0.0;
#endif
  lit = mix(lit, skyColorAndFog.xyz, fogAmt);

  // Filmic tone-mapping & saturation balance
  lit = clamp(lit, vec3(0.0), vec3(12.0));
  lit *= materialParams.z;
  vec3 graded = (lit * (2.51 * lit + 0.03)) / (lit * (2.43 * lit + 0.59) + 0.14);
  float lum = dot(graded, vec3(0.2126, 0.7152, 0.0722));
  graded = mix(vec3(lum), graded, materialParams.w);

  fragColor = vec4(clamp(graded, 0.0, 1.0), 1.0);
#endif
}
)";

constexpr const char* kCrowdVsSrc = GF_GLSL_HEADER R"(
uniform mat4 viewMatrix;
uniform mat4 projectionMatrix;
uniform vec4 timeSec;
uniform vec4 homeColor1;
uniform vec4 homeColor2;

in vec3 position;
in vec3 normal;
in float partId;
in vec4 instPosScale;
in vec4 instColPhase;

out vec3 v_color;
out vec3 v_normal;
out vec3 v_worldPos;

void main() {
  float scale = instPosScale.w;
  float phase = instColPhase.w;
  float choreo = clamp(homeColor1.w, 0.0, 1.0);
  vec2 toCenter = normalize(-instPosScale.xy + vec2(1e-4, 0.0));
  vec2 right = vec2(-toCenter.y, toCenter.x);

  vec3 localPos = position * scale;
  float waveAmp = mix(0.055, 0.15, choreo);
  float wave = sin(timeSec.x * mix(4.2, 6.8, choreo) + phase) * waveAmp +
               sin(timeSec.x * 1.9 + phase * 0.7) * 0.025;
  localPos.z += max(0.0, wave);

  vec3 worldPos = instPosScale.xyz;
  worldPos.xy += right * localPos.x + toCenter * localPos.y;
  worldPos.z += localPos.z;

  vec3 worldNormal;
  worldNormal.xy = right * normal.x + toCenter * normal.y;
  worldNormal.z = normal.z;

  if (partId < 0.5) {
    float cardBand = step(0.5, fract((instPosScale.x + instPosScale.y) * 0.12 + timeSec.x * 0.35));
    vec3 choreoCard = mix(homeColor1.rgb, homeColor2.rgb, cardBand);
    v_color = mix(instColPhase.rgb, choreoCard, choreo * 0.88);
  } else if (partId < 1.5) {
    v_color = vec3(0.84, 0.67, 0.54);
  } else {
    v_color = vec3(0.14, 0.12, 0.11);
  }
  v_normal = normalize(worldNormal);
  v_worldPos = worldPos;
  gl_Position = projectionMatrix * viewMatrix * vec4(worldPos, 1.0);
}
)";

constexpr const char* kCrowdFsSrc = GF_GLSL_HEADER R"(
uniform vec4 lightColorAndExp;
uniform vec4 skyAmbientAndNight;
uniform vec4 skyColorAndFog;
uniform vec4 cameraPosAndSat;

in vec3 v_color;
in vec3 v_normal;
in vec3 v_worldPos;
out vec4 fragColor;

void main() {
  float nLen = length(v_normal);
  vec3 N = nLen > 1e-6 ? v_normal / nLen : vec3(0.0, 0.0, 1.0);
  float hemi = N.z * 0.5 + 0.5;
  vec3 col = v_color * (skyAmbientAndNight.xyz * mix(0.45, 0.25, skyAmbientAndNight.w) +
                        lightColorAndExp.xyz * (0.45 + 0.55 * hemi));
  float dist = length(cameraPosAndSat.xyz - v_worldPos);
  float fogBase = max(dist * skyColorAndFog.w * 0.0085, 0.0);
  float fogAmt = (fogBase > 1e-5) ? clamp(1.0 - exp(-pow(fogBase, 1.35)), 0.0, 0.55) : 0.0;
  col = mix(col, skyColorAndFog.xyz, fogAmt) * lightColorAndExp.w;
  col = clamp(col, vec3(0.0), vec3(12.0));
  col = (col * (2.51 * col + 0.03)) / (col * (2.43 * col + 0.59) + 0.14);
  fragColor = vec4(clamp(col, 0.0, 1.0), 1.0);
}
)";
#endif

struct SokolTexEntry {
  sg_image img{SG_INVALID_ID};
  int width = 1;
  int height = 1;
  bool repeat = true;
  bool mipmaps = false;
  bool filter = true;
  bool hasMipData = false;
  bool isDynamic = false;
  uint64_t lastUpdateFrame = 0;
};

struct SokolVbEntry {
  sg_buffer vb{SG_INVALID_ID};
  sg_buffer ib{SG_INVALID_ID};
  sg_buffer skinVb{SG_INVALID_ID};
  int vertexCount = 0;
  int indexCount = 0;
  int planeBytes = 0;
  int skinWeightsOffsetBytes = 0;
  bool hasSkinning = false;
  bool isDynamic = false;
  size_t capacityBytes = 0;
  uint64_t lastUpdateFrame = 0;
};

#ifdef _WIN32
static void SafeReleaseCom(IUnknown* p) {
  if (p)
    p->Release();
}

static bool CreateD3D11Targets(SokolD3D11State* st, int w, int h);
static void DestroyD3D11Targets(SokolD3D11State* st);
#endif

#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__) && \
    !(defined(__APPLE__) && TARGET_OS_IOS)
void ComputeDesktopWindowSize(SDL_Window* win, int reqPhysW, int reqPhysH, int& outLogicalW,
                              int& outLogicalH) {
  SDL_DisplayID disp = win ? SDL_GetDisplayForWindow(win) : 0;
  if (!disp) {
    disp = SDL_GetPrimaryDisplay();
  }
  const SDL_DisplayMode* dm = disp ? SDL_GetDesktopDisplayMode(disp) : nullptr;
  float density = win ? SDL_GetWindowDisplayScale(win) : 0.0f;
  if (density <= 0.0f) {
    density = (dm && dm->pixel_density > 0.0f) ? dm->pixel_density : 1.0f;
  }
  const int safeW = (reqPhysW > 0) ? reqPhysW : 1280;
  const int safeH = (reqPhysH > 0) ? reqPhysH : 720;
  int lw = std::max(640, static_cast<int>(std::lround(static_cast<float>(safeW) / density)));
  int lh = std::max(360, static_cast<int>(std::lround(static_cast<float>(safeH) / density)));

  SDL_Rect usable{0, 0, 0, 0};
  if (disp && SDL_GetDisplayUsableBounds(disp, &usable) && usable.w >= 640 && usable.h >= 360) {
    if (lw >= usable.w - 8 || lh >= usable.h - 8) {
      const float aspect = static_cast<float>(safeW) / static_cast<float>(safeH);
      int fitW = static_cast<int>(std::lround(static_cast<float>(usable.w) * 0.88f));
      int fitH = static_cast<int>(std::lround(static_cast<float>(fitW) / aspect));
      if (fitH > static_cast<int>(std::lround(static_cast<float>(usable.h) * 0.88f))) {
        fitH = static_cast<int>(std::lround(static_cast<float>(usable.h) * 0.88f));
        fitW = static_cast<int>(std::lround(static_cast<float>(fitH) * aspect));
      }
      lw = std::clamp(fitW, 640, usable.w);
      lh = std::clamp(fitH, 360, usable.h);
    }
  }
  outLogicalW = lw;
  outLogicalH = lh;
}
#endif

}  // namespace

#ifdef _WIN32
struct SokolD3D11State {
  ID3D11Device* device = nullptr;
  ID3D11DeviceContext* context = nullptr;
  IDXGISwapChain* swapChain = nullptr;
  ID3D11RenderTargetView* rtv = nullptr;
  ID3D11Texture2D* depthTex = nullptr;
  ID3D11DepthStencilView* dsv = nullptr;
  int width = 1;
  int height = 1;
};

namespace {
static void DestroyD3D11Targets(SokolD3D11State* st) {
  if (!st)
    return;
  if (st->context)
    st->context->OMSetRenderTargets(0, nullptr, nullptr);
  SafeReleaseCom(st->dsv);
  st->dsv = nullptr;
  SafeReleaseCom(st->depthTex);
  st->depthTex = nullptr;
  SafeReleaseCom(st->rtv);
  st->rtv = nullptr;
}

static bool CreateD3D11Targets(SokolD3D11State* st, int w, int h) {
  if (!st || !st->device || !st->swapChain)
    return false;
  const int tw = std::max(1, w);
  const int th = std::max(1, h);

  ID3D11Texture2D* backBuffer = nullptr;
  HRESULT hr = st->swapChain->GetBuffer(0, __uuidof(ID3D11Texture2D),
                                        reinterpret_cast<void**>(&backBuffer));
  if (FAILED(hr) || !backBuffer)
    return false;
  hr = st->device->CreateRenderTargetView(backBuffer, nullptr, &st->rtv);
  backBuffer->Release();
  if (FAILED(hr) || !st->rtv)
    return false;

  D3D11_TEXTURE2D_DESC dsd{};
  dsd.Width = static_cast<UINT>(tw);
  dsd.Height = static_cast<UINT>(th);
  dsd.MipLevels = 1;
  dsd.ArraySize = 1;
  dsd.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
  dsd.SampleDesc.Count = 1;
  dsd.Usage = D3D11_USAGE_DEFAULT;
  dsd.BindFlags = D3D11_BIND_DEPTH_STENCIL;
  hr = st->device->CreateTexture2D(&dsd, nullptr, &st->depthTex);
  if (FAILED(hr) || !st->depthTex)
    return false;

  hr = st->device->CreateDepthStencilView(st->depthTex, nullptr, &st->dsv);
  if (FAILED(hr) || !st->dsv)
    return false;

  st->width = tw;
  st->height = th;
  return true;
}

static const void* D3D11RtvCb(void* userData) {
  auto* st = static_cast<SokolD3D11State*>(userData);
  return st ? static_cast<const void*>(st->rtv) : nullptr;
}

static const void* D3D11DsvCb(void* userData) {
  auto* st = static_cast<SokolD3D11State*>(userData);
  return st ? static_cast<const void*>(st->dsv) : nullptr;
}
}  // namespace
#endif

struct SokolBackendState {
  sg_shader shdOverlay{SG_INVALID_ID};
  sg_pipeline pipOverlay{SG_INVALID_ID};
  sg_buffer overlayVb{SG_INVALID_ID};

  sg_shader shdSceneStatic{SG_INVALID_ID};
  sg_shader shdSceneSkinned{SG_INVALID_ID};
  sg_pipeline pipSceneStaticCull{SG_INVALID_ID};
  sg_pipeline pipSceneStaticNoCull{SG_INVALID_ID};
  sg_pipeline pipSceneSkinnedCull{SG_INVALID_ID};
  sg_pipeline pipSkybox{SG_INVALID_ID};

  sg_shader shdCrowd{SG_INVALID_ID};
  sg_pipeline pipCrowd{SG_INVALID_ID};
  sg_buffer crowdMeshVb{SG_INVALID_ID};
  sg_buffer crowdInstVb{SG_INVALID_ID};

  sg_image whiteImg{SG_INVALID_ID};
  // Samplers keyed by (filter << 2) | (repeat << 1) | hasMips
  sg_sampler samplers[8]{};

  std::map<int, SokolTexEntry> textures;
  std::map<int, SokolVbEntry> vertexBuffers;
  std::vector<sg_image> deferredDestroyImages;
  std::vector<sg_buffer> deferredDestroyBuffers;
};

SokolRenderer3D::SokolRenderer3D() : sgState(std::make_unique<SokolBackendState>()) {}

SokolRenderer3D::~SokolRenderer3D() {}

void SokolRenderer3D::FlushDeferredDestroys() {
  for (sg_image img : sgState->deferredDestroyImages) {
    if (img.id != SG_INVALID_ID) {
      sg_destroy_image(img);
    }
  }
  sgState->deferredDestroyImages.clear();

  for (sg_buffer buf : sgState->deferredDestroyBuffers) {
    if (buf.id != SG_INVALID_ID) {
      sg_destroy_buffer(buf);
    }
  }
  sgState->deferredDestroyBuffers.clear();
#ifdef GF_USE_RMLUI
  RmlUiManager::GetInstance().FlushDeferredDestroysOnRenderThread();
#endif
}

void SokolRenderer3D::RefreshDrawableSize() {
  if (!window) {
    return;
  }
  int dw = 0;
  int dh = 0;
  SDL_GetWindowSizeInPixels(window, &dw, &dh);
  if (dw > 0 && dh > 0) {
    drawable_width = dw;
    drawable_height = dh;
    SDL_Rect safeRect{0, 0, dw, dh};
    int winW = dw;
    int winH = dh;
    SDL_GetWindowSize(window, &winW, &winH);
    if (!SDL_GetWindowSafeArea(window, &safeRect)) {
      safeRect = {0, 0, std::max(1, winW), std::max(1, winH)};
    }
    const int curWinW = std::max(1, winW);
    const int curWinH = std::max(1, winH);
    if (dw != lastMetricsDw_ || dh != lastMetricsDh_ || curWinW != lastMetricsWinW_ ||
        curWinH != lastMetricsWinH_ || safeRect.x != lastMetricsSafe_.x ||
        safeRect.y != lastMetricsSafe_.y || safeRect.w != lastMetricsSafe_.w ||
        safeRect.h != lastMetricsSafe_.h) {
      lastMetricsDw_ = dw;
      lastMetricsDh_ = dh;
      lastMetricsWinW_ = curWinW;
      lastMetricsWinH_ = curWinH;
      lastMetricsSafe_ = safeRect;
      UserEventManager::GetInstance().UpdateWindowMetrics(curWinW, curWinH, safeRect.x, safeRect.y,
                                                          safeRect.w, safeRect.h);
#ifdef GF_USE_RMLUI
      RmlUiManager::GetInstance().OnResizeOnRenderThread(dw, dh, curWinW, curWinH, safeRect);
#endif
    }
#ifdef _WIN32
    if (d3d11State && d3d11State->swapChain &&
        (d3d11State->width != dw || d3d11State->height != dh)) {
      DestroyD3D11Targets(d3d11State);
      d3d11State->swapChain->ResizeBuffers(0, static_cast<UINT>(dw), static_cast<UINT>(dh),
                                           DXGI_FORMAT_UNKNOWN, 0);
      CreateD3D11Targets(d3d11State, dw, dh);
    }
#elif defined(__APPLE__)
    if (metalState) {
      SokolMetalResize(metalState, dw, dh);
    }
#endif
  }
}

bool SokolRenderer3D::ShouldDeferDestroy() const {
#ifdef __EMSCRIPTEN__
  return framePassOpen || !deferredViews_.empty() || !deferredOverlay2D_.empty();
#else
  return framePassOpen;
#endif
}

void SokolRenderer3D::EnsureFramePassOpen(const float clearRgba[4]) {
  if (appInBackground || framePassOpen) {
    return;
  }
  RefreshDrawableSize();
#ifdef GF_USE_RMLUI
  RmlUiManager::GetInstance().PrepareFrameOnRenderThread(drawable_width, drawable_height);
#endif
  sg_pass_action action{};
  action.colors[0].load_action = SG_LOADACTION_CLEAR;
  action.colors[0].store_action = SG_STOREACTION_STORE;
  action.colors[0].clear_value = {clearRgba[0], clearRgba[1], clearRgba[2], clearRgba[3]};
  action.depth.load_action = SG_LOADACTION_CLEAR;
  action.depth.store_action = SG_STOREACTION_DONTCARE;
  action.depth.clear_value = 1.0f;
  action.stencil.load_action = SG_LOADACTION_DONTCARE;
  action.stencil.store_action = SG_STOREACTION_DONTCARE;
  sg_begin_default_pass(&action, drawable_width, drawable_height);
  framePassOpen = true;
}

void SokolRenderer3D::SwapBuffers() {
  if (!window || !sg_isvalid()) {
    return;
  }
  if (appInBackground) {
    if (framePassOpen) {
      sg_end_pass();
      sg_commit();
      ++renderFrameCounter_;
      framePassOpen = false;
    }
    FlushDeferredDestroys();
    return;
  }
  const uint64_t workStartPerf = SDL_GetPerformanceCounter();
#ifdef __EMSCRIPTEN__
  const bool hasRml =
#ifdef GF_USE_RMLUI
      RmlUiManager::GetInstance().HasVisibleDocuments();
#else
      false;
#endif
  const bool hasWork = !deferredViews_.empty() || !deferredOverlay2D_.empty() || hasRml;
  if (!hasWork) {
    if (!emscriptenHasPresentedFirstFrame_) {
      const float bg[4] = {0.02f, 0.04f, 0.08f, 1.0f};
      EnsureFramePassOpen(bg);
      sg_end_pass();
      sg_commit();
      ++renderFrameCounter_;
      framePassOpen = false;
      SDL_GL_SwapWindow(window);
      emscriptenHasPresentedFirstFrame_ = true;
    }
    FlushDeferredDestroys();
    return;
  }
  for (const auto& dv : deferredViews_) {
    ExecuteRenderViewDirect(dv.first, dv.second);
  }
  if (!deferredOverlay2D_.empty()) {
    ExecuteRenderOverlay2D(deferredOverlay2D_);
    static bool s_loggedFirstOverlay = false;
    if (!s_loggedFirstOverlay && drawable_width > 1 && drawable_height > 1) {
      s_loggedFirstOverlay = true;
      unsigned char px[4] = {0, 0, 0, 0};
      glReadPixels(drawable_width / 2, drawable_height / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
      const GLenum glErr = glGetError();
      Log(e_Notice, "SokolRenderer3D", "FirstOverlayFrame",
          "overlayCount=" + std::to_string(deferredOverlay2D_.size()) +
              " pxCenter=(" + std::to_string(px[0]) + "," + std::to_string(px[1]) + "," +
              std::to_string(px[2]) + "," + std::to_string(px[3]) + ") glErr=" +
              std::to_string(static_cast<unsigned int>(glErr)));
    }
  }
  deferredViews_.clear();
  deferredOverlay2D_.clear();
#else
  if (!framePassOpen) {
    const float bg[4] = {0.02f, 0.04f, 0.08f, 1.0f};
    EnsureFramePassOpen(bg);
  }
#endif
#ifdef GF_USE_RMLUI
  if (RmlUiManager::GetInstance().HasVisibleDocuments()) {
    const float bg[4] = {0.02f, 0.04f, 0.08f, 1.0f};
    EnsureFramePassOpen(bg);
    RefreshDrawableSize();
    sg_apply_viewport(0, 0, drawable_width, drawable_height, true);
    RmlUiManager::GetInstance().RenderOnRenderThread(drawable_width, drawable_height);
  }
#endif
  sg_end_pass();
  sg_commit();
  ++renderFrameCounter_;
  framePassOpen = false;
  FlushDeferredDestroys();
#ifdef GF_USE_RMLUI
  {
    const uint64_t workEndPerf = SDL_GetPerformanceCounter();
    const uint64_t freq = std::max<uint64_t>(1, SDL_GetPerformanceFrequency());
    const double workMs =
        static_cast<double>(workEndPerf - workStartPerf) * 1000.0 / static_cast<double>(freq);
    RmlUiManager::GetInstance().ReportRenderTimingOnRenderThread(workMs);
  }
#endif
#ifdef _WIN32
  if (d3d11State && d3d11State->swapChain) {
    d3d11State->swapChain->Present(vsyncEnabled ? 1 : 0, 0);
  }
#elif defined(__APPLE__)
  if (metalState) {
    SokolMetalPresent(metalState);
  }
#else
  if (context) {
    SDL_GL_SwapWindow(window);
  }
#endif
#ifdef __EMSCRIPTEN__
  emscriptenHasPresentedFirstFrame_ = true;
#endif
}

bool SokolRenderer3D::RenderViewDirect(int viewID, const ViewBuffer& buffer) {
  if (viewID < 0 || viewID >= static_cast<int>(views.size())) {
    return true;
  }
#ifdef __EMSCRIPTEN__
  deferredViews_.emplace_back(viewID, buffer);
  return true;
#else
  ExecuteRenderViewDirect(viewID, buffer);
  return true;
#endif
}

void SokolRenderer3D::ExecuteRenderViewDirect(int viewID, const ViewBuffer& buffer) {
  if (appInBackground || viewID < 0 || viewID >= static_cast<int>(views.size())) {
    return;
  }
  RefreshDrawableSize();
  const View& view = views[viewID];
  const AtmosphereParams atmo = GetAtmosphereParams();

  const float clearColor[4] = {
      static_cast<float>(atmo.skyColor.coords[0]),
      static_cast<float>(atmo.skyColor.coords[1]),
      static_cast<float>(atmo.skyColor.coords[2]),
      1.0f,
  };
#ifdef __EMSCRIPTEN__
  static bool s_loggedFirstMatch3D = false;
  const bool wasPassOpenBefore3D = framePassOpen;
  const size_t deferredViewCount = deferredViews_.size();
#endif
  EnsureFramePassOpen(clearColor);
#ifdef __EMSCRIPTEN__
  unsigned char pxAfterClear[4] = {0, 0, 0, 0};
  if (!s_loggedFirstMatch3D && buffer.visibleGeometry.size() >= 10 && drawable_width > 1 &&
      drawable_height > 1) {
    glReadPixels(drawable_width / 2, drawable_height / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE,
                 pxAfterClear);
  }
#endif
  int vx = 0;
  int vy = 0;
  int vw = drawable_width;
  int vh = drawable_height;
  if (!(view.x == 0 && view.y == 0 && std::abs(view.width - context_width) <= 2 &&
        std::abs(view.height - context_height) <= 2)) {
    const double sx =
        static_cast<double>(drawable_width) / static_cast<double>(std::max(1, context_width));
    const double sy =
        static_cast<double>(drawable_height) / static_cast<double>(std::max(1, context_height));
    vx = static_cast<int>(std::llround(view.x * sx));
    vy = static_cast<int>(std::llround(view.y * sy));
    vw = std::max(1, static_cast<int>(std::llround(view.width * sx)));
    vh = std::max(1, static_cast<int>(std::llround(view.height * sy)));
  }
  sg_apply_viewport(vx, vy, vw, vh, true);

  const float aspect = (vh > 0) ? (static_cast<float>(vw) / static_cast<float>(vh)) : 1.777f;
  FOV = buffer.cameraFOV;
#ifdef GF_ANDROID_LITE
  const float effectiveFarCap = std::min(buffer.cameraFarCap, 115.0f);
#else
  const float effectiveFarCap = buffer.cameraFarCap;
#endif
  const Matrix4 projMat =
      CreatePerspectiveMatrix(aspect, buffer.cameraNearCap, effectiveFarCap);
  const Matrix4& viewMat = buffer.cameraMatrix;
  FrustumPlane frustumPlanes[6];
  ExtractFrustumPlanes(projMat * viewMat, frustumPlanes);
#ifndef GF_ANDROID_LITE
  (void)frustumPlanes;
#endif
  const Vector3 camPos = viewMat.GetInverse().GetTranslation();

  // Compute main directional light from scene lights (or sensible sunlight fallback)
  Vector3 lightDir(0.45f, 0.35f, 0.82f);
  Vector3 lightColor(1.05f, 1.02f, 0.96f);
  if (!buffer.visibleLights.empty()) {
    const LightQueueEntry& l0 = buffer.visibleLights.front();
    Vector3 p = l0.position;
    if (p.GetLength() > 0.001f) {
      lightDir = p.GetNormalized();
    }
    lightColor = l0.color;
  }

  Scene3DFsUniforms fsU{};
  fsU.lightDirAndNight[0] = lightDir.coords[0];
  fsU.lightDirAndNight[1] = lightDir.coords[1];
  fsU.lightDirAndNight[2] = lightDir.coords[2];
  fsU.lightDirAndNight[3] = atmo.nightFactor;

  fsU.lightColorAndWet[0] = lightColor.coords[0];
  fsU.lightColorAndWet[1] = lightColor.coords[1];
  fsU.lightColorAndWet[2] = lightColor.coords[2];
  fsU.lightColorAndWet[3] = atmo.pitchWetness;

  fsU.skyAmbientAndInt[0] = atmo.skyAmbient.coords[0];
  fsU.skyAmbientAndInt[1] = atmo.skyAmbient.coords[1];
  fsU.skyAmbientAndInt[2] = atmo.skyAmbient.coords[2];
  fsU.skyAmbientAndInt[3] = std::max(0.28f, atmo.ambientIntensity * 2.2f);

  fsU.groundAmbientAndSpec[0] = atmo.groundAmbient.coords[0];
  fsU.groundAmbientAndSpec[1] = atmo.groundAmbient.coords[1];
  fsU.groundAmbientAndSpec[2] = atmo.groundAmbient.coords[2];
  fsU.groundAmbientAndSpec[3] = 0.15f;

  fsU.materialParams[0] = 0.25f;
  fsU.materialParams[1] = 0.0f;
  fsU.materialParams[2] = std::max(0.55f, atmo.exposure * 1.15f);
  fsU.materialParams[3] = atmo.saturationBoost;

  fsU.skyColorAndFog[0] = atmo.skyColor.coords[0];
  fsU.skyColorAndFog[1] = atmo.skyColor.coords[1];
  fsU.skyColorAndFog[2] = atmo.skyColor.coords[2];
  fsU.skyColorAndFog[3] = atmo.fogDensity;

  fsU.cameraPosAndFogScale[0] = camPos.coords[0];
  fsU.cameraPosAndFogScale[1] = camPos.coords[1];
  fsU.cameraPosAndFogScale[2] = camPos.coords[2];
  fsU.cameraPosAndFogScale[3] = 0.8f - NormalizedClamp(buffer.cameraFOV, 20.0f, 100.0f) * 0.6f;

  fsU.ringPos0[0] = atmo.ringPos[0].coords[0];
  fsU.ringPos0[1] = atmo.ringPos[0].coords[1];
  fsU.ringPos0[2] = atmo.ringActive[0];
  fsU.ringColor0[0] = atmo.ringColor[0].coords[0];
  fsU.ringColor0[1] = atmo.ringColor[0].coords[1];
  fsU.ringColor0[2] = atmo.ringColor[0].coords[2];

  fsU.ringPos1[0] = atmo.ringPos[1].coords[0];
  fsU.ringPos1[1] = atmo.ringPos[1].coords[1];
  fsU.ringPos1[2] = atmo.ringActive[1];
  fsU.ringColor1[0] = atmo.ringColor[1].coords[0];
  fsU.ringColor1[1] = atmo.ringColor[1].coords[1];
  fsU.ringColor1[2] = atmo.ringColor[1].coords[2];
  fsU.ringColor1[3] = 0.0f;

  fsU.netHomeColor1[0] = atmo.homeNetColor1.coords[0];
  fsU.netHomeColor1[1] = atmo.homeNetColor1.coords[1];
  fsU.netHomeColor1[2] = atmo.homeNetColor1.coords[2];
  fsU.netHomeColor2[0] = atmo.homeNetColor2.coords[0];
  fsU.netHomeColor2[1] = atmo.homeNetColor2.coords[1];
  fsU.netHomeColor2[2] = atmo.homeNetColor2.coords[2];
  fsU.netAwayColor1[0] = atmo.awayNetColor1.coords[0];
  fsU.netAwayColor1[1] = atmo.awayNetColor1.coords[1];
  fsU.netAwayColor1[2] = atmo.awayNetColor1.coords[2];
  fsU.netAwayColor2[0] = atmo.awayNetColor2.coords[0];
  fsU.netAwayColor2[1] = atmo.awayNetColor2.coords[1];
  fsU.netAwayColor2[2] = atmo.awayNetColor2.coords[2];

  auto bindTextureForSlot = [&](int texId, sg_bindings& bind) {
    auto it = sgState->textures.find(texId);
    if (it != sgState->textures.end() && it->second.img.id != SG_INVALID_ID) {
      const int smpKey = (it->second.filter ? 4 : 0) | (it->second.repeat ? 2 : 0) |
                         (it->second.hasMipData ? 1 : 0);
      bind.fs.images[0] = it->second.img;
      bind.fs.samplers[0] = sgState->samplers[smpKey];
    } else {
      bind.fs.images[0] = sgState->whiteImg;
      bind.fs.samplers[0] = sgState->samplers[4];  // linear clamp, no mips
    }
  };

#ifdef __EMSCRIPTEN__
  std::string firstWhiteChunk = "none";
#endif
  auto drawQueue = [&](const std::deque<VertexBufferQueueEntry>& queue, bool skyboxPass) -> int {
    int drawnChunks = 0;
#ifdef __EMSCRIPTEN__
    int validTexChunks = 0;
    int whiteFallbackChunks = 0;
#endif
    Scene3DVsUniforms vsU{};
    PackMatrix4ColumnMajor(viewMat, vsU.viewMatrix);
    PackMatrix4ColumnMajor(projMat, vsU.projectionMatrix);
    if (skyboxPass) {
      Matrix4 skyView = viewMat;
      skyView.SetTranslation(Vector3(0, 0, 0));
      PackMatrix4ColumnMajor(skyView, vsU.viewMatrix);
    }

    for (const auto& entry : queue) {
      if (!entry.vertexBuffer) {
        continue;
      }
      VertexBuffer* vbRes = entry.vertexBuffer->GetResource();
      if (!vbRes) {
        continue;
      }
      const int vbId = vbRes->GetVaoID();
      auto vbIt = sgState->vertexBuffers.find(vbId);
      if (vbIt == sgState->vertexBuffers.end()) {
        continue;
      }
      const SokolVbEntry& vbEntry = vbIt->second;
      if (vbEntry.vb.id == SG_INVALID_ID || vbEntry.ib.id == SG_INVALID_ID ||
          vbEntry.indexCount <= 0) {
        continue;
      }

      const bool useSkin = !skyboxPass &&
                           (!entry.skinJointPoses.empty() || !entry.skinMatrices.empty()) &&
                           vbEntry.hasSkinning && vbEntry.skinVb.id != SG_INVALID_ID;
#ifdef GF_ANDROID_LITE
      if (!skyboxPass) {
        if (useSkin) {
          AABB playerBox;
          playerBox.SetMinXYZ(entry.position + Vector3(-1.35f, -1.35f, -0.2f));
          playerBox.SetMaxXYZ(entry.position + Vector3(1.35f, 1.35f, 2.35f));
          if (!IsWorldAabbVisible(frustumPlanes, playerBox, 0.5f)) {
            continue;
          }
        } else {
          if (!IsWorldAabbVisible(frustumPlanes, entry.aabb, 0.6f)) {
            continue;
          }
        }
      }
#endif
      sg_pipeline pip = skyboxPass
                            ? sgState->pipSkybox
                            : (useSkin ? sgState->pipSceneSkinnedCull : sgState->pipSceneStaticCull);
      if (pip.id == SG_INVALID_ID || sg_query_pipeline_state(pip) != SG_RESOURCESTATE_VALID) {
        continue;
      }
      sg_pipeline activePip = pip;
      sg_apply_pipeline(activePip);

      Matrix4 modelMat;
      modelMat.Construct(entry.position, Vector3(1, 1, 1), entry.rotation);
      PackMatrix4ColumnMajor(modelMat, vsU.modelMatrix);
      vsU.useSkinning[0] = useSkin ? 1.0f : 0.0f;
      sg_apply_uniforms(SG_SHADERSTAGE_VS, 0, SG_RANGE(vsU));

      if (useSkin) {
        Scene3DSkinningUniforms skinU{};
        if (!entry.skinJointPoses.empty()) {
          const size_t cnt = std::min<size_t>(entry.skinJointPoses.size(), 32u);
          for (size_t i = 0; i < cnt; ++i) {
            std::memcpy(&skinU.jointRots[i * 4], entry.skinJointPoses[i].rot, 4 * sizeof(float));
            std::memcpy(&skinU.jointTrans[i * 4], entry.skinJointPoses[i].trans, 4 * sizeof(float));
          }
        } else {
          const size_t cnt = std::min<size_t>(entry.skinMatrices.size(), 32u);
          for (size_t i = 0; i < cnt; ++i) {
            const Matrix4& m = entry.skinMatrices[i];
            Quaternion q;
            q.Set(Matrix3(m));
            skinU.jointRots[i * 4 + 0] = static_cast<float>(q.elements[0]);
            skinU.jointRots[i * 4 + 1] = static_cast<float>(q.elements[1]);
            skinU.jointRots[i * 4 + 2] = static_cast<float>(q.elements[2]);
            skinU.jointRots[i * 4 + 3] = static_cast<float>(q.elements[3]);
            skinU.jointTrans[i * 4 + 0] = static_cast<float>(m.elements[3]);
            skinU.jointTrans[i * 4 + 1] = static_cast<float>(m.elements[7]);
            skinU.jointTrans[i * 4 + 2] = static_cast<float>(m.elements[11]);
            skinU.jointTrans[i * 4 + 3] = 0.0f;
          }
        }
        sg_apply_uniforms(SG_SHADERSTAGE_VS, 1, SG_RANGE(skinU));
      }

      sg_bindings bind{};
      for (int a = 0; a < 3; ++a) {
        bind.vertex_buffers[a] = vbEntry.vb;
        bind.vertex_buffer_offsets[a] = vbEntry.planeBytes * a;
      }
      if (useSkin) {
        bind.vertex_buffers[3] = vbEntry.skinVb;
        bind.vertex_buffer_offsets[3] = 0;
        bind.vertex_buffers[4] = vbEntry.skinVb;
        bind.vertex_buffer_offsets[4] = vbEntry.skinWeightsOffsetBytes;
      }
      bind.index_buffer = vbEntry.ib;

      for (const auto& idxChunk : entry.vertexBufferIndices) {
        if (idxChunk.size <= 0) {
          continue;
        }
#ifdef GF_ANDROID_LITE
        if (!skyboxPass && !useSkin && idxChunk.hasLocalAabb &&
            entry.vertexBufferIndices.size() > 1) {
          const AABB chunkWorldAabb = (idxChunk.localAabb * entry.rotation) + entry.position;
          if (!IsWorldAabbVisible(frustumPlanes, chunkWorldAabb, 0.75f)) {
            continue;
          }
        }
#endif
        int texId = 0;
        bool isGoalNet = false;
        if (idxChunk.material.diffuseTexture) {
          texId = idxChunk.material.diffuseTexture->GetResource()->GetID();
          const std::string& texIdent = idxChunk.material.diffuseTexture->GetIdentString();
          isGoalNet = (texIdent.find("goalnetting") != std::string::npos);
        }
        sg_pipeline desiredPip = activePip;
        if (isGoalNet && !skyboxPass) {
          desiredPip = sgState->pipSceneStaticNoCull;
        } else if (!isGoalNet && !skyboxPass && !useSkin) {
          desiredPip = sgState->pipSceneStaticCull;
        }
        if (desiredPip.id != activePip.id) {
          if (desiredPip.id == SG_INVALID_ID ||
              sg_query_pipeline_state(desiredPip) != SG_RESOURCESTATE_VALID) {
            continue;
          }
          sg_apply_pipeline(desiredPip);
          sg_apply_uniforms(SG_SHADERSTAGE_VS, 0, SG_RANGE(vsU));
          activePip = desiredPip;
        }
        bindTextureForSlot(texId, bind);
#ifdef __EMSCRIPTEN__
        if (bind.fs.images[0].id == sgState->whiteImg.id) {
          ++whiteFallbackChunks;
        } else {
          ++validTexChunks;
        }
#endif
        sg_apply_bindings(&bind);

        const bool isPlayerOrBall =
            (vsU.useSkinning[0] > 0.5f) ||
            (idxChunk.material.diffuseTexture &&
             idxChunk.material.diffuseTexture->GetIdentString().find("ball") != std::string::npos);
        fsU.groundAmbientAndSpec[3] = isPlayerOrBall ? idxChunk.material.specular_amount : 0.0f;
        fsU.materialParams[0] = isPlayerOrBall ? idxChunk.material.shininess : 0.02f;
        fsU.materialParams[1] = static_cast<float>(idxChunk.material.self_illumination.coords[0]);
        fsU.ringPos0[3] = isGoalNet ? 1.0f : 0.0f;
        fsU.ringColor1[3] = skyboxPass ? 1.0f : 0.0f;
        sg_apply_uniforms(SG_SHADERSTAGE_FS, 0, SG_RANGE(fsU));

        ++drawnChunks;
        sg_draw(idxChunk.startIndex, idxChunk.size, 1);
#ifdef __EMSCRIPTEN__
        if (!s_loggedFirstMatch3D && !skyboxPass && queue.size() >= 10 &&
            firstWhiteChunk == "none" && drawable_width > 1 && drawable_height > 1) {
          unsigned char chk[4] = {0, 0, 0, 0};
          glReadPixels(drawable_width / 2, drawable_height / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE,
                       chk);
          if (chk[0] >= 250 && chk[1] >= 250 && chk[2] >= 250) {
            const std::string ident = idxChunk.material.diffuseTexture
                                          ? idxChunk.material.diffuseTexture->GetIdentString()
                                          : std::string("<null>");
            auto tit = sgState->textures.find(texId);
            const int tw = (tit != sgState->textures.end()) ? tit->second.width : 0;
            const int th = (tit != sgState->textures.end()) ? tit->second.height : 0;
            const int tm = (tit != sgState->textures.end() && tit->second.hasMipData) ? 1 : 0;
            firstWhiteChunk = ident + "(id=" + std::to_string(texId) + "," + std::to_string(tw) +
                              "x" + std::to_string(th) + ",mip=" + std::to_string(tm) +
                              ",skin=" + std::to_string(useSkin ? 1 : 0) +
                              ",si=" + std::to_string(fsU.materialParams[1]) +
                              ",sp=" + std::to_string(fsU.groundAmbientAndSpec[3]) + ")";
          }
        }
#endif
      }
    }
    return drawnChunks;
  };

  int drawnChunksTotal = 0;
  if (!buffer.skyboxes.empty()) {
    drawnChunksTotal += drawQueue(buffer.skyboxes, true);
  }
  if (!buffer.visibleGeometry.empty()) {
    drawnChunksTotal += drawQueue(buffer.visibleGeometry, false);
  }
  (void)drawnChunksTotal;

#ifdef __EMSCRIPTEN__
  unsigned char pxAfterGeom[4] = {0, 0, 0, 0};
  if (!s_loggedFirstMatch3D && buffer.visibleGeometry.size() >= 10 && drawable_width > 1 &&
      drawable_height > 1) {
    glReadPixels(drawable_width / 2, drawable_height / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE,
                 pxAfterGeom);
  }
#endif

#ifndef __EMSCRIPTEN__
  RenderInstancedCrowd(
      projMat, viewMat,
      static_cast<float>(EnvironmentManager::GetInstance().GetTime_ms() % 1000000) * 0.001f);
#endif

#ifdef __EMSCRIPTEN__
  if (!s_loggedFirstMatch3D && buffer.visibleGeometry.size() >= 10 && drawable_width > 1 &&
      drawable_height > 1) {
    s_loggedFirstMatch3D = true;
    int validTexTotal = 0;
    int whiteFallbackTotal = 0;
    std::string firstMissInfo = "none";
    for (const auto& entry : buffer.visibleGeometry) {
      for (const auto& idxChunk : entry.vertexBufferIndices) {
        if (idxChunk.size <= 0) {
          continue;
        }
        int texId = idxChunk.material.diffuseTexture
                        ? idxChunk.material.diffuseTexture->GetResource()->GetID()
                        : 0;
        auto it = sgState->textures.find(texId);
        if (it != sgState->textures.end() && it->second.img.id != SG_INVALID_ID) {
          ++validTexTotal;
        } else {
          ++whiteFallbackTotal;
          if (firstMissInfo == "none") {
            const std::string ident = idxChunk.material.diffuseTexture
                                          ? idxChunk.material.diffuseTexture->GetIdentString()
                                          : std::string("<null>");
            firstMissInfo = ident + "(id=" + std::to_string(texId) +
                            ",inMap=" + std::to_string(it != sgState->textures.end() ? 1 : 0) +
                            ",img=" +
                            std::to_string(it != sgState->textures.end() ? it->second.img.id : 0) +
                            ")";
          }
        }
      }
    }
    unsigned char px[4] = {0, 0, 0, 0};
    unsigned char px200[4] = {0, 0, 0, 0};
    glReadPixels(drawable_width / 2, drawable_height / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    glReadPixels(std::min(200, drawable_width - 1), std::min(200, drawable_height - 1), 1, 1,
                 GL_RGBA, GL_UNSIGNED_BYTE, px200);
    const GLenum glErr = glGetError();
    Log(e_Warning, "SokolRenderer3D", "FirstMatch3DFrame",
        "viewID=" + std::to_string(viewID) + " vp=" + std::to_string(vx) + "," +
            std::to_string(vy) + "," + std::to_string(vw) + "x" + std::to_string(vh) +
            " drawable=" + std::to_string(drawable_width) + "x" +
            std::to_string(drawable_height) +
            " shdS=" + std::to_string(static_cast<int>(sg_query_shader_state(sgState->shdSceneStatic))) +
            " shdK=" + std::to_string(static_cast<int>(sg_query_shader_state(sgState->shdSceneSkinned))) +
            " pipS=" + std::to_string(static_cast<int>(sg_query_pipeline_state(sgState->pipSceneStaticCull))) +
            " sky=" + std::to_string(buffer.skyboxes.size()) +
            " lights=" + std::to_string(buffer.visibleLights.size()) +
            " geom=" + std::to_string(buffer.visibleGeometry.size()) +
            " drawnChunks=" + std::to_string(drawnChunksTotal) +
            " validTex=" + std::to_string(validTexTotal) +
            " whiteFallbacks=" + std::to_string(whiteFallbackTotal) +
            " texMapSize=" + std::to_string(sgState->textures.size()) +
            " miss=" + firstMissInfo +
            " crowd=" + std::to_string(crowdInstanceCount) +
            " cam=(" + std::to_string(camPos.coords[0]) + "," +
            std::to_string(camPos.coords[1]) + "," + std::to_string(camPos.coords[2]) + ")" +
            " fov=" + std::to_string(buffer.cameraFOV) +
            " nearFar=(" + std::to_string(buffer.cameraNearCap) + "," +
            std::to_string(buffer.cameraFarCap) + ")" +
            " exp=" + std::to_string(fsU.materialParams[2]) +
            " clear=(" + std::to_string(clearColor[0]) + "," + std::to_string(clearColor[1]) +
            "," + std::to_string(clearColor[2]) + ")" +
            " wasOpen=" + std::to_string(wasPassOpenBefore3D ? 1 : 0) +
            " views=" + std::to_string(deferredViewCount) +
            " pxClear=(" + std::to_string(pxAfterClear[0]) + "," +
            std::to_string(pxAfterClear[1]) + "," + std::to_string(pxAfterClear[2]) + "," +
            std::to_string(pxAfterClear[3]) + ")" +
            " pxGeom=(" + std::to_string(pxAfterGeom[0]) + "," +
            std::to_string(pxAfterGeom[1]) + "," + std::to_string(pxAfterGeom[2]) + "," +
            std::to_string(pxAfterGeom[3]) + ")" +
            " lightCol=(" + std::to_string(lightColor.coords[0]) + "," +
            std::to_string(lightColor.coords[1]) + "," + std::to_string(lightColor.coords[2]) + ")" +
            " whiteBy=" + firstWhiteChunk +
            " pxCenter=(" + std::to_string(px[0]) + "," + std::to_string(px[1]) + "," +
            std::to_string(px[2]) + "," + std::to_string(px[3]) + ")" +
            " px200=(" + std::to_string(px200[0]) + "," + std::to_string(px200[1]) + "," +
            std::to_string(px200[2]) + "," + std::to_string(px200[3]) + ")" +
            " glErr=" + std::to_string(static_cast<unsigned int>(glErr)));
  }
#endif
}

void SokolRenderer3D::RenderInstancedCrowd(const Matrix4& projectionMatrix,
                                           const Matrix4& viewMatrix, float timeSec) {
  if (!framePassOpen || crowdInstanceCount <= 0 || crowdVertexCount <= 0 ||
      sgState->pipCrowd.id == SG_INVALID_ID ||
      sg_query_pipeline_state(sgState->pipCrowd) != SG_RESOURCESTATE_VALID) {
    return;
  }
  const AtmosphereParams atmo = GetAtmosphereParams();
  const Vector3 camPos = viewMatrix.GetInverse().GetTranslation();

  sg_apply_pipeline(sgState->pipCrowd);
  CrowdVsUniforms vsU{};
  PackMatrix4ColumnMajor(viewMatrix, vsU.viewMatrix);
  PackMatrix4ColumnMajor(projectionMatrix, vsU.projectionMatrix);
  vsU.timeSec[0] = timeSec;
  vsU.homeColor1[0] = static_cast<float>(atmo.homeNetColor1.coords[0]);
  vsU.homeColor1[1] = static_cast<float>(atmo.homeNetColor1.coords[1]);
  vsU.homeColor1[2] = static_cast<float>(atmo.homeNetColor1.coords[2]);
  vsU.homeColor1[3] = atmo.choreoPulse;
  vsU.homeColor2[0] = static_cast<float>(atmo.homeNetColor2.coords[0]);
  vsU.homeColor2[1] = static_cast<float>(atmo.homeNetColor2.coords[1]);
  vsU.homeColor2[2] = static_cast<float>(atmo.homeNetColor2.coords[2]);
  sg_apply_uniforms(SG_SHADERSTAGE_VS, 0, SG_RANGE(vsU));

  CrowdFsUniforms fsU{};
  fsU.lightColorAndExp[0] = 1.05f;
  fsU.lightColorAndExp[1] = 1.02f;
  fsU.lightColorAndExp[2] = 0.96f;
  fsU.lightColorAndExp[3] = std::max(0.55f, atmo.exposure * 1.15f);
  fsU.skyAmbientAndNight[0] = atmo.skyAmbient.coords[0];
  fsU.skyAmbientAndNight[1] = atmo.skyAmbient.coords[1];
  fsU.skyAmbientAndNight[2] = atmo.skyAmbient.coords[2];
  fsU.skyAmbientAndNight[3] = atmo.nightFactor;
  fsU.skyColorAndFog[0] = atmo.skyColor.coords[0];
  fsU.skyColorAndFog[1] = atmo.skyColor.coords[1];
  fsU.skyColorAndFog[2] = atmo.skyColor.coords[2];
  fsU.skyColorAndFog[3] = atmo.fogDensity;
  fsU.cameraPosAndSat[0] = camPos.coords[0];
  fsU.cameraPosAndSat[1] = camPos.coords[1];
  fsU.cameraPosAndSat[2] = camPos.coords[2];
  fsU.cameraPosAndSat[3] = atmo.saturationBoost;
  sg_apply_uniforms(SG_SHADERSTAGE_FS, 0, SG_RANGE(fsU));

  sg_bindings bind{};
  bind.vertex_buffers[0] = sgState->crowdMeshVb;
  bind.vertex_buffers[1] = sgState->crowdInstVb;
  sg_apply_bindings(&bind);
  sg_draw(0, crowdVertexCount, crowdInstanceCount);
}

void SokolRenderer3D::RenderOverlay2D(const std::vector<Overlay2DQueueEntry>& overlay2DQueue) {
#ifdef __EMSCRIPTEN__
  deferredOverlay2D_ = overlay2DQueue;
#else
  ExecuteRenderOverlay2D(overlay2DQueue);
#endif
}

void SokolRenderer3D::ExecuteRenderOverlay2D(
    const std::vector<Overlay2DQueueEntry>& overlay2DQueue) {
  if (appInBackground || overlay2DQueue.empty() || sgState->pipOverlay.id == SG_INVALID_ID ||
      sg_query_pipeline_state(sgState->pipOverlay) != SG_RESOURCESTATE_VALID) {
    return;
  }

  RefreshDrawableSize();
  const float bg[4] = {0.02f, 0.04f, 0.08f, 1.0f};
  EnsureFramePassOpen(bg);
  sg_apply_viewport(0, 0, drawable_width, drawable_height, true);
  sg_apply_pipeline(sgState->pipOverlay);

  const Matrix4 ortho = CreateOrthoMatrix(0.0f, static_cast<real>(context_width),
                                          static_cast<real>(context_height), 0.0f, 0.1f, 10.0f);

  for (const auto& entry : overlay2DQueue) {
    if (!entry.texture || entry.size[0] <= 0 || entry.size[1] <= 0) {
      continue;
    }
    const int texId = entry.texture->GetResource()->GetID();
    auto it = sgState->textures.find(texId);
    if (it == sgState->textures.end() || it->second.img.id == SG_INVALID_ID) {
      continue;
    }

    Matrix4 model(MATRIX4_IDENTITY);
    model.SetTranslation(
        Vector3(static_cast<real>(entry.position[0]), static_cast<real>(entry.position[1]), -1.0f));
    model.SetScale(
        Vector3(static_cast<real>(entry.size[0]), static_cast<real>(entry.size[1]), 1.0f));
    const Matrix4 mvp = ortho * model;

    OverlayVsUniforms vsU{};
    PackMatrix4ColumnMajor(mvp, vsU.mvp);
    sg_apply_uniforms(SG_SHADERSTAGE_VS, 0, SG_RANGE(vsU));

    sg_bindings bind{};
    bind.vertex_buffers[0] = sgState->overlayVb;
    bind.fs.images[0] = it->second.img;
    // Overlay 2D canvases use linear clamp, no mipmap sampling
    bind.fs.samplers[0] = sgState->samplers[4];
    sg_apply_bindings(&bind);
    sg_draw(0, 6, 1);
  }
}

void SokolRenderer3D::RenderOverlay2D() {}

void SokolRenderer3D::RenderLights(std::deque<LightQueueEntry>& lightQueue,
                                   const Matrix4& projectionMatrix, const Matrix4& viewMatrix) {
  (void)lightQueue;
  (void)projectionMatrix;
  (void)viewMatrix;
}

void SokolRenderer3D::InitializePipelines() {
  static const unsigned char kWhitePixel[4] = {255, 255, 255, 255};
  sg_image_desc whiteDesc{};
  whiteDesc.width = 1;
  whiteDesc.height = 1;
  whiteDesc.pixel_format = SG_PIXELFORMAT_RGBA8;
  whiteDesc.data.subimage[0][0] = {kWhitePixel, sizeof(kWhitePixel)};
  whiteDesc.label = "white_1x1";
  sgState->whiteImg = sg_make_image(&whiteDesc);

  for (int i = 0; i < 8; ++i) {
    const bool filter = (i & 4) != 0;
    const bool repeat = (i & 2) != 0;
    const bool hasMips = (i & 1) != 0;
    sg_sampler_desc sd{};
    sd.min_filter = filter ? SG_FILTER_LINEAR : SG_FILTER_NEAREST;
    sd.mag_filter = filter ? SG_FILTER_LINEAR : SG_FILTER_NEAREST;
    sd.mipmap_filter = !hasMips ? SG_FILTER_NONE
                                : ((filter && textureFilteringMode >= 2) ? SG_FILTER_LINEAR
                                                                         : SG_FILTER_NEAREST);
    sd.wrap_u = repeat ? SG_WRAP_REPEAT : SG_WRAP_CLAMP_TO_EDGE;
    sd.wrap_v = repeat ? SG_WRAP_REPEAT : SG_WRAP_CLAMP_TO_EDGE;
    sd.max_anisotropy =
        (filter && hasMips)
            ? static_cast<uint32_t>(std::clamp(configuredAnisotropy, 1.0f, 16.0f))
            : 1u;
    sgState->samplers[i] = sg_make_sampler(&sd);
  }

  // Overlay 2D shader & pipeline
  sg_shader_desc ovShd{};
  ovShd.attrs[0].name = "vertex";
  ovShd.attrs[0].sem_name = "TEXCOORD";
  ovShd.attrs[0].sem_index = 0;
#if defined(_WIN32)
  ovShd.vs.source = kOverlayVsHlsl;
  ovShd.vs.entry = "main";
  ovShd.vs.d3d11_target = "vs_4_0";
  ovShd.fs.source = kOverlayFsHlsl;
  ovShd.fs.entry = "main";
  ovShd.fs.d3d11_target = "ps_4_0";
#elif defined(__APPLE__)
  ovShd.vs.source = kOverlayVsMsl;
  ovShd.vs.entry = "vs_main";
  ovShd.fs.source = kOverlayFsMsl;
  ovShd.fs.entry = "fs_main";
#else
  ovShd.vs.source = kOverlayVsSrc;
  ovShd.fs.source = kOverlayFsSrc;
#endif
  ovShd.vs.uniform_blocks[0].size = sizeof(OverlayVsUniforms);
  ovShd.vs.uniform_blocks[0].layout = SG_UNIFORMLAYOUT_NATIVE;
  ovShd.vs.uniform_blocks[0].uniforms[0] = {"mvp", SG_UNIFORMTYPE_MAT4, 1};
  ovShd.fs.images[0] = {true, false, SG_IMAGETYPE_2D, SG_IMAGESAMPLETYPE_FLOAT};
  ovShd.fs.samplers[0] = {true, SG_SAMPLERTYPE_SAMPLE};
  ovShd.fs.image_sampler_pairs[0] = {true, 0, 0, "ourTexture"};
  ovShd.label = "overlay2d_shd";
  sgState->shdOverlay = sg_make_shader(&ovShd);

  sg_pipeline_desc ovPip{};
  ovPip.shader = sgState->shdOverlay;
  ovPip.layout.attrs[0].format = SG_VERTEXFORMAT_FLOAT4;
  ovPip.depth.compare = SG_COMPAREFUNC_ALWAYS;
  ovPip.depth.write_enabled = false;
  ovPip.cull_mode = SG_CULLMODE_NONE;
  ovPip.colors[0].blend.enabled = true;
  ovPip.colors[0].blend.src_factor_rgb = SG_BLENDFACTOR_SRC_ALPHA;
  ovPip.colors[0].blend.dst_factor_rgb = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
  ovPip.colors[0].blend.src_factor_alpha = SG_BLENDFACTOR_ONE;
  ovPip.colors[0].blend.dst_factor_alpha = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
  ovPip.label = "overlay2d_pip";
  sgState->pipOverlay = sg_make_pipeline(&ovPip);

  static const float kOverlayQuad[24] = {
      0.0f, 1.0f, 0.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f,
      0.0f, 1.0f, 0.0f, 1.0f, 1.0f, 1.0f, 0.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f,
  };
  sg_buffer_desc ovBuf{};
  ovBuf.data = SG_RANGE(kOverlayQuad);
  ovBuf.label = "overlay2d_vb";
  sgState->overlayVb = sg_make_buffer(&ovBuf);

  // 3D Forward PBR shaders (split static vs skinned for clean D3D11/Metal vertex descriptors)
  auto buildSceneShaderDesc = [&](bool skinned, const char* label) {
    sg_shader_desc sd{};
    sd.attrs[0] = {"position", "TEXCOORD", 0};
    sd.attrs[1] = {"normal", "TEXCOORD", 1};
    sd.attrs[2] = {"texcoord", "TEXCOORD", 2};
    if (skinned) {
      sd.attrs[3] = {"joints_0", "TEXCOORD", 3};
      sd.attrs[4] = {"weights_0", "TEXCOORD", 4};
    }
#if defined(_WIN32)
    sd.vs.source = skinned ? kScene3DSkinnedVsHlsl : kScene3DStaticVsHlsl;
    sd.vs.entry = "main";
    sd.vs.d3d11_target = "vs_4_0";
    sd.fs.source = kScene3DFsHlsl;
    sd.fs.entry = "main";
    sd.fs.d3d11_target = "ps_4_0";
#elif defined(__APPLE__)
    sd.vs.source = skinned ? kScene3DSkinnedVsMsl : kScene3DStaticVsMsl;
    sd.vs.entry = "vs_main";
    sd.fs.source = kScene3DFsMsl;
    sd.fs.entry = "fs_main";
#else
    sd.vs.source = skinned ? kScene3DSkinnedVsSrc : kScene3DStaticVsSrc;
    sd.fs.source = kScene3DFsSrc;
#endif
    sd.vs.uniform_blocks[0].size = sizeof(Scene3DVsUniforms);
    sd.vs.uniform_blocks[0].layout = SG_UNIFORMLAYOUT_NATIVE;
    sd.vs.uniform_blocks[0].uniforms[0] = {"modelMatrix", SG_UNIFORMTYPE_MAT4, 1};
    sd.vs.uniform_blocks[0].uniforms[1] = {"viewMatrix", SG_UNIFORMTYPE_MAT4, 1};
    sd.vs.uniform_blocks[0].uniforms[2] = {"projectionMatrix", SG_UNIFORMTYPE_MAT4, 1};
    sd.vs.uniform_blocks[0].uniforms[3] = {"useSkinning", SG_UNIFORMTYPE_FLOAT4, 1};
    if (skinned) {
      sd.vs.uniform_blocks[1].size = sizeof(Scene3DSkinningUniforms);
      sd.vs.uniform_blocks[1].layout = SG_UNIFORMLAYOUT_NATIVE;
      sd.vs.uniform_blocks[1].uniforms[0] = {"jointRots", SG_UNIFORMTYPE_FLOAT4, 32};
      sd.vs.uniform_blocks[1].uniforms[1] = {"jointTrans", SG_UNIFORMTYPE_FLOAT4, 32};
    }

    sd.fs.uniform_blocks[0].size = sizeof(Scene3DFsUniforms);
    sd.fs.uniform_blocks[0].layout = SG_UNIFORMLAYOUT_NATIVE;
    sd.fs.uniform_blocks[0].uniforms[0] = {"lightDirAndNight", SG_UNIFORMTYPE_FLOAT4, 1};
    sd.fs.uniform_blocks[0].uniforms[1] = {"lightColorAndWet", SG_UNIFORMTYPE_FLOAT4, 1};
    sd.fs.uniform_blocks[0].uniforms[2] = {"skyAmbientAndInt", SG_UNIFORMTYPE_FLOAT4, 1};
    sd.fs.uniform_blocks[0].uniforms[3] = {"groundAmbientAndSpec", SG_UNIFORMTYPE_FLOAT4, 1};
    sd.fs.uniform_blocks[0].uniforms[4] = {"materialParams", SG_UNIFORMTYPE_FLOAT4, 1};
    sd.fs.uniform_blocks[0].uniforms[5] = {"skyColorAndFog", SG_UNIFORMTYPE_FLOAT4, 1};
    sd.fs.uniform_blocks[0].uniforms[6] = {"cameraPosAndFogScale", SG_UNIFORMTYPE_FLOAT4, 1};
    sd.fs.uniform_blocks[0].uniforms[7] = {"ringPos0", SG_UNIFORMTYPE_FLOAT4, 1};
    sd.fs.uniform_blocks[0].uniforms[8] = {"ringColor0", SG_UNIFORMTYPE_FLOAT4, 1};
    sd.fs.uniform_blocks[0].uniforms[9] = {"ringPos1", SG_UNIFORMTYPE_FLOAT4, 1};
    sd.fs.uniform_blocks[0].uniforms[10] = {"ringColor1", SG_UNIFORMTYPE_FLOAT4, 1};
    sd.fs.uniform_blocks[0].uniforms[11] = {"netHomeColor1", SG_UNIFORMTYPE_FLOAT4, 1};
    sd.fs.uniform_blocks[0].uniforms[12] = {"netHomeColor2", SG_UNIFORMTYPE_FLOAT4, 1};
    sd.fs.uniform_blocks[0].uniforms[13] = {"netAwayColor1", SG_UNIFORMTYPE_FLOAT4, 1};
    sd.fs.uniform_blocks[0].uniforms[14] = {"netAwayColor2", SG_UNIFORMTYPE_FLOAT4, 1};

    sd.fs.images[0] = {true, false, SG_IMAGETYPE_2D, SG_IMAGESAMPLETYPE_FLOAT};
    sd.fs.samplers[0] = {true, SG_SAMPLERTYPE_SAMPLE};
    sd.fs.image_sampler_pairs[0] = {true, 0, 0, "map_albedo"};
    sd.label = label;
    return sg_make_shader(&sd);
  };
  sgState->shdSceneStatic = buildSceneShaderDesc(false, "scene3d_static_shd");
  sgState->shdSceneSkinned = buildSceneShaderDesc(true, "scene3d_skinned_shd");

  auto makeScenePip = [&](bool skinned, bool cullBack, bool depthOn, const char* label) {
    sg_pipeline_desc pd{};
    pd.shader = skinned ? sgState->shdSceneSkinned : sgState->shdSceneStatic;
    pd.index_type = SG_INDEXTYPE_UINT32;
    pd.face_winding = SG_FACEWINDING_CCW;
    pd.cull_mode = cullBack ? SG_CULLMODE_BACK : SG_CULLMODE_NONE;
    pd.depth.compare = depthOn ? SG_COMPAREFUNC_LESS : SG_COMPAREFUNC_ALWAYS;
    pd.depth.write_enabled = depthOn;
    for (int i = 0; i < 3; ++i) {
      pd.layout.buffers[i].stride = 12;
      pd.layout.attrs[i].buffer_index = i;
      pd.layout.attrs[i].offset = 0;
      pd.layout.attrs[i].format = SG_VERTEXFORMAT_FLOAT3;
    }
    if (skinned) {
      pd.layout.buffers[3].stride = 16;
      pd.layout.attrs[3].buffer_index = 3;
      pd.layout.attrs[3].offset = 0;
      pd.layout.attrs[3].format = SG_VERTEXFORMAT_FLOAT4;
      pd.layout.buffers[4].stride = 16;
      pd.layout.attrs[4].buffer_index = 4;
      pd.layout.attrs[4].offset = 0;
      pd.layout.attrs[4].format = SG_VERTEXFORMAT_FLOAT4;
    }
    pd.label = label;
    return sg_make_pipeline(&pd);
  };

  sgState->pipSceneStaticCull = makeScenePip(false, true, true, "scene3d_static_cull");
  sgState->pipSceneStaticNoCull = makeScenePip(false, false, true, "scene3d_static_nocull");
  sgState->pipSceneSkinnedCull = makeScenePip(true, true, true, "scene3d_skinned_cull");
  sgState->pipSkybox = makeScenePip(false, true, false, "scene3d_skybox");

  // Instanced Crowd shader & pipeline
  sg_shader_desc cShd{};
  cShd.attrs[0] = {"position", "TEXCOORD", 0};
  cShd.attrs[1] = {"normal", "TEXCOORD", 1};
  cShd.attrs[2] = {"partId", "TEXCOORD", 2};
  cShd.attrs[3] = {"instPosScale", "TEXCOORD", 3};
  cShd.attrs[4] = {"instColPhase", "TEXCOORD", 4};
#if defined(_WIN32)
  cShd.vs.source = kCrowdVsHlsl;
  cShd.vs.entry = "main";
  cShd.vs.d3d11_target = "vs_4_0";
  cShd.fs.source = kCrowdFsHlsl;
  cShd.fs.entry = "main";
  cShd.fs.d3d11_target = "ps_4_0";
#elif defined(__APPLE__)
  cShd.vs.source = kCrowdVsMsl;
  cShd.vs.entry = "vs_main";
  cShd.fs.source = kCrowdFsMsl;
  cShd.fs.entry = "fs_main";
#else
  cShd.vs.source = kCrowdVsSrc;
  cShd.fs.source = kCrowdFsSrc;
#endif
  cShd.vs.uniform_blocks[0].size = sizeof(CrowdVsUniforms);
  cShd.vs.uniform_blocks[0].layout = SG_UNIFORMLAYOUT_NATIVE;
  cShd.vs.uniform_blocks[0].uniforms[0] = {"viewMatrix", SG_UNIFORMTYPE_MAT4, 1};
  cShd.vs.uniform_blocks[0].uniforms[1] = {"projectionMatrix", SG_UNIFORMTYPE_MAT4, 1};
  cShd.vs.uniform_blocks[0].uniforms[2] = {"timeSec", SG_UNIFORMTYPE_FLOAT4, 1};
  cShd.vs.uniform_blocks[0].uniforms[3] = {"homeColor1", SG_UNIFORMTYPE_FLOAT4, 1};
  cShd.vs.uniform_blocks[0].uniforms[4] = {"homeColor2", SG_UNIFORMTYPE_FLOAT4, 1};
  cShd.fs.uniform_blocks[0].size = sizeof(CrowdFsUniforms);
  cShd.fs.uniform_blocks[0].layout = SG_UNIFORMLAYOUT_NATIVE;
  cShd.fs.uniform_blocks[0].uniforms[0] = {"lightColorAndExp", SG_UNIFORMTYPE_FLOAT4, 1};
  cShd.fs.uniform_blocks[0].uniforms[1] = {"skyAmbientAndNight", SG_UNIFORMTYPE_FLOAT4, 1};
  cShd.fs.uniform_blocks[0].uniforms[2] = {"skyColorAndFog", SG_UNIFORMTYPE_FLOAT4, 1};
  cShd.fs.uniform_blocks[0].uniforms[3] = {"cameraPosAndSat", SG_UNIFORMTYPE_FLOAT4, 1};
  cShd.label = "crowd_shd";
  sgState->shdCrowd = sg_make_shader(&cShd);

  sg_pipeline_desc cPip{};
  cPip.shader = sgState->shdCrowd;
  cPip.face_winding = SG_FACEWINDING_CCW;
  cPip.cull_mode = SG_CULLMODE_BACK;
  cPip.depth.compare = SG_COMPAREFUNC_LESS;
  cPip.depth.write_enabled = true;
  cPip.layout.buffers[0].stride = 7 * sizeof(float);
  cPip.layout.buffers[0].step_func = SG_VERTEXSTEP_PER_VERTEX;
  cPip.layout.buffers[1].stride = 8 * sizeof(float);
  cPip.layout.buffers[1].step_func = SG_VERTEXSTEP_PER_INSTANCE;
  cPip.layout.attrs[0] = {0, 0, SG_VERTEXFORMAT_FLOAT3};
  cPip.layout.attrs[1] = {0, 3 * static_cast<int>(sizeof(float)), SG_VERTEXFORMAT_FLOAT3};
  cPip.layout.attrs[2] = {0, 6 * static_cast<int>(sizeof(float)), SG_VERTEXFORMAT_FLOAT};
  cPip.layout.attrs[3] = {1, 0, SG_VERTEXFORMAT_FLOAT4};
  cPip.layout.attrs[4] = {1, 4 * static_cast<int>(sizeof(float)), SG_VERTEXFORMAT_FLOAT4};
  cPip.label = "crowd_pip";
  sgState->pipCrowd = sg_make_pipeline(&cPip);

  auto verifyPip = [](const char* name, sg_pipeline p) {
    if (p.id == SG_INVALID_ID || sg_query_pipeline_state(p) != SG_RESOURCESTATE_VALID) {
      Log(e_Error, "SokolRenderer3D", "InitializePipelines",
          std::string("Pipeline invalid: ") + name);
    }
  };
  verifyPip("pipOverlay", sgState->pipOverlay);
  verifyPip("pipSceneStaticCull", sgState->pipSceneStaticCull);
  verifyPip("pipSceneStaticNoCull", sgState->pipSceneStaticNoCull);
  verifyPip("pipSceneSkinnedCull", sgState->pipSceneSkinnedCull);
  verifyPip("pipSkybox", sgState->pipSkybox);
  verifyPip("pipCrowd", sgState->pipCrowd);
}

void SokolRenderer3D::InitializeCrowdBuffers() {
#if defined(GF_ANDROID_LITE) || defined(__EMSCRIPTEN__)
  crowdInstanceCount = 0;
  crowdVertexCount = 0;
  return;
#endif
  std::vector<float> meshVerts;
  meshVerts.reserve(108 * 7);
  auto pushTri = [&](float x0, float y0, float z0, float x1, float y1, float z1, float x2,
                     float y2, float z2, float nx, float ny, float nz, float part) {
    const float v[3][3] = {{x0, y0, z0}, {x1, y1, z1}, {x2, y2, z2}};
    for (int i = 0; i < 3; ++i) {
      meshVerts.push_back(v[i][0]);
      meshVerts.push_back(v[i][1]);
      meshVerts.push_back(v[i][2]);
      meshVerts.push_back(nx);
      meshVerts.push_back(ny);
      meshVerts.push_back(nz);
      meshVerts.push_back(part);
    }
  };
  auto pushBox = [&](float x0, float y0, float z0, float x1, float y1, float z1, float part) {
    pushTri(x1, y0, z0, x1, y1, z0, x1, y1, z1, 1, 0, 0, part);
    pushTri(x1, y0, z0, x1, y1, z1, x1, y0, z1, 1, 0, 0, part);
    pushTri(x0, y1, z0, x0, y0, z0, x0, y0, z1, -1, 0, 0, part);
    pushTri(x0, y1, z0, x0, y0, z1, x0, y1, z1, -1, 0, 0, part);
    pushTri(x1, y1, z0, x0, y1, z0, x0, y1, z1, 0, 1, 0, part);
    pushTri(x1, y1, z0, x0, y1, z1, x1, y1, z1, 0, 1, 0, part);
    pushTri(x0, y0, z0, x1, y0, z0, x1, y0, z1, 0, -1, 0, part);
    pushTri(x0, y0, z0, x1, y0, z1, x0, y0, z1, 0, -1, 0, part);
    pushTri(x0, y0, z1, x1, y0, z1, x1, y1, z1, 0, 0, 1, part);
    pushTri(x0, y0, z1, x1, y1, z1, x0, y1, z1, 0, 0, 1, part);
    pushTri(x0, y1, z0, x1, y1, z0, x1, y0, z0, 0, 0, -1, part);
    pushTri(x0, y1, z0, x1, y0, z0, x0, y0, z0, 0, 0, -1, part);
  };

  pushBox(-0.18f, -0.10f, 0.0f, 0.18f, 0.10f, 0.46f, 0.0f);
  pushBox(-0.085f, -0.085f, 0.47f, 0.085f, 0.085f, 0.65f, 1.0f);
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
  pushBox(-0.09f, -0.09f, 0.63f, 0.09f, 0.09f, 0.70f, 2.0f);
#endif
  crowdVertexCount = static_cast<int>(meshVerts.size() / 7);

  static const float kPalette[6][3] = {
      {0.08f, 0.20f, 0.52f}, {0.82f, 0.68f, 0.10f}, {0.72f, 0.12f, 0.14f},
      {0.90f, 0.90f, 0.92f}, {0.14f, 0.16f, 0.22f}, {0.10f, 0.42f, 0.24f}};

  std::vector<float> instData;
  instData.reserve(1812 * 8);
  int seed = 1337;
  auto nextRand = [&]() -> float {
    seed = (seed * 1103515245 + 12345) & 0x7fffffff;
    return static_cast<float>(seed % 10000) / 10000.0f;
  };
  auto pushSeat = [&](float x, float y, float z) {
    float jx = (nextRand() - 0.5f) * 0.22f;
    float jy = (nextRand() - 0.5f) * 0.18f;
    float scale = 0.80f + nextRand() * 0.20f;
    const float* col = kPalette[static_cast<int>(nextRand() * 6.0f) % 6];
    float shade = 0.78f + nextRand() * 0.34f;
    float phase = nextRand() * 6.2831853f;
    instData.push_back(x + jx);
    instData.push_back(y + jy);
    instData.push_back(z);
    instData.push_back(scale);
    instData.push_back(col[0] * shade);
    instData.push_back(col[1] * shade);
    instData.push_back(col[2] * shade);
    instData.push_back(phase);
  };

#if defined(__ANDROID__) || defined(__EMSCRIPTEN__)
  for (int row = 0; row < 5; ++row) {
    float y = 44.6f + row * 2.40f;
    float z = 1.0f + row * 0.90f;
    for (int c = 0; c < 26; ++c) {
      pushSeat(-56.0f + (112.0f * c) / 25.0f, y, z);
    }
  }
  for (int row = 0; row < 3; ++row) {
    float y = 60.2f + row * 2.00f;
    float z = 10.6f + row * 0.85f;
    for (int c = 0; c < 22; ++c) {
      pushSeat(-56.0f + (112.0f * c) / 21.0f, y, z);
    }
  }
#else
  for (int row = 0; row < 14; ++row) {
    float y = 44.6f + row * 0.95f;
    float z = 1.0f + row * 0.36f;
    for (int c = 0; c < 76; ++c) {
      pushSeat(-56.0f + (112.0f * c) / 75.0f, y, z);
    }
  }
  for (int row = 0; row < 6; ++row) {
    float y = 60.2f + row * 1.10f;
    float z = 10.6f + row * 0.45f;
    for (int c = 0; c < 66; ++c) {
      pushSeat(-56.0f + (112.0f * c) / 65.0f, y, z);
    }
  }
  for (int side = -1; side <= 1; side += 2) {
    for (int row = 0; row < 8; ++row) {
      float x = static_cast<float>(side) * (64.6f + row * 1.05f);
      float z = 1.0f + row * 0.38f;
      for (int c = 0; c < 22; ++c) {
        pushSeat(x, -16.0f + (52.0f * c) / 21.0f, z);
      }
    }
  }
#endif
  crowdInstanceCount = static_cast<int>(instData.size() / 8);

  sg_buffer_desc mb{};
  mb.data = {meshVerts.data(), meshVerts.size() * sizeof(float)};
  mb.label = "crowd_mesh_vb";
  sgState->crowdMeshVb = sg_make_buffer(&mb);

  sg_buffer_desc ib{};
  ib.data = {instData.data(), instData.size() * sizeof(float)};
  ib.label = "crowd_inst_vb";
  sgState->crowdInstVb = sg_make_buffer(&ib);
}

#ifdef __ANDROID__
void ApplyAndroidSurfaceResolution(int width, int height) {
  if (width <= 0 || height <= 0) {
    return;
  }
  JNIEnv* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
  jobject activity = static_cast<jobject>(SDL_GetAndroidActivity());
  if (!env || !activity) {
    if (activity && env) {
      env->DeleteLocalRef(activity);
    }
    return;
  }
  jclass cls = env->GetObjectClass(activity);
  if (cls) {
    jmethodID mid = env->GetMethodID(cls, "setRenderResolution", "(II)V");
    if (mid) {
      env->CallVoidMethod(activity, mid, static_cast<jint>(width), static_cast<jint>(height));
    }
    if (env->ExceptionCheck()) {
      env->ExceptionClear();
    }
    env->DeleteLocalRef(cls);
  }
  env->DeleteLocalRef(activity);
}
#endif

bool SokolRenderer3D::CreateContext(int width, int height, int bpp, bool fullscreen, bool vsync,
                                    int textureFiltering, float maxAnisotropy) {
  context_width = width;
  context_height = height;
  context_bpp = bpp;
  vsyncEnabled = vsync;
  textureFilteringMode = std::clamp(textureFiltering, 0, 2);
  configuredAnisotropy = std::clamp(maxAnisotropy, 1.0f, 16.0f);

#ifdef __APPLE__
  SDL_SetHint(SDL_HINT_VIDEO_MAC_FULLSCREEN_SPACES, "0");
#endif
#ifdef _WIN32
  SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1");
#endif
#ifndef __EMSCRIPTEN__
  SDL_Init(SDL_INIT_VIDEO | SDL_INIT_JOYSTICK | SDL_INIT_GAMEPAD);
#endif

#if defined(_WIN32)
  SDL_WindowFlags winFlags = SDL_WINDOW_HIGH_PIXEL_DENSITY;
  int createW = width;
  int createH = height;
  if (fullscreen) {
    winFlags |= SDL_WINDOW_FULLSCREEN;
  } else {
    ComputeDesktopWindowSize(nullptr, width, height, createW, createH);
  }
  window = SDL_CreateWindow("League Soccer", createW, createH, winFlags);
  if (!window) {
    Log(e_FatalError, "SokolRenderer3D", "CreateContext",
        "Failed to create SDL window (D3D11): " + std::string(SDL_GetError()));
    return false;
  }
  if (!fullscreen) {
    SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
  }
  SDL_SyncWindow(window);
  HWND hwnd = static_cast<HWND>(
      SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
  if (!hwnd) {
    Log(e_FatalError, "SokolRenderer3D", "CreateContext", "Could not acquire HWND for D3D11");
    SDL_DestroyWindow(window);
    window = nullptr;
    return false;
  }

  int drawableW = createW;
  int drawableH = createH;
  SDL_GetWindowSizeInPixels(window, &drawableW, &drawableH);
  drawable_width = std::max(1, drawableW);
  drawable_height = std::max(1, drawableH);
  context_width = drawable_width;
  context_height = drawable_height;

  d3d11State = new SokolD3D11State();
  DXGI_SWAP_CHAIN_DESC scd{};
  scd.BufferDesc.Width = static_cast<UINT>(drawable_width);
  scd.BufferDesc.Height = static_cast<UINT>(drawable_height);
  scd.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
  scd.SampleDesc.Count = 1;
  scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
  scd.BufferCount = 2;
  scd.OutputWindow = hwnd;
  scd.Windowed = TRUE;
  scd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

  const D3D_FEATURE_LEVEL featLevels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1,
                                          D3D_FEATURE_LEVEL_10_0};
  D3D_FEATURE_LEVEL outFeat = D3D_FEATURE_LEVEL_11_0;
  HRESULT hr = D3D11CreateDeviceAndSwapChain(
      nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, featLevels, 3, D3D11_SDK_VERSION, &scd,
      &d3d11State->swapChain, &d3d11State->device, &outFeat, &d3d11State->context);
  if (FAILED(hr)) {
    Log(e_Warning, "SokolRenderer3D", "CreateContext",
        "Hardware D3D11 unavailable, retrying with WARP software adapter...");
    hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, featLevels, 3,
                                       D3D11_SDK_VERSION, &scd, &d3d11State->swapChain,
                                       &d3d11State->device, &outFeat, &d3d11State->context);
  }
  if (FAILED(hr) || !d3d11State->device || !d3d11State->context || !d3d11State->swapChain ||
      !CreateD3D11Targets(d3d11State, drawable_width, drawable_height)) {
    Log(e_FatalError, "SokolRenderer3D", "CreateContext", "Failed to initialize D3D11 device/swapchain");
    DestroyD3D11Targets(d3d11State);
    SafeReleaseCom(d3d11State->swapChain);
    SafeReleaseCom(d3d11State->context);
    SafeReleaseCom(d3d11State->device);
    delete d3d11State;
    d3d11State = nullptr;
    SDL_DestroyWindow(window);
    window = nullptr;
    return false;
  }

  SDL_RaiseWindow(window);
  SDL_SetWindowTitle(window, "League Soccer");
  SDL_StartTextInput(window);

  sg_desc sgDesc{};
  sgDesc.buffer_pool_size = 4096;
  sgDesc.image_pool_size = 4096;
  sgDesc.sampler_pool_size = 64;
  sgDesc.shader_pool_size = 32;
  sgDesc.pipeline_pool_size = 64;
  sgDesc.logger.func = SokolLogCallback;
  sgDesc.context.color_format = SG_PIXELFORMAT_BGRA8;
  sgDesc.context.depth_format = SG_PIXELFORMAT_DEPTH_STENCIL;
  sgDesc.context.sample_count = 1;
  sgDesc.context.d3d11.device = d3d11State->device;
  sgDesc.context.d3d11.device_context = d3d11State->context;
  sgDesc.context.d3d11.render_target_view_userdata_cb = D3D11RtvCb;
  sgDesc.context.d3d11.depth_stencil_view_userdata_cb = D3D11DsvCb;
  sgDesc.context.d3d11.user_data = d3d11State;
  sg_setup(&sgDesc);

#elif defined(__APPLE__)
  SDL_WindowFlags winFlags = SDL_WINDOW_METAL | SDL_WINDOW_HIGH_PIXEL_DENSITY;
  int createW = width;
  int createH = height;
  if (fullscreen) {
    winFlags |= SDL_WINDOW_FULLSCREEN;
  }
#if !(defined(__APPLE__) && TARGET_OS_IOS)
  else {
    ComputeDesktopWindowSize(nullptr, width, height, createW, createH);
  }
#endif
  window = SDL_CreateWindow("League Soccer", createW, createH, winFlags);
  if (!window) {
    Log(e_FatalError, "SokolRenderer3D", "CreateContext",
        "Failed to create SDL window (Metal): " + std::string(SDL_GetError()));
    return false;
  }
#if !(defined(__APPLE__) && TARGET_OS_IOS)
  if (!fullscreen) {
    SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
  }
  SDL_SyncWindow(window);
#endif

  int drawableW = createW;
  int drawableH = createH;
  SDL_GetWindowSizeInPixels(window, &drawableW, &drawableH);
  drawable_width = std::max(1, drawableW);
  drawable_height = std::max(1, drawableH);
  context_width = drawable_width;
  context_height = drawable_height;

  sg_desc sgDesc{};
  sgDesc.buffer_pool_size = 4096;
  sgDesc.image_pool_size = 4096;
  sgDesc.sampler_pool_size = 64;
  sgDesc.shader_pool_size = 32;
  sgDesc.pipeline_pool_size = 64;
  sgDesc.logger.func = SokolLogCallback;

  metalState = SokolMetalCreate(window, drawable_width, drawable_height, vsync, sgDesc.context);
  if (!metalState) {
    Log(e_FatalError, "SokolRenderer3D", "CreateContext", "Failed to initialize Metal layer/device");
    SDL_DestroyWindow(window);
    window = nullptr;
    return false;
  }

  SDL_RaiseWindow(window);
  SDL_SetWindowTitle(window, "League Soccer");
#if !(defined(__APPLE__) && TARGET_OS_IOS)
  SDL_StartTextInput(window);
#endif
  sg_setup(&sgDesc);

#else
#if defined(__EMSCRIPTEN__)
  SDL_WindowFlags winFlags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE;
  int createW = width;
  int createH = height;
  (void)fullscreen;
#elif defined(__ANDROID__)
  SDL_WindowFlags winFlags =
      SDL_WINDOW_OPENGL | SDL_WINDOW_FULLSCREEN | SDL_WINDOW_HIGH_PIXEL_DENSITY;
  int createW = width;
  int createH = height;
  if (!fullscreen) {
    winFlags &= ~SDL_WINDOW_FULLSCREEN;
  }
#else
  SDL_WindowFlags winFlags = SDL_WINDOW_OPENGL | SDL_WINDOW_HIGH_PIXEL_DENSITY;
  int createW = width;
  int createH = height;
  if (fullscreen) {
    winFlags |= SDL_WINDOW_FULLSCREEN;
  } else {
    ComputeDesktopWindowSize(nullptr, width, height, createW, createH);
  }
#endif

#if defined(__EMSCRIPTEN__)
  SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
  SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
  SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
  SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);
  SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
  SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
  SDL_GL_SetAttribute(SDL_GL_ACCELERATED_VISUAL, 1);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);

  window = SDL_CreateWindow("League Soccer", width, height, winFlags);
  if (!window) {
    Log(e_FatalError, "SokolRenderer3D", "CreateContext",
        "Failed to create SDL window: " + std::string(SDL_GetError()));
    return false;
  }
  context = SDL_GL_CreateContext(window);
#elif defined(__ANDROID__)
  struct EglAttempt {
    int r;
    int g;
    int b;
    int a;
    int depth;
    int stencil;
    const char* label;
  };
  const EglAttempt eglAttempts[] = {
      {8, 8, 8, 8, 24, 8, "GLES 3.0 (RGBA8 + D24S8)"},
      {8, 8, 8, 8, 24, 0, "GLES 3.0 (RGBA8 + D24)"},
      {8, 8, 8, 0, 16, 0, "GLES 3.0 (RGB8 + D16)"},
      {5, 6, 5, 0, 16, 0, "GLES 3.0 (RGB565 + D16)"},
  };
  std::string lastEglError;
  for (const auto& att : eglAttempts) {
    SDL_GL_ResetAttributes();
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, att.r);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, att.g);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, att.b);
    SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, att.a);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, att.depth);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, att.stencil);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_ACCELERATED_VISUAL, 1);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);

    window = SDL_CreateWindow("League Soccer", createW, createH, winFlags);
    if (!window) {
      lastEglError = SDL_GetError();
      Log(e_Warning, "SokolRenderer3D", "CreateContext",
          std::string(att.label) + " window creation failed (" + lastEglError + "), trying fallback...");
      continue;
    }
    context = SDL_GL_CreateContext(window);
    if (context) {
      Log(e_Notice, "SokolRenderer3D", "CreateContext",
          std::string("Initialized Android ") + att.label);
      break;
    }
    lastEglError = SDL_GetError();
    Log(e_Warning, "SokolRenderer3D", "CreateContext",
        std::string(att.label) + " unavailable (" + lastEglError + "), trying fallback...");
    SDL_DestroyWindow(window);
    window = nullptr;
  }
  if (!window || !context) {
    Log(e_FatalError, "SokolRenderer3D", "CreateContext",
        "Failed to create Android GLES 3.0 context: " + lastEglError);
    if (window) {
      SDL_DestroyWindow(window);
      window = nullptr;
    }
    return false;
  }
#else
  struct GlAttempt {
    int major;
    int minor;
    SDL_GLProfile profile;
    int accelerated;
    int depthBits;
    const char* label;
  };
  const GlAttempt kAttempts[] = {
      {3, 3, SDL_GL_CONTEXT_PROFILE_CORE, 1, 24, "OpenGL 3.3 Core (Hardware)"},
      {3, 3, SDL_GL_CONTEXT_PROFILE_COMPATIBILITY, 1, 24, "OpenGL 3.3 Compat (Hardware)"},
      {3, 3, SDL_GL_CONTEXT_PROFILE_CORE, 0, 24, "OpenGL 3.3 Core (Software/VM)"},
      {3, 2, SDL_GL_CONTEXT_PROFILE_COMPATIBILITY, 0, 16, "OpenGL 3.2 Compat (Software/VM 16-bit Z)"},
  };

  std::string lastGlError;
  for (const auto& att : kAttempts) {
    SDL_GL_ResetAttributes();
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, att.depthBits);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    if (att.accelerated >= 0) {
      SDL_GL_SetAttribute(SDL_GL_ACCELERATED_VISUAL, att.accelerated);
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, att.profile);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, att.major);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, att.minor);

    window = SDL_CreateWindow("League Soccer", createW, createH, winFlags);
    if (!window) {
      lastGlError = SDL_GetError();
      continue;
    }
    context = SDL_GL_CreateContext(window);
    if (context) {
      Log(e_Notice, "SokolRenderer3D", "CreateContext",
          std::string("Initialized GL context via: ") + att.label);
      break;
    }
    lastGlError = SDL_GetError();
    Log(e_Warning, "SokolRenderer3D", "CreateContext",
        std::string(att.label) + " unavailable (" + lastGlError + "), trying fallback...");
    SDL_DestroyWindow(window);
    window = nullptr;
  }

  if (!window || !context) {
    Log(e_FatalError, "SokolRenderer3D", "CreateContext",
        "Failed to create GL context (tried Core/Compat/VM fallbacks): " + lastGlError);
    if (window) {
      SDL_DestroyWindow(window);
      window = nullptr;
    }
    return false;
  }
#endif

  if (!context) {
    Log(e_FatalError, "SokolRenderer3D", "CreateContext",
        "Failed to create GL context: " + std::string(SDL_GetError()));
    SDL_DestroyWindow(window);
    window = nullptr;
    return false;
  }
  SDL_RaiseWindow(window);
  SDL_SetWindowTitle(window, "League Soccer");
#if !defined(__ANDROID__)
  SDL_StartTextInput(window);
#endif
  SDL_GL_MakeCurrent(window, context);

#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
  if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(SDL_GL_GetProcAddress))) {
    Log(e_FatalError, "SokolRenderer3D", "CreateContext", "Failed to initialize GLAD");
    SDL_GL_DestroyContext(context);
    context = nullptr;
    SDL_DestroyWindow(window);
    window = nullptr;
    return false;
  }
#endif

  int drawableW = width;
  int drawableH = height;
  if (!SDL_GetWindowSizeInPixels(window, &drawableW, &drawableH) || drawableW <= 0 ||
      drawableH <= 0) {
    SDL_GetWindowSize(window, &drawableW, &drawableH);
  }
#ifdef __EMSCRIPTEN__
  context_width = std::max(1, drawableW);
  context_height = std::max(1, drawableH);
  drawable_width = std::max(1, drawableW);
  drawable_height = std::max(1, drawableH);
#elif defined(__ANDROID__)
  {
    const int landW = std::max(drawableW, drawableH);
    const int landH = std::min(drawableW, drawableH);
    int targetW = landW;
    int targetH = landH;
#ifdef GF_ANDROID_LITE
    // Default to native fullscreen on Android Lite so there are no black borders
    // and projected 2D overhead names align 1:1 with 3D players.
    constexpr int kDefaultCapH = 4096;
    constexpr int kThresholdH = 4096;
    constexpr int kMinUserH = 270;
#else
    constexpr int kDefaultCapH = 720;
    constexpr int kThresholdH = 760;
    constexpr int kMinUserH = 400;
#endif
    if (landH > kThresholdH) {
      if (width > 0 && height > 0 && width <= landW && height <= landH && height >= kMinUserH) {
        targetW = (width + 1) & ~1;
        targetH = (height + 1) & ~1;
      } else {
        const float scale = static_cast<float>(kDefaultCapH) / static_cast<float>(landH);
        targetW = (static_cast<int>(std::lround(landW * scale)) + 1) & ~1;
        targetH = (static_cast<int>(std::lround(landH * scale)) + 1) & ~1;
      }
      if (targetW > 0 && targetH > 0 && (targetW != landW || targetH != landH)) {
        ApplyAndroidSurfaceResolution(targetW, targetH);
      }
    }
    context_width = std::max(1, width);
    context_height = std::max(1, height);
    drawable_width = std::max(1, targetW);
    drawable_height = std::max(1, targetH);
  }
#else
  if (!fullscreen) {
    SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
  }
  SDL_SyncWindow(window);
  if (!SDL_GetWindowSizeInPixels(window, &drawableW, &drawableH) || drawableW <= 0 ||
      drawableH <= 0) {
    SDL_GetWindowSize(window, &drawableW, &drawableH);
  }
  drawable_width = std::max(1, drawableW);
  drawable_height = std::max(1, drawableH);
  context_width = drawable_width;
  context_height = drawable_height;
#endif

#if defined(GF_ANDROID_LITE)
  // Android SurfaceFlinger already composites on VSync (no tearing); disabling
  // blocking eglSwapBuffers avoids the ~2.5ms scheduler bubble that caps FPS at 52.
  (void)vsync;
  SDL_GL_SetSwapInterval(0);
#elif !defined(__EMSCRIPTEN__)
  if (vsync) {
    if (!SDL_GL_SetSwapInterval(-1)) {
      SDL_GL_SetSwapInterval(1);
    }
  } else {
    SDL_GL_SetSwapInterval(0);
  }
#else
  (void)vsync;
#endif

  sg_desc sgDesc{};
  sgDesc.buffer_pool_size = 4096;
  sgDesc.image_pool_size = 4096;
  sgDesc.sampler_pool_size = 64;
  sgDesc.shader_pool_size = 32;
  sgDesc.pipeline_pool_size = 64;
  sgDesc.logger.func = SokolLogCallback;
  sg_setup(&sgDesc);
#endif

  if (!sg_isvalid()) {
    Log(e_FatalError, "SokolRenderer3D", "CreateContext", "sg_setup failed");
    return false;
  }

#if defined(__ANDROID__)
  largestSupportedAnisotropy = 4.0f;
#elif defined(__EMSCRIPTEN__) || (defined(__APPLE__) && TARGET_OS_IOS)
  largestSupportedAnisotropy = 8.0f;
#else
  largestSupportedAnisotropy = 16.0f;
#endif
#if defined(__ANDROID__) || defined(__EMSCRIPTEN__) || defined(__linux__)
  if ((sg_query_backend() == SG_BACKEND_GLCORE33 || sg_query_backend() == SG_BACKEND_GLES3) &&
      SDL_GL_ExtensionSupported("GL_EXT_texture_filter_anisotropic")) {
    GLfloat maxAnisoGl = 0.0f;
#ifndef GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT 0x84FF
#endif
    glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &maxAnisoGl);
    if (glGetError() == GL_NO_ERROR && maxAnisoGl >= 1.0f) {
      largestSupportedAnisotropy = std::clamp(static_cast<float>(maxAnisoGl), 1.0f, 16.0f);
    }
  }
#endif
  configuredAnisotropy = std::clamp(configuredAnisotropy, 1.0f, largestSupportedAnisotropy);

  InitializePipelines();
  InitializeCrowdBuffers();
  RefreshDrawableSize();
#ifdef GF_USE_RMLUI
  RmlUiManager::GetInstance().InitializeOnRenderThread(drawable_width, drawable_height, window);
#endif

  Log(e_Notice, "SokolRenderer3D", "CreateContext",
      "Initialized sokol_gfx backend=" + std::to_string(static_cast<int>(sg_query_backend())) +
          " size=" + int_to_str(context_width) + "x" + int_to_str(context_height));
  return true;
}

bool SokolRenderer3D::ApplyDisplaySettings(int width, int height, bool fullscreen, bool vsync) {
  vsyncEnabled = vsync;
  if (!window) {
    return false;
  }

#if defined(__EMSCRIPTEN__)
  MAIN_THREAD_EM_ASM(
      {
        var c = document.getElementById('canvas');
        if (c && $0 > 0 && $1 > 0) {
          c.width = $0;
          c.height = $1;
        }
        if ($2 && c && !document.fullscreenElement) {
          var req = c.requestFullscreen || c.webkitRequestFullscreen || c.mozRequestFullScreen;
          if (req) Promise.resolve(req.call(c)).catch(function() {});
        } else if (!$2 && document.fullscreenElement) {
          var ex = document.exitFullscreen || document.webkitExitFullscreen || document.mozCancelFullScreen;
          if (ex) Promise.resolve(ex.call(document)).catch(function() {});
        }
      },
      width, height, fullscreen ? 1 : 0);
  if (width > 0 && height > 0) {
    SDL_SetWindowSize(window, width, height);
  }
  RefreshDrawableSize();
  return true;
#elif defined(__ANDROID__)
  if (width > 0 && height > 0) {
    ApplyAndroidSurfaceResolution(width, height);
  }
  SDL_SetWindowFullscreen(window, fullscreen);
  SDL_SyncWindow(window);
#if !defined(GF_ANDROID_LITE)
  if (vsync) {
    if (!SDL_GL_SetSwapInterval(-1)) {
      SDL_GL_SetSwapInterval(1);
    }
  } else {
    SDL_GL_SetSwapInterval(0);
  }
#endif
  RefreshDrawableSize();
  return true;
#else
#ifdef __APPLE__
  if (metalState) {
    SokolMetalSetVsync(metalState, vsync);
  }
#elif !defined(_WIN32)
  if (context) {
    if (vsync) {
      if (!SDL_GL_SetSwapInterval(-1)) {
        SDL_GL_SetSwapInterval(1);
      }
    } else {
      SDL_GL_SetSwapInterval(0);
    }
  }
#endif

#if defined(__APPLE__) && TARGET_OS_IOS
  (void)width;
  (void)height;
  SDL_SetWindowFullscreen(window, fullscreen);
  SDL_SyncWindow(window);
#else
  if (fullscreen) {
    SDL_DisplayID disp = SDL_GetDisplayForWindow(window);
    if (!disp) {
      disp = SDL_GetPrimaryDisplay();
    }
    const SDL_DisplayMode* dm = disp ? SDL_GetDesktopDisplayMode(disp) : nullptr;
    const float deskDens = (dm && dm->pixel_density > 0.0f) ? dm->pixel_density : 1.0f;
    const int deskW = dm ? static_cast<int>(std::lround(dm->w * deskDens)) : 0;
    const int deskH = dm ? static_cast<int>(std::lround(dm->h * deskDens)) : 0;
    const SDL_DisplayMode* selectedMode = nullptr;
    SDL_DisplayMode** modeList = nullptr;
    if (disp && width > 0 && height > 0 &&
        (deskW <= 0 || width < deskW - 8 || height < deskH - 8)) {
      int modeCount = 0;
      modeList = SDL_GetFullscreenDisplayModes(disp, &modeCount);
      if (modeList) {
        long bestDiff = 1000000000L;
        for (int i = 0; i < modeCount; ++i) {
          if (!modeList[i]) continue;
          const float md = (modeList[i]->pixel_density > 0.0f) ? modeList[i]->pixel_density : 1.0f;
          const int mw = static_cast<int>(std::lround(modeList[i]->w * md));
          const int mh = static_cast<int>(std::lround(modeList[i]->h * md));
          const long dw = std::labs(static_cast<long>(mw) - static_cast<long>(width));
          const long dh = std::labs(static_cast<long>(mh) - static_cast<long>(height));
          if (dw == 0 && dh == 0) {
            selectedMode = modeList[i];
            break;
          }
          if (dw + dh < bestDiff && mw >= 640 && mh >= 360) {
            bestDiff = dw + dh;
            selectedMode = modeList[i];
          }
        }
      }
    }
    SDL_SetWindowFullscreenMode(window, selectedMode);
    if (modeList) {
      SDL_free(modeList);
    }
    SDL_SetWindowFullscreen(window, true);
  } else {
    SDL_SetWindowFullscreenMode(window, nullptr);
    SDL_SetWindowFullscreen(window, false);
    SDL_SyncWindow(window);
    int winW = 1280;
    int winH = 720;
    ComputeDesktopWindowSize(window, width, height, winW, winH);
    SDL_SetWindowSize(window, winW, winH);
    SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
  }
  SDL_SyncWindow(window);
  SDL_RaiseWindow(window);
#endif
  RefreshDrawableSize();
  return true;
#endif
}

void SokolRenderer3D::Exit() {
  if (sg_isvalid()) {
    if (framePassOpen) {
      sg_end_pass();
      sg_commit();
      framePassOpen = false;
    }
    FlushDeferredDestroys();
#ifdef GF_USE_RMLUI
    RmlUiManager::GetInstance().ShutdownOnRenderThread();
#endif
    for (auto& kv : sgState->textures) {
      if (kv.second.img.id != SG_INVALID_ID) {
        sg_destroy_image(kv.second.img);
      }
    }
    sgState->textures.clear();
    for (auto& kv : sgState->vertexBuffers) {
      if (kv.second.vb.id != SG_INVALID_ID)
        sg_destroy_buffer(kv.second.vb);
      if (kv.second.ib.id != SG_INVALID_ID)
        sg_destroy_buffer(kv.second.ib);
      if (kv.second.skinVb.id != SG_INVALID_ID)
        sg_destroy_buffer(kv.second.skinVb);
    }
    sgState->vertexBuffers.clear();

    if (sgState->crowdInstVb.id != SG_INVALID_ID)
      sg_destroy_buffer(sgState->crowdInstVb);
    if (sgState->crowdMeshVb.id != SG_INVALID_ID)
      sg_destroy_buffer(sgState->crowdMeshVb);
    if (sgState->overlayVb.id != SG_INVALID_ID)
      sg_destroy_buffer(sgState->overlayVb);
    for (int i = 0; i < 8; ++i) {
      if (sgState->samplers[i].id != SG_INVALID_ID)
        sg_destroy_sampler(sgState->samplers[i]);
    }
    if (sgState->whiteImg.id != SG_INVALID_ID)
      sg_destroy_image(sgState->whiteImg);
    if (sgState->pipCrowd.id != SG_INVALID_ID)
      sg_destroy_pipeline(sgState->pipCrowd);
    if (sgState->shdCrowd.id != SG_INVALID_ID)
      sg_destroy_shader(sgState->shdCrowd);
    if (sgState->pipSkybox.id != SG_INVALID_ID)
      sg_destroy_pipeline(sgState->pipSkybox);
    if (sgState->pipSceneSkinnedCull.id != SG_INVALID_ID)
      sg_destroy_pipeline(sgState->pipSceneSkinnedCull);
    if (sgState->pipSceneStaticNoCull.id != SG_INVALID_ID)
      sg_destroy_pipeline(sgState->pipSceneStaticNoCull);
    if (sgState->pipSceneStaticCull.id != SG_INVALID_ID)
      sg_destroy_pipeline(sgState->pipSceneStaticCull);
    if (sgState->shdSceneSkinned.id != SG_INVALID_ID)
      sg_destroy_shader(sgState->shdSceneSkinned);
    if (sgState->shdSceneStatic.id != SG_INVALID_ID)
      sg_destroy_shader(sgState->shdSceneStatic);
    if (sgState->pipOverlay.id != SG_INVALID_ID)
      sg_destroy_pipeline(sgState->pipOverlay);
    if (sgState->shdOverlay.id != SG_INVALID_ID)
      sg_destroy_shader(sgState->shdOverlay);

    sg_shutdown();
  }

#ifdef _WIN32
  if (d3d11State) {
    DestroyD3D11Targets(d3d11State);
    SafeReleaseCom(d3d11State->swapChain);
    SafeReleaseCom(d3d11State->context);
    SafeReleaseCom(d3d11State->device);
    delete d3d11State;
    d3d11State = nullptr;
  }
#elif defined(__APPLE__)
  if (metalState) {
    SokolMetalDestroy(metalState);
    metalState = nullptr;
  }
#endif
  if (context) {
    SDL_GL_DestroyContext(context);
    context = nullptr;
  }
  if (window) {
    SDL_StopTextInput(window);
    SDL_DestroyWindow(window);
    window = nullptr;
  }
}

int SokolRenderer3D::CreateView(float x_percent, float y_percent, float width_percent,
                                float height_percent) {
  View view{};
  view.target = e_ViewRenderTarget_Context;
  view.x = static_cast<int>(std::floor(x_percent * 0.01f * context_width));
  view.y = static_cast<int>(std::floor(y_percent * 0.01f * context_height));
  view.width = static_cast<int>(std::floor(width_percent * 0.01f * context_width));
  view.height = static_cast<int>(std::floor(height_percent * 0.01f * context_height));
  views.push_back(view);
  return static_cast<int>(views.size()) - 1;
}

View& SokolRenderer3D::GetView(int viewID) {
  return views.at(viewID);
}

void SokolRenderer3D::DeleteView(int viewID) {
  (void)viewID;
}

void SokolRenderer3D::SetMatrix(const std::string& shaderUniformName, const Matrix4& matrix) {
  (void)shaderUniformName;
  (void)matrix;
}
void SokolRenderer3D::SetCullingMode(e_CullingMode cullingMode) { (void)cullingMode; }
void SokolRenderer3D::SetBlendingMode(e_BlendingMode blendingMode) { (void)blendingMode; }
void SokolRenderer3D::SetDepthFunction(e_DepthFunction depthFunction) { (void)depthFunction; }
void SokolRenderer3D::SetDepthTesting(bool OnOff) { (void)OnOff; }
void SokolRenderer3D::SetDepthMask(bool OnOff) { (void)OnOff; }
void SokolRenderer3D::SetBlendingFunction(e_BlendingFunction f1, e_BlendingFunction f2) {
  (void)f1;
  (void)f2;
}
void SokolRenderer3D::SetTextureMode(e_TextureMode textureMode) { (void)textureMode; }
void SokolRenderer3D::SetColor(const Vector3& color, float alpha) {
  (void)color;
  (void)alpha;
}
void SokolRenderer3D::SetColorMask(bool r, bool g, bool b, bool alpha) {
  (void)r;
  (void)g;
  (void)b;
  (void)alpha;
}
void SokolRenderer3D::ClearBuffer(const Vector3& color, bool clearDepth, bool clearColor) {
  (void)color;
  (void)clearDepth;
  (void)clearColor;
}

Matrix4 SokolRenderer3D::CreatePerspectiveMatrix(float aspectRatio, float nearCap, float farCap) {
  const float zNear = (nearCap == -1.0f) ? cameraNear : nearCap;
  const float zFar = (farCap == -1.0f) ? cameraFar : farCap;
  Matrix4 projectionMatrix;
  projectionMatrix.ConstructProjection(FOV, aspectRatio, zNear, zFar);
  return projectionMatrix;
}

Matrix4 SokolRenderer3D::CreateOrthoMatrix(float left, float right, float bottom, float top,
                                           float nearCap, float farCap) {
  const float zNear = (nearCap == -1.0f) ? cameraNear : nearCap;
  const float zFar = (farCap == -1.0f) ? cameraFar : farCap;
  Matrix4 orthoMatrix;
  orthoMatrix.ConstructOrtho(left, right, bottom, top, zNear, zFar);
  return orthoMatrix;
}

VertexBufferID SokolRenderer3D::CreateVertexBuffer(float* vertices, unsigned int verticesDataSize,
                                                   const std::vector<unsigned int>& indices,
                                                   e_VertexBufferUsage usage) {
  (void)usage;
  VertexBufferID id;
  if (!vertices || verticesDataSize == 0) {
    return id;
  }
  const int elemCount = GetTriangleMeshElementCount();
  const int vCount = static_cast<int>(verticesDataSize) / (elemCount * 3);
  const int planeBytes = static_cast<int>((verticesDataSize / elemCount) * sizeof(float));

  std::vector<unsigned int> effectiveIndices = indices;
  if (effectiveIndices.empty()) {
    effectiveIndices.resize(static_cast<size_t>(vCount));
    for (int i = 0; i < vCount; ++i) {
      effectiveIndices[i] = static_cast<unsigned int>(i);
    }
  }

  SokolVbEntry entry;
  entry.vertexCount = vCount;
  entry.indexCount = static_cast<int>(effectiveIndices.size());
  entry.planeBytes = planeBytes;

  sg_buffer_desc vbd{};
  vbd.type = SG_BUFFERTYPE_VERTEXBUFFER;
  vbd.data = {vertices, verticesDataSize * sizeof(float)};
  entry.vb = sg_make_buffer(&vbd);

  sg_buffer_desc ibd{};
  ibd.type = SG_BUFFERTYPE_INDEXBUFFER;
  ibd.data = {effectiveIndices.data(), effectiveIndices.size() * sizeof(unsigned int)};
  entry.ib = sg_make_buffer(&ibd);

  const int handle = nextVertexBufferId++;
  sgState->vertexBuffers[handle] = entry;
  id.bufferID = handle;
  id.vertexArrayID = handle;
  id.elementArrayID = handle;
  return id;
}

void SokolRenderer3D::UpdateVertexBuffer(VertexBufferID vertexBufferID, float* vertices,
                                         unsigned int verticesDataSize) {
  if (!vertices || verticesDataSize == 0) {
    return;
  }
  auto it = sgState->vertexBuffers.find(vertexBufferID.vertexArrayID);
  if (it == sgState->vertexBuffers.end()) {
    return;
  }
  const int elemCount = GetTriangleMeshElementCount();
  it->second.vertexCount = static_cast<int>(verticesDataSize) / (elemCount * 3);
  it->second.planeBytes = static_cast<int>((verticesDataSize / elemCount) * sizeof(float));

  const size_t byteSize = static_cast<size_t>(verticesDataSize) * sizeof(float);
  if (it->second.vb.id != SG_INVALID_ID && it->second.isDynamic &&
      byteSize <= it->second.capacityBytes && it->second.lastUpdateFrame != renderFrameCounter_) {
    const sg_range dataRange{vertices, byteSize};
    sg_update_buffer(it->second.vb, &dataRange);
    it->second.lastUpdateFrame = renderFrameCounter_;
    return;
  }

  if (it->second.vb.id != SG_INVALID_ID) {
    if (ShouldDeferDestroy()) {
      sgState->deferredDestroyBuffers.push_back(it->second.vb);
    } else {
      sg_destroy_buffer(it->second.vb);
    }
  }
  sg_buffer_desc vbd{};
  vbd.type = SG_BUFFERTYPE_VERTEXBUFFER;
  vbd.usage = SG_USAGE_DYNAMIC;
  vbd.size = byteSize;
  sg_buffer newVb = sg_make_buffer(&vbd);
  if (newVb.id != SG_INVALID_ID && sg_query_buffer_state(newVb) == SG_RESOURCESTATE_VALID) {
    const sg_range dataRange{vertices, byteSize};
    sg_update_buffer(newVb, &dataRange);
    it->second.isDynamic = true;
    it->second.capacityBytes = byteSize;
    it->second.lastUpdateFrame = renderFrameCounter_;
  } else {
    it->second.isDynamic = false;
    it->second.capacityBytes = 0;
  }
  it->second.vb = newVb;
}

void SokolRenderer3D::SetVertexBufferSkinning(VertexBufferID vertexBufferID,
                                              const std::vector<float>& joints,
                                              const std::vector<float>& weights) {
  if (joints.empty() || weights.empty() || joints.size() != weights.size()) {
    return;
  }
  auto it = sgState->vertexBuffers.find(vertexBufferID.vertexArrayID);
  if (it == sgState->vertexBuffers.end()) {
    return;
  }
  std::vector<float> packed;
  packed.reserve(joints.size() + weights.size());
  packed.insert(packed.end(), joints.begin(), joints.end());
  packed.insert(packed.end(), weights.begin(), weights.end());

  if (it->second.skinVb.id != SG_INVALID_ID) {
    if (framePassOpen) {
      sgState->deferredDestroyBuffers.push_back(it->second.skinVb);
    } else {
      sg_destroy_buffer(it->second.skinVb);
    }
  }
  sg_buffer_desc sbd{};
  sbd.type = SG_BUFFERTYPE_VERTEXBUFFER;
  sbd.data = {packed.data(), packed.size() * sizeof(float)};
  it->second.skinVb = sg_make_buffer(&sbd);
  it->second.skinWeightsOffsetBytes = static_cast<int>(joints.size() * sizeof(float));
  it->second.hasSkinning = true;
}

void SokolRenderer3D::DeleteVertexBuffer(VertexBufferID vertexBufferID) {
  auto it = sgState->vertexBuffers.find(vertexBufferID.vertexArrayID);
  if (it == sgState->vertexBuffers.end()) {
    return;
  }
  auto retire = [&](sg_buffer b) {
    if (b.id != SG_INVALID_ID) {
      if (ShouldDeferDestroy()) {
        sgState->deferredDestroyBuffers.push_back(b);
      } else {
        sg_destroy_buffer(b);
      }
    }
  };
  retire(it->second.vb);
  retire(it->second.ib);
  retire(it->second.skinVb);
  sgState->vertexBuffers.erase(it);
}

void SokolRenderer3D::RenderVertexBuffer(
    const std::deque<VertexBufferQueueEntry>& vertexBufferQueue, e_RenderMode renderMode) {
  (void)vertexBufferQueue;
  (void)renderMode;
}

void SokolRenderer3D::RenderAABB(std::list<VertexBufferQueueEntry>& vertexBufferQueue) {
  (void)vertexBufferQueue;
}
void SokolRenderer3D::RenderAABB(std::list<LightQueueEntry>& lightQueue) { (void)lightQueue; }

void SokolRenderer3D::SetLight(const Vector3& position, const Vector3& color, float radius) {
  (void)position;
  (void)color;
  (void)radius;
}

void SokolRenderer3D::UploadTextureRgba8(int textureID, int w, int h, const unsigned char* rgba,
                                          const std::vector<Surface::MipLevel>* prebuiltMips,
                                          bool genMips) {
  auto it = sgState->textures.find(textureID);
  if (it == sgState->textures.end() || w <= 0 || h <= 0 || !rgba) {
    return;
  }

  bool usePrebuiltMips = (prebuiltMips && !prebuiltMips->empty());
  if (!genMips && !usePrebuiltMips) {
    const size_t byteSize = static_cast<size_t>(w) * static_cast<size_t>(h) * 4u;
    sg_image_data imgData{};
    imgData.subimage[0][0] = {rgba, byteSize};

    if (it->second.img.id != SG_INVALID_ID && it->second.isDynamic && it->second.width == w &&
        it->second.height == h && it->second.lastUpdateFrame != renderFrameCounter_) {
      sg_update_image(it->second.img, &imgData);
      it->second.lastUpdateFrame = renderFrameCounter_;
      return;
    }

    if (it->second.img.id != SG_INVALID_ID) {
      if (ShouldDeferDestroy()) {
        sgState->deferredDestroyImages.push_back(it->second.img);
      } else {
        sg_destroy_image(it->second.img);
      }
      it->second.img.id = SG_INVALID_ID;
    }

    sg_image_desc dynDesc{};
    dynDesc.width = w;
    dynDesc.height = h;
    dynDesc.num_mipmaps = 1;
    dynDesc.usage = SG_USAGE_DYNAMIC;
    dynDesc.pixel_format = SG_PIXELFORMAT_RGBA8;
    sg_image createdImg = sg_make_image(&dynDesc);
    if (createdImg.id != SG_INVALID_ID &&
        sg_query_image_state(createdImg) == SG_RESOURCESTATE_VALID) {
      sg_update_image(createdImg, &imgData);
      it->second.img = createdImg;
      it->second.width = w;
      it->second.height = h;
      it->second.hasMipData = false;
      it->second.isDynamic = true;
      it->second.lastUpdateFrame = renderFrameCounter_;
    } else {
      if (createdImg.id != SG_INVALID_ID) {
        sg_destroy_image(createdImg);
      }
      it->second.img.id = SG_INVALID_ID;
      it->second.isDynamic = false;
      it->second.hasMipData = false;
    }
    return;
  }

#ifdef __ANDROID__
#ifdef GF_ANDROID_LITE
  constexpr int kMaxAndroidTexDim = 1024;
#else
  constexpr int kMaxAndroidTexDim = 512;
#endif
  std::vector<unsigned char> resizedRgba;
  if (w > kMaxAndroidTexDim || h > kMaxAndroidTexDim) {
    resizedRgba.assign(rgba, rgba + static_cast<size_t>(w) * static_cast<size_t>(h) * 4u);
    while (w > kMaxAndroidTexDim || h > kMaxAndroidTexDim) {
      const int nw = std::max(1, w / 2);
      const int nh = std::max(1, h / 2);
      std::vector<unsigned char> next(static_cast<size_t>(nw) * static_cast<size_t>(nh) * 4u);
      for (int y = 0; y < nh; ++y) {
        const int y0 = std::min(h - 1, y * 2);
        const int y1 = std::min(h - 1, y0 + 1);
        for (int x = 0; x < nw; ++x) {
          const int x0 = std::min(w - 1, x * 2);
          const int x1 = std::min(w - 1, x0 + 1);
          const unsigned char* p00 = resizedRgba.data() + (static_cast<size_t>(y0) * w + x0) * 4u;
          const unsigned char* p10 = resizedRgba.data() + (static_cast<size_t>(y0) * w + x1) * 4u;
          const unsigned char* p01 = resizedRgba.data() + (static_cast<size_t>(y1) * w + x0) * 4u;
          const unsigned char* p11 = resizedRgba.data() + (static_cast<size_t>(y1) * w + x1) * 4u;
          unsigned char* dst = next.data() + (static_cast<size_t>(y) * nw + x) * 4u;
          for (int c = 0; c < 4; ++c) {
            dst[c] = static_cast<unsigned char>(
                (static_cast<unsigned>(p00[c]) + p10[c] + p01[c] + p11[c] + 2u) >> 2u);
          }
        }
      }
      resizedRgba = std::move(next);
      w = nw;
      h = nh;
    }
    rgba = resizedRgba.data();
    usePrebuiltMips = false;
    genMips = true;
  }
#endif

  if (it->second.img.id != SG_INVALID_ID) {
    if (ShouldDeferDestroy()) {
      sgState->deferredDestroyImages.push_back(it->second.img);
    } else {
      sg_destroy_image(it->second.img);
    }
    it->second.img.id = SG_INVALID_ID;
  }

  sg_image_desc desc{};
  desc.width = w;
  desc.height = h;
  desc.usage = SG_USAGE_IMMUTABLE;
  desc.pixel_format = SG_PIXELFORMAT_RGBA8;
  desc.data.subimage[0][0] = {rgba, static_cast<size_t>(w) * static_cast<size_t>(h) * 4u};

  std::vector<std::vector<unsigned char>> tempMips;
  std::vector<std::pair<int, int>> tempSizes;
  int mipLevels = 1;

  int fullMipCount = 1;
  for (int mw = w, mh = h; (mw > 1 || mh > 1) && fullMipCount < SG_MAX_MIPMAPS; ++fullMipCount) {
    mw = std::max(1, mw / 2);
    mh = std::max(1, mh / 2);
  }

  bool usedPrebuilt = false;
  if (usePrebuiltMips) {
    int expectedW = w;
    int expectedH = h;
    for (size_t i = 0; i < prebuiltMips->size() && mipLevels < SG_MAX_MIPMAPS; ++i) {
      expectedW = std::max(1, expectedW / 2);
      expectedH = std::max(1, expectedH / 2);
      const auto& m = (*prebuiltMips)[i];
      const size_t expectedBytes =
          static_cast<size_t>(expectedW) * static_cast<size_t>(expectedH) * 4u;
      if (m.width != expectedW || m.height != expectedH || m.pixels.size() != expectedBytes) {
        break;
      }
      desc.data.subimage[0][mipLevels] = {m.pixels.data(), m.pixels.size()};
      ++mipLevels;
    }
    if (mipLevels == fullMipCount) {
      usedPrebuilt = true;
    } else {
      // Partial mip chains fail WebGL2/GLES3 completeness because sokol_gfx does not set MAX_LEVEL
      for (int i = 1; i < SG_MAX_MIPMAPS; ++i) {
        desc.data.subimage[0][i] = {};
      }
      mipLevels = 1;
    }
  }
  if (!usedPrebuilt && genMips && (w > 1 || h > 1)) {
    BuildCpuMipChainRgba8(w, h, rgba, tempMips, tempSizes);
    for (size_t i = 0; i < tempMips.size() && mipLevels < SG_MAX_MIPMAPS; ++i) {
      desc.data.subimage[0][mipLevels] = {tempMips[i].data(), tempMips[i].size()};
      ++mipLevels;
    }
  }

  desc.num_mipmaps = mipLevels;
  sg_image createdImg = sg_make_image(&desc);
  if (createdImg.id == SG_INVALID_ID) {
    Log(e_Warning, "SokolRenderer3D", "UploadTextureRgba8",
        "sg_make_image returned SG_INVALID_ID for textureID=" + std::to_string(textureID) +
            " size=" + std::to_string(w) + "x" + std::to_string(h) +
            " mips=" + std::to_string(mipLevels));
    mipLevels = 1;
  } else if (sg_query_image_state(createdImg) != SG_RESOURCESTATE_VALID) {
    Log(e_Warning, "SokolRenderer3D", "UploadTextureRgba8",
        "sg_make_image returned non-VALID state for textureID=" + std::to_string(textureID) +
            " size=" + std::to_string(w) + "x" + std::to_string(h) +
            " mips=" + std::to_string(mipLevels));
    sg_destroy_image(createdImg);
    createdImg.id = SG_INVALID_ID;
    mipLevels = 1;
  }
  it->second.img = createdImg;
  it->second.width = w;
  it->second.height = h;
  it->second.isDynamic = false;
  it->second.hasMipData = (createdImg.id != SG_INVALID_ID && mipLevels > 1);
}

int SokolRenderer3D::CreateTexture(e_InternalPixelFormat internalPixelFormat,
                                   e_PixelFormat pixelFormat, int width, int height, bool alpha,
                                   bool repeat, bool mipmaps, bool filter, bool multisample,
                                   bool compareDepth) {
  (void)internalPixelFormat;
  (void)pixelFormat;
  (void)alpha;
  (void)multisample;
  (void)compareDepth;

  const int id = nextTextureId++;
  SokolTexEntry entry;
  entry.width = std::max(1, width);
  entry.height = std::max(1, height);
  entry.repeat = repeat;
  entry.mipmaps = mipmaps;
  entry.filter = filter;
  sgState->textures[id] = entry;
  return id;
}

void SokolRenderer3D::ResizeTexture(int textureID, SDL_Surface* source,
                                    e_InternalPixelFormat internalPixelFormat,
                                    e_PixelFormat pixelFormat, bool alpha, bool mipmaps) {
  (void)internalPixelFormat;
  (void)pixelFormat;
  (void)alpha;
  std::vector<unsigned char> rgba;
  int w = 0;
  int h = 0;
  if (SurfaceToRgba8(source, rgba, w, h)) {
    auto it = sgState->textures.find(textureID);
    if (it != sgState->textures.end()) {
      it->second.mipmaps = mipmaps;
    }
    UploadTextureRgba8(textureID, w, h, rgba.data(), nullptr, mipmaps);
  }
}

void SokolRenderer3D::UpdateTexture(int textureID, SDL_Surface* source, bool alpha, bool mipmaps) {
  (void)alpha;
  std::vector<unsigned char> rgba;
  int w = 0;
  int h = 0;
  if (SurfaceToRgba8(source, rgba, w, h)) {
    auto it = sgState->textures.find(textureID);
    if (it != sgState->textures.end()) {
      it->second.mipmaps = mipmaps;
    }
    UploadTextureRgba8(textureID, w, h, rgba.data(), nullptr, mipmaps);
  }
}

void SokolRenderer3D::UploadTextureWithMips(int textureID, SDL_Surface* baseImage,
                                            const std::vector<Surface::MipLevel>& mips,
                                            e_InternalPixelFormat internalPixelFormat,
                                            e_PixelFormat pixelFormat, bool alpha) {
  (void)internalPixelFormat;
  (void)pixelFormat;
  (void)alpha;
  std::vector<unsigned char> rgba;
  int w = 0;
  int h = 0;
  if (!SurfaceToRgba8(baseImage, rgba, w, h)) {
    return;
  }

  // Ensure mips match RGBA8 byte count before passing to sokol (expand 3-channel KTX2 RGB8 mips).
  std::vector<Surface::MipLevel> rgbaMips;
  bool canUsePrebuilt = !mips.empty();
  if (canUsePrebuilt) {
    rgbaMips.reserve(mips.size());
    for (const auto& m : mips) {
      const size_t pxCount = static_cast<size_t>(m.width) * static_cast<size_t>(m.height);
      const size_t expectedRgba = pxCount * 4u;
      const size_t expectedRgb = pxCount * 3u;
      if (m.pixels.size() == expectedRgba) {
        rgbaMips.push_back(m);
      } else if (m.pixels.size() == expectedRgb) {
        Surface::MipLevel converted;
        converted.width = m.width;
        converted.height = m.height;
        converted.pixels.resize(expectedRgba);
        for (size_t i = 0; i < pxCount; ++i) {
          converted.pixels[i * 4u + 0u] = m.pixels[i * 3u + 0u];
          converted.pixels[i * 4u + 1u] = m.pixels[i * 3u + 1u];
          converted.pixels[i * 4u + 2u] = m.pixels[i * 3u + 2u];
          converted.pixels[i * 4u + 3u] = 255u;
        }
        rgbaMips.push_back(std::move(converted));
      } else {
        canUsePrebuilt = false;
        break;
      }
    }
  }
  UploadTextureRgba8(textureID, w, h, rgba.data(), canUsePrebuilt ? &rgbaMips : nullptr, true);
}

void SokolRenderer3D::DeleteTexture(int textureID) {
  auto it = sgState->textures.find(textureID);
  if (it == sgState->textures.end()) {
    return;
  }
  if (it->second.img.id != SG_INVALID_ID) {
    if (ShouldDeferDestroy()) {
      sgState->deferredDestroyImages.push_back(it->second.img);
    } else {
      sg_destroy_image(it->second.img);
    }
  }
  sgState->textures.erase(it);
}

void SokolRenderer3D::SetTextureFiltering(int textureFiltering, float maxAnisotropy) {
  textureFilteringMode = (textureFiltering >= 2) ? 2 : 1;
  configuredAnisotropy = std::clamp(maxAnisotropy, 1.0f, 16.0f);
}

void SokolRenderer3D::CopyFrameBufferToTexture(int textureID, int width, int height) {
  (void)textureID;
  (void)width;
  (void)height;
}

void SokolRenderer3D::BindTexture(int textureID) { boundTextureId = textureID; }
void SokolRenderer3D::SetTextureUnit(int textureUnit) { (void)textureUnit; }
void SokolRenderer3D::SetClientTextureUnit(int textureUnit) { (void)textureUnit; }

int SokolRenderer3D::CreateFrameBuffer() { return nextFrameBufferId++; }
void SokolRenderer3D::DeleteFrameBuffer(int fbID) { (void)fbID; }
void SokolRenderer3D::BindFrameBuffer(int fbID) { (void)fbID; }
void SokolRenderer3D::SetFrameBufferRenderBuffer(e_TargetAttachment targetAttachment, int rbID) {
  (void)targetAttachment;
  (void)rbID;
}
void SokolRenderer3D::SetFrameBufferTexture2D(e_TargetAttachment targetAttachment, int texID) {
  (void)targetAttachment;
  (void)texID;
}
bool SokolRenderer3D::CheckFrameBufferStatus() { return true; }
void SokolRenderer3D::SetFramebufferGammaCorrection(bool onOff) { (void)onOff; }

int SokolRenderer3D::CreateRenderBuffer() { return nextRenderBufferId++; }
void SokolRenderer3D::DeleteRenderBuffer(int rbID) { (void)rbID; }
void SokolRenderer3D::BindRenderBuffer(int rbID) { (void)rbID; }
void SokolRenderer3D::SetRenderBufferStorage(e_InternalPixelFormat internalPixelFormat, int width,
                                             int height) {
  (void)internalPixelFormat;
  (void)width;
  (void)height;
}

void SokolRenderer3D::SetRenderTargets(const std::vector<e_TargetAttachment>& targetAttachments) {
  (void)targetAttachments;
}

void SokolRenderer3D::SetFOV(float angle) { FOV = angle; }
void SokolRenderer3D::PushAttribute(int attr) { (void)attr; }
void SokolRenderer3D::PopAttribute() {}
void SokolRenderer3D::SetViewport(int x, int y, int width, int height) {
  if (framePassOpen) {
    sg_apply_viewport(x, y, std::max(1, width), std::max(1, height), true);
  }
}
void SokolRenderer3D::GetContextSize(int& width, int& height, int& bpp) {
  width = context_width;
  height = context_height;
  bpp = context_bpp;
}
void SokolRenderer3D::SetPolygonOffset(float scale, float bias) {
  (void)scale;
  (void)bias;
}

void SokolRenderer3D::LoadShader(const std::string& name, const std::string& filename) {
  (void)name;
  (void)filename;
}
void SokolRenderer3D::UseShader(const std::string& name) { (void)name; }
void SokolRenderer3D::SetUniformInt(const std::string& shaderName, const std::string& varName,
                                    int value) {
  (void)shaderName;
  (void)varName;
  (void)value;
}
void SokolRenderer3D::SetUniformFloat(const std::string& shaderName, const std::string& varName,
                                      float value) {
  (void)shaderName;
  (void)varName;
  (void)value;
}
void SokolRenderer3D::SetUniformFloat2(const std::string& shaderName, const std::string& varName,
                                       float value1, float value2) {
  (void)shaderName;
  (void)varName;
  (void)value1;
  (void)value2;
}
void SokolRenderer3D::SetUniformFloat3(const std::string& shaderName, const std::string& varName,
                                       float value1, float value2, float value3) {
  (void)shaderName;
  (void)varName;
  (void)value1;
  (void)value2;
  (void)value3;
}
void SokolRenderer3D::SetUniformFloat3Array(const std::string& shaderName, const std::string& varName,
                                            int count, float* values) {
  (void)shaderName;
  (void)varName;
  (void)count;
  (void)values;
}
void SokolRenderer3D::SetUniformMatrix4(const std::string& shaderName, const std::string& varName,
                                        const Matrix4& mat) {
  (void)shaderName;
  (void)varName;
  (void)mat;
}
void SokolRenderer3D::SetUniformMatrix4Array(const std::string& shaderName,
                                             const std::string& varName,
                                             const std::vector<Matrix4>& mats) {
  (void)shaderName;
  (void)varName;
  (void)mats;
}

void SokolRenderer3D::HDRCaptureOverallBrightness() {}
float SokolRenderer3D::HDRGetOverallBrightness() { return overallBrightness; }

void SokolRenderer3D::operator()() {
  Log(e_Notice, "SokolRenderer3D", "operator()()", "Starting SokolRenderer3D thread");

  SDL_Init(SDL_INIT_VIDEO);

  if (window) {
    SDL_ShowWindow(window);
    SDL_RaiseWindow(window);
  }

  SDL_Event event;
  bool quit = false;
  while (!quit) {
    while (SDL_PollEvent(&event)) {
      if (event.type == SDL_EVENT_WILL_ENTER_BACKGROUND ||
          event.type == SDL_EVENT_DID_ENTER_BACKGROUND) {
        appInBackground = true;
        contextIsActive = false;
        UserEventManager::GetInstance().ReleaseAllInputs();
        if (framePassOpen && sg_isvalid()) {
          sg_end_pass();
          sg_commit();
          framePassOpen = false;
        }
      } else if (event.type == SDL_EVENT_WILL_ENTER_FOREGROUND ||
                 event.type == SDL_EVENT_DID_ENTER_FOREGROUND ||
                 event.type == SDL_EVENT_WINDOW_RESTORED) {
        appInBackground = false;
        contextIsActive = true;
#if !defined(_WIN32) && !defined(__APPLE__)
        if (window && context) {
          SDL_GL_MakeCurrent(window, context);
        }
#endif
        RefreshDrawableSize();
      } else if (event.type == SDL_EVENT_WINDOW_RESIZED ||
                 event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) {
        RefreshDrawableSize();
      } else if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
        contextIsActive = false;
        UserEventManager::GetInstance().ReleaseAllInputs();
      } else if (event.type == SDL_EVENT_WINDOW_FOCUS_GAINED) {
        contextIsActive = true;
#if !defined(_WIN32) && !defined(__APPLE__)
        if (window && context) {
          SDL_GL_MakeCurrent(window, context);
        }
#endif
        RefreshDrawableSize();
      }

      switch (event.type) {
        case SDL_EVENT_QUIT:
          EnvironmentManager::GetInstance().SignalQuit();
          break;
        case SDL_EVENT_KEY_DOWN:
          if (event.key.key == SDLK_F12) {
            EnvironmentManager::GetInstance().SignalQuit();
          }
          break;
        default:
          break;
      }

      const bool alwaysForward =
          event.type == SDL_EVENT_KEY_UP || event.type == SDL_EVENT_JOYSTICK_BUTTON_UP ||
          event.type == SDL_EVENT_MOUSE_BUTTON_UP || event.type == SDL_EVENT_FINGER_UP ||
          event.type == SDL_EVENT_JOYSTICK_ADDED || event.type == SDL_EVENT_JOYSTICK_REMOVED ||
          event.type == SDL_EVENT_KEYMAP_CHANGED;
#ifdef GF_USE_RMLUI
      const bool consumedByRml =
          (contextIsActive || alwaysForward) &&
          RmlUiManager::GetInstance().ProcessSDLEventOnRenderThread(event);
#else
      const bool consumedByRml = false;
#endif
      if ((contextIsActive || alwaysForward) && (!consumedByRml || alwaysForward)) {
        UserEventManager::GetInstance().InputSDLEvent(event);
      }
    }

    bool wantTextInput = false;
    SDL_Rect textArea{0, 0, 0, 0};
    if (window && UserEventManager::GetInstance().ConsumeTextInputRequest(wantTextInput, &textArea)) {
      if (wantTextInput) {
        if (textArea.w > 0 && textArea.h > 0) {
          SDL_SetTextInputArea(window, &textArea, 0);
        }
#if defined(__ANDROID__) || (defined(__APPLE__) && TARGET_OS_IOS)
        if (SDL_TextInputActive(window)) {
          SDL_StopTextInput(window);
        }
#endif
        SDL_StartTextInput(window);
      } else {
        SDL_StopTextInput(window);
      }
    }

    bool isMessage;
    boost::intrusive_ptr<Command> message = messageQueue.WaitForMessage(isMessage, 1);
    if (isMessage) {
      if (!message->Handle(this)) {
        quit = true;
      }
      message.reset();
    }
  }

  Exit();
  SDL_QuitSubSystem(SDL_INIT_VIDEO);
  Log(e_Notice, "SokolRenderer3D", "operator()()", "Shutting down SokolRenderer3D thread");
}

#ifdef __EMSCRIPTEN__
bool SokolRenderer3D::ProcessEmscriptenFrame() {
  if (emscriptenQuit_) {
    return false;
  }

  SDL_Event event;
  while (SDL_PollEvent(&event)) {
    if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
      contextIsActive = false;
      UserEventManager::GetInstance().ReleaseAllInputs();
    } else if (event.type == SDL_EVENT_WINDOW_FOCUS_GAINED) {
      contextIsActive = true;
    } else if (event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED ||
               event.type == SDL_EVENT_WINDOW_RESIZED) {
      RefreshDrawableSize();
    }

    switch (event.type) {
      case SDL_EVENT_QUIT:
        EnvironmentManager::GetInstance().SignalQuit();
        break;
      default:
        break;
    }

    const bool alwaysForward =
        event.type == SDL_EVENT_KEY_UP || event.type == SDL_EVENT_JOYSTICK_BUTTON_UP ||
        event.type == SDL_EVENT_MOUSE_BUTTON_UP || event.type == SDL_EVENT_FINGER_UP ||
        event.type == SDL_EVENT_JOYSTICK_ADDED || event.type == SDL_EVENT_JOYSTICK_REMOVED ||
        event.type == SDL_EVENT_KEYMAP_CHANGED;
#ifdef GF_USE_RMLUI
    const bool consumedByRml =
        (contextIsActive || alwaysForward) &&
        RmlUiManager::GetInstance().ProcessSDLEventOnRenderThread(event);
#else
    const bool consumedByRml = false;
#endif
    if ((contextIsActive || alwaysForward) && (!consumedByRml || alwaysForward)) {
      UserEventManager::GetInstance().InputSDLEvent(event);
    }
  }

  bool wantTextInput = false;
  SDL_Rect textArea{0, 0, 0, 0};
  if (window && UserEventManager::GetInstance().ConsumeTextInputRequest(wantTextInput, &textArea)) {
    if (wantTextInput) {
      if (textArea.w > 0 && textArea.h > 0) {
        SDL_SetTextInputArea(window, &textArea, 0);
      }
      if (SDL_TextInputActive(window)) {
        SDL_StopTextInput(window);
      }
      SDL_StartTextInput(window);
    } else {
      SDL_StopTextInput(window);
    }
    MAIN_THREAD_ASYNC_EM_ASM({
      if (window.__gfSetMobileIme) {
        window.__gfSetMobileIme($0);
      }
    }, wantTextInput ? 1 : 0);
  }

  const uint64_t startMs = SDL_GetTicks();
  for (;;) {
    bool isMessage = false;
    boost::intrusive_ptr<Command> message = messageQueue.GetMessage(isMessage);
    if (!isMessage) {
      const bool frameStarted = !deferredViews_.empty() || !deferredOverlay2D_.empty();
      if (frameStarted && (SDL_GetTicks() - startMs) < 12) {
        message = messageQueue.WaitForMessage(isMessage, 12);
      }
      if (!isMessage) {
        break;
      }
    }
    const bool isSwap = (message->GetName() == "r3dmsg_SwapBuffers");
    const bool keepRunning = message->Handle(this);
    message.reset();
    if (!keepRunning) {
      emscriptenQuit_ = true;
      Exit();
      return false;
    }
    if (isSwap) {
      break;
    }
    const bool frameStarted = !deferredViews_.empty() || !deferredOverlay2D_.empty();
    if (!frameStarted && (SDL_GetTicks() - startMs) >= 12) {
      break;
    }
  }
  return true;
}
#endif

}  // namespace blunted
