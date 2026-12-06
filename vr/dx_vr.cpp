// dx_vr.cpp - Direct3D 9 emulation on OpenGL ES 3 (shader based), used for the
// Meta Quest VR build.  Derived from dx_linux.cpp (fixed function OpenGL).
#ifdef VR_QUEST
#include "dx_linux.h"
#include "vr_render.h"
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#include <vector>
#include <stdarg.h>

extern int g_screenWidth;
extern int g_screenHeight;

const char* BitMapRessourceName(const char* name)
{
static const char* resname[] = {
	"RoadYellowDark", "RoadYellowLight", "RoadRedDark", 
	"RoadRedLight", "RoadBlack", "RoadWhite", 
	0};
static const char* filename[] = {
	"Bitmap/RoadYellowDark.bmp", "Bitmap/RoadYellowLight.bmp", "Bitmap/RoadRedDark.bmp", 
	"Bitmap/RoadRedLight.bmp", "Bitmap/RoadBlack.bmp", "Bitmap/RoadWhite.bmp", 
	0};
	
	int i = 0;
	while(resname[i] && strcmp(resname[i], name)) i++;
	if (filename[i] == 0)
		return name;
	return filename[i];
}
void IDirect3DTexture9::LoadTexture(const char* name)
{
	if (texID) glDeleteTextures(1, &texID);
	glGenTextures(1, &texID);
	int x, y, n;
	unsigned char *img = stbi_load(BitMapRessourceName(name), &x, &y, &n, 4);
	Bind();
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	if (!img) {
		printf("Warning, image \"%s\" => \"%s\" not loaded\n", name, BitMapRessourceName(name));
		unsigned char white[4] = {255, 255, 255, 255};
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, white);
		UnBind();
		return;
	}
	w2 = w = x;
	h2 = h = y;
	// upside down, like the Linux port (atlas coordinates expect this)
	unsigned char* flipped = (unsigned char*)malloc(x * y * 4);
	for (int i = 0; i < y; i++)
		memcpy(flipped + (y - 1 - i) * x * 4, img + i * x * 4, x * 4);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, flipped);
	free(flipped);
	UnBind();
	stbi_image_free(img);
}

struct sound_buffer_t {
	ALuint id;
};

struct sound_source_t {
	ALuint id;
	ALuint buffer;
	bool playing;
};

sound_buffer_t * sound_load(void* data, int size, int bits, int sign, int channels, int freq);
sound_source_t * sound_source( sound_buffer_t * buffer );
void sound_play( sound_source_t * s );
void sound_play_looping( sound_source_t * s );
bool sound_is_playing( sound_source_t * s );
void sound_stop( sound_source_t * s );
void sound_release_source( sound_source_t * s );
void sound_release_buffer( sound_buffer_t * s );
void sound_set_frequency( sound_source_t * source, long frequency );
void sound_set_pitch( sound_source_t * s, float pitch );
void sound_volume( sound_source_t * s, long decibels );
void sound_pan( sound_source_t * s, long pan );
void sound_position( sound_source_t * s, float x, float y, float z, float min_distance, float max_distance );

void sound_set_position( sound_source_t * s, long newpos );
long sound_get_position( sound_source_t * s );

int npot(int n) {
	int i= 1;
	while(i<n) i<<=1;
	return i;
}

IDirectSoundBuffer8::IDirectSoundBuffer8()
{
	source = NULL;
	buffer = NULL;
}

HRESULT IDirectSoundBuffer8::SetVolume(LONG lVolume)
{
	if (!source)
		return DSERR_GENERIC;
	sound_volume(source, lVolume); 
	return DS_OK;
}

HRESULT IDirectSoundBuffer8::Play(DWORD dwReserved1, DWORD dwPriority, DWORD dwFlags) 
{
	if (!source)
		return DSERR_GENERIC;
	if (dwFlags&DSBPLAY_LOOPING) 
		sound_play_looping(source); 
	else 
		sound_play(source); 
	return DS_OK;
}
  
HRESULT IDirectSoundBuffer8::SetFrequency(DWORD dwFrequency)
{
	if (!source)
		return DSERR_GENERIC;
	sound_set_frequency(source, dwFrequency); 
	return DS_OK;
}

HRESULT IDirectSoundBuffer8::SetCurrentPosition(DWORD dwNewPosition)
{
	if (!source)
		return DSERR_GENERIC;
	sound_set_position(source, dwNewPosition); 
	return DS_OK;
}

HRESULT IDirectSoundBuffer8::GetCurrentPosition(LPDWORD pdwCurrentPlayCursor, LPDWORD pdwCurrentWriteCursor)
{
	if (!source)
		return DSERR_GENERIC;
	if (pdwCurrentPlayCursor)
		*pdwCurrentPlayCursor = sound_get_position(source);
	return DS_OK;
}

