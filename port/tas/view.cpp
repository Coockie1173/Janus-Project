//the player's view drawn turned from where they look: only the picture, the game itself goes on with the real one
//
//a frame's picture is made in two steps (ge_frame_tick): ge_frame_queue walks the world and the hud and puts
//down what's to be drawn, ge_frame_draw gives it to the GP
//- ge_player_view_draw (801703C0, the viewport's vtable 805791A8 +0x50), in the first, copies the player's camera
//into the viewport and goes through the world with it: the player's item is the viewport's +0x334, its camera that
//one's +0x154. it takes the look-at point (+0x720), the eye (+0x730) and the way up (+0x38 of the object at +0x694, which has the eye and the look-at point as well)
//from there, and works the culling, the walk through the portals and where the arms and the gun go out from them,
//so all of those follow
//- ge_radar_draw turns the radar by the player's yaw: their slot's item's +0xDC, which its update copies to the radar's +0x238
//(called in the middle of it, so what's before that has the yaw of the frame before)
//- ge_mark_place tells where a mark over the picture goes: what's ahead gets a dot and the rest an arrow at the edge, by
//the player's own matrix (their slot's item's +0x98, a row an axis) and the view set last
//
//what a draw shows leaves its mark on the play: a bullet in a zone the view hasn't come to is taken away before
//it hits anything (800B1340, by the zone's +0x6A), a guard gets blocks for what's drawn of them. so the turned
//picture, both steps of it, is a trial (rt_trial), every byte of it put back, and the game's own comes after it with
//the GP muted: it plays the same to the byte
//
//or drawn from anywhere else in the level (view_camera): the same trial with another eye, look-at point and way up in
//the player's camera, the angle in the viewport's +0x32C (degrees), no hud, and the player's body in the picture: the
//controller's +0xC7D (first person, thirdperson.cpp) cleared for it, fn_8012FA50 shows the body for the arms then
//
//GE_VIEWTURN=YAW,PITCH (degrees) turns it all the time
#include "tas/tas.h"
#include "cheats/cheats.h"
#include "input/mouse.h"
#include "ge.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace ge
{
namespace
{
const uint32_t kViewFov = 0x32C, kCameraEye = 0x730, kFirstPerson = 0xC7D;
const uint32_t kViewItem = 0x334, kItemCamera = 0x154, kItemYaw = 0xDC, kItemMatrix = 0x98, kRadarYaw = 0x238;
const uint32_t kClip = 0x80642160; //the world to the picture, 4x4, as the camera set last has it (fn_80010DD0 goes by it)
const uint32_t kCameraLook = 0x720, kCameraObject = 0x694, kObjectEye = 0x18, kObjectLook = 0x28, kObjectUp = 0x38;
const float kPitchMost = 1.5f; //radians: the turned view never goes over the top

const uint32_t kLevelNow = 0x805D1804; //the level being played
const uint32_t kPlayerSlot = 0x80108C10, kSlotItem = 0x3C; //(controller) -> their slot, as the marks and the radar get it
const uint32_t kEngine = 0x806EC294; //the object ge_frame_tick asks how things stand
const uint32_t kEngineRuns = 0x74, kBeforeDraw = 0x802B05E0, kFrameDraw = 0x802BBE70; //the byte set while a level's played, and the two it calls after ge_frame_queue then

PPCFunc orig_view_draw = nullptr, orig_frame_queue = nullptr, orig_draw_done = nullptr, orig_radar_draw = nullptr, orig_mark_place = nullptr;
float g_yaw = 0, g_pitch = 0; //the game's thread only
uint32_t g_clip[16]{}; //the turned picture's
bool g_turning = false; //the turned picture is being made
std::atomic<bool> g_quiet{false}; //nobody sees the frames
bool g_muted = false; //the game's own is, behind it

struct V3 { float x, y, z; };
V3 Load3(uint32_t a) { return {ldf(a), ldf(a + 4), ldf(a + 8)}; }
void Store3(uint32_t a, V3 v) { stf(a, v.x); stf(a + 4, v.y); stf(a + 8, v.z); }
struct DrawnCamera
{
	bool on = false, body = true;
	V3 eye{}, look{};
	float fov = 55, roll = 0;
} g_camera; //the game's thread only
V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float Dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 Cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
//about an axis (a unit vector), right-handed
V3 Turn(V3 v, V3 axis, float a) { return v * std::cos(a) + Cross(axis, v) * std::sin(a) + axis * (Dot(axis, v) * (1 - std::cos(a))); }

//a view turned about its eye while this lives: what's drawn with it (object), and the camera that has the look-at
//point of its own (0: none)
class TurnedView
{
public:
	explicit TurnedView(uint32_t object, uint32_t camera = 0)
	{
		//in third person the eye goes round the player with the view: turned on the spot they'd be out of the picture
		if (!guest_ptr(object) || third_person()) return;
		const V3 eye = Load3(object + kObjectEye), way = Load3(object + kObjectLook) - eye;
		const float flat = std::hypot(way.x, way.z);
		if (!(flat > 1e-4f)) return;
		const V3 y{0, 1, 0}, side{way.z / flat, 0, -way.x / flat};
		const float down = std::atan2(-way.y, flat), pitch = std::clamp(down + g_pitch, std::min(down, -kPitchMost), std::max(down, kPitchMost)) - down;
		auto turned = [&](V3 v) { return Turn(Turn(v, side, pitch), y, g_yaw); };
		m_At[0] = object + kObjectLook; m_At[1] = object + kObjectUp; m_At[2] = camera ? camera + kCameraLook : 0;
		for (int i = 0; i < 3; ++i) if (m_At[i]) m_Was[i] = Load3(m_At[i]);
		Store3(m_At[0], eye + turned(way));
		Store3(m_At[1], turned(m_Was[1]));
		if (camera) Store3(m_At[2], eye + turned(m_Was[2] - eye));
	}
	~TurnedView() { for (int i = 0; i < 3; ++i) if (m_At[i]) Store3(m_At[i], m_Was[i]); }
	TurnedView(const TurnedView&) = delete;
	TurnedView& operator=(const TurnedView&) = delete;

private:
	uint32_t m_At[3]{};
	V3 m_Was[3]{};
};

//the player's camera somewhere else. nothing puts it back: the trial does
void PlaceCamera(uint32_t view, uint32_t camera)
{
	const uint32_t object = ld32(camera + kCameraObject);
	if (!guest_ptr(object)) return;
	const V3 way = g_camera.look - g_camera.eye;
	const float length = std::sqrt(Dot(way, way)), flat = std::hypot(way.x, way.z);
	if (!(length > 1e-4f)) return;
	const V3 f = way * (1 / length), side = flat > 1e-4f ? V3{-way.z / flat, 0, way.x / flat} : V3{1, 0, 0};
	const V3 up = Cross(side, f) * std::cos(g_camera.roll) + side * std::sin(g_camera.roll);
	Store3(camera + kCameraEye, g_camera.eye);
	Store3(camera + kCameraLook, g_camera.look);
	Store3(object + kObjectEye, g_camera.eye);
	Store3(object + kObjectLook, g_camera.look);
	Store3(object + kObjectUp, up);
	stf(view + kViewFov, g_camera.fov);
}

//waits for the GP's interrupt, there are none in a trial. what it's given is drawn in order all the same
void DrawDone(PPCContext& c)
{
	if (!g_turning) orig_draw_done(c);
}

//(viewport)
void ViewDraw(PPCContext& c)
{
	if (!g_turning) { orig_view_draw(c); return; }
	const uint32_t item = ld32(c.r[3] + kViewItem), camera = guest_ptr(item) ? ld32(item + kItemCamera) : 0;
	if (!guest_ptr(camera)) { orig_view_draw(c); return; }
	if (g_camera.on)
	{
		PlaceCamera(c.r[3], camera);
		orig_view_draw(c);
		return;
	}
	TurnedView turned(ld32(camera + kCameraObject), camera);
	orig_view_draw(c);
	for (uint32_t i = 0; i < 16; ++i) g_clip[i] = ld32(kClip + i * 4);
}

//the item of the player's slot while a turned picture's made, else 0. it isn't the controller's own: it goes where
//that one goes, and it's the one the hud asks
uint32_t TurnedItem(const PPCContext& c)
{
	const uint32_t ctrl = g_turning && !g_camera.on && !third_person() ? local_controller() : 0;
	if (!ctrl) return 0;
	PPCContext t = c;
	t.r[3] = ctrl;
	ppc_call_indirect(t, kPlayerSlot);
	const uint32_t item = guest_ptr(t.r[3]) ? ld32(t.r[3] + kSlotItem) : 0;
	return guest_ptr(item) ? item : 0;
}

//(radar)
void RadarDraw(PPCContext& c)
{
	const uint32_t item = TurnedItem(c);
	if (!item) { orig_radar_draw(c); return; }
	const float yaw = ldf(item + kItemYaw);
	stf(item + kItemYaw, yaw + g_yaw);
	stf(c.r[3] + kRadarYaw, yaw + g_yaw);
	orig_radar_draw(c);
	stf(item + kItemYaw, yaw);
}

//(hud, controller, where in the world...) -> where a mark goes. it's asked while the arms are drawn, with the real view
//as they're placed by that one: it gets the view the world was drawn with
void MarkPlace(PPCContext& c)
{
	const uint32_t item = TurnedItem(c);
	if (!item) { orig_mark_place(c); return; }
	V3 was[3];
	uint32_t clip[16];
	for (uint32_t i = 0; i < 3; ++i)
	{
		const uint32_t at = item + kItemMatrix + i * 0x10;
		was[i] = Load3(at);
		Store3(at, Turn(was[i], {0, 1, 0}, g_yaw));
	}
	for (uint32_t i = 0; i < 16; ++i)
	{
		clip[i] = ld32(kClip + i * 4);
		st32(kClip + i * 4, g_clip[i]);
	}
	orig_mark_place(c);
	for (uint32_t i = 0; i < 16; ++i) st32(kClip + i * 4, clip[i]);
	for (uint32_t i = 0; i < 3; ++i) Store3(item + kItemMatrix + i * 0x10, was[i]);
}

//whose body it is. climbing, the local controller isn't updated and there's none: the one there was in this level
uint32_t BodyController()
{
	static uint32_t was = 0, level = 0;
	const uint32_t now = local_controller();
	if (now) was = now, level = ld32(kLevelNow);
	else if (level != ld32(kLevelNow) || !guest_ptr(was) || !guest_ptr(ld32(was + 4))) was = 0;
	return was;
}

//what's to be drawn put down. turned, the whole picture is made here first, as ge_frame_tick goes on to
void FrameQueue(PPCContext& c)
{
	const uint32_t engine = ld32(kEngine);
	if (!g_quiet && (g_camera.on || g_yaw != 0 || g_pitch != 0) && !g_gx_skip_frames && guest_ptr(engine) && ld8(engine + kEngineRuns))
	{
		g_muted = rt_trial(c, [](PPCContext& t) {
			g_turning = true;
			if (const uint32_t ctrl = g_camera.on && g_camera.body ? BodyController() : 0) st8(ctrl + kFirstPerson, 0);
			orig_frame_queue(t);
			ppc_call_indirect(t, kBeforeDraw);
			t.r[3] = 0;
			ppc_call_indirect(t, kFrameDraw);
			g_turning = false;
		});
		if (g_muted) gx_mute(true);
	}
	orig_frame_queue(c);
}
} //namespace

bool view_turning() { return g_turning; }
bool view_from_camera() { return g_turning && g_camera.on; }
void view_quiet(bool on) { g_quiet = on; }
bool view_unseen() { return g_quiet; }
bool view_muted() { return g_muted; }
void view_frame_drawn()
{
	if (g_turning || !g_muted) return;
	gx_mute(false);
	g_muted = false;
}

void view_turn(float yaw, float pitch)
{
	g_yaw = std::isfinite(yaw) ? yaw : 0;
	g_pitch = std::isfinite(pitch) ? pitch : 0;
}

void view_camera(const float* eye, const float* look, float fov, float roll, bool body)
{
	g_camera.on = false;
	if (!eye || !look) return;
	const V3 e{eye[0], eye[1], eye[2]}, l{look[0], look[1], look[2]};
	if (!std::isfinite(e.x + e.y + e.z + l.x + l.y + l.z + fov + roll)) return;
	g_camera = {true, body, e, l, std::clamp(fov, 2.0f, 150.0f), roll};
}

void install_view()
{
	if (const char* e = std::getenv("GE_VIEWTURN"))
	{
		float y = 0, p = 0;
		std::sscanf(e, "%f,%f", &y, &p);
		view_turn(y * kRadPerDegree, p * kRadPerDegree);
	}
	orig_view_draw = ppc_hook("ge_player_view_draw", ViewDraw);
	orig_frame_queue = ppc_hook("ge_frame_queue", FrameQueue);
	orig_draw_done = ppc_hook("GXDrawDone", DrawDone);
	orig_radar_draw = ppc_hook("ge_radar_draw", RadarDraw);
	orig_mark_place = ppc_hook("ge_mark_place", MarkPlace);
	if (!orig_view_draw || !orig_frame_queue || !orig_draw_done || !orig_radar_draw || !orig_mark_place) rt_log("goldeneye: something of the turned view's is not hooked in this build, the view is drawn where it looks");
}

} //namespace ge
