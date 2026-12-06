// vr_game.h - interface between the platform layer (OpenXR on Quest, or the
// headless test harness) and the game.
#ifndef _VR_GAME_H_
#define _VR_GAME_H_

#define GLM_FORCE_RADIANS
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

struct VRInput {
	float lx = 0, ly = 0;          // left thumbstick
	float rx = 0, ry = 0;          // right thumbstick
	float ltrigger = 0, rtrigger = 0;
	float lgrip = 0, rgrip = 0;
	bool a = false, b = false, x = false, y = false;
	bool menu = false;
	bool lthumb = false, rthumb = false;   // thumbstick clicks
	// controller positions in seat space (metres, same space as the eye poses)
	bool handValid[2] = {false, false};    // 0 = left, 1 = right
	glm::vec3 handPos[2];
	glm::quat handRot[2];
};

struct VRHaptics {
	float left = 0, right = 0;     // amplitude 0..1 requested for this frame
};

// One eye's field of view as tangents of the half angles (OpenXR XrFovf: tan(angleLeft) etc.)
struct VRFov {
	float tanLeft, tanRight, tanUp, tanDown;   // tanLeft and tanDown are negative
};

// Call once a GLES3 context is current and the working directory contains
// the game data (Bitmap/, Sounds/, Tracks/, DejaVuSans-Bold.ttf).
bool VR_GameInit();

// Advance the simulation (fixed 50 Hz steps inside) and handle input.
// Returns false when the game wants to quit.
bool VR_GameUpdate(double dt, const VRInput& in, VRHaptics* haptics);

// Render one eye into the currently bound framebuffer / viewport.
// viewFromTracking: inverse of the eye pose in the (recentered) tracking space, metres.
void VR_GameRenderEye(const glm::mat4& viewFromTracking, const VRFov& fov);

// Set to true when the eye images are sRGB (GL_SRGB8_ALPHA8 swapchains)
void VR_GameSetSRGBOutput(bool srgb);

// The app lost input focus (system menu, headset removed): pauses a race
void VR_GameFocusLost();

// true once after the player asked to recenter the view
bool VR_GameTakeRecenterRequest();

void VR_GameShutdown();

#endif
