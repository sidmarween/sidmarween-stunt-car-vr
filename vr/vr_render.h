// vr_render.h - small GLES3 renderer used by the D3D9 emulation (dx_vr.cpp)
// and by the VR scene code.
#ifndef _VR_RENDER_H_
#define _VR_RENDER_H_

#include "dx_linux.h"

namespace vrr {

void Init();

// Pixel size of the 2D (pre-transformed / XYZRHW) coordinate space.
void SetScreen2D(int w, int h);

// When set, every untransformed (XYZ) draw of the game uses
//   MVP = (*pre) * WorldMatrix
// instead of the desktop  Proj * View * World.  Pass NULL to restore.
void SetViewOverride(const glm::mat4* pre);

// Convert the (sRGB authored) colours to linear on output - use when rendering
// into an sRGB swapchain image, which re-encodes them.
void SetLinearOutput(bool on);

// Draws triangles with per-vertex colours (positions xyz, colours packed like
// the game's COLOR / D3DCOLOR: 0xAABBGGRR).
void DrawColored(GLenum mode, const float* xyz, const uint32_t* colors, int count, const glm::mat4& mvp);

// Draws a textured quad.  corners: 4 points (xyz) in the order
// top-left, top-right, bottom-right, bottom-left.  uv rectangle: u0,v0 (top-left) .. u1,v1
void DrawTexturedQuad(GLuint tex, const float* corners, float u0, float v0, float u1, float v1,
                      const glm::mat4& mvp, float alpha);

// Simple off-screen render target (colour texture + depth)
struct RenderTarget {
	GLuint fbo = 0, color = 0, depth = 0;
	int w = 0, h = 0;
	void Create(int width, int height);
	void Bind();
	void Destroy();
};

}

#endif
