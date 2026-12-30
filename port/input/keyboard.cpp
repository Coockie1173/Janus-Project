//typing on the game's on-screen keyboard, and longer loadout names
//
//the profile's name, a loadout's, a friend code, the promotional codes and the cheat codes are all
//typed on one kind of page (vtable 80585938: ge_keyboard_open 80246800, ge_keyboard_update 80246940).
//its text is at +4 (room for 33 characters), +0x46 a friend code is being looked up, +0x6C the most
//characters, +0x70 how many there are, +0x75 shift, +0x76 caps, +0x77 the page has numbers only.
//the keys are rows of 0x10 (the key's text, its text with shift, the four neighbours): 0x31 at
//80585558, the numbers' 0xD at 80585868. ge_keyboard_press (80247140) presses one by its number
//
//a key typed is looked up in those rows and pressed there, so what a page takes and how much is
//still the game's to say. enter is OK, escape is Cancel. the renderer's thread gets the keys, the
//page's update takes them. the bound keys press nothing while it's up (video_block_keys), the
//mouse and the pads go on working
//
//a profile has 16 characters of room for each of its five loadout names (805DE970 + pad * 0x590)
//and saves them all, ge_keyboard_ok only takes 12. up to 15 are kept as the game would. longer ones
//(kMostName) are packed, two characters in one, after kPacked, and unpacked where the game sets a
//string to one. a console shows those wrong, the shorter ones are fine there
#include "ge.h"
#include <SDL3/SDL.h>
#include <atomic>
#include <chrono>
#include <deque>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace ge
{
namespace
{

using Clock = std::chrono::steady_clock;

const uint32_t kText = 4, kLookingUp = 0x46, kMost = 0x6C, kLength = 0x70, kShift = 0x75, kCaps = 0x76, kNumbers = 0x77;
const uint32_t kKeys = 0x80585558, kKeyCount = 0x31, kNumberKeys = 0x80585868, kNumberKeyCount = 0xD, kKeyRow = 0x10;
const uint32_t kBackText = 0x43000CF5, kDeleteText = 0x43000E8B, kCancelText = 0x43000CF7, kOkText = 0x43000D09, kSpaceText = 0x43000D10;
const uint32_t kMenuPad = 0x1A4, kMenuDepth = 0x208, kMenuPicks = 0x1A8, kMenuPick = 0xC, kMenuPage = 0x214, kMenuLit = 0x220;
const uint32_t kKeySound = 0x2D70275A;
const uint32_t kKeyboardPress = 0x80247140, kMenuTakesInput = 0x80234CC0, kMenuSound = 0x80237D00;

const uint32_t kRenameLoadout = 0x7D000112;
const uint32_t kNames = 0x805DE970, kProfileSize = 0x590, kProfiles = 4, kNameCount = 5, kNameSize = 0x20, kNameRoom = kNameSize / 2;
const uint32_t kMostName = 24; //what the promotional codes' page takes
const uint16_t kPacked = 0xEE01; //in the private use area, no text has it

const char32_t kEnter = 1, kEscape = 2, kBackspace = 3; //in the queue, the others are characters
const int64_t kStale = 250; //ms without an update and the page is gone

PPCFunc orig_open = nullptr, orig_update = nullptr, orig_ok = nullptr;
PPCFunc keyboard_press = nullptr, menu_takes_input = nullptr, menu_sound = nullptr;

std::atomic<int64_t> g_seen{ INT64_MIN / 2 }; //when a page last took input
std::mutex g_lock;
std::deque<char32_t> g_typed; //under g_lock
std::set<SDL_Scancode> g_held; //under g_lock: keys that went to the page, not let go yet

int64_t Now() { return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count(); }
bool Showing() { return Now() - g_seen < kStale; }

//one of the game's functions, the registers put back after
uint32_t Call(PPCContext& c, PPCFunc function, uint32_t a, uint32_t b = 0, uint32_t d = 0)
{
	PPCContext saved = c;
	c.r[3] = a;
	c.r[4] = b;
	c.r[5] = d;
	function(c);
	const uint32_t result = c.r[3];
	c = saved;
	return result;
}

struct Key { int row{ -1 }; bool shift{}; };

Key FindKey(const PPCContext& c, uint32_t page, char32_t typed)
{
	const bool numbers = ld8(page + kNumbers) != 0;
	const uint32_t rows = numbers ? kNumberKeys : kKeys, count = numbers ? kNumberKeyCount : kKeyCount;
	for (uint32_t i = 0; i < count; ++i)
	{
		const uint32_t row = rows + i * kKeyRow, plain = ld32(row);
		if (typed == kEnter ? plain == kOkText : typed == kEscape ? plain == kCancelText : typed == kBackspace ? plain == kBackText || plain == kDeleteText : typed == U' ' && plain == kSpaceText)
			return { (int)i, false };
		if (typed <= U' ') continue;
		for (bool shift : { false, true })
		{
			const std::string text = game_text(c, ld32(row + (shift ? 4 : 0)));
			if (text.size() == 1 && (unsigned char)text[0] == typed) return { (int)i, shift };
		}
	}
	return {};
}

void Press(PPCContext& c, uint32_t page, uint32_t menu, char32_t typed)
{
	const Key key = FindKey(c, page, typed);
	if (key.row < 0) return;
	//with caps on the press leaves shift as it is, both are put back after
	const uint8_t shift = ld8(page + kShift), caps = ld8(page + kCaps);
	st8(page + kShift, key.shift);
	st8(page + kCaps, 1);
	st32(menu + kMenuLit, (uint32_t)key.row);
	Call(c, menu_sound, menu, kKeySound);
	Call(c, keyboard_press, page, menu, (uint32_t)key.row);
	st8(page + kShift, shift);
	st8(page + kCaps, caps);
}

//(page, menu)
void Update(PPCContext& c)
{
	const uint32_t page = c.r[3], menu = c.r[4];
	auto takes = [&] { return guest_ptr(page) && guest_ptr(menu) && !ld8(page + kLookingUp) && (Call(c, menu_takes_input, menu) & 0xFF) != 0; };
	if (!rt_deterministic() && takes())
	{
		g_seen = Now();
		std::deque<char32_t> typed;
		{
			std::lock_guard<std::mutex> lock(g_lock);
			typed.swap(g_typed);
		}
		const uint32_t hash = ld32(menu + kMenuPage);
		for (char32_t key : typed)
		{
			Press(c, page, menu, key);
			//OK and Cancel leave the page, or put a box over it
			if (key == kEnter || key == kEscape || ld32(menu + kMenuPage) != hash || !takes()) { g_seen = INT64_MIN / 2; break; }
		}
	}
	orig_update(c);
}

//(page, menu)
void Open(PPCContext& c)
{
	const uint32_t page = c.r[3], menu = c.r[4];
	{
		std::lock_guard<std::mutex> lock(g_lock);
		g_typed.clear();
	}
	orig_open(c);
	if (!guest_ptr(page) || !guest_ptr(menu) || ld32(menu + kMenuPage) != kRenameLoadout) return;
	st32(page + kMost, kMostName);
	for (uint32_t i = 0; i < kMostName; ++i) st16(page + kText + i * 2, 0);
}

//what a name is kept as
std::vector<uint16_t> Kept(const std::vector<uint16_t>& name)
{
	std::vector<uint16_t> kept(kNameRoom, 0);
	bool packs = name.size() >= kNameRoom;
	for (uint16_t ch : name) packs = packs && ch < 0x100;
	if (packs)
	{
		kept[0] = kPacked;
		for (size_t i = 0; i < name.size() && i < kMostName; ++i) kept[1 + i / 2] |= (uint16_t)(i % 2 ? name[i] : name[i] << 8);
	}
	else std::copy_n(name.begin(), std::min<size_t>(name.size(), kNameRoom - 1), kept.begin());
	return kept;
}

//(page, menu): the game copies the page's first 12 characters into the profile and leaves the page.
//they're the kept name's for that long, the last four are put in place here
void Ok(PPCContext& c)
{
	const uint32_t page = c.r[3], menu = c.r[4];
	const uint32_t depth = ld32(menu + kMenuDepth), pad = ld8(menu + kMenuPad);
	const uint32_t which = depth ? ld32(menu + kMenuPicks + (depth - 1) * kMenuPick) : kNameCount;
	std::vector<uint16_t> name;
	bool blank = true;
	for (uint32_t i = 0; i < ld32(page + kLength) && i < kMostName; ++i)
	{
		name.push_back(ld16(page + kText + i * 2));
		blank = blank && name.back() == ' ';
	}
	if (ld32(menu + kMenuPage) != kRenameLoadout || blank || which >= kNameCount || pad >= kProfiles) { orig_ok(c); return; }
	const std::vector<uint16_t> kept = Kept(name);
	const uint32_t at = kNames + pad * kProfileSize + which * kNameSize;
	for (uint32_t i = 0; i < kNameRoom; ++i)
	{
		st16(at + i * 2, kept[i]);
		st16(page + kText + i * 2, kept[i]);
	}
	orig_ok(c);
	for (uint32_t i = 0; i < name.size(); ++i) st16(page + kText + i * 2, name[i]);
}

//the character a key gives on the player's layout, 0 for none
char32_t Character(const SDL_KeyboardEvent& key)
{
	switch (key.scancode)
	{
	case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: return kEnter;
	case SDL_SCANCODE_ESCAPE: return kEscape;
	case SDL_SCANCODE_BACKSPACE: case SDL_SCANCODE_DELETE: return kBackspace;
	case SDL_SCANCODE_KP_PERIOD: return U'.';
	case SDL_SCANCODE_KP_DIVIDE: return U'/';
	case SDL_SCANCODE_KP_MULTIPLY: return U'*';
	case SDL_SCANCODE_KP_MINUS: return U'-';
	case SDL_SCANCODE_KP_PLUS: return U'+';
	case SDL_SCANCODE_KP_0: return U'0';
	default: break;
	}
	if (key.scancode >= SDL_SCANCODE_KP_1 && key.scancode <= SDL_SCANCODE_KP_9) return U'1' + (key.scancode - SDL_SCANCODE_KP_1);
	const SDL_Keycode code = SDL_GetKeyFromScancode(key.scancode, key.mod, false);
	return code >= U' ' && code < 0x100 && code != 0x7F ? (char32_t)code : 0;
}

} //namespace

//on the renderer's thread, true for a key the page takes
bool keyboard_event(const SDL_Event* e)
{
	if (e->type != SDL_EVENT_KEY_DOWN && e->type != SDL_EVENT_KEY_UP) return false;
	std::lock_guard<std::mutex> lock(g_lock);
	if (e->type == SDL_EVENT_KEY_UP) { g_held.erase(e->key.scancode); return false; }
	if (!Showing() || menus_open()) return false;
	//one held since before the page isn't typed
	if (e->key.repeat && !g_held.count(e->key.scancode)) return true;
	//shortcuts are someone else's, but right alt with ctrl is AltGr on windows
	const SDL_Keymod mod = e->key.mod;
	if ((mod & (SDL_KMOD_LALT | SDL_KMOD_GUI)) || ((mod & SDL_KMOD_CTRL) && !(mod & SDL_KMOD_RALT))) return false;
	const char32_t typed = Character(e->key);
	if (!typed) return false;
	g_held.insert(e->key.scancode);
	if (!e->key.repeat || (typed != kEnter && typed != kEscape)) g_typed.push_back(typed);
	return true;
}

bool keyboard_showing() { return Showing(); }

//once a frame. a key that closed the page presses nothing on the next one until it's let go
void keyboard_frame()
{
	std::lock_guard<std::mutex> lock(g_lock);
	video_block_keys(Showing() || !g_held.empty());
}

bool loadout_name(uint32_t from, std::vector<uint16_t>& name)
{
	if (from < kNames || from >= kNames + kProfiles * kProfileSize) return false;
	const uint32_t in = (from - kNames) % kProfileSize;
	if (in >= kNameCount * kNameSize || in % kNameSize || ld16(from) != kPacked) return false;
	name.clear();
	for (uint32_t i = 0; i < kMostName; ++i)
	{
		const uint16_t two = ld16(from + 2 + i / 2 * 2), ch = i % 2 ? two & 0xFF : two >> 8;
		if (!ch) break;
		name.push_back(ch);
	}
	return true;
}

void install_keyboard()
{
	keyboard_press = ppc_lookup(kKeyboardPress);
	menu_takes_input = ppc_lookup(kMenuTakesInput);
	menu_sound = ppc_lookup(kMenuSound);
	orig_open = ppc_hook("ge_keyboard_open", Open);
	orig_update = ppc_hook("ge_keyboard_update", Update);
	orig_ok = ppc_hook("ge_keyboard_ok", Ok);
	if (!keyboard_press || !menu_takes_input || !menu_sound || !orig_open || !orig_update || !orig_ok) rt_die("goldeneye: the on-screen keyboard is not hooked in this build");
}

} //namespace ge