HRESULT IDirectSoundBuffer8::Stop() 
{
	if (!source)
		return DSERR_GENERIC;
	sound_stop(source); 
	return DS_OK;
}

HRESULT IDirectSoundBuffer8::SetPan(LONG lPan)
{
	if (!source)
		return DSERR_GENERIC;
#warning TODO: conversion lPan to OpenAL panning
	sound_pan(source, lPan); 
	return DS_OK;
}

IDirectSoundBuffer8::~IDirectSoundBuffer8()
{
	if (buffer)
		Release();
}

HRESULT IDirectSoundBuffer8::Release()
{
	if(source) {
		sound_release_source(source);
		source = NULL;
	}
	if(buffer) {
		sound_release_buffer(buffer);
		buffer = NULL;
	}
	return S_OK;
}

HRESULT IDirectSoundBuffer8::Lock(DWORD dwOffset, DWORD dwBytes, LPVOID * ppvAudioPtr1, LPDWORD  pdwAudioBytes1, LPVOID * ppvAudioPtr2, LPDWORD pdwAudioBytes2, DWORD dwFlags)
{
	if(dwOffset != 0) return E_FAIL;
	*ppvAudioPtr2 = NULL;
	*pdwAudioBytes2 = 0;
	*ppvAudioPtr1 = malloc(dwBytes);
	*pdwAudioBytes1 = dwBytes;
	return S_OK;
}
HRESULT IDirectSoundBuffer8::Unlock(LPVOID pvAudioPtr1, DWORD dwAudioBytes1, LPVOID pvAudioPtr2, DWORD dwAudioBytes2)
{
	if(dwAudioBytes2!=0) return E_FAIL;
	if(source || buffer) Release();
	buffer = sound_load(pvAudioPtr1, dwAudioBytes1, 8, 0, 1, 11025);
	source = sound_source(buffer);
	free(pvAudioPtr1);
	return S_OK;
}


HRESULT IDirectSound8::CreateSoundBuffer(LPCDSBUFFERDESC pcDSBufferDesc, LPDIRECTSOUNDBUFFER * ppDSBuffer, LPUNKNOWN pUnkOuter)
{
	IDirectSoundBuffer8 *tmp = new IDirectSoundBuffer8();
	*ppDSBuffer = tmp;
	return S_OK;
}

HRESULT DirectSoundCreate8(LPCGUID lpcGuidDevice, LPDIRECTSOUND8 * ppDS8, LPUNKNOWN pUnkOuter)
{
	*ppDS8 = new IDirectSound8();
	return DS_OK;
}

/*
 * Matrix
*/
// Try to keep everything column-major to make OpenGL happy...

D3DXMATRIX* D3DXMatrixIdentity(D3DXMATRIX* pOut)
{
#ifdef USEGLM
	*pOut = glm::mat4(1.0f);
#else
	set_identity(pOut->m);
#endif
	return pOut;
}

D3DXMATRIX* D3DXMatrixRotationX(D3DXMATRIX* pOut, FLOAT Angle)
{
#ifdef USEGLM
	*pOut = glm::rotate(glm::mat4(1.0f), Angle, glm::vec3(1.0f, 0.0f, 0.0f));
#else
	matrix_rot(Angle, 1.0f, 0.0f, 0.0f, pOut->m);
#endif
	return pOut;
}
D3DXMATRIX* D3DXMatrixRotationY(D3DXMATRIX* pOut, FLOAT Angle)
{
#ifdef USEGLM
	*pOut = glm::rotate(glm::mat4(1.0f), Angle, glm::vec3(0.0f, 1.0f, 0.0f));
#else
	matrix_rot(Angle, 0.0f, 1.0f, 0.0f, pOut->m);
#endif
	return pOut;
}

D3DXMATRIX* D3DXMatrixRotationZ(D3DXMATRIX* pOut, FLOAT Angle)
{
#ifdef USEGLM
	*pOut = glm::rotate(glm::mat4(1.0f), Angle, glm::vec3(0.0f, 0.0f, 1.0f));
#else
	matrix_rot(Angle, 0.0f, 0.0f, 1.0f, pOut->m);
#endif
	return pOut;
}

D3DXMATRIX* D3DXMatrixTranslation(D3DXMATRIX* pOut, FLOAT x, FLOAT y, FLOAT z)
{
#ifdef USEGLM
	*pOut = glm::translate(glm::mat4(1.0f), glm::vec3(x, y, z));
#else
	matrix_trans(x, y, z, pOut->m);
#endif
	return pOut;
}

D3DXMATRIX* D3DXMatrixScaling(D3DXMATRIX *pOut, FLOAT sx, FLOAT sy, FLOAT sz)
{
#ifdef USEGLM
	*pOut = glm::translate(glm::mat4(1.0f), glm::vec3(sx, sy, sz));
#else
	matrix_scale(sx, sy, sz, pOut->m);
#endif
	return pOut;
}


