//custom weapons, what their two files share: read.cpp reads a pack's weapons/NAME.txt, weapons.cpp
//puts them in the game
#pragma once
#include "ge.h"
#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace ge::weapons
{

const uint32_t kWeapons = 0x805D1A4C, kRowSize = 0x254;
const uint32_t kRowKey = 0, kRowSilenced = 8, kRowClip = 0xD, kRowClips = 0xE, kRowId = 0x174, kRowName = 0x190;
const uint32_t kFirstKey = 0x4B000100, kFirstId = 0x0200F000, kFirstText = 0x4300F300; //the game's stop at 4B00005A, 02001EBC, 430017xx
const uint32_t kMostWeapons = 64, kMostAll = 192, kMostPages = 4096; //a pack's, every pack's

struct Patch { uint32_t at, size; uint32_t value; }; //size 1, 4, or 0 for a float
struct Weapon
{
	std::string file, name, about, base;
	int pack{}; //the modpack it is of
	float damage{ 1.0f };
	int clip{ -1 }, clips{ -1 };
	std::vector<Patch> patches;
	uint32_t key{}, id{}, text{}, aboutText{};
	uint32_t baseId{}, baseKey{};
	int kind{ -1 }; //which six of the loadout list it goes with (0 the pistols), -1 none
	int fileKind{ -1 }; //the file's kind =, -1 its base's
	bool listed{}; //in the loadout menu: its base found, of the installed pack
	uint32_t picture{}; //its base's picture in the menu
	uint32_t chars{}, aboutChars{}; //the texts in the game's memory
	std::string model; //its gun's file in the weapons folder, empty: the base's
	uint32_t modelFile{}; //that file's hash, as the mods have it
	std::set<uint32_t> modelScripts; //the base's scripts the file has copies of
	float offset[3]{}, scale{ 1.0f }; //the gun moved (the game's x, y, z) and sized as it loads
	std::string fireSound;
	float fireVolume{ 1.0f };
	int fireClip{ -1 }; //customsound.cpp's
};

inline std::vector<Weapon> g_weapons;
inline std::vector<std::vector<uint8_t>> g_sums; //what each pack's files say, for the network game's version

//read.cpp
std::string Lower(std::string s);
void ReadWeapons(); //every pack's weapons folder's files, a pack after the other and sorted, into g_weapons
bool Installed(const Weapon& w); //of the installed pack

//weapons.cpp: the loadout menu's list (80585C80) has room for seven more guns, so the custom ones
//aren't kept in it. a game function that looks a key up there gets that one weapon in a free place
//while it runs (ge_loadout_info, ge_loadout_pick, ge_loadout_slot_name)
struct ListLend
{
	explicit ListLend(uint32_t key);
	~ListLend();
	ListLend(const ListLend&) = delete;
	ListLend& operator=(const ListLend&) = delete;
	uint32_t at{}; //the place lent, 0 none
};

//attachment.cpp: while ge_loadout_info runs, the loadout editor's rows of the secondary's attachment
struct AttachmentInfo
{
	AttachmentInfo(uint32_t item, uint32_t menu, uint32_t& key); //key: what the line is asked for, the attachment's for its row
	~AttachmentInfo();
	AttachmentInfo(const AttachmentInfo&) = delete;
	AttachmentInfo& operator=(const AttachmentInfo&) = delete;
	uint32_t at{}, was{}; //a text of the items' list changed meanwhile, 0 none
};

} //namespace ge::weapons
