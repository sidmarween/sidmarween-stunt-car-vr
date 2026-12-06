// main.cpp - Meta Quest (Android, OpenXR, OpenGL ES 3) platform layer for
// Stunt Car Remake VR.
#include <android/log.h>
#include <android/asset_manager.h>
#include <android_native_app_glue.h>
#include <jni.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <sys/stat.h>
#include <unistd.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <string>
#include <vector>

#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>

#define GLM_FORCE_RADIANS
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include "../vr_game.h"

#define LOG_TAG "StuntCarVR"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

#define XR_CHECK(x) do { XrResult _r = (x); if (XR_FAILED(_r)) { LOGE("%s failed: %d (line %d)", #x, (int)_r, __LINE__); } } while (0)

//---------------------------------------------------------------------------
// stdout/stderr -> logcat (the game reports problems with printf)
//---------------------------------------------------------------------------
#include <pthread.h>
static int g_logPipe[2];
static void* LogThread(void*)
{
	char buf[512];
	ssize_t n;
	std::string line;
	while ((n = read(g_logPipe[0], buf, sizeof(buf))) > 0)
	{
		for (ssize_t i = 0; i < n; i++)
		{
			if (buf[i] == '\n') { LOGI("%s", line.c_str()); line.clear(); }
			else line += buf[i];
		}
	}
	return nullptr;
}
static void RedirectStdio()
{
	setvbuf(stdout, nullptr, _IOLBF, 0);
	setvbuf(stderr, nullptr, _IONBF, 0);
	if (pipe(g_logPipe) != 0) return;
	dup2(g_logPipe[1], 1);
	dup2(g_logPipe[1], 2);
	pthread_t t;
	pthread_create(&t, nullptr, LogThread, nullptr);
	pthread_detach(t);
}

//---------------------------------------------------------------------------
// Assets: copy the game data out of the APK so the game can use fopen()
//---------------------------------------------------------------------------
static void CopyAssetDir(AAssetManager* mgr, const char* dir, const std::string& dest)
{
	std::string outDir = dest + "/" + dir;
	mkdir(outDir.c_str(), 0755);
	AAssetDir* ad = AAssetManager_openDir(mgr, dir);
	if (!ad) return;
	const char* name;
	while ((name = AAssetDir_getNextFileName(ad)) != NULL)
	{
		std::string rel = std::string(dir) + "/" + name;
		AAsset* a = AAssetManager_open(mgr, rel.c_str(), AASSET_MODE_STREAMING);
		if (!a) continue;
		std::string out = outDir + "/" + name;
		FILE* f = fopen(out.c_str(), "wb");
		if (f)
		{
			char buf[16384];
			int n;
			while ((n = AAsset_read(a, buf, sizeof(buf))) > 0) fwrite(buf, 1, n, f);
			fclose(f);
		}
		AAsset_close(a);
	}
	AAssetDir_close(ad);
}

static void CopyAssetFile(AAssetManager* mgr, const char* file, const std::string& dest)
{
	AAsset* a = AAssetManager_open(mgr, file, AASSET_MODE_STREAMING);
	if (!a) return;
	FILE* f = fopen((dest + "/" + file).c_str(), "wb");
	if (f)
	{
		char buf[16384];
		int n;
		while ((n = AAsset_read(a, buf, sizeof(buf))) > 0) fwrite(buf, 1, n, f);
		fclose(f);
	}
	AAsset_close(a);
}

static void PrepareData(android_app* app)
{
	std::string dest = app->activity->internalDataPath;
	mkdir(dest.c_str(), 0755);
	AAssetManager* mgr = app->activity->assetManager;
	CopyAssetDir(mgr, "Bitmap", dest);
	CopyAssetDir(mgr, "Sounds", dest);
	CopyAssetDir(mgr, "Tracks", dest);
	CopyAssetFile(mgr, "DejaVuSans-Bold.ttf", dest);
	if (chdir(dest.c_str()) != 0) LOGE("chdir %s failed", dest.c_str());
}

//---------------------------------------------------------------------------
// EGL
//---------------------------------------------------------------------------
struct Egl
{
	EGLDisplay display = EGL_NO_DISPLAY;
	EGLConfig config = 0;
	EGLContext context = EGL_NO_CONTEXT;
	EGLSurface surface = EGL_NO_SURFACE;