D3DXMATRIX* D3DXMatrixMultiply(D3DXMATRIX* pOut, const D3DXMATRIX* pM1, const D3DXMATRIX* pM2)
{
#ifdef USEGLM
	*pOut=(*pM2)*(*pM1);	// reverse order because of DX -> OpenGL
#else
	matrix_mul(pM1->m, pM2->m, pOut->m);
#endif
	return pOut;
}

#ifdef USEGLM
glm::vec3 FromVector(const D3DXVECTOR3* vec)		
{		
	glm::vec3 ret;		
	ret[0]=vec->x;		
	ret[1]=vec->y;		
	ret[2]=vec->z;		
	return ret;		
}
#endif

D3DXMATRIX* D3DXMatrixLookAtLH(D3DXMATRIX* pOut, const D3DXVECTOR3* pEye, const D3DXVECTOR3* pAt, const D3DXVECTOR3* pUp)
{
#ifdef USEGLM
	glm::vec3 eye=FromVector(pEye);		
 	glm::vec3 at=FromVector(pAt);		
 	glm::vec3 up=FromVector(pUp);
#if 0
	// checked, same as DX9
	glm::vec3 vZ = glm::normalize(at - eye);
	glm::vec3 vX = glm::normalize(glm::cross(up, vZ));
	glm::vec3 vY = glm::cross(vZ, vX);

	*pOut = glm::mat4(	vX.x,			vY.x,			vZ.x,			0.0f,
						vX.y,			vY.y,			vZ.y,			0.0f,
						vX.z,			vY.z,			vZ.z,			0.0f,
						glm::dot(-vX, eye), glm::dot(-vY, eye),	glm::dot(-vZ, eye),	1.0f);
#else
 	*pOut = glm::lookAt(eye, at, up);
#endif
#else
	matrix_lookat(&pEye->x, &pAt->x, &pUp->x, pOut->m);
#endif
	return pOut;
}

D3DXMATRIX* D3DXMatrixPerspectiveFovLH(D3DXMATRIX *pOut, FLOAT fovy, FLOAT Aspect, FLOAT zn, FLOAT zf)
{
#ifdef USEGLM
#if 0
	float yScale = 1.0f / tanf(fovy/2.0f);
	float xScale = yScale / Aspect;
	float right = -xScale, left = +xScale;
	float top = -yScale, bottom = +yScale;

	float x1 = ( 2 * zn ) / ( right - left );
	float z1 = ( right + left ) / ( right - left );
 
	float y2 = ( 2 * zn ) / ( top - bottom );
	float z2 = ( top + bottom ) / ( top - bottom );
 
	float z3 = -( zf + zn ) / ( zf - zn );
	float w3 = -( 2 * zf * zn ) / ( zf - zn );
 
	*pOut = glm::mat4(
		x1,  0.f,   z1, 0.f,
		0.f,  y2,   z2, 0.f,
		0.f, 0.f,   z3,  w3,
		0.f, 0.f, -1.f, 0.f );
#else
	float fw, fh;
	fh = tanf( fovy / 2.0f) * zn;
	fw = fh * Aspect;
	*pOut = glm::frustum(-fw, +fw, +fh, -fh, zn, zf);
#endif
	//*pOut = glm::perspective(fovy, Aspect, zn, zf);
#else
#if 0
 	float yScale = 1.0f / tanf(fovy/2.0f);
 	float xScale = yScale / Aspect;
	float nf = zn - zf;
	pOut->m[0+ 0] = xScale;
	pOut->m[1+ 4] = yScale;
	pOut->m[2+ 8] = (zf+zn)/nf;
	pOut->m[3+ 8] = -1.0f;
	pOut->m[2+12] = 2*zf*zn/nf;
#else
	const float ymax=zn*tanf(fovy*0.5f);
	const float xmax=ymax*Aspect;
	const float temp=2.0f*zn;
	const float temp2=2.0f*xmax;
	const float temp3=2.0f*ymax;
	const float temp4=zf-zn;
	pOut->m[0]=temp/temp2;
	pOut->m[1]=0.0f;
	pOut->m[2]=0.0f;
	pOut->m[3]=0.0f;
	pOut->m[4]=0.0f;
	pOut->m[5]=temp/temp3;
	pOut->m[6]=0.0f;
	pOut->m[7]=0.0f;
	pOut->m[8]=0.0f;
	pOut->m[9]=0.0f;
	pOut->m[10]=zf/temp4;
	pOut->m[11]=1.0f;
	pOut->m[12]=0.0f;
	pOut->m[13]=0.0f;
	pOut->m[14]=(zn*zf)/(zn-zf);
	pOut->m[15]=0.0f;	
#endif
#endif
	return pOut;
}
/*=============================================================
 *  Small shader based renderer (vrr)
 *=============================================================*/
