// Headless test harness for the VR renderer: creates a GLES3 context with
// EGL (surfaceless Mesa), drives the game with scripted controller input and
// writes eye images as PNG files.
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <string>
#include <vector>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include "../vr_game.h"
#include "../vr_render.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "../third_party/stb_image_write.h"

void VR_DebugSetFlatRace(bool flat);
void VR_DebugSetCockpitScale(float s);
void VR_DebugSetCockpitMode(int m);
void VR_DebugCamera(double* x, double* z, double* yaw);
GLuint VR_DebugHudTexture();
extern int TrackID_dummy;

static void SavePNG(const char* path, GLuint fbo, int w, int h)
{
	std::vector<unsigned char> px(w * h * 4), flip(w * h * 4);
	glBindFramebuffer(GL_FRAMEBUFFER, fbo);
	glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
	for (int y = 0; y < h; y++) memcpy(&flip[y * w * 4], &px[(h - 1 - y) * w * 4], w * 4);
	stbi_write_png(path, w, h, 4, flip.data(), w * 4);
	printf("wrote %s\n", path);
}

static void SaveTexturePNG(const char* path, GLuint tex, int w, int h)
{
	GLuint fbo;
	glGenFramebuffers(1, &fbo);
	glBindFramebuffer(GL_FRAMEBUFFER, fbo);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
	SavePNG(path, fbo, w, h);
	glDeleteFramebuffers(1, &fbo);
}

