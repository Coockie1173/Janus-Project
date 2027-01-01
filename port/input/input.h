//keyboard and mouse: mouse look, the menus' cursor, the bound keys in the game's prompts, weapon slots
#pragma once
#include "guest.h"

namespace ge
{

//input.cpp
void install_mouse();
void mouse_frame(uint32_t frame);
void mouse_applied(uint32_t frame); //the mouse turned something this frame, its motion was taken
bool mouse_on_stick(); //the mouse goes on the right stick (a joined network game)
const float kRadPerPixel = 0.0022f; //what a pixel of mouse turns at sensitivity 1
void mouse_capture(bool on);
const float kMouseSensMax = 5.0f;
float mouse_sens(); //1 is the default, 0 no mouse look
void set_mouse_sens(float s);
int mouse_mode(); //0 auto, 1 direct, 2 stick
void set_mouse_mode(int m);
uint32_t local_controller(); //0 when there's none (menus, loading)
bool local_player_state(uint32_t& state); //the controller's +0x704 for the local player
bool local_cutscene_locked(); //state 0x22 with the view and the aim both the cutscene's
bool local_in_cutscene(); //state 0x22, whatever the cutscene leaves the player
bool mouse_invert();
void set_mouse_invert(bool on);
const float kAdsSensMin = 0.05f, kAdsSensMax = 2.0f;
float ads_sens(); //the mouse's sensitivity aiming down the sight, times the normal one
void set_ads_sens(float s);
bool local_aim_blend(float& blend); //how far the local player is aimed, 0 to 1
//a scope over the Shared Lobby: the command goes to the host without the aim (input/look.cpp)
struct ScopeHidden { bool on; uint32_t pressed, held, stick[2]; };
ScopeHidden scope_command_hide(uint32_t cmd); //before ge_command_write
void scope_command_restore(uint32_t cmd, const ScopeHidden& h); //after it
bool aim_lock(); //a press of aim stays aimed until the next
void set_aim_lock(bool on);
const char* local_look_name(); //what the mouse does in that state, "view", "aim", "locked" or "cheat"
bool mouse_everywhere(); //cheat, mouse look in every player state
void set_mouse_everywhere(bool on);
bool joined_game();
bool network_game(); //hosted or joined
bool multiplayer_game(); //a network game or a split screen level, not the campaign
bool sprint_key(); //the sprint key is down this frame

//motion.cpp
void install_motion();
void motion_frame(); //once a frame
bool motion_controls(); //the remote and nunchuk, the mouse points
void set_motion_controls(bool on);
bool wii_remote_rumble(); //a real wii remote rumbles when the game asks
void set_wii_remote_rumble(bool on);
float wii_sensor_bar(); //where the sensor bar is from the screen's middle, in % of its height: less than 0 above, more below
void set_wii_sensor_bar(float percent);
bool shake_recenter(); //a gesture of the remote pulls the cursor to the middle for a second, as on the wii
void set_shake_recenter(bool on);
const float kSensorBarWii = 12.5f, kSensorBarMax = 40.0f; //a wii's, above or below; the menu's farthest

//lean.cpp
void install_lean();
void lean_buttons(int chan, const ClassicState& s); //Extra 7 and 8 tilt the remote, in the classic's filter
//a modded network game: the lean goes behind the command, its +0x28 is the mouse's pitch there
void lean_command_fill(uint32_t cmd); //after the game's fill, before the turn goes in
void lean_command_write(PPCContext& c, uint32_t cmd, uint32_t stream);
void lean_command_read(PPCContext& c, uint32_t cmd, uint32_t stream);
float lean_of_command(uint32_t cmd); //for the controller's +0x528 after ge_input_copy

//prompts.cpp
std::string game_text(const PPCContext& c, uint32_t hash); //one of the game's texts, empty when it has none
void install_prompts();

//keyboard.cpp
void install_keyboard();
void keyboard_frame(); //once a frame
bool keyboard_showing(); //the game's on-screen keyboard is up and takes the keys
bool keyboard_event(const SDL_Event* e); //the game's on-screen keyboard is up: true for a key typed on it
bool loadout_name(uint32_t from, std::vector<uint16_t>& name); //a long loadout name kept at from, unpacked. false for anything else

//pointer.cpp
void install_pointer();
void pointer_frame(uint32_t frame); //once a frame
bool menu_cursor(float& x, float& y, bool& left); //the cursor in the menus' screen of 640 by 448, false when it isn't free

//weapons.cpp
void install_weapons();
void weapon_buttons(ClassicState& s); //a slot's key, in the classic's filter
} //namespace ge