namespace vrr {

static GLuint prog = 0;
static GLint uMVP = -1, uUseTex = -1, uUseColor = -1, uAlphaTest = -1, uTex = -1, uAlphaMul = -1, uLinear = -1;
static bool linearOut = false;
static GLuint streamVBO = 0;
static glm::mat4 ortho2D(1.0f);
static bool overrideOn = false;
static glm::mat4 overridePre(1.0f);

static GLuint Compile(GLenum type, const char* src)
{
	GLuint s = glCreateShader(type);
	glShaderSource(s, 1, &src, NULL);
	glCompileShader(s);
	GLint ok = 0;
	glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
	if (!ok) {
		char log[1024];
		glGetShaderInfoLog(s, sizeof(log), NULL, log);
		printf("Shader compile error: %s\n", log);
	}
	return s;
}

void Init()
{
	if (prog) return;
	const char* vs =
		"#version 300 es\n"
		"layout(location=0) in vec4 aPos;\n"
		"layout(location=1) in vec4 aColor;\n"
		"layout(location=2) in vec2 aUV;\n"
		"uniform mat4 uMVP;\n"
		"out vec4 vColor; out vec2 vUV;\n"
		"void main(){ gl_Position = uMVP * aPos; vColor = aColor; vUV = aUV; }\n";
	const char* fs =
		"#version 300 es\n"
		"precision mediump float;\n"
		"uniform sampler2D uTex; uniform bool uUseTex; uniform bool uUseColor; uniform bool uAlphaTest; uniform float uAlphaMul; uniform bool uLinear;\n"
		"in vec4 vColor; in vec2 vUV; out vec4 oColor;\n"
		"void main(){ vec4 c = uUseColor ? vColor : vec4(1.0);\n"
		"  if (uUseTex) c *= texture(uTex, vUV);\n"
		"  c.a *= uAlphaMul;\n"
		"  if (uAlphaTest && c.a <= 0.0) discard;\n"
		"  if (uLinear) c.rgb = mix(c.rgb / 12.92, pow((c.rgb + 0.055) / 1.055, vec3(2.4)), step(0.04045, c.rgb));\n"
		"  oColor = c; }\n";
	prog = glCreateProgram();
	glAttachShader(prog, Compile(GL_VERTEX_SHADER, vs));
	glAttachShader(prog, Compile(GL_FRAGMENT_SHADER, fs));
	glLinkProgram(prog);
	GLint ok = 0;
	glGetProgramiv(prog, GL_LINK_STATUS, &ok);
	if (!ok) {
		char log[1024];
		glGetProgramInfoLog(prog, sizeof(log), NULL, log);
		printf("Program link error: %s\n", log);
	}
	uMVP = glGetUniformLocation(prog, "uMVP");
	uUseTex = glGetUniformLocation(prog, "uUseTex");
	uUseColor = glGetUniformLocation(prog, "uUseColor");
	uAlphaTest = glGetUniformLocation(prog, "uAlphaTest");
	uAlphaMul = glGetUniformLocation(prog, "uAlphaMul");
	uTex = glGetUniformLocation(prog, "uTex");
	uLinear = glGetUniformLocation(prog, "uLinear");
	glGenBuffers(1, &streamVBO);
	glUseProgram(prog);
	glUniform1i(uTex, 0);
	glUniform1f(uAlphaMul, 1.0f);
}

void SetScreen2D(int w, int h)
{
	ortho2D = glm::ortho(0.0f, (float)w, (float)h, 0.0f, -1.0f, 1.0f);
}

void SetViewOverride(const glm::mat4* pre)
{
	overrideOn = (pre != NULL);
	if (pre) overridePre = *pre;
}

bool GetViewOverride(glm::mat4* out)
{
	if (overrideOn) *out = overridePre;
	return overrideOn;
}

const glm::mat4& Ortho2D() { return ortho2D; }

static void Use(const glm::mat4& mvp, bool tex, bool color, bool alphaTest, float alphaMul)
{
	glUseProgram(prog);
	glUniformMatrix4fv(uMVP, 1, GL_FALSE, glm::value_ptr(mvp));
	glUniform1i(uUseTex, tex ? 1 : 0);
	glUniform1i(uUseColor, color ? 1 : 0);
	glUniform1i(uAlphaTest, alphaTest ? 1 : 0);
	glUniform1f(uAlphaMul, alphaMul);
	glUniform1i(uLinear, linearOut ? 1 : 0);
}

void SetLinearOutput(bool on)
{
	linearOut = on;
}

void DrawColored(GLenum mode, const float* xyz, const uint32_t* colors, int count, const glm::mat4& mvp)
{
	Use(mvp, false, true, false, 1.0f);
	std::vector<unsigned char> tmp(count * 16);
	for (int i = 0; i < count; i++) {
		memcpy(&tmp[i * 16], xyz + i * 3, 12);
		memcpy(&tmp[i * 16 + 12], colors + i, 4);
	}
	glBindBuffer(GL_ARRAY_BUFFER, streamVBO);
	glBufferData(GL_ARRAY_BUFFER, tmp.size(), tmp.data(), GL_STREAM_DRAW);
	glEnableVertexAttribArray(0);
	glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 16, (void*)0);
	glEnableVertexAttribArray(1);
	glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, 16, (void*)12);
	glDisableVertexAttribArray(2);
	glDrawArrays(mode, 0, count);
	glDisableVertexAttribArray(1);
}

