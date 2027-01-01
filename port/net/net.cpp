//online: the hosts file for the game's servers, the server's live patch, how far
//up and down a player's pitch goes to the others, the time a player's step is sent with, the tick
#include "ge.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace ge {

//after connecting the game gets Patch<name>.bin from the publisher's files and gives it to
//_APPLYING_PATCH_ (800104F0, from ApplyPatch_Wrapper 8021E790): it copies 0x4000 bytes of it to
//805C98C8 and, when the patch's game version is the word at 806EB6C0 (0 on a retail disc), writes
//each (address, word) pair into memory and flushes it from the instruction cache
//here the game's code is recompiled and never read again, so a write into code would do nothing
//(or half a patch would arrive), and the heap isn't laid out the way a console's is. so:
//- writes into the dol's data and bss are made, the same as on a console
//- writes into code are made only for a patch we know, done our own way instead
//  (client-owned players, owned.cpp, by its write of li r3, 0x58 at 801C50F8, or 0x68 for its
//  second version with the sprint and falls; the third, the movement state its own, is the second's
//  with li r8, 0x31E in its cave: WANIM's mask of the states a joined console keeps)
//- so is the welcome message (a GameText hash that becomes a bare "%s" for the server's popup)
//- and Mr. White's Estate in Conflict (estate.cpp), and Outpost's Team Conflict spawns (outpost.cpp)
//- and online characters (character.cpp, charsel/build.py): the Character row it writes into the
//  online menu's rows is data and made, its code is known by its cave's first word and its hooks
//- a write of the word the code already has changes nothing (a patch's undoing of an older one)
//- the rest (unknown code, the heap, anywhere else) is left out and logged
//which of those parts are in it the server says itself, in patch_manifest.json (manifest.cpp), asked
//for once the last of the patch's files is here. until it comes, and from a server without one, they're
//known by their words
//GE_PATCH_GAME_VERSION=hex takes patches of that game version (the local server's TEST ones),
//GE_PATCH_FILE=a .bin is applied in place of what the server sent (its manifest isn't asked for then)
namespace
{

const uint32_t kPatchGameVersion = 0x0, kPatchVersion = 0x4, kPatchPokes = 0x8, kPatchPokeData = 0xC;
const uint32_t kPatchSize = 0x4000; //what the game copies of it
const uint32_t kPatchCopy = 0x805C98C8, kExpectedGameVersion = 0x806EB6C0;
const uint32_t kMaxPokesLogged = 16;
#ifdef GE_ROOT
const char* const kPatchSaved = GE_ROOT "/build/live-patch.bin";
#else
const char* const kPatchSaved = "live-patch.bin";
#endif

struct Range { uint32_t from, to; };
const Range kDolCode[]{ { 0x80004000, 0x80006740 }, { 0x80006800, 0x8053AC80 } };
const Range kDolData[]{ { 0x80006740, 0x80006800 }, { 0x8053AC80, 0x806F3878 } }; //data, then bss with the small data in it

//client-owned players: the code it writes, done by owned.cpp here
const uint32_t kOwnedMark = 0x801C50F8, kOwnedMarkWord = 0x38600058, kOwnedMarkWord2 = 0x38600068;
const uint32_t kOwnedStatesWord = 0x3900031E; //li r8, 0x31E: the third version's (owned/build.py WANIM)
const Range kOwnedCaves[]{ { 0x801BD470, 0x801BE554 }, { 0x80492340, 0x80494AA8 } }; //the network-debug renderer, then (from v2.2) an unused log family
//online characters: 'CHR1' first in its cave (the network-debug renderer, as client-owned players'
//first versions had it), and a branch into the cave at each of its hooks
const Range kCharacterCave{ 0x801BD470, 0x801BE554 };
const uint32_t kCharacterMagic = 0x43485231, kCharacterRendererCall = 0x801BCBA8, kNop = 0x60000000;
const uint32_t kCharacterHooks[]{ 0x8022DAE0, 0x8022D000, 0x801E4880, 0x801E4790, 0x801DF390, 0x801DF400, 0x80126F94, 0x80127AA8, 0x8000E2E0, 0x8012FA0C };
const uint32_t kOwnedHooks[]{ 0x801C50F8, 0x801C5150, 0x801BCBA8, 0x801D17B4, 0x801D1C34, 0x801D1FD8, 0x80129AC4, 0x8012AE20, 0x8012AEA8, 0x8012AEB8, 0x8012B9F8, 0x801215D8, 0x8012B004, 0x8012B720 };

//the welcome message: a cave in the .init's zeros at 80006000 and a branch to it from
//GetTextMsg_MENU_Text's first word (800DDFC0). for the hash 43001331 the cave answers with its own
//UTF-16BE "%s" (at 80006020: the text, the hash, flags 0, 1) so the server's text is the whole
//popup, any other hash goes on to the game's. here the cave's words are poked (the text is read
//from there) and TextMsg (input/prompts.cpp) answers in its place
const uint32_t kWelcomeHook = 0x800DDFC0, kWelcomeHookWord = 0x4BF28040; //b 0x80006000
const uint32_t kWelcomeCave = 0x80006000, kWelcomeTemplate = 0x80006020, kWelcomeHash = 0x43001331;
const uint32_t kWelcomeCaveWords[]{ 0x7D6802A6, 0x2C040000, 0x41820040, 0x3C004300, 0x60001331, 0x7C030000, 0x40820030, 0x4800000D,
	0x00250073, 0x00000000, 0x7CA802A6, 0x90A40000, 0x90640004, 0x38000000, 0x90040008, 0x38600001, 0x7D6803A6, 0x4E800020,
	0x9421FFF0, 0x480D7F78 };
const uint32_t kWelcomeCaveEnd = kWelcomeCave + sizeof kWelcomeCaveWords;
std::atomic<bool> g_welcome{ false };
const uint32_t kMapsMark = 0x80005778; //custom_maps.part's one write, the checksum of the code a console downloads
std::atomic<bool> g_custom_maps{ false };
//the tick (see below): a server's live patch can set it, 0 when it doesn't
const uint32_t kNetTick = 0x806EFE0C;
std::atomic<float> g_patch_tick{ 0 };
const Range kEstateCaves{ 0x80004000, 0x80006000 }; //its caves, in the .init's zeros
//the lobby's map names, made once from the gamemode pages' rows (mods/modmenu.cpp): a patch's
//rows (Estate's) are in it only when it is made again
const uint32_t kMapNames = 0x805D9628, kMapNamesBuilt = 0x1C;

bool In(uint32_t at, const Range& r) { return at >= r.from && at < r.to; }

template <size_t N>
bool InAny(uint32_t at, const Range (&rs)[N])
{
	for (const Range& r : rs)
		if (In(at, r)) return true;
	return false;
}

//a branch (b or bl) at the address into the range
bool BranchInto(uint32_t at, uint32_t word, const Range& r)
{
	if ((word >> 26) != 18 || (word & 2)) return false;
	int32_t d = (int32_t)(word & 0x3FFFFFC);
	if (d & 0x2000000) d -= 0x4000000;
	return In(at + (uint32_t)d, r);
}

bool CharacterCode(uint32_t at)
{
	if (In(at, kCharacterCave) || at == kCharacterRendererCall) return true;
	return std::find(std::begin(kCharacterHooks), std::end(kCharacterHooks), at) != std::end(kCharacterHooks);
}

bool OwnedCode(uint32_t at)
{
	if (InAny(at, kOwnedCaves)) return true;
	for (uint32_t hook : kOwnedHooks)
		if (at == hook) return true;
	return false;
}

//a patch too big for one file comes in a chain (the server's docs/chunked_live_patch_loader.md):
//behind the writes is a table, "GECH", a byte 1, the file's number from 1, how many there are, a byte
//(1: there's more behind it, for writes into the heap), the crc of all before it with the words
//expected at each address after it. on a console the first file's code asks for the next one,
//Patch<name>_2.bin, and gives each to _APPLYING_PATCH_ once it's checked. here ApplyPatch asks:
//the first is applied by itself (its writes come before the rest on a console too), the others are kept
//until the last is here and then looked at together with it, what a patch is only shows in all of it
//a host that took the first alone read the commands of consoles with client-owned players wrong
//the words expected aren't looked at: the code they're about isn't written here
const uint32_t kChainMark = 0x47454348, kChainWords = 12; //the table's size before the expected words
const uint32_t kNameToken = 0x806EBD48; //what stands for <name>, a pointer to "US0R" (0 before a login)
const uint32_t kChainName = 0x800048DC; //where the console's hook makes its own, "US0R_2"
const uint32_t kConnected = 0x805D95B5, kTaskQueue = 0x805DDA8C, kTaskClass = 0x8057D570, kTaskName = 0x8057B2D0;
const uint32_t kTaskSize = 0x3C, kTaskKind = 0x23, kTaskState = 0x14, kTaskDone = 3;
const uint32_t kAlloc = 0x802A4A90, kCopyString = 0x803748E0, kQueueTask = 0x801FCC60;

using Pokes = std::vector<std::pair<uint32_t, uint32_t>>;
struct Chain
{
	uint32_t version{ 0 }, count{ 0 }, next{ 0 }; //next: the file asked for, 0 when none is
	uint32_t name{ 0 }; //the token's own pointer while ours is in its place
	Pokes pokes; //of the files so far
	size_t first{ 0 }; //how many of them the first file's
};
Chain g_chain;

struct ChainTable { uint32_t index{ 0 }, count{ 0 }; bool whole{ false }; }; //index 0: no chain

ChainTable ReadChainTable()
{
	const uint32_t pokes = ld32(kPatchCopy + kPatchPokes);
	if (pokes > (kPatchSize - kPatchPokeData - kChainWords) / 12) return {};
	const uint32_t at = kPatchCopy + kPatchPokeData + pokes * 8;
	if (ld32(at) != kChainMark || ld8(at + 4) != 1) return {};
	ChainTable t{ ld8(at + 5), ld8(at + 6), false };
	if (t.index < 1 || t.index > t.count) return {};
	uint32_t crc = ~0u;
	const auto add = [&crc](uint32_t from, uint32_t size)
	{
		for (uint32_t i = 0; i < size; ++i)
		{
			crc ^= ld8(from + i);
			for (int bit = 0; bit < 8; ++bit) crc = crc >> 1 ^ (crc & 1 ? 0xEDB88320u : 0);
		}
	};
	add(kPatchCopy, kPatchPokeData + pokes * 8);
	add(at + kChainWords, pokes * 4);
	t.whole = ~crc == ld32(at + 8);
	return t;
}

void ChainNameBack()
{
	if (g_chain.name) st32(kNameToken, g_chain.name);
	g_chain.name = 0;
}

//the same task the game made for the first file, for another one: 0 when it can't be made
uint32_t QueuePatchTask(PPCContext& c)
{
	static const PPCFunc alloc = ppc_lookup(kAlloc), copy = ppc_lookup(kCopyString), queue = ppc_lookup(kQueueTask);
	if (!alloc || !copy || !queue || !ld8(kConnected)) return 0;
	PPCContext call{ c };
	call.r[3] = kTaskSize;
	alloc(call);
	const uint32_t task = call.r[3];
	if (!guest_ptr(task)) return 0;
	for (uint32_t i = 0; i < kTaskSize; i += 4) st32(task + i, 0);
	st32(task, kTaskClass);
	st32(task + 0x8, ~0u);
	st32(task + 0xC, kTaskKind);
	st32(task + 0x18, 0x3D);
	call = c;
	call.r[3] = task + 4;
	call.r[4] = kTaskName;
	copy(call);
	call = c;
	call.r[3] = kTaskQueue;
	call.r[4] = task;
	call.r[5] = ~0u;
	queue(call);
	return task;
}

void AskForNext(PPCContext& c, uint32_t index)
{
	const uint32_t name = ld32(kNameToken);
	if (guest_ptr(name))
	{
		for (uint32_t i = 0; i < 4; ++i) st8(kChainName + i, ld8(name + i));
		char number[8]{};
		std::snprintf(number, sizeof number, "_%u", index);
		for (uint32_t i = 0; i < sizeof number; ++i) st8(kChainName + 4 + i, (uint8_t)number[i]);
		g_chain.name = name;
		st32(kNameToken, kChainName);
		g_chain.next = index;
		if (QueuePatchTask(c)) return;
		ChainNameBack();
		g_chain.next = 0;
	}
	rt_log("goldeneye: the live patch's file %u can't be asked for", index);
}

//the manifest is asked for with that task too, under its own name, and after it the stage edits
//(stageedits.cpp), a piece at a time. the task gives a file that came to _APPLYING_PATCH_, and is just
//done when there's none: seen by its state after its step
const char kManifestName[] = "patch_manifest.json";
const uint32_t kPatchNameSite = 0x8021EE3C; //the task's file name is in r5
const uint32_t kStrictNat = 0x806EBC1C; //ShowNATOnConnect: a finished patch task has a wait after it by this, the patch's own had it
struct FileAsked
{
	uint32_t task{ 0 }; //the task that gets it, 0 when none does
	bool running{ false }; //its step is, now
	std::string name;
	uint32_t piece{ 0 }; //of the stage edits, from 1, 0 for the manifest
};
FileAsked g_asked;
std::vector<uint8_t> g_edits; //their pieces so far
struct ManifestAsked
{
	uint32_t game{ 0 }, version{ 0 }; //the patch's it's about
	Pokes pokes;
};
ManifestAsked g_manifest;
PPCFunc orig_patch_task{ nullptr };

void ManifestFileName(PPCContext& c)
{
	if (!g_asked.running) return;
	for (uint32_t i = 0; i <= g_asked.name.size(); ++i) st8(kChainName + i, (uint8_t)g_asked.name.c_str()[i]);
	c.r[5] = kChainName;
}

bool AskForFile(PPCContext& c, const std::string& name, uint32_t piece)
{
	g_asked = {};
	if (!orig_patch_task) return false;
	g_asked.task = QueuePatchTask(c);
	g_asked.name = name;
	g_asked.piece = piece;
	if (!g_asked.task) rt_log("goldeneye: the server's %s can't be asked for", name.c_str());
	return g_asked.task != 0;
}

//"StageEditsUS0R_1.bin", then "StageEditsUS0R_2.bin"
void AskForEdits(PPCContext& c, uint32_t piece)
{
	const uint32_t token = ld32(kNameToken);
	std::string name = "StageEdits";
	for (uint32_t i = 0; i < 4 && guest_ptr(token); ++i) name += (char)ld8(token + i);
	if (piece == 1) g_edits.clear();
	if (!AskForFile(c, name + "_" + std::to_string(piece) + ".bin", piece)) stage_edits_forget();
}

//(a piece of them, kPatchSize bytes)
void EditsCame(PPCContext& c, uint32_t file)
{
	const uint32_t piece = std::exchange(g_asked, {}).piece;
	for (uint32_t i = 0; i < kPatchSize; ++i) g_edits.push_back(ld8(file + i));
	const uint32_t size = stage_edits_size(g_edits);
	if (size > g_edits.size())
	{
		AskForEdits(c, piece + 1);
		return;
	}
	stage_edits_forget();
	stage_edits_take(g_edits);
	g_edits.clear();
}

void PatchTask(PPCContext& c)
{
	const uint32_t task = c.r[3];
	if (!g_asked.task || task != g_asked.task)
	{
		orig_patch_task(c);
		return;
	}
	const uint32_t nat = ld32(kStrictNat);
	st32(kStrictNat, 0);
	g_asked.running = true;
	orig_patch_task(c);
	g_asked.running = false;
	st32(kStrictNat, nat);
	if (g_asked.task != task || ld32(task + kTaskState) != kTaskDone) return;
	const uint32_t piece = std::exchange(g_asked, {}).piece;
	if (piece == 0)
	{
		rt_log("goldeneye: the server has no patch manifest: the live patch's parts are known by their words");
		g_manifest = {};
		AskForEdits(c, 1);
		return;
	}
	rt_log("goldeneye: the server has no stage edits%s", piece > 1 ? " but their first part: left out" : "");
	stage_edits_forget();
}

void ApplyPokes(const Pokes& all, size_t done, uint32_t game, uint32_t version, const PatchFeatures& features);

void AskForManifest(PPCContext& c, const Pokes& all, uint32_t game, uint32_t version)
{
	g_manifest = {};
	if (std::getenv("GE_PATCH_FILE") || !AskForFile(c, kManifestName, 0))
	{
		AskForEdits(c, 1);
		return;
	}
	g_manifest.game = game;
	g_manifest.version = version;
	g_manifest.pokes = all;
}

//(the manifest's bytes, kPatchSize of them, zeros behind it)
void ManifestCame(uint32_t file)
{
	const ManifestAsked asked = std::exchange(g_manifest, {});
	std::string json;
	for (uint32_t i = 0; i < kPatchSize; ++i)
	{
		const char ch = (char)ld8(file + i);
		if (!ch) break;
		json += ch;
	}
	PatchManifest manifest;
	std::string why;
	if (read_patch_manifest(json, manifest, why) && manifest.gameVersion != asked.game) why = "it's for another game version";
	if (!why.empty())
	{
		rt_log("goldeneye: the server's patch manifest isn't gone by, %s: the live patch's parts are known by their words", why.c_str());
		return;
	}
	const PatchFeatures features = patch_features(manifest);
	const auto list = [](const std::string& names) { return names.empty() ? "none" : names.c_str(); };
	rt_log("goldeneye: the server's patch manifest, %u parts: %s done here; %s of a revision we don't know (by their words); %s not done here", (unsigned)manifest.modules.size(), list(features.known), list(features.changed), list(features.others));
	ApplyPokes(asked.pokes, asked.pokes.size(), asked.game, asked.version, features);
}

//(the patch file's data)
void ApplyPatch(PPCContext& c)
{
	const uint32_t patch = c.r[3];
	if (g_asked.running && guest_ptr(patch))
	{
		if (g_asked.piece)
		{
			EditsCame(c, patch);
			return;
		}
		g_asked = {};
		ManifestCame(patch);
		AskForEdits(c, 1);
		return;
	}
	if (guest_ptr(patch) && ld8(patch) == '{')
	{
		rt_log("goldeneye: a patch manifest nobody waits for any more is left out");
		return;
	}
	g_manifest = {}; //a patch anew: one still asked for was about the last
	g_asked = {};
	if (!guest_ptr(patch))
	{
		rt_log("goldeneye: a live patch at %08X is not applied", patch);
		return;
	}
	for (uint32_t i = 0; i < kPatchSize; i += 4) st32(kPatchCopy + i, ld32(patch + i));
	if (FILE* f = std::fopen(kPatchSaved, "wb")) //the server's, as it came, to look at
	{
		uint8_t bytes[kPatchSize];
		for (uint32_t i = 0; i < kPatchSize; ++i) bytes[i] = ld8(kPatchCopy + i);
		std::fwrite(bytes, 1, kPatchSize, f);
		std::fclose(f);
	}
	if (const char* path = std::getenv("GE_PATCH_FILE")) //for tests: this one in place of the server's
		if (FILE* f = std::fopen(path, "rb"))
		{
			uint8_t bytes[kPatchSize]{};
			const size_t got = std::fread(bytes, 1, kPatchSize, f);
			std::fclose(f);
			for (uint32_t i = 0; i < kPatchSize; ++i) st8(kPatchCopy + i, i < got ? bytes[i] : 0);
			rt_log("goldeneye: the live patch is %s, not the server's", path);
		}
	ChainNameBack();
	const ChainTable table = ReadChainTable();
	const uint32_t asked = std::exchange(g_chain.next, 0);
	const uint32_t game = ld32(kPatchCopy + kPatchGameVersion), version = ld32(kPatchCopy + kPatchVersion);
	uint32_t expected = ld32(kExpectedGameVersion);
	if (const char* e = std::getenv("GE_PATCH_GAME_VERSION")) expected = (uint32_t)std::strtoul(e, nullptr, 16);
	if (game != expected)
	{
		rt_log("goldeneye: the server's live patch is for game version %08X, not %08X: left out (as a console does)", game, expected);
		owned_from_patch(0);
		character_from_patch(false);
		estate_from_patch({}, PatchState::Off);
		outpost_from_patch({}, PatchState::Off);
		stage_edits_forget();
		g_welcome = false;
		g_custom_maps = false;
		g_patch_tick = 0;
		g_chain = {};
		return;
	}
	Pokes all;
	for (uint32_t i = 0, n = std::min(ld32(kPatchCopy + kPatchPokes), (kPatchSize - kPatchPokeData) / 8); i < n; ++i)
		all.emplace_back(ld32(kPatchCopy + kPatchPokeData + i * 8), ld32(kPatchCopy + kPatchPokeData + i * 8 + 4));
	size_t done = 0; //the first file's writes, made when it came: what they're to may have changed since
	if (table.index > 1 || (asked && !table.index))
	{
		if (table.index != asked || !table.whole || version != g_chain.version || table.count != g_chain.count)
		{
			rt_log("goldeneye: the live patch's file %u of %u (version %08X, %s) isn't the one asked for (%u of %u, version %08X): the chain ends", table.index, table.count, version,
				table.whole ? "whole" : "not whole", asked, g_chain.count, g_chain.version);
			g_chain = {};
			return;
		}
		rt_log("goldeneye: the live patch's file %u of %u: %u pokes", table.index, table.count, (unsigned)all.size());
		g_chain.pokes.insert(g_chain.pokes.end(), all.begin(), all.end());
		if (table.index < table.count)
		{
			AskForNext(c, table.index + 1);
			return;
		}
		all.swap(g_chain.pokes);
		done = g_chain.first;
		g_chain = {};
	}
	else if (table.index == 1 && table.count > 1)
	{
		rt_log("goldeneye: the server's live patch is %u files", table.count);
		g_chain = {};
		g_chain.version = version;
		g_chain.count = table.count;
		g_chain.pokes = all;
		g_chain.first = all.size();
	}
	ApplyPokes(all, done, game, version, {});
	if (g_chain.count) AskForNext(c, 2);
	else AskForManifest(c, all, game, version);
}

//the patch's writes, the first of them made before (done): into data they're made, the parts we do our
//own way are turned on or off, by the manifest or by their words
void ApplyPokes(const Pokes& all, size_t done, uint32_t game, uint32_t version, const PatchFeatures& features)
{
	const uint32_t pokes = (uint32_t)all.size();
	int owned = 0;
	bool ownStates = false;
	for (uint32_t i = 0; i < pokes; ++i)
	{
		const auto [at, word] = all[i];
		if (at == kOwnedMark && word == kOwnedMarkWord) owned = 1;
		else if (at == kOwnedMark && word == kOwnedMarkWord2) owned = 2;
		else if (word == kOwnedStatesWord && InAny(at, kOwnedCaves)) ownStates = true;
	}
	if (owned == 2 && ownStates) owned = 3;
	if (features.owned != PatchState::Words) owned = features.owned == PatchState::On ? features.ownedVersion : 0;
	//the welcome message: its branch and every word of its cave as we know them
	bool welcomeHook = false;
	uint32_t welcomeWords = 0;
	for (uint32_t i = 0; i < pokes; ++i)
	{
		const auto [at, word] = all[i];
		if (at == kWelcomeHook && word == kWelcomeHookWord) welcomeHook = true;
		else if (at >= kWelcomeCave && at < kWelcomeCaveEnd && !(at & 3) && word == kWelcomeCaveWords[(at - kWelcomeCave) / 4]) welcomeWords |= 1u << ((at - kWelcomeCave) / 4);
	}
	bool welcome = welcomeHook && welcomeWords == (1u << std::size(kWelcomeCaveWords)) - 1;
	if (features.welcome != PatchState::Words) welcome = features.welcome == PatchState::On;
	if (welcome && features.welcome == PatchState::On)
	{
		//its "%s", when this file didn't bring it
		const uint32_t text = kWelcomeCaveWords[(kWelcomeTemplate - kWelcomeCave) / 4], there = ld32(kWelcomeTemplate);
		if (there == 0) st32(kWelcomeTemplate, text);
		else if (there != text) welcome = false;
		if (!welcome) rt_log("goldeneye: the server's welcome message is in its manifest, but %08X isn't its text: left out", kWelcomeTemplate);
	}
	//online characters: its first word and every hook
	bool characters = false;
	uint32_t characterHooks = 0;
	for (uint32_t i = 0; i < pokes; ++i)
	{
		const auto [at, word] = all[i];
		if (at == kCharacterCave.from && word == kCharacterMagic) characters = true;
		for (size_t h = 0; h < std::size(kCharacterHooks); ++h)
			if (at == kCharacterHooks[h] && BranchInto(at, word, kCharacterCave)) characterHooks |= 1u << h;
	}
	characters = characters && characterHooks == (1u << std::size(kCharacterHooks)) - 1;
	if (features.characters != PatchState::Words) characters = features.characters == PatchState::On;
	estate_from_patch(all, features.estate);
	outpost_from_patch(all, features.outpost);
	float tick = 0;
	for (const auto& [at, word] : all)
		if (at == kNetTick) std::memcpy(&tick, &word, 4);
	g_patch_tick = tick > 0.001f && tick <= 1.0f ? tick : 0.0f;
	if (g_patch_tick > 0) rt_log("goldeneye: the server's live patch sets the tick to %.1f a second", 1.0f / g_patch_tick);
	static const bool log = std::getenv("GE_NETLOG") != nullptr;
	uint32_t made = 0, ours = 0, code = 0, elsewhere = 0, logged = 0, shots = 0;
	for (uint32_t i = 0; i < pokes; ++i)
	{
		const auto [at, word] = all[i];
		const char* what;
		if (at & 3) { ++elsewhere; what = "left out (not aligned)"; }
		else if (InAny(at, kDolData)) { if (i >= done) st32(at, word); ++made; what = "made"; }
		else if (hits_poke(at)) { ++ours; ++shots; what = "who shot first, done here (always)"; }
		else if (characters && CharacterCode(at)) { ++ours; what = "online characters, done here"; }
		else if (owned && OwnedCode(at)) { ++ours; what = "client-owned players, done here"; }
		else if (welcome && at == kWelcomeHook) { ++ours; what = "welcome message, done here"; }
		else if (welcome && at >= kWelcomeCave && at < kWelcomeCaveEnd) { st32(at, word); ++ours; what = "welcome message's cave, made"; }
		else if (estate_poke(at))
		{
			if (at >= kEstateCaves.from && at < kEstateCaves.to) st32(at, word); //its name's text is read from there
			++ours;
			what = "Mr. White's Estate, done here";
		}
		else if (outpost_poke(at))
		{
			if (outpost_data(at)) st32(at, word); //its table and records are read from there
			++ours;
			what = "Outpost's Team Conflict spawns, done here";
		}
		else if (InAny(at, kDolCode) && ld32(at) == word) { ++ours; what = "the code's own word, nothing to do"; }
		else if (InAny(at, kDolCode)) { ++code; what = "left out (code)"; }
		else { ++elsewhere; what = "left out (not the dol's)"; }
		if (log || (what[0] == 'l' && logged < kMaxPokesLogged))
		{
			rt_log("goldeneye:   poke %08X with %08X: %s", at, word, what);
			if (what[0] == 'l') ++logged;
		}
	}
	if (made) st8(kMapNames + kMapNamesBuilt, 0);
	owned_from_patch(owned);
	character_from_patch(characters);
	if (welcome != g_welcome) rt_log("goldeneye: the server's welcome message %s (the live patch)", welcome ? "on" : "off");
	g_welcome = welcome;
	bool maps = std::any_of(all.begin(), all.end(), [](const auto& poke) { return poke.first == kMapsMark && poke.second != 0; });
	if (features.maps != PatchState::Words) maps = features.maps == PatchState::On;
	if (g_custom_maps.exchange(maps) != maps) rt_log("goldeneye: the server's custom maps (Find Game > Modded) %s (the live patch)", maps ? "on" : "off");
	rt_log("goldeneye: the server's live patch %08X (game version %08X, %u pokes): %u data writes made, %u done by the port%s%s%s%s, %u into code and %u elsewhere left out",
		version, game, pokes, made, ours, owned ? " (client-owned players)" : "", shots ? " (who shot first)" : "", welcome ? " (welcome message)" : "", characters ? " (online characters)" : "", code, elsewhere);
}

} //namespace

