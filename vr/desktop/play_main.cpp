// Test drive: plays a race with a simple autopilot and logs what happens.
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <math.h>
#include <string>
#include <vector>
#include <algorithm>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include "../vr_game.h"
#include "../vr_render.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "../third_party/stb_image_write.h"

struct VRDebugStatus { int mode; long piece, roadX, lap, damaged, holes, speed, touching; bool finished, won, paused; long yaw; };
void VR_DebugStatus(VRDebugStatus* st);

static void SavePNG(const char* path, GLuint fbo, int w, int h)
{
	std::vector<unsigned char> px(w * h * 4), flip(w * h * 4);
	glBindFramebuffer(GL_FRAMEBUFFER, fbo);
	glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
	for (int y = 0; y < h; y++) memcpy(&flip[y * w * 4], &px[(h - 1 - y) * w * 4], w * 4);
	stbi_write_png(path, w, h, 4, flip.data(), w * 4);
}

int main(int argc, char** argv)
{
	const char* datadir = argv[1];
	const char* outdir = argv[2];
	int track = argc > 3 ? atoi(argv[3]) : 0;
	int seconds = argc > 4 ? atoi(argv[4]) : 120;
	float gain = argc > 5 ? atof(argv[5]) : 1.0f;
	if (chdir(datadir) != 0) return 1;
	PFNEGLGETPLATFORMDISPLAYEXTPROC gp = (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
	EGLDisplay d = gp(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
	eglInitialize(d, NULL, NULL);
	EGLint at[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_NONE};
	EGLConfig c = 0; EGLint n = 0;
	if (!eglChooseConfig(d, at, &c, 1, &n) || n == 0) c = 0;
	eglBindAPI(EGL_OPENGL_ES_API);
	EGLint ca[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_NONE};
	EGLContext ctx = eglCreateContext(d, c, EGL_NO_CONTEXT, ca);
	eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx);
	if (!VR_GameInit()) return 2;

	vrr::RenderTarget eye; eye.Create(800, 800);
	VRFov fov = {-tanf(glm::radians(50.f)), tanf(glm::radians(50.f)), tanf(glm::radians(45.f)), -tanf(glm::radians(45.f))};
	VRInput none;
	auto step = [&](VRInput in) { VRHaptics hp; VR_GameUpdate(1.0 / 72.0, in, &hp); };
	auto shot = [&](const char* name) {
		eye.Bind(); VR_GameRenderEye(glm::mat4(1), fov);
		SavePNG((std::string(outdir) + "/" + name).c_str(), eye.fbo, 800, 800);
	};

	for (int i = 0; i < 20; i++) step(none);
	// choose track
	VRInput down = none; down.ly = -1.0f;
	for (int k = 0; k < track; k++) { step(down); step(down); step(none); step(none); }
	for (int i = 0; i < 10; i++) step(none);
	VRInput a = none; a.a = true;
	step(a); step(a); step(none); step(none);       // -> preview
	for (int i = 0; i < 30; i++) step(none);
	step(a); step(a); step(none); step(none);       // -> race

	VRDebugStatus st;
	VR_DebugStatus(&st);
	printf("mode after start: %d\n", st.mode);
	long lastLap = -1; int shotNo = 0;
	long minX = 1 << 30, maxX = -(1 << 30);
	for (int f = 0; f < seconds * 72; f++) {
		VR_DebugStatus(&st);
		VRInput in = none;
		int cap = argc > 6 ? atoi(argv[6]) : 999;
		in.rtrigger = (st.speed < cap) ? 1.0f : 0.0f;
		// autopilot: keep road_x centred (assume centre = 0)
		float err = (float)(st.roadX - 272) * gain;
		if (st.touching) {
			if (err > 25) in.lx = -1.0f;
			else if (err < -25) in.lx = 1.0f;
		}
		if (getenv("WHEELTEST")) {
			// grab the virtual wheel at 9 and 3 o'clock and turn it (proportional to the lateral error)
			in.lx = 0;
			static float ang = 0.0f;
			float target = st.touching ? std::max(-1.2f, std::min(1.2f, err * 0.006f)) : 0.0f;
			ang += (target - ang) * 0.2f;
			glm::mat4 tilt = glm::rotate(glm::mat4(1.0f), glm::radians(-48.0f), glm::vec3(1, 0, 0));
			glm::vec3 C(0.0f, -0.47f, -0.44f);
			for (int h = 0; h < 2; h++) {
				float a = (h == 0 ? (float)M_PI : 0.0f) + ang;
				in.handPos[h] = C + glm::vec3(tilt * glm::vec4(0.16f * cosf(a), 0.16f * sinf(a), 0.0f, 0.0f));
				in.handValid[h] = true;
				in.handRot[h] = glm::quat(1, 0, 0, 0);
			}
			in.lgrip = in.rgrip = (f > 72 * 2) ? 1.0f : 0.0f;
			if (f == 72 * 20) shot("wheel_turn.png");
			if (f == 72 * 1) { shot("wheel_free.png"); }
		}
		if (getenv("BRAKETEST")) {
			in.lx = 0; if (st.touching) { if (err > 25) in.lx = -1.0f; else if (err < -25) in.lx = 1.0f; }
			float t = f / 72.0f;
			in.rtrigger = (t > 4 && t < 12) ? 1.0f : 0.0f;
			in.ltrigger = (t >= 12 && t < 15) ? 1.0f : 0.0f;
			if (f % 18 == 0) printf("bt t=%.2f speed=%ld kmh=%ld\n", t, st.speed, (st.speed * 1609 + 500) / 1000);
		}
		step(in);
		if (st.roadX < minX) minX = st.roadX;
		if (st.roadX > maxX) maxX = st.roadX;
		if (f % 72 == 0)
			printf("t=%3ds mode=%d lap=%ld piece=%ld roadX=%ld speed=%ld touch=%ld dmg=%ld holes=%ld fin=%d won=%d\n",
			       f / 72, st.mode, st.lap, st.piece, st.roadX, st.speed, st.touching, st.damaged, st.holes, st.finished, st.won);
		if (getenv("VIDEO") && f % 4 == 0) { char nm[64]; snprintf(nm, 64, "v_%05d.png", shotNo++); shot(nm); }
		if (st.mode != 2) { printf("left race mode: %d at t=%d\n", st.mode, f / 72); shot("drive_end.png"); break; }
	}
	printf("roadX range %ld..%ld\n", minX, maxX);
	return 0;
}
