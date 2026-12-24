//Mr. White's Estate in Conflict: a server's live patch (its add_whites_estate.part) that adds
//Estate (map 01A00032) to the Conflict vote, names it, lets its spawns through, takes the
//markers off, lights its players, makes it melee with one Oddjob hat each, and lets a US game
//join a Japanese host's Estate. it branches from the game's code into caves in the .init's
//zeros (80004000-80006000): here code is never read again, so each branch is a site instead
//(config/hooks.txt, `at`), our code run before the instruction the branch replaced or the
//one after it, doing what the cave does
//a part of the patch is done only when its branch and every word of its cave are the patch's
//as we know it (a hash of the cave): a later revision of a part is left out and logged
//with the server's manifest (manifest.cpp) saying it's the one we know all of it is done, wherever its
//caves went, and without it none
#include "ge.h"
#include <cstdio>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace ge {

namespace
{

const uint32_t kNextLevel = 0x806EB6AC; //G_NextLevel
const uint32_t kEstate = 0x01A00032, kDonorEstate = 0x01A00022; //a Japanese host's Estate arrives as the donor's id
bool Estate() { return ld32(kNextLevel) == kEstate; }

//the Conflict vote's pool (fn_8023CXXX, at its cmpwi r30, 0 after the copy): 16 words at r1+8,
//r30 of them; the mode's selector, the caller's r31, saved at r1+0x4C
const uint32_t kConflictSelector = 0x7D000045, kPoolMax = 16;
void Roster(PPCContext& c)
{
	if (ld32(c.r[1] + 0x4C) != kConflictSelector) return;
	const uint32_t pool = c.r[1] + 8;
	for (uint32_t i = 0; i < c.r[30]; ++i)
		if (ld32(pool + i * 4) == kEstate) return;
	if (c.r[30] >= kPoolMax) return;
	st32(pool + c.r[30] * 4, kEstate);
	++c.r[30];
	rt_log("goldeneye: Mr. White's Estate is one of the vote's %u maps", c.r[30]);
}

//the spawn check's bne at 8001EDB4: taken (the spawn accepted) on Estate
void SpawnCheck(PPCContext& c)
{
	if (Estate()) c.cr[2] = 0;
}

//the floating markers' and the radar's objective loops: no objectives on Estate (the count, r0,
//just loaded from 806EBB74)
void Markers(PPCContext& c)
{
	if (Estate()) c.r[0] = 0;
}

//the level's character set (8000F9A4, bne past mode 12's): Classic Conflict's on Estate, and
//when the map has no config (r28)
void NullGuard(PPCContext& c)
{
	if (Estate() || c.r[28] == 0) c.cr[2] = 1;
}

//the lighting root (806EB694's object): its new lighting on with a multiplier of 16, once its
//two -0.5 words show it is the one we know
const uint32_t kLightingRoot = 0x806EB694, kMinusHalf = 0xBF000000, kSixteen = 0x41800000;
void Lighting(PPCContext&)
{
	if (!Estate()) return;
	const uint32_t root = ld32(kLightingRoot);
	if (!guest_ptr(root) || ld32(root + 0x624) != kMinusHalf || ld32(root + 0x628) != kMinusHalf) return;
	st32(root + 0x620, 1);
	st32(root + 0x640, kSixteen);
}

void MarkersAndLighting(PPCContext& c);

//ge_loadout_give: both picked weapons become the melee (02001E4D) with no ammo
const uint32_t kMelee = 0x02001E4D, kHat = 0x02000915;
void Melee(PPCContext& c)
{
	if (!Estate()) return;
	c.r[4] = kMelee;
	c.r[8] = 0;
}

//no throwables (their count, r5, after li r5, 2)
void NoThrowables(PPCContext& c)
{
	if (Estate()) c.r[5] = 0;
}

//the three gadget slots (r4, r30, r31) empty
void NoGadgets(PPCContext& c)
{
	if (!Estate()) return;
	c.r[4] = 0;
	c.r[30] = 0;
	c.r[31] = 0;
}

//every player is Oddjob for the hat (the bne at 800C29A8 not taken), and gets one, not three
void OddjobAll(PPCContext& c)
{
	if (Estate()) c.cr[2] = 1;
}
void OneHat(PPCContext& c)
{
	if (!Estate() || c.r[4] != kHat) return;
	c.r[5] = 1;
	c.r[6] = 1;
}

//the players' ambient colour (the word at +0xA8 going to the FIFO): Estate's dark one lighter,
//on any map (a joined game doesn't know the host's map)
const uint32_t kDarkAmbient = 0x0A0A0AFF, kAmbient = 0x9A8868FF;
void Ambient(PPCContext& c)
{
	if (c.r[0] == kDarkAmbient) c.r[0] = kAmbient;
}

//the map a host sent, stored into G_NextLevel: a Japanese host's Estate is ours
void JapaneseHost(PPCContext& c)
{
	if (c.r[0] == kDonorEstate) c.r[0] = kEstate;
}

struct Range { uint32_t from, to; };
struct Site { uint32_t at; PPCFunc fn; };
struct Part
{
	const char* name;
	uint32_t hook, hookWord; //the patch's branch to its cave
	Range caves[2];
	uint32_t hash; //FNV-1a of the caves' words, big-endian
	Site sites[2];
};

//the name's cave holds its UTF-16BE text at 80005634, given for the hash 43FFFF03 (the vote's
//row for it, 80583910, is data: the patch's write is made, net.cpp)
const uint32_t kNameHash = 0x43FFFF03, kNameText = 0x80005634;
const char kName[] = "Mr. White's Estate";

const Part kParts[]{
	{ "Conflict roster", 0x8023CF5C, 0x4BDC8858, { { 0x800057B4, 0x80005838 } }, 0xAAC2E0E6, { { 0x8023CF5C, Roster } } },
	{ "name", 0x800DDFC8, 0x4BF27628, { { 0x800055F0, 0x8000565C } }, 0xF1DEC945, {} }, //net_text
	{ "spawn check", 0x8001EDB4, 0x4BFE6574, { { 0x80005328, 0x80005354 } }, 0x42694541, { { 0x8001EDB4, SpawnCheck } } },
	{ "world markers", 0x80170070, 0x4BE95644, { { 0x800056B4, 0x800056E8 } }, 0x0FC3986E, { { 0x80170074, MarkersAndLighting } } },
	{ "radar markers 1", 0x8019F3B8, 0x4BE66330, { { 0x800056E8, 0x8000571C } }, 0x18729FAE, { { 0x8019F3BC, Markers } } },
	{ "radar markers 2", 0x8019F530, 0x4BE661EC, { { 0x8000571C, 0x80005750 } }, 0xCA75F67B, { { 0x8019F534, Markers } } },
	{ "null guard", 0x8000F9A4, 0x4BFF59B0, { { 0x80005354, 0x80005380 } }, 0x97187C9E, { { 0x8000F9A4, NullGuard } } },
	{ "lighting", 0x80170074, 0x4BE9547C, { { 0x800054F0, 0x80005564 } }, 0x9AD8F1CC, { { 0x80170074, MarkersAndLighting } } },
	{ "melee 1", 0x800C2924, 0x4BF41A8C, { { 0x800043B0, 0x800043D8 } }, 0xEB3FCEFB, { { 0x800C2924, Melee } } },
	{ "melee 2", 0x800C2964, 0x4BF41A74, { { 0x800043D8, 0x80004400 } }, 0xB33F76D3, { { 0x800C2964, Melee } } },
	{ "no throwables", 0x800C29F4, 0x4BF42A4C, { { 0x80005440, 0x80005460 } }, 0x877BCF98, { { 0x800C29F8, NoThrowables } } },
	{ "no gadgets", 0x8013A13C, 0x4BECB2E0, { { 0x8000541C, 0x80005440 } }, 0x70C98BEC, { { 0x8013A13C, NoGadgets } } },
	{ "one hat", 0x800C29A8, 0x4BF42A48, { { 0x800053F0, 0x8000541C }, { 0x800059B4, 0x800059D8 } }, 0xD79D2900, { { 0x800C29A8, OddjobAll }, { 0x800C29C0, OneHat } } },
	{ "ambient", 0x804CA80C, 0x4BB3B5F4, { { 0x80005E00, 0x80005E24 } }, 0x7C885AEB, { { 0x804CA810, Ambient } } },
	{ "Japanese host", 0x8000E09C, 0x4BFF73C4, { { 0x80005460, 0x80005480 } }, 0x56B302E7, { { 0x8000E09C, JapaneseHost } } },
};
const size_t kRosterIndex = 0, kNameIndex = 1, kWorldMarkersIndex = 3, kLightingIndex = 7;

bool g_on[std::size(kParts)];

//the floating markers' cave goes on to the lighting's branch: one site, both
void MarkersAndLighting(PPCContext& c)
{
	if (g_on[kWorldMarkersIndex]) Markers(c);
	if (g_on[kLightingIndex]) Lighting(c);
}

bool InCaves(const Part& p, uint32_t at)
{
	for (const Range& r : p.caves)
		if (at >= r.from && at < r.to) return true;
	return false;
}

} //namespace