bool net_custom_maps() { return g_custom_maps; }

uint32_t net_text(uint32_t hash)
{
	if (g_welcome && hash == kWelcomeHash) return kWelcomeTemplate;
	return estate_text(hash);
}

//the tick: the host sends the players' state every 806EFE0C seconds (bdServer's period, set from
//it by fn_801B2FE0 at 801B30A4; its timer 803E37F4 adds the frame's time and sends once it's past,
//at most once a frame), and a joined console blends the others to each update over the same
//word (bd_interp_set_time's two calls in fn_801B8B10, a network player is made). the game's 0.1,
//ten a second
//- in a modded game every console is the port: 30 a second (120 was more than the line and the
//  host's frame could keep up with)
//- over the Shared Lobby the server's live patch's, when it sets one, else the game's ten: the Wiis
//  there are hosts too, and a port host sending them 120 a second made them lag hard
//the host can't send more often than it draws, so it's the most frames a second this console
//runs at, when that's less (else its timer falls behind and sends every frame anyway)
//a joined console doesn't go by its own word: it blends over how far apart the host's updates
//really come (measured in ge_player_read), whatever the host's tick is (a Wii's is 0.1)
//GE_NET_TICK=a second sets it (10 the game's)
namespace
{

const float kGameTick = 0.1f, kPortTickRate = 30.0f;
//GE_NET_WII=1 (a test): this console's net code as a Wii's, none of the port's changes to the tick,
//the command time, the commands' rate or the blend (the netlab's stand-in for a console)
bool WiiLike() { static const bool on = std::getenv("GE_NET_WII") != nullptr; return on; }
const float kSpreadsMore = 3.0f; //how many of the spread the blend time has over the gap
const float kUpdateEase = 0.1f, kUpdateLongest = 0.5f; //how much of a gap goes into the measured one, gaps over this are a pause
float g_update_gap = 0; //seconds between the host's updates as measured, 0 before any (the game's thread only)
float g_update_spread = 0; //how far a gap is from that on average: the others are drawn over a few of it more

float NetTick()
{
	static const float asked = [] { const char* e = std::getenv("GE_NET_TICK"); return e ? (float)std::atof(e) : 0.0f; }();
	float rate = asked > 0 ? asked : kPortTickRate;
	if (asked <= 0 && !modded_lobby()) rate = 1.0f / (g_patch_tick > 0 ? g_patch_tick.load() : kGameTick);
	float most = (float)fps_limit();
	if (vsync())
	{
		const float screen = video_refresh_rate();
		if (screen >= kGameFps && screen < most) most = screen;
	}
	return 1.0f / std::clamp(std::min(rate, most), 1.0f, 1000.0f);
}

void UpdateTick()
{
	const float tick = network_game() && !WiiLike() ? NetTick() : kGameTick;
	static float said = 0;
	if (ldf(kNetTick) != tick) stf(kNetTick, tick);
	if (tick != said && std::getenv("GE_TRACE")) rt_log("goldeneye: online: the tick is %.1f a second", 1.0f / tick);
	said = tick;
	if (!network_game()) g_update_gap = g_update_spread = 0;
}

//a player's state came from the host: the gap since the last frame one did
void NoteUpdate()
{
	static uint32_t frame = ~0u;
	static GameClock::time_point last;
	const uint32_t now = ld32(kFrameCount);
	if (now == frame) return;
	const auto t = GameClock::now();
	const float gap = std::chrono::duration<float>(t - last).count();
	if (frame != ~0u && gap > 0 && gap < kUpdateLongest)
	{
		g_update_gap = g_update_gap > 0 ? g_update_gap + (gap - g_update_gap) * kUpdateEase : gap;
		g_update_spread += (std::fabs(gap - g_update_gap) - g_update_spread) * kUpdateEase;
	}
	frame = now;
	last = t;
}

} //namespace

