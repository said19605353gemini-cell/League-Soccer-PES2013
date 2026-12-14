#ifndef _HPP_BASE_STB_TTF
#define _HPP_BASE_STB_TTF

#include <SDL3/SDL.h>

#include <cstdint>
#include <vector>

#include <stb_truetype.h>

#ifndef TTF_STYLE_NORMAL
#define TTF_STYLE_NORMAL 0x00
#endif
#ifndef TTF_STYLE_BOLD
#define TTF_STYLE_BOLD 0x01
#endif

struct TTF_Font {
  std::vector<uint8_t> fontData;
  stbtt_fontinfo info{};
  int pixelHeight = 16;
  float scale = 1.0f;
  int ascent = 0;
  int descent = 0;
  int lineGap = 0;
  int style = TTF_STYLE_NORMAL;
  int outline = 0;
  bool valid = false;
};

int TTF_Init();
void TTF_Quit();
const char* TTF_GetError();

TTF_Font* TTF_OpenFont(const char* file, int ptsize);
void TTF_CloseFont(TTF_Font* font);

void TTF_SetFontStyle(TTF_Font* font, int style);
void TTF_SetFontOutline(TTF_Font* font, int outline);
int TTF_GetFontOutline(const TTF_Font* font);

int TTF_SizeUTF8(TTF_Font* font, const char* text, int* w, int* h);
SDL_Surface* TTF_RenderUTF8_Blended(TTF_Font* font, const char* text, SDL_Color fg);
SDL_Surface* TTF_RenderText_Blended(TTF_Font* font, const char* text, SDL_Color fg);
SDL_Surface* TTF_RenderText_Solid(TTF_Font* font, const char* text, SDL_Color fg);

#endif
