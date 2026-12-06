// vr_font.cpp - tiny SDL_ttf replacement built on stb_truetype
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include "vr_platform.h"

#define STB_TRUETYPE_IMPLEMENTATION
#include "third_party/stb_truetype.h"

struct TTF_Font {
	unsigned char* data;
	stbtt_fontinfo info;
	float scale;
	int ascent, descent, lineGap;
	int height;
};

static int g_ttfInit = 0;

uint32_t SDL_GetTicks(void)
{
	static struct timespec start = {0, 0};
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	if (start.tv_sec == 0 && start.tv_nsec == 0) start = now;
	return (uint32_t)((now.tv_sec - start.tv_sec) * 1000 + (now.tv_nsec - start.tv_nsec) / 1000000);
}

int TTF_Init(void) { g_ttfInit = 1; return 0; }
int TTF_WasInit(void) { return g_ttfInit; }
void TTF_Quit(void) { g_ttfInit = 0; }
const char* TTF_GetError(void) { return "stb_truetype error"; }

TTF_Font* TTF_OpenFont(const char* file, int ptsize)
{
	FILE* f = fopen(file, "rb");
	if (!f) { printf("TTF_OpenFont: cannot open %s\n", file); return NULL; }
	fseek(f, 0, SEEK_END);
	long size = ftell(f);
	fseek(f, 0, SEEK_SET);
	TTF_Font* font = (TTF_Font*)calloc(1, sizeof(TTF_Font));
	font->data = (unsigned char*)malloc(size);
	if (fread(font->data, 1, size, f) != (size_t)size) {
		fclose(f); free(font->data); free(font); return NULL;
	}
	fclose(f);
	if (!stbtt_InitFont(&font->info, font->data, stbtt_GetFontOffsetForIndex(font->data, 0))) {
		free(font->data); free(font); return NULL;
	}
	// SDL_ttf uses the point size as the em height in pixels (72 dpi)
	font->scale = stbtt_ScaleForMappingEmToPixels(&font->info, (float)ptsize);
	stbtt_GetFontVMetrics(&font->info, &font->ascent, &font->descent, &font->lineGap);
	font->height = (int)ceilf((font->ascent - font->descent) * font->scale);
	return font;
}

void TTF_CloseFont(TTF_Font* font)
{
	if (!font) return;
	free(font->data);
	free(font);
}

int TTF_FontHeight(const TTF_Font* font)
{
	return font ? font->height : 0;
}

int TTF_RenderGlyphRGBA(TTF_Font* font, int codepoint, unsigned char* dst, int dstPitch, int maxW, int maxH)
{
	if (!font) return 0;
	int advance, lsb;
	stbtt_GetCodepointHMetrics(&font->info, codepoint, &advance, &lsb);
	int adv = (int)ceilf(advance * font->scale);
	int x0, y0, x1, y1;
	stbtt_GetCodepointBitmapBox(&font->info, codepoint, font->scale, font->scale, &x0, &y0, &x1, &y1);
	int w = x1 - x0, h = y1 - y0;
	if (w <= 0 || h <= 0) return adv;
	unsigned char* bmp = (unsigned char*)calloc(w * h, 1);
	stbtt_MakeCodepointBitmap(&font->info, bmp, w, h, w, font->scale, font->scale, codepoint);
	int baseline = (int)roundf(font->ascent * font->scale);
	for (int y = 0; y < h; y++) {
		int dy = baseline + y0 + y;
		if (dy < 0 || dy >= maxH) continue;
		for (int x = 0; x < w; x++) {
			int dx = x0 + x;
			if (dx < 0 || dx >= maxW) continue;
			unsigned char a = bmp[y * w + x];
			unsigned char* p = dst + (dy * dstPitch + dx) * 4;
			p[0] = p[1] = p[2] = 255;
			if (a > p[3]) p[3] = a;
		}
	}
	free(bmp);
	return adv;
}