//a player's state goes out in parts (fn_801266A0 gathers them, fn_80126FC0 writes, fn_80128300
//reads, fn_80127A20 puts them into the controller). the pitch is one: bdBitBuffer's ranged
//float from the float at 806EEDB4 to the one at 806EEDB8 in steps of 0.00077, the game's
//45 degrees up and down, 11 bits. the writer keeps a number within the range, so what's past
//45 degrees never arrives: the others see 45, and a joined player's own view is drawn back to
//what the host has (input/look.cpp)
//writer and reader both read the two floats, so with ours in them the pitch goes as far as
//the view does (12 bits then). every player in the game has to do the same: only between
//players who came through the PC Port Only Lobby, whose games have a version of their own
//that this is part of (modmenu.cpp, kPortProtocol). a game over the Shared Lobby stays the game's
const uint32_t kNetPitchMin = 0x806EEDB4, kNetPitchMax = 0x806EEDB8;
const float kGamePitchRange = 0.78539819f, kPortPitchRange = 1.48f;

float net_pitch_range()
{
	return modded_lobby() ? kPortPitchRange : kGamePitchRange;
}

//GE_NETTRACE=1: the thrown things this console has (the list the grenade warning goes through,
//fn_80136BC0: the count at 805D0EA4, the pointers at 805D0EA8; an object's entity at +4 with
//its place at +0xF8), logged as they come and go and four times a second in between, with the
//local player's place and angles. two consoles' logs of one game side by side show what one has
//and the other doesn't
namespace
{

const uint32_t kThrownCount = 0x805D0EA4, kThrownList = 0x805D0EA8;
const uint32_t kThrownState = 0x3C2; //a byte, over 1 once it warns
const uint32_t kEntityPlace = 0xF8, kEntityYaw = 0xDC, kCtrlPitch = 0xC64, kCtrlView = 0x720; //the angle its aim goes by
const uint32_t kTraceEvery = 8, kMaxThrown = 32;

void TraceThrown()
{
	static uint32_t had[kMaxThrown];
	static uint32_t hadCount = 0;
	const uint32_t frame = ld32(kFrameCount);
	uint32_t count = ld32(kThrownCount), list = ld32(kThrownList);
	if (!guest_ptr(list) || count > kMaxThrown) count = 0;
	uint32_t now[kMaxThrown];
	for (uint32_t i = 0; i < count; ++i) now[i] = ld32(list + i * 4);
	bool changed = count != hadCount;
	for (uint32_t i = 0; i < count && !changed; ++i) changed = now[i] != had[i];
	if (changed)
	{
		const uint32_t ctrl = local_controller(), player = guest_ptr(ctrl) ? ld32(ctrl + 4) : 0;
		if (guest_ptr(player))
			rt_log("nettrace: frame %u: %u thrown (was %u); this console's player at %.2f %.2f %.2f, yaw %.3f, pitch %.3f", frame, count, hadCount,
				ldf(player + kEntityPlace), ldf(player + kEntityPlace + 4), ldf(player + kEntityPlace + 8), ldf(player + kEntityYaw), ldf(ctrl + kCtrlPitch));
		else
			rt_log("nettrace: frame %u: %u thrown (was %u)", frame, count, hadCount);
	}
	if (changed || frame % kTraceEvery == 0)
		for (uint32_t i = 0; i < count; ++i)
		{
			const uint32_t entity = guest_ptr(now[i]) ? ld32(now[i] + 4) : 0;
			if (!guest_ptr(entity)) continue;
			rt_log("nettrace: frame %u: thrown %08X (class %08X, state %u) at %.2f %.2f %.2f", frame, now[i], ld32(now[i]), ld8(now[i] + kThrownState),
				ldf(entity + kEntityPlace), ldf(entity + kEntityPlace + 4), ldf(entity + kEntityPlace + 8));
		}
	hadCount = count;
	for (uint32_t i = 0; i < count; ++i) had[i] = now[i];
}

} //namespace