	bool Init()
	{
		display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
		eglInitialize(display, NULL, NULL);
		EGLint attribs[] = {
			EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
			EGL_DEPTH_SIZE, 0, EGL_STENCIL_SIZE, 0, EGL_SAMPLES, 0,
			EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT_KHR,
			EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
			EGL_NONE };
		EGLint n = 0;
		if (!eglChooseConfig(display, attribs, &config, 1, &n) || n == 0)
		{
			LOGE("eglChooseConfig failed");
			return false;
		}
		EGLint ctxAttribs[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
		context = eglCreateContext(display, config, EGL_NO_CONTEXT, ctxAttribs);
		if (context == EGL_NO_CONTEXT) { LOGE("eglCreateContext failed"); return false; }
		EGLint pb[] = { EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE };
		surface = eglCreatePbufferSurface(display, config, pb);
		if (!eglMakeCurrent(display, surface, surface, context)) { LOGE("eglMakeCurrent failed"); return false; }
		LOGI("GL: %s / %s", glGetString(GL_RENDERER), glGetString(GL_VERSION));
		return true;
	}

	void Shutdown()
	{
		if (display != EGL_NO_DISPLAY)
		{
			eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
			if (surface != EGL_NO_SURFACE) eglDestroySurface(display, surface);
			if (context != EGL_NO_CONTEXT) eglDestroyContext(display, context);
			eglTerminate(display);
		}
	}
};

//---------------------------------------------------------------------------
// OpenXR
//---------------------------------------------------------------------------
struct EyeSwapchain
{
	XrSwapchain handle = XR_NULL_HANDLE;
	int32_t width = 0, height = 0;
	std::vector<XrSwapchainImageOpenGLESKHR> images;
	std::vector<GLuint> fbos;
	GLuint depth = 0;
};

struct App
{
	android_app* app = nullptr;
	bool resumed = false;
	bool quit = false;

	Egl egl;
	XrInstance instance = XR_NULL_HANDLE;
	XrSystemId systemId = XR_NULL_SYSTEM_ID;
	XrSession session = XR_NULL_HANDLE;
	XrSessionState state = XR_SESSION_STATE_UNKNOWN;
	bool sessionRunning = false;
	XrSpace localSpace = XR_NULL_HANDLE;
	XrSpace viewSpace = XR_NULL_HANDLE;
	EyeSwapchain eyes[2];
	bool srgb = false;

	// input
	XrActionSet actionSet = XR_NULL_HANDLE;
	XrAction stickAction = XR_NULL_HANDLE, triggerAction = XR_NULL_HANDLE, gripAction = XR_NULL_HANDLE;
	XrAction aAction = XR_NULL_HANDLE, bAction = XR_NULL_HANDLE, xAction = XR_NULL_HANDLE, yAction = XR_NULL_HANDLE;
	XrAction menuAction = XR_NULL_HANDLE, hapticAction = XR_NULL_HANDLE;
	XrAction lthumbAction = XR_NULL_HANDLE, rthumbAction = XR_NULL_HANDLE;
	XrAction poseAction = XR_NULL_HANDLE;
	XrSpace handSpace[2] = {XR_NULL_HANDLE, XR_NULL_HANDLE};
	XrPath handPaths[2] = {XR_NULL_PATH, XR_NULL_PATH};

