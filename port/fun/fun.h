//the settings menu's For Fun page: bunnyhopping and the weapon randomizer
#pragma once
#include "guest.h"

namespace ge
{

//randomizer.cpp
void install_randomizer();
bool weapon_randomizer(); //for fun, the campaign's weapons and the guards' guns are random, with a random attachment
void set_weapon_randomizer(bool on);
bool no_attachment_limit(); //experimental, the randomizer's weapons may have more than one attachment
void set_no_attachment_limit(bool on);
int forced_weapon(); //for fun, everyone gets this weapon in the campaign: 0 none, else 1 + its place in the list
void set_forced_weapon(int weapon);
int forced_weapon_count(); //"Off" and the weapons
const char* forced_weapon_name(int weapon);
void cycle_weapons(const PPCContext& c, uint32_t controller); //GE_CYCLE_WEAPONS: every weapon taken out in turn, from ge_weapon_input
uint32_t forced_weapon_id(); //its id, 0 for none
bool forced_weapon_offered(int weapon); //in the list now: not a custom one of a pack that's off
bool randomizer_pack(int pack); //that modpack's custom weapons are among the randomizer's and the forced ones
void set_randomizer_pack(int pack, bool on);
std::string randomizer_packs_off(); //the packs that are off, for the settings file
std::string randomizer_pack_weapons(int pack); //its weapons' names, for the menu

//bunnyhop.cpp
void install_bunnyhop();
bool bunnyhop(); //for fun, the player hops by itself and strafing in the air adds speed
void set_bunnyhop(bool on);
void bunnyhop_look(PPCContext& c, uint32_t controller); //after ge_look_apply, the body's step is ours
void bunnyhop_apply(uint32_t controller); //after a controller's update: the local one's offline, every one's online
void bunnyhop_stop(uint32_t controller, float y); //it was teleported to this height: no speed, and the fall starts there
void bunnyhop_command(uint32_t command); //a command of this console's was filled: the jump key goes in
#ifdef GE_HL_CROUCH
uint32_t bunnyhop_crouch(uint32_t controller); //before ge_action_update: half-life's crouch, what the buttons were
void bunnyhop_crouch_done(uint32_t controller, uint32_t kept); //after it
#endif
uint32_t bunnyhop_input(uint32_t controller, uint32_t command); //before ge_input_copy: the key is the controller's
void bunnyhop_input_done(uint32_t command, uint32_t kept); //after it, with what bunnyhop_input gave
void bunnyhop_write(PPCContext& c, uint32_t stream, bool rules); //the host's rules behind its own player's state
void bunnyhop_read(PPCContext& c, uint32_t stream);
bool bunnyhop_now(); //on for this game: the menu's, the host's online
bool bhop_locked(); //a joined modded network game: the host's settings are the ones played by
bool bhop_map_locked(); //the level has a preset of its own: bhop_locked() is true, for the level's time
bool bhop_prestrafe_now();
bool bhop_custom_now(); //on for this game and a rule isn't its default: the level timer flashes grey
float bhop_value_now(int which);
void bunnyhop_buttons(const ClassicState& s); //the jump key, as the pad was read
bool bunnyhop_speed(float& speed); //the speedometer's, false with it and bunnyhopping off or nobody in play
//the local player's hop as the last step left it: its speed, whether it's ours, the air's rules
struct BhopMotion { bool active, inAir; float velX, velZ, airCap, airAccel, wishSpeed, maxSpeed, deadZone, dt; };
bool bunnyhop_motion(BhopMotion& m); //false with bunnyhopping off or no local player hopping
bool speedometer_cheat(); //cheat, the speedometer shows without bunnyhopping
void set_speedometer_cheat(bool on);
enum { kBhopSpeed, kBhopHeight, kBhopGravity, kBhopAirCap, kBhopAirAccel, kBhopWish, kBhopMax, kBhopFall, kBhopDrop, kBhopGroundAccel, kBhopFriction, kBhopValueCount };
struct BhopValue { const char* label; const char* hint; const char* env; const char* launch; float value, lo, hi, by; int decimals; float initial = 0; };
BhopValue& bhop_value(int which); //its tunables, by the enum above
void bhop_defaults(); //every tunable and rule back to its own
bool bhop_prestrafe(); //half-life's ground move on the floor, so turning while strafing gains speed there too
void set_bhop_prestrafe(bool on);
#ifdef GE_HL_CROUCH
bool bhop_crouch(); //half-life's crouch: held, in the air the legs come up
bool bhop_crouch_now();
void set_bhop_crouch(bool on);
#endif
bool bhop_hover(); //a crouch or a fall's start in the air stops the fall, as in the game
bool bhop_hover_now();
void set_bhop_hover(bool on);
bool bhop_ledge(); //falling onto a ledge's edge with the key held hops, where it would slide off
bool bhop_ledge_now();
void set_bhop_ledge(bool on);

} //namespace ge
