// vr_game_hooks.inc - Meta Quest VR integration.
// This file is #included at the end of StuntCarRacer.cpp (VR_QUEST builds only)
// so it can use the game's static state (viewpoint, opponent, matrices...).
//
// Layout of a VR frame:
//  * simulation runs at a fixed 50 Hz (like the original main loop); after each
//    step the 2D layer (cockpit + text, or the whole original screen while in
//    the menus) is rendered into an off-screen texture ("HUD").
//  * every headset frame each eye is rendered:
//      race  : 3D sky/ground/scenery + track + opponent from the driver's seat,
//              the head pose is added on top of the car's camera, the cockpit
//              is shown as a panel in front of the driver.
//      menus : a virtual cinema screen showing the original screen and a
//              miniature of the selected track on a turntable.
//  * camera and opponent are interpolated between simulation steps so the
//    motion is smooth at 72-120 Hz (the original updates the world ~8x/second).

#include <vector>
#include "vr/vr_game.h"
#include "vr/vr_render.h"

#define VR_WORLD_SCALE		(1.0f/90.0f)	// metres per game unit (car width 162 units ~ 1.8 m)
#define VR_HUD_W			1280
#define VR_HUD_H			768
#define VR_SKY_COLOUR		(SCR_BASE_COLOUR + 7)
#define VR_GROUND_COLOUR	(SCR_BASE_COLOUR + 13)
#define VR_TICK				(1.0/50.0)
#define VR_COCKPIT_DIST		0.75f			// metres from the eye to the cockpit panel
#define SCENERY_X_Y_SCALE_FACTOR_VR	64		// same as SCENERY_X_Y_SCALE_FACTOR in Backdrop.cpp

typedef void (*VRSceneryEmitFn)(long position, long colour, long sides, const long *xs, const long *ys);
extern void VR_EmitScenery( VRSceneryEmitFn fn );
extern long new_damage;
extern long nholes;

struct VRSnap
{
	bool valid;
	GameModeType mode;
	double vx, vy, vz;			// viewpoint (x,z in units, y raw like viewpoint1_y)
	double ax, ay, az;			// viewpoint angles (0..65535)
	double ox, oy, oz;			// opponent position (raw, << LOG_PRECISION)
	float oax, oay, oaz;		// opponent angles (radians)
	double px, py, pz;			// player position (raw)
	double pax, pay, paz;		// player angles (0..65535)
};

static VRSnap vrPrev, vrCur;
static double vrSimTime = 0.0, vrSnapTime = 0.0, vrAcc = 0.0;
static vrr::RenderTarget vrHud;
static bool vrRecenterRequest = false;
static VRInput vrLastIn;
static float vrSpin = 0.0f;
static long vrLastDamage = 0, vrLastHoles = 0;
static float vrHapticTimer = 0.0f, vrHapticAmp = 0.0f;
static bool vrDebugFlat = false;
static bool vrShowOwnCar = false;		// draw the player's own car body around the driver
static bool vrShowCockpit = true;		// show the original 2D cockpit as a panel
static float vrCockpitScale = 1.8f;		// 1.0 = original field of view, bigger = more immersive
static bool vrCockpitDirty = false;
#define VR_COCKPIT_MIN	1.0f
#define VR_COCKPIT_MAX	2.6f
#define VR_SETTINGS_FILE	"vr_settings.txt"

// driving with the triggers (read by Car_Behaviour.cpp)
bool vrAnalogPedals = true;
float vrThrottle = 0.0f, vrBrake = 0.0f;

static int vrCockpitMode = 0;			// 0 = 3D cockpit, 1 = original 2D cockpit panel
static int vrWheelMode = 1;				// 1 = grab the steering wheel in the car with the grip buttons
static bool vrHandsOnWheel = false;		// at least one hand holds the wheel this frame

// the steering wheel in seat space (also used to draw it, see vr_cockpit3d.inc)
static const glm::vec3 VR_WHEEL_CENTRE(0.0f, -0.47f, -0.44f);
#define VR_WHEEL_TILT_DEG	(-48.0f)
#define VR_WHEEL_RADIUS		0.16f
#define VR_WHEEL_GRAB_DIST	0.2f		// how close a hand must be to the rim to grab it
#define VR_WHEEL_MAX_ANGLE	2.1f		// ~120 degrees lock to lock each way

struct VRHandState
{
	bool valid = false;
	bool nearRim = false;
	bool grabbing = false;
	float lastAngle = 0.0f;		// hand angle around the wheel at the last frame
	float rimOffset = 0.0f;		// where on the rim the hand holds it (relative to the wheel rotation)
	glm::vec3 pos;
	glm::quat rot;
};
static VRHandState vrHands[2];
static float vrWheelAngle = 0.0f;		// > 0: turned left (anticlockwise)
static bool vrGrabPulse[2] = {false, false};

// hand position -> (angle around the wheel, distance to the rim)
static void VR_WheelLocal( const glm::vec3 &p, float *angle, float *rimDist )
{
	glm::mat4 tilt = glm::rotate(glm::mat4(1.0f), glm::radians(VR_WHEEL_TILT_DEG), glm::vec3(1, 0, 0));
	glm::vec3 l = glm::vec3(glm::inverse(tilt) * glm::vec4(p - VR_WHEEL_CENTRE, 0.0f));
	float r = sqrtf(l.x * l.x + l.y * l.y);
	*angle = atan2f(l.y, l.x);
	*rimDist = sqrtf((r - VR_WHEEL_RADIUS) * (r - VR_WHEEL_RADIUS) + l.z * l.z);
}

