//TASLib, the private library: loaded at run time when it's beside the game, nothing happens without it
//the game offers it hooks and primitives (taslib_api.h), what it does with them is the library's
#pragma once
#include "guest.h"

union SDL_Event;
struct GeTasShot;
struct GeThing;
struct GeEdge;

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
bool tas_ui_open(); //a window of the library's own wants the cursor free
int tas_own_window(); //the library's own windows opened, closed and drawn (every turn of the renderer's loop, paced by their screens): ms to the next picture

//view.cpp: the player's view drawn turned from where they look (radians, the yaw to the right, the pitch down), the picture's only
void install_view();
void view_turn(float yaw, float pitch); //from the next draw on, 0 0 as they look
void view_camera(const float* eye, const float* look, float fov, float roll, bool body); //the picture from there instead, eye null: the player's again
bool view_from_camera(); //the picture being made is one of those: no hud in it
bool view_turning(); //a turned picture is being made (rt_trial: it can't wait for anything)
void view_quiet(bool on); //frames nobody sees (HostSetQuiet): no turned picture, the GP stays muted
bool view_unseen(); //they are now (any thread)
bool view_muted(); //the game's own draw behind a turned one: what it looks through isn't the picture's
void view_frame_drawn(); //ge_frame_draw is done

//world.cpp: the level as the game asks about it, on the game's thread (world_trace's company)
bool thing_trace(const PPCContext& c, uint32_t item, const float from[3], const float to[3]); //a thing (not the level) between two points
uint32_t level_things(GeThing* out, uint32_t max); //what a body may touch and people, only read
bool person_head(const PPCContext& c, uint32_t item, float at[3], float* radius); //a person's head sphere now (runs the game's code)
uint32_t level_edges(const PPCContext& c, const float at[3], float radius, GeEdge* out, uint32_t max); //what can be vaulted or climbed near a point

} //namespace ge