//GE_NETTRACE: where a player's controller is after its update, every time it is updated
void net_trace_controller(uint32_t ctrl, uint32_t player, bool own)
{
	static const bool trace = std::getenv("GE_NETTRACE") != nullptr;
	if (!trace || !network_game()) return;
	//the weapon in the hand: the inventory's item (+0xC4C, 0x10 each) the byte +0xC96 numbers
	const uint32_t items = ld32(ctrl + 0xC4C), held = ld8(ctrl + 0xC96);
	const uint32_t weapon = guest_ptr(items) && held < ld32(ctrl + 0xC48) ? ld32(items + held * 0x10) : 0;
	//the wall clock too, the same for every instance on a machine, so two consoles' logs line up
	const double wall = std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
	rt_log("nettrace: frame %u: %s %08X at %.3f %.3f %.3f, yaw %.5f, pitch %.5f holds %08X view %.2f wall %.4f", ld32(kFrameCount), own ? "own" : "other", ctrl, ldf(player + kEntityPlace),
		ldf(player + kEntityPlace + 4), ldf(player + kEntityPlace + 8), ldf(player + kEntityYaw), ldf(ctrl + kCtrlPitch), weapon, ldf(ctrl + kCtrlView), std::fmod(wall, 100000.0));
}

//the ping, in a game between players who came through the PC Port Only Lobby: a joined console's
//bdClient (the game's own class of it, made by fn_801B4270: the pointer at 805D5474) has its
//connection's statistics from +0x120, filled every frame by fn_801D6840; the float at +0x138
//is the round trip to the host in seconds, the connection's own (fn_803FFDB0, its +0x3C, set
//by bdUnicastConnection::handleSAck, fn_804091C0, whenever a reliable message is acknowledged).
//the game's debug page prints it as "CLIENT ... AverageRTT:%2.2f" (fn_801BEE00)
//the host has no round trip of its own: its scoreboard says "host"
//
//it is shown in the scoreboard, after the name of this console's player. ge_scoreboard_draw
//(8026D9C0: r3 the scoreboard, r5 the controller it is drawn for) writes a row's name from the
//pointer at the scoreboard's +0xC + 4 * the player's slot, and knows this console's row by the
//slot's byte at +0x2C being the controller's network player's (fn_80108C10 gives that one, the
//byte at its +0xC). for the call the pointer is one to the name with the ping behind it, kept
//in a frame under the stack
namespace
{

const uint32_t kNetHost = 0x805D5470, kNetClient = 0x805D5474; //the game's server and client, 0 without
const uint32_t kClientRoundTrip = 0x138;
const float kPingSmooth = 0.1f; //how much of a frame's value goes into the shown one
const uint32_t kNetPlayerOf = 0x80108C10; //(a controller) -> its network player, 0 without
const uint32_t kNetPlayerId = 0xC; //a byte
const uint32_t kBoardNames = 0xC, kBoardIds = 0x2C, kBoardSlots = 8;
const uint32_t kMostName = 32;

enum PingState { kNoPing, kHosting, kJoined };
std::atomic<bool> g_showPing{ true };
PingState g_pingState = kNoPing; //the game's thread only
float g_pingMs = 0;
PPCFunc orig_scoreboard = nullptr, net_player_of = nullptr;

void UpdatePing()
{
	static const bool trace = std::getenv("GE_TRACE") != nullptr;
	static PingState said = kNoPing;
	PingState state = kNoPing;
	if (g_showPing && network_game() && modded_lobby())
	{
		const uint32_t client = ld32(kNetClient);
		if (ld32(kNetHost) != 0) state = kHosting;
		else if (guest_ptr(client))
		{
			const float ms = ldf(client + kClientRoundTrip) * 1000.0f;
			if (ms >= 0 && ms < 10000.0f)
			{
				//the first one as it is, then eased so the number can be read
				g_pingMs = g_pingState == kJoined ? g_pingMs + (ms - g_pingMs) * kPingSmooth : ms;
				state = kJoined;
			}
		}
	}
	g_pingState = state;
	if (trace && state != said)
		rt_log("goldeneye: online: ping in the scoreboard %s", state == kNoPing ? "off" : state == kHosting ? "on, hosting" : "on, joined");
	said = state;
	if (trace && state == kJoined)
	{
		//how often the connection measures: its value's changes between two lines
		static float raw = 0;
		static uint32_t changes = 0;
		const float now = ldf(ld32(kNetClient) + kClientRoundTrip);
		if (now != raw) ++changes;
		raw = now;
		if (ld32(kFrameCount) % 600 == 0)
		{
			rt_log("goldeneye: online: ping %.2f ms shown, the connection's %.3f ms, measured %u times since the last line", g_pingMs, raw * 1000.0f, changes);
			changes = 0;
		}
	}
}

//everyone's ping: the host has a connection a console (the server at 805D5470: its players at
//+0x54, +0x58 of them; a player's +0x38 is its controller and +0x18 points at the pointer to its
//connection, a bdUnicastConnection with the round trip at +0x60, or the host's own loopback
//one), the others only their own to the host. so the host sends them: a player's state goes
//from the host to every console through ge_player_write (80126FC0: r3 the controller, r4 the
//stream) and is read by ge_player_read (80128300, the same), every 0.1 s, and in a modded game
//both go on for a number of 10 bits behind what the game puts there, the player's ping in
//milliseconds. only between consoles that both do it (modmenu.cpp, kPortProtocol)
//a console keeps what it read by controller; a controller's slot in the scoreboard is its +0x998
const uint32_t kHostPlayers = 0x54, kHostPlayerCount = 0x58;
const uint32_t kNetPlayerCtrl = 0x38, kNetPlayerConn = 0x18;
const uint32_t kUnicastConnection = 0x8059917C, kLoopbackConnection = 0x80598784; //their classes
const uint32_t kConnRoundTrip = 0x60;
const uint32_t kStreamWrite = 0x801260B0; //(the stream, a number, the least and the most it can be, 1): bdBitBuffer::writeRangedUInt32
const uint32_t kStreamRead = 0x801263B0; //(the stream, where to, the least, the most, 1)
const uint32_t kPingMost = 1021, kPingHost = 1022, kPingNone = 1023; //the numbers sent, 0 to 1023
const uint32_t kCtrlSlot = 0x998; //the player's slot in the scoreboard, sent with its name (fn_801266A0)
const uint32_t kPingKept = 1200; //frames a controller's ping is kept without news of it
PPCFunc orig_player_write = nullptr, orig_player_read = nullptr, stream_write = nullptr, stream_read = nullptr;

struct PlayerPing { uint32_t ctrl; uint32_t ms; uint32_t frame; };
PlayerPing g_pings[16];

void KeepPing(uint32_t ctrl, uint32_t ms)
{
	//the controller's own place, else the one longest without news
	PlayerPing* pKept = &g_pings[0];
	for (PlayerPing& p : g_pings)
	{
		if (p.ctrl == ctrl) { pKept = &p; break; }
		if (p.frame < pKept->frame) pKept = &p;
	}
	*pKept = { ctrl, ms, ld32(kFrameCount) };
}

//the ping of the player in this slot of the scoreboard, kPingNone when nothing is known
uint32_t PingOfSlot(uint32_t slot)
{
	const uint32_t frame = ld32(kFrameCount);
	for (const PlayerPing& p : g_pings)
		if (p.ctrl != 0 && frame - p.frame < kPingKept && guest_ptr(p.ctrl) && guest_ptr(ld32(p.ctrl + 4)) && ld32(p.ctrl + kCtrlSlot) == slot) return p.ms;
	return kPingNone;
}

//on the host: the round trip of the controller's console
uint32_t HostPingOf(uint32_t ctrl)
{
	const uint32_t host = ld32(kNetHost);
	if (!guest_ptr(host)) return kPingNone;
	const uint32_t players = ld32(host + kHostPlayers), count = ld32(host + kHostPlayerCount);
	if (!guest_ptr(players) || count > 64) return kPingNone;
	for (uint32_t i = 0; i < count; ++i)
	{
		const uint32_t player = ld32(players + i * 4);
		if (!guest_ptr(player) || ld32(player + kNetPlayerCtrl) != ctrl) continue;
		const uint32_t held = ld32(player + kNetPlayerConn), conn = guest_ptr(held) ? ld32(held) : 0;
		if (!guest_ptr(conn)) return kPingNone;
		if (ld32(conn) == kLoopbackConnection) return kPingHost;
		if (ld32(conn) != kUnicastConnection) return kPingNone;
		const float ms = ldf(conn + kConnRoundTrip) * 1000.0f;
		return ms >= 0 ? std::min((uint32_t)std::lround(ms), kPingMost) : kPingNone;
	}
	return kPingNone;
}

} //namespace

