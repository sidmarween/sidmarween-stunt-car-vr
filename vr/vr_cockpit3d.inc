// vr_cockpit3d.inc - a real 3D driver's seat for the VR build.
// Included by vr_game_hooks.inc. All coordinates are in metres in the car's
// "seat space": the driver's eye is the origin, x = right, y = up, -z = forward.
// (Car width 1.8 m, eye 1.11 m above the road - matches VR_WORLD_SCALE.)

extern long front_left_amount_below_road, front_right_amount_below_road;
extern long boost_activated, boostReserve, new_damage, nholes;
#define FONT_NAME_VR "DejaVuSans-Bold.ttf"

#define CP_ROAD_Y		(-0.9f)		// measured: road surface below the original camera

// colours (taken from the original cockpit artwork)
#define CP_FRAME		RGBA_MAKE(150, 52, 48, 255)		// roll cage
#define CP_FRAME_HI		RGBA_MAKE(205, 110, 100, 255)
#define CP_BODY			RGBA_MAKE(168, 34, 30, 255)		// body work
#define CP_BODY_DARK	RGBA_MAKE(110, 22, 20, 255)
#define CP_DASH			RGBA_MAKE(43, 76, 109, 255)		// dashboard
#define CP_DASH_DARK	RGBA_MAKE(25, 42, 62, 255)
#define CP_CHROME		RGBA_MAKE(200, 210, 220, 255)
#define CP_BLACK		RGBA_MAKE(22, 22, 26, 255)
#define CP_TYRE			RGBA_MAKE(30, 30, 32, 255)
#define CP_TYRE_MARK	RGBA_MAKE(70, 70, 75, 255)
#define CP_HUB			RGBA_MAKE(170, 170, 175, 255)
#define CP_FLOOR		RGBA_MAKE(40, 40, 46, 255)
#define CP_SEAT			RGBA_MAKE(30, 30, 34, 255)

struct CpMesh
{
	std::vector<float> pos;
	std::vector<uint32_t> col;

	void Clear() { pos.clear(); col.clear(); }

	static uint32_t Shade( uint32_t c, const glm::vec3 &n )
	{
		static const glm::vec3 light = glm::normalize(glm::vec3(0.35f, 0.85f, 0.4f));
		float len = glm::length(n);
		float d = (len > 0.0f) ? fabsf(glm::dot(n / len, light)) : 1.0f;
		float k = 0.5f + 0.5f * d;
		uint32_t r = (uint32_t)((c & 0xff) * k), g = (uint32_t)(((c >> 8) & 0xff) * k), b = (uint32_t)(((c >> 16) & 0xff) * k);
		return r | (g << 8) | (b << 16) | (c & 0xff000000);
	}

	void Tri( const glm::vec3 &a, const glm::vec3 &b, const glm::vec3 &c, uint32_t colour )
	{
		uint32_t s = Shade(colour, glm::cross(b - a, c - a));
		const glm::vec3 *p[3] = {&a, &b, &c};
		for (int i = 0; i < 3; i++)
		{
			pos.push_back(p[i]->x); pos.push_back(p[i]->y); pos.push_back(p[i]->z);
			col.push_back(s);
		}
	}

	void Quad( const glm::vec3 &a, const glm::vec3 &b, const glm::vec3 &c, const glm::vec3 &d, uint32_t colour )
	{
		Tri(a, b, c, colour);
		Tri(a, c, d, colour);
	}

	// axis aligned box
	void Box( const glm::vec3 &lo, const glm::vec3 &hi, uint32_t c )
	{
		glm::vec3 p[8];
		for (int i = 0; i < 8; i++)
			p[i] = glm::vec3((i & 1) ? hi.x : lo.x, (i & 2) ? hi.y : lo.y, (i & 4) ? hi.z : lo.z);
		Quad(p[0], p[1], p[3], p[2], c);	// back (z lo)
		Quad(p[4], p[5], p[7], p[6], c);	// front (z hi)
		Quad(p[0], p[1], p[5], p[4], c);	// bottom
		Quad(p[2], p[3], p[7], p[6], c);	// top
		Quad(p[0], p[2], p[6], p[4], c);	// left
		Quad(p[1], p[3], p[7], p[5], c);	// right
	}

