//motion controls: the wii remote and nunchuk the game plays with on the console, the mouse as the pointer
//
//the game reads each channel's dev_type every frame (fn_80299B40 after KPADRead) and folds the
//remote and nunchuk's buttons or the classic's into one mask, so it plays with whatever's plugged
//in from one read to the next. channel 1 holds a remote and nunchuk while this is on
//(wpad_set_remote), the cursor stays inside the picture and points: the reticle goes where it is
//and the game turns the view near the edges, as with a remote
//
//the keys and the pad stay bound as the classic controller (keys.txt): its state goes through the
//port's classic filter as always (the wheel, sprint, the aim lock, weapon slots) and its buttons
//become the remote's that do the same in the game's default layouts
#include "input/mouse.h"
#include <atomic>
#include <iterator>
#include <cstdlib>
#include <cstring>
#include <string>

namespace ge
{
namespace
{

//KPAD's classic bits
const uint32_t kClUp = 0x0001, kClLeft = 0x0002, kClZR = 0x0004, kClX = 0x0008, kClA = 0x0010, kClY = 0x0020, kClB = 0x0040,
	kClZL = 0x0080, kClR = 0x0200, kClPlus = 0x0400, kClMinus = 0x1000, kClL = 0x2000, kClDown = 0x4000, kClRight = 0x8000;
//and the remote's, with the nunchuk's c and z
const uint32_t kRmLeft = 0x0001, kRmRight = 0x0002, kRmDown = 0x0004, kRmUp = 0x0008, kRmPlus = 0x0010, kRm2 = 0x0100,
	kRm1 = 0x0200, kRmB = 0x0400, kRmA = 0x0800, kRmMinus = 0x1000, kRmZ = 0x2000, kRmC = 0x4000;

//a classic button, then what it is on the remote: a button or a shake
struct Swap
{
	uint32_t classic;
	uint32_t remote;
	bool shake;
	bool nunchukShake;
};

//menus: the same buttons
const Swap kMenus[]{
	{kClUp, kRmUp}, {kClDown, kRmDown}, {kClLeft, kRmLeft}, {kClRight, kRmRight},
	{kClA, kRmA}, {kClB, kRmB}, {kClPlus, kRmPlus}, {kClMinus, kRmMinus},
};
//play: the classic's default layout (Goldfinger Pro, see config/keys.txt) onto the remote's (Vesper),
//as the game's Button Layout and Gestures pages draw them
const Swap kPlay[]{
	{kClZR, kRmB}, //fire
	{kClZL, kRmZ}, //aim down the sight
	{kClA, kRmC}, //crouch
	{kClB, kRmA}, //action, sprint
	{kClY, kRmMinus}, //reload
	{kClR, kRmPlus}, //grenade
	{kClX, kRmRight}, //cycle grenades
	{kClUp, kRmUp}, //firing mode
	{kClDown, kRmLeft}, //smartphone
	{kClLeft, kRmDown}, //cycle weapon, the remote has the one way
	{kClRight, kRmDown},
	{kClPlus, kRm1}, //pause
	{kClMinus, kRm2}, //night vision, scoreboard
	{kClL, 0, false, true}, //melee, a shake of the nunchuk
};

std::atomic<bool> g_motion{false};
std::atomic<bool> g_shake_recenter{true};
bool g_trace = false;

const uint32_t kInShaken = 0x80; //the input object's: the seconds left of the cursor's pull to the middle, 1 when a gesture of the remote does something
PPCFunc orig_remote_cursor = nullptr;

//(the console's input object, u8* recentering) -> r3. the gesture has done its action by now, only the cursor goes by the time
void RemoteCursor(PPCContext& c)
{
	const uint32_t input = c.r[3];
	if (!g_shake_recenter && guest_ptr(input) && ldf(input + kInShaken) > 0)
	{
		stf(input + kInShaken, 0);
		if (g_trace) rt_log("goldeneye: motion: the remote's shake leaves the cursor where it is");
	}
	orig_remote_cursor(c);
}

void Apply(const Swap* pSwaps, size_t count, uint32_t classic, PadState& p)
{
	for (size_t i = 0; i < count; ++i)
	{
		if (!(classic & pSwaps[i].classic)) continue;
		p.buttons |= pSwaps[i].remote;
		p.shake |= pSwaps[i].shake;
		p.fs_shake |= pSwaps[i].nunchukShake;
	}
}

//the remote as the game reads it: the mouse points, the classic's buttons and left stick are the remote's and the nunchuk's
void RemoteFilter(int chan, PadState& p)
{
	ClassicState k = video_classic(chan);
	wpad_filter_classic(chan, k);
	PadState remote{};
	remote.x = p.x;
	remote.y = p.y;
	remote.pointer = p.pointer && !overlay_open();
	tas_pointer(chan, remote.x, remote.y, remote.pointer);
	remote.sx = k.lx;
	remote.sy = k.ly;
	//a load screen has the player already and a cutscene under it, its continue is a's on both. so
	//in a cutscene a stays a and the rest is play's (a qte is a melee or a fire)
	if (!in_play() || !local_controller()) Apply(kMenus, std::size(kMenus), k.buttons, remote);
	else if (local_in_cutscene())
	{
		Apply(kPlay, std::size(kPlay), k.buttons & ~kClA, remote);
		if (k.buttons & kClA) remote.buttons |= kRmA;
	}
	else Apply(kPlay, std::size(kPlay), k.buttons, remote);
	if (g_trace && remote.buttons != p.buttons)
	{
		static uint32_t said = ~0u;
		if (said != remote.buttons) rt_log("goldeneye: motion: classic %04X is the remote's %04X%s%s", k.buttons, remote.buttons, remote.shake ? ", shaken" : "", remote.fs_shake ? ", the nunchuk shaken" : "");
		said = remote.buttons;
	}
	p = remote;
}

} //namespace

bool motion_controls() { return g_motion; }

void set_motion_controls(bool on)
{
	if (g_motion.exchange(on) == on) return;
	video_center_mouse(); //the pointer starts where the reticle was
	rt_log("goldeneye: motion controls %s", on ? "on: the remote and nunchuk, the mouse points" : "off: the classic controller, the mouse looks");
}

//once a frame: channel 1's remote holds the nunchuk or the classic, the cursor stays in the picture while it points
void motion_frame()
{
	const bool on = g_motion;
	if (wpad_remote() != on) wpad_set_remote(on);
	video_confine_mouse(on && !overlay_open() && !lib_mouse_taken());
}

//a real wii remote's rumble (wiikit's wiimote.cpp), kept in the settings file (LAUNCH_REMOTERUMBLE): off until turned on
bool wii_remote_rumble() { return remote_rumble_enabled(); }
void set_wii_remote_rumble(bool on) { remote_set_rumble_enabled(on); }

//the cursor's pull to the middle when the remote is shaken (LAUNCH_SHAKERECENTER): the game's, on until turned off
bool shake_recenter() { return g_shake_recenter; }
void set_shake_recenter(bool on) { g_shake_recenter = on; }

//where the sensor bar is (LAUNCH_SENSORBAR), in % of the screen's height: the pointer's -1..1 spans it, and moves
//1.25 times kpad's sensor height (wiikit's remote_sensor_height), so the wii's -0.2 (above) is -12.5%
const float kPercentPerHeight = 1.25f / 2 * 100;
float wii_sensor_bar() { return remote_sensor_height() * kPercentPerHeight; }
void set_wii_sensor_bar(float percent) { remote_set_sensor_height(percent / kPercentPerHeight); }

void install_motion()
{
	g_trace = std::getenv("GE_TRACE") != nullptr;
	if (const char* pOn = std::getenv("GE_MOTION")) g_motion = std::atoi(pOn) != 0;
	const std::string rumble = saved_setting("GE_REMOTE_RUMBLE", "LAUNCH_REMOTERUMBLE");
	set_wii_remote_rumble(!rumble.empty() && std::atoi(rumble.c_str()) != 0);
	const std::string bar = saved_setting("GE_SENSOR_BAR", "LAUNCH_SENSORBAR");
	if (!bar.empty()) set_wii_sensor_bar((float)std::atof(bar.c_str()));
	const std::string recenter = saved_setting("GE_SHAKE_RECENTER", "LAUNCH_SHAKERECENTER");
	set_shake_recenter(recenter.empty() || std::atoi(recenter.c_str()) != 0);
	orig_remote_cursor = ppc_hook("ge_remote_cursor", RemoteCursor);
	if (!orig_remote_cursor) rt_log("goldeneye: ge_remote_cursor is not hooked in this build, a shake of the remote always recenters the cursor");
	wpad_set_remote_filter(RemoteFilter);
	//where this game's wpad corrects a real remote's camera dots (names-manual's WPADiParseCalibration): its
	//control blocks' pointers (806AC770, by channel, as fn_804EF680 sets them) and the blocks (806AD7A0, 0xBE0
	//apart), the five values at 806B0720 that fn_804FA940 moves and turns each dot by
	wpad_set_dpd_calibration(0x804F7F10, 0x806AC770, 0x806AD7A0, 0xBE0, 0x806B0720);
	motion_frame();
}

} //namespace ge
