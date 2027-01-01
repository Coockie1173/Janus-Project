//online characters: through the PC Port Only Lobby a player picks who they are in gamemodes without
//teams, on the Character page the online menu has in place of Promotional Codes (mods/modmenu.cpp)
//
//the picks: split screen's character list (805D1680, a list of the character sheet's rows: +0 the
//hash, +8 the name's text; 805D167C how many), the one its Character row (setting 7D01003A) steps
//through. ours is a setting of its own with "Map's Default" before them and the installed pack's
//custom characters after them (mods/characters.cpp), kept in settings.env
//
//the game: ge_player_skin (8000F8E0) puts the rows of the skins a network game loads at 805D1690
//(ten: four of each team's set, the two heroes), fn_8000E000 loads their two files each right
//after. a player gets one as it is made, ge_player_skin_give (8012F960): 805D1690[+0x1154 - 1]
//
//how everyone gets them before the level loads, in a modded game only (both are bdBitBuffers):
//- a joined console tells the host who it is with message 0x24 (ge_player_info_write: its player id,
//  its loadout and the rest) when it's ready: the pick goes behind it
//- the host sends every console the match's settings with message 0x25 (ge_match_info_write) on a
//  timer while the match starts: the picks of every player it has go behind them, by player id
//- the host's player states (ge_player_write, every 0.1 s) carry the skin each player was given, a
//  joined console gives the same slot the same
//then at the level's load the picks' skins take places of 805D1690 so their files load (the heroes'
//first), and a player made gets its own: the player id's record in the match (fn_801C13F0) has the
//skin slot at +0x50, what the player's maker passes on, only known by then. a team gamemode keeps the teams' characters. a
//player who joins a match that's on has missed the host's message and sees the map's
//
//the Character page shows the pick turning, as the unused character viewer (page 7D000028) does: as
//that page is made the menu gets an object of 0x6CC (fn_802A4A90, made by fn_8022A690) at +0x904,
//handed to its scene (fn_803795F0), fn_8022A910 (object, 0 to 2) where the camera is. the viewer
//loads with fn_8022A9D0 (two lists, T-posed); split screen's select with fn_8022AB00 (object, the
//character's hash): its +0x528 list, an idle of cp_bondtp and a gun, which is what's used here. the menu takes all four of +0x904..+0x910 down when its page changes
//
//a body needs a skin: ge_player_body_part (80130AB0, from fn_80130CC0) reads the skin's hash at +0
//without a check. the lobby (01080004) loads none (ge_player_skin leaves 805D1690 empty there), and a
//joined console that's in the lobby before the host's players are gone still makes the ones the host
//updates (class 4, fn_801D42C0 > fn_801C4EF0), skin 0 from fn_800B4B90: guest read at 0. no skin goes
//the way a body that can't be made does, 0
//
//over the Shared Lobby the same, when the server's live patch has it (charsel/build.py: the Wiis' own
//code for it, with a Character row on the online menu in place of Promotional Codes, of setting
//7D01F010 as ours): then the picks are split screen's roster's alone, as a Wii has no others, and go
//as they do in a modded game, so a Wii and the port play together
//
//a pick the level didn't load (it reached the host after its last message 0x25, or the host after
//the level loaded) is loaded late: its files asked for as the level's are, the player's body made
//again with it once they're in (Late). a joined console loads its own pick with the level anyway
//
//GE_ONLINE_CHARACTER=hash picks one (0 the map's), GE_TRACE=1 logs what's sent and given,
//GE_CHARACTER_LATE=1 loads none with the level (a test of the late ones)
#include "ge.h"
#include "ui/settings/menu.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdlib>
#include <unordered_map>
#include <vector>