void DrawTexturedQuad(GLuint tex, const float* c, float u0, float v0, float u1, float v1,
                      const glm::mat4& mvp, float alpha)
{
	Use(mvp, true, false, true, alpha);
	float v[4 * 5] = {
		c[0], c[1], c[2],   u0, v0,
		c[3], c[4], c[5],   u1, v0,
		c[9], c[10], c[11], u0, v1,
		c[6], c[7], c[8],   u1, v1,
	};
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, tex);
	glBindBuffer(GL_ARRAY_BUFFER, streamVBO);
	glBufferData(GL_ARRAY_BUFFER, sizeof(v), v, GL_STREAM_DRAW);
	glEnableVertexAttribArray(0);
	glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 20, (void*)0);
	glDisableVertexAttribArray(1);
	glVertexAttrib4f(1, 1, 1, 1, 1);
	glEnableVertexAttribArray(2);
	glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 20, (void*)12);
	glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
	glDisableVertexAttribArray(2);
}

void DrawTextQuads(GLuint tex, const float* xyuv, int nverts, const float* color)
{
	Use(ortho2D, true, false, true, 1.0f);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, tex);
	glBindBuffer(GL_ARRAY_BUFFER, streamVBO);
	glBufferData(GL_ARRAY_BUFFER, nverts * 16, xyuv, GL_STREAM_DRAW);
	glEnableVertexAttribArray(0);
	glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 16, (void*)0);
	glDisableVertexAttribArray(1);
	glVertexAttrib4f(1, color[0], color[1], color[2], color[3]);
	glUseProgram(prog);
	glUniform1i(uUseColor, 1);
	glEnableVertexAttribArray(2);
	glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 16, (void*)8);
	glDrawArrays(GL_TRIANGLES, 0, nverts);
	glDisableVertexAttribArray(2);
}

void RenderTarget::Create(int width, int height)
{
	w = width; h = height;
	glGenTextures(1, &color);
	glBindTexture(GL_TEXTURE_2D, color);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glGenRenderbuffers(1, &depth);
	glBindRenderbuffer(GL_RENDERBUFFER, depth);
	glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, w, h);
	glGenFramebuffers(1, &fbo);
	glBindFramebuffer(GL_FRAMEBUFFER, fbo);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color, 0);
	glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, depth);
	if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
		printf("RenderTarget incomplete\n");
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void RenderTarget::Bind()
{
	glBindFramebuffer(GL_FRAMEBUFFER, fbo);
	glViewport(0, 0, w, h);
}

void RenderTarget::Destroy()
{
	if (fbo) glDeleteFramebuffers(1, &fbo);
	if (color) glDeleteTextures(1, &color);
	if (depth) glDeleteRenderbuffers(1, &depth);
	fbo = color = depth = 0;
}

} // namespace vrr

/*=============================================================
 *  IDirect3DDevice9
 *=============================================================*/

void IDirect3DDevice9::ActivateWorldMatrix() {}
void IDirect3DDevice9::DeactivateWorldMatrix() {}

IDirect3DDevice9::IDirect3DDevice9()
{
	for (int i = 0; i < 8; i++) {
		colorop[i] = colorarg1[i] = colorarg2[i] = alphaop[i] = 0;
		buffer[i] = NULL; offset[i] = stride[i] = 0;
	}
	fvf = 0;
	zenable = true; alphatest = false; cullmode = D3DCULL_NONE;
	mView = glm::mat4(1.0f);
	mWorld = glm::mat4(1.0f);
	mProj = glm::mat4(1.0f);
	mText = glm::mat4(1.0f);
	mInv = glm::mat4(-1, 0, 0, 0,
	                  0,-1, 0, 0,
	                  0, 0,+1, 0,
	                  0, 0, 0, 1);
}

IDirect3DDevice9::~IDirect3DDevice9() {}