	glm::mat4 recenter = glm::mat4(1.0f);   // maps LOCAL space into the "driver seat" space
	XrTime lastTime = 0;
	bool gameReady = false;
	bool finishing = false;
};

static XrPath Path(App& a, const char* s)
{
	XrPath p = XR_NULL_PATH;
	xrStringToPath(a.instance, s, &p);
	return p;
}

static XrAction MakeAction(App& a, XrActionType type, const char* name, const char* loc, bool perHand)
{
	XrActionCreateInfo ci = {XR_TYPE_ACTION_CREATE_INFO};
	ci.actionType = type;
	strncpy(ci.actionName, name, XR_MAX_ACTION_NAME_SIZE - 1);
	strncpy(ci.localizedActionName, loc, XR_MAX_LOCALIZED_ACTION_NAME_SIZE - 1);
	if (perHand)
	{
		ci.countSubactionPaths = 2;
		ci.subactionPaths = a.handPaths;
	}
	XrAction act = XR_NULL_HANDLE;
	XR_CHECK(xrCreateAction(a.actionSet, &ci, &act));
	return act;
}

static bool InitXr(App& a)
{
	// loader
	PFN_xrInitializeLoaderKHR initLoader = nullptr;
	xrGetInstanceProcAddr(XR_NULL_HANDLE, "xrInitializeLoaderKHR", (PFN_xrVoidFunction*)&initLoader);
	if (initLoader)
	{
		XrLoaderInitInfoAndroidKHR li = {XR_TYPE_LOADER_INIT_INFO_ANDROID_KHR};
		li.applicationVM = a.app->activity->vm;
		li.applicationContext = a.app->activity->clazz;
		initLoader((const XrLoaderInitInfoBaseHeaderKHR*)&li);
	}

	// instance
	const char* exts[] = { XR_KHR_OPENGL_ES_ENABLE_EXTENSION_NAME, XR_KHR_ANDROID_CREATE_INSTANCE_EXTENSION_NAME };
	XrInstanceCreateInfoAndroidKHR ai = {XR_TYPE_INSTANCE_CREATE_INFO_ANDROID_KHR};
	ai.applicationVM = a.app->activity->vm;
	ai.applicationActivity = a.app->activity->clazz;
	XrInstanceCreateInfo ci = {XR_TYPE_INSTANCE_CREATE_INFO};
	ci.next = &ai;
	strcpy(ci.applicationInfo.applicationName, "Stunt Car Racer VR");
	ci.applicationInfo.applicationVersion = 1;
	strcpy(ci.applicationInfo.engineName, "StuntCarRemake");
	ci.applicationInfo.engineVersion = 1;
	ci.applicationInfo.apiVersion = XR_MAKE_VERSION(1, 0, 34);
	ci.enabledExtensionCount = 2;
	ci.enabledExtensionNames = exts;
	if (XR_FAILED(xrCreateInstance(&ci, &a.instance)))
	{
		LOGE("xrCreateInstance failed");
		return false;
	}

	XrSystemGetInfo si = {XR_TYPE_SYSTEM_GET_INFO};
	si.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
	if (XR_FAILED(xrGetSystem(a.instance, &si, &a.systemId)))
	{
		LOGE("xrGetSystem failed");
		return false;
	}

	PFN_xrGetOpenGLESGraphicsRequirementsKHR getReq = nullptr;
	xrGetInstanceProcAddr(a.instance, "xrGetOpenGLESGraphicsRequirementsKHR", (PFN_xrVoidFunction*)&getReq);
	XrGraphicsRequirementsOpenGLESKHR req = {XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_ES_KHR};
	if (getReq) getReq(a.instance, a.systemId, &req);

	if (!a.egl.Init()) return false;

	// session
	XrGraphicsBindingOpenGLESAndroidKHR gb = {XR_TYPE_GRAPHICS_BINDING_OPENGL_ES_ANDROID_KHR};
	gb.display = a.egl.display;
	gb.config = a.egl.config;
	gb.context = a.egl.context;
	XrSessionCreateInfo sci = {XR_TYPE_SESSION_CREATE_INFO};
	sci.next = &gb;
	sci.systemId = a.systemId;
	if (XR_FAILED(xrCreateSession(a.instance, &sci, &a.session)))
	{
		LOGE("xrCreateSession failed");
		return false;
	}

	XrReferenceSpaceCreateInfo rs = {XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
	rs.poseInReferenceSpace.orientation.w = 1.0f;
	rs.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
	XR_CHECK(xrCreateReferenceSpace(a.session, &rs, &a.localSpace));
	rs.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
	XR_CHECK(xrCreateReferenceSpace(a.session, &rs, &a.viewSpace));

	// swapchains
	uint32_t viewCount = 0;
	XrViewConfigurationView vcv[2] = {{XR_TYPE_VIEW_CONFIGURATION_VIEW}, {XR_TYPE_VIEW_CONFIGURATION_VIEW}};
	XR_CHECK(xrEnumerateViewConfigurationViews(a.instance, a.systemId, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 2, &viewCount, vcv));

	uint32_t fmtCount = 0;
	xrEnumerateSwapchainFormats(a.session, 0, &fmtCount, nullptr);
	std::vector<int64_t> fmts(fmtCount);
	xrEnumerateSwapchainFormats(a.session, fmtCount, &fmtCount, fmts.data());
	int64_t format = GL_RGBA8;
	for (int64_t f : fmts) if (f == GL_SRGB8_ALPHA8) { format = GL_SRGB8_ALPHA8; a.srgb = true; }
	VR_GameSetSRGBOutput(a.srgb);

	for (int e = 0; e < 2; e++)
	{
		EyeSwapchain& sc = a.eyes[e];
		sc.width = vcv[e].recommendedImageRectWidth;
		sc.height = vcv[e].recommendedImageRectHeight;
		XrSwapchainCreateInfo sci2 = {XR_TYPE_SWAPCHAIN_CREATE_INFO};
		sci2.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
		sci2.format = format;
		sci2.sampleCount = 1;
		sci2.width = sc.width;
		sci2.height = sc.height;
		sci2.faceCount = 1;
		sci2.arraySize = 1;
		sci2.mipCount = 1;
		XR_CHECK(xrCreateSwapchain(a.session, &sci2, &sc.handle));
		uint32_t n = 0;
		xrEnumerateSwapchainImages(sc.handle, 0, &n, nullptr);
		sc.images.resize(n, {XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_ES_KHR});
		xrEnumerateSwapchainImages(sc.handle, n, &n, (XrSwapchainImageBaseHeader*)sc.images.data());

		glGenRenderbuffers(1, &sc.depth);
		glBindRenderbuffer(GL_RENDERBUFFER, sc.depth);
		glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, sc.width, sc.height);
		sc.fbos.resize(n);
		glGenFramebuffers(n, sc.fbos.data());
		for (uint32_t i = 0; i < n; i++)
		{
			glBindFramebuffer(GL_FRAMEBUFFER, sc.fbos[i]);
			glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, sc.images[i].image, 0);
			glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, sc.depth);
			if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
				LOGE("eye framebuffer incomplete");
		}
		glBindFramebuffer(GL_FRAMEBUFFER, 0);
		LOGI("eye %d: %dx%d, %u images, srgb=%d", e, sc.width, sc.height, n, a.srgb);
	}

	// actions
	a.handPaths[0] = Path(a, "/user/hand/left");
	a.handPaths[1] = Path(a, "/user/hand/right");
	XrActionSetCreateInfo asci = {XR_TYPE_ACTION_SET_CREATE_INFO};
	strcpy(asci.actionSetName, "gameplay");
	strcpy(asci.localizedActionSetName, "Gameplay");
	XR_CHECK(xrCreateActionSet(a.instance, &asci, &a.actionSet));
	a.stickAction = MakeAction(a, XR_ACTION_TYPE_VECTOR2F_INPUT, "stick", "Thumbstick", true);
	a.triggerAction = MakeAction(a, XR_ACTION_TYPE_FLOAT_INPUT, "trigger", "Trigger", true);
	a.gripAction = MakeAction(a, XR_ACTION_TYPE_FLOAT_INPUT, "grip", "Grip", true);
	a.aAction = MakeAction(a, XR_ACTION_TYPE_BOOLEAN_INPUT, "button_a", "A", false);
	a.bAction = MakeAction(a, XR_ACTION_TYPE_BOOLEAN_INPUT, "button_b", "B", false);
	a.xAction = MakeAction(a, XR_ACTION_TYPE_BOOLEAN_INPUT, "button_x", "X", false);
	a.yAction = MakeAction(a, XR_ACTION_TYPE_BOOLEAN_INPUT, "button_y", "Y", false);
	a.menuAction = MakeAction(a, XR_ACTION_TYPE_BOOLEAN_INPUT, "menu", "Menu", false);
	a.lthumbAction = MakeAction(a, XR_ACTION_TYPE_BOOLEAN_INPUT, "lthumb_click", "Left stick click", false);
	a.rthumbAction = MakeAction(a, XR_ACTION_TYPE_BOOLEAN_INPUT, "rthumb_click", "Right stick click", false);
	a.hapticAction = MakeAction(a, XR_ACTION_TYPE_VIBRATION_OUTPUT, "haptic", "Vibration", true);
	a.poseAction = MakeAction(a, XR_ACTION_TYPE_POSE_INPUT, "hand_pose", "Hand pose", true);

	XrActionSuggestedBinding b[] = {
		{a.stickAction, Path(a, "/user/hand/left/input/thumbstick")},
		{a.stickAction, Path(a, "/user/hand/right/input/thumbstick")},
		{a.triggerAction, Path(a, "/user/hand/left/input/trigger/value")},
		{a.triggerAction, Path(a, "/user/hand/right/input/trigger/value")},
		{a.gripAction, Path(a, "/user/hand/left/input/squeeze/value")},
		{a.gripAction, Path(a, "/user/hand/right/input/squeeze/value")},
		{a.aAction, Path(a, "/user/hand/right/input/a/click")},
		{a.bAction, Path(a, "/user/hand/right/input/b/click")},
		{a.xAction, Path(a, "/user/hand/left/input/x/click")},
		{a.yAction, Path(a, "/user/hand/left/input/y/click")},
		{a.menuAction, Path(a, "/user/hand/left/input/menu/click")},
		{a.lthumbAction, Path(a, "/user/hand/left/input/thumbstick/click")},
		{a.rthumbAction, Path(a, "/user/hand/right/input/thumbstick/click")},
		{a.hapticAction, Path(a, "/user/hand/left/output/haptic")},
		{a.hapticAction, Path(a, "/user/hand/right/output/haptic")},
		{a.poseAction, Path(a, "/user/hand/left/input/grip/pose")},
		{a.poseAction, Path(a, "/user/hand/right/input/grip/pose")},
	};
	XrInteractionProfileSuggestedBinding sb = {XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
	sb.interactionProfile = Path(a, "/interaction_profiles/oculus/touch_controller");
	sb.suggestedBindings = b;
	sb.countSuggestedBindings = sizeof(b) / sizeof(b[0]);
	XR_CHECK(xrSuggestInteractionProfileBindings(a.instance, &sb));

	XrSessionActionSetsAttachInfo att = {XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO};
	att.countActionSets = 1;
	att.actionSets = &a.actionSet;
	XR_CHECK(xrAttachSessionActionSets(a.session, &att));

	for (int h = 0; h < 2; h++)
	{
		XrActionSpaceCreateInfo asi = {XR_TYPE_ACTION_SPACE_CREATE_INFO};
		asi.action = a.poseAction;
		asi.subactionPath = a.handPaths[h];
		asi.poseInActionSpace.orientation.w = 1.0f;
		XR_CHECK(xrCreateActionSpace(a.session, &asi, &a.handSpace[h]));
	}
	return true;
}