	// tube between two points (n-sided prism)
	void Tube( const glm::vec3 &a, const glm::vec3 &b, float r, uint32_t c, int sides = 8 )
	{
		glm::vec3 axis = b - a;
		if (glm::length(axis) < 1e-5f) return;
		glm::vec3 ax = glm::normalize(axis);
		glm::vec3 up = fabsf(ax.y) < 0.9f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0);
		glm::vec3 u = glm::normalize(glm::cross(ax, up)), v = glm::cross(ax, u);
		for (int i = 0; i < sides; i++)
		{
			float a0 = 2.0f * (float)PI * i / sides, a1 = 2.0f * (float)PI * (i + 1) / sides;
			glm::vec3 o0 = (u * cosf(a0) + v * sinf(a0)) * r, o1 = (u * cosf(a1) + v * sinf(a1)) * r;
			Quad(a + o0, a + o1, b + o1, b + o0, c);
		}
	}

	// closed cylinder along an arbitrary axis, with an optional rotating pattern on the faces
	void Cylinder( const glm::vec3 &centre, const glm::vec3 &axis, float r, float halfLen, uint32_t side,
	               uint32_t face, uint32_t mark, float spin, int sides = 16 )
	{
		glm::vec3 ax = glm::normalize(axis);
		glm::vec3 up = fabsf(ax.y) < 0.9f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0);
		glm::vec3 u = glm::normalize(glm::cross(ax, up)), v = glm::cross(ax, u);
		glm::vec3 a = centre - ax * halfLen, b = centre + ax * halfLen;
		for (int i = 0; i < sides; i++)
		{
			float a0 = 2.0f * (float)PI * i / sides + spin, a1 = 2.0f * (float)PI * (i + 1) / sides + spin;
			glm::vec3 o0 = (u * cosf(a0) + v * sinf(a0)) * r, o1 = (u * cosf(a1) + v * sinf(a1)) * r;
			Quad(a + o0, a + o1, b + o1, b + o0, (i % 4 == 0) ? mark : side);
			uint32_t fc = (i % 4 < 2) ? face : mark;
			Tri(a, a + o0, a + o1, fc);
			Tri(b, b + o1, b + o0, fc);
		}
	}
};

static CpMesh vrCockpit;
static float vrSteerAngle = 0.0f;		// steering wheel rotation (radians, smoothed)
static float vrWheelSpin = 0.0f;		// tyre rotation (radians)
static float vrSeatHeight = 0.0f;		// extra eye height (metres), adjustable

static void VR_Wheel( CpMesh &m, float x, float z, float dropMetres, float steer )
{
	float r = 0.33f, halfW = 0.15f;
	glm::vec3 c(x, CP_ROAD_Y + r - dropMetres, z);
	glm::vec3 axis(cosf(steer), 0.0f, sinf(steer));
	m.Cylinder(c, axis, r, halfW, CP_TYRE, CP_HUB, CP_TYRE_MARK, vrWheelSpin, 18);
}

// A simple driving glove at a controller pose
static void VR_Glove( CpMesh &m, const glm::vec3 &pos, const glm::quat &rot, bool highlight )
{
	glm::mat3 r = glm::mat3_cast(rot);
	uint32_t c = highlight ? RGBA_MAKE(230, 190, 60, 255) : RGBA_MAKE(70, 70, 82, 255);
	auto box = [&](glm::vec3 lo, glm::vec3 hi)
	{
		glm::vec3 p[8];
		for (int i = 0; i < 8; i++)
			p[i] = pos + r * glm::vec3((i & 1) ? hi.x : lo.x, (i & 2) ? hi.y : lo.y, (i & 4) ? hi.z : lo.z);
		m.Quad(p[0], p[1], p[3], p[2], c); m.Quad(p[4], p[5], p[7], p[6], c);
		m.Quad(p[0], p[1], p[5], p[4], c); m.Quad(p[2], p[3], p[7], p[6], c);
		m.Quad(p[0], p[2], p[6], p[4], c); m.Quad(p[1], p[3], p[7], p[5], c);
	};
	// palm and fingers around the grip (grip pose: -z forward along the fingers' closing direction)
	box(glm::vec3(-0.025f, -0.045f, -0.02f), glm::vec3(0.025f, 0.045f, 0.06f));
	box(glm::vec3(-0.03f, -0.04f, -0.06f), glm::vec3(0.03f, 0.04f, -0.02f));
}