HRESULT IDirect3DDevice9::SetTransform(D3DTRANSFORMSTATETYPE State, D3DXMATRIX* pMatrix)
{
	switch (State) {
		case D3DTS_VIEW: mView = *pMatrix; break;
		case D3DTS_WORLD: mWorld = *pMatrix; break;
		case D3DTS_PROJECTION: mProj = *pMatrix; break;
		default: mText = *pMatrix; break;
	}
	return S_OK;
}

HRESULT IDirect3DDevice9::GetTransform(D3DTRANSFORMSTATETYPE State, D3DXMATRIX* pMatrix)
{
	switch (State) {
		case D3DTS_VIEW: *pMatrix = mView; break;
		case D3DTS_PROJECTION: *pMatrix = mProj; break;
		case D3DTS_WORLD: *pMatrix = mWorld; break;
		default: *pMatrix = mText; break;
	}
	return S_OK;
}

HRESULT IDirect3DDevice9::SetRenderState(D3DRENDERSTATETYPE State, int Value)
{
	switch (State) {
		case D3DRS_ZENABLE:
			zenable = Value != 0;
			if (zenable) { glDepthMask(GL_TRUE); glEnable(GL_DEPTH_TEST); }
			else { glDepthMask(GL_FALSE); glDisable(GL_DEPTH_TEST); }
			break;
		case D3DRS_CULLMODE:
			cullmode = Value;
			switch (Value) {
				case D3DCULL_NONE: glDisable(GL_CULL_FACE); break;
				case D3DCULL_CW: glFrontFace(GL_CW); glCullFace(GL_FRONT); glEnable(GL_CULL_FACE); break;
				case D3DCULL_CCW: glFrontFace(GL_CCW); glCullFace(GL_FRONT); glEnable(GL_CULL_FACE); break;
			}
			break;
		case D3DRS_ALPHABLENDENABLE:
			alphatest = Value != 0;
			break;
		default:
			break;
	}
	return S_OK;
}

namespace vrr {
	bool GetViewOverride(glm::mat4* out);
	const glm::mat4& Ortho2D();
	void UseDevice(const glm::mat4& mvp, bool tex, bool color, bool alphaTest);
}
void vrr::UseDevice(const glm::mat4& mvp, bool tex, bool color, bool alphaTest) { Use(mvp, tex, color, alphaTest, 1.0f); }

HRESULT IDirect3DDevice9::DrawPrimitive(D3DPRIMITIVETYPE PrimitiveType, UINT StartVertex, UINT PrimitiveCount)
{
	const GLenum primgl[] = {GL_POINTS, GL_LINES, GL_LINE_STRIP, GL_TRIANGLES, GL_TRIANGLE_STRIP, GL_TRIANGLE_FAN};
	const GLuint prim1[] = {1, 2, 1, 3, 1, 1};
	const GLuint prim2[] = {0, 0, 1, 0, 2, 2};
	if (PrimitiveType < D3DPT_POINTLIST || PrimitiveType > D3DPT_TRIANGLEFAN) return E_FAIL;
	if (PrimitiveCount == 0 || !buffer[0]) return S_OK;

	IDirect3DVertexBuffer9* vb = buffer[0];
	if (!vb->vbo) glGenBuffers(1, &vb->vbo);
	glBindBuffer(GL_ARRAY_BUFFER, vb->vbo);
	if (vb->dirty) {
		glBufferData(GL_ARRAY_BUFFER, vb->buffer.size, vb->buffer.buffer, GL_DYNAMIC_DRAW);
		vb->dirty = false;
	}

	GLenum mode = primgl[PrimitiveType - 1];
	bool transf = ((fvf & D3DFVF_XYZRHW) == 0);
	uintptr_t ptr = offset[0];
	GLsizei st = stride[0];
	bool col = false, tex = false;
	glEnableVertexAttribArray(0);
	if (fvf & D3DFVF_XYZ) { glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, st, (void*)ptr); ptr += 12; }
	if (fvf & D3DFVF_XYZW) { glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, st, (void*)ptr); ptr += 16; }
	if (fvf & D3DFVF_XYZRHW) { glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, st, (void*)ptr); ptr += 16; }
	if (fvf & D3DFVF_DIFFUSE) {
		glEnableVertexAttribArray(1);
		glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, st, (void*)ptr);
		ptr += 4; col = true;
	} else {
		glDisableVertexAttribArray(1);
	}
	if (fvf & (D3DFVF_TEX0 | D3DFVF_TEX1)) {
		glEnableVertexAttribArray(2);
		glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, st, (void*)ptr);
		ptr += 8; tex = true;
	} else {
		glDisableVertexAttribArray(2);
	}

	// handles some fixed pipeline COLOR args (same rules as dx_linux.cpp)
	if ((colorop[0] == D3DTOP_SELECTARG1) && (colorarg1[0] != D3DTA_DIFFUSE)) col = false;
	if ((colorop[0] == D3DTOP_SELECTARG2) && (colorarg2[0] != D3DTA_DIFFUSE)) col = false;
	if (tex && colorop[0] <= D3DTOP_DISABLE) tex = false;
	if (!col) { glDisableVertexAttribArray(1); glVertexAttrib4f(1, 1, 1, 1, 1); }

	if (tex) {
		glEnable(GL_BLEND);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	} else {
		glDisable(GL_BLEND);
	}

	glm::mat4 mvp;
	if (!transf) {
		mvp = vrr::Ortho2D();
	} else {
		glm::mat4 pre;
		if (vrr::GetViewOverride(&pre)) mvp = pre * mWorld;
		else mvp = mInv * mProj * mView * mWorld;
	}
	vrr::UseDevice(mvp, tex, true, alphatest);
	glDrawArrays(mode, StartVertex, prim1[PrimitiveType - 1] * PrimitiveCount + prim2[PrimitiveType - 1]);
	glDisableVertexAttribArray(2);
	glDisable(GL_BLEND);
	return S_OK;
}