static float VR_WrapPi( float a )
{
	while (a > (float)PI) a -= 2.0f * (float)PI;
	while (a < -(float)PI) a += 2.0f * (float)PI;
	return a;
}

static void VR_UpdateWheel( const VRInput &in, float dt )
{
	float grip[2] = {in.lgrip, in.rgrip};
	float delta = 0.0f;
	int holding = 0;
	for (int h = 0; h < 2; h++)
	{
		VRHandState &hs = vrHands[h];
		vrGrabPulse[h] = false;
		hs.valid = in.handValid[h];
		if (!hs.valid || vrWheelMode == 0 || GameMode != GAME_IN_PROGRESS)
		{
			hs.grabbing = false;
			hs.nearRim = false;
			continue;
		}
		hs.pos = in.handPos[h];
		hs.rot = in.handRot[h];
		float ang, dist;
		VR_WheelLocal(hs.pos, &ang, &dist);
		hs.nearRim = dist < VR_WHEEL_GRAB_DIST;
		bool pressed = grip[h] > 0.6f, released = grip[h] < 0.35f;
		if (!hs.grabbing && pressed && hs.nearRim)
		{
			hs.grabbing = true;
			hs.lastAngle = ang;
			hs.rimOffset = ang - vrWheelAngle;
			vrGrabPulse[h] = true;
		}
		else if (hs.grabbing && released)
			hs.grabbing = false;
		if (hs.grabbing)
		{
			delta += VR_WrapPi(ang - hs.lastAngle);
			hs.lastAngle = ang;
			holding++;
		}
	}
	vrHandsOnWheel = holding > 0;
	if (holding)
		vrWheelAngle += delta / holding;
	else
	{
		// self centring when let go
		float back = 3.0f * dt;
		if (fabsf(vrWheelAngle) <= back) vrWheelAngle = 0.0f;
		else vrWheelAngle -= (vrWheelAngle > 0 ? back : -back);
	}
	if (vrWheelAngle > VR_WHEEL_MAX_ANGLE) vrWheelAngle = VR_WHEEL_MAX_ANGLE;
	if (vrWheelAngle < -VR_WHEEL_MAX_ANGLE) vrWheelAngle = -VR_WHEEL_MAX_ANGLE;
}
static float vrSteerAmount = 0.0f;		// -1 (full left) .. +1 (full right)
static float vrSteerPwm = 0.0f;			// the physics only knows left/right: pulse it for partial steering
static int vrSteerDecision = 0;
#define VR_WHEEL_FULL_LOCK	(40.0f * (float)PI / 180.0f)	// wheel angle for full steering
#define VR_WHEEL_DEADZONE	(3.0f * (float)PI / 180.0f)
#define VR_SEAT_MIN	(-0.25f)
#define VR_SEAT_MAX	(0.25f)
#include "vr/vr_cockpit3d.inc"

static void VR_LoadSettings( void )
{
	FILE *f = fopen(VR_SETTINGS_FILE, "r");
	if (!f) return;
	char line[128];
	while (fgets(line, sizeof(line), f))
	{
		float v;
		int i;
		if (sscanf(line, "cockpit_scale=%f", &v) == 1 && v >= VR_COCKPIT_MIN && v <= VR_COCKPIT_MAX) vrCockpitScale = v;
		if (sscanf(line, "cockpit_mode=%d", &i) == 1 && (i == 0 || i == 1)) vrCockpitMode = i;
		if (sscanf(line, "seat_height=%f", &v) == 1 && v >= VR_SEAT_MIN && v <= VR_SEAT_MAX) vrSeatHeight = v;
		if (sscanf(line, "wheel_mode=%d", &i) == 1 && (i == 0 || i == 1)) vrWheelMode = i;
	}
	fclose(f);
}

static void VR_SaveSettings( void )
{
	FILE *f = fopen(VR_SETTINGS_FILE, "w");
	if (!f) return;
	fprintf(f, "cockpit_scale=%.2f\ncockpit_mode=%d\nseat_height=%.3f\nwheel_mode=%d\n", vrCockpitScale, vrCockpitMode, vrSeatHeight, vrWheelMode);
	fclose(f);
}

void VR_DebugSetCockpitMode( int m ) { vrCockpitMode = m; }

void VR_DebugSetCockpitScale( float s ) { vrCockpitScale = s; }

static double VR_AngleDiff( double a, double b )	// b - a on the 65536 circle
{
	double d = fmod(b - a, 65536.0);
	if (d > 32768.0) d -= 65536.0;
	if (d < -32768.0) d += 65536.0;
	return d;
}

static float VR_RadDiff( float a, float b )
{
	float d = fmodf(b - a, 2.0f * (float)PI);
	if (d > (float)PI) d -= 2.0f * (float)PI;
	if (d < -(float)PI) d += 2.0f * (float)PI;
	return d;
}