static float GetFloat(App& a, XrAction act, int hand)
{
	XrActionStateGetInfo gi = {XR_TYPE_ACTION_STATE_GET_INFO};
	gi.action = act;
	gi.subactionPath = a.handPaths[hand];
	XrActionStateFloat st = {XR_TYPE_ACTION_STATE_FLOAT};
	if (XR_FAILED(xrGetActionStateFloat(a.session, &gi, &st)) || !st.isActive) return 0.0f;
	return st.currentState;
}

static XrVector2f GetVec2(App& a, XrAction act, int hand)
{
	XrActionStateGetInfo gi = {XR_TYPE_ACTION_STATE_GET_INFO};
	gi.action = act;
	gi.subactionPath = a.handPaths[hand];
	XrActionStateVector2f st = {XR_TYPE_ACTION_STATE_VECTOR2F};
	XrVector2f zero = {0, 0};
	if (XR_FAILED(xrGetActionStateVector2f(a.session, &gi, &st)) || !st.isActive) return zero;
	return st.currentState;
}

static bool GetBool(App& a, XrAction act)
{
	XrActionStateGetInfo gi = {XR_TYPE_ACTION_STATE_GET_INFO};
	gi.action = act;
	XrActionStateBoolean st = {XR_TYPE_ACTION_STATE_BOOLEAN};
	if (XR_FAILED(xrGetActionStateBoolean(a.session, &gi, &st)) || !st.isActive) return false;
	return st.currentState == XR_TRUE;
}

