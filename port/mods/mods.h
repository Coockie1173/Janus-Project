//mods: loose level files, the Mods and Level Select menus, a level's picture, custom weapons
#pragma once
#include "guest.h"
#include <memory>

namespace ge
{

//modmenu.cpp
bool modded_lobby(); //network games are the ones of the PC Port Only Lobby
void install_mods_menu(); //after install_mods
void mods_menu_frame(PPCContext& c); //once a frame, on the game's thread
uint32_t mods_menu_text(uint32_t hash); //the characters of one of the Mods menu's texts, 0 for any other
std::string mod_shown_name(const std::string& file); //a mod level's name in the menus, from its file's
bool custom_start_row(uint32_t row); //the menu row is 007 Custom's "Start Mission"
bool level_loads(uint32_t hash); //not one of the disc's levels that end the game as they load
std::string map_shown_name(const std::string& file, int& mode); //a multiplayer level's map ("Airfield") and which gamemode it is for, -1 for none
const char* map_mode_name(int mode);
const int kMapModeCount = 8;

//mods.cpp
void install_mods();
float world_trace(const PPCContext& c, const float start[3], const float way[3]); //the first hit of the level's collision along way from start, 0 to 1 of it, negative for none. on the game's thread
//a level among the mods: its file's hash, name and path, and the gamemode folders it is in, a bit each (0: only in its pack's folder itself)
struct ModLevel { uint32_t hash; std::string name; std::string path; uint32_t modes; };
const int kModeCount = 8; //the online gamemodes, each a folder in a pack's folder
extern const char* const kModeFolders[kModeCount];
const std::vector<ModLevel>& mod_levels(); //the installed pack's
const std::vector<ModLevel>& mod_files(); //every mod of the installed pack
const std::vector<ModLevel>& disc_levels(); //every level the disc has (mt_ and mpt_ files), the ones no menu leads to as well. no path
const std::string& mods_folder(); //the installed pack's folder, empty when there's none
std::string mod_side_file(const ModLevel& mod, const char* extension); //mt_yard.png for mt_yard.edb, next to it or in its pack's folder
//the modpacks: a folder or a zip each in modpacks/, "default" first, "Vanilla" last. one is installed at a time
int modpack_count();
int modpack_active(); //-1 when there are none
const std::string& modpack_name(int pack);
const std::string& modpack_folder(int pack);
const std::vector<ModLevel>& modpack_levels(int pack);
const std::vector<ModLevel>& modpack_files(int pack);
bool modpack_vanilla(int pack); //the pack "Vanilla": no folder, no files, the game's own maps online. true for modpack_online too
int modpack_online(); //the last pack, Find Game (Modded)'s maps: no folder of its own and empty until they are here. -1 without room for it
bool modpack_online_fill(const PPCContext& c, const std::vector<std::string>& folders); //its files, a folder a map. on the game's thread, once
void modpack_select(int pack); //its files in place of the installed pack's. in the menus, on the game's thread
bool modpack_serves(int pack, uint32_t hash); //the game gets that pack's file of the hash now, whichever pack is installed

//filelist.cpp
//a row of one of the game's lists of files: the size that stays loaded, hash, version, flags,
//where it starts in the list's .000 (and which .00N), its name
struct ListRow { uint32_t size{}, hash{}, version{}, flags{}; std::vector<std::pair<uint32_t, uint32_t>> places; std::string name; };
struct FileList { std::vector<ListRow> rows; uint16_t buildType{}, lists{}; };
bool file_list_read(const std::vector<uint8_t>& bin, FileList& list); //a list file's bytes, false when it isn't one
std::shared_ptr<std::vector<uint8_t>> file_list_write(const FileList& list);
uint32_t game_file_list(const char* file); //the game's copy of a list ("filelist.bin", "file_com.bin"), 0 until it has read it
uint32_t game_file_list_bytes(uint32_t list, const std::vector<ListRow>& more); //the memory game_file_list_add needs
void game_file_list_add(uint32_t list, std::vector<ListRow> more, uint32_t block); //new rows into the game's copy, which moves to the block
int game_file_list_set(uint32_t list, const ListRow& row); //the row of its hash in the game's copy: -1 none, 1 the file is loaded now (it keeps what it has)

//unzip.cpp
bool unzip_pack(const std::string& zip, const std::string& folder); //a modpack's zip into its folder, when it changed
bool unzip_into(const std::string& zip, const std::string& folder); //any zip into a new folder (the updater)

bool unzip_folder(const std::string& zip, const std::string& folder); //a zip into a new folder, a folder around everything too

//onlinemaps.cpp
enum class OnlineMaps { kIdle, kBusy, kFailed, kHere, kReady, kNoRoom }; //kHere: downloaded, the game doesn't have them yet
void online_maps_get(); //the maps of Find Game (Modded) are downloaded, on a thread. again after it failed
OnlineMaps online_maps_state();
void online_maps_served(bool ok); //the game has them, or there was no room
std::string online_maps_says(); //how far it is, for the menu
std::vector<std::string> online_maps_folders(); //a folder a map
uint32_t online_maps_version(); //of a network game with them, the console's number

//pictures.cpp
void install_pictures(); //after install_mods
void pictures_shoot(); //F12: the picture on screen becomes the loaded mod level's .png
bool pictures_hiding(); //the hud and the gun are left out for a picture
void pictures_frame(); //once a frame on the game's thread
std::string pictures_draw(); //on the renderer's thread before the overlay, what to say when a picture was made
void pictures_file(uint32_t hash, uint32_t file); //a file (the game's object for it) was given its memory
uint32_t front_end_file(); //the menus' file (fe_main) in memory, 0 while it isn't
uint32_t front_end_texture(uint32_t hash, uint32_t& sides); //one of its textures in memory (its header, the pixels at +0x80) and its width << 16 | height, 0 when it isn't there

//weapons/weapons.cpp
void install_custom_weapons(); //after install_mods and before install_mods_menu (its version has them): the weapons of every pack's weapons/
void custom_weapons_frame(PPCContext& c); //once a frame, on the game's thread
std::string file_name(uint32_t hash); //the disc's file of that hash ("mt_dam.edb"), empty when there is none
bool disc_game_file(uint32_t hash, std::vector<uint8_t>& out); //the disc's own file of that hash, whole (not a mod's)
bool game_file(uint32_t hash, std::vector<uint8_t>& out); //the file of that hash the game gets now, whole: the installed pack's, or the disc's
uint32_t custom_weapon_text(uint32_t hash); //the characters of a custom weapon's name or about, 0 for any other
bool custom_weapon(uint32_t id); //the inventory id is one of the custom weapons'
int custom_weapon_count(); //every pack's custom weapons, by their number
uint32_t custom_weapon_id(int n);
const char* custom_weapon_name(int n);
int custom_weapon_pack(int n);
bool custom_weapon_drawn(int n); //its gun is drawn right outside a network game: its own file is the one the game gets
const std::vector<uint8_t>& custom_weapons_sum(); //what the installed pack's files say, for the network game's version

//characters.cpp
void install_custom_characters(); //after install_mods: the characters of every pack's characters/
void custom_characters_frame(PPCContext& c); //once a frame, on the game's thread
int custom_character_count(); //the installed pack's characters there are rows for, after the game's on the Character page
uint32_t custom_character_hash(int n);
uint32_t custom_character_find(const std::string& what); //the installed pack's character by name, .txt name or body file hash, 0 for none
uint32_t custom_character_row(uint32_t hash); //its row of the character sheet, 0 for one that isn't ours
uint32_t custom_character_text(uint32_t hash); //the characters of a custom character's name, 0 for any other
const std::vector<uint8_t>& custom_characters_sum(); //what the installed pack's character files say, for the network game's version

//weapons/preview.cpp
void install_weapon_previews(); //after install_custom_weapons: the loadout menu shows each gun turning in place of its picture
int64_t weapon_gun_of_key(uint32_t key); //the gun a weapon's key is drawn with, -1 for none. on the game's thread
bool weapon_picture(int64_t gun, float angle, int w, int h, std::vector<uint8_t>& rgba); //that gun turned by angle, w x h RGBA. any thread

//weapons/loadout.cpp
void install_loadout_panel(); //the game's own pictures of a loadout are left out
void loadout_menu_update(const PPCContext& c, uint32_t menu); //the menu's update, on the game's thread: what the chosen loadout has
bool loadout_panel_showing(); //on the renderer's thread
void loadout_panel_draw(); //inside the overlay's frame

//weapons/attachment.cpp
void install_secondary_attachment(); //the loadout editor has a row and a page for the secondary weapon's attachment
void secondary_attachment_frame(const PPCContext& c); //once a frame, on the game's thread
void secondary_attachment_check(const PPCContext& c, uint32_t menu, uint32_t item); //after a pick: none when the secondary can't carry it
uint32_t secondary_attachment_text(uint32_t hash); //the characters of one of its texts, 0 for any other
} //namespace ge
