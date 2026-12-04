//hits online: retail already lets the shooter decide. with the network game object's +0x40 set
//(check_ 805D5460, sent to everyone in the match info, ge_match_info_write: set in every retail game
//seen) ge_player_hurt (80103130) hurts only where the shooter is this console's player: a joined
//console's own bullet meets someone on its own screen, it calls ge_player_damage, which sends the
//host a damage message (+0x10 the hurt one, +0x14 the attacker, +0x18 one is known, +0x1C the kind,
//+0x20 the damage, +0x24 the yaw), and the host's ge_damage_message (801DF000) puts it on the player
//- the kinds (ge_player_hit 80102530): 0 a bullet, 1 in the head, 2 a melee, 3 a melee in the head
//  in some modes, 4 a missile; PlayerLand's fall 12
//- the host refused a melee from an attacker it has dead (+0x704 5, or health +0x3A8 at most
//  806F001C, 0.1), never a shot: two players who shot each other both died, the host's shot killed
//  the joiner at once and the joiner's, sent before it heard, killed the host half a round trip
//  later. here a dead attacker's shot is refused too (kinds 0..3), what's in flight from a missile
//  isn't. the first hit the host has wins
//- a Wii host does the same with two words of a live patch: 801DF104 cmplwi r0, 3 (28000003) and
//  801DF108 bgt (41810028) in place of cmplwi r0, 2 and bne
//GE_NET_TRADES=1 leaves the game's rule, GE_TRACEHITS=1 logs each damage message the host takes
#include "ge.h"
#include <cstdlib>

namespace ge {

namespace
{

const uint32_t kNetHost{ 0x805D5470 }; //the game's server, set while hosting
const uint32_t kMsgVictim{ 0x10 }, kMsgAttacker{ 0x14 }, kMsgHasAttacker{ 0x18 }, kMsgKind{ 0x1C }, kMsgDamage{ 0x20 };
const uint32_t kKindMeleeHead{ 3 }; //the last kind a dead attacker can't hurt with
const uint32_t kPlayerById{ 0x80103030 }; //(r3 an entity id) -> its controller, 0 for none
const uint32_t kCtrlState{ 0x704 }, kStateDead{ 5 }, kCtrlHealth{ 0x3A8 };
const uint32_t kDeadHealth{ 0x806F001C }; //at most this much health is dead to the game's own check
const uint32_t kPatchCheck[]{ 0x801DF104, 0x801DF108 }; //the live patch's two words

PPCFunc orig_damage_message{ nullptr }, player_by_id{ nullptr }, orig_hit{ nullptr };
bool g_trace{ false }, g_trades{ false };

uint32_t PlayerById(PPCContext& c, uint32_t id)
{
	PPCContext call{ c };
	call.r[3] = id;
	player_by_id(call);
	return guest_ptr(call.r[3]) ? call.r[3] : 0;
}

//(r3 the message)
void DamageMessage(PPCContext& c)
{
	const uint32_t msg{ c.r[3] };
	if (!guest_ptr(msg) || !ld32(kNetHost))
	{
		orig_damage_message(c);
		return;
	}
	const uint32_t kind{ ld32(msg + kMsgKind) };
	const uint32_t attacker{ ld8(msg + kMsgHasAttacker) ? PlayerById(c, ld32(msg + kMsgAttacker)) : 0 };
	const bool dead{ attacker && (ld32(attacker + kCtrlState) == kStateDead || ldf(attacker + kCtrlHealth) <= ldf(kDeadHealth)) };
	const bool refused{ !g_trades && dead && kind <= kKindMeleeHead };
	if (g_trace)
	{
		const uint32_t victim{ PlayerById(c, ld32(msg + kMsgVictim)) };
		rt_log("goldeneye: hits: frame %u damage message %.2f (kind %u) to %08X (health %.2f) by %08X%s%s", ld32(kFrameCount), ldf(msg + kMsgDamage), kind,
			victim, victim ? ldf(victim + kCtrlHealth) : 0.0f, attacker, dead ? " (dead)" : "", refused ? ": refused" : "");
	}
	if (!refused) orig_damage_message(c);
}

//(player, the hit) GE_TRACEHITS: what met whom, and the health it left
void Hit(PPCContext& c)
{
	const uint32_t player{ c.r[3] }, hit{ c.r[4] };
	const uint32_t thing{ guest_ptr(hit) ? ld32(hit + 0x30) : 0 };
	const float before{ guest_ptr(player) ? ldf(player + kCtrlHealth) : 0.0f };
	orig_hit(c);
	if (guest_ptr(player))
		rt_log("goldeneye: hits: frame %u %08X met by %08X (its class %08X, shooter %08X) bits %03X, health %.2f -> %.2f", ld32(kFrameCount), player, thing,
			guest_ptr(thing) && guest_ptr(ld32(thing)) ? ld32(ld32(thing)) : 0, guest_ptr(thing) ? ld32(thing + 0x410) : 0, guest_ptr(hit) ? ld32(hit + 0x3C) & 0x1FF : 0, before, ldf(player + kCtrlHealth));
}

} //namespace

bool hits_poke(uint32_t at)
{
	return at == kPatchCheck[0] || at == kPatchCheck[1];
}

void install_hits()
{
	g_trace = std::getenv("GE_TRACEHITS") != nullptr;
	g_trades = std::getenv("GE_NET_TRADES") != nullptr;
	player_by_id = ppc_lookup(kPlayerById);
	orig_damage_message = ppc_hook("ge_damage_message", DamageMessage);
	if (g_trace) orig_hit = ppc_hook("ge_player_hit", Hit);
	if (!player_by_id || !orig_damage_message) rt_die("goldeneye: ge_damage_message is not hooked or fn_80103030 isn't in this build");
}

} //namespace ge