static void Vibrate(App& a, int hand, float amplitude)
{
	if (amplitude <= 0.0f) return;
	XrHapticActionInfo hi = {XR_TYPE_HAPTIC_ACTION_INFO};
	hi.action = a.hapticAction;
	hi.subactionPath = a.handPaths[hand];
	XrHapticVibration v = {XR_TYPE_HAPTIC_VIBRATION};
	v.amplitude = amplitude;
	v.duration = 20000000;   // 20 ms, renewed every frame while active
	v.frequency = XR_FREQUENCY_UNSPECIFIED;
	xrApplyHapticFeedback(a.session, &hi, (XrHapticBaseHeader*)&v);
}

static glm::mat4 PoseToMat(const XrPosef& p);

static VRInput ReadInput(App& a, XrTime t)
{
	VRInput in;
	XrActiveActionSet as = {a.actionSet, XR_NULL_PATH};
	XrActionsSyncInfo si = {XR_TYPE_ACTIONS_SYNC_INFO};
	si.countActiveActionSets = 1;
	si.activeActionSets = &as;
	if (XR_FAILED(xrSyncActions(a.session, &si))) return in;
	XrVector2f l = GetVec2(a, a.stickAction, 0), r = GetVec2(a, a.stickAction, 1);
	in.lx = l.x; in.ly = l.y; in.rx = r.x; in.ry = r.y;
	in.ltrigger = GetFloat(a, a.triggerAction, 0);
	in.rtrigger = GetFloat(a, a.triggerAction, 1);
	in.lgrip = GetFloat(a, a.gripAction, 0);
	in.rgrip = GetFloat(a, a.gripAction, 1);
	in.a = GetBool(a, a.aAction);
	in.b = GetBool(a, a.bAction);
	in.x = GetBool(a, a.xAction);
	in.y = GetBool(a, a.yAction);
	in.menu = GetBool(a, a.menuAction);
	in.lthumb = GetBool(a, a.lthumbAction);
	in.rthumb = GetBool(a, a.rthumbAction);
	for (int h = 0; h < 2; h++)
	{
		XrSpaceLocation loc = {XR_TYPE_SPACE_LOCATION};
		if (a.handSpace[h] && XR_SUCCEEDED(xrLocateSpace(a.handSpace[h], a.localSpace, t, &loc)) &&
			(loc.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT) &&
			(loc.locationFlags & XR_SPACE_LOCATION_POSITION_TRACKED_BIT))
		{
			glm::mat4 pose = a.recenter * PoseToMat(loc.pose);
			in.handPos[h] = glm::vec3(pose[3]);
			in.handRot[h] = glm::quat_cast(glm::mat3(pose));
			in.handValid[h] = true;
		}
	}
	return in;
}

