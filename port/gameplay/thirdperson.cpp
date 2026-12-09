//third person: the game's own, a debug switch left in. the player's +0xC7D is first person (set
//to 1 when the player is made, fn_8012E3A0), read by PlayerCamera (80137690) for where the eye
//goes and by fn_8012FA50 for which model is shown: Bond's body (01020017) or the arms (01020016)
//
//the switch is in the moving state's update (fn_8010A260, at 8010A5F0): with the byte at
//806EBAE8 set (.sbss, never written) a press puts the aim down (fn_801220C0) and flips the flag
//through its setter, fn_8012FA40 (player, first person). the same two calls are made here, from
//after the local controller's update, whenever the flag isn't what the option says. the game
//only sets it back to 1 itself in fn_801576C0 (a state left), which this undoes next frame
//
//GE_THIRD_PERSON=1 on
#include "ge.h"
#include <atomic>
#include <cstdlib>
#include <string>

namespace ge
{
namespace
{
const uint32_t kFirstPerson = 0xC7D, kPlayerState = 0x704;
const uint32_t kAimDownFn = 0x801220C0, kSetFirstPersonFn = 0x8012FA40;

std::atomic<bool> g_third_person{false};
PPCFunc g_aim_down = nullptr, g_set_first_person = nullptr;

//the states the player moves themselves in, as in noclip.cpp: the switch is only made in those
bool Free(uint32_t state) { return state == 0 || state == 2 || state == 3 || state == 4; }
} //namespace

bool third_person() { return g_third_person; }
void set_third_person(bool on) { g_third_person = on; }

void third_person_apply(PPCContext& c, uint32_t ctrl)
{
	if (!guest_ptr(ctrl) || !guest_ptr(ld32(ctrl + 4)) || network_game()) return;
	const bool first{ ld8(ctrl + kFirstPerson) != 0 };
	if (first != g_third_person || !Free(ld32(ctrl + kPlayerState))) return;
	PPCContext call{ c };
	call.r[3] = ctrl;
	g_aim_down(call);
	call = c;
	call.r[3] = ctrl;
	call.r[4] = first ? 0 : 1;
	g_set_first_person(call);
}

void install_third_person()
{
	if (std::string saved = saved_setting("GE_THIRD_PERSON", "LAUNCH_THIRDPERSON"); !saved.empty()) g_third_person = std::atoi(saved.c_str()) != 0;
	g_aim_down = ppc_lookup(kAimDownFn);
	g_set_first_person = ppc_lookup(kSetFirstPersonFn);
	if (!g_aim_down || !g_set_first_person) rt_die("goldeneye: the third person switch is not in this build");
}

} //namespace ge