uint32_t net_host_ping_ms(uint32_t ctrl)
{
	const uint32_t ms = HostPingOf(ctrl);
	return ms == kPingHost ? 0 : ms == kPingNone ? ~0u : ms;
}

namespace
{

//(r3 the controller, r4 the stream, r5 the state). bunnyhopping's after the ping (bunnyhop.cpp), then the skin (character.cpp)
void PlayerWrite(PPCContext& c)
{
	//GE_DEV_GATHER=from-to (frames): while hosting, every other player is put 3 m in front of ours. dev builds
	//only, it would be a cheat in one for others
#ifdef GE_DEV
	static const char* gather{ std::getenv("GE_DEV_GATHER") };
#else
	static const char* const gather{ nullptr };
#endif
	if (gather && ld32(kNetHost) && guest_ptr(c.r[3]) && c.r[3] != local_controller() && guest_ptr(local_controller()))
	{
		uint32_t from{ 0 }, to{ 0 };
		std::sscanf(gather, "%u-%u", &from, &to);
		const uint32_t now{ ld32(kFrameCount) }, me{ ld32(local_controller() + 4) }, it{ ld32(c.r[3] + 4) };
		if (now >= from && now < to && guest_ptr(me) && guest_ptr(it))
		{
			const float yaw{ ldf(me + 0xDC) };
			stf(it + 0xF8, ldf(me + 0xF8) + 3.0f * std::sin(yaw));
			stf(it + 0xFC, ldf(me + 0xFC));
			stf(it + 0x100, ldf(me + 0x100) + 3.0f * std::cos(yaw));
			st8(it + 0x8E, 0);
		}
	}
	const uint32_t ctrl = c.r[3], stream = c.r[4];
	hits_player_written(ctrl);
	orig_player_write(c);
	if (!modded_lobby())
	{
		if (character_patch()) character_write(c, ctrl, stream); //the server's live patch's, alone
		return;
	}
	const uint32_t ms = HostPingOf(ctrl);
	if (ms != kPingNone) KeepPing(ctrl, ms); //the host's own scoreboard reads them here too
	net_write_number(c, stream, ms, kPingNone);
	bunnyhop_write(c, stream, ms == kPingHost);
	character_write(c, ctrl, stream);
}

//(r3 the controller, r4 the stream, r5 the state), true when it was read
void PlayerRead(PPCContext& c)
{
	const uint32_t ctrl = c.r[3], stream = c.r[4];
	orig_player_read(c);
	if (c.r[3] && ld32(kNetHost) == 0) NoteUpdate();
	static const bool gaps = std::getenv("GE_NET_GAPS") != nullptr; //a test: each player's own gap between the host's updates
	if (gaps && c.r[3] && ld32(kNetHost) == 0)
	{
		struct Gap { std::chrono::steady_clock::time_point last; double sum = 0, most = 0; uint32_t n = 0, frame = ~0u; };
		static std::map<uint32_t, Gap> each;
		static uint32_t said = 0;
		const auto t = std::chrono::steady_clock::now();
		Gap& g = each[ctrl];
		const uint32_t frame = ld32(kFrameCount);
		if (g.frame != frame)
		{
			if (g.frame != ~0u)
			{
				const double gap = std::chrono::duration<double>(t - g.last).count();
				if (gap < 1.0) { g.sum += gap; g.most = std::max(g.most, gap); ++g.n; }
			}
			g.last = t;
			g.frame = frame;
		}
		if (frame - said >= 600)
		{
			said = frame;
			std::string line;
			char one[96];
			for (auto& [k, v] : each)
			{
				if (!v.n) continue;
				std::snprintf(one, sizeof one, " %08X %.0f ms (most %.0f, %u)", k, 1000 * v.sum / v.n, 1000 * v.most, v.n);
				line += one;
				v.sum = v.most = 0;
				v.n = 0;
			}
			rt_log("goldeneye: online: each player's updates:%s; all measured %.0f ms", line.c_str(), 1000 * g_update_gap);
		}
	}
	if (!modded_lobby())
	{
		if (character_patch()) character_read(c, ctrl, stream);
		return;
	}
	const uint32_t ms = net_read_number(c, stream, kPingNone, kPingNone);
	bunnyhop_read(c, stream);
	character_read(c, ctrl, stream);
	if (ms < kPingNone) KeepPing(ctrl, ms);
	static const bool trace = std::getenv("GE_TRACE") != nullptr;
	static uint32_t said = 0;
	if (trace && said < 6 && ms < kPingNone && ++said)
		rt_log("goldeneye: online: the host says the player in slot %u (%08X) has ping %u", ld32(ctrl + kCtrlSlot), ctrl, ms);
}

//the slot of the controller's player in the scoreboard, -1 when it has none
int BoardSlot(const PPCContext& c, uint32_t board, uint32_t ctrl)
{
	if (!net_player_of || !guest_ptr(board) || !guest_ptr(ctrl)) return -1;
	PPCContext call = c;
	call.r[3] = ctrl;
	net_player_of(call);
	const uint32_t player = call.r[3];
	if (!guest_ptr(player)) return -1;
	const uint8_t id = ld8(player + kNetPlayerId);
	for (uint32_t slot = 0; slot < kBoardSlots; ++slot)
		if (ld8(board + kBoardIds + slot) == id && guest_ptr(ld32(board + kBoardNames + slot * 4))) return (int)slot;
	return -1;
}

//(r3 the scoreboard, r5 the controller)
void ScoreboardDraw(PPCContext& c)
{
	const uint32_t board = c.r[3];
	if (g_pingState == kNoPing || !guest_ptr(board)) { orig_scoreboard(c); return; }
	const int own = c.r[5] == local_controller() ? BoardSlot(c, board, c.r[5]) : -1;
	const uint32_t room = (kMostName + 12) * 2; //a name and its ping
	const uint32_t stack = c.r[1], frame = (stack - 0x20 - kBoardSlots * room) & ~0xFu;
	uint32_t names[kBoardSlots];
	static const bool trace = std::getenv("GE_TRACE") != nullptr;
	static uint32_t said = 0;
	for (uint32_t slot = 0; slot < kBoardSlots; ++slot)
	{
		const uint32_t at = board + kBoardNames + slot * 4, name = names[slot] = ld32(at);
		if (!guest_ptr(name)) continue;
		//this console's own is the one it measures, the others' are what the host says
		uint32_t ms = PingOfSlot(slot);
		if ((int)slot == own) ms = g_pingState == kHosting ? kPingHost : (uint32_t)std::lround(g_pingMs);
		if (trace && said < 16 && ++said)
			rt_log("goldeneye: online: scoreboard slot %u is player %u, ping %u%s", slot, ld8(board + kBoardIds + slot), ms, (int)slot == own ? " (this console's)" : "");
		if (ms == kPingNone) continue;
		char ping[16];
		if (ms == kPingHost) std::snprintf(ping, sizeof ping, "   host");
		else std::snprintf(ping, sizeof ping, "   %u ms", ms);
		const uint32_t text = frame + 0x10 + slot * room;
		uint32_t count = 0;
		for (; count < kMostName && ld16(name + count * 2); ++count) st16(text + count * 2, ld16(name + count * 2));
		for (const char* p = ping; *p; ++p) st16(text + count++ * 2, (uint16_t)*p);
		st16(text + count * 2, 0);
		st32(at, text);
	}
	st32(frame, stack);
	c.r[1] = frame;
	orig_scoreboard(c);
	c.r[1] = stack;
	for (uint32_t slot = 0; slot < kBoardSlots; ++slot) st32(board + kBoardNames + slot * 4, names[slot]);
}

} //namespace