static void VR_OnSimFrame( void )
{
	VRSnap s;
	s.valid = true;
	s.mode = GameMode;
	s.vx = viewpoint1_x; s.vy = viewpoint1_y; s.vz = viewpoint1_z;
	s.ax = viewpoint1_x_angle; s.ay = viewpoint1_y_angle; s.az = viewpoint1_z_angle;
	s.ox = opponent_x; s.oy = opponent_y; s.oz = opponent_z;
	s.oax = opponent_x_angle; s.oay = opponent_y_angle; s.oaz = opponent_z_angle;
	s.px = player1_x; s.py = player1_y; s.pz = player1_z;
	s.pax = player1_x_angle; s.pay = player1_y_angle; s.paz = player1_z_angle;

	// no interpolation across teleports (new game, reset onto the track, reverse...)
	bool jump = !vrCur.valid || (vrCur.mode != s.mode) ||
		(fabs(s.vx - vrCur.vx) + fabs(s.vz - vrCur.vz) > 3000.0) ||
		(fabs(VR_AngleDiff(vrCur.ay, s.ay)) > 12000.0);
	vrPrev = jump ? s : vrCur;
	vrCur = s;
	vrSnapTime = vrSimTime;

	// the physics frame just used vrSteerDecision: book it against the pulse width accumulator
	if (GameMode == GAME_IN_PROGRESS && fabsf(vrSteerAmount) > 0.02f)
	{
		vrSteerPwm += vrSteerAmount - (float)vrSteerDecision;
		if (vrSteerPwm > 0.5f) vrSteerPwm = 0.5f;
		if (vrSteerPwm < -0.5f) vrSteerPwm = -0.5f;
	}
	else
		vrSteerPwm = 0.0f;
}

// left/right for the coming physics frame, from the newest steering amount
static void VR_SteerDecide( void )
{
	if (GameMode != GAME_IN_PROGRESS || fabsf(vrSteerAmount) <= 0.02f) { vrSteerDecision = 0; return; }
	float v = vrSteerPwm + vrSteerAmount;
	vrSteerDecision = (v >= 0.5f) ? 1 : ((v <= -0.5f) ? -1 : 0);
}

static VRSnap VR_Interpolated( void )
{
	double span = frameGap * VR_TICK;
	double t = (vrSimTime + vrAcc - vrSnapTime) / span;
	if (t < 0.0) t = 0.0;
	if (t > 1.0) t = 1.0;
	VRSnap r = vrCur;
	const VRSnap &a = vrPrev, &b = vrCur;
	r.vx = a.vx + (b.vx - a.vx) * t;
	r.vy = a.vy + (b.vy - a.vy) * t;
	r.vz = a.vz + (b.vz - a.vz) * t;
	r.ax = a.ax + VR_AngleDiff(a.ax, b.ax) * t;
	r.ay = a.ay + VR_AngleDiff(a.ay, b.ay) * t;
	r.az = a.az + VR_AngleDiff(a.az, b.az) * t;
	r.ox = a.ox + (b.ox - a.ox) * t;
	r.oy = a.oy + (b.oy - a.oy) * t;
	r.oz = a.oz + (b.oz - a.oz) * t;
	r.oax = a.oax + VR_RadDiff(a.oax, b.oax) * (float)t;
	r.oay = a.oay + VR_RadDiff(a.oay, b.oay) * (float)t;
	r.oaz = a.oaz + VR_RadDiff(a.oaz, b.oaz) * (float)t;
	r.px = a.px + (b.px - a.px) * t;
	r.py = a.py + (b.py - a.py) * t;
	r.pz = a.pz + (b.pz - a.pz) * t;
	r.pax = a.pax + VR_AngleDiff(a.pax, b.pax) * t;
	r.pay = a.pay + VR_AngleDiff(a.pay, b.pay) * t;
	r.paz = a.paz + VR_AngleDiff(a.paz, b.paz) * t;
	return r;
}

// Same maths as the GAME_IN_PROGRESS branch of OnFrameMove (Linux variant)
static D3DXMATRIX VR_GameView( const VRSnap &s )
{
	D3DXMATRIX matRot, matTemp, matTrans, matView;
	D3DXMatrixTranslation( &matTrans, static_cast<float>(-s.vx), static_cast<float>(s.vy / PRECISION), static_cast<float>(-s.vz) );
	D3DXMatrixIdentity(&matRot);
	float xa = static_cast<float>((-s.ax * 2 * D3DX_PI) / 65536.0);
	float ya = static_cast<float>((-s.ay * 2 * D3DX_PI) / 65536.0);
	float za = static_cast<float>((-s.az * 2 * D3DX_PI) / 65536.0);
	D3DXMatrixRotationY(&matTemp, ya + D3DX_PI);
	D3DXMatrixMultiply(&matRot, &matRot, &matTemp);
	D3DXMatrixRotationX(&matTemp, -xa);
	D3DXMatrixMultiply(&matRot, &matRot, &matTemp);
	D3DXMatrixRotationZ(&matTemp, -za);
	D3DXMatrixMultiply(&matRot, &matRot, &matTemp);
	D3DXMatrixMultiply(&matView, &matTrans, &matRot);
	D3DXMatrixScaling(&matTrans, +1, -1, +1);
	D3DXMatrixMultiply(&matView, &matView, &matTrans);
	return matView;
}

