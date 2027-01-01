//online: the hosts file, the server's live patch, client-owned players
#pragma once
#include "guest.h"
#include "manifest.h"
#include <utility>
#include <vector>

namespace ge
{

//net.cpp
void install_hosts();
void install_live_patch(); //the server's patch of the game's code is left out
uint32_t net_text(uint32_t hash); //a text the server's live patch gives (the welcome message's "%s"), 0 for the game's
bool net_custom_maps(); //the server's live patch has Find Game > Modded (custom_maps.part)
void install_blend_time(); //the others online are drawn to each update over a little more than the updates are apart
void install_command_time(); //a player's step online keeps the part of a millisecond its command cuts off
void net_command_filled(uint32_t input, uint32_t cmd); //after ge_command_fill: a joined console's commands spread out over WFC (input/look.cpp)
bool net_command_goes_out(); //this frame's command goes to the host (owned.cpp)
void net_frame(); //once a frame: the range a player's pitch is sent in
void net_trace_controller(uint32_t ctrl, uint32_t player, bool own); //GE_NETTRACE: a player's place and angles after its update
float net_pitch_range(); //how far up and down it goes to the others, radians
void install_ping(); //the scoreboard of a modded network game has every player's ping next to the name, the host sends them
bool show_ping();
uint32_t net_host_ping_ms(uint32_t ctrl); //on the host: the round trip of the controller's console in ms, 0 for the host's own, ~0 when unknown
void set_show_ping(bool on);
void net_write_number(PPCContext& c, uint32_t stream, uint32_t value, uint32_t most); //a ranged number 0..most into a player's state or a command (its stream)
uint32_t net_read_number(PPCContext& c, uint32_t stream, uint32_t most, uint32_t otherwise); //and back, otherwise when it can't be read

//estate.cpp
void estate_from_patch(const std::vector<std::pair<uint32_t, uint32_t>>& pokes, PatchState state); //the server's live patch's (address, word) pokes: Mr. White's Estate's parts we know get their sites (all of them when the manifest has it)
bool estate_poke(uint32_t at); //a poke into code done by estate.cpp
uint32_t estate_text(uint32_t hash); //its name's text, 0 for another hash
uint32_t estate_conflict_row(uint32_t& text); //Estate's level and its name's hash when the patch adds it to Conflict, 0 otherwise

//outpost.cpp
void outpost_from_patch(const std::vector<std::pair<uint32_t, uint32_t>>& pokes, PatchState state); //Outpost's Team Conflict spawns, when the patch (or its manifest) has them as we know them, get their sites
bool outpost_poke(uint32_t at); //a poke done by outpost.cpp
bool outpost_data(uint32_t at); //one of its table's or records' words: made, it is read from there

//stageedits.cpp
void install_stage_edits(); //the server's changes to the disc's level files, made as they load
uint32_t stage_edits_size(const std::vector<uint8_t>& first); //how long the whole file is by its first piece, 0 when it isn't one
void stage_edits_take(const std::vector<uint8_t>& file); //the server's, whole
void stage_edits_forget(); //it has none

//owned.cpp
void install_owned(); //client-owned players online
//hits.cpp
void install_hits(); //online the host puts hits on in the order they were fired, a dead attacker's refused
bool hits_poke(uint32_t at); //a live patch's word that does the same on a Wii host
void hits_player_written(uint32_t ctrl);
bool hits_damage(PPCContext& c); //ge_player_damage on the host: true when a hit is held, to be put on in the order it was fired
void hits_frame(PPCContext& c); //once a frame: the held hits whose time has come //ge_player_write on the host: where the player is, for checking hits on it
void owned_from_patch(int version); //net.cpp, the server's live patch has it (1, 2) or not (0)
void owned_command_fill(uint32_t input, uint32_t cmd); //after ge_command_fill (input/look.cpp)
bool owned_on(); //client-owned players in this network game
void owned_command_write(PPCContext& c, uint32_t cmd, uint32_t stream); //behind the game's part of a command (bunnyhop.cpp)
void owned_command_read(PPCContext& c, uint32_t cmd, uint32_t stream);
void owned_input(PPCContext& c, uint32_t ctrl, uint32_t cmd); //before ge_input_copy (input/look.cpp)
//character.cpp
const uint32_t kCharacterSetting = 0x7D01F010; //the Character row's setting (a choice), the game's own stop at 7D0100xx
const uint32_t kCharacterPage = 0x7D000DFA; //the Character page, made in mods/modmenu.cpp
const uint32_t kTextMapsCharacter = 0x4300F0C0; //"Map's Default", the pick that leaves the map's characters
void install_character(); //online characters: a player's pick goes to the others in a modded game
void character_frame(); //once a frame: the picks are forgotten outside a network game
void character_skins(PPCContext& c); //after ge_player_skin: the picks' skins load with the level
bool character_choice_text(PPCContext& c); //ge_choice_text and ge_choice_step for the Character row, false for another setting
bool character_choice_step(PPCContext& c);
void character_write(PPCContext& c, uint32_t ctrl, uint32_t stream); //behind a player's state: the skin the host gave it
void character_read(PPCContext& c, uint32_t ctrl, uint32_t stream);
void character_update(PPCContext& c, uint32_t ctrl); //after a controller's update: a pick that came late is given then
void character_menu_update(const PPCContext& c, uint32_t menu); //the menu's update: the Character page's turning model
uint32_t online_character(); //the pick, 0 for the map's
uint32_t online_player_controller(uint32_t not_this); //a network game's player that isn't that one (made this level), 0 for none
void set_online_character(uint32_t hash);
void character_from_patch(bool on); //net.cpp: the server's live patch has online characters (charsel/build.py), for the Shared Lobby
bool character_patch(); //it has, and this isn't a modded game: the picks go as the Wiis send them
} //namespace ge
