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
//  isn't, unless it was fired before the attacker's death was
//- who shot first: every hit has the time it was fired, the host's own now, a joiner's when it came
//  less half its console's round trip (the connection's, net_host_ping_ms). a hit that would kill
//  (its damage, a little more, at least the health and armour left) waits on the host until the hurt
//  one's own shot of before then would have come too (half the hurt one's round trip and kMargin,
//  kMostHeld at most), and held hits go on by the time they were fired. so of two who shoot each
//  other the one who fired first kills, the other's comes from the dead and is refused, not the one
//  with the lower ping. a hit that comes too late anyway, fired before the death of the one who
//  fired it, still hurts: both die
//- a Wii host does the same with the netcode live patch (netcode/hits.py): a cave at 80494000 and
//  branches at 80103298 (the host's own hit), 801DF140 (a damage message), 801DF108 (retail's melee
//  check) and 802929A0 (the main loop: what's due). the first patch's two words (801DF104, 801DF108)
//  are known too
//- lag compensation: a joiner's hits are its own screen's already (it sees the others a round trip
//  and the blend in the past, and shoots there). the host only checks them: it keeps every player's
//  place for kWindow (each state it writes, ge_player_write) and every joiner's shots (message 0x21,
//  ge_shot_message: +0x10 the shooter, +0x14 from, +0x20 the direction), and a bullet's hit (kinds 0
//  and 1) stands when one of the attacker's shots of that time passed within reach of where the hurt
//  one was at some moment of it (a body from its feet to kBodyTop, kReach plus a little a metre for
//  the spread). none: refused. no shot or no places kept: taken, nothing to go by
//kill trades are on (the game's rule, asked back: both die, nothing held), GE_NET_TRADES=0 refuses the dead's
//shots and holds a killing hit for the other's earlier one as above, GE_NET_LAGCHECK=0 takes every hit, GE_DEV_SHOTOFF=radians turns the
//shots kept (a test: every hit refused, dev builds only), GE_TRACEHITS=1 logs each
//damage message the host takes and how near its best shot passed
#include "ge.h"
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <algorithm>
#include <deque>
#include <unordered_map>
#include <vector>