// Same maths as SetOpponentsCarWorldTransform
static D3DXMATRIX VR_OpponentWorld( const VRSnap &s )
{
	D3DXMATRIX matRot, matTemp, matTrans, matWorld;
	D3DXMatrixIdentity(&matRot);
	D3DXMatrixRotationZ(&matTemp, s.oaz);
	D3DXMatrixMultiply(&matRot, &matRot, &matTemp);
	D3DXMatrixRotationX(&matTemp, s.oax);
	D3DXMatrixMultiply(&matRot, &matRot, &matTemp);
	D3DXMatrixRotationY(&matTemp, s.oay);
	D3DXMatrixMultiply(&matRot, &matRot, &matTemp);
	D3DXMatrixTranslation( &matTrans, static_cast<float>(s.ox / PRECISION), static_cast<float>(-s.oy / PRECISION)+VCAR_HEIGHT/4, static_cast<float>(s.oz / PRECISION) );
	D3DXMatrixMultiply(&matWorld, &matRot, &matTrans);
	return matWorld;
}

// Same maths as SetCarWorldTransform (player's car)
static D3DXMATRIX VR_PlayerWorld( const VRSnap &s )
{
	D3DXMATRIX matRot, matTemp, matTrans, matWorld;
	D3DXMatrixIdentity(&matRot);
	float xa = static_cast<float>((s.pax * 2 * D3DX_PI) / 65536.0);
	float ya = static_cast<float>((s.pay * 2 * D3DX_PI) / 65536.0);
	float za = static_cast<float>((s.paz * 2 * D3DX_PI) / 65536.0);
	D3DXMatrixRotationZ(&matTemp, za);
	D3DXMatrixMultiply(&matRot, &matRot, &matTemp);
	D3DXMatrixRotationX(&matTemp, xa);
	D3DXMatrixMultiply(&matRot, &matRot, &matTemp);
	D3DXMatrixRotationY(&matTemp, ya);
	D3DXMatrixMultiply(&matRot, &matRot, &matTemp);
	D3DXMatrixTranslation( &matTrans, static_cast<float>(s.px / PRECISION), static_cast<float>(-s.py / PRECISION)+VCAR_HEIGHT/3, static_cast<float>(s.pz / PRECISION) );
	D3DXMatrixMultiply(&matWorld, &matRot, &matTrans);
	return matWorld;
}

// The desktop build maps game eye space to the screen with mInv * mProj, which
// equals a standard OpenGL projection applied after mirroring X.
static glm::mat4 VR_Mirror()
{
	return glm::scale(glm::mat4(1.0f), glm::vec3(-1.0f, 1.0f, 1.0f));
}

static glm::mat4 VR_Projection( const VRFov &f, float n, float fa )
{
	float w = f.tanRight - f.tanLeft, h = f.tanUp - f.tanDown;
	glm::mat4 p(0.0f);
	p[0][0] = 2.0f / w;
	p[1][1] = 2.0f / h;
	p[2][0] = (f.tanRight + f.tanLeft) / w;
	p[2][1] = (f.tanUp + f.tanDown) / h;
	p[2][2] = -(fa + n) / (fa - n);
	p[2][3] = -1.0f;
	p[3][2] = -(2.0f * fa * n) / (fa - n);
	return p;
}

//---------------------------------------------------------------------------
// 3D backdrop: ground plane + scenery ring around the viewer
//---------------------------------------------------------------------------
static std::vector<float> vrBdPos;
static std::vector<uint32_t> vrBdCol;
static glm::vec3 vrBdCentre;

#define VR_SCENERY_DIST		300000.0f
#define VR_GROUND_RADIUS	600000.0f

static void VR_SceneryCallback( long position, long colour, long sides, const long *xs, const long *ys )
{
	if (sides < 3) return;
	float theta = static_cast<float>(position) * 2.0f * (float)PI / 65536.0f;
	glm::vec3 dir(sinf(theta), 0.0f, cosf(theta));
	glm::vec3 tan(cosf(theta), 0.0f, -sinf(theta));
	float k = static_cast<float>(SCENERY_X_Y_SCALE_FACTOR_VR) * VR_SCENERY_DIST / 65536.0f;
	glm::vec3 p[MAX_POLY_SIDES];
	for (long i = 0; i < sides; i++)
	{
		float y = (static_cast<float>(ys[i]) - 2.0f) * k;
		p[i] = vrBdCentre + dir * VR_SCENERY_DIST + tan * (static_cast<float>(xs[i]) * k) + glm::vec3(0.0f, y, 0.0f);
	}
	uint32_t c = SCRGB(SCR_BASE_COLOUR + colour);
	for (long i = 1; i + 1 < sides; i++)
	{
		const glm::vec3 *tri[3] = {&p[0], &p[i], &p[i+1]};
		for (int j = 0; j < 3; j++)
		{
			vrBdPos.push_back(tri[j]->x); vrBdPos.push_back(tri[j]->y); vrBdPos.push_back(tri[j]->z);
			vrBdCol.push_back(c);
		}
	}
}

static void VR_DrawBackdrop3D( const glm::vec3 &camWorld, const glm::mat4 &mvp )
{
	vrBdPos.clear();
	vrBdCol.clear();
	vrBdCentre = glm::vec3(camWorld.x, 0.0f, camWorld.z);

	// ground
	uint32_t g = SCRGB(VR_GROUND_COLOUR);
	float R = VR_GROUND_RADIUS, cx = camWorld.x, cz = camWorld.z;
	float quad[6][3] = {{cx-R,0,cz-R},{cx+R,0,cz-R},{cx+R,0,cz+R},{cx-R,0,cz-R},{cx+R,0,cz+R},{cx-R,0,cz+R}};
	for (int i = 0; i < 6; i++)
	{
		vrBdPos.insert(vrBdPos.end(), quad[i], quad[i]+3);
		vrBdCol.push_back(g);
	}

	// distant scenery (mountains, buildings...)
	VR_EmitScenery(VR_SceneryCallback);

	glDisable(GL_DEPTH_TEST);
	glDepthMask(GL_FALSE);
	glDisable(GL_CULL_FACE);
	glDisable(GL_BLEND);
	vrr::DrawColored(GL_TRIANGLES, vrBdPos.data(), vrBdCol.data(), (int)vrBdCol.size(), mvp);
}

