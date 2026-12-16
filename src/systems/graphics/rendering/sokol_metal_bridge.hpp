#ifndef _HPP_GRAPHICS3D_SOKOL_METAL_BRIDGE
#define _HPP_GRAPHICS3D_SOKOL_METAL_BRIDGE

#ifdef __APPLE__

#include <SDL3/SDL.h>
#include <sokol_gfx.h>

namespace blunted {

struct SokolMetalState;

SokolMetalState* SokolMetalCreate(SDL_Window* window, int width, int height, bool vsync,
                                  sg_context_desc& outCtxDesc);
void SokolMetalResize(SokolMetalState* state, int width, int height);
void SokolMetalSetVsync(SokolMetalState* state, bool vsync);
void SokolMetalPresent(SokolMetalState* state);
void SokolMetalDestroy(SokolMetalState* state);

}  // namespace blunted

#endif  // __APPLE__

#endif