HRESULT IDirect3DDevice9::SetTextureStageState(DWORD Stage, D3DTEXTURESTAGESTATETYPE Type, DWORD Value)
{
	if (Stage > 7) return S_OK;
	switch (Type) {
		case D3DTSS_COLOROP: colorop[Stage] = Value; break;
		case D3DTSS_COLORARG1: colorarg1[Stage] = Value; break;
		case D3DTSS_COLORARG2: colorarg2[Stage] = Value; break;
		default: break;
	}
	return S_OK;
}

HRESULT IDirect3DDevice9::SetTexture(DWORD Sampler, IDirect3DTexture9 *pTexture)
{
	glActiveTexture(GL_TEXTURE0 + Sampler);
	pTexture->Bind();
	glActiveTexture(GL_TEXTURE0);
	return S_OK;
}

HRESULT IDirect3DDevice9::Clear(DWORD Count, const D3DRECT *pRects, DWORD Flags, D3DCOLOR Color, float Z, DWORD Stencil)
{
	GLbitfield clearval = 0;
	if (Flags & D3DCLEAR_STENCIL) { glClearStencil(Stencil); clearval |= GL_STENCIL_BUFFER_BIT; }
	if (Flags & D3DCLEAR_ZBUFFER) { glDepthMask(GL_TRUE); glClearDepthf(Z); clearval |= GL_DEPTH_BUFFER_BIT; }
	if (Flags & D3DCLEAR_TARGET) {
		glClearColor(RGBA_GETRED(Color) / 255.0f, RGBA_GETGREEN(Color) / 255.0f, RGBA_GETBLUE(Color) / 255.0f, 1.0f);
		clearval |= GL_COLOR_BUFFER_BIT;
	}
	if (clearval) glClear(clearval);
	if (!zenable) glDepthMask(GL_FALSE);
	return S_OK;
}

HRESULT IDirect3DDevice9::CreateVertexBuffer(UINT Length, DWORD Usage, DWORD FVF, D3DPOOL Pool, IDirect3DVertexBuffer9 **ppVertexBuffer, HANDLE *pSharedHandle)
{
	*ppVertexBuffer = new IDirect3DVertexBuffer9(Length, FVF);
	return S_OK;
}

HRESULT IDirect3DDevice9::SetStreamSource(UINT StreamNumber, IDirect3DVertexBuffer9 *pStreamData, UINT OffsetInBytes, UINT Stride)
{
	buffer[StreamNumber] = pStreamData;
	offset[StreamNumber] = OffsetInBytes;
	stride[StreamNumber] = Stride;
	return S_OK;
}

HRESULT IDirect3DDevice9::SetFVF(DWORD FVF) { fvf = FVF; return S_OK; }

IDirect3DVertexBuffer9::IDirect3DVertexBuffer9(uint32_t size, uint32_t fvf)
{
	buffer.fvf = fvf;
	buffer.size = size;
	buffer.buffer = calloc(1, size);
	vbo = 0;
	dirty = true;
}

IDirect3DVertexBuffer9::~IDirect3DVertexBuffer9() { Release(); }

HRESULT IDirect3DVertexBuffer9::Lock(UINT OffsetToLock, UINT SizeToLock, void **ppbData, DWORD Flags)
{
	*ppbData = (void*)((char*)buffer.buffer + OffsetToLock);
	dirty = true;
	return S_OK;
}

HRESULT IDirect3DVertexBuffer9::Unlock() { dirty = true; return S_OK; }

HRESULT IDirect3DVertexBuffer9::Release()
{
	if (buffer.buffer) free(buffer.buffer);
	buffer.buffer = NULL;
	if (vbo) glDeleteBuffers(1, &vbo);
	vbo = 0;
	return S_OK;
}