//---------------------------------------------------------------------------
// Init / update / render
//---------------------------------------------------------------------------
static void VR_GoToTrackMenu( void )
{
	if (GameMode != TRACK_MENU)
	{
		GameMode = TRACK_MENU;
		opponentsID = NO_OPPONENT;
		ResetDrawBridge();
	}
	bPaused = FALSE;
}

bool VR_GameInit()
{
	wideScreen = 1;
	g_screenWidth = VR_HUD_W;
	g_screenHeight = VR_HUD_H;

	vrr::Init();
	vrr::SetScreen2D(g_screenWidth, g_screenHeight);
	IDirect3DDevice9 *dev = DXUTGetD3DDevice();

	D3DXMATRIX matProj;
	D3DXMatrixPerspectiveFovLH( &matProj, D3DX_PI/4, static_cast<FLOAT>(g_screenWidth) / static_cast<FLOAT>(g_screenHeight), 0.5f, FURTHEST_Z );
	dev->SetTransform( D3DTS_PROJECTION, &matProj );

	glPixelStorei(GL_PACK_ALIGNMENT, 1);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	glEnable(GL_DEPTH_TEST);
	dev->SetTextureStageState( 0, D3DTSS_COLOROP, D3DTOP_DISABLE );

	sound_init();
	CreateFonts();
	LoadTextures();
	if (!InitialiseData())
	{
		printf("Error initialising data\n");
		return false;
	}
	CreateBuffers(dev);
	DSInit();
	DSSetMode();

	vrHud.Create(VR_HUD_W, VR_HUD_H);
	VR_LoadSettings();

	// start with the first track selected so the menu has something to show
	keyPress = SDLK_1;
	vrPrev.valid = vrCur.valid = false;
	return true;
}

static bool VR_Pressed( bool now, bool before ) { return now && !before; }

static float vrHandWheelAngle = 0.0f;
static bool vrStickSteering = false;

static void VR_HandleInput( const VRInput &in )
{
	const VRInput &old = vrLastIn;
	float stickY = fabsf(in.ly) > fabsf(in.ry) ? in.ly : in.ry;
	float oldStickY = fabsf(old.ly) > fabsf(old.ry) ? old.ly : old.ry;
	bool up = stickY > 0.6f && oldStickY <= 0.6f;
	bool down = stickY < -0.6f && oldStickY >= -0.6f;

	if (VR_Pressed(in.y, old.y))
		vrRecenterRequest = true;

	switch (GameMode)
	{
	case TRACK_MENU:
		if (up || down)
		{
			long t = (TrackID == NO_TRACK) ? 0 : TrackID;
			t = (t + (down ? 1 : NUM_TRACKS - 1)) % NUM_TRACKS;
			keyPress = SDLK_1 + t;
		}
		if (VR_Pressed(in.a, old.a)) keyPress = SDLK_s;
		if (VR_Pressed(in.x, old.x)) keyPress = SDLK_l;
		break;

	case TRACK_PREVIEW:
		if (VR_Pressed(in.a, old.a)) keyPress = SDLK_s;
		if (VR_Pressed(in.b, old.b)) VR_GoToTrackMenu();
		if (VR_Pressed(in.x, old.x)) NextSceneryType();
		break;

	case GAME_IN_PROGRESS:
	case GAME_OVER:
		if (VR_Pressed(in.b, old.b)) VR_GoToTrackMenu();
		if (VR_Pressed(in.x, old.x)) keyPress = 'R';
		if (VR_Pressed(in.menu, old.menu)) bPaused = !bPaused;
		// right stick click: 3D cockpit <-> original cockpit
		if (VR_Pressed(in.rthumb, old.rthumb))
		{
			vrCockpitMode = 1 - vrCockpitMode;
			VR_SaveSettings();
		}
		// right stick up/down: seat height (3D) or cockpit size (original)
		if (fabsf(in.ry) > 0.5f && fabsf(in.ry) > fabsf(in.rx))
		{
			float dir = in.ry > 0 ? 1.0f : -1.0f;
			if (vrCockpitMode == 0)
			{
				vrSeatHeight += dir * 0.003f;
				if (vrSeatHeight < VR_SEAT_MIN) vrSeatHeight = VR_SEAT_MIN;
				if (vrSeatHeight > VR_SEAT_MAX) vrSeatHeight = VR_SEAT_MAX;
			}
			else
			{
				vrCockpitScale += dir * 0.012f;
				if (vrCockpitScale < VR_COCKPIT_MIN) vrCockpitScale = VR_COCKPIT_MIN;
				if (vrCockpitScale > VR_COCKPIT_MAX) vrCockpitScale = VR_COCKPIT_MAX;
			}
			vrCockpitDirty = true;
		}
		else if (vrCockpitDirty)
		{
			VR_SaveSettings();
			vrCockpitDirty = false;
		}
		break;
	}

	// left stick click: steering wheel on/off (works everywhere)
	if (VR_Pressed(in.lthumb, old.lthumb))
	{
		vrWheelMode = 1 - vrWheelMode;
		VR_SaveSettings();
	}

	// steering amount: thumbstick wins when pushed, otherwise the "wheel" formed by both controllers
	float stick = fabsf(in.lx) > fabsf(in.rx) ? in.lx : in.rx;
	VR_UpdateWheel(in, 1.0f / 72.0f);
	if (fabsf(stick) > 0.2f)
	{
		vrSteerAmount = (stick > 0 ? 1.0f : -1.0f) * std::min(1.0f, (fabsf(stick) - 0.2f) / 0.6f);
	}
	else if (vrHandsOnWheel || fabsf(vrWheelAngle) > 0.001f)
	{
		float ang = vrWheelAngle;		// > 0: wheel turned to the left (anticlockwise)
		float a = fabsf(ang) < VR_WHEEL_DEADZONE ? 0.0f : (fabsf(ang) - VR_WHEEL_DEADZONE) / (VR_WHEEL_FULL_LOCK - VR_WHEEL_DEADZONE);
		if (a > 1.0f) a = 1.0f;
		vrSteerAmount = (ang > 0 ? -1.0f : 1.0f) * a;
	}
	else
		vrSteerAmount = 0.0f;
	vrStickSteering = fabsf(stick) > 0.2f;

	VR_SteerDecide();
	DWORD input = 0;
	if (GameMode == GAME_IN_PROGRESS)
	{
		if (vrSteerDecision < 0 || vrSteerAmount < -0.97f) input |= KEY_P1_LEFT;
		else if (vrSteerDecision > 0 || vrSteerAmount > 0.97f) input |= KEY_P1_RIGHT;
		if (in.rtrigger > 0.25f) input |= KEY_P1_ACCEL;
		if (in.ltrigger > 0.25f) input |= KEY_P1_BRAKE;
		// while holding the controllers as a wheel the grips are squeezed anyway: boost only with (A)
		if (in.a || (!vrHandsOnWheel && (in.lgrip > 0.5f || in.rgrip > 0.5f))) input |= KEY_P1_BOOST;
	}
	lastInput = input;
	bool driving = (GameMode == GAME_IN_PROGRESS) && !bPaused;
	vrThrottle = driving ? in.rtrigger : 0.0f;
	vrBrake = driving ? in.ltrigger : 0.0f;
	vrLastIn = in;
}