void net_write_number(PPCContext& c, uint32_t stream, uint32_t value, uint32_t most)
{
	PPCContext call = c;
	call.r[3] = stream;
	call.r[4] = std::min(value, most);
	call.r[5] = 0;
	call.r[6] = most;
	call.r[7] = 1;
	stream_write(call);
}

uint32_t net_read_number(PPCContext& c, uint32_t stream, uint32_t most, uint32_t otherwise)
{
	const uint32_t stack = c.r[1], frame = stack - 0x20, out = frame + 0x10;
	st32(frame, stack);
	st32(out, otherwise);
	PPCContext call = c;
	call.r[1] = frame;
	call.r[3] = stream;
	call.r[4] = out;
	call.r[5] = 0;
	call.r[6] = most;
	call.r[7] = 1;
	stream_read(call);
	const uint32_t value = ld32(out);
	return value <= most ? value : otherwise;
}

bool show_ping() { return g_showPing; }
void set_show_ping(bool on) { g_showPing = on; }

void install_ping()
{
	if (const char* e = std::getenv("GE_PING")) g_showPing = std::atoi(e) != 0;
	net_player_of = ppc_lookup(kNetPlayerOf);
	orig_scoreboard = ppc_hook("ge_scoreboard_draw", ScoreboardDraw);
	if (!orig_scoreboard) rt_log("goldeneye: ge_scoreboard_draw is not hooked in this build, no ping in the scoreboard");
	//both or neither: a console that reads the bits and one that doesn't write them can't play together
	stream_write = ppc_lookup(kStreamWrite);
	stream_read = ppc_lookup(kStreamRead);
	orig_player_write = ppc_hook("ge_player_write", PlayerWrite);
	orig_player_read = ppc_hook("ge_player_read", PlayerRead);
	if (!orig_player_write || !orig_player_read || !stream_write || !stream_read)
		rt_die("goldeneye: ge_player_write and ge_player_read are not hooked in this build");
}