static glm::mat4 PoseToMat(const XrPosef& p)
{
	glm::quat q(p.orientation.w, p.orientation.x, p.orientation.y, p.orientation.z);
	glm::mat4 m = glm::mat4_cast(q);
	m[3] = glm::vec4(p.position.x, p.position.y, p.position.z, 1.0f);
	return m;
}

// Recenter: the current head position becomes the origin and the current
// head yaw becomes "forward" (pitch and roll are ignored).
static void Recenter(App& a, XrTime t)
{
	XrSpaceLocation loc = {XR_TYPE_SPACE_LOCATION};
	if (XR_FAILED(xrLocateSpace(a.viewSpace, a.localSpace, t, &loc))) return;
	if (!(loc.locationFlags & XR_SPACE_LOCATION_ORIENTATION_VALID_BIT)) return;
	glm::mat4 head = PoseToMat(loc.pose);
	glm::vec3 fwd = -glm::vec3(head[2]);
	float yaw = atan2f(-fwd.x, -fwd.z);
	glm::mat4 seat = glm::translate(glm::mat4(1.0f), glm::vec3(head[3])) *
		glm::rotate(glm::mat4(1.0f), yaw, glm::vec3(0, 1, 0));
	a.recenter = glm::inverse(seat);
	LOGI("recentered (yaw %.1f deg)", glm::degrees(yaw));
}

