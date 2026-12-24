//Outpost's Team Conflict spawns: a server's live patch (tools/port_outpost_tc_spawns.py) that
//keeps 24 of Outpost's teleporters and moves and turns some of them as the level loads. the
//level's loader walks its records (r16, the type loaded into r3 at 8001ED0C): the patch counts the
//multiplayer spawns (1F000098 at +0x60) from 1, takes the ones it doesn't keep out (r3 0, so the
//loader's spawn check fails) and gives the first 17 their new place and angle from a table of
//records at 800051B4. its two branches go into caves in the .init's zeros, never read again here:
//each is a site doing what its cave does. the cave's code must be the patch's as we know it (a
//hash), its table and records are data, written where the patch puts them and read from there
#include "ge.h"
#include <iterator>
#include <utility>
#include <vector>

namespace ge {

namespace
{

const uint32_t kMapId = 0x805C95B4, kOutpost = 0x01A0007C; //the patch's own guard
const uint32_t kMultiplayerSpawn = 0x1F000098;
const uint32_t kCounter = 0x800051F8; //its count of the spawns met so far, kept where its caves keep it
const uint32_t kTable = 0x800051B4, kTableSize = 17; //a record's address for each of the first 17, 0 to leave it
const uint32_t kRecordSize = 0x14; //flags, then x, y, z and the angle, each with its flag (1, 2, 4, 8)

struct Range { uint32_t from, to; };
const uint32_t kResetHook = 0x8001ED04, kResetHookWord = 0x4BFE5780; //li r30, 0 before the records' loop
const uint32_t kFilterHook = 0x8001ED0C, kFilterHookWord = 0x4BFE5798; //lwz r3, 0x5C(r16): a record's type
const Range kCode[]{ { 0x80004484, 0x80004570 }, { 0x800045CC, 0x80004630 } };
const uint32_t kCodeHash = 0xFAC041E9; //FNV-1a of those words, big-endian
const Range kZeros{ 0x80004000, 0x80006000 }; //where its caves and data go
const uint32_t kKept[]{ 20, 21, 22, 27, 47, 49, 50 }; //past the table's 17, the ones its code keeps

bool g_on = false;
std::vector<Range> g_data; //the table and the records it points to: the patch's writes there are made

bool OnOutpost() { return ld32(kMapId) == kOutpost; }

//the records' loop starts (after li r30, 0): the count starts over
void Reset(PPCContext&)
{
	st32(kCounter, 0);
}

//a record's type in r3 (after its lwz)
void Filter(PPCContext& c)
{
	const uint32_t record = c.r[16];
	if (!OnOutpost() || c.r[3] == 0 || ld32(record + 0x60) != kMultiplayerSpawn) return;
	const uint32_t n = ld32(kCounter) + 1;
	st32(kCounter, n);
	if (n <= kTableSize)
	{
		const uint32_t entry = ld32(kTable + (n - 1) * 4);
		if (entry == 0) return;
		const uint32_t flags = ld32(entry);
		const uint32_t fields[]{ 0x10, 0x14, 0x18, 0x24 }; //x, y, z, the angle
		for (int i = 0; i < 4; ++i)
			if (flags & 1u << i) st32(record + fields[i], ld32(entry + 4 + i * 4));
		return;
	}
	for (uint32_t k : kKept)
		if (n == k) return;
	c.r[3] = 0;
}

bool In(const Range& r, uint32_t at) { return at >= r.from && at < r.to; }

} //namespace

void outpost_from_patch(const std::vector<std::pair<uint32_t, uint32_t>>& pokes, PatchState state)
{
	//the last poke of an address counts, as in memory
	auto word = [&](uint32_t at, bool& found)
	{
		uint32_t w = 0;
		found = false;
		for (const auto& [where, v] : pokes)
			if (where == at) { found = true; w = v; }
		return w;
	};
	bool found = false;
	const bool reset = word(kResetHook, found) == kResetHookWord && found;
	const bool hooked = reset && word(kFilterHook, found) == kFilterHookWord && found;
	bool any = hooked;
	uint32_t hash = 0x811C9DC5, missing = 0;
	for (const Range& r : kCode)
		for (uint32_t at = r.from; at < r.to; at += 4)
		{
			const uint32_t w = word(at, found);
			if (found) any = true;
			else ++missing;
			for (int k = 24; k >= 0; k -= 8) hash = (hash ^ (w >> k & 0xFF)) * 0x01000193u;
		}
	const bool was = g_on;
	g_on = state == PatchState::Words && hooked && missing == 0 && hash == kCodeHash;
	g_data.clear();
	if (state == PatchState::On)
	{
		//the manifest says it's the one we know: its table has to be where we read it, in these pokes
		//or in memory from the ones before
		bool table = false;
		for (uint32_t i = 0; i < kTableSize && !table; ++i)
		{
			const uint32_t poked = word(kTable + i * 4, found);
			table = (found ? poked : ld32(kTable + i * 4)) != 0;
		}
		g_on = table;
		if (!table) rt_log("goldeneye: Outpost's Team Conflict spawns are in the server's manifest, but not their table at %08X: left out", kTable);
	}
	if (g_on)
	{
		g_data.push_back({ kTable, kTable + kTableSize * 4 });
		for (uint32_t i = 0; i < kTableSize; ++i)
		{
			uint32_t entry = word(kTable + i * 4, found);
			if (!found) entry = ld32(kTable + i * 4);
			if (entry >= kZeros.from && entry + kRecordSize <= kZeros.to) g_data.push_back({ entry, entry + kRecordSize });
			else if (entry) rt_log("goldeneye: Outpost's Team Conflict spawns: record %u at %08X is outside the .init's zeros, left as it is", i + 1, entry);
		}
	}
	ppc_site(kResetHook + 4, nullptr);
	ppc_site(kFilterHook + 4, nullptr);
	if (g_on && !(ppc_site(kResetHook + 4, Reset) && ppc_site(kFilterHook + 4, Filter)))
	{
		rt_log("goldeneye: Outpost's Team Conflict spawns: no sites at %08X/%08X in this build", kResetHook + 4, kFilterHook + 4);
		ppc_site(kResetHook + 4, nullptr);
		ppc_site(kFilterHook + 4, nullptr);
		g_on = false;
	}
	if (g_on && !was) rt_log("goldeneye: the server's live patch has Outpost's Team Conflict spawns: done here");
	else if (!g_on && any && state == PatchState::Words) rt_log("goldeneye: Outpost's Team Conflict spawns not as we know them (hash %08X, %u words missing), left out", hash, missing);
}

bool outpost_poke(uint32_t at)
{
	if (!g_on) return false;
	if (at == kResetHook || at == kFilterHook || at == kCounter) return true;
	for (const Range& r : kCode)
		if (In(r, at)) return true;
	for (const Range& r : g_data)
		if (In(r, at)) return true;
	return false;
}

bool outpost_data(uint32_t at)
{
	if (!g_on) return false;
	for (const Range& r : g_data)
		if (In(r, at)) return true;
	return false;
}

} //namespace ge