/*=============================================================
 *  Text
 *=============================================================*/
namespace vrr { void DrawTextQuads(GLuint tex, const float* xyuv, int nverts, const float* color); }

CDXUTTextHelper::CDXUTTextHelper(TTF_Font* font, GLuint sprite, int size) :
	m_sprite(sprite), m_size(size), m_posx(0), m_posy(0)
{
	m_forecol[0] = m_forecol[1] = m_forecol[2] = m_forecol[3] = 1.0f;
	m_fontsize = TTF_FontHeight(font);
	if (m_fontsize < 4) m_fontsize = 4;
	int w = npot(16 * m_fontsize);
	m_sizew = w; m_sizeh = w;
	unsigned char* tmp = (unsigned char*)calloc(w * w, 4);
	for (int i = 0; i < 16; i++)
		for (int j = 0; j < 16; j++) {
			int ch = i * 16 + j;
			unsigned char* cell = tmp + ((i * m_fontsize) * w + j * m_fontsize) * 4;
			int adv = (ch >= 32) ? TTF_RenderGlyphRGBA(font, ch, cell, w, m_fontsize, m_fontsize - 1) : 0;
			m_as[ch] = (ch >= 32) ? adv : m_fontsize / 2;
			if (m_as[ch] > m_fontsize) m_as[ch] = m_fontsize;
		}
	m_inv = 1.0f / (float)m_sizew;
	glGenTextures(1, &m_texture);
	glBindTexture(GL_TEXTURE_2D, m_texture);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, m_sizew, m_sizeh, 0, GL_RGBA, GL_UNSIGNED_BYTE, tmp);
	free(tmp);
	glBindTexture(GL_TEXTURE_2D, 0);
}

CDXUTTextHelper::~CDXUTTextHelper()
{
	glDeleteTextures(1, &m_texture);
}

void CDXUTTextHelper::SetInsertionPos(int x, int y) { m_posx = x; m_posy = y; }

void CDXUTTextHelper::DrawTextLine(const wchar_t* line)
{
	std::vector<float> v;
	float posx = (float)m_posx, posy = (float)m_posy, fs = (float)m_fontsize;
	for (int i = 0; line[i]; i++) {
		unsigned ch = (unsigned)line[i] & 0xff;
		float col = (float)(ch % 16), lin = (float)(ch / 16);
		float aw = (float)m_as[ch];
		float u0 = (col * fs) * m_inv, v0 = (lin * fs) * m_inv;
		float u1 = (col * fs + aw) * m_inv, v1 = (lin * fs + fs - 1) * m_inv;
		float x0 = posx, x1 = posx + aw, y0 = posy, y1 = posy + fs;
		float q[6][4] = {
			{x0, y0, u0, v0}, {x1, y0, u1, v0}, {x1, y1, u1, v1},
			{x0, y0, u0, v0}, {x1, y1, u1, v1}, {x0, y1, u0, v1}};
		for (int k = 0; k < 6; k++) v.insert(v.end(), q[k], q[k] + 4);
		posx += aw;
	}
	m_posy += m_size;
	if (v.empty()) return;
	glDisable(GL_DEPTH_TEST);
	glEnable(GL_BLEND);
	glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
	vrr::DrawTextQuads(m_texture, v.data(), (int)v.size() / 4, m_forecol);
	glDisable(GL_BLEND);
	glEnable(GL_DEPTH_TEST);
}

void CDXUTTextHelper::DrawFormattedTextLine(const wchar_t* line, ...)
{
	wchar_t buff[1000];
	va_list args;
	va_start(args, line);
	vswprintf(buff, 1000, line, args);
	DrawTextLine(buff);
	va_end(args);
}

void CDXUTTextHelper::SetForegroundColor(D3DXCOLOR clr)
{
	m_forecol[0] = clr.r; m_forecol[1] = clr.g; m_forecol[2] = clr.b; m_forecol[3] = clr.a;
}

/*=============================================================
 *  Misc DXUT
 *=============================================================*/
static IDirect3DDevice9* device = NULL;
IDirect3DDevice9 *DXUTGetD3DDevice()
{
	if (!device) device = new IDirect3DDevice9();
	return device;
}

static D3DSURFACE_DESC d3dsurface_desc = {0};
const D3DSURFACE_DESC * DXUTGetBackBufferSurfaceDesc()
{
	d3dsurface_desc.Width = g_screenWidth;
	d3dsurface_desc.Height = g_screenHeight;
	return &d3dsurface_desc;
}

DOUBLE DXUTGetTime() { return ((DOUBLE)SDL_GetTicks()) / 1000.0; }

void DXUTReset3DEnvironment() {}

#endif // VR_QUEST