// Builds the cockpit for this frame (wheels bounce/spin, steering wheel turns)
static void VR_BuildCockpit( CpMesh &m )
{
	m.Clear();
	const float sx = 0.62f;		// half width of the cabin

	// floor, seat
	m.Quad(glm::vec3(-sx, -0.78f, -1.0f), glm::vec3(sx, -0.78f, -1.0f), glm::vec3(sx, -0.78f, 0.45f), glm::vec3(-sx, -0.78f, 0.45f), CP_FLOOR);
	// footwell front wall + pedals
	m.Quad(glm::vec3(-sx, -0.78f, -0.98f), glm::vec3(sx, -0.78f, -0.98f), glm::vec3(sx, -0.5f, -0.98f), glm::vec3(-sx, -0.5f, -0.98f), CP_DASH_DARK);
	m.Box(glm::vec3(-0.16f, -0.77f, -0.9f), glm::vec3(-0.08f, -0.62f, -0.86f), CP_CHROME);
	m.Box(glm::vec3(0.06f, -0.77f, -0.9f), glm::vec3(0.14f, -0.62f, -0.86f), CP_CHROME);
	m.Box(glm::vec3(-0.28f, -0.78f, 0.05f), glm::vec3(0.28f, -0.5f, 0.45f), CP_SEAT);
	m.Box(glm::vec3(-0.28f, -0.5f, 0.32f), glm::vec3(0.28f, 0.1f, 0.45f), CP_SEAT);

	// side walls of the tub (inner face + top rail)
	for (int s = -1; s <= 1; s += 2)
	{
		float x = s * sx;
		m.Box(glm::vec3(std::min(x, x + s * 0.06f), -0.78f, -0.8f), glm::vec3(std::max(x, x + s * 0.06f), -0.38f, 0.45f), CP_BODY);
		m.Tube(glm::vec3(x + s * 0.03f, -0.36f, -0.8f), glm::vec3(x + s * 0.03f, -0.36f, 0.45f), 0.03f, CP_FRAME);
		// outer flank down to the road side
		m.Quad(glm::vec3(x + s * 0.06f, -0.38f, -0.8f), glm::vec3(x + s * 0.06f, -0.38f, 0.45f),
		       glm::vec3(x + s * 0.18f, -0.86f, 0.45f), glm::vec3(x + s * 0.18f, -0.86f, -0.8f), CP_BODY_DARK);
	}
	// rear bulkhead
	m.Quad(glm::vec3(-sx, -0.78f, 0.47f), glm::vec3(sx, -0.78f, 0.47f), glm::vec3(sx, -0.3f, 0.47f), glm::vec3(-sx, -0.3f, 0.47f), CP_BODY_DARK);

	// dashboard
	m.Box(glm::vec3(-sx, -0.6f, -0.82f), glm::vec3(sx, -0.44f, -0.6f), CP_DASH);
	m.Box(glm::vec3(-sx, -0.44f, -0.82f), glm::vec3(sx, -0.41f, -0.64f), CP_DASH_DARK);	// top lip

	// bonnet: long nose in front of the windscreen
	glm::vec3 b0(-sx, -0.36f, -0.82f), b1(sx, -0.36f, -0.82f), b2(0.5f, -0.6f, -2.55f), b3(-0.5f, -0.6f, -2.55f);
	m.Quad(b0, b1, b2, b3, CP_BODY);
	m.Quad(b1, b2, glm::vec3(0.55f, -0.78f, -2.5f), glm::vec3(sx + 0.1f, -0.86f, -0.82f), CP_BODY_DARK);
	m.Quad(b0, b3, glm::vec3(-0.55f, -0.78f, -2.5f), glm::vec3(-sx - 0.1f, -0.86f, -0.82f), CP_BODY_DARK);
	m.Quad(b3, b2, glm::vec3(0.55f, -0.78f, -2.5f), glm::vec3(-0.55f, -0.78f, -2.5f), CP_BODY_DARK);

	// the famous V8 intake stacks on the bonnet
	for (int row = 0; row < 2; row++)
		for (int i = 0; i < 4; i++)
		{
			float x = (row == 0 ? -0.3f : 0.12f) + i * 0.06f;
			float z = -1.0f - i * 0.02f;
			float baseY = -0.36f - (z + 0.82f) * (0.24f / 1.73f);
			glm::vec3 base(x, baseY, z), top(x, baseY + 0.2f, z + 0.02f);
			m.Tube(base, top, 0.04f, CP_CHROME, 8);
			m.Tube(top, top + glm::vec3(0, 0.015f, 0), 0.045f, CP_BLACK, 8);
		}

	// roll cage
	glm::vec3 aL(-sx + 0.02f, -0.41f, -0.8f), aR(sx - 0.02f, -0.41f, -0.8f);
	glm::vec3 tL(-0.5f, 0.34f, -0.42f), tR(0.5f, 0.34f, -0.42f);
	glm::vec3 rL(-0.54f, 0.36f, 0.25f), rR(0.54f, 0.36f, 0.25f);
	glm::vec3 hL(-sx - 0.02f, -0.36f, 0.42f), hR(sx + 0.02f, -0.36f, 0.42f);
	const float tr = 0.032f;
	m.Tube(aL, tL, tr, CP_FRAME); m.Tube(aR, tR, tr, CP_FRAME);
	m.Tube(tL, tR, tr, CP_FRAME_HI);
	m.Tube(tL, rL, tr, CP_FRAME); m.Tube(tR, rR, tr, CP_FRAME);
	m.Tube(rL, rR, tr, CP_FRAME);
	m.Tube(rL, hL, tr, CP_FRAME); m.Tube(rR, hR, tr, CP_FRAME);
	m.Tube(rL, glm::vec3(0.0f, -0.3f, 0.47f), tr * 0.8f, CP_FRAME);
	m.Tube(rR, glm::vec3(0.0f, -0.3f, 0.47f), tr * 0.8f, CP_FRAME);

	// damage: a crack across the top bar, holes as dark patches on it
	if (new_damage > 0)
	{
		float len = std::min(1.0f, new_damage / 238.0f);
		m.Tube(glm::vec3(-0.5f * len, 0.34f - tr - 0.003f, -0.42f), glm::vec3(0.5f * len, 0.34f - tr - 0.003f, -0.42f), 0.006f, CP_BLACK, 4);
	}
	for (long i = 0; i < nholes && i < 10; i++)
	{
		float x = -0.45f + i * 0.1f;
		m.Box(glm::vec3(x - 0.025f, 0.34f - tr - 0.01f, -0.45f), glm::vec3(x + 0.025f, 0.34f + tr + 0.005f, -0.39f), CP_BLACK);
	}

	// steering wheel (tilted towards the driver)
	{
		glm::vec3 centre = VR_WHEEL_CENTRE;
		glm::mat4 tilt = glm::rotate(glm::mat4(1.0f), glm::radians(VR_WHEEL_TILT_DEG), glm::vec3(1, 0, 0));
		tilt = glm::rotate(tilt, vrSteerAngle, glm::vec3(0, 0, 1));
		auto P = [&](float x, float y) { return centre + glm::vec3(tilt * glm::vec4(x, y, 0, 0)); };
		const int seg = 18;
		const float R = VR_WHEEL_RADIUS;
		bool anyNear = (vrHands[0].nearRim && !vrHands[0].grabbing) || (vrHands[1].nearRim && !vrHands[1].grabbing);
		for (int i = 0; i < seg; i++)
		{
			float a0 = 2.0f * (float)PI * i / seg, a1 = 2.0f * (float)PI * (i + 1) / seg;
			uint32_t rim = (i == seg / 4) ? CP_FRAME_HI : (anyNear ? RGBA_MAKE(70, 70, 60, 255) : CP_BLACK);
			m.Tube(P(R * cosf(a0), R * sinf(a0)), P(R * cosf(a1), R * sinf(a1)), 0.02f, rim, 6);
		}
		// hands: holding the rim, or free at the controller position
		for (int h = 0; h < 2; h++)
		{
			const VRHandState &hs = vrHands[h];
			if (!hs.valid || vrWheelMode == 0 || GameMode != GAME_IN_PROGRESS) continue;
			if (hs.grabbing)
			{
				// glove wrapped around the rim at the grab point (turns with the wheel)
				float a = hs.rimOffset;
				glm::vec3 g = P(R * cosf(a), R * sinf(a));
				glm::vec3 t = glm::normalize(P(R * cosf(a + 0.3f), R * sinf(a + 0.3f)) - g);
				m.Tube(g - t * 0.045f, g + t * 0.045f, 0.034f, RGBA_MAKE(70, 70, 82, 255), 8);
			}
			else
				VR_Glove(m, hs.pos, hs.rot, hs.nearRim);
		}
		m.Tube(P(-R, 0), P(R, 0), 0.012f, CP_CHROME, 5);
		m.Tube(P(0, 0), P(0, -R), 0.012f, CP_CHROME, 5);
		m.Tube(centre, centre + glm::vec3(0, 0.06f, -0.2f), 0.02f, CP_BLACK, 6);	// column into the dashboard
	}

	// wheels (outside the body, like in the original cockpit view)
	const float drop = 1.0f / 400.0f;	// suspension travel shown like the original 2D wheels
	float steerWheels = -vrSteerAngle * 0.25f;
	VR_Wheel(m, -0.9f, -1.65f, (front_left_amount_below_road >> 6) * drop, steerWheels);
	VR_Wheel(m, 0.9f, -1.65f, (front_right_amount_below_road >> 6) * drop, steerWheels);
	VR_Wheel(m, -0.9f, 0.95f, 0.0f, 0.0f);
	VR_Wheel(m, 0.9f, 0.95f, 0.0f, 0.0f);
}