//once a frame
void net_frame()
{
	UpdatePing();
	UpdateTick();
	character_frame();
	static const bool trace = std::getenv("GE_NETTRACE") != nullptr;
	if (trace && in_play()) TraceThrown();
	static float said = 0;
	const float range = net_pitch_range();
	if (ldf(kNetPitchMax) != range)
	{
		stf(kNetPitchMin, -range);
		stf(kNetPitchMax, range);
	}
	if (range != said && std::getenv("GE_TRACE"))
		rt_log("goldeneye: online: a player's pitch goes to the others within %.0f degrees", range * 57.29578f);
	said = range;
}

//in a network game a player isn't stepped by the frame's time but by its command's: every
//frame bdClient (fn_803DD6E0, the command period at +0x7C is 0) makes a bdUserCommand for each
//player of this console and gives it the frame's time, bdUserCommand::setTimeInSeconds
//(803EE270, "command time > 255 ms"): a byte of whole milliseconds, what's over is cut off.
//the byte goes to the host, and here and there the player's time step (+0x578) is the byte
//again (fn_80108350 reads it with fn_803EE30C). at 30 a frame is 33 of 33.33, at 144 it is 6
//of 6.94: the player goes 14% slower than the game's clock. the others step their copy of the
//player by their own frame's time and blend it towards what the host sends every 0.1 s
//(bdInterpolationData, fn_803F3014), so it runs ahead and is drawn back, ten times a second
//so what was cut off is kept for the next frame's command: 7 7 7 ... 6, and the time adds up
//the same byte as before on the wire, a console reads it as it always did
namespace
{

const uint32_t kCommandTime = 0x4; //the byte in a bdUserCommand
const double kMaxCommandMs = 255.0;

//what is carried from frame to frame (kept in saved states: it goes into every command)
struct CommandTime { uint32_t frame = ~0u; double left = 0; uint8_t sent = 0; };
CommandTime g_commandTime;

//a joined console over the Shared Lobby with client-owned players sends kGameFps commands a second, as
//a Wii does, not one a frame: at 144 the Wii hosting stepped our player 144 times a second and
//lagged hard. bdClient still makes one every frame and steps our own player by it (smooth here);
//only the send (803DDCA4, its +0x8C's vtable +0x10) is left out in between, the call taken to a
//blr. the one that goes carries the time of every frame since the last one and the buttons pressed
//or held in any of them (a new press sends at once), our place is the latest (owned.cpp), the host steps it once as it does a Wii's
//(bdClient's own period, +0x7C, would do the sending but step our player only as often too)
//after the send (803DDCA8) the command gets its own frame's time and buttons back for our step
//GE_NET_COMMANDS=a second sets it (0 one a frame, the game's)
const uint32_t kCommandSend = 0x803DDCA4, kCommandSent = 0x803DDCA8;
const uint32_t kJustReturn = 0x80006800; //a blr (TRKUARTInterruptHandler)
const uint32_t kCmdButtons[]{ 0x34, 0x38 }; //pressed, held

struct Held { uint32_t input = 0, buttons[2]{}, last = 0; }; //the buttons since the last one went, last frame's pressed

struct Spread
{
	bool on = false, goes = true; //this frame: commands spread out, and this one goes to the host
	double phase = 0; //ms since the last one went, less what was due
	uint32_t waited = 0; //ms of the frames since the last one went, this one's too
	uint32_t cmd = 0; //the command on its way, its own time and buttons
	uint8_t own = 0;
	uint32_t ownButtons[2]{};
	bool changed = false;
	std::vector<Held> held; //by the input object
};
Spread g_spread;
bool g_spreadHooked = false; //the commit, the send and after it all hooked

float CommandRate()
{
	static const float asked = [] { const char* e = std::getenv("GE_NET_COMMANDS"); return e ? (float)std::atof(e) : (float)kGameFps; }();
	return asked;
}

bool SpreadOn()
{
	return !WiiLike() && g_spreadHooked && CommandRate() > 0 && network_game() && !modded_lobby() && ld32(kNetHost) == 0 && owned_on();
}

//(the command, its own time in ms, the frame's first)
void SpreadTime(uint32_t cmd, uint8_t own, bool first)
{
	Spread& s = g_spread;
	if (first)
	{
		const bool was = s.on;
		s.on = SpreadOn();
		if (s.on != was && std::getenv("GE_TRACE"))
			rt_log("goldeneye: online: our commands go to the host %s", s.on ? "spread out, as a Wii's" : "one a frame");
		if (!s.on)
		{
			s.goes = true;
			s.phase = 0;
			s.waited = 0;
			s.held.clear();
		}
		else
		{
			const double period = 1000.0 / CommandRate();
			if (s.goes) s.waited = 0; //the last frame's went
			s.phase += own;
			s.waited = std::min<uint32_t>(s.waited + own, (uint32_t)kMaxCommandMs);
			s.goes = s.phase >= period;
			if (s.goes) s.phase = std::min(s.phase - period, period);
		}
	}
	s.cmd = cmd;
	s.own = own;
	s.changed = false;
	if (s.on && s.goes) st8(cmd + kCommandTime, (uint8_t)s.waited);
}

//after the fill: what was pressed or held in the frames left out goes with the next one (+0x34 the
//pressed, +0x38 the held: a tap shorter than the gap still reaches the host, a release a gap late at
//most). a button newly pressed sends this frame's at once: a shot goes with the aim it was fired with
void SpreadButtons(uint32_t input, uint32_t cmd)
{
	Spread& s = g_spread;
	if (!s.on || cmd != s.cmd || !guest_ptr(cmd)) return;
	auto it = std::find_if(s.held.begin(), s.held.end(), [&](const Held& h) { return h.input == input; });
	if (it == s.held.end()) it = s.held.insert(s.held.end(), Held{ input });
	uint32_t own[2];
	for (int k = 0; k < 2; ++k) own[k] = ld32(cmd + kCmdButtons[k]);
	const bool fresh = (own[0] & ~it->last) != 0;
	it->last = own[0];
	if (!s.goes && fresh) //sent now, the next one a whole gap on
	{
		s.goes = true;
		s.phase = 0;
		st8(cmd + kCommandTime, (uint8_t)s.waited);
	}
	if (!s.goes)
	{
		for (int k = 0; k < 2; ++k) it->buttons[k] |= own[k];
		return;
	}
	s.changed = false;
	for (int k = 0; k < 2; ++k)
	{
		s.ownButtons[k] = own[k];
		if ((own[k] | it->buttons[k]) != own[k])
		{
			st32(cmd + kCmdButtons[k], own[k] | it->buttons[k]);
			s.changed = true;
		}
		it->buttons[k] = 0;
	}
}

//(the command buffer) a command left out is taken back off the ring (+0x104 the count, the slot the
//next one goes into): the sequence the host sees has no gap, else bdServer (fn_803E7B90) takes the
//missing ones as lost and plays the last one again for them, a press three times. a lost packet's
//are the ring's last two, the commands that went before
PPCFunc orig_command_commit = nullptr;
const uint32_t kBufferCount = 0x104;
void CommandCommit(PPCContext& c)
{
	const uint32_t buffer = c.r[3];
	orig_command_commit(c);
	if (g_spread.on && !g_spread.goes && guest_ptr(buffer)) st16(buffer + kBufferCount, (uint16_t)(ld16(buffer + kBufferCount) - 1));
}

//before bdClient's send: left out in between
void CommandSend(PPCContext& c)
{
	if (g_spread.on && !g_spread.goes) c.ctr = kJustReturn;
}

//after it: our own step goes by our own frame
void CommandSent(PPCContext&)
{
	Spread& s = g_spread;
	if (!s.on || !s.goes || !guest_ptr(s.cmd)) return;
	st8(s.cmd + kCommandTime, s.own);
	if (s.changed)
		for (int k = 0; k < 2; ++k) st32(s.cmd + kCmdButtons[k], s.ownButtons[k]);
	s.changed = false;
}

//(f1 seconds, the command)
void SetCommandTime(PPCContext& c)
{
	uint32_t& frame = g_commandTime.frame;
	double& left = g_commandTime.left; //milliseconds not sent yet, under 1
	uint8_t& sent = g_commandTime.sent;
	static double asked = 0, given = 0; //since the last line of the log
	static uint32_t commands = 0;
	const uint32_t now = ld32(kFrameCount);
	const bool first = now != frame;
	if (first) //a console's players all get the same time in a frame
	{
		frame = now;
		static const bool cut = std::getenv("GE_NO_COMMAND_TIME") != nullptr || WiiLike(); //the game's own, to compare
		double ms = c.f[1] * 1000.0;
		if (!(ms >= 0)) ms = 0;
		if (cut) left = 0;
		const double whole = std::floor(ms + left);
		if (whole > kMaxCommandMs) //a stall: the byte holds no more, the rest is gone
		{
			sent = (uint8_t)kMaxCommandMs;
			left = 0;
		}
		else
		{
			sent = (uint8_t)whole;
			left = cut ? 0 : ms + left - whole;
		}
		asked += ms;
		given += sent;
		if (++commands == 600)
		{
			if (std::getenv("GE_TRACE"))
				rt_log("goldeneye: online: a frame of %.2f ms goes out as %.2f ms of command time (cut off it would be %.0f)",
					asked / commands, given / commands, std::floor(asked / commands));
			asked = given = 0;
			commands = 0;
		}
	}
	st8(c.r[3] + kCommandTime, sent);
	SpreadTime(c.r[3], sent, first);
}

} //namespace