static void HandleSessionState(App& a, XrSessionState s)
{
	if (a.state == XR_SESSION_STATE_FOCUSED && s != XR_SESSION_STATE_FOCUSED && a.gameReady)
		VR_GameFocusLost();
	a.state = s;
	switch (s)
	{
	case XR_SESSION_STATE_READY:
	{
		XrSessionBeginInfo bi = {XR_TYPE_SESSION_BEGIN_INFO};
		bi.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
		if (XR_SUCCEEDED(xrBeginSession(a.session, &bi))) a.sessionRunning = true;
		break;
	}
	case XR_SESSION_STATE_STOPPING:
		xrEndSession(a.session);
		a.sessionRunning = false;
		break;
	case XR_SESSION_STATE_EXITING:
	case XR_SESSION_STATE_LOSS_PENDING:
		a.quit = true;
		break;
	default:
		break;
	}
}

static void PollXrEvents(App& a)
{
	XrEventDataBuffer ev = {XR_TYPE_EVENT_DATA_BUFFER};
	while (xrPollEvent(a.instance, &ev) == XR_SUCCESS)
	{
		if (ev.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED)
		{
			auto* sc = (XrEventDataSessionStateChanged*)&ev;
			HandleSessionState(a, sc->state);
		}
		else if (ev.type == XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING)
		{
			a.quit = true;
		}
		ev = {XR_TYPE_EVENT_DATA_BUFFER};
	}
}