void estate_from_patch(const std::vector<std::pair<uint32_t, uint32_t>>& pokes, PatchState state)
{
	std::string on, off;
	for (size_t i = 0; i < std::size(kParts); ++i)
	{
		const Part& p = kParts[i];
		//the last poke of an address counts, as in memory
		bool hooked = false;
		uint32_t hash = 0x811C9DC5, missing = 0;
		for (const Range& r : p.caves)
			for (uint32_t at = r.from; at < r.to; at += 4)
			{
				bool found = false;
				uint32_t word = 0;
				for (const auto& [where, w] : pokes)
					if (where == at) { found = true; word = w; }
				if (!found) ++missing;
				for (int k = 24; k >= 0; k -= 8) hash = (hash ^ (word >> k & 0xFF)) * 0x01000193u;
			}
		for (const auto& [where, word] : pokes)
			if (where == p.hook) hooked = word == p.hookWord;
		const bool any = hooked || missing == 0;
		g_on[i] = state == PatchState::On || (state == PatchState::Words && hooked && missing == 0 && hash == p.hash);
		if (g_on[i]) on += std::string(on.empty() ? "" : ", ") + p.name;
		else if (any && state == PatchState::Words) off += std::string(off.empty() ? "" : ", ") + p.name;
	}
	//its name's text, when this patch file didn't bring it: ours where nothing is, else the vote's row has the donor's
	if (state == PatchState::On && ld32(kNameText) == 0)
		for (uint32_t i = 0; i < sizeof kName; ++i) st16(kNameText + i * 2, (uint8_t)kName[i]);
	for (const Part& p : kParts)
		for (const Site& s : p.sites)
			if (s.fn) ppc_site(s.at, nullptr);
	for (size_t i = 0; i < std::size(kParts); ++i)
		for (const Site& s : kParts[i].sites)
			if (s.fn && g_on[i] && !ppc_site(s.at, s.fn)) rt_log("goldeneye: Mr. White's Estate: no site at %08X in this build", s.at);
	if (!on.empty()) rt_log("goldeneye: the server's live patch has Mr. White's Estate: %s done here", on.c_str());
	if (!off.empty()) rt_log("goldeneye: Mr. White's Estate parts not as we know them, left out: %s", off.c_str());
}

bool estate_poke(uint32_t at)
{
	for (size_t i = 0; i < std::size(kParts); ++i)
		if (g_on[i] && (at == kParts[i].hook || InCaves(kParts[i], at))) return true;
	return false;
}

uint32_t estate_conflict_row(uint32_t& text)
{
	if (!g_on[kRosterIndex]) return 0;
	text = kNameHash;
	return kEstate;
}

uint32_t estate_text(uint32_t hash)
{
	return g_on[kNameIndex] && hash == kNameHash ? kNameText : 0;
}

} //namespace ge