static bool VR_IsRace( void )
{
	return (GameMode == GAME_IN_PROGRESS) || (GameMode == GAME_OVER);
}

static void VR_SimStep( void )
{
	IDirect3DDevice9 *dev = DXUTGetD3DDevice();
	static GameModeType lastMode = TRACK_MENU;
	vrSimTime += VR_TICK;
	OnFrameMove( dev, vrSimTime, static_cast<float>(VR_TICK), NULL );

	// 2D layer: cockpit + text during a race, the complete original screen in the menus
	bool race = VR_IsRace();
	vrr::SetViewOverride(NULL);
	vrHud.Bind();
	glDepthMask(GL_TRUE);
	if (race) glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
	else glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	g_vrHudOnly = race && !vrDebugFlat;
	g_vrHide2DCockpit = race && !vrDebugFlat && (vrCockpitMode == 0);
	OnFrameRender( dev, vrSimTime, static_cast<float>(VR_TICK), NULL );
	g_vrHudOnly = false;
	g_vrHide2DCockpit = false;
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
	if (race && vrCockpitMode == 0)
		VR_RenderDashboard();

	// sit the player into the driver's seat when a race starts
	if (GameMode == GAME_IN_PROGRESS && lastMode != GAME_IN_PROGRESS)
		vrRecenterRequest = true;
	lastMode = GameMode;
}

bool VR_GameUpdate( double dt, const VRInput &in, VRHaptics *haptics )
{
	VR_HandleInput(in);

	if (dt > 0.1) dt = 0.1;
	if (dt < 0.0) dt = 0.0;
	vrAcc += dt;
	int steps = 0;
	while (vrAcc >= VR_TICK && steps < 6)
	{
		VR_SimStep();
		vrAcc -= VR_TICK;
		steps++;
	}
	if (vrAcc > VR_TICK) vrAcc = VR_TICK;

	vrSpin += static_cast<float>(dt) * 0.12f;

	// steering wheel follows the stick, tyres spin with the speed
	{
		float target = 0.0f;
		if (VR_IsRace() && GameMode == GAME_IN_PROGRESS)
		{
			if (!vrStickSteering && (vrHandsOnWheel || fabsf(vrWheelAngle) > 0.001f))
				target = vrWheelAngle;	// the grabbed wheel
			else
				target = -vrSteerAmount * 1.4f;
		}
		if (!vrStickSteering && (vrHandsOnWheel || fabsf(vrWheelAngle) > 0.001f))
			vrSteerAngle = target;		// no lag while holding the wheel
		else
			vrSteerAngle += (target - vrSteerAngle) * std::min(1.0f, static_cast<float>(dt) * 15.0f);
		float ms = VR_SpeedKmh() / 3.6f;
		vrWheelSpin = fmodf(vrWheelSpin - ms * static_cast<float>(dt) / 0.36f, 2.0f * (float)PI);
	}

	// haptic feedback on damage
	if (haptics)
	{
		if (VR_IsRace() && (new_damage != vrLastDamage || nholes != vrLastHoles))
		{
			vrHapticAmp = (nholes != vrLastHoles) ? 1.0f : 0.6f;
			vrHapticTimer = 0.15f;
		}
		vrLastDamage = new_damage;
		vrLastHoles = nholes;
		haptics->left = haptics->right = (vrHapticTimer > 0.0f) ? vrHapticAmp : 0.0f;
		vrHapticTimer -= static_cast<float>(dt);
		// short click when a hand grabs the wheel, light buzz while the hand can grab it
		for (int h = 0; h < 2; h++)
		{
			float &out = h ? haptics->right : haptics->left;
			if (vrGrabPulse[h]) out = std::max(out, 0.7f);
		}
	}
	return true;
}

