// vr_platform.h - replacements for SDL / SDL_ttf / desktop GL used by the
// Linux port, so the game can be built for Meta Quest (Android + OpenXR)
// and for the headless VR test harness (Linux + EGL + GLES3).
#ifndef _VR_PLATFORM_H_
#define _VR_PLATFORM_H_

#include <GLES3/gl3.h>
#include <stdint.h>
#include <sys/types.h>

// ---- keyboard codes (same values as SDL, which uses ASCII for printable keys)
#define SDLK_1 '1'
#define SDLK_2 '2'
#define SDLK_3 '3'
#define SDLK_4 '4'
#define SDLK_5 '5'
#define SDLK_6 '6'
#define SDLK_7 '7'
#define SDLK_8 '8'
#define SDLK_9 '9'
#define SDLK_0 '0'
#define SDLK_s 's'
#define SDLK_l 'l'
#define SDLK_m 'm'
#define SDLK_o 'o'
#define SDLK_p 'p'

// ---- timing
uint32_t SDL_GetTicks(void);

// ---- fonts (stb_truetype backed, see vr_font.cpp)
typedef struct TTF_Font TTF_Font;
int TTF_Init(void);
int TTF_WasInit(void);
void TTF_Quit(void);
const char* TTF_GetError(void);
TTF_Font* TTF_OpenFont(const char* file, int ptsize);
void TTF_CloseFont(TTF_Font* font);
int TTF_FontHeight(const TTF_Font* font);
// Renders one character (Latin-1 code) as white RGBA into dst (pitch in pixels).
// Returns the advance width in pixels.
int TTF_RenderGlyphRGBA(TTF_Font* font, int codepoint, unsigned char* dst, int dstPitch, int maxW, int maxH);

#define SDL_FreeWAV(x) ((void)0)

#endif
