#ifndef _hpp_sdl_surface
#define _hpp_sdl_surface

#include <SDL3/SDL.h>

#include <cmath>

namespace blunted {

class Triangle;

constexpr int SMOOTHING_OFF = 0;
constexpr int SMOOTHING_ON = 1;

#if SDL_BYTEORDER == SDL_BIG_ENDIAN
static const Uint32 r_mask = 0xFF000000;
static const Uint32 g_mask = 0x00FF0000;
static const Uint32 b_mask = 0x0000FF00;
static const Uint32 a_mask = 0x000000FF;
#else
static const Uint32 r_mask = 0x000000FF;
static const Uint32 g_mask = 0x0000FF00;
static const Uint32 b_mask = 0x00FF0000;
static const Uint32 a_mask = 0xFF000000;
#endif

SDL_Surface* CreateSDLSurface(int width, int height);
SDL_Surface* zoomSurface(SDL_Surface* src, double zoomx, double zoomy, int smooth);
void sdl_putpixel(SDL_Surface* surface, int x, int y, Uint32 pixel);
Uint32 sdl_getpixel(const SDL_Surface* surface, int x, int y);
void sdl_line(SDL_Surface* surface, int x1, int y1, int x2, int y2, Uint32 color);
void sdl_triangle_filled(SDL_Surface* surface, const Triangle& triangle, Uint8 r, Uint8 g, Uint8 b);
void sdl_rectangle_filled(SDL_Surface* surface, int x, int y, int width, int height, Uint32 color);
void sdl_alphablit(SDL_Surface* src, SDL_Rect* srcrect, SDL_Surface* dst, SDL_Rect* dstrect);
void sdl_flipsurface(SDL_Surface* surface);

// only works on 32-bits surfaces
void sdl_setsurfacealpha(SDL_Surface* surface, int alpha);

}  // namespace blunted

#endif
