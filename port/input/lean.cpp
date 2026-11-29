//leaning: on the wii a tilt of the remote to the left or right while aiming down the sight leans
//the player round a corner. here two keys (the key file's Extra 7 and 8) tilt it
//
//ge_lean_angle (from ge_command_fill) reads the input object's axes 0x13 and 0x14 while aim is held
//(+0xD00), or 0x10 and 0x11 with the profile's byte 805DE7F8 set, and takes atan2(x, -y) of them:
//the nunchuk's acc or the remote's, as fn_80299B40 copies them out of KPADRead (+0x2CC and +0x2C0
//of the pad's record). the angle goes into the command's +0x28 and the controller's +0x528, which
//fn_800F86B0 leans by while aimed. wiikit's wpad_set_roll turns both accelerometers' gravity
//with a classic (+0x136, fn_8029B600) the game doesn't lean at all, there's no nunchuk, so while a
//key is held the call reads the remote's axes as if no classic were there
#include "input/mouse.h"
#include <atomic>
#include <cstdlib>

namespace ge
{
namespace
{

const uint32_t kExtraLeanLeft = 0x40, kExtraLeanRight = 0x80; //Extra 7 and 8
const float kLeanRoll = 0.8f; //radians, a firm tilt: the game leans fully well before a quarter turn

std::atomic<int> g_lean[4]{}; //-1 left, 0 none, 1 right, as each channel's pad was last read
PPCFunc orig_lean_angle = nullptr;
bool g_trace = false;
const uint32_t kInPad = 0x88, kInClassic = 0x136; //the input object's
const uint32_t kProfileRemoteLean = 0x805DE7F8, kProfileSize = 0x590;

float Roll(int chan)
{
	if (chan < 0 || chan >= 4 || overlay_open()) return 0.0f;
	return g_lean[chan] * kLeanRoll;
}

//(the console's input object) -> f1
void LeanAngle(PPCContext& c)
{
	const uint32_t input = c.r[3];
	const uint32_t pad = guest_ptr(input) ? ld32(input + kInPad) : ~0u;
	if (pad >= 4 || !ld8(input + kInClassic) || g_lean[pad] == 0) return orig_lean_angle(c);
	const uint32_t remote = kProfileRemoteLean + pad * kProfileSize;
	const uint8_t had = ld8(remote);
	st8(input + kInClassic, 0);
	st8(remote, 1);
	orig_lean_angle(c);
	st8(remote, had);
	st8(input + kInClassic, 1);
	static int said = 0;
	if (g_trace && said < 8 && c.f[1] != 0) rt_log("goldeneye: lean %.3f with the classic controller (%d)", c.f[1], ++said);
}

} //namespace

void lean_buttons(int chan, const ClassicState& s)
{
	if (chan < 0 || chan >= 4) return;
	const bool left = s.extra & kExtraLeanLeft, right = s.extra & kExtraLeanRight;
	const int lean = left == right ? 0 : left ? -1 : 1;
	if (g_lean[chan].exchange(lean) != lean && g_trace) rt_log("goldeneye: lean %s (channel %d)", lean < 0 ? "left" : lean > 0 ? "right" : "off", chan + 1);
}

void install_lean()
{
	g_trace = std::getenv("GE_TRACE") != nullptr;
	wpad_set_roll(Roll);
	orig_lean_angle = ppc_hook("ge_lean_angle", LeanAngle);
	if (!orig_lean_angle) rt_log("goldeneye: ge_lean_angle is not hooked in this build, no lean with the classic controller");
}

} //namespace ge
