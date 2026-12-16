#ifdef __APPLE__

#define SOKOL_METAL
#define SOKOL_IMPL
#include <sokol_gfx.h>
#undef SOKOL_IMPL
#undef SOKOL_GFX_IMPL

#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#include <TargetConditionals.h>

#include <algorithm>

#include "sokol_metal_bridge.hpp"

namespace blunted {

struct SokolMetalState {
  SDL_MetalView metalView = nullptr;
  CAMetalLayer* layer = nullptr;
  id<MTLDevice> device = nil;
  id<MTLTexture> depthStencilTex = nil;
  id<CAMetalDrawable> currentDrawable = nil;
  MTLRenderPassDescriptor* passDesc = nil;
  int width = 1;
  int height = 1;
};

static void EnsureDepthStencilTexture(SokolMetalState* st, int w, int h) {
  if (!st || !st->device) {
    return;
  }
  const int tw = std::max(1, w);
  const int th = std::max(1, h);
  if (st->depthStencilTex &&
      static_cast<int>(st->depthStencilTex.width) == tw &&
      static_cast<int>(st->depthStencilTex.height) == th) {
    return;
  }
  MTLTextureDescriptor* td =
      [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float_Stencil8
                                                         width:static_cast<NSUInteger>(tw)
                                                        height:static_cast<NSUInteger>(th)
                                                     mipmapped:NO];
  td.storageMode = MTLStorageModePrivate;
  td.usage = MTLTextureUsageRenderTarget;
  st->depthStencilTex = [st->device newTextureWithDescriptor:td];
  st->width = tw;
  st->height = th;
}

static const void* MetalRenderPassDescCb(void* userData) {
  auto* st = static_cast<SokolMetalState*>(userData);
  if (!st || !st->layer) {
    return nullptr;
  }
  @autoreleasepool {
    if (!st->currentDrawable) {
      st->currentDrawable = [st->layer nextDrawable];
    }
    if (!st->currentDrawable) {
      return nullptr;
    }
    id<MTLTexture> colorTex = st->currentDrawable.texture;
    EnsureDepthStencilTexture(st, static_cast<int>(colorTex.width),
                              static_cast<int>(colorTex.height));
    MTLRenderPassDescriptor* rpd = [MTLRenderPassDescriptor renderPassDescriptor];
    rpd.colorAttachments[0].texture = colorTex;
    rpd.depthAttachment.texture = st->depthStencilTex;
    rpd.stencilAttachment.texture = st->depthStencilTex;
    st->passDesc = rpd;
    return (__bridge const void*)rpd;
  }
}

static const void* MetalDrawableCb(void* userData) {
  auto* st = static_cast<SokolMetalState*>(userData);
  if (!st || !st->layer) {
    return nullptr;
  }
  if (!st->currentDrawable) {
    st->currentDrawable = [st->layer nextDrawable];
  }
  return (__bridge const void*)st->currentDrawable;
}

SokolMetalState* SokolMetalCreate(SDL_Window* window, int width, int height, bool vsync,
                                  sg_context_desc& outCtxDesc) {
  if (!window) {
    return nullptr;
  }
  SDL_MetalView view = SDL_Metal_CreateView(window);
  if (!view) {
    return nullptr;
  }
  id<MTLDevice> device = MTLCreateSystemDefaultDevice();
  if (!device) {
    SDL_Metal_DestroyView(view);
    return nullptr;
  }
  CAMetalLayer* layer = (__bridge CAMetalLayer*)SDL_Metal_GetLayer(view);
  if (!layer) {
    SDL_Metal_DestroyView(view);
    return nullptr;
  }

  const int tw = std::max(1, width);
  const int th = std::max(1, height);
  layer.device = device;
  layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
  layer.drawableSize = CGSizeMake(tw, th);
#if !TARGET_OS_IOS
  if ([layer respondsToSelector:@selector(setDisplaySyncEnabled:)]) {
    layer.displaySyncEnabled = vsync ? YES : NO;
  }
#else
  (void)vsync;
#endif

  auto* st = new SokolMetalState();
  st->metalView = view;
  st->layer = layer;
  st->device = device;
  EnsureDepthStencilTexture(st, tw, th);

  outCtxDesc.color_format = SG_PIXELFORMAT_BGRA8;
  outCtxDesc.depth_format = SG_PIXELFORMAT_DEPTH_STENCIL;
  outCtxDesc.sample_count = 1;
  outCtxDesc.metal.device = (__bridge const void*)device;
  outCtxDesc.metal.renderpass_descriptor_userdata_cb = MetalRenderPassDescCb;
  outCtxDesc.metal.drawable_userdata_cb = MetalDrawableCb;
  outCtxDesc.metal.user_data = st;
  return st;
}

void SokolMetalResize(SokolMetalState* state, int width, int height) {
  if (!state || !state->layer) {
    return;
  }
  const int tw = std::max(1, width);
  const int th = std::max(1, height);
  if (tw != state->width || th != state->height) {
    state->layer.drawableSize = CGSizeMake(tw, th);
    EnsureDepthStencilTexture(state, tw, th);
  }
}

void SokolMetalSetVsync(SokolMetalState* state, bool vsync) {
#if !TARGET_OS_IOS
  if (state && state->layer && [state->layer respondsToSelector:@selector(setDisplaySyncEnabled:)]) {
    state->layer.displaySyncEnabled = vsync ? YES : NO;
  }
#else
  (void)state;
  (void)vsync;
#endif
}

void SokolMetalPresent(SokolMetalState* state) {
  if (!state) {
    return;
  }
  state->currentDrawable = nil;
  state->passDesc = nil;
}

void SokolMetalDestroy(SokolMetalState* state) {
  if (!state) {
    return;
  }
  state->currentDrawable = nil;
  state->passDesc = nil;
  state->depthStencilTex = nil;
  state->layer = nil;
  state->device = nil;
  if (state->metalView) {
    SDL_Metal_DestroyView(state->metalView);
    state->metalView = nullptr;
  }
  delete state;
}

}  // namespace blunted

#endif  // __APPLE__