namespace ge
{
namespace
{

const uint32_t kRoster = 0x805D1680, kRosterCount = 0x805D167C, kCharacterName = 0x8;
const uint32_t kSheet = 0x805D1598, kSkinCount = 0xD0, kSkinRows = 0xD4, kSkinSize = 0x18;
const uint32_t kSkins = 0x805D1690, kPlayerSkins = 8, kLoadedSkins = 10;
const uint32_t kNetHost = 0x805D5470, kNetClient = 0x805D5474, kHostPlayers = 0x54, kHostPlayerCount = 0x58;
const uint32_t kNetPlayerId = 0xC, kNetPlayerConn = 0x18;
const uint32_t kLoopbackConnection = 0x80598784;
const uint32_t kInfoId = 0x10; //message 0x24's player id
const uint32_t kNetGame = 0x805D5460, kCheck = 0x801AD470, kTeamGame = 0x801E77F0;
const uint32_t kMemberOf = 0x801C13F0, kMemberSlot = 0x50; //(805D5460, a player id) -> its record in the match, the skin slot at +0x50
const uint32_t kCtrlSkinSlot = 0x1154, kCtrlSkin = 0x6E0;
const uint32_t kLevel = 0x805D1804;
const uint32_t kRosterMost = 255;
const uint32_t kCharacterCount = 0x8, kCharacterRows = 0xC, kCharacterSize = 0x44;
const uint32_t kMenuPage = 0x214, kMenuModels = 0x904;
const uint32_t kViewerAlloc = 0x802A4A90, kViewerMake = 0x8022A690, kSceneAdd = 0x803795F0, kViewerShow = 0x8022A9D0, kViewerCamera = 0x8022A910;
const uint32_t kViewerSize = 0x6CC, kViewerLoaded = 0x6C8, kListRemove = 0x80302960;
const uint32_t kViewerLists[][2] = { { 0x210, 0x35C }, { 0x39C, 0x4E8 } }; //a list and its first
const uint32_t kViewerPlace = 0x308; //the first list's place: across, up, away, and the camera's distance (fn_8022A910)
const float kModelPlace[4] = { 0.0f, -0.55f, 8.0f, 8.0f };
//the idle, as split screen's select starts it (fn_8022AB00): the list's animation part, its anim mode now
//at the list's +0x184; mode 09000001 when its anims have it, else one of eight idles of 0102001A
const uint32_t kAnimPart = 0x803029C0, kAnimPartKind = 0x805505A8, kHasMode = 0x803062D0, kPlayMode = 0x80306330;
const uint32_t kFileLoad = 0x802EC760, kPartFile = 0x802ECD10, kPartFiles = 0x1C;
//a late pick: (file hash, 1, 0) asks for the file as the level's loader does (fn_8000E000), the file's
//object back, its +0x18 3 once it's in; (controller) makes its body again from its +0x6E0
const uint32_t kFileAsk = 0x802EC3B0, kFileState = 0x18, kFileIn = 3, kSkinFiles[] = { 0x4, 0x8 }, kNoFile = 0xFFFFFFFF;
const uint32_t kBodyMake = 0x80130CC0, kLobby = 0x01080004, kCtrlEntity = 0x4;
const uint32_t kListMode = 0x184, kModeStart = 0x090000C1, kIdle = 0x09000001, kModeBlend = 0x0900000B;
const uint32_t kIdleFile = 0x0102001A, kIdles = 0x8057D8A8, kIdleCount = 8, kIdleRow = 8;
const uint32_t kViewerLayout = 0;
const uint32_t kMenuWidgets = 0x914; //the menu's widgets: +0x100 the layout's scene, a slot's box (+0x2AC on) made from its node every frame (fn_80240FC0)
const uint32_t kSlots[] = { 0x1500011B, 0x1500011C };
const float kSlotsDown = -0.275f; //their parent's z is the screen's up, 600 px of 448 a unit: 165 down, the second slot ends over the line above the description
const uint32_t kNodeAngles = 0xD8;
const float kModelAngles[3] = { 0.0f, 3.14159265f, 0.0f }; //0 shows its back
const uint32_t kWidgetsScene = 0x100, kSceneRoot = 0x14C, kNodeFind = 0x8031D7B0, kNodePlace = 0xF8, kNodeMade = 0x8E;
const uint32_t kHashMost = 0xFFFFFFFF, kIdMost = 0xFF, kMostPicks = 16;
const uint32_t kCharacterMask = 0xFFFF0000, kCharacterKind = 0x4D000000, kFirstCharacter = 0x100;

const uint32_t kTextDefault = 0x430001ED; //"DEFAULT", the game's, what the Wiis show for the map's
std::atomic<uint32_t> g_mine{ 0 };
std::atomic<bool> g_patch{ false }; //the server's live patch has online characters
std::array<uint32_t, 256> g_picked{}; //the host's: what each player id said it is
struct Pick { uint8_t id; uint32_t hash; };
std::vector<Pick> g_picks; //this console's for the match: the host's from g_picked, a joined one's as the host sent them
std::unordered_map<uint32_t, uint32_t> g_ctrl_skin; //a joined console's: the skin the host gave each controller
std::array<uint32_t, kPlayerSkins + 1> g_slot_skin{}; //and so each slot
bool g_any_picked = false; //g_picked has something
std::vector<uint32_t> g_made; //the controllers given skins this level
bool g_trace = false;
bool g_late_test = false; //GE_CHARACTER_LATE=1: nothing loads with the level, every pick comes late (a test)
std::vector<uint32_t> g_asked; //the late picks' skins asked for this level
PPCFunc orig_info_write = nullptr, orig_info_read = nullptr, orig_match_write = nullptr, orig_match_read = nullptr, orig_skin_give = nullptr, orig_body_part = nullptr;
PPCFunc check_game = nullptr, team_game = nullptr, member_of = nullptr, file_ask = nullptr, body_make = nullptr;
PPCFunc node_find = nullptr, anim_part = nullptr, has_mode = nullptr, play_mode = nullptr, file_load = nullptr, part_file = nullptr;
PPCFunc viewer_alloc = nullptr, viewer_make = nullptr, scene_add = nullptr, viewer_show = nullptr, viewer_camera = nullptr, list_remove = nullptr;
uint32_t g_slot_node[2] = {}; //the slots' nodes, and their heights as the layout has them
float g_slot_y[2] = {};
uint32_t g_viewer = 0, g_shown = 0; //the Character page's model object and whom it shows (1: nobody yet)

bool IsCharacter(uint32_t hash) { return (hash & kCharacterMask) == kCharacterKind && (hash & 0xFFFF) >= kFirstCharacter; }

uint32_t GameRosterCount()
{
	const uint32_t count = ld32(kRosterCount);
	return guest_ptr(ld32(kRoster)) && count < 1024 ? count : 0;
}

//a modded game or the server's live patch's: the picks go to the others
bool Online() { return modded_lobby() || g_patch; }

//split screen's, then the installed pack's custom characters (mods/characters.cpp) in a modded game
uint32_t RosterCount() { return GameRosterCount() + (modded_lobby() ? (uint32_t)custom_character_count() : 0); }

uint32_t RosterRow(uint32_t i)
{
	const uint32_t game = GameRosterCount();
	return i < game ? ld32(ld32(kRoster) + i * 4) : custom_character_row(custom_character_hash((int)(i - game)));
}

//its place in the roster, -1 for the map's
int RosterIndex(uint32_t hash)
{
	for (uint32_t i = 0; hash && i < RosterCount(); ++i)
		if (guest_ptr(RosterRow(i)) && ld32(RosterRow(i)) == hash) return (int)i;
	return -1;
}

//the skin's row by its hash (what fn_800B47F0 looks up), 0 when there's none
uint32_t SkinRow(uint32_t hash)
{
	const uint32_t rows = ld32(kSheet + kSkinRows);
	int lo = 0, hi = (int)ld32(kSheet + kSkinCount) - 1;
	if (!guest_ptr(rows) || hi > 4096) return 0;
	while (lo <= hi)
	{
		const int mid = (lo + hi) / 2;
		const uint32_t at = ld32(rows + mid * kSkinSize);
		if (at == hash) return rows + mid * kSkinSize;
		if (at < hash) lo = mid + 1;
		else hi = mid - 1;
	}
	return 0;
}

//this console's pick as the others can have it
uint32_t Mine() { return RosterIndex(g_mine) >= 0 ? g_mine.load() : 0; }

bool TeamGame(const PPCContext& c)
{
	if (!check_game || !team_game) return true;
	PPCContext call = c;
	call.r[3] = kNetGame;
	check_game(call);
	if (!guest_ptr(call.r[3])) return true;
	team_game(call);
	return (call.r[3] & 0xFF) != 0;
}

//the host's own player id, -1 when it can't be told
int HostId()
{
	const uint32_t host = ld32(kNetHost);
	if (!guest_ptr(host)) return -1;
	const uint32_t players = ld32(host + kHostPlayers), count = ld32(host + kHostPlayerCount);
	if (!guest_ptr(players) || count > 64) return -1;
	for (uint32_t i = 0; i < count; ++i)
	{
		const uint32_t player = ld32(players + i * 4);
		if (!guest_ptr(player)) continue;
		const uint32_t held = ld32(player + kNetPlayerConn), conn = guest_ptr(held) ? ld32(held) : 0;
		if (guest_ptr(conn) && ld32(conn) == kLoopbackConnection) return ld8(player + kNetPlayerId);
	}
	return -1;
}

//on the host: the picks of the players it has now, its own too
void HostPicks()
{
	g_picks.clear();
	const int own = HostId();
	if (own >= 0) g_picked[own] = Mine();
	g_any_picked = true;
	const uint32_t host = ld32(kNetHost);
	const uint32_t players = ld32(host + kHostPlayers), count = ld32(host + kHostPlayerCount);
	if (!guest_ptr(players) || count > 64) return;
	for (uint32_t i = 0; i < count && g_picks.size() < kMostPicks; ++i)
	{
		const uint32_t player = ld32(players + i * 4);
		if (!guest_ptr(player)) continue;
		const uint8_t id = ld8(player + kNetPlayerId);
		if (g_picked[id]) g_picks.push_back({ id, g_picked[id] });
	}
}

//(message, stream ref): a joined console's player info, its pick behind it
void InfoWrite(PPCContext& c)
{
	const uint32_t ref = c.r[4];
	orig_info_write(c);
	if (!Online()) return;
	net_write_number(c, ld32(ref), Mine(), kHashMost);
	if (g_trace) rt_log("goldeneye: online character: told the host we're %08X", Mine());
}

void InfoRead(PPCContext& c)
{
	const uint32_t message = c.r[3], ref = c.r[4];
	orig_info_read(c);
	if (!Online()) return;
	const uint32_t hash = net_read_number(c, ld32(ref), kHashMost, 0);
	const uint8_t id = ld8(message + kInfoId);
	g_picked[id] = IsCharacter(hash) ? hash : 0;
	g_any_picked = true;
	if (g_trace) rt_log("goldeneye: online character: player %u is %08X", id, g_picked[id]);
}

//(message, stream ref): the match's settings, then how many picks and each one's id and hash
void MatchWrite(PPCContext& c)
{
	const uint32_t ref = c.r[4];
	orig_match_write(c);
	if (!Online() || !guest_ptr(ld32(kNetHost))) return;
	HostPicks();
	const uint32_t stream = ld32(ref);
	net_write_number(c, stream, (uint32_t)g_picks.size(), kMostPicks);
	for (const Pick& p : g_picks)
	{
		net_write_number(c, stream, p.id, kIdMost);
		net_write_number(c, stream, p.hash, kHashMost);
	}
}

void MatchRead(PPCContext& c)
{
	const uint32_t ref = c.r[4];
	orig_match_read(c);
	if (!Online()) return;
	const uint32_t stream = ld32(ref);
	const uint32_t count = net_read_number(c, stream, kMostPicks, 0);
	std::vector<Pick> picks;
	for (uint32_t i = 0; i < count; ++i)
	{
		const uint32_t id = net_read_number(c, stream, kIdMost, 0), hash = net_read_number(c, stream, kHashMost, 0);
		if (IsCharacter(hash)) picks.push_back({ (uint8_t)id, hash });
	}
	const bool changed = picks.size() != g_picks.size() || !std::equal(picks.begin(), picks.end(), g_picks.begin(), [](const Pick& a, const Pick& b) { return a.id == b.id && a.hash == b.hash; });
	g_picks = picks;
	if (g_trace && changed)
	{
		rt_log("goldeneye: online character: the host says %zu player(s) picked", g_picks.size());
		for (const Pick& p : g_picks) rt_log("goldeneye: online character:   player %u is %08X", p.id, p.hash);
	}
}

bool Applies(const PPCContext& c)
{
	return network_game() && Online() && !TeamGame(c);
}

//a player id's skin slot (1 to 8), as the player's maker gets it (fn_801D8AB0), 0 when it has none
uint32_t SlotOf(const PPCContext& c, uint8_t id)
{
	if (!member_of) return 0;
	PPCContext call = c;
	call.r[3] = kNetGame;
	call.r[4] = id;
	member_of(call);
	const uint32_t slot = guest_ptr(call.r[3]) ? ld32(call.r[3] + kMemberSlot) : 0;
	return slot >= 1 && slot <= kPlayerSkins ? slot : 0;
}

//(controller, skin row, first person, file, ...) -> 0 when the body part isn't made
void BodyPart(PPCContext& c)
{
	if (c.r[4])
	{
		if (g_trace && !(c.r[5] & 0xFF) && guest_ptr(c.r[4])) rt_log("goldeneye: online character: %08X's body made as %08X", c.r[3], ld32(c.r[4]));
		orig_body_part(c);
		return;
	}
	rt_log("goldeneye: a player %08X with no skin (level %08X), its body isn't made", c.r[3], ld32(kLevel));
	c.r[3] = 0;
}

//(controller, its skin slot at +0x1154 set) a player is made and gets 805D1690[slot - 1]: its
//player's pick's skin for that call, when it was loaded with the level
void SkinGive(PPCContext& c)
{
	const uint32_t ctrl = c.r[3], slot = guest_ptr(ctrl) ? ld32(ctrl + kCtrlSkinSlot) : 0;
	if (std::find(g_made.begin(), g_made.end(), ctrl) == g_made.end()) g_made.push_back(ctrl);
	uint32_t hash = 0;
	if (slot >= 1 && slot <= kPlayerSkins && Applies(c))
	{
		if (guest_ptr(ld32(kNetHost)))
		{
			for (const Pick& p : g_picks)
				if (SlotOf(c, p.id) == slot) hash = p.hash;
		}
		else
		{
			//the host's copy of a player first (its state just read), then the one drawn from it
			auto said = g_ctrl_skin.find(ctrl);
			if (said != g_ctrl_skin.end()) g_slot_skin[slot] = said->second;
			hash = g_slot_skin[slot];
		}
	}
	const uint32_t row = hash ? SkinRow(hash) : 0;
	bool loaded = false;
	for (uint32_t i = 0; row && i < kLoadedSkins; ++i) loaded |= ld32(kSkins + i * 4) == row;
	if (!loaded)
	{
		if (hash) rt_log("goldeneye: online character: %08X wasn't loaded with the level, the player in skin slot %u has the map's", hash, slot);
		orig_skin_give(c);
		return;
	}
	const uint32_t at = kSkins + (slot - 1) * 4, was = ld32(at);
	st32(at, row);
	orig_skin_give(c);
	st32(at, was);
	if (g_trace) rt_log("goldeneye: online character: the player in skin slot %u (%08X) is %08X", slot, ctrl, hash);
}

//a guest function with a frame of its own under the stack
uint32_t Call(const PPCContext& c, PPCFunc fn, uint32_t r3, uint32_t r4 = 0, uint32_t r5 = 0, uint32_t r6 = 0)
{
	PPCContext call = c;
	const uint32_t stack = c.r[1], frame = stack - 0x40;
	st32(frame, stack);
	call.r[1] = frame;
	call.r[3] = r3;
	call.r[4] = r4;
	call.r[5] = r5;
	call.r[6] = r6;
	fn(call);
	return call.r[3];
}

//a list of the viewer's models emptied
void Clear(const PPCContext& c, uint32_t viewer, const uint32_t list[2])
{
	for (int n = 0; n < 64 && guest_ptr(ld32(viewer + list[1])); ++n) Call(c, list_remove, viewer + list[0], ld32(viewer + list[1]));
}

//a model list stands idle, as split screen's select has it
void Idle(const PPCContext& c, uint32_t list)
{
	if (!anim_part || !has_mode || !play_mode || !file_load || !part_file) return;
	st32(list + kListMode, kModeStart);
	const uint32_t part = Call(c, anim_part, list, kAnimPartKind);
	if (!guest_ptr(part)) return;
	uint32_t mode = kIdle;
	if (!(Call(c, has_mode, part, kIdle) & 0xFF))
	{
		const uint32_t file = Call(c, file_load, kIdleFile);
		if (!guest_ptr(file)) return;
		Call(c, part_file, part + kPartFiles, file);
		mode = ld32(kIdles + (uint32_t)(std::rand() % kIdleCount) * kIdleRow);
	}
	if (Call(c, play_mode, part, ld32(list + kListMode), mode, kModeBlend)) st32(list + kListMode, mode);
	else if (g_trace) rt_log("goldeneye: online character: the preview's idle %08X didn't play", mode);
}

//its row's place in the character sheet, -1 for none
int SheetIndex(uint32_t hash)
{
	const uint32_t rows = ld32(kSheet + kCharacterRows);
	int lo = 0, hi = (int)ld32(kSheet + kCharacterCount) - 1;
	if (!guest_ptr(rows) || hi > 4096) return -1;
	while (lo <= hi)
	{
		const int mid = (lo + hi) / 2, at = (int)ld32(rows + mid * kCharacterSize);
		if ((uint32_t)at == hash) return mid;
		if ((uint32_t)at < hash) lo = mid + 1;
		else hi = mid - 1;
	}
	return -1;
}

//a player who should be the skin but isn't (its pick came after the level loaded): the skin's two
//files are asked for as the level's are, and once they're in its body is made again with it
void Late(const PPCContext& c, uint32_t ctrl, uint32_t hash)
{
	if (!file_ask || !body_make || !hash || ld32(kLevel) == kLobby || !guest_ptr(ctrl) || !guest_ptr(ld32(ctrl + kCtrlEntity))) return;
	const uint32_t row = SkinRow(hash);
	if (!row || ld32(ctrl + kCtrlSkin) == row) return;
	if (std::find(g_asked.begin(), g_asked.end(), row) == g_asked.end())
	{
		g_asked.push_back(row);
		rt_log("goldeneye: online character: %08X came after the level loaded, its files asked for", hash);
	}
	bool in = true;
	for (uint32_t at : kSkinFiles)
	{
		const uint32_t file = ld32(row + at);
		if (file == kNoFile) continue;
		const uint32_t object = Call(c, file_ask, file, 1, 0);
		in = in && guest_ptr(object) && ld8(object + kFileState) == kFileIn;
	}
	if (!in) return;
	st32(ctrl + kCtrlSkin, row);
	Call(c, body_make, ctrl);
	rt_log("goldeneye: online character: the player in skin slot %u (%08X) is %08X now", ld32(ctrl + kCtrlSkinSlot), ctrl, hash);
}

} //namespace

//the menu's update: on the Character page the pick is shown turning, nobody for the map's
void character_menu_update(const PPCContext& c, uint32_t menu)
{
	if (!guest_ptr(menu) || !viewer_alloc || !viewer_make || !scene_add || !viewer_show || !viewer_camera || !list_remove) return;
	if (ld32(menu + kMenuPage) != kCharacterPage)
	{
		g_viewer = 0;
		return;
	}
	uint32_t viewer = ld32(menu + kMenuModels);
	if (!viewer)
	{
		viewer = Call(c, viewer_alloc, kViewerSize);
		if (!guest_ptr(viewer)) return;
		viewer = Call(c, viewer_make, viewer);
		if (!guest_ptr(viewer)) return;
		st32(menu + kMenuModels, viewer);
		Call(c, scene_add, menu, viewer);
		Call(c, viewer_camera, viewer, kViewerLayout);
		g_viewer = viewer;
		g_shown = 1;
		g_slot_node[0] = g_slot_node[1] = 0;
	}
	if (viewer != g_viewer) return; //the game's own, not ours
	//the list goes down to the line over the description, the model stands above it: the slots are
	//nodes of the layout's scene, their boxes made from them every frame (fn_80240FC0)
	const uint32_t scene = ld32(menu + kMenuWidgets + kWidgetsScene);
	const uint32_t root = guest_ptr(scene) ? ld32(scene + kSceneRoot) : 0;
	for (size_t i = 0; guest_ptr(root) && node_find && i < std::size(kSlots); ++i)
	{
		const uint32_t node = Call(c, node_find, root, kSlots[i]);
		if (!guest_ptr(node)) continue;
		if (g_slot_node[i] != node)
		{
			g_slot_node[i] = node;
			g_slot_y[i] = ldf(node + kNodePlace + 8);
		}
		stf(node + kNodePlace + 8, g_slot_y[i] + kSlotsDown);
		st8(node + kNodeMade, 0);
	}

	//it stands still facing the camera: the list is a node, its angles at +0xD8 turned every frame
	const uint32_t model = viewer + kViewerLists[0][0];
	for (int i = 0; i < 3; ++i) stf(model + kNodeAngles + i * 4, kModelAngles[i]);
	st8(model + kNodeMade, 0);

	const uint32_t pick = g_mine;
	if (pick == g_shown) return;
	g_shown = pick;
	const int index = pick ? SheetIndex(pick) : -1;
	if (index >= 0)
	{
		//the second list is the viewer's other pose, left out: one model, right of the list
		Call(c, viewer_show, viewer, (uint32_t)index);
		Clear(c, viewer, kViewerLists[1]);
		Idle(c, viewer + kViewerLists[0][0]);
		for (int i = 0; i < 4; ++i) stf(viewer + kViewerPlace + i * 4, kModelPlace[i]);
		return;
	}
	for (const auto& list : kViewerLists) Clear(c, viewer, list);
	st8(viewer + kViewerLoaded, 0);
}
//after ge_player_skin (fun/bunnyhop.cpp has its hook): the picks' skins take slots of 805D1690, the
//player's own id's when it has one, so their files load with the level
void character_skins(PPCContext& c)
{
	g_slot_skin.fill(0);
	g_ctrl_skin.clear();
	g_made.clear();
	g_asked.clear();
	if (!Applies(c) || g_late_test) return;
	const bool host = guest_ptr(ld32(kNetHost));
	if (host) HostPicks();
	//a joined console's own pick too, whether or not the host's last message had it
	std::vector<Pick> picks = g_picks;
	if (!host && Mine()) picks.push_back({ kIdMost, Mine() });
	//the heroes' two first (only Heroes has them, a team gamemode), then the players' from the last
	std::vector<uint32_t> rows;
	uint32_t next = 0;
	const uint32_t order[kLoadedSkins] = { 8, 9, 7, 6, 5, 4, 3, 2, 1, 0 };
	for (const Pick& p : picks)
	{
		const uint32_t row = SkinRow(p.hash);
		if (!row)
		{
			rt_log("goldeneye: online character: player %u's %08X has no skin, the map's is kept", p.id, p.hash);
			continue;
		}
		if (std::find(rows.begin(), rows.end(), row) != rows.end() || next >= kLoadedSkins) continue;
		rows.push_back(row);
		st32(kSkins + order[next++] * 4, row);
		if (p.id == kIdMost) rt_log("goldeneye: online character: ours is %08X, loaded with the level", p.hash);
		else rt_log("goldeneye: online character: player %u is %08X, loaded with the level", p.id, p.hash);
	}
}

//behind a player's state (net.cpp): the host sends the skin it gave the player, by its place in the
//roster (0 for one that isn't there), so a joined console gives that slot the same
void character_write(PPCContext& c, uint32_t ctrl, uint32_t stream)
{
	const uint32_t row = guest_ptr(ctrl) ? ld32(ctrl + kCtrlSkin) : 0;
	const int i = guest_ptr(row) ? RosterIndex(ld32(row)) : -1;
	net_write_number(c, stream, (uint32_t)(i + 1), kRosterMost);
}

void character_read(PPCContext& c, uint32_t ctrl, uint32_t stream)
{
	const uint32_t i = net_read_number(c, stream, kRosterMost, 0);
	const uint32_t hash = i >= 1 && i <= RosterCount() && guest_ptr(RosterRow(i - 1)) ? ld32(RosterRow(i - 1)) : 0;
	auto had = g_ctrl_skin.find(ctrl);
	if (g_trace && (had == g_ctrl_skin.end() || had->second != hash)) rt_log("goldeneye: online character: the host says %08X is %08X", ctrl, hash);
	g_ctrl_skin[ctrl] = hash;
	//the slot's skin from now on, for a pick that comes late too (character_update)
	const uint32_t slot = guest_ptr(ctrl) ? ld32(ctrl + kCtrlSkinSlot) : 0;
	if (hash && slot >= 1 && slot <= kPlayerSkins && !guest_ptr(ld32(kNetHost))) g_slot_skin[slot] = hash;
}

//after a controller's update in a network game: a player whose skin isn't its pick's (the pick came
//after the level loaded) gets it late. the host's picks as it has them now, a joined console's the
//host's word for the slot
void character_update(PPCContext& c, uint32_t ctrl)
{
	if (!guest_ptr(ctrl) || ld32(kLevel) == kLobby) return;
	const uint32_t slot = ld32(ctrl + kCtrlSkinSlot);
	if (slot < 1 || slot > kPlayerSkins || !Applies(c)) return;
	uint32_t hash = 0;
	if (guest_ptr(ld32(kNetHost)))
	{
		static uint32_t picked_in = ~0u;
		if (picked_in != ld32(kFrameCount)) { picked_in = ld32(kFrameCount); HostPicks(); }
		for (const Pick& p : g_picks)
			if (SlotOf(c, p.id) == slot) hash = p.hash;
	}
	else hash = g_slot_skin[slot];
	Late(c, ctrl, hash);
}

//ge_choice_text for the Character row (gameplay/custom.cpp has the hook): the name's text
bool character_choice_text(PPCContext& c)
{
	if (c.r[4] != kCharacterSetting || !Online()) return false; //the live patch's own row otherwise (a build of its code)
	const int i = RosterIndex(g_mine);
	c.r[3] = i >= 0 ? ld32(RosterRow((uint32_t)i) + kCharacterName) : modded_lobby() ? kTextMapsCharacter : kTextDefault;
	return true;
}

//ge_choice_step: back and on through the map's and the roster
bool character_choice_step(PPCContext& c)
{
	if (c.r[4] != kCharacterSetting || !Online()) return false; //the live patch's own row otherwise (a build of its code)
	const int count = (int)RosterCount();
	int i = RosterIndex(g_mine) + 1; //0 the map's
	const int step = (int32_t)c.r[5] < 0 ? -1 : 1;
	for (int tries = 0; tries <= count; ++tries)
	{
		i = (i + step + count + 1) % (count + 1);
		if (i == 0 || guest_ptr(RosterRow((uint32_t)i - 1))) break;
	}
	set_online_character(i == 0 ? 0 : ld32(RosterRow((uint32_t)i - 1)));
	menu::save_launch_settings();
	return true;
}

void character_frame()
{
	if (ld32(kNetHost) || ld32(kNetClient) || (g_picks.empty() && !g_any_picked)) return;
	g_picked.fill(0);
	g_slot_skin.fill(0);
	g_ctrl_skin.clear();
	g_picks.clear();
	g_any_picked = false;
}

uint32_t online_character() { return g_mine; }
void character_from_patch(bool on)
{
	if (on != g_patch) rt_log("goldeneye: online characters %s (the server's live patch)", on ? "on" : "off");
	g_patch = on;
}
bool character_patch() { return g_patch && !modded_lobby(); }
uint32_t online_player_controller(uint32_t not_this)
{
	for (uint32_t ctrl : g_made)
		if (ctrl != not_this && guest_ptr(ctrl) && guest_ptr(ld32(ctrl + 4))) return ctrl;
	return 0;
}
void set_online_character(uint32_t hash)
{
	g_mine = IsCharacter(hash) ? hash : 0;
	if (g_trace) rt_log("goldeneye: online character: %08X picked", g_mine.load());
}

void install_character()
{
	g_trace = std::getenv("GE_TRACE") != nullptr;
	if (const char* e = std::getenv("GE_ONLINE_CHARACTER")) set_online_character((uint32_t)std::strtoul(e, nullptr, 16));
	check_game = ppc_lookup(kCheck);
	team_game = ppc_lookup(kTeamGame);
	member_of = ppc_lookup(kMemberOf);
	file_ask = ppc_lookup(kFileAsk);
	body_make = ppc_lookup(kBodyMake);
	g_late_test = std::getenv("GE_CHARACTER_LATE") != nullptr;
	node_find = ppc_lookup(kNodeFind);
	anim_part = ppc_lookup(kAnimPart);
	has_mode = ppc_lookup(kHasMode);
	play_mode = ppc_lookup(kPlayMode);
	file_load = ppc_lookup(kFileLoad);
	part_file = ppc_lookup(kPartFile);
	viewer_alloc = ppc_lookup(kViewerAlloc);
	viewer_make = ppc_lookup(kViewerMake);
	scene_add = ppc_lookup(kSceneAdd);
	viewer_show = ppc_lookup(kViewerShow);
	viewer_camera = ppc_lookup(kViewerCamera);
	list_remove = ppc_lookup(kListRemove);
	//all four or none: a console that reads the picks and one that doesn't write them can't play together
	orig_info_write = ppc_hook("ge_player_info_write", InfoWrite);
	orig_info_read = ppc_hook("ge_player_info_read", InfoRead);
	orig_match_write = ppc_hook("ge_match_info_write", MatchWrite);
	orig_match_read = ppc_hook("ge_match_info_read", MatchRead);
	orig_skin_give = ppc_hook("ge_player_skin_give", SkinGive);
	if (!orig_info_write || !orig_info_read || !orig_match_write || !orig_match_read || !orig_skin_give)
		rt_die("goldeneye: the online characters' functions are not hooked in this build");
	orig_body_part = ppc_hook("ge_player_body_part", BodyPart);
	if (!orig_body_part) rt_log("goldeneye: ge_player_body_part isn't hooked, a player made in the lobby crashes");
}

} //namespace ge