//---------------------------------------------------------------------------
// Dashboard display: speed in km/h, lap, boost, opponent distance, damage
//---------------------------------------------------------------------------
#define VR_DASH_W	640
#define VR_DASH_H	256
static vrr::RenderTarget vrDash;
static TTF_Font *vrDashFontBig = NULL, *vrDashFontSmall = NULL;
static CDXUTTextHelper *vrDashBig = NULL, *vrDashSmall = NULL;

extern long VR_DisplaySpeedUnclipped( void );
long VR_SpeedKmh( void )
{
	// the original speed bar shows mph
	return (VR_DisplaySpeedUnclipped() * 1609 + 500) / 1000;
}

static void VR_DashRect( float x0, float y0, float x1, float y1, uint32_t c )
{
	float p[6][3] = {{x0,y0,0},{x1,y0,0},{x1,y1,0},{x0,y0,0},{x1,y1,0},{x0,y1,0}};
	uint32_t cc[6] = {c, c, c, c, c, c};
	glm::mat4 o = glm::ortho(0.0f, (float)VR_DASH_W, (float)VR_DASH_H, 0.0f, -1.0f, 1.0f);
	vrr::DrawColored(GL_TRIANGLES, &p[0][0], cc, 6, o);
}

static void VR_RenderDashboard( void )
{
	if (!vrDash.fbo)
	{
		vrDash.Create(VR_DASH_W, VR_DASH_H);
		vrDashFontBig = TTF_OpenFont(FONT_NAME_VR, 104);
		vrDashFontSmall = TTF_OpenFont(FONT_NAME_VR, 34);
		if (vrDashFontBig) vrDashBig = new CDXUTTextHelper(vrDashFontBig, 0, 104);
		if (vrDashFontSmall) vrDashSmall = new CDXUTTextHelper(vrDashFontSmall, 0, 38);
	}
	vrDash.Bind();
	glClearColor(0.04f, 0.06f, 0.09f, 1.0f);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_CULL_FACE);
	vrr::SetScreen2D(VR_DASH_W, VR_DASH_H);

	long kmh = VR_SpeedKmh();
	// speed bar (green, then yellow above 300 km/h)
	float frac = std::min(1.0f, kmh / 400.0f);
	VR_DashRect(20, 14, 620, 34, RGBA_MAKE(30, 40, 50, 255));
	VR_DashRect(20, 14, 20 + 600 * frac, 34, kmh > 300 ? RGBA_MAKE(255, 210, 40, 255) : RGBA_MAKE(60, 220, 90, 255));

	if (vrDashBig)
	{
		vrDashBig->SetForegroundColor(D3DXCOLOR(1.0f, 1.0f, 1.0f, 1.0f));
		vrDashBig->SetInsertionPos(28, 36);
		vrDashBig->DrawFormattedTextLine(L"%3ld", kmh);
	}
	if (vrDashSmall)
	{
		vrDashSmall->SetForegroundColor(D3DXCOLOR(0.75f, 0.85f, 1.0f, 1.0f));
		vrDashSmall->SetInsertionPos(250, 98);
		vrDashSmall->DrawTextLine(L"km/h");

		vrDashSmall->SetForegroundColor(D3DXCOLOR(1.0f, 1.0f, 1.0f, 1.0f));
		vrDashSmall->SetInsertionPos(380, 44);
		vrDashSmall->DrawFormattedTextLine(L"RUNDE %ld", lapNumber[PLAYER] > 0 ? lapNumber[PLAYER] : 1);
		if (boost_activated)
			vrDashSmall->SetForegroundColor(D3DXCOLOR(1.0f, 0.8f, 0.1f, 1.0f));
		vrDashSmall->DrawFormattedTextLine(L"BOOST %02ld", boostReserve);
		vrDashSmall->SetForegroundColor(D3DXCOLOR(1.0f, 1.0f, 1.0f, 1.0f));
		long dist = CalculateOpponentsDistance();
		vrDashSmall->DrawFormattedTextLine(L"%ls %+05ld", L"ABST.", dist);

		vrDashSmall->SetForegroundColor(D3DXCOLOR(1.0f, 0.5f, 0.45f, 1.0f));
		vrDashSmall->SetInsertionPos(28, 200);
		vrDashSmall->DrawTextLine(L"SCHADEN");
	}
	// damage bar + holes
	float dmg = std::min(1.0f, new_damage / 238.0f);
	VR_DashRect(200, 210, 620, 232, RGBA_MAKE(30, 40, 50, 255));
	VR_DashRect(200, 210, 200 + 420 * dmg, 232, RGBA_MAKE(230, 60, 50, 255));
	for (long i = 0; i < nholes && i < 10; i++)
		VR_DashRect(200 + i * 42.0f, 238, 232 + i * 42.0f, 250, RGBA_MAKE(255, 40, 30, 255));

	vrr::SetScreen2D(g_screenWidth, g_screenHeight);
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