// Debug helper for the test harness: render the whole original screen into the
// HUD texture during a race too (to compare the VR camera with the original one)
void VR_DebugSetFlatRace( bool flat )
{
	vrDebugFlat = flat;
}

void VR_GameFocusLost()
{
	// headset taken off or system menu opened: pause a running race
	if (GameMode == GAME_IN_PROGRESS)
		bPaused = TRUE;
	lastInput = 0;
}

bool VR_GameTakeRecenterRequest()
{
	bool r = vrRecenterRequest;
	vrRecenterRequest = false;
	return r;
}

static void VR_Quad( float *c, glm::vec3 centre, float halfW, float halfH )
{
	float q[12] = {
		centre.x - halfW, centre.y + halfH, centre.z,
		centre.x + halfW, centre.y + halfH, centre.z,
		centre.x + halfW, centre.y - halfH, centre.z,
		centre.x - halfW, centre.y - halfH, centre.z };
	memcpy(c, q, sizeof(q));
}

static void VR_RenderRace( const glm::mat4 &viewIn, const VRFov &fov )
{
	IDirect3DDevice9 *dev = DXUTGetD3DDevice();
	VRSnap s = VR_Interpolated();

	D3DXMATRIX gameView = VR_GameView(s);
	glm::mat4 trackingFromWorld = glm::scale(glm::mat4(1.0f), glm::vec3(VR_WORLD_SCALE)) * VR_Mirror() * gameView;
	// seat height: raise/lower the eye inside the car
	glm::mat4 view = viewIn * glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, -vrSeatHeight, 0.0f));
	glm::vec3 camWorld = glm::vec3(glm::inverse(gameView) * glm::vec4(0, 0, 0, 1));

	DWORD sky = SCRGB(VR_SKY_COLOUR);
	glDepthMask(GL_TRUE);
	glClearColor(RGBA_GETRED(sky) / 255.0f, RGBA_GETGREEN(sky) / 255.0f, RGBA_GETBLUE(sky) / 255.0f, 1.0f);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

	static int dbgSkip = getenv("VR_DEBUG_SKIP") ? atoi(getenv("VR_DEBUG_SKIP")) : 0;
	if (!(dbgSkip & 1)) VR_DrawBackdrop3D(camWorld, VR_Projection(fov, 1.0f, 20000.0f) * view * trackingFromWorld);

	glm::mat4 proj = VR_Projection(fov, 0.05f, 2000.0f);
	glm::mat4 pre = proj * view * trackingFromWorld;
	vrr::SetViewOverride(&pre);
	D3DXMATRIX ident;
	D3DXMatrixIdentity(&ident);
	dev->SetTransform( D3DTS_WORLD, &ident );
	if (!(dbgSkip & 2)) DrawTrack(dev);
	D3DXMATRIX opp = VR_OpponentWorld(s);
	dev->SetTransform( D3DTS_WORLD, &opp );
	if (!(dbgSkip & 4)) DrawCar(dev);
	if (vrShowOwnCar)
	{
		D3DXMATRIX me = VR_PlayerWorld(s);
		dev->SetTransform( D3DTS_WORLD, &me );
		DrawCar(dev);
	}
	vrr::SetViewOverride(NULL);

	if (vrCockpitMode == 0)
	{
		// 3D cockpit, always in front of the world: in tight or banked curves the road
		// can come closer than the car body, so the cockpit gets its own depth layer
		glDepthMask(GL_TRUE);
		glClear(GL_DEPTH_BUFFER_BIT);
		VR_DrawCockpit3D(proj * view);
		float d = 2.4f;
		float hh = d * tanf(static_cast<float>(D3DX_PI) / 8.0f);
		float c[12];
		VR_Quad(c, glm::vec3(0.0f, 0.0f, -d), hh * VR_HUD_W / VR_HUD_H, hh);
		glDisable(GL_DEPTH_TEST);
		glEnable(GL_BLEND);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		vrr::DrawTexturedQuad(vrHud.color, c, 0.0f, 1.0f, 1.0f, 0.0f, proj * viewIn, 1.0f);
		glDisable(GL_BLEND);
		glEnable(GL_DEPTH_TEST);
		return;
	}

	// cockpit panel, fixed to the car, covering the original 45 degree field of view
	float halfH = VR_COCKPIT_DIST * tanf(static_cast<float>(D3DX_PI) / 8.0f) * vrCockpitScale;
	float halfW = halfH * static_cast<float>(VR_HUD_W) / static_cast<float>(VR_HUD_H);
	float c[12];
	VR_Quad(c, glm::vec3(0.0f, 0.0f, -VR_COCKPIT_DIST), halfW, halfH);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_CULL_FACE);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	if (vrShowCockpit)
		vrr::DrawTexturedQuad(vrHud.color, c, 0.0f, 1.0f, 1.0f, 0.0f, proj * view, 1.0f);
	glDisable(GL_BLEND);
	glEnable(GL_DEPTH_TEST);
}

