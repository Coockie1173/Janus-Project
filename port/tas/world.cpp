//the level as the game itself asks about it, for TASLib: the things in it, a ray at one of them, and the
//edges a player vaults over or climbs
//
//things: the world's +0xA4 has its lists of items (port/cheats/collision.cpp): what a body may touch at +8,
//all of them at +0. a node's +4 is the next, +8 the item, the item's body at +0x158 (bit 8 of its flags at +8:
//not collided with), its place at +0xF8. a person's body has its shape from fn_800F24E0, but so has a breakable's, some objects'
//and the camera's: a person is one whose handler (+0x154) is an XItemHandler_Character too
//a ray at one: fn_802D0250 makes the ray, fn_80303110 (the thing, its parent's matrix, the ray) runs it, the
//byte at the ray's +0xD4 says it hit
//edges: a list in the level's file (docs/STATUS.md, "What the player vaults over is a list of edges"), asked
//for as the player's search (fn_80111010) does: a query with the place and a radius to fn_8027D770 (the level's)
//and fn_8032E670 (the things'), its records 0x9C each, 32 to a block, freed by fn_8002B770
//a person's head: what bullets meet is the item at the person's +0x154 (a bullet's contact has it at +0x38, its +4
//the person). its vtable's +0x38 (fn_80280570: the item, kinds 0x10000006, a list, 0) adds the parts of it as they
//are now to a list (+0 room, +4 the room's step, +8 how many, +0xC where; fn_800CE810 grows it on the heap once it's
//full), 0x30 each, in the world: the centre at +0, a rotation at +0x10, the radius at +0x20, a capsule's length at
//+0x24, the kind at +0x2C (byte 2: what the part is, as a contact's +0x40 has it, bit 0 the head, ge_bullet_contact's
//5000 damage). the parts are posed on the way (fn_80337F00, a scratch block of fn_8036F610's, given back). the game
//asks so for every bullet near (fn_80286BE0), into a list of its own that the next one writes over. a Dam guard has
//13 parts, the head a sphere of 0.153
#include "tas/tas.h"
#include "tas/taslib_api.h"
#include "cheats/cheats.h"
#include "ge.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace ge
{
namespace
{
const uint32_t kWorld = 0x805F4CCC, kItems = 0xA4, kAllItems = 0x0, kTouched = 0x8;
const uint32_t kItemBody = 0x158, kItemPlace = 0xF8, kBodyFlags = 0x8, kBodyNoTouch = 0x8;
const uint32_t kBodyShapeFn = 0x24, kPersonShape = 0x800F24E0;
const uint32_t kItemHandler = 0x154, kClassCharacter = 0x8053F9F8, kClassCamera = 0x8054D378;
const uint32_t kMakeRay = 0x802D0250, kTraceThing = 0x80303110, kRayHit = 0xD4;
const uint32_t kQueryLevel = 0x8027D770, kQueryThings = 0x8032E670, kQueryFree = 0x8002B770;
const uint32_t kQueryFirst = 0x20, kQueryCount = 0x28, kQueryTag = 0x400;
const uint32_t kRecordSize = 0x9C, kRecordFlags = 0x4, kRecordA = 0x2C, kRecordB = 0x3C;

template <class Fn> void Items(uint32_t list, Fn fn)
{
	const uint32_t lists = ld32(kWorld + kItems);
	uint32_t node = guest_ptr(lists) ? ld32(lists + list) : 0;
	for (int n = 0; n < 4096 && guest_ptr(node); ++n, node = ld32(node + 4))
	{
		const uint32_t item = ld32(node + 8);
		if (!guest_ptr(item)) continue;
		const uint32_t body = ld32(item + kItemBody);
		if (guest_ptr(body) && (ld16(body + kBodyFlags) & kBodyNoTouch)) continue;
		fn(item, guest_ptr(body) ? body : 0);
	}
}
} //namespace

bool thing_trace(const PPCContext& c, uint32_t item, const float from[3], const float to[3])
{
	static const PPCFunc make = ppc_lookup(kMakeRay), trace = ppc_lookup(kTraceThing);
	if (!make || !trace || !guest_ptr(item)) return false;
	PPCContext call = c;
	const uint32_t stack = c.r[1], frame = stack - 0x280, start = frame + 0x10, along = frame + 0x20, ray = frame + 0x40, matrix = frame + 0x210;
	st32(frame, stack);
	for (uint32_t i = 0; i < 4; ++i)
	{
		stf(start + i * 4, i < 3 ? from[i] : 0.0f);
		stf(along + i * 4, i < 3 ? to[i] - from[i] : 0.0f);
	}
	for (uint32_t i = 0; i < 16; ++i) stf(matrix + i * 4, i % 5 == 0 ? 1.0f : 0.0f);
	call.r[1] = frame;
	call.r[3] = ray; call.r[4] = start; call.r[5] = along;
	call.r[6] = call.r[7] = call.r[8] = call.r[9] = 0;
	make(call);
	call.r[1] = frame;
	call.r[3] = item; call.r[4] = matrix; call.r[5] = ray;
	trace(call);
	return ld8(ray + kRayHit) != 0;
}

bool person_head(const PPCContext& c, uint32_t item, float at[3], float* radius)
{
	const uint32_t kParts = 0x154, kPartsFn = 0x38, kKinds = 0x10000006, kRoom = 64, kPartSize = 0x30;
	const uint32_t kPartRadius = 0x20, kPartKind = 0x2C, kHead = 1;
	if (!guest_ptr(item)) return false;
	const uint32_t parts = ld32(item + kParts), vtable = guest_ptr(parts) ? ld32(parts) : 0;
	const PPCFunc fn = guest_ptr(vtable) ? ppc_lookup(ld32(vtable + kPartsFn)) : nullptr;
	if (!fn) return false;
	//the list and its room above the frame (room enough: the game's heap isn't touched)
	PPCContext call = c;
	const uint32_t stack = c.r[1], frame = stack - 0x1000, list = frame + 0x10, data = frame + 0x20;
	st32(frame, stack);
	st32(list, kRoom); st32(list + 4, 0); st32(list + 8, 0); st32(list + 12, data);
	call.r[1] = frame;
	call.r[3] = parts; call.r[4] = kKinds; call.r[5] = list; call.r[6] = 0;
	fn(call);
	const uint32_t count = ld32(list + 8);
	if (ld32(list + 12) != data || count > kRoom) return false;
	for (uint32_t i = 0; i < count; ++i)
	{
		const uint32_t part = data + i * kPartSize;
		if (!(ld32(part + kPartKind) >> 16 & kHead)) continue;
		for (int j = 0; j < 3; ++j) at[j] = ldf(part + j * 4);
		*radius = ldf(part + kPartRadius);
		return std::isfinite(at[0]) && std::isfinite(at[1]) && std::isfinite(at[2]) && *radius > 0 && *radius < 1;
	}
	return false;
}

uint32_t level_things(GeThing* out, uint32_t max)
{
	uint32_t count = 0;
	const auto add = [&](uint32_t item, int32_t kind) {
		if (count < max) out[count++] = { item, kind, ldf(item + kItemPlace), ldf(item + kItemPlace + 4), ldf(item + kItemPlace + 8) };
	};
	static std::vector<uint32_t> touched;
	touched.clear();
	Items(kTouched, [&](uint32_t item, uint32_t) { add(item, GE_THING_SOLID); touched.push_back(item); });
	const uint32_t ctrl = local_controller(), mine = ctrl ? ld32(ctrl + 4) : 0;
	Items(kAllItems, [&](uint32_t item, uint32_t body) {
		const uint32_t vtable = body ? ld32(body) : 0;
		if (item == mine || !guest_ptr(vtable) || ld32(vtable + kBodyShapeFn) != kPersonShape) return;
		const uint32_t cls = handler_class(ld32(item + kItemHandler));
		if (class_is(cls, kClassCharacter)) add(item, GE_THING_PERSON);
		else if (cls != kClassCamera && std::find(touched.begin(), touched.end(), item) == touched.end()) add(item, GE_THING_LOOSE);
	});
	return count;
}

uint32_t level_edges(const PPCContext& c, const float at[3], float radius, GeEdge* out, uint32_t max)
{
	static const PPCFunc level = ppc_lookup(kQueryLevel), things = ppc_lookup(kQueryThings), release = ppc_lookup(kQueryFree);
	if (!level || !things || !release) return 0;
	PPCContext call = c;
	const uint32_t stack = c.r[1], frame = stack - 0x200, query = frame + 0x40;
	st32(frame, stack);
	for (uint32_t i = 0; i < 4; ++i) stf(query + i * 4, i < 3 ? at[i] : 1.0f);
	st32(query + 0x10, 1); //edges
	stf(query + 0x14, radius);
	st32(query + 0x18, 0);
	st32(query + 0x1C, kQueryTag);
	st32(query + kQueryFirst, 0); st32(query + kQueryFirst + 4, 0); st32(query + kQueryCount, 0);
	for (const PPCFunc ask : { level, things })
	{
		call.r[1] = frame;
		call.r[3] = kWorld;
		call.r[4] = query;
		ask(call);
	}
	const uint32_t found = ld32(query + kQueryCount);
	uint32_t block = ld32(query + kQueryFirst), count = 0;
	for (uint32_t i = 0; i < found && count < max && guest_ptr(block); ++i)
	{
		const uint32_t record = block + ((i & 31) + 1) * kRecordSize;
		GeEdge& e = out[count++];
		for (uint32_t k = 0; k < 3; ++k)
		{
			e.a[k] = ldf(record + kRecordA + k * 4);
			e.b[k] = ldf(record + kRecordB + k * 4);
		}
		e.flags = ld16(record + kRecordFlags);
		if ((i & 31) == 31) block = ld32(block);
	}
	call.r[1] = frame;
	call.r[3] = query;
	call.r[4] = 0xFFFFFFFF; //what it holds freed, not the query itself
	release(call);
	return count;
}

} //namespace ge