static void VR_DrawCockpit3D( const glm::mat4 &projView )
{
	VR_BuildCockpit(vrCockpit);
	glEnable(GL_DEPTH_TEST);
	glDepthMask(GL_TRUE);
	glDisable(GL_CULL_FACE);
	glDisable(GL_BLEND);
	vrr::DrawColored(GL_TRIANGLES, vrCockpit.pos.data(), vrCockpit.col.data(), (int)vrCockpit.col.size(), projView);

	// dashboard display, sitting on the dashboard and tilted towards the driver
	if (vrDash.color)
	{
		float w = 0.36f, h = w * VR_DASH_H / VR_DASH_W;
		glm::vec3 c(0.0f, -0.345f, -0.7f);
		glm::vec3 right(1, 0, 0), up = glm::normalize(glm::vec3(0, 1, 0.55f));
		glm::vec3 tl = c - right * (w / 2) + up * (h / 2), tr = c + right * (w / 2) + up * (h / 2);
		glm::vec3 br = c + right * (w / 2) - up * (h / 2), bl = c - right * (w / 2) - up * (h / 2);
		// display housing
		CpMesh box;
		box.Quad(tl + up * 0.02f - right * 0.02f, tr + up * 0.02f + right * 0.02f, br - up * 0.04f + right * 0.02f, bl - up * 0.04f - right * 0.02f, CP_BLACK);
		glm::vec3 back = glm::cross(right, up) * -0.004f;
		for (size_t i = 0; i < box.pos.size(); i += 3) { box.pos[i] += back.x; box.pos[i+1] += back.y; box.pos[i+2] += back.z; }
		vrr::DrawColored(GL_TRIANGLES, box.pos.data(), box.col.data(), (int)box.col.size(), projView);
		float q[12] = {tl.x, tl.y, tl.z, tr.x, tr.y, tr.z, br.x, br.y, br.z, bl.x, bl.y, bl.z};
		vrr::DrawTexturedQuad(vrDash.color, q, 0.0f, 1.0f, 1.0f, 0.0f, projView, 1.0f);
	}
}