namespace ge {

namespace
{

const uint32_t kNetHost{ 0x805D5470 }; //the game's server, set while hosting
const uint32_t kMsgVictim{ 0x10 }, kMsgAttacker{ 0x14 }, kMsgHasAttacker{ 0x18 }, kMsgKind{ 0x1C }, kMsgDamage{ 0x20 };
const uint32_t kKindMeleeHead{ 3 }; //the last kind a dead attacker can't hurt with
const uint32_t kKindHead{ 1 }; //the last of a bullet's kinds
const uint32_t kPlayerById{ 0x80103030 }; //(r3 an entity id) -> its controller, 0 for none
const uint32_t kPlayerDamage{ 0x801032C0 }; //ge_player_damage, through its hook
const uint32_t kCtrlState{ 0x704 }, kStateDead{ 5 }, kCtrlHealth{ 0x3A8 };
const uint32_t kDeadHealth{ 0x806F001C }; //at most this much health is dead to the game's own check
const uint32_t kPatchSites[]{ 0x801DF104, 0x801DF108, 0x80103298, 0x801DF140, 0x802929A0 }; //the live patches' words outside a cave
const uint32_t kPatchCave{ 0x80494000 }, kPatchCaveEnd{ 0x80494AA8 };

const uint32_t kMsgShooter{ 0x10 }, kMsgFrom{ 0x14 }, kMsgDirection{ 0x20 };
const uint32_t kCtrlEntity{ 0x4 }, kEntityPlace{ 0xF8 };
const double kWindow{ 0.6 }; //seconds of places and shots kept: the most lag a hit is checked over
const float kBodyTop{ 1.8f }, kReach{ 0.9f }, kSpread{ 0.04f }; //metres, and metres more a metre away
const float kNothing{ -1.0f };
const uint32_t kCtrlArmour{ 0x5E8 };
const double kMargin{ 0.03 }, kMostHeld{ 0.25 }; //seconds a killing hit waits more than half the hurt one's round trip, and at most
const float kKillish{ 1.25f }; //a hit this much bigger would kill: held

PPCFunc orig_damage_message{ nullptr }, player_by_id{ nullptr }, orig_hit{ nullptr }, orig_shot_message{ nullptr }, player_damage{ nullptr };
bool g_trace{ false }, g_trades{ true }, g_check{ true };

struct Place { double t; float p[3]; };
struct Shot { double t; float from[3], dir[3]; };
std::unordered_map<uint32_t, std::deque<Place>> g_places; //by the controller, the host's
std::unordered_map<uint32_t, std::deque<Shot>> g_shots;

//a hit ge_player_damage puts on later: its arguments, when it was fired and when it goes on
struct Held { uint32_t victim, attacker, kind; float damage, yaw; double fired, due; };
std::vector<Held> g_held; //by the time fired
std::unordered_map<uint32_t, double> g_deaths; //by the controller: when the hit that killed it was fired
double g_fired{ -1 }; //the time the damage message being taken was fired, -1 for the host's own hit
bool g_putting{ false }; //a held hit is going on

double Now()
{
	using namespace std::chrono;
	return duration<double>(steady_clock::now().time_since_epoch()).count();
}

template <class T> void Trim(std::deque<T>& d, double now)
{
	while (!d.empty() && d.front().t < now - kWindow) d.pop_front();
}

//how near a shot (a ray) passes a body standing at p: three points up it
float Nearest(const Shot& s, const float p[3])
{
	const float len{ std::sqrt(s.dir[0] * s.dir[0] + s.dir[1] * s.dir[1] + s.dir[2] * s.dir[2]) };
	if (!(len > 0)) return 1e9f;
	const float d[3]{ s.dir[0] / len, s.dir[1] / len, s.dir[2] / len };
	float best{ 1e9f };
	for (float up : { 0.3f, 0.9f, 1.5f })
	{
		const float v[3]{ p[0] - s.from[0], p[1] + up * (kBodyTop / 1.8f) - s.from[1], p[2] - s.from[2] };
		const float along{ v[0] * d[0] + v[1] * d[1] + v[2] * d[2] };
		if (along < 0) continue; //behind the gun
		const float off[3]{ v[0] - d[0] * along, v[1] - d[1] * along, v[2] - d[2] * along };
		const float miss{ std::sqrt(off[0] * off[0] + off[1] * off[1] + off[2] * off[2]) - kSpread * along };
		if (miss < best) best = miss;
	}
	return best;
}

//(attacker, the hurt one) how near the attacker's best shot of the window passed (0 through it):
//kNothing when there's nothing to go by
float BestMiss(uint32_t attacker, uint32_t victim, double now)
{
	auto shots{ g_shots.find(attacker) };
	auto places{ g_places.find(victim) };
	if (shots == g_shots.end() || places == g_places.end()) return kNothing;
	Trim(shots->second, now);
	Trim(places->second, now);
	if (shots->second.empty() || places->second.empty()) return kNothing;
	float best{ 1e9f };
	for (const Shot& s : shots->second)
		for (const Place& p : places->second)
			if (p.t <= s.t + 0.05) best = std::fmin(best, Nearest(s, p.p)); //where it was up to the shot, and a little after
	return std::fmax(best, 0.0f);
}

bool Dead(uint32_t ctrl)
{
	return ld32(ctrl + kCtrlState) == kStateDead || ldf(ctrl + kCtrlHealth) <= ldf(kDeadHealth);
}

//half the controller's console's round trip in seconds, 0 for the host's own or unknown
double HalfTrip(uint32_t ctrl)
{
	const uint32_t ms{ net_host_ping_ms(ctrl) };
	return ms == ~0u ? 0 : std::min(ms * 0.0005, kWindow);
}

//(the attacker, when its hit was fired) dead by then: killed before it fired, or dead some other way
bool DeadWhenFired(uint32_t attacker, double fired)
{
	if (!attacker || !Dead(attacker))
	{
		g_deaths.erase(attacker);
		return false;
	}
	auto death{ g_deaths.find(attacker) };
	return death == g_deaths.end() || fired >= death->second;
}

//a hit on, now
void Put(PPCContext& c, const Held& h)
{
	if (!guest_ptr(h.victim) || (h.attacker && !guest_ptr(h.attacker)) || Dead(h.victim)) return; //killed by one fired before
	if (!g_trades && h.kind <= kKindMeleeHead && DeadWhenFired(h.attacker, h.fired))
	{
		if (g_trace) rt_log("goldeneye: hits: frame %u a held hit on %08X by %08X refused, fired after its death", ld32(kFrameCount), h.victim, h.attacker);
		return;
	}
	const bool was{ Dead(h.victim) };
	PPCContext call{ c };
	call.r[3] = h.victim;
	call.r[4] = h.attacker;
	call.r[5] = h.kind;
	call.f[1] = h.damage;
	call.f[2] = h.yaw;
	g_putting = true;
	player_damage(call);
	g_putting = false;
	if (!was && Dead(h.victim)) g_deaths[h.victim] = h.fired;
	if (g_trace) rt_log("goldeneye: hits: frame %u a hit of %.2f on %08X by %08X fired %.3f s ago goes on%s", ld32(kFrameCount), h.damage, h.victim, h.attacker, Now() - h.fired, !was && Dead(h.victim) ? ": a kill" : "");
}

//every held hit fired before then, or due by now when then is negative
void PutHeld(PPCContext& c, double before)
{
	const double now{ Now() };
	while (!g_held.empty())
	{
		//the first fired goes on first: the due ones and the ones fired before them
		auto due{ std::find_if(g_held.begin(), g_held.end(), [&](const Held& h) { return h.due <= now || h.fired < before; }) };
		if (due == g_held.end()) break;
		const Held h{ g_held.front() };
		g_held.erase(g_held.begin());
		Put(c, h);
	}
}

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
	const double fired{ Now() - (attacker ? HalfTrip(attacker) : 0) };
	const bool dead{ attacker && Dead(attacker) };
	bool refused{ !g_trades && kind <= kKindMeleeHead && DeadWhenFired(attacker, fired) };
	float miss{ kNothing };
	const uint32_t victimCtrl{ PlayerById(c, ld32(msg + kMsgVictim)) };
	if (!refused && g_check && attacker && attacker != local_controller() && kind <= kKindHead && victimCtrl)
	{
		miss = BestMiss(attacker, victimCtrl, Now());
		if (miss > kReach) refused = true;
	}
	if (g_trace)
	{
		const uint32_t victim{ victimCtrl };
		char near[48]{ "" };
		if (miss >= 0) std::snprintf(near, sizeof near, ", its best shot %.2f m off", miss);
		else if (attacker) std::snprintf(near, sizeof near, ", nothing to check by (%zu shots, %zu places)", g_shots[attacker].size(), g_places[victimCtrl].size());
		rt_log("goldeneye: hits: frame %u damage message %.2f (kind %u) to %08X (health %.2f) by %08X fired %.3f s ago%s%s%s", ld32(kFrameCount), ldf(msg + kMsgDamage), kind,
			victim, victim ? ldf(victim + kCtrlHealth) : 0.0f, attacker, Now() - fired, dead ? " (dead)" : "", near, refused ? ": refused" : "");
	}
	if (refused) return;
	g_fired = fired;
	orig_damage_message(c);
	g_fired = -1;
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

//(r3 the message) a player's shot: the host keeps it
void ShotMessage(PPCContext& c)
{
	const uint32_t msg{ c.r[3] };
	if (guest_ptr(msg) && ld32(kNetHost))
		if (const uint32_t shooter{ PlayerById(c, ld32(msg + kMsgShooter)) })
		{
			Shot s{ Now(), {}, {} };
			for (int k = 0; k < 3; ++k) s.from[k] = ldf(msg + kMsgFrom + k * 4), s.dir[k] = ldf(msg + kMsgDirection + k * 4);
#ifdef GE_DEV //a host refusing every joiner's hit: never in a build for others
			static const float off{ [] { const char* e = std::getenv("GE_DEV_SHOTOFF"); return e ? (float)std::atof(e) : 0.0f; }() };
#else
			const float off{ 0 };
#endif
			if (off != 0) //a test of the check: every shot kept turned that many radians to the side
			{
				const float x{ s.dir[0] }, z{ s.dir[2] };
				s.dir[0] = x * std::cos(off) + z * std::sin(off);
				s.dir[2] = z * std::cos(off) - x * std::sin(off);
			}
			auto& d{ g_shots[shooter] };
			d.push_back(s);
			Trim(d, s.t);
		}
	orig_shot_message(c);
}

} //namespace

//(r3 the hurt one, r4 who did it, r5 the kind, f1 the damage, f2 the yaw): true when it is held
bool hits_damage(PPCContext& c)
{
	if (g_putting || g_trades || !ld32(kNetHost) || !network_game()) return false;
	const uint32_t victim{ c.r[3] }, attacker{ c.r[4] }, kind{ c.r[5] };
	if (!guest_ptr(victim) || !guest_ptr(attacker) || attacker == victim || Dead(victim)) return false;
	const double now{ Now() };
	const Held h{ victim, attacker, kind, (float)c.f[1], (float)c.f[2], g_fired >= 0 ? g_fired : now, 0 };
	const bool queued{ std::any_of(g_held.begin(), g_held.end(), [&](const Held& o) { return o.victim == victim; }) };
	const bool kills{ h.damage * kKillish >= ldf(victim + kCtrlHealth) + ldf(victim + kCtrlArmour) };
	const double due{ std::min(h.fired + HalfTrip(victim) + kMargin, now + kMostHeld) };
	if (!queued && (!kills || due <= now))
	{
		//on now, after what was fired before it
		PutHeld(c, h.fired);
		if (!g_trades && kind <= kKindMeleeHead && DeadWhenFired(attacker, h.fired)) return true;
		const bool was{ Dead(victim) };
		g_putting = true;
		player_damage(c);
		g_putting = false;
		if (!was && Dead(victim)) g_deaths[victim] = h.fired;
		return true;
	}
	Held held{ h };
	held.due = due;
	g_held.insert(std::upper_bound(g_held.begin(), g_held.end(), held, [](const Held& a, const Held& b) { return a.fired < b.fired; }), held);
	if (g_trace) rt_log("goldeneye: hits: frame %u a hit of %.2f on %08X (health %.2f) by %08X fired %.3f s ago held %.3f s", ld32(kFrameCount), h.damage, victim, ldf(victim + kCtrlHealth), attacker, now - h.fired, due - now);
	return true;
}

void hits_frame(PPCContext& c)
{
	if (g_held.empty()) return;
	if (!ld32(kNetHost) || !in_play()) { g_held.clear(); return; }
	PutHeld(c, -1);
}

//(a controller whose state the host writes) where it is now
void hits_player_written(uint32_t ctrl)
{
	if (!ld32(kNetHost) || !guest_ptr(ctrl)) return;
	const uint32_t entity{ ld32(ctrl + kCtrlEntity) };
	if (!guest_ptr(entity)) return;
	Place p{ Now(), { ldf(entity + kEntityPlace), ldf(entity + kEntityPlace + 4), ldf(entity + kEntityPlace + 8) } };
	auto& d{ g_places[ctrl] };
	if (!d.empty() && d.back().t > p.t - 0.004) return; //a few a frame at most
	d.push_back(p);
	Trim(d, p.t);
}

bool hits_poke(uint32_t at)
{
	return std::find(std::begin(kPatchSites), std::end(kPatchSites), at) != std::end(kPatchSites) || (at >= kPatchCave && at < kPatchCaveEnd);
}

void install_hits()
{
	g_trace = std::getenv("GE_TRACEHITS") != nullptr;
	const char* trades{ std::getenv("GE_NET_TRADES") };
	g_trades = !trades || std::atoi(trades) != 0;
	player_by_id = ppc_lookup(kPlayerById);
	player_damage = ppc_lookup(kPlayerDamage);
	const char* check{ std::getenv("GE_NET_LAGCHECK") };
	g_check = !check || std::atoi(check) != 0;
	orig_damage_message = ppc_hook("ge_damage_message", DamageMessage);
	orig_shot_message = ppc_hook("ge_shot_message", ShotMessage);
	if (g_trace) orig_hit = ppc_hook("ge_player_hit", Hit);
	if (!player_by_id || !player_damage || !orig_damage_message || !orig_shot_message) rt_die("goldeneye: ge_damage_message or ge_shot_message is not hooked or fn_80103030 isn't in this build");
}

} //namespace ge