static void VR_RenderMenus( const glm::mat4 &view, const VRFov &fov )
{
	IDirect3DDevice9 *dev = DXUTGetD3DDevice();
	glm::mat4 proj = VR_Projection(fov, 0.05f, 100.0f);

	glDepthMask(GL_TRUE);
	glClearColor(0.03f, 0.04f, 0.08f, 1.0f);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	glEnable(GL_DEPTH_TEST);
	glDisable(GL_CULL_FACE);
	glDisable(GL_BLEND);

	// floor
	{
		float fy = -1.25f, R = 12.0f;
		float f[6][3] = {{-R,fy,-R},{R,fy,-R},{R,fy,R},{-R,fy,-R},{R,fy,R},{-R,fy,R}};
		uint32_t col[6];
		for (int i = 0; i < 6; i++) col[i] = RGBA_MAKE(20, 24, 40, 255);
		vrr::DrawColored(GL_TRIANGLES, &f[0][0], col, 6, proj * view);
	}

	// virtual cinema screen showing the original game screen
	{
		float c[12];
		VR_Quad(c, glm::vec3(0.0f, 0.25f, -2.3f), 1.25f, 1.25f * VR_HUD_H / VR_HUD_W);
		vrr::DrawTexturedQuad(vrHud.color, c, 0.0f, 1.0f, 1.0f, 0.0f, proj * view, 1.0f);
	}

	// miniature of the selected track on a turntable
	if (TrackID != NO_TRACK)
	{
		const float size = 0.9f;
		float k = size / static_cast<float>(NUM_TRACK_CUBES * (CUBE_SIZE >> LOG_PRECISION));
		float half = static_cast<float>(NUM_TRACK_CUBES * (CUBE_SIZE >> LOG_PRECISION)) / 2.0f;
		glm::mat4 dio = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, -0.62f, -1.15f));
		dio = glm::rotate(dio, vrSpin, glm::vec3(0, 1, 0));
		dio = glm::scale(dio, glm::vec3(k));
		dio = dio * VR_Mirror();
		dio = glm::translate(dio, glm::vec3(-half, 0.0f, -half));

		// base plate
		float py = -60.0f, W = 2.0f * half;
		float plate[6][3] = {{0,py,0},{W,py,0},{W,py,W},{0,py,0},{W,py,W},{0,py,W}};
		uint32_t col[6];
		for (int i = 0; i < 6; i++) col[i] = SCRGB(VR_GROUND_COLOUR);
		glEnable(GL_DEPTH_TEST);
		glDepthMask(GL_TRUE);
		vrr::DrawColored(GL_TRIANGLES, &plate[0][0], col, 6, proj * view * dio);

		glm::mat4 pre = proj * view * dio;
		vrr::SetViewOverride(&pre);
		D3DXMATRIX ident;
		D3DXMatrixIdentity(&ident);
		dev->SetTransform( D3DTS_WORLD, &ident );
		DrawTrack(dev);
		if (GameMode == TRACK_PREVIEW)
		{
			// opponent car, enlarged so it can be seen on the miniature
			VRSnap s = VR_Interpolated();
			D3DXMATRIX opp = VR_OpponentWorld(s);
			glm::mat4 big = opp * glm::scale(glm::mat4(1.0f), glm::vec3(8.0f));
			dev->SetTransform( D3DTS_WORLD, &big );
			DrawCar(dev);
		}
		vrr::SetViewOverride(NULL);
	}
}

static bool vrSrgbOut = false;

void VR_GameSetSRGBOutput( bool srgb )
{
	vrSrgbOut = srgb;
}

void VR_GameRenderEye( const glm::mat4 &viewFromTracking, const VRFov &fov )
{
	vrr::SetLinearOutput(vrSrgbOut);
	if (VR_IsRace())
		VR_RenderRace(viewFromTracking, fov);
	else
		VR_RenderMenus(viewFromTracking, fov);
	vrr::SetLinearOutput(false);
}

GLuint VR_DebugHudTexture() { return vrHud.color; }

extern long player_current_piece, players_road_x_position, damaged, touching_road;
extern long lapNumber[];
struct VRDebugStatus { int mode; long piece, roadX, lap, damaged, holes, speed, touching; bool finished, won, paused; long yaw; };
void VR_DebugStatus( VRDebugStatus *st )
{
	st->mode = GameMode; st->piece = player_current_piece; st->roadX = players_road_x_position;
	st->lap = lapNumber[PLAYER]; st->damaged = damaged; st->holes = nholes; st->speed = VR_DisplaySpeedUnclipped();
	st->touching = touching_road; st->finished = raceFinished; st->won = raceWon; st->paused = bPaused;
	st->yaw = player1_y_angle;
}

void VR_DebugCamera( double *x, double *z, double *yaw )
{
	VRSnap s = VR_Interpolated();
	*x = s.vx; *z = s.vz; *yaw = s.ay;
}

void VR_GameShutdown()
{
	FreeData();
	CloseFonts();
	sound_destroy();
	vrHud.Destroy();
}