static void RenderFrame(App& a)
{
	XrFrameWaitInfo wi = {XR_TYPE_FRAME_WAIT_INFO};
	XrFrameState fs = {XR_TYPE_FRAME_STATE};
	if (XR_FAILED(xrWaitFrame(a.session, &wi, &fs))) return;
	XrFrameBeginInfo bi = {XR_TYPE_FRAME_BEGIN_INFO};
	if (XR_FAILED(xrBeginFrame(a.session, &bi))) return;

	double dt = a.lastTime ? (double)(fs.predictedDisplayTime - a.lastTime) * 1e-9 : 0.0;
	a.lastTime = fs.predictedDisplayTime;

	// game update (input only while focused)
	VRInput in;
	if (a.state == XR_SESSION_STATE_FOCUSED) in = ReadInput(a, fs.predictedDisplayTime);
	VRHaptics hp;
	VR_GameUpdate(dt, in, &hp);
	if (a.state == XR_SESSION_STATE_FOCUSED)
	{
		Vibrate(a, 0, hp.left);
		Vibrate(a, 1, hp.right);
	}
	if (VR_GameTakeRecenterRequest()) Recenter(a, fs.predictedDisplayTime);

	XrCompositionLayerProjectionView pv[2] = {{XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW}, {XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW}};
	XrCompositionLayerProjection layer = {XR_TYPE_COMPOSITION_LAYER_PROJECTION};
	const XrCompositionLayerBaseHeader* layers[1];
	uint32_t layerCount = 0;

	if (fs.shouldRender)
	{
		XrViewLocateInfo vli = {XR_TYPE_VIEW_LOCATE_INFO};
		vli.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
		vli.displayTime = fs.predictedDisplayTime;
		vli.space = a.localSpace;
		XrViewState vs = {XR_TYPE_VIEW_STATE};
		XrView views[2] = {{XR_TYPE_VIEW}, {XR_TYPE_VIEW}};
		uint32_t vc = 0;
		if (XR_SUCCEEDED(xrLocateViews(a.session, &vli, &vs, 2, &vc, views)) &&
			(vs.viewStateFlags & XR_VIEW_STATE_POSITION_VALID_BIT) &&
			(vs.viewStateFlags & XR_VIEW_STATE_ORIENTATION_VALID_BIT))
		{
			for (int e = 0; e < 2; e++)
			{
				EyeSwapchain& sc = a.eyes[e];
				uint32_t idx = 0;
				XrSwapchainImageAcquireInfo ai = {XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
				xrAcquireSwapchainImage(sc.handle, &ai, &idx);
				XrSwapchainImageWaitInfo swi = {XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
				swi.timeout = XR_INFINITE_DURATION;
				xrWaitSwapchainImage(sc.handle, &swi);

				glBindFramebuffer(GL_FRAMEBUFFER, sc.fbos[idx]);
				glViewport(0, 0, sc.width, sc.height);
				glScissor(0, 0, sc.width, sc.height);

				glm::mat4 eyePose = a.recenter * PoseToMat(views[e].pose);
				VRFov fov = { tanf(views[e].fov.angleLeft), tanf(views[e].fov.angleRight),
				              tanf(views[e].fov.angleUp), tanf(views[e].fov.angleDown) };
				VR_GameRenderEye(glm::inverse(eyePose), fov);

				// depth is not needed by the compositor
				const GLenum discard[] = { GL_DEPTH_STENCIL_ATTACHMENT };
				glInvalidateFramebuffer(GL_FRAMEBUFFER, 1, discard);
				glBindFramebuffer(GL_FRAMEBUFFER, 0);

				XrSwapchainImageReleaseInfo ri = {XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
				xrReleaseSwapchainImage(sc.handle, &ri);

				pv[e].pose = views[e].pose;
				pv[e].fov = views[e].fov;
				pv[e].subImage.swapchain = sc.handle;
				pv[e].subImage.imageRect.offset = {0, 0};
				pv[e].subImage.imageRect.extent = {sc.width, sc.height};
				pv[e].subImage.imageArrayIndex = 0;
			}
			layer.space = a.localSpace;
			layer.viewCount = 2;
			layer.views = pv;
			layers[0] = (const XrCompositionLayerBaseHeader*)&layer;
			layerCount = 1;
		}
	}

	XrFrameEndInfo ei = {XR_TYPE_FRAME_END_INFO};
	ei.displayTime = fs.predictedDisplayTime;
	ei.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
	ei.layerCount = layerCount;
	ei.layers = layers;
	XR_CHECK(xrEndFrame(a.session, &ei));
}

static void OnAppCmd(android_app* app, int32_t cmd)
{
	App* a = (App*)app->userData;
	switch (cmd)
	{
	case APP_CMD_RESUME: a->resumed = true; break;
	case APP_CMD_PAUSE: a->resumed = false; break;
	case APP_CMD_DESTROY: a->quit = true; break;
	default: break;
	}
}

void android_main(android_app* app)
{
	JNIEnv* env = nullptr;
	app->activity->vm->AttachCurrentThread(&env, nullptr);

	RedirectStdio();
	App a;
	a.app = app;
	app->userData = &a;
	app->onAppCmd = OnAppCmd;

	PrepareData(app);

	if (!InitXr(a))
	{
		LOGE("OpenXR init failed");
		a.quit = true;
	}
	else
	{
		a.gameReady = VR_GameInit();
		if (!a.gameReady) LOGE("game init failed");
	}

	while (!app->destroyRequested)
	{
		int events;
		android_poll_source* source;
		// block only when nothing is running
		int timeout = (a.sessionRunning && !a.quit) ? 0 : 100;
		while (ALooper_pollOnce(timeout, nullptr, &events, (void**)&source) >= 0)
		{
			if (source) source->process(app, source);
			if (app->destroyRequested) break;
			timeout = 0;
		}
		if (a.instance) PollXrEvents(a);
		if (a.quit)
		{
			// leave the loop and end the process (see below)
			if (!a.finishing) ANativeActivity_finish(app->activity);
			a.finishing = true;
			break;
		}
		if (a.sessionRunning && a.gameReady) RenderFrame(a);
	}

	if (a.gameReady) VR_GameShutdown();
	if (a.session) xrDestroySession(a.session);
	if (a.instance) xrDestroyInstance(a.instance);
	a.egl.Shutdown();
	app->activity->vm->DetachCurrentThread();

	// The whole game keeps its state in static variables (and OpenAL/OpenXR are
	// process wide). If Horizon OS keeps the process alive and starts
	// android_main again, that stale state would make the next start hang on
	// the loading screen. So always end the process: the next start is clean.
	LOGI("exiting process");
	exit(0);
}