void net_command_filled(uint32_t input, uint32_t cmd)
{
	SpreadButtons(input, cmd);
}

bool net_command_goes_out()
{
	return !g_spread.on || g_spread.goes;
}

void install_command_time()
{
	rt_state_register("command_time", [](StateIO& io) { io.pod(g_commandTime); });
	if (!ppc_hook("bd_command_set_time", SetCommandTime))
		rt_log("goldeneye: bd_command_set_time is not hooked in this build, online a player's step loses the part of a millisecond every frame");
	orig_command_commit = ppc_hook("bd_command_commit", CommandCommit);
	if (!orig_command_commit || !ppc_site(kCommandSend, CommandSend) || !ppc_site(kCommandSent, CommandSent))
	{
		if (orig_command_commit) ppc_hook("bd_command_commit", orig_command_commit);
		ppc_site(kCommandSend, nullptr);
		ppc_site(kCommandSent, nullptr);
		rt_log("goldeneye: no hooks at bdClient's command buffer and send in this build, a joined console sends one every frame");
	}
	else g_spreadHooked = true;
}

//the other players, as a joined console draws them: every 0.1 s the host sends where a player
//is (bdServer's period, 806EFE0C) and the drawn one is taken there in a straight line over the
//blend time of its bdInterpolationData (fn_803F3014: each frame the share is the frame's time
//over what is left of the blend time since the update, after it nothing). the game sets the
//blend time to the same 0.1 s (fn_801B8B10, both calls of bdInterpolationData's setter 803F300C)
//at 30 an update is three frames apart and the player gets there as the next one comes in. at
//144 it is 14.4 frames, the host sends after 14 or 15 of its own and the wire adds what it
//adds: whenever the next update is later than 0.1 s the player is there already and stands
//for a frame or does a part of a step (measured between two of these on one machine: one step
//of 0.4 every 0.1 s or so, with a real connection more)
//with a blend time longer than the updates are apart the player is still on the way when the
//next one comes and goes on from where it is: no stop, for that much more of a delay
//GE_NET_BLEND=seconds is what is added (0 the game's own)
namespace
{

const uint32_t kBlendTime = 0x10; //a bdInterpolationData's, a float
float g_blend_more = 0.025f;
PPCFunc orig_blend_time = nullptr, orig_blend_share = nullptr;
uint32_t g_blends[64]{}; //the network players' bdInterpolationData, the only ones the blend time is ours in
uint32_t g_blend_next = 0;

//(f1 seconds, the bdInterpolationData)
void SetBlendTime(PPCContext& c)
{
	static bool said = false;
	const double asked = c.f[1];
	if (asked > 0 && !WiiLike()) c.f[1] = asked + g_blend_more;
	if (!said && std::getenv("GE_TRACE"))
		rt_log("goldeneye: online: the others are drawn to each update over %.3f s (the game's %.3f)", c.f[1], asked);
	said = true;
	orig_blend_time(c);
	if (std::find(std::begin(g_blends), std::end(g_blends), c.r[3]) == std::end(g_blends)) g_blends[g_blend_next++ % std::size(g_blends)] = c.r[3];
}

//(f1 the frame's time, the bdInterpolationData) -> f1 the share. on a joined console the blend
//time is how far apart the host's updates come, and the bit more
void BlendShare(PPCContext& c)
{
	const uint32_t data = c.r[3];
	if (!WiiLike() && g_update_gap > 0 && network_game() && ld32(kNetHost) == 0 && std::find(std::begin(g_blends), std::end(g_blends), data) != std::end(g_blends))
	{
		const float blend = g_update_gap + kSpreadsMore * g_update_spread + g_blend_more; //uneven updates: room for a late one
		if (ldf(data + kBlendTime) != blend) stf(data + kBlendTime, blend);
		static const bool trace = std::getenv("GE_TRACE") != nullptr;
		static uint32_t said = 0;
		if (trace && ld32(kFrameCount) - said >= 600)
		{
			rt_log("goldeneye: online: the host's updates come %.1f a second (spread %.1f ms), the others are drawn to each over %.3f s", 1.0f / g_update_gap, g_update_spread * 1000, blend);
			said = ld32(kFrameCount);
		}
	}
	orig_blend_share(c);
}

} //namespace

void install_blend_time()
{
	if (const char* more = std::getenv("GE_NET_BLEND")) g_blend_more = std::min(std::max((float)std::atof(more), 0.0f), 0.5f);
	orig_blend_time = ppc_hook("bd_interp_set_time", SetBlendTime);
	if (!orig_blend_time)
		rt_log("goldeneye: bd_interp_set_time is not hooked in this build, online the others stop for a frame between the host's updates");
	orig_blend_share = ppc_hook("bd_interp_share", BlendShare);
	if (!orig_blend_share)
		rt_log("goldeneye: bd_interp_share is not hooked in this build, online the others are blended over the tick, not the host's");
}

void install_live_patch()
{
	if (!ppc_hook("_APPLYING_PATCH_", ApplyPatch))
		rt_log("goldeneye: _APPLYING_PATCH_ is not hooked in this build, a live patch from the server gets poked into memory as it is");
	orig_patch_task = ppc_hook("ApplyPatch_Wrapper", PatchTask);
	if (!orig_patch_task || !ppc_site(kPatchNameSite, ManifestFileName))
	{
		rt_log("goldeneye: ApplyPatch_Wrapper has no hook or no site at %08X in this build, the server's patch manifest isn't asked for", kPatchNameSite);
		orig_patch_task = nullptr;
	}
}

//the real servers (Nintendo WFC, DemonWare) are gone, a community server answers instead
//so the names get pointed at it here, same format as /etc/hosts
#ifndef GE_HOSTS_DEFAULT
#define GE_HOSTS_DEFAULT "config/hosts.txt"
#endif
void install_hosts() {
    const char* path = std::getenv("GE_HOSTS");
    if (!path) path = GE_HOSTS_DEFAULT;
    ios_net_log(std::getenv("GE_NETLOG") != nullptr);
    if (!*path || !std::strcmp(path, "off")) return; //off: windows can't keep an empty variable
    FILE* f = std::fopen(path, "r");
    if (!f) { rt_log("goldeneye: no hosts file %s: the game's servers as the system resolves them", path); return; }
    char line[512], ip[64], name[256];
    int n = 0;
    while (std::fgets(line, sizeof line, f)) {
        if (char* h = std::strchr(line, '#')) *h = 0;
        if (std::sscanf(line, "%63s %255s", ip, name) == 2) { ios_net_add_host(name, ip); ++n; }
    }
    std::fclose(f);
    rt_log("goldeneye: %d host name(s) from %s", n, path);
}

} //namespace ge