int main(int argc, char** argv)
{
	const char* datadir = argc > 1 ? argv[1] : ".";
	const char* outdir = argc > 2 ? argv[2] : "/tmp";
	if (chdir(datadir) != 0) { perror("chdir"); return 1; }

	EGLDisplay d = EGL_NO_DISPLAY;
	PFNEGLGETPLATFORMDISPLAYEXTPROC gp = (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
	if (gp) d = gp(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
	EGLint ma, mi;
	if (!eglInitialize(d, &ma, &mi)) { printf("eglInitialize failed\n"); return 1; }
	EGLint at[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_NONE};
	EGLConfig c = (EGLConfig)0; EGLint n = 0;
	if (!eglChooseConfig(d, at, &c, 1, &n) || n == 0) c = (EGLConfig)0;   // EGL_NO_CONFIG_KHR
	eglBindAPI(EGL_OPENGL_ES_API);
	EGLint ca[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_NONE};
	EGLContext ctx = eglCreateContext(d, c, EGL_NO_CONTEXT, ca);
	eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx);
	printf("GL: %s\n", glGetString(GL_RENDERER));

	if (!VR_GameInit()) return 2;

	const int EW = 1024, EH = 1024;
	vrr::RenderTarget eye;
	eye.Create(EW, EH);

	// Quest 3 like field of view (roughly)
	VRFov fov = {-tanf(glm::radians(52.f)), tanf(glm::radians(46.f)), tanf(glm::radians(48.f)), -tanf(glm::radians(52.f))};

	auto renderEye = [&](const char* name, glm::mat4 head, VRFov f, int w, int h) {
		eye.Bind();
		glViewport(0, 0, w, h);
		VR_GameRenderEye(glm::inverse(head), f);
		std::string p = std::string(outdir) + "/" + name;
		SavePNG(p.c_str(), eye.fbo, w, h);
	};
	auto step = [&](int frames, VRInput in) {
		for (int i = 0; i < frames; i++) { VRHaptics hp; VR_GameUpdate(1.0 / 72.0, in, &hp); }
	};
	VRInput none;

	// --- menu
	step(30, none);
	VRInput down = none; down.ly = -1.0f;
	for (int k = 0; k < 6; k++) { step(2, down); step(2, none); }   // select track 7 (High Jump)
	step(20, none);
	renderEye("menu_left.png", glm::translate(glm::mat4(1), glm::vec3(-0.032f, 0, 0)), fov, EW, EH);
	SaveTexturePNG((std::string(outdir) + "/menu_hud.png").c_str(), VR_DebugHudTexture(), 1280, 768);
	glm::mat4 lookDown = glm::rotate(glm::mat4(1), glm::radians(-35.f), glm::vec3(1, 0, 0));
	renderEye("menu_lookdown.png", lookDown, fov, EW, EH);

	// --- preview
	VRInput a = none; a.a = true;
	step(2, a); step(2, none);
	step(150, none);
	renderEye("preview.png", glm::mat4(1), fov, EW, EH);
	renderEye("preview_lookdown.png", lookDown, fov, EW, EH);

	// --- race
	step(2, a); step(2, none);
	VRInput go = none; go.rtrigger = 1.0f;
	step(72 * 4, none);     // drop start
	step(72 * 3, go);
	for (float sc : {1.0f, 1.8f, 2.4f}) {
		VR_DebugSetCockpitScale(sc);
		char nm[64]; snprintf(nm, 64, "cockpit_%.1f.png", sc);
		renderEye(nm, glm::mat4(1), fov, EW, EH);
	}
	VR_DebugSetCockpitScale(1.8f);
	VR_DebugSetCockpitMode(0);
	step(10, go);
	renderEye("race_left.png", glm::translate(glm::mat4(1), glm::vec3(-0.032f, 0, 0)), fov, EW, EH);
	renderEye("race_right.png", glm::translate(glm::mat4(1), glm::vec3(0.032f, 0, 0)), fov, EW, EH);
	glm::mat4 lookLeft = glm::rotate(glm::mat4(1), glm::radians(60.f), glm::vec3(0, 1, 0));
	renderEye("race_lookleft.png", lookLeft, fov, EW, EH);
	renderEye("race_lookdown.png", glm::rotate(glm::mat4(1), glm::radians(-50.f), glm::vec3(1, 0, 0)), fov, EW, EH);
	renderEye("race_above.png", glm::translate(glm::mat4(1), glm::vec3(0, 4.0f, 1.5f)) * glm::rotate(glm::mat4(1), glm::radians(-70.f), glm::vec3(1, 0, 0)), fov, EW, EH);
	renderEye("race_lookback.png", glm::rotate(glm::mat4(1), glm::radians(150.f), glm::vec3(0, 1, 0)), fov, EW, EH);
	SaveTexturePNG((std::string(outdir) + "/race_hud.png").c_str(), VR_DebugHudTexture(), 1280, 768);

	// --- compare against the original camera: same 45 degree FOV, flat render
	VR_DebugSetFlatRace(true);
	step(5, go);
	float tv = tanf(glm::radians(22.5f)), th = tv * 1280.f / 768.f;
	VRFov flat = {-th, th, tv, -tv};
	{
		vrr::RenderTarget cmp; cmp.Create(1280, 768); cmp.Bind();
		VR_GameRenderEye(glm::mat4(1), flat);
		SavePNG((std::string(outdir) + "/compare_vr.png").c_str(), cmp.fbo, 1280, 768);
	}
	SaveTexturePNG((std::string(outdir) + "/compare_original.png").c_str(), VR_DebugHudTexture(), 1280, 768);
	VR_DebugSetFlatRace(false);

	step(72 * 6, go);
	{
		// smoothness check: camera movement per headset frame should be even
		double px = 0, pz = 0, py = 0, minStep = 1e9, maxStep = 0;
		for (int i = 0; i < 72; i++) {
			VRInput g = go; VRHaptics hp;
			VR_GameUpdate(1.0 / 72.0, g, &hp);
			double x, z, yaw; VR_DebugCamera(&x, &z, &yaw);
			if (i > 0) { double d = sqrt((x - px) * (x - px) + (z - pz) * (z - pz)); if (d < minStep) minStep = d; if (d > maxStep) maxStep = d; }
			px = x; pz = z; py = yaw;
		}
		printf("camera step per frame: min %.1f max %.1f units\n", minStep, maxStep);
	}
	renderEye("race_later.png", glm::mat4(1), fov, EW, EH);

	VR_GameShutdown();
	printf("done\n");
	return 0;
}
