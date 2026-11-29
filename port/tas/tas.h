//TASLib, the private library: loaded at run time when it's beside the game, nothing happens without it
//the game offers it hooks and primitives (taslib_api.h), what it does with them is the library's
#pragma once
#include "guest.h"

union SDL_Event;
struct GeTasShot;

namespace ge
{

//tas.cpp
void install_tas();
void install_shots(); //shots.cpp
bool tas_loaded();
bool lib_steering(); //the library says it may have a hand in play
void tas_frame(uint32_t frame); //once a frame
void tas_boundary(PPCContext& c); //between two frames on the game's thread (framerate.cpp)
void tas_controller(uint32_t ctrl); //the local controller's update starts (players.cpp)
void tas_shot(const GeTasShot& shot); //the local player's bullet (shots.cpp)
void shots_bullet_contact(uint32_t bullet, uint32_t contact); //a bullet meets a thing (custom.cpp)
void shots_npc_hit(uint32_t npc, uint32_t hit, float before); //a guard was hit, its health before (custom.cpp)
bool tas_input(int chan, ClassicState& s); //the raw pad: true when the library's replaced it
void tas_buttons(int chan, ClassicState& s); //the classic's filter, last
bool tas_pointer(int chan, float& x, float& y, bool& valid); //the remote's pointer (motion controls): true when the library's replaced it
uint32_t lib_fixed_rate(); //the rate the library holds the engine at, 0 none
bool lib_frames_as_drawn();
bool lib_mouse_taken(); //the mouse is the library's: it turns nothing and works no menu by itself
bool tas_event(const SDL_Event* e); //a window's key, the library's first (overlay.cpp)
bool tas_showing(); //the library has text up
void tas_draw(); //inside the overlay's ImGui frame
bool tas_ui_open(); //the library's own window wants the cursor free
int tas_own_window(); //the library's own window opened, closed and drawn (every turn of the renderer's loop, paced by its screen): ms to its next picture

} //namespace ge
